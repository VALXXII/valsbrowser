"""The chat's model menu never changes while it is open (the owner, on the published version: it opened with one list of
models, then redrew itself in place with another — the agent's own list, read in the background or said by a session
that starts, reaching an open menu).

Now (assets/chat-panel/panel.js holdModelLists / releaseModelLists): while the menu is open, what a new state says about
models — each agent's list, the chosen model and agent, the efforts — waits; the menu, its sub-menus and the closed
button keep what they showed, not one node touched. It applies when the menu closes (the button then names the host's
choice: today's rule when the chosen model is not in the new list) and the next opening shows the new list. A choice the
user makes in the menu meanwhile wins over a held value.

Headless, no window: the panel (assets/chat-panel) in a headless Chromium (EdgeCore, the WebView2 runtime's, else Microsoft
Edge), driven over DevTools with a throw-away profile; pages served on 127.0.0.1; the fake host (dev-host.js) plays the
agents. Nothing touches the network, a real agent or a user profile.

  python -I tests/chat-panel/model_menu_hold.py [--edge <msedge.exe>]

Exit code 0 when every check passes. Before the fix the « held » checks fail (the open menu was rebuilt at once).
"""
import base64, glob, http.server, json, os, re, shutil, socket, struct, subprocess, sys, tempfile, threading, time, urllib.parse, urllib.request

sys.stdout.reconfigure(encoding="utf-8")
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
ASSETS = os.path.join(ROOT, "assets")
args = sys.argv[1:]
opt = lambda n, d=None: args[args.index(n) + 1] if n in args else d
PF86 = os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")
PF = os.environ.get("ProgramFiles", r"C:\Program Files")
EDGE = opt("--edge") or next(iter(
    sorted(glob.glob(os.path.join(os.environ.get("LOCALAPPDATA", ""), "Microsoft", "EdgeCore", "*", "msedge.exe"))
           + glob.glob(os.path.join(PF86, "Microsoft", "EdgeCore", "*", "msedge.exe")), reverse=True)
    + [p for p in (os.path.join(PF86, "Microsoft", "Edge", "Application", "msedge.exe"), os.path.join(PF, "Microsoft", "Edge", "Application", "msedge.exe")) if os.path.exists(p)]), None)

failures, count = [], [0]
def check(ok, name, detail=""):
    count[0] += 1
    print(("ok   " if ok else "FAIL ") + name + (" — " + str(detail)[:600] if detail and not ok else ""), flush=True)
    if not ok: failures.append(name)

# ------------------------------------------------------------------ static: every state goes through the hold
js = open(os.path.join(ASSETS, "chat-panel", "panel.js"), encoding="utf-8").read()
state_src = js[js.index("    state(m) {"):js.index("    layout(m) {")]
check("holdModelLists(m)" in state_src and state_src.index("holdModelLists(m)") < state_src.index("S.st[k] = m[k]"),
      "static: a state passes through holdModelLists before it is stored")
close_src = js[js.index("function closeMenu("):js.index("function place(")]
check("releaseModelLists()" in close_src, "static: closing a menu applies what the model menu held")

# ------------------------------------------------------------------ server, browser, DevTools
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
    def _head(self):
        b1, b2 = self._read(2); ln = b2 & 127
        if ln == 126: ln = struct.unpack(">H", self._read(2))[0]
        elif ln == 127: ln = struct.unpack(">Q", self._read(8))[0]
        return b1, ln
    def _frame(self):
        b1, ln = self._head(); op, data = b1 & 15, self._read(ln)
        while not (b1 & 0x80):   # continuation frames
            b1, ln = self._head(); data += self._read(ln)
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

