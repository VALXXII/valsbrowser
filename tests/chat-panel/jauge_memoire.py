"""Chat memory gauge, track A (Paper « Browser Design » › « 28 · Chat · actions regroupées » › board « Proposition — Chat ·
jauge « Mémoire du chat » · A / B », row A; values read in Paper by Designer, 15 Dec 2026) — headless, no window.

The panel (assets/chat-panel) in the WebView2 runtime's Chromium (EdgeCore), headless, driven over DevTools with a throw-away
profile in a kill-on-close job object; pages served on 127.0.0.1; the fake host (dev-host.js, scenarios « jauge-* »).
No network, no agent, no browser profile, no registry.

  python -I tests/chat-panel/jauge_memoire.py [--edge <msedge.exe>] [--out build/chat-qa/jauge-memoire] [--captures <folder>]

Checks: the drawn points (cut at y 12.2 for 2 %, 8 for 50 %, 6.8 for 62 %, 4.5 for 85 %, the 8 % minimum after a measure,
the ring alone at 0 %), the colours (80 % white, 81 % amber), the geometry (24 × 24 zone, 14 px drawing, ring r 7.25 / 1.5,
disc r 5), the hover (300 ms, background, the two-line bubble under the zone), the words (FR, EN), the accessible name;
motion frame by frame: 2 → 50 → 85 → 10 interrupted mid-way, the summary (100 → 15 in 400 ms, amber to white in 200 ms),
with and without reduced motion — the level never jumps, never restarts, the title and the buttons never move.
Captures of the header at 2 / 50 / 85 % and of the hover bubble, enlarged (--captures).
Exit code 0 when every check passes.
"""
import base64, glob, http.server, json, os, re, socket, struct, subprocess, sys, tempfile, threading, time, urllib.parse, urllib.request

