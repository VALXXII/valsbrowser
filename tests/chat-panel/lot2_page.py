"""Shared runner of the lot 2 page journeys (O8 first launch, O10 permission keyboard — design/annotation-plan-2026-11-24.md).

Headless, no window: the chat page (assets/chat-panel) in the WebView2 runtime's Chromium (EdgeCore), a throw-away
profile, the page served on 127.0.0.1, driven over DevTools. The fake host (dev-host.js) only gives the page its
`chrome.webview`; every host message of a journey is sent by the test itself (`window.devHost.send`), in the order and
at the pace the real host sends them (src/chat-host*.h). Nothing touches the network, an agent or a user profile.

Keys are REAL key events (Input.dispatchKeyEvent: rawKeyDown / char / keyUp, `autoRepeat` for a held key) and time is
REAL time: no test here writes a card's arming clock.
"""
import base64, glob, http.server, json, os, re, socket, struct, subprocess, sys, tempfile, threading, time, urllib.parse, urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
ASSETS = os.path.join(ROOT, "assets")

# A host of our own for the journeys that must start from NOTHING (a first launch): the production page (index.html's
# scripts, its CSP) with this small stand-in for chrome.webview instead of dev-host.js, whose scenarios always begin with
# a full state (an agent ready, its models, an effort) that the page then remembers. Here the page gets only what the test
# sends. Like the real host it answers `ready` with `hello`, and in the bubble it sizes the window to the surface asked
# for (bubble.size) plus a margin of 400 px on each side.
OWN_HTML = """<!doctype html>
<html lang="fr"><head><meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; script-src 'self'; style-src 'self'; font-src 'self'; img-src data:; connect-src 'none'; base-uri 'none'; form-action 'none'">
<meta name="viewport" content="width=device-width, initial-scale=1"><meta name="color-scheme" content="dark"><title>Chat (lot 2)</title>
<link rel="stylesheet" href="panel.css">
<script src="lot2-host.js" defer></script><script src="icons.js" defer></script><script src="markdown.js" defer></script><script src="panel.js" defer></script>
</head><body><div id="app" aria-busy="true"></div></body></html>"""
OWN_HOST = """"use strict";
(function () {
  const listeners = [], posted = (window.__posted = []); window.__sizes = []; let lay = {};
  function send(m) {
    const msg = JSON.parse(JSON.stringify(Object.assign({ v: 1 }, m)));
    if (msg.type === "layout") { lay = Object.assign({}, lay, msg); if (msg.mode !== "bubble") { document.documentElement.style.width = ""; document.documentElement.style.height = ""; } }
    for (const f of listeners) f({ data: msg });
  }
  window.chrome = window.chrome || {};
  window.chrome.webview = {
    postMessage(m) { posted.push(m); setTimeout(() => onPage(m), 0); },
    addEventListener(t, f) { if (t === "message") listeners.push(f); }, removeEventListener() {},
  };
  window.devHost = { send };
  function onPage(m) {
    if (m.type === "ready") { send({ type: "hello", locale: "fr", platform: "windows" }); window.__scenarioDone = true; }
    else if (m.type === "bubble.size") {
      const inset = { top: 400, right: 400, bottom: 400, left: 400 };
      window.__sizes.push({ width: m.width, height: m.height });
      document.documentElement.style.width = (m.width + 800) + "px"; document.documentElement.style.height = (m.height + 800) + "px";
      send({ type: "layout", mode: "bubble", open: false, maxWidth: lay.maxWidth, maxHeight: lay.maxHeight, side: lay.side, element: lay.element, inset });
    }
  }
})();
"""

VK = {"Escape": 27, "Enter": 13, "Tab": 9, " ": 32, "ArrowDown": 40, "ArrowUp": 38, "a": 65}
CODE = {" ": "Space", "a": "KeyA"}
TEXT = {"Enter": "\r", " ": " ", "a": "a"}
SHIFT = 8