def kill_tree(p):   # only the browser this test started, by its PID
    if not p: return
    subprocess.run(["taskkill", "/PID", str(p.pid), "/T", "/F"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) if os.name == "nt" else p.kill()
    try: p.wait(10)
    except Exception: pass

profile = tempfile.mkdtemp(prefix="chat-model-hold-")
proc = None
try:
    check(bool(EDGE and os.path.exists(EDGE)), "runtime: headless Chromium (EdgeCore or Edge) found", EDGE or "none")
    if not EDGE: raise SystemExit(1)
    proc = subprocess.Popen([EDGE, "--headless=new", "--disable-gpu", "--no-first-run", "--no-default-browser-check", "--disable-extensions", "--disable-sync",
                             "--disable-background-networking", "--disable-component-update", "--remote-debugging-port=0", "--user-data-dir=" + profile,
                             "--force-device-scale-factor=1", "--window-size=380,698", "about:blank"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    port_file = os.path.join(profile, "DevToolsActivePort")
    for _ in range(300):
        if os.path.exists(port_file) and open(port_file).read().strip(): break
        time.sleep(.1)
    port = open(port_file).read().split()[0]
    targets = json.load(urllib.request.urlopen(f"http://127.0.0.1:{port}/json/list"))
    cdp = Cdp([t for t in targets if t["type"] == "page"][0]["webSocketDebuggerUrl"])
    for d in ("Page", "Runtime", "Log"): cdp.call(d + ".enable")
    cdp.call("Emulation.setFocusEmulationEnabled", enabled=True)

    def load(name):
        w, h = (1200, 1400) if name.startswith("c-") else (380, 698)   # the bubble's window: transparent margin around it
        cdp.call("Emulation.setDeviceMetricsOverride", width=w, height=h, deviceScaleFactor=1, mobile=False)
        cdp.call("Emulation.setEmulatedMedia", features=[{"name": "prefers-reduced-motion", "value": "reduce"}])
        cdp.events.clear()
        cdp.call("Page.navigate", url=f"{BASE}/chat-panel/dev.html?scenario={urllib.parse.quote(name)}")
        ok = cdp.js("new Promise(r=>{const t0=performance.now();const f=()=>{if(window.__scenarioDone)r(true);else if(performance.now()-t0>15000)r(false);else setTimeout(f,20)};f()})")
        cdp.js("document.fonts.ready.then(()=>new Promise(r=>setTimeout(r,300)))")
        errs = [e for e in cdp.events if e["method"] == "Runtime.exceptionThrown" or (e["method"] == "Log.entryAdded" and e["params"]["entry"]["level"] == "error")]
        logs = cdp.js("(window.__posted||[]).filter(m=>m.type==='panel.log').map(m=>m.message)")
        check(ok and not errs and not logs, f"{name}: played without error", json.dumps([e["params"] for e in errs] + logs)[:400])
        return ok
    def errors_since():
        return [e["params"] for e in cdp.events if e["method"] == "Runtime.exceptionThrown" or (e["method"] == "Log.entryAdded" and e["params"]["entry"]["level"] == "error")]
    MENU = ".menu.models:not(.sub-menu)"
    def rows(sel=MENU):   # the menu's rows as the user reads them: « #Header », « · » (separator), a row's label
        return cdp.js("""(sel=>{const m=document.querySelector(sel);if(!m)return null;return Array.from(m.children).map(n=>n.classList.contains('mm-head')?'#'+n.querySelector('.mm-hn').textContent:n.classList.contains('sep')?'·':n.classList.contains('mi')?(n.querySelector('.lb')||n).textContent+(n.getAttribute('aria-checked')==='true'?' ✓':''):'?')})(""" + json.dumps(sel) + ")")
    button = lambda: cdp.js("(()=>{const b=document.querySelector('.model .m');return b?b.getAttribute('aria-label'):null})()")
    active = lambda: cdp.js("(()=>{const a=document.activeElement;return a?(a.getAttribute('aria-label')||(a.querySelector&&a.querySelector('.lb')?a.querySelector('.lb').textContent:a.textContent)).trim():''})()")
    def key(k):
        kc = {"ArrowDown": 40, "ArrowUp": 38, "Escape": 27}[k]
        cdp.call("Input.dispatchKeyEvent", type="rawKeyDown", key=k, code=k, windowsVirtualKeyCode=kc)
        cdp.call("Input.dispatchKeyEvent", type="keyUp", key=k, code=k, windowsVirtualKeyCode=kc)
        time.sleep(.1)
    def watch():   # every change to the open menus' rows from now on (the button is read by its label: it is re-rendered at each state)
        cdp.js("""(()=>{window.__mut=[];const o=new MutationObserver(r=>{for(const x of r)window.__mut.push((x.target.className||x.target.nodeName)+':'+x.type)});
          for(const n of document.querySelectorAll('.menu.models'))o.observe(n,{childList:true,subtree:true,characterData:true,attributes:true,attributeFilter:['aria-checked','aria-disabled','hidden']});
          for(const n of document.querySelectorAll('.menu.models'))n.__mark=1;window.__obs=o;return 1})()""")
    def mutations(): return cdp.js("window.__mut||[]")
    def push(state):   # the host's next state, as it sends one (a list read in the background, a session that starts)
        cdp.js("window.devHost.send(" + json.dumps(dict({"type": "state"}, **state)) + ")"); time.sleep(.3)
    def click_row(label, sel=".menu"):
        cdp.js(f"Array.from(document.querySelectorAll({json.dumps(sel + ' .mi')})).find(b=>(b.querySelector('.lb')||b).textContent==={json.dumps(label)}).click()"); time.sleep(.2)

    CLAUDE_NEW = [{"id": "opus-6", "label": "Opus 6"}, {"id": "sonnet-6", "label": "Sonnet 6", "isDefault": True}, {"id": "haiku-6", "label": "Haiku 6"}]
    CODEX_NEW = [{"id": "gpt-6.2-sol", "label": "6.2 Sol"}, {"id": "gpt-6.2-astra", "label": "6.2 Astra"}]
    def agents(claude_models, codex_models):
        return [{"id": "claude-code", "name": "Claude Code", "icon": "claude", "status": "ready", "detail": "Installé", "models": claude_models},
                {"id": "codex", "name": "Codex", "icon": "codex", "status": "ready", "detail": "Installé", "models": codex_models}]

    # ---------------------------------------------------------------- a new list while the menu is open: held, then applied
    # « 128-panneau-vide » / « c-128-bulle-vide »: the menu open in the panel and in the comment bubble, Sonnet 5.5 chosen.
    # The new state: other lists for both agents, and the chosen model the host names with them (Sonnet 5.5 is not in the
    # new list: the host's rule chose « Sonnet 6 »).
    for scen in ("128-panneau-vide", "c-128-bulle-vide"):
        load(scen)
        r0, b0 = rows(), button()
        cdp.js(f"Array.from(document.querySelectorAll('{MENU} .mi')).find(b=>b.querySelector('.lb').textContent==='Opus 5.5').focus()")
        a0 = active()
        watch(); cdp.events.clear()
        push({"agents": agents(CLAUDE_NEW, CODEX_NEW), "model": "sonnet-6"})
        r1, b1, mut = rows(), button(), mutations()
        same = cdp.js("!!(document.querySelector('.menu.models')||{}).__mark")
        check(r0 and "Sonnet 5.5 ✓" in r0 and r1 == r0 and same and not mut,
              f"{scen}: a new list while the menu is open — the open menu is not touched (same rows, same node, no change at all)", {"before": r0, "after": r1, "changes": mut[:8]})
        check(b1 == b0 and "Sonnet 5.5" in (b0 or ""), f"{scen}: the closed button keeps « Sonnet 5.5 » while the menu is open", [b0, b1])
        check(a0 == "Opus 5.5" and active() == "Opus 5.5", f"{scen}: the keyboard stays on « Opus 5.5 »", [a0, active()])
        # a second list while it is still open: still held (the last one wins at the closing)
        push({"agents": agents(CLAUDE_NEW + [{"id": "fable-6", "label": "Fable 6"}], CODEX_NEW), "model": "sonnet-6"})
        check(rows() == r0 and not mutations(), f"{scen}: a second list while it is still open — still not touched", rows())
        key("Escape")
        b2 = button()
        check(cdp.js(f"!document.querySelector('{MENU}')") and "Sonnet 6" in (b2 or ""),
              f"{scen}: closed — the button now names the host's choice in the new list (« Sonnet 6 »)", b2)
        cdp.js("document.querySelector('.model .m').click()"); time.sleep(.25)
        r3 = rows()
        check(r3 and r3[:5] == ["#Claude Code", "Opus 6", "Sonnet 6 ✓", "Haiku 6", "Fable 6"] and "#Codex" in r3 and "6.2 Sol" in r3 and "Opus 5.5" not in r3,
              f"{scen}: the next opening shows the new lists at once (the last one held)", r3)
        check(not errors_since(), f"{scen}: no error in the page", errors_since())

    # ---------------------------------------------------------------- the first opening, no list known yet
    # « 128-modeles-inconnus »: no agent said its models (#129: one row each, the model its agent will use). The agent's own
    # list arrives while the menu is open: held; the next opening shows it.
    load("128-modeles-inconnus")
    r0 = rows(); watch()
    push({"agents": agents(CLAUDE_NEW, CODEX_NEW), "model": None})
    check(rows() == r0 and not mutations(), "first opening: the agent's own list arriving is held, the menu shows what it opened with", [r0, rows(), mutations()[:8]])
    key("Escape"); cdp.js("document.querySelector('.model .m').click()"); time.sleep(.25)
    r1 = rows()
    check(r1 and "Opus 6" in r1 and "6.2 Sol" in r1 and "Modèle par défaut" not in r1, "first opening: the next opening shows the agents' own lists", r1)

    # ---------------------------------------------------------------- the user's choice wins over a held value
    # « 128-effort »: the panel's menu on its « ‹ Effort » view (Élevé chosen). A state naming another effort comes (held);
    # the user then picks « Faible »: the button names Faible, never the held level.
    load("128-effort")
    r0 = rows(); watch()
    push({"effort": "max", "efforts": [{"id": "low", "label": "Faible"}, {"id": "high", "label": "Élevé"}, {"id": "max", "label": "Max"}]})
    check(rows() == r0 and "Élevé ✓" in (r0 or []) and not mutations(), "effort view: a new effort list and level are held while it is open", [r0, rows()])
    cdp.js("window.__posted.length=0")
    click_row("Faible")
    posted = cdp.js("window.__posted.filter(m=>m.type==='setEffort').map(m=>m.id)")
    check(posted == ["low"] and "Faible" in (button() or ""), "effort view: the user's « Faible » wins over the held level (the host is told, the button names it)", [posted, button()])

    # ---------------------------------------------------------------- the menu closed: a new list applies at once
    load("128-panneau-vide")
    key("Escape")
    push({"agents": agents(CLAUDE_NEW, CODEX_NEW), "model": "haiku-6"})
    check("Haiku 6" in (button() or ""), "menu closed: a new state applies at once (nothing held)", button())
finally:
    try: srv.shutdown()
    except Exception: pass
    kill_tree(proc)
    shutil.rmtree(profile, ignore_errors=True)

print(f"\n{count[0] - len(failures)} / {count[0]} checks")
sys.exit(1 if failures else 0)