sys.stdout.reconfigure(encoding="utf-8")
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
ASSETS = os.path.join(ROOT, "assets")
args = sys.argv[1:]
opt = lambda n, d=None: args[args.index(n) + 1] if n in args else d
OUT = os.path.abspath(opt("--out", os.path.join(ROOT, "build", "chat-qa", "jauge-memoire")))
CAPTURES = opt("--captures")
EDGE = opt("--edge") or next(iter(sorted(glob.glob(os.path.join(os.environ.get("LOCALAPPDATA", ""), "Microsoft", "EdgeCore", "*", "msedge.exe"))
                                         + glob.glob(os.path.join(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"), "Microsoft", "EdgeCore", "*", "msedge.exe")), reverse=True)), None)
os.environ["BROWSER_ANNOTATIONS_TEST"] = "1"
os.makedirs(OUT, exist_ok=True)
if CAPTURES: os.makedirs(CAPTURES, exist_ok=True)

failures, count = [], [0]
def check(ok, name, detail=""):
    count[0] += 1
    print(("ok   " if ok else "FAIL ") + name + (" — " + json.dumps(detail, ensure_ascii=False)[:900] if not ok and detail != "" else ""))
    if not ok: failures.append(name)

class Handler(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *a): pass
    def translate_path(self, path):
        return os.path.join(ASSETS, urllib.parse.unquote(urllib.parse.urlsplit(path).path).lstrip("/"))
    def end_headers(self):
        self.send_header("Cache-Control", "no-store"); super().end_headers()
srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
threading.Thread(target=srv.serve_forever, daemon=True).start()
BASE = f"http://127.0.0.1:{srv.server_address[1]}"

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
        if "exceptionDetails" in r: raise RuntimeError("JS: " + json.dumps(r["exceptionDetails"])[:500])
        return r["result"].get("value")

def bind_to_runner(p):
    """The headless browser in a job object closed with this process (JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE)."""
    if os.name != "nt": return None
    import ctypes
    from ctypes import wintypes
    k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    k32.CreateJobObjectW.restype = wintypes.HANDLE
    k32.OpenProcess.restype = wintypes.HANDLE
    class BASIC(ctypes.Structure):
        _fields_ = [("PerProcessUserTimeLimit", ctypes.c_int64), ("PerJobUserTimeLimit", ctypes.c_int64), ("LimitFlags", wintypes.DWORD),
                    ("MinimumWorkingSetSize", ctypes.c_size_t), ("MaximumWorkingSetSize", ctypes.c_size_t), ("ActiveProcessLimit", wintypes.DWORD),
                    ("Affinity", ctypes.c_size_t), ("PriorityClass", wintypes.DWORD), ("SchedulingClass", wintypes.DWORD)]
    class IO(ctypes.Structure):
        _fields_ = [(n, ctypes.c_uint64) for n in ("R", "W", "O", "RB", "WB", "OB")]
    class EXT(ctypes.Structure):
        _fields_ = [("Basic", BASIC), ("Io", IO), ("ProcessMemoryLimit", ctypes.c_size_t), ("JobMemoryLimit", ctypes.c_size_t),
                    ("PeakProcessMemoryUsed", ctypes.c_size_t), ("PeakJobMemoryUsed", ctypes.c_size_t)]
    job = k32.CreateJobObjectW(None, None)
    if not job: return None
    info = EXT(); info.Basic.LimitFlags = 0x2000
    k32.SetInformationJobObject(job, 9, ctypes.byref(info), ctypes.sizeof(info))
    h = k32.OpenProcess(0x0101, False, p.pid)
    if h: k32.AssignProcessToJobObject(job, h); k32.CloseHandle(h)
    return job

def kill_tree(p):
    if p is None: return
    subprocess.run(["taskkill", "/PID", str(p.pid), "/T", "/F"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) if os.name == "nt" else p.kill()
    try: p.wait(10)
    except Exception: pass

# Paper, row A (Designer, 15 Dec 2026): where the level is cut (viewBox y), per state
CUT = {"0": 13.0, "1": 12.2, "2": 12.2, "50": 8.0, "62": 6.8, "80": 5.0, "81": 4.9, "85": 4.5, "100": 3.0}
AMBER = "rgb(230, 172, 61)"
WHITE_RING, WHITE_LVL = "rgba(255, 255, 255, 0.4)", "rgba(255, 255, 255, 0.8)"
NNBSP = "\u202f"

# the gauge's state as painted: the level's cut (viewBox units, from its drawn box), the title / buttons, the colours
PROBE = """(()=>{const g=document.querySelector('.gauge'),s=g.querySelector('svg').getBoundingClientRect(),l=g.querySelector('.lvl').getBoundingClientRect();
  const t=document.querySelector('.hd-title').getBoundingClientRect(),b=Array.from(document.querySelectorAll('.hd > .hd-btn')).map(n=>Math.round(n.getBoundingClientRect().left*100)/100);
  return {cut:Math.round((l.top-s.top)*16/s.height*1000)/1000,ring:getComputedStyle(g.querySelector('.ring')).stroke,lvl:getComputedStyle(g.querySelector('.lvl')).fill,
    vis:getComputedStyle(g).visibility,title:[Math.round(t.left*100)/100,Math.round(t.top*100)/100,Math.round(t.width*100)/100],gz:[Math.round(g.getBoundingClientRect().left*100)/100],btns:b}})()"""
SAMPLER = r"""
window.__sample = (act, ms, probe) => new Promise((res) => {
  const out = []; const t0 = performance.now(); let on = true;
  const tick = () => { if (!on) return; try { out.push(Object.assign({ t: Math.round(performance.now() - t0) }, probe())); } catch (e) { out.push({ err: String(e) }); }
    if (performance.now() - t0 < ms) requestAnimationFrame(tick); else { on = false; res(out); } };
  requestAnimationFrame(tick);
  Promise.resolve().then(act).catch((e) => out.push({ err: String(e) }));
});
window.__wait = (ms) => new Promise((r) => setTimeout(r, ms));
"""

def rgba(s):
    m = re.match(r"rgba?\(([\d.]+), ([\d.]+), ([\d.]+)(?:, ([\d.]+))?\)", s or "")
    return [float(m.group(1)), float(m.group(2)), float(m.group(3)), float(m.group(4) or 1)] if m else None
def between(c, a, b, tol=1.5):
    """c on the way from a to b, channel by channel (a colour that fades never flashes through another one)"""
    c, a, b = rgba(c), rgba(a), rgba(b)
    if not (c and a and b): return False
    return all(min(x, y) - tol * (1 if i < 3 else 0.01) <= z <= max(x, y) + tol * (1 if i < 3 else 0.01) for i, (x, y, z) in enumerate(zip(a, b, c)))

profile = tempfile.mkdtemp(prefix="chat-gauge-qa-")
proc = None
job = None
try:
    check(bool(EDGE and os.path.exists(EDGE)), "runtime: headless Chromium (EdgeCore) found", EDGE or "none")
    if not EDGE: raise SystemExit(1)
    proc = subprocess.Popen([EDGE, "--headless=new", "--disable-gpu", "--no-first-run", "--no-default-browser-check", "--disable-extensions", "--disable-sync",
                             "--disable-background-networking", "--disable-component-update", "--remote-debugging-port=0", "--user-data-dir=" + profile,
                             "--force-device-scale-factor=1", "--window-size=380,698", "about:blank"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    job = bind_to_runner(proc)
    port_file = os.path.join(profile, "DevToolsActivePort")
    for _ in range(300):
        if os.path.exists(port_file) and open(port_file).read().strip(): break
        time.sleep(.1)
    port = open(port_file).read().split()[0]
    targets = json.load(urllib.request.urlopen(f"http://127.0.0.1:{port}/json/list"))
    cdp = Cdp([t for t in targets if t["type"] == "page"][0]["webSocketDebuggerUrl"])
    for d in ("Page", "Runtime", "Log"): cdp.call(d + ".enable")
    cdp.call("Emulation.setFocusEmulationEnabled", enabled=True)
    cdp.call("Page.addScriptToEvaluateOnNewDocument", source=SAMPLER)

    def load(name, w=380, h=698, reduced=False, dpr=1, settle=.5):
        cdp.call("Emulation.setDeviceMetricsOverride", width=w, height=h, deviceScaleFactor=dpr, mobile=False)
        cdp.call("Emulation.setEmulatedMedia", features=[{"name": "prefers-reduced-motion", "value": "reduce" if reduced else "no-preference"}])
        cdp.events.clear()
        cdp.call("Page.navigate", url=f"{BASE}/chat-panel/dev.html?scenario={urllib.parse.quote(name)}")
        ok = cdp.js("new Promise(r=>{const t0=performance.now();const f=()=>{if(window.__scenarioDone)r(true);else if(performance.now()-t0>30000)r(false);else setTimeout(f,20)};f()})")
        cdp.js(f"document.fonts.ready.then(()=>new Promise(r=>setTimeout(r,{int(settle * 1000)})))")
        errs = [e for e in cdp.events if e["method"] == "Runtime.exceptionThrown" or (e["method"] == "Log.entryAdded" and e["params"]["entry"]["level"] == "error")]
        logs = cdp.js("(window.__posted||[]).filter(m=>m.type==='panel.log').map(m=>m.message)")
        if not (ok and not errs and not logs): check(False, f"{name}: played without error", [e["params"] for e in errs] + logs)
        return ok
    probe = lambda: cdp.js(PROBE)
    usage = lambda used: f"devHost.send({{type:'usage',used:{used},size:200000}})"
    sample = lambda act, ms: cdp.js(f"window.__sample(async()=>{{{act}}}, {ms}, ()=>({PROBE}))")
    def shot(path, sel_clip, scale):
        r = cdp.js(f"(()=>{{const b={sel_clip};return [b.left,b.top,b.width,b.height]}})()")
        clip = {"x": r[0], "y": r[1], "width": r[2], "height": r[3], "scale": scale}
        open(path, "wb").write(base64.b64decode(cdp.call("Page.captureScreenshot", format="png", clip=clip, captureBeyondViewport=False)["data"]))
        return path

    # ------------------------------------------------------------------ geometry (Paper, row A)
    load("jauge-62")
    geo = cdp.js("""(()=>{const g=document.querySelector('.gauge'),c=getComputedStyle(g),s=g.querySelector('svg'),sr=s.getBoundingClientRect(),r=g.querySelector('.ring'),k=g.querySelector('clipPath circle'),l=g.querySelector('.lvl');
      return {zone:[g.getBoundingClientRect().width,g.getBoundingClientRect().height,c.borderTopLeftRadius],svg:[sr.width,sr.height,s.getAttribute('viewBox')],
        ring:[r.getAttribute('cx'),r.getAttribute('cy'),r.getAttribute('r'),r.getAttribute('stroke-width'),getComputedStyle(r).fill],disc:[k.getAttribute('cx'),k.getAttribute('cy'),k.getAttribute('r')],
        rect:[l.getAttribute('x'),l.getAttribute('y'),l.getAttribute('width'),l.getAttribute('height')],centred:Math.abs((sr.left+sr.width/2)-(g.getBoundingClientRect().left+12))<0.01&&Math.abs((sr.top+sr.height/2)-(g.getBoundingClientRect().top+12))<0.01,
        afterTitle:Math.abs(g.getBoundingClientRect().left-document.querySelector('.hd-title').getBoundingClientRect().right)<0.01}})()""")
    check(geo["zone"] == [24, 24, "6px"] and geo["svg"] == [14, 14, "0 0 16 16"] and geo["ring"] == ["8", "8", "7.25", "1.5", "none"] and geo["disc"] == ["8", "8", "5"]
          and geo["rect"] == ["3", "3", "10", "10"] and geo["centred"] and geo["afterTitle"],
          "Paper: a 24 × 24 zone (radius 6) against the title, the 14 px drawing centred (viewBox 16), ring r 7.25 / 1.5 unfilled, level = the disc r 5 (y 3 … 13)", geo)

    # ------------------------------------------------------------------ the drawn points, the colours, the words
    for n, cut in CUT.items():
        load("jauge-" + n)
        p = probe()
        amber = int(n) > 80
        want_ring, want_lvl = (AMBER, AMBER) if amber else (WHITE_RING, WHITE_LVL)
        tip = cdp.js("[...document.querySelectorAll('.gauge .tip span')].map(s=>s.textContent)")
        used = {"0": "0", "1": "2k", "2": "4k", "50": "100k", "62": "124k", "80": "160k", "81": "162k", "85": "170k", "100": "200k"}[n]
        want_tip = [f"Mémoire du chat · {n}{NNBSP}%", f"{used} / 200k · " + ("résumé en cours" if n == "100" else f"se résume à 100{NNBSP}%")]
        label = cdp.js("document.querySelector('.gauge').getAttribute('aria-label')")
        check(abs(p["cut"] - cut) < 0.02 and p["ring"] == want_ring and p["lvl"] == want_lvl and tip == want_tip and label.startswith(f"Mémoire du chat : {n}{NNBSP}%, "),
              f"{n} %: level cut at y {cut}{' (the 8 % minimum after a measure)' if n in ('1', '2') else ' (ring alone)' if n == '0' else ''}, "
              f"{'amber' if amber else 'white'} ring #{'E6AC3D' if amber else 'FFFFFF66'} and level #{'E6AC3D' if amber else 'FFFFFFCC'}; bubble « {want_tip[0]} » / « {want_tip[1]} »",
              {"probe": p, "tip": tip, "label": label})

    # ------------------------------------------------------------------ before a measure: the zone is kept, nothing shown; the title never moves
    load("jauge-titre-long")
    before = probe()
    vis = cdp.js("[getComputedStyle(document.querySelector('.gauge')).visibility, document.querySelector('.gauge').getBoundingClientRect().width, document.querySelector('.hd-title-text').scrollWidth > document.querySelector('.hd-title-text').clientWidth]")
    fr = sample(usage(4000), 500)
    moved = [x for x in fr if x.get("title") != before["title"] or x.get("btns") != before["btns"] or x.get("gz") != before["gz"]]
    first_cut = sorted(set(x["cut"] for x in fr if "cut" in x))
    check(vis[0] == "hidden" and vis[1] == 24 and vis[2] and not moved and first_cut == [12.2],
          "first value (long title, cut): the 24 px zone is kept before it, the title and the buttons never move, the level is drawn at once (no glide from empty)",
          {"vis": vis, "moved": moved[:3], "cuts": first_cut})

    # ------------------------------------------------------------------ hover: 300 ms, background, the bubble under the zone
    load("jauge-2")
    gz = cdp.js("(()=>{const r=document.querySelector('.gauge').getBoundingClientRect();return [r.left,r.top,r.width,r.height]})()")
    tipstate = lambda: cdp.js("[document.querySelector('.gauge').classList.contains('tip-on'), getComputedStyle(document.querySelector('.gauge .tip')).opacity]")
    cdp.call("Input.dispatchMouseEvent", type="mouseMoved", x=gz[0] + 12, y=gz[1] + 12); time.sleep(.2)
    early = tipstate()
    time.sleep(.35)
    on = tipstate()
    hv = cdp.js("""(()=>{const g=document.querySelector('.gauge'),t=g.querySelector('.tip'),c=getComputedStyle(t),gr=g.getBoundingClientRect(),tr=t.getBoundingClientRect(),
      l1=getComputedStyle(t.querySelector('.t1')),l2=getComputedStyle(t.querySelector('.t2'));
      return {bg:getComputedStyle(g).backgroundColor,radius:getComputedStyle(g).borderTopLeftRadius,top:Math.round((tr.top-gr.top)*100)/100,left:Math.round((tr.left-gr.left)*100)/100,
        tbg:c.backgroundColor,border:[c.borderTopWidth,c.borderTopColor],tradius:c.borderTopLeftRadius,pad:[c.paddingTop,c.paddingRight,c.paddingBottom,c.paddingLeft],shadow:c.boxShadow,
        gap:c.rowGap,ws:c.whiteSpace,l1:[l1.fontSize,l1.lineHeight,l1.color,l1.fontWeight],l2:[l2.fontSize,l2.lineHeight,l2.color,l2.fontWeight],font:l1.fontFamily,lines:t.getClientRects().length&&[...t.children].map(s=>s.getClientRects().length)}})()""")
    if CAPTURES:
        shot(os.path.join(CAPTURES, "jauge-A-survol.png"), "(()=>{const h=document.querySelector('.hd').getBoundingClientRect(),t=document.querySelector('.gauge .tip').getBoundingClientRect();return {left:h.left,top:h.top,width:h.width,height:Math.ceil(t.bottom-h.top+12)}})()", 4)
    check(not early[0] and early[1] == "0" and on[0] and on[1] == "1", "hover: nothing at 200 ms, the bubble at 300 ms", [early, on])
    check(hv["bg"] == "rgba(255, 255, 255, 0.06)" and hv["radius"] == "6px", "hover: #FFFFFF0F behind the whole 24 × 24 zone, radius 6", hv)
    check(hv["top"] == 28 and hv["left"] == -8, "bubble: under the zone, 4 px gap (its top 28 px from the zone's top), its left edge 8 px left of the zone", [hv["top"], hv["left"]])
    check(hv["tbg"] == "rgb(23, 23, 23)" and hv["border"] == ["1px", "rgba(255, 255, 255, 0.1)"] and hv["tradius"] == "8px" and hv["pad"] == ["6px", "8px", "6px", "8px"]
          and hv["shadow"] == "rgba(0, 0, 0, 0.5) 0px 8px 24px 0px" and hv["gap"] == "2px" and hv["ws"] == "pre" and hv["lines"] == [1, 1],
          "bubble: #171717, 1 px #FFFFFF1A, radius 8, padding 6 / 8, shadow 0 8 24 #00000080, two lines 2 px apart, never wrapped", hv)
    check(hv["l1"] == ["12px", "16px", "rgba(255, 255, 255, 0.8)", "400"] and hv["l2"] == ["12px", "16px", "rgba(255, 255, 255, 0.6)", "400"],
          "bubble: line 1 12/16 #FFFFFFCC, line 2 12/16 #FFFFFF99", hv)
    print("     bubble face:", hv["font"], "(Paper says « Inter 12/16 »; the panel's own face, as its other bubbles)")
    cdp.call("Input.dispatchMouseEvent", type="mouseMoved", x=gz[0] + 12, y=gz[1] + 200); time.sleep(.25)
    check(not tipstate()[0], "hover: the bubble goes at the leave")

    # keyboard: the bubble on keyboard focus (focus-visible)
    load("jauge-50")
    cdp.js("document.querySelector('.gauge').focus()"); time.sleep(.2)
    check(cdp.js("getComputedStyle(document.querySelector('.gauge .tip')).opacity") == "1" and cdp.js("document.querySelector('.gauge').getAttribute('role')") == "img",
          "keyboard: Tab reaches the gauge (role img, named with its percentage), its bubble shows")

    # EN
    load("jauge-en")
    en = cdp.js("[[...document.querySelectorAll('.gauge .tip span')].map(s=>s.textContent), document.querySelector('.gauge').getAttribute('aria-label')]")
    check(en == [["Chat memory · 62%", "124k / 200k · summarizes at 100%"], "Chat memory: 62%, 124,000 of 200,000 tokens. Summarizes at 100%."], "EN: the browser's words (hello.strings)", en)

    # ------------------------------------------------------------------ the 4 corrections approved on 15 Dec 2026
    # 3 · English, American spelling: the catalogue, and the dev page's « jauge-en » saying the same
    cat = open(os.path.join(ROOT, "src", "i18n-catalog.inc"), encoding="utf-8").read()
    dev = open(os.path.join(ASSETS, "chat-panel", "dev-host.js"), encoding="utf-8").read()
    want_en = {"chat_cb_gauge_detail": "{0} / {1} · summarizes at 100%", "chat_cb_gauge_full": "{0} / {1} · summarizing",
               "chat_cb_gauge_warn": "Chat memory almost full: it will be summarized soon.",
               "chat_cb_gauge_label_detail": "Chat memory: {0}%, {1} of {2} tokens. Summarizes at 100%.", "chat_cb_gauge_label_full": "Chat memory: {0}%, {1} of {2} tokens. Summarizing."}
    got_en = {k: (re.search(r'^I18N\(' + k + r', L"[^"]*", L"([^"]*)"\)', cat, re.M) or [None, None])[1] for k in want_en}
    got_dev = {k: (re.search(k + r': "([^"]*)"', dev) or [None, None])[1] for k in want_en if k != "chat_cb_gauge_warn"} | {"chat_cb_gauge_warn": (re.search(r'chat_cb_gauge_warn: "([^"]*)"', dev[dev.index('"jauge-en"'):]) or [None, None])[1]}
    check(got_en == want_en and got_dev == want_en and "summaris" not in cat[cat.index("chat_cb_gauge_name"):cat.index("chat_cb_gauge_warn") + 200],
          "EN (catalogue and the dev page's « jauge-en »): « summarizes at 100% », « summarizing », « it will be summarized soon. », the two accessible names", {"catalogue": got_en, "dev": got_dev})
    # 2 · « 100 % » and « résumé en cours » only when it is really full; 4 · the accessible name says the bubble's second line
    def words():
        return cdp.js("[[...document.querySelectorAll('.gauge .tip span')].map(s=>s.textContent), document.querySelector('.gauge').getAttribute('aria-label'), document.querySelector('.gauge').classList.contains('high')]")
    load("jauge-62"); cdp.js(usage(199000)); time.sleep(.2); w99 = words()
    cdp.js(usage(200000)); time.sleep(.2); w100 = words()
    num = lambda n: f"{n:,}".replace(",", w99[1][w99[1].index("sur ") + 7]) if w99 and w99[1] and "sur " in w99[1] else str(n)
    check(w99[0] == [f"Mémoire du chat · 99{NNBSP}%", f"199k / 200k · se résume à 100{NNBSP}%"] and w99[1] == f"Mémoire du chat : 99{NNBSP}%, {num(199000)} tokens sur {num(200000)}. Se résume à 100{NNBSP}%." and w99[2],
          "199 000 / 200 000: « 99 % » and « se résume à 100 % » (never « 100 % » before it is full); named « … sur 200 000. Se résume à 100 %. »; still amber", w99)
    check(w100[0] == [f"Mémoire du chat · 100{NNBSP}%", "200k / 200k · résumé en cours"] and w100[1] == f"Mémoire du chat : 100{NNBSP}%, {num(200000)} tokens sur {num(200000)}. Résumé en cours." and w100[2],
          "200 000 / 200 000: « 100 % » and « résumé en cours »; named « … Résumé en cours. »", w100)
    load("jauge-en"); cdp.js(usage(199000)); time.sleep(.2); e99 = words()
    cdp.js(usage(200000)); time.sleep(.2); e100 = words()
    check(e99[:2] == [["Chat memory · 99%", "199k / 200k · summarizes at 100%"], "Chat memory: 99%, 199,000 of 200,000 tokens. Summarizes at 100%."]
          and e100[:2] == [["Chat memory · 100%", "200k / 200k · summarizing"], "Chat memory: 100%, 200,000 of 200,000 tokens. Summarizing."],
          "EN: 99 % « summarizes at 100% » / full « summarizing », and the accessible name in both states", [e99, e100])
    # 1 · Échap hides the gauge's bubble first: keyboard focus, then hover; never « stop » nor « close »; then as before
    def esc():
        cdp.call("Input.dispatchKeyEvent", type="rawKeyDown", key="Escape", code="Escape", windowsVirtualKeyCode=27)
        cdp.call("Input.dispatchKeyEvent", type="keyUp", key="Escape", code="Escape", windowsVirtualKeyCode=27); time.sleep(.3)
    sent = lambda: cdp.js("(window.__posted||[]).filter(m=>m.type==='stop'||m.type==='close').map(m=>m.type)")
    op = lambda: cdp.js("getComputedStyle(document.querySelector('.gauge .tip')).opacity")
    load("jauge-50")
    cdp.js("devHost.send({type:'state',running:true})"); time.sleep(.1)
    cdp.js("document.querySelector('.gauge').focus()"); time.sleep(.3)
    k0 = op(); cdp.js("window.__posted.length=0"); esc()
    k1 = [op(), cdp.js("document.activeElement===document.querySelector('.gauge')"), sent()]
    esc(); k2 = sent()
    cdp.js("document.querySelector('.gauge').blur()"); time.sleep(.1); cdp.js("document.querySelector('.gauge').focus()"); time.sleep(.3); k3 = op()
    check(k0 == "1" and k1 == ["0", True, []] and k2 == ["stop"] and k3 == "1",
          "Échap, gauge focused by keyboard: the first hides its bubble only (focus stays, no « stop »), the second stops the agent as before; the bubble is back at the next focus",
          {"shown": k0, "after 1st": k1, "after 2nd": k2, "focus again": k3})
    load("jauge-2")
    gz = cdp.js("(()=>{const r=document.querySelector('.gauge').getBoundingClientRect();return [r.left+12,r.top+12]})()")
    cdp.call("Input.dispatchMouseEvent", type="mouseMoved", x=gz[0], y=gz[1]); time.sleep(.6)
    h0 = tipstate(); cdp.js("window.__posted.length=0"); esc()
    h1 = [tipstate(), sent()]
    cdp.call("Input.dispatchMouseEvent", type="mouseMoved", x=gz[0], y=gz[1] + 200); time.sleep(.2)
    cdp.call("Input.dispatchMouseEvent", type="mouseMoved", x=gz[0], y=gz[1]); time.sleep(.6); h2 = tipstate()
    esc(); esc(); h3 = sent()
    check(h0 == [True, "1"] and h1 == [[False, "0"], []] and h2 == [True, "1"] and h3 == ["close"],
          "Échap, gauge hovered: hides its bubble only (no « close »), it comes back when the pointer enters again; then Échap closes the panel as before",
          {"shown": h0, "after Échap": h1, "hover again": h2, "then": h3})

    # ------------------------------------------------------------------ motion, frame by frame
    def segments(fr, marks):
        """split the samples at the times a new value was sent"""
        out, cur, mi = [], [], 0
        for x in fr:
            while mi < len(marks) and x["t"] >= marks[mi]: out.append(cur); cur = []; mi += 1
            cur.append(x)
        out.append(cur)
        return out
    def no_jump(fr, targets, marks, max_step):
        bad = []
        prev = None
        segs = segments(fr, marks)
        for si, seg in enumerate(segs):
            tgt = targets[si]
            for j, x in enumerate(seg):
                if "cut" not in x: bad.append(["err", x]); continue
                if prev is not None:
                    d = x["cut"] - prev
                    # never away from where it is going, never a step larger than allowed (a restart from empty would be);
                    # the first two images after a new value may still follow the previous one (the message is delivered async)
                    olds = [targets[si - 1]] if si and j < 2 else []
                    if all((g - prev) * d < -1e-3 for g in [tgt] + olds) or abs(d) > max_step + 1e-3: bad.append([si, prev, x["cut"], tgt, x["t"]])
                prev = x["cut"]
        return bad
    for dpr in (1, 1.25, 1.5):
        load("jauge-2", dpr=dpr)
        before = probe()
        marks = [0, 100, 200, 300]   # 2 → 50 (interrupted at 100 ms) → 85 (interrupted at 100 ms) → 10 (going down)
        fr = sample(usage(100000) + ";await __wait(100);" + usage(170000) + ";await __wait(100);" + usage(20000), 900)
        tm = [0] + [x["t"] for x in fr]
        cuts = [x.get("cut") for x in fr]
        bad = no_jump(fr, [12.2, 8.0, 4.5, 12.0], [1, 100, 200], max_step=2.5)
        moved = [x for x in fr if x.get("title") != before["title"] or x.get("btns") != before["btns"]]
        inter = [x["cut"] for x in fr if 0 < x["t"] < 100]
        flash = [x for x in fr if not (between(x["ring"], WHITE_RING, AMBER) and between(x["lvl"], WHITE_LVL, AMBER))]
        distinct = len(set(cuts))
        check(not bad and not moved and not flash and distinct > 12 and abs(cuts[-1] - 12.0) < 0.02 and inter and 8.0 < min(inter) < 12.2,
              f"motion @{int(dpr * 100)} %: 2 → 50 → 85 → 10, each interrupted mid-way: the level glides on every image from where it is (never from empty, never a jump), "
              "the colour only fades between white and amber, the title and the buttons never move",
              {"bad": bad[:5], "moved": moved[:2], "flash": flash[:2], "distinct": distinct, "cuts": cuts[:60]})
        if dpr == 1:
            # rising: 200 ms; going down: 400 ms
            load("jauge-2")
            up = sample(usage(100000), 500)
            t_up = max((x["t"] for x in up if abs(x["cut"] - 8.0) > 0.001), default=None)   # the last image still on its way
            load("jauge-85")
            dn = sample(usage(20000), 700)
            t_dn = max((x["t"] for x in dn if abs(x["cut"] - 12.0) > 0.001), default=None)
            col = [x for x in dn if x["ring"] not in (AMBER, WHITE_RING)]
            t_col = max((x["t"] for x in col), default=0)
            check(t_up is not None and 150 <= t_up <= 260 and t_dn is not None and 330 <= t_dn <= 460 and col and t_col <= 260 and abs(up[-1]["cut"] - 8.0) < 0.001 and abs(dn[-1]["cut"] - 12.0) < 0.001,
                  "durations: rising 200 ms, going down 400 ms, amber → white in 200 ms at the same time", {"up": t_up, "down": t_dn, "colour until": t_col})

    # the summary: 100 % (amber, still) then down to 15 %, amber fading to white
    load("jauge-100")
    full = probe()
    still = sample("await __wait(400)", 400)
    check(abs(full["cut"] - 3.0) < 0.02 and full["ring"] == AMBER and len(set(x["cut"] for x in still)) == 1 and len(set(x["ring"] for x in still)) == 1
          and cdp.js("!document.querySelector('.hd .spin, .gauge .spin, .gauge [class*=pulse]')"),
          "during the summary: full disc, amber, still (no spinner, no pulse)", [full, len(still)])
    fr = sample(usage(30000), 700)
    bad = no_jump(fr, [11.5], [], max_step=2.5)
    check(not bad and abs(fr[-1]["cut"] - 11.5) < 0.02 and fr[-1]["ring"] == WHITE_RING and len(set(x["cut"] for x in fr)) > 8,
          "summary done: the level goes down to 15 % (y 11.5) on every image, amber fades to white", {"bad": bad[:4], "last": fr[-1]})

    # reduced motion: one step, no glide
    for name, act, end in (("jauge-2", usage(100000) + ";await __wait(100);" + usage(170000) + ";await __wait(100);" + usage(20000), 12.0), ("jauge-100", usage(30000), 11.5)):
        load(name, reduced=True)
        fr = sample(act, 600)
        cuts = [x["cut"] for x in fr]
        changes = [(cuts[i - 1], cuts[i]) for i in range(1, len(cuts)) if abs(cuts[i] - cuts[i - 1]) > 1e-3]
        allowed = {12.2, 12.0, 8.0, 4.5, 3.0, 11.5}
        cols = set(x["ring"] for x in fr)
        check(all(round(b, 3) in allowed for _, b in changes) and abs(cuts[-1] - end) < 0.02 and cols <= {AMBER, WHITE_RING},
              f"reduced motion ({name}): each new value in one step, no glide, no colour fade", {"changes": changes, "cols": sorted(cols)})

    # ------------------------------------------------------------------ not the same chat's level: drawn at once (Designer, 15 Dec 2026)
    # every path that gives the gauge a value that is not « this chat's level changed »: the new level and colour on the first
    # image, no level in between, never an empty zone between the two
    CONV2 = "devHost.send({type:'state',conversation:{id:'c2',title:'Bouton de paiement'}});devHost.send({type:'thread.reset',conversationId:'c2',items:[]});"
    HELLO = "devHost.send({type:'hello',locale:'fr',platform:'windows'});"
    SNAPS = [
        ("another chat, 85 % → 10 %", "jauge-85", CONV2 + usage(20000), 12.0, WHITE_RING),
        ("another chat, 2 % → 62 %", "jauge-2", CONV2 + usage(124000), 6.8, WHITE_RING),
        ("another chat, its usage a moment after the reset", "jauge-85", CONV2 + "await __wait(0);" + usage(20000), 12.0, WHITE_RING),
        ("a saved chat opened, 2 % → 85 %", "jauge-2", "devHost.send({type:'state',conversation:{id:'c3',title:'Ancien chat'}});devHost.send({type:'thread.reset',conversationId:'c3',items:[{type:'message.user',id:'u1',text:'Bonjour',at:new Date().toISOString(),elements:[]}]});" + usage(170000), 4.5, AMBER),
        ("another model, same chat, 85 % → 10 %", "jauge-85", "devHost.send({type:'state',model:'opus'});" + usage(20000), 12.0, WHITE_RING),
        ("another agent, same chat, 2 % → 62 %", "jauge-2", "devHost.send({type:'state',agentId:'codex'});" + usage(124000), 6.8, WHITE_RING),
        ("another window size (model), 2 % → 50 %", "jauge-2", "devHost.send({type:'usage',used:200000,size:400000})", 8.0, WHITE_RING),
        ("panel reopened (hello, the thread again), 85 % → 10 %", "jauge-85", HELLO + "devHost.send({type:'thread.reset',conversationId:'c1',items:[]});" + usage(20000), 12.0, WHITE_RING),
        ("hello sent again, 85 % → 10 %", "jauge-85", HELLO + usage(20000), 12.0, WHITE_RING),
    ]
    for label, scen, act, end, ring in SNAPS:
        load(scen)
        start = probe()
        fr = sample(act, 450)
        if any(x.get("cut") is None for x in fr + [start]): check(False, f"drawn at once — {label}: probe", [start] + fr[:4]); continue
        cuts = [x.get("cut") for x in fr]
        mid = [x for x in fr if abs(x["cut"] - start["cut"]) > 0.02 and abs(x["cut"] - end) > 0.02]
        cols = [x for x in fr if x["ring"] not in (start["ring"], ring)]
        hidden = [x["t"] for x in fr if x["vis"] != "visible"]
        late = fr[1:] and (abs(fr[1]["cut"] - end) > 0.02 or fr[1]["ring"] != ring)
        check(not mid and not cols and not hidden and not late and abs(cuts[-1] - end) < 0.02 and fr[-1]["ring"] == ring,
              f"drawn at once — {label}: the new level and colour on the first image, nothing in between, never an empty zone",
              {"mid": mid[:3], "colour": cols[:2], "hidden": hidden[:5], "first": fr[:3], "last": fr[-1]})
    # a new chat (no usage yet): the gauge goes (its place kept); the next value is drawn at once
    load("jauge-85")
    fr = sample("devHost.send({type:'state',conversation:{id:'new',title:'Nouveau chat'}});devHost.send({type:'thread.reset',conversationId:'new',items:[]});await __wait(150);" + usage(20000), 450)
    gone = [x for x in fr if x["vis"] == "hidden"]
    after = [x for x in fr if x["vis"] == "visible" and x["t"] > (gone[-1]["t"] if gone else 0)]
    check(gone and after and all(abs(x["cut"] - 12.0) < 0.02 and x["ring"] == WHITE_RING for x in after) and len(set(x["title"][0] for x in fr)) == 1,
          "new chat: the gauge goes (its place kept, the title still), then its first value is drawn at once", {"gone": len(gone), "after": after[:3]})
    # a new chat and nothing after it: the gauge off is out of sight, of the Tab order, of the accessibility tree, and its
    # bubble cannot show — also when the WebView runs no animation frame (hidden, covered: the timer hides it)
    NEWCHAT = "devHost.send({type:'state',conversation:{id:'new',title:'Nouveau chat'}});devHost.send({type:'thread.reset',conversationId:'new',items:[]});"
    def tab_stops():
        cdp.js("document.activeElement&&document.activeElement.blur&&document.activeElement.blur();window.scrollTo(0,0)")
        seen = []
        for _ in range(30):
            cdp.call("Input.dispatchKeyEvent", type="rawKeyDown", key="Tab", code="Tab", windowsVirtualKeyCode=9)
            cdp.call("Input.dispatchKeyEvent", type="keyUp", key="Tab", code="Tab", windowsVirtualKeyCode=9)
            seen.append(cdp.js("(()=>{const a=document.activeElement;return a?(a.className||a.tagName)+'':''})()"))
        return seen
    def ax_gauge():
        nodes = cdp.call("Accessibility.getFullAXTree").get("nodes", [])
        return [n for n in nodes if not n.get("ignored") and (n.get("role") or {}).get("value") in ("image", "img") and str((n.get("name") or {}).get("value", "")).startswith("Mémoire du chat :")]
    for label, pre in (("animation frames running", ""), ("no animation frame (WebView not drawing)", "window.requestAnimationFrame=()=>0;")):
        load("jauge-85")
        cdp.call("Accessibility.enable")
        named_before = ax_gauge()
        cdp.js(pre + NEWCHAT); time.sleep(.3)
        st = cdp.js("(()=>{const g=document.querySelector('.gauge');return [g.classList.contains('off'),getComputedStyle(g).visibility,g.getAttribute('aria-label'),g.getBoundingClientRect().width]})()")
        stops = tab_stops()
        named = ax_gauge()
        gz = cdp.js("(()=>{const r=document.querySelector('.gauge').getBoundingClientRect();return [r.left+12,r.top+12]})()")
        cdp.call("Input.dispatchMouseEvent", type="mouseMoved", x=gz[0], y=gz[1]); time.sleep(.5)
        tipst = cdp.js("[document.querySelector('.gauge').classList.contains('tip-on'),getComputedStyle(document.querySelector('.gauge .tip')).opacity]")
        cdp.call("Input.dispatchMouseEvent", type="mouseMoved", x=5, y=400)
        cdp.call("Accessibility.disable")
        check(named_before and st == [True, "hidden", None, 24] and not any("gauge" in s for s in stops) and any("hd-btn" in s for s in stops) and not named and tipst[1] == "0",
              f"new chat, no usage after it ({label}): the gauge is off (its 24 px kept), out of the Tab order and of the accessibility tree, no name, its bubble cannot show",
              {"state": st, "tab": stops[:12], "ax": named[:2], "named before": len(named_before), "tip": tipst})
    # the same chat still glides (the control)
    load("jauge-2")
    fr = sample("devHost.send({type:'state',conversation:{id:'c1',title:'Bouton de paiement'}});" + usage(124000), 450)
    check(len(set(x["cut"] for x in fr)) > 6 and abs(fr[-1]["cut"] - 6.8) < 0.02, "same chat (its state sent again): the level still glides 2 % → 62 %", [x["cut"] for x in fr][:20])
    load("jauge-2")
    cdp.js(HELLO + "devHost.send({type:'thread.reset',conversationId:'c1',items:[]});" + usage(4000)); time.sleep(.2)
    fr = sample(usage(124000), 450)
    check(len(set(x["cut"] for x in fr)) > 6 and abs(fr[-1]["cut"] - 6.8) < 0.02, "panel reopened on the same chat at the same value, then a message: the level glides 2 % → 62 %", [x["cut"] for x in fr][:20])
    load("jauge-2")
    cdp.js("devHost.send({type:'state',model:'opus'});" + usage(4000)); time.sleep(.2)
    fr = sample(usage(124000), 450)
    check(len(set(x["cut"] for x in fr)) > 6, "model changed, its usage the same, then a message: the level glides", [x["cut"] for x in fr][:20])

    # ------------------------------------------------------------------ the bubble kept 8 px inside the panel's right edge (never above)
    TIPBOX = """(()=>{const a=document.getElementById('app'),ar=a.getBoundingClientRect(),g=document.querySelector('.gauge').getBoundingClientRect(),t=document.querySelector('.gauge .tip'),r=t.getBoundingClientRect();
      const inR=ar.left+a.clientLeft+a.clientWidth;return {gap:Math.round((inR-r.right)*100)/100,top:Math.round((r.top-g.top)*100)/100,left:Math.round((r.left-g.left)*100)/100,room:inR-8-(g.left-8)>=r.width,w:Math.round(r.width*100)/100,op:getComputedStyle(t).opacity}})()"""
    def hover_gauge():
        gz = cdp.js("(()=>{const r=document.querySelector('.gauge').getBoundingClientRect();return [r.left+12,r.top+12]})()")
        cdp.call("Input.dispatchMouseEvent", type="mouseMoved", x=gz[0], y=gz[1])
    rows = []
    for scen, w, used in (("jauge-titre-long", 380, 4000), ("jauge-titre-long", 320, 124000), ("jauge-titre-long", 280, 200000), ("jauge-62", 380, None), ("jauge-62", 260, None), ("jauge-en", 260, None)):
        load(scen, w=w)
        if used is not None: cdp.js(usage(used)); time.sleep(.1)
        cdp.call("Input.dispatchMouseEvent", type="mouseMoved", x=5, y=300); time.sleep(.1)
        hover_gauge()
        # sampled from before it shows to after its fade: its place never changes once it is visible
        fr = cdp.js(f"window.__sample(async()=>{{}}, 700, ()=>({TIPBOX}))")
        shown = [x for x in fr if float(x["op"]) > 0]
        places = sorted(set(x["left"] for x in shown))   # (its top rises 2 px as it fades in, by design)
        b = cdp.js(TIPBOX)
        ok = b["gap"] >= 7.99 and b["top"] == 28 and (b["left"] == -8 if b["room"] else b["left"] < -8) and len(places) == 1 and float(b["op"]) == 1
        rows.append([scen, w, b])
        check(ok, f"bubble at {w} px ({scen}{'' if used is None else ', ' + str(used // 2000) + ' %'}): 28 px under the zone, "
                  f"{'its left edge 8 px left of it' if b['room'] else 'slid left'}, ≥ 8 px from the panel's right edge, placed before it shows (no move while it fades in)",
              {"box": b, "places": places})
        if scen == "jauge-titre-long" and w == 280 and CAPTURES:
            shot(os.path.join(CAPTURES, "jauge-A-survol-etroit.png"), "(()=>{const h=document.querySelector('.hd').getBoundingClientRect(),t=document.querySelector('.gauge .tip').getBoundingClientRect();return {left:h.left,top:h.top,width:h.width,height:Math.ceil(t.bottom-h.top+12)}})()", 4)
    # shown, then the panel narrower / its text longer: placed again, still ≥ 8 px from the edge
    load("jauge-titre-long", w=380)
    cdp.js(usage(4000)); time.sleep(.1)
    cdp.js("document.querySelector('.gauge').focus()"); time.sleep(.4)   # keyboard: the gauge keeps the bubble while the panel changes
    cdp.call("Emulation.setDeviceMetricsOverride", width=300, height=698, deviceScaleFactor=1, mobile=False); time.sleep(.3)
    b1 = cdp.js(TIPBOX)
    cdp.js("devHost.send({type:'hello',locale:'en',strings:{chat_cb_gauge_name:'Chat memory · {0}%',chat_cb_gauge_detail:'{0} / {1} · summarizes automatically at 100%'}});" + usage(6000)); time.sleep(.3)
    b2 = cdp.js(TIPBOX)
    check(b1["gap"] >= 7.99 and b1["top"] == 28 and float(b1["op"]) == 1 and b2["gap"] >= 7.99 and b2["top"] == 28 and float(b2["op"]) == 1,
          "bubble shown, then the panel narrowed and its text made longer: placed again, still ≥ 8 px from the right edge, 28 px under", [b1, b2])

    # ------------------------------------------------------------------ captures (enlarged header)
    if CAPTURES:
        for n in ("2", "50", "85"):
            load("jauge-" + n)
            shot(os.path.join(CAPTURES, f"jauge-A-{n}.png"), "document.querySelector('.hd').getBoundingClientRect()", 4)
        print("     captures:", CAPTURES)
finally:
    kill_tree(proc)
    srv.shutdown()

print(f"\n{count[0] - len(failures)} / {count[0]} checks passed")
if failures:
    print("FAILED:"); [print("  - " + f) for f in failures]
sys.exit(1 if failures else 0)