def find_edge(given=None):
    if given:
        return given
    found = sorted(glob.glob(os.path.join(os.environ.get("LOCALAPPDATA", ""), "Microsoft", "EdgeCore", "*", "msedge.exe"))
                   + glob.glob(os.path.join(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"), "Microsoft", "EdgeCore", "*", "msedge.exe")), reverse=True)
    return found[0] if found else None


class Cdp:
    def __init__(self, url):
        host, port, path = re.match(r"ws://([^:/]+):(\d+)(/.*)", url).groups()
        self.s = socket.create_connection((host, int(port)), timeout=60)
        key = base64.b64encode(os.urandom(16)).decode()
        self.s.sendall(f"GET {path} HTTP/1.1\r\nHost: {host}:{port}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n".encode())
        buf = b""
        while b"\r\n\r\n" not in buf: buf += self.s.recv(4096)
        self.rest = buf.split(b"\r\n\r\n", 1)[1]; self.n = 0; self.events = []

    def _read(self, k):
        while len(self.rest) < k: self.rest += self.s.recv(1 << 20)
        out, self.rest = self.rest[:k], self.rest[k:]; return out

    def _frame(self):
        b1, b2 = self._read(2); ln = b2 & 127
        if ln == 126: ln = struct.unpack(">H", self._read(2))[0]
        elif ln == 127: ln = struct.unpack(">Q", self._read(8))[0]
        op, data = b1 & 15, self._read(ln)
        while not (b1 & 0x80):
            b1, b2 = self._read(2); ln = b2 & 127
            if ln == 126: ln = struct.unpack(">H", self._read(2))[0]
            elif ln == 127: ln = struct.unpack(">Q", self._read(8))[0]
            data += self._read(ln)
        return op, data

    def call(self, method, **params):
        self.n += 1; msg = json.dumps({"id": self.n, "method": method, "params": params}).encode()
        head = bytes([0x81]) + (bytes([0x80 | len(msg)]) if len(msg) < 126 else bytes([0x80 | 126]) + struct.pack(">H", len(msg)) if len(msg) < 65536 else bytes([0x80 | 127]) + struct.pack(">Q", len(msg)))
        mask = os.urandom(4); self.s.sendall(head + mask + bytes(c ^ mask[i % 4] for i, c in enumerate(msg)))
        while True:
            op, data = self._frame()
            if op != 1: continue
            r = json.loads(data)
            if r.get("id") == self.n:
                if "error" in r: raise RuntimeError(f"{method}: {r['error']}")
                return r.get("result", {})
            if "method" in r: self.events.append(r)

    def js(self, expr):
        r = self.call("Runtime.evaluate", expression=expr, awaitPromise=True, returnByValue=True)
        if "exceptionDetails" in r: raise RuntimeError("JS: " + json.dumps(r["exceptionDetails"])[:600])
        return r["result"].get("value")


def bind_to_runner(p):
    """The headless browser dies with this runner (job object, KILL_ON_JOB_CLOSE). Returns the job handle (kept alive)."""
    import ctypes
    from ctypes import wintypes
    k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    k32.CreateJobObjectW.restype = wintypes.HANDLE; k32.OpenProcess.restype = wintypes.HANDLE
    class BASIC(ctypes.Structure):
        _fields_ = [("a", ctypes.c_int64), ("b", ctypes.c_int64), ("LimitFlags", wintypes.DWORD), ("c", ctypes.c_size_t), ("d", ctypes.c_size_t),
                    ("e", wintypes.DWORD), ("f", ctypes.c_size_t), ("g", wintypes.DWORD), ("h", wintypes.DWORD)]
    class EXT(ctypes.Structure):
        _fields_ = [("Basic", BASIC), ("Io", ctypes.c_uint64 * 6), ("i", ctypes.c_size_t), ("j", ctypes.c_size_t), ("k", ctypes.c_size_t), ("l", ctypes.c_size_t)]
    job = k32.CreateJobObjectW(None, None)
    if not job: return None
    info = EXT(); info.Basic.LimitFlags = 0x2000
    k32.SetInformationJobObject(job, 9, ctypes.byref(info), ctypes.sizeof(info))
    h = k32.OpenProcess(0x0101, False, p.pid)
    if h: k32.AssignProcessToJobObject(job, h); k32.CloseHandle(h)
    return job


class Page:
    """One headless page on the chat panel. `checks` collects (ok, name, detail); `failures` the failed names."""

    def __init__(self, edge=None, out=None):
        self.failures, self.count, self.results = [], 0, []
        self.out = out
        if out: os.makedirs(out, exist_ok=True)
        self.edge = find_edge(edge)
        self.proc = self.job = self.cdp = None
        self.profile = tempfile.mkdtemp(prefix="chat-lot2-qa-")

        class Handler(http.server.SimpleHTTPRequestHandler):
            def log_message(self, *a): pass
            def do_GET(self):
                p = urllib.parse.urlsplit(self.path).path
                own = {"/chat-panel/lot2.html": ("text/html; charset=utf-8", OWN_HTML), "/chat-panel/lot2-host.js": ("text/javascript; charset=utf-8", OWN_HOST)}.get(p)
                if not own: return super().do_GET()
                body = own[1].encode("utf-8")
                self.send_response(200); self.send_header("Content-Type", own[0]); self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)
            def translate_path(self, path):
                return os.path.join(ASSETS, urllib.parse.unquote(urllib.parse.urlsplit(path).path).lstrip("/"))
            def end_headers(self):
                self.send_header("Cache-Control", "no-store"); super().end_headers()
        self.srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        threading.Thread(target=self.srv.serve_forever, daemon=True).start()
        self.base = f"http://127.0.0.1:{self.srv.server_address[1]}"

    # ------------------------------------------------------------ report
    def check(self, ok, name, detail=""):
        self.count += 1; ok = bool(ok)
        self.results.append({"check": name, "ok": ok, "detail": str(detail)[:1500]})
        print(("ok   " if ok else "FAIL ") + name + (" — " + str(detail)[:700] if detail and not ok else ""), flush=True)
        if not ok: self.failures.append(name)
        return ok

    # ------------------------------------------------------------ browser
    def start(self):
        if not self.check(bool(self.edge and os.path.exists(self.edge)), "runtime: headless Chromium (EdgeCore) found", self.edge or "none"):
            return False
        self.proc = subprocess.Popen([self.edge, "--headless=new", "--disable-gpu", "--no-first-run", "--no-default-browser-check", "--disable-extensions", "--disable-sync",
                                      "--disable-background-networking", "--disable-component-update", "--remote-debugging-port=0", "--user-data-dir=" + self.profile,
                                      "--force-device-scale-factor=1", "--window-size=380,698", "about:blank"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.job = bind_to_runner(self.proc)
        port_file = os.path.join(self.profile, "DevToolsActivePort")
        for _ in range(300):
            if os.path.exists(port_file) and open(port_file).read().strip(): break
            time.sleep(.1)
        port = open(port_file).read().split()[0]
        targets = json.load(urllib.request.urlopen(f"http://127.0.0.1:{port}/json/list"))
        self.cdp = Cdp([t for t in targets if t["type"] == "page"][0]["webSocketDebuggerUrl"])
        for d in ("Page", "Runtime", "Log"): self.cdp.call(d + ".enable")
        self.cdp.call("Emulation.setFocusEmulationEnabled", enabled=True)   # :focus and focus() as in a focused window
        self.cdp.call("Page.addScriptToEvaluateOnNewDocument", source="window.__csp=[];document.addEventListener('securitypolicyviolation',e=>window.__csp.push(e.violatedDirective+' '+e.blockedURI));")
        return True

    def stop(self):
        if self.proc is not None:
            subprocess.run(["taskkill", "/PID", str(self.proc.pid), "/T", "/F"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            try: self.proc.wait(10)
            except Exception: pass
        try: self.srv.shutdown()
        except Exception: pass
        import shutil
        shutil.rmtree(self.profile, ignore_errors=True)

    # ------------------------------------------------------------ page
    def js(self, expr):
        return self.cdp.js(expr)

    def load(self, bubble=False, reduced=True, scenario="lot2", own=False):
        """The chat page in the panel (380 × 698) or in the comment bubble (the host's window: the surface plus up to 400 px
        of margin). By default with dev-host.js and its base state (a local site, its folder, both agents ready with their
        models). own=True: with this file's own host — the page knows NOTHING until the test sends it (a first launch)."""
        w, h = (1200, 1400) if bubble else (380, 698)
        self.cdp.call("Emulation.setDeviceMetricsOverride", width=w, height=h, deviceScaleFactor=1, mobile=False)
        self.cdp.call("Emulation.setEmulatedMedia", features=[{"name": "prefers-reduced-motion", "value": "reduce" if reduced else "no-preference"}])
        self.cdp.events.clear()
        page = "lot2.html?x=1" if own else "dev.html?scenario=" + urllib.parse.quote(scenario)
        self.cdp.call("Page.navigate", url=f"{self.base}/chat-panel/{page}" + ("&layout=bubble" if bubble else ""))
        ok = self.js("new Promise(r=>{const t0=performance.now();const f=()=>{if(window.__scenarioDone)r(true);else if(performance.now()-t0>15000)r(false);else setTimeout(f,20)};f()})")
        self.js("document.fonts.ready.then(()=>new Promise(r=>setTimeout(r,300)))")
        return ok

    def errors(self):
        errs = [e for e in self.cdp.events if e["method"] == "Runtime.exceptionThrown" or (e["method"] == "Log.entryAdded" and e["params"]["entry"]["level"] == "error")]
        logs = self.js("(window.__posted||[]).filter(m=>m.type==='panel.log').map(m=>m.level+': '+m.message)") or []
        csp = self.js("window.__csp") or []
        return [json.dumps(e["params"])[:300] for e in errs] + logs + ["CSP " + c for c in csp]

    def host(self, *messages, settle=0.12):
        """Host -> page messages, in order (each one a separate task, as WebView2 delivers them)."""
        for m in messages:
            self.js(f"window.devHost.send({json.dumps(m)})")
        if settle: time.sleep(settle)

    def posted(self, kind=None):
        """Page -> host messages (whole objects), optionally of one type."""
        all_ = self.js("window.__posted") or []
        return [m for m in all_ if kind is None or m.get("type") == kind]

    def posted_types(self):
        return [m.get("type") + (":" + m["optionId"] if m.get("optionId") else "") for m in self.posted()]

    def forget_posted(self):
        self.js("window.__posted.length=0")

    def now(self):
        return self.js("performance.now()")

    def wait_until(self, t_ms):
        """Returns when the page's own clock (performance.now()) has reached t_ms."""
        self.js(f"new Promise(r=>{{const f=()=>performance.now()>={t_ms}?r(1):setTimeout(f,4);f()}})")

    def active(self):
        """What holds the keyboard focus: its accessible name, else its text, else its class."""
        return self.js("(()=>{const a=document.activeElement;if(!a||a===document.body)return 'body';return (a.getAttribute('aria-label')||a.getAttribute('placeholder')||(a.classList.contains('perm')||a.classList.contains('bperm')?'[carte]':'')||a.textContent||a.className||a.tagName).trim().replace(/\\s+/g,' ').slice(0,60)})()")

    def key(self, k, mods=0, repeat=False, up=True, down=True, pause=0.06):
        """One real key: rawKeyDown (+ char), then keyUp. `repeat` = an auto-repeated keydown of a held key."""
        base = {"key": k, "code": CODE.get(k, k), "windowsVirtualKeyCode": VK.get(k, 0), "nativeVirtualKeyCode": VK.get(k, 0), "modifiers": mods}
        if down:
            self.cdp.call("Input.dispatchKeyEvent", type="rawKeyDown", autoRepeat=bool(repeat), **base)
            if k in TEXT and not (mods & ~SHIFT):
                self.cdp.call("Input.dispatchKeyEvent", type="char", text=TEXT[k], autoRepeat=bool(repeat), **base)
        if up:
            self.cdp.call("Input.dispatchKeyEvent", type="keyUp", **base)
        if pause: time.sleep(pause)

    def hold(self, k, repeats=8, every=0.033, first=True, release=True):
        """A key held down: one keydown, then auto-repeats (Windows repeats about 30 times a second), then its release."""
        if first: self.key(k, up=False, pause=every)
        for _ in range(repeats): self.key(k, repeat=True, up=False, pause=every)
        if release: self.key(k, down=False)

    def type(self, text):
        self.cdp.call("Input.insertText", text=text); time.sleep(.05)

    def click(self, selector):
        """A real mouse click (trusted) in the middle of an element."""
        r = self.js(f"(()=>{{const n=document.querySelector({json.dumps(selector)});if(!n)return null;const r=n.getBoundingClientRect();return [r.left+r.width/2,r.top+r.height/2]}})()")
        if not r: raise RuntimeError("no element " + selector)
        for kind in ("mouseMoved", "mousePressed", "mouseReleased"):
            self.cdp.call("Input.dispatchMouseEvent", type=kind, x=r[0], y=r[1], button="none" if kind == "mouseMoved" else "left", clickCount=0 if kind == "mouseMoved" else 1)
        time.sleep(.08)

    def shot(self, name):
        if not self.out: return
        data = self.cdp.call("Page.captureScreenshot", format="png")["data"]
        open(os.path.join(self.out, name + ".png"), "wb").write(base64.b64decode(data))

    def save(self, name, extra=None):
        if not self.out: return
        with open(os.path.join(self.out, name + ".json"), "w", encoding="utf-8") as f:
            json.dump(dict({"checks": self.results, "failed": self.failures}, **(extra or {})), f, indent=2, ensure_ascii=False)
