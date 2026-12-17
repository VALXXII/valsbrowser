"""Compact chat B (Paper « Browser Design » › « 28 · Chat · actions regroupées » › « Proposition — Chat compact · B »;
values: design/chat-compact-b-paper-values.md) — headless, no window.

The panel (assets/chat-panel) in the WebView2 runtime's Chromium (EdgeCore), headless, driven over DevTools with a throw-away
profile, put in a kill-on-close job object; pages served on 127.0.0.1; the fake host (dev-host.js, scenarios « cb-* »)
replays the boards' own words. No network, no agent, no browser profile, no registry.

  python -I tests/chat-panel/compact_b.py [--edge <msedge.exe>] [--out build/chat-qa/compact-b] [--compare <folder>]

Checks: running state (the last 4 steps, « 8 étapes plus tôt » live, the running step, « Travaille… »), the Paper values
measured in the page, unfolding the older steps, running → done (the thread goes, the answer and one row of chips by type:
counts, +/− of the modified files, no chip for a type with nothing), each chip opens its own list (per-file +/−, « Voir les
changements » opens the existing view), one list at a time, the open chip closes it, keyboard and screen reader (buttons,
aria-expanded / aria-controls, names, the hover bubble on keyboard focus), motion (transform / opacity only, nothing in
reduced motion), hundreds of steps streamed (the thread keeps its rows, no full re-render), the browser's words
(`hello.strings`, English), undo. Renders of the three states at the artboard's size, next to the Paper export
(design/chat-compact-b-evidence/paper/), and a frame strip of a chip list opening and closing.
Exit code 0 when every check passes.
"""
import base64, glob, http.server, json, os, re, socket, struct, subprocess, sys, tempfile, threading, time, urllib.parse, urllib.request

sys.stdout.reconfigure(encoding="utf-8")
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
ASSETS = os.path.join(ROOT, "assets")
PAPER = os.path.join(ROOT, "design", "chat-compact-b-evidence", "paper")
args = sys.argv[1:]
opt = lambda n, d=None: args[args.index(n) + 1] if n in args else d
OUT = os.path.abspath(opt("--out", os.path.join(ROOT, "build", "chat-qa", "compact-b")))
COMPARE = opt("--compare")   # also write comparaison-*.png there
EDGE = opt("--edge") or next(iter(sorted(glob.glob(os.path.join(os.environ.get("LOCALAPPDATA", ""), "Microsoft", "EdgeCore", "*", "msedge.exe"))
                                         + glob.glob(os.path.join(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"), "Microsoft", "EdgeCore", "*", "msedge.exe")), reverse=True)), None)
os.environ["BROWSER_ANNOTATIONS_TEST"] = "1"
os.makedirs(OUT, exist_ok=True)

failures, count = [], [0]
def png_size(path):
    """(width, height) from a PNG's header, no Pillow: the checks that need a size run on every machine."""
    with open(path, "rb") as f: head = f.read(24)
    return struct.unpack(">II", head[16:24]) if head[:8] == b"\x89PNG\r\n\x1a\n" else None
def check(ok, name, detail=""):
    count[0] += 1
    print(("ok   " if ok else "FAIL ") + name + (" — " + json.dumps(detail, ensure_ascii=False)[:700] if not ok and detail != "" else ""))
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

# Paper (read with get_jsx / get_computed_styles, never from a screenshot): artboard panel heights per state
PANEL_H = {"en-cours": 497, "replie": 415, "deplie": 656}
RUN_ROWS = ["8 étapes plus tôt", "Les espacements sont écrits en dur. Je les remplace par les variables du thème.", "A modifié tokens.css  +6",
            "A modifié Form.module.css  +14 −11", "A modifié Field.tsx  +5 −4", "Modifie Checkout.tsx…"]
FILES = [["tokens.css", "+6", ""], ["Form.module.css", "+14", "−11"], ["Field.tsx", "+5", "−4"], ["Checkout.tsx", "+3", "−3"],
         ["Address.module.css", "+8", "−6"], ["Button.module.css", "+4", "−3"], ["breakpoints.css", "+8", "−4"]]
ANSWER = "C'est fait. Sous 640 px, le formulaire passe en une colonne et les champs gardent 16 px entre eux. Les marges suivent maintenant les variables du thème."

profile = tempfile.mkdtemp(prefix="chat-cb-qa-")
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

    def load(name, w=380, h=698, reduced=False, settle=.35):
        cdp.call("Emulation.setDeviceMetricsOverride", width=w, height=h, deviceScaleFactor=1, mobile=False)
        cdp.call("Emulation.setEmulatedMedia", features=[{"name": "prefers-reduced-motion", "value": "reduce" if reduced else "no-preference"}])
        cdp.events.clear()
        cdp.call("Page.navigate", url=f"{BASE}/chat-panel/dev.html?scenario={urllib.parse.quote(name)}")
        ok = cdp.js("new Promise(r=>{const t0=performance.now();const f=()=>{if(window.__scenarioDone)r(true);else if(performance.now()-t0>30000)r(false);else setTimeout(f,20)};f()})")
        cdp.js(f"document.fonts.ready.then(()=>new Promise(r=>setTimeout(r,{int(settle * 1000)})))")
        errs = [e for e in cdp.events if e["method"] == "Runtime.exceptionThrown" or (e["method"] == "Log.entryAdded" and e["params"]["entry"]["level"] == "error")]
        logs = cdp.js("(window.__posted||[]).filter(m=>m.type==='panel.log').map(m=>m.message)")
        check(ok and not errs and not logs, f"{name}: played without error", [e["params"] for e in errs] + logs)
        return ok
    def shot(name, clip=None):
        cdp.js("document.activeElement&&document.activeElement.blur&&document.activeElement.blur()"); time.sleep(.05)
        p = {"format": "png"}
        if clip: p["clip"] = dict(clip, scale=1)
        path = os.path.join(OUT, name + ".png")
        open(path, "wb").write(base64.b64decode(cdp.call("Page.captureScreenshot", **p)["data"]))
        return path
    rows = lambda: cdp.js("Array.from(document.querySelectorAll('.cb-thread > .cb-row:not(.cb-ghost):not([hidden])')).map(n=>n.querySelector('.cb-tx').textContent)")
    style = lambda sel, props: cdp.js(f"(()=>{{const n=document.querySelector({json.dumps(sel)});if(!n)return null;const c=getComputedStyle(n);return {json.dumps(props)}.map(p=>c.getPropertyValue(p))}})()")
    box = lambda sel: cdp.js(f"(()=>{{const n=document.querySelector({json.dumps(sel)});if(!n)return null;const b=n.getBoundingClientRect();return [Math.round(b.left*10)/10,Math.round(b.top*10)/10,Math.round(b.width*10)/10,Math.round(b.height*10)/10]}})()")
    posted = lambda t: cdp.js(f"window.__posted.filter(m=>m.type==={json.dumps(t)}).map(m=>{{const o=Object.assign({{}},m);delete o.v;return o}})")

    # ------------------------------------------------------------------ « En cours »
    load("cb-en-cours", h=PANEL_H["en-cours"])
    check(rows() == RUN_ROWS, "running: the last 4 steps (with the announcement between them), « 8 étapes plus tôt » above", rows())
    check(cdp.js("document.querySelector('.turn .meta').textContent") == "Sonnet 5.5 · Élevé", "running: the header line « Sonnet 5.5 · Élevé »")
    check(re.match(r"^Travaille… \d+ s$", cdp.js("document.querySelector('.turn .working').textContent") or "") is not None and cdp.js("document.querySelector('.turn .working').previousElementSibling.classList.contains('cb-thread') || !!document.querySelector('.cb-thread ~ .working')"),
          "running: « Travaille… N s » under the thread")
    check(cdp.js("!document.querySelector('.turn .steps:not([hidden]) .step, .turn .follow, .cb-chips')"), "running: no old step lines, no follow-up lines, no chips yet")
    check(cdp.js("document.querySelectorAll('.cb-row.cb-run .spin svg').length===1 && document.querySelectorAll('.cb-row.cb-done svg').length===3 && document.querySelectorAll('.cb-row.cb-say .cb-dot').length===1"),
          "running: one ring (the step running), three checks, one dot (the announcement)")
    # values (design/chat-compact-b-paper-values.md)
    v = {
        "thread": style(".cb-thread", ["row-gap", "position"]),
        "rail": style(".cb-rail", ["left", "top", "bottom", "width", "background-color", "position"]),
        "earlier": style(".cb-earlier", ["color", "font-size", "line-height", "column-gap"]),
        "chev": style(".cb-earlier .cb-chev", ["width", "height", "opacity", "transform"]),
        "mk": style(".cb-row.cb-done .cb-mk", ["width", "height", "background-color"]),
        "dot": style(".cb-dot", ["width", "height", "background-color", "border-top-left-radius"]),
        "say": style(".cb-row.cb-say", ["color", "font-size", "line-height", "align-items"]),
        "done": style(".cb-row.cb-done", ["color", "font-size", "line-height", "column-gap", "align-items"]),
        "check": style(".cb-row.cb-done .cb-mk svg", ["width", "height", "opacity"]),
        "run": style(".cb-row.cb-run", ["color"]),
        "plus": style(".cb-row .cb-p", ["color"]), "minus": style(".cb-row .cb-m", ["color"]),
        "turn": style(".turn", ["row-gap"]), "meta": style(".turn .meta", ["color", "font-size", "line-height"]),
    }
    exp = {
        "thread": ["6px", "relative"], "rail": ["5px", "9px", "9px", "1px", "rgba(255, 255, 255, 0.12)", "absolute"],
        "earlier": ["rgba(255, 255, 255, 0.4)", "13px", "18px", "8px"], "chev": ["11px", "11px", "0.45", "matrix(-1, 0, 0, -1, 0, 0)"],
        "mk": ["12px", "18px", "rgb(23, 23, 23)"], "dot": ["5px", "5px", "rgba(255, 255, 255, 0.3)", "3px"],
        "say": ["rgba(255, 255, 255, 0.7)", "13px", "18px", "start"], "done": ["rgba(255, 255, 255, 0.5)", "13px", "18px", "8px", "center"],
        "check": ["12px", "12px", "0.5"], "run": ["rgba(255, 255, 255, 0.8)"], "plus": ["rgb(127, 211, 154)"], "minus": ["rgb(255, 138, 128)"],
        "turn": ["10px"], "meta": ["rgba(255, 255, 255, 0.4)", "11px", "14px"],
    }
    bad = {k: [v[k], exp[k]] for k in exp if v[k] != exp[k]}
    check(not bad, "running: Paper values of the live thread (gaps, rail, marker, dot, colours, type, chevron)", bad)
    eh = box(".cb-earlier"); rh = box(".cb-row.cb-run")
    check(eh and eh[3] == 18 and rh and rh[3] == 18 and box(".cb-row.cb-say")[3] == 36, "running: rows 18 px, the announcement on two lines (36 px)", [eh, rh, box(".cb-row.cb-say")])
    check(cdp.js("document.querySelector('.cb-earlier').tagName==='BUTTON' && document.querySelector('.cb-earlier').getAttribute('aria-expanded')==='false' && document.querySelector('.cb-thread').getAttribute('role')==='list'"),
          "running: « 8 étapes plus tôt » is a button (aria-expanded), the thread a list")
    shot("en-cours", {"x": 0, "y": 0, "width": 380, "height": PANEL_H["en-cours"]})

    # count is live: two more tool steps (cas 5 · 4: a refused one becomes a grey row and still counts)
    cdp.js("devHost.send({type:'toolCallUpdate',id:'e3',status:'completed',diff:{path:'src/pages/Checkout.tsx',added:3,removed:3,lines:[]}});"
           "devHost.send({type:'toolCall',turnId:'t1',id:'n1',title:'Read a.css',kind:'read',status:'completed',locations:[{path:'src/a.css'}]});"
           "devHost.send({type:'toolCall',turnId:'t1',id:'n2',title:'Edit b.css',kind:'edit',status:'pending',locations:[{path:'src/b.css'}]})")
    time.sleep(.5)
    r2 = rows()
    check(r2[0] == "10 étapes plus tôt" and r2[-1] == "Modifie b.css…" and len(r2) == 5, "live: two more steps — « 10 étapes plus tôt », still 4 steps under it, the newest running", r2)
    cdp.js("devHost.send({type:'toolCallUpdate',id:'n2',status:'failed',refused:true})"); time.sleep(.4)
    r3 = rows()
    check(r3[0] == "10 étapes plus tôt" and r3[-1] == "Modification refusée · b.css" and cdp.js("(()=>{const n=document.querySelector('.cb-row.cb-refused');const v=n.querySelector('svg');return getComputedStyle(n).color==='rgba(255, 255, 255, 0.4)'&&getComputedStyle(v).opacity==='0.4'&&v.getAttribute('viewBox')==='0 0 112 112'})()"),
          "live (cas 5 · 4): a refused step stays, a grey row « Modification refusée · b.css » (« interdit » at 40 %, #FFFFFF66), counted in the thread", r3)

    # unfold the older steps (not drawn: all of them, in the same rows)
    load("cb-plus-tot-ouvert")
    ro = rows()
    check(ro == ["8 étapes plus tôt", "Je regarde d'abord comment le formulaire est construit.", "A lu Checkout.tsx", "A lu Form.module.css", "A lu Field.tsx", "A cherché « margin: 16px »", "A lu tokens.css",
                 "A cherché « *.module.css »", "A lu breakpoints.css", "A lu Address.module.css"] + RUN_ROWS[1:]
          and cdp.js("document.querySelector('.cb-earlier').getAttribute('aria-expanded')") == "true", "unfolded (cas 3): every older step, in order, the text searched quoted, aria-expanded true", ro)
    cdp.js("document.querySelector('.cb-earlier').click()"); time.sleep(.4)
    check(rows() == RUN_ROWS, "folded again: back to the last 4", rows())

    # ------------------------------------------------------------------ « Terminé · replié »
    load("cb-replie", h=PANEL_H["replie"])
    check(cdp.js("!document.querySelector('.cb-thread') && !document.querySelector('.turn .working')"), "done: the live thread and « Travaille… » are gone")
    check(cdp.js("document.querySelector('.turn .meta').textContent") == "Sonnet 5.5 · Élevé · 1 min 12 s", "done: « Sonnet 5.5 · Élevé · 1 min 12 s »", cdp.js("document.querySelector('.turn .meta').textContent"))
    texts = cdp.js("Array.from(document.querySelectorAll('.turn > .text')).map(n=>n.textContent)")
    check(texts == [ANSWER], "done: the answer alone (the announcements left with the thread)", texts)
    chips = cdp.js("Array.from(document.querySelectorAll('.cb-chip')).map(b=>[b.innerText.replace(/\\n/g,''),b.getAttribute('aria-label'),b.getAttribute('aria-expanded'),b.tagName])")
    check(chips == [["7 fichiers modifiés+48−31", "7 fichiers modifiés, 48 lignes ajoutées, 31 retirées", "false", "BUTTON"], ["6", "6 fichiers lus", "false", "BUTTON"],
                    ["2", "2 commandes", "false", "BUTTON"], ["2", "2 recherches", "false", "BUTTON"]],
          "done: one row of chips — « 7 fichiers modifiés +48 −31 » first, then 6 read, 2 commands, 2 searches (buttons, named, collapsed)", chips)
    check(cdp.js("!document.querySelector('.cb-list') && !document.querySelector('.turn .card4') && !document.querySelector('.cb-chip[aria-controls]')"), "done: no list open (no aria-controls to a missing list), no old « fichiers modifiés » bar")
    v = {
        "chips": style(".cb-chips", ["column-gap", "align-items"]),
        "chip": style(".cb-chip.cb-mod", ["height", "padding-left", "padding-right", "border-top-left-radius", "column-gap", "background-color"]),
        "chip2": style(".cb-chip:not(.cb-mod)", ["height", "background-color"]),
        "ic": style(".cb-chip .cb-ic", ["width", "height", "opacity"]),
        "lb": style(".cb-chip .cb-lb", ["color", "font-size", "line-height", "font-weight"]),
        "p": style(".cb-chip .cb-p", ["color", "font-size", "font-weight", "font-family"]), "m": style(".cb-chip .cb-m", ["color"]),
        "n": style(".cb-chip .cb-n", ["color", "font-size", "line-height", "font-weight"]),
        "ans": style(".turn > .text", ["color", "font-size", "line-height"]),
    }
    exp = {
        "chips": ["4px", "center"], "chip": ["28px", "8px", "8px", "6px", "6px", "rgb(31, 31, 31)"], "chip2": ["28px", "rgb(31, 31, 31)"],
        "ic": ["12px", "12px", "0.5"], "lb": ["rgb(255, 255, 255)", "12px", "16px", "500"], "p": ["rgb(127, 211, 154)", "12px", "400", v["lb"] and style(".cb-chip .cb-lb", ["font-family"])[0]],
        "m": ["rgb(255, 138, 128)"], "n": ["rgba(255, 255, 255, 0.8)", "12px", "16px", "500"], "ans": ["rgba(255, 255, 255, 0.9)", "14px", "20px"],
    }
    bad = {k: [v[k], exp[k]] for k in exp if v[k] != exp[k]}
    check(not bad, "done: Paper values of the chips (28 px, padding 8, radius 6, gap 6, #1F1F1F, icons 12 at 50 %, 12/16 type) and the answer", bad)
    print("     chip text widths:", cdp.js("Array.from(document.querySelectorAll('.cb-chip span:not([hidden])')).map(n=>[n.textContent,Math.round(n.getBoundingClientRect().width*100)/100])"))
    a, c = box(".turn > .text"), box(".cb-chips")
    widths = cdp.js("Array.from(document.querySelectorAll('.cb-chip')).map(b=>Math.round(b.getBoundingClientRect().width))")
    # Paper rounds each text box up to a whole pixel (« 6 » 7.16 → 8): the chips may be up to 1 px narrower here (same font, same values)
    check(a and c and round(c[1] - (a[1] + a[3])) == 12 and all(0 <= p - w <= 1 for p, w in zip([184, 42, 41, 41], widths)), "done: the chips 12 px under the answer; 184 / 42 / 41 / 41 px as on the board (± the board's whole-pixel text boxes)", [a, c, widths])
    shot("replie", {"x": 0, "y": 0, "width": 380, "height": PANEL_H["replie"]})
    # cas 2: the bubble — keyboard focus shows it at once, under the chip, centred, 4 px; C5 values
    cdp.js("document.querySelectorAll('.cb-chip')[1].focus({focusVisible:true})"); time.sleep(.3)
    tip = cdp.js("""(()=>{const b=document.querySelectorAll('.cb-chip')[1],t=document.getElementById('cb-tip');if(!t||t.hidden)return null;const r=b.getBoundingClientRect(),q=t.getBoundingClientRect(),c=getComputedStyle(t);
      return {text:t.textContent,top:Math.round(q.top-r.bottom),centre:Math.round((q.left+q.width/2)-(r.left+r.width/2)),h:q.height,bg:c.backgroundColor,border:c.borderTopColor,radius:c.borderTopLeftRadius,pad:c.paddingLeft,
        font:c.fontSize+'/'+c.lineHeight,color:c.color,shadow:c.boxShadow,ring:getComputedStyle(b).boxShadow,name:b.getAttribute('aria-label')}})()""")
    check(tip and tip["text"] == "6 fichiers lus" and tip["top"] == 4 and abs(tip["centre"]) <= 1 and tip["h"] == 28 and tip["bg"] == "rgb(23, 23, 23)" and tip["border"] == "rgba(255, 255, 255, 0.08)"
          and tip["radius"] == "6px" and tip["pad"] == "8px" and tip["font"] == "14px/20px" and tip["color"] == "rgba(255, 255, 255, 0.9)" and tip["shadow"] == "none"
          and tip["ring"] == "rgba(255, 255, 255, 0.5) 0px 0px 0px 1px inset" and tip["name"] == "6 fichiers lus",
          "cas 2: keyboard focus — the bubble « 6 fichiers lus » at once, 4 px under the chip, centred (C5: #171717, 28 px, padding 8, radius 6, 14/20 #FFFFFFE6, border #FFFFFF14, no shadow); the chip's inner ring 1 px white 50 %", tip)

    # ------------------------------------------------------------------ « Terminé · déplié »
    load("cb-deplie", h=PANEL_H["deplie"])
    lst = cdp.js("(()=>{const l=document.querySelector('.cb-list');if(!l)return null;return {id:l.id,rows:Array.from(l.querySelectorAll('.cb-file')).map(r=>[r.querySelector('.cb-fn').textContent,r.querySelectorAll('.cb-num')[0].textContent,r.querySelectorAll('.cb-num')[1].textContent]),"
                 "view:(l.querySelector('.cb-view')||{}).textContent,rule:!!l.querySelector('.cb-rule'),ctl:document.querySelector('.cb-chip.cb-mod').getAttribute('aria-controls'),exp:document.querySelector('.cb-chip.cb-mod').getAttribute('aria-expanded')}})()")
    check(lst and lst["rows"] == FILES and lst["view"] == "Voir les changements" and lst["rule"] and lst["ctl"] == lst["id"] and lst["exp"] == "true",
          "modified list: each file with its own +/− (a 0 leaves its column empty), a rule, « Voir les changements »; the chip aria-expanded / aria-controls", lst)
    v = {
        "chipOn": style(".cb-chip.cb-mod", ["background-color"]),
        "acts": style(".cb-acts", ["row-gap"]),
        "list": style(".cb-list", ["background-color", "border-top-left-radius", "padding-top", "padding-left"]),
        "row": style(".cb-file", ["height", "padding-left", "column-gap"]),
        "fn": style(".cb-fn", ["color", "font-size", "line-height"]),
        "num": style(".cb-num", ["width", "text-align", "font-size", "line-height"]),
        "rule": style(".cb-rule", ["height", "background-color"]),
        "view": style(".cb-view", ["height", "padding-left", "column-gap"]),
        "viewTx": style(".cb-view > span", ["color", "font-size", "line-height", "font-weight"]),
        "viewChev": style(".cb-view .cb-chev", ["width", "opacity", "transform"]),
    }
    exp = {
        "chipOn": ["rgb(51, 51, 51)"], "acts": ["4px"], "list": ["rgb(31, 31, 31)", "8px", "4px", "4px"], "row": ["28px", "8px", "8px"],
        "fn": ["rgba(255, 255, 255, 0.8)", "13px", "18px"], "num": ["28px", "right", "12px", "16px"], "rule": ["1px", "rgba(255, 255, 255, 0.06)"],
        "view": ["32px", "8px", "6px"], "viewTx": ["rgb(191, 191, 191)", "13px", "16px", "500"], "viewChev": ["11px", "0.45", "matrix(0, -1, 1, 0, 0, 0)"],
    }
    bad = {k: [v[k], exp[k]] for k in exp if v[k] != exp[k]}
    check(not bad, "modified list: Paper values (open chip #333, list #1F1F1F r8 p4, rows 28, 28 px columns, rule, 32 px link)", bad)
    lb = box(".cb-list")
    check(lb and lb[3] == 237, "modified list: 237 px high as on the board (7 × 28 + 1 + 32 + 8)", lb)
    shot("deplie", {"x": 0, "y": 0, "width": 380, "height": PANEL_H["deplie"]})
    # one list at a time; the open chip closes its own
    cdp.js("document.querySelectorAll('.cb-chip')[1].click()"); time.sleep(.4)
    st1 = cdp.js("[document.querySelectorAll('.cb-list:not(.cb-ghost)').length, Array.from(document.querySelectorAll('.cb-chip')).map(b=>b.getAttribute('aria-expanded')), Array.from(document.querySelectorAll('.cb-list:not(.cb-ghost) .cb-fn')).map(n=>n.textContent)]")
    st1 = cdp.js("[document.querySelectorAll('.cb-list:not(.cb-ghost)').length, Array.from(document.querySelectorAll('.cb-chip')).map(b=>b.getAttribute('aria-expanded')), Array.from(document.querySelectorAll('.cb-list:not(.cb-ghost) .cb-nm')).map(n=>n.textContent)]")
    check(st1[0] == 1 and st1[1] == ["false", "true", "false", "false"] and st1[2] == ["Checkout.tsx", "Form.module.css", "Field.tsx", "tokens.css", "breakpoints.css", "Address.module.css"],
          "one list at a time: « 6 » opens the files read (each once) and closes « modifiés »", st1)
    cdp.js("document.querySelectorAll('.cb-chip')[1].click()"); time.sleep(.4)
    st2 = cdp.js("[document.querySelectorAll('.cb-list').length, Array.from(document.querySelectorAll('.cb-chip')).map(b=>b.getAttribute('aria-expanded'))]")
    check(st2 == [0, ["false", "false", "false", "false"]], "the open chip closes its list", st2)
    # keyboard: Tab reaches the chips, Entrée / Espace open, the list's rows are reachable next
    cdp.js("document.querySelector('.cb-chip.cb-mod').focus()")
    cdp.call("Input.dispatchKeyEvent", type="keyDown", key="Enter", code="Enter", windowsVirtualKeyCode=13, text=chr(13)); cdp.call("Input.dispatchKeyEvent", type="keyUp", key="Enter", code="Enter", windowsVirtualKeyCode=13)
    time.sleep(.3)
    cdp.call("Input.dispatchKeyEvent", type="keyDown", key="Tab", code="Tab", windowsVirtualKeyCode=9); cdp.call("Input.dispatchKeyEvent", type="keyUp", key="Tab", code="Tab", windowsVirtualKeyCode=9)
    kb = cdp.js("[document.querySelector('.cb-chip.cb-mod').getAttribute('aria-expanded'), document.activeElement.className, document.activeElement.textContent]")
    check(kb[0] == "true" and kb[1] in ("cb-chip", "cb-file"), "keyboard: Entrée opens the list; Tab moves on (to the next chip, then the list's rows)", kb)
    tabs = []
    for _ in range(4):
        cdp.call("Input.dispatchKeyEvent", type="keyDown", key="Tab", code="Tab", windowsVirtualKeyCode=9); cdp.call("Input.dispatchKeyEvent", type="keyUp", key="Tab", code="Tab", windowsVirtualKeyCode=9)
        tabs.append(cdp.js("document.activeElement.className"))
    check("cb-file" in tabs, "keyboard: the list's rows are reachable with Tab", tabs)
    # per-file row and « Voir les changements » open the existing view
    cdp.js("window.__posted.length=0; document.querySelectorAll('.cb-file')[1].click()"); time.sleep(.3)
    vc = posted("checkpoint.viewChanges")
    check(vc == [{"type": "checkpoint.viewChanges", "turnId": "t1", "path": "src/styles/Form.module.css"}] and cdp.js("!document.getElementById('changes').hidden"), "a file row opens « Changements » at that file (existing view)", vc)
    cdp.js("document.querySelector('.chg-back').click()"); time.sleep(.2)
    cdp.js("window.__posted.length=0; document.querySelector('.cb-view').click()"); time.sleep(.3)
    vc = posted("checkpoint.viewChanges")
    check(vc == [{"type": "checkpoint.viewChanges", "turnId": "t1"}] and cdp.js("document.querySelector('#changes .chg-sub').textContent") == "7 fichiers · +48 −31",
          "« Voir les changements » opens the existing view, all files", [vc, cdp.js("(document.querySelector('#changes .chg-sub')||{}).textContent")])
    check(cdp.js("!!Array.from(document.querySelectorAll('#changes .btn-s')).find(b=>/Tout annuler/.test(b.textContent))"), "« Tout annuler » is still there, in the changes view")
    cdp.js("document.querySelector('.chg-back').click()"); time.sleep(.2)
    check(cdp.js("document.activeElement && document.activeElement.classList.contains('cb-view')"), "back from the view: the focus returns to « Voir les changements »")

    # a type with nothing: no chip; no changes at all: no « modifiés » chip
    load("cb-replie")
    cdp.js("devHost.send({type:'message.user',id:'u2',text:'Et le titre ?',at:new Date().toISOString(),elements:[]});devHost.send({type:'turn.start',turnId:'t2',model:'Sonnet 5.5',effort:'Élevé',agentId:'claude-code',at:new Date().toISOString()});"
           "devHost.send({type:'toolCall',turnId:'t2',id:'z1',title:'Read a.css',kind:'read',status:'completed',locations:[{path:'src/a.css'}]});"
           "devHost.send({type:'message.agentChunk',turnId:'t2',messageId:'z',text:'Rien à changer.'});devHost.send({type:'turn.end',turnId:'t2',stopReason:'end_turn',durationMs:4000,changes:[]})")
    time.sleep(.5)
    t2 = cdp.js("Array.from(document.querySelectorAll('.turn[data-turn=t2] .cb-chip')).map(b=>b.getAttribute('aria-label'))")
    check(t2 == ["1 fichier lu"], "a turn with 1 file read and nothing else: one chip « 1 fichier lu » (no empty chips, singular)", t2)

    # ------------------------------------------------------------------ live: the thread advancing, then the switch to done
    def nav(name, reduced=False):
        cdp.call("Emulation.setDeviceMetricsOverride", width=380, height=698, deviceScaleFactor=1, mobile=False)
        cdp.call("Emulation.setEmulatedMedia", features=[{"name": "prefers-reduced-motion", "value": "reduce" if reduced else "no-preference"}])
        cdp.call("Page.navigate", url=f"{BASE}/chat-panel/dev.html?scenario={name}")
        cdp.js("new Promise(r=>{const f=()=>{if(document.querySelector('.turn'))r(true);else setTimeout(f,5)};f()})")
    load("cb-direct", settle=.1)
    samples = cdp.js("new Promise(r=>{const out=[];const t0=performance.now();const f=()=>{out.push(document.querySelectorAll('.cb-thread > .cb-row:not(.cb-ghost)').length);if(document.querySelector('.cb-chips')||performance.now()-t0>9000)r(out);else requestAnimationFrame(f)};f()})")
    end = cdp.js("[!!document.querySelector('.cb-chips'), document.querySelectorAll('.cb-chip').length]")
    check(end == [True, 4], "live (cb-direct): the turn ends with its chips", end)
    nav("cb-direct")
    seen = cdp.js("""new Promise(r=>{let max=0,earlier=new Set(),anim=new Set();const t0=performance.now();const f=()=>{const n=document.querySelectorAll('.cb-thread > .cb-row:not(.cb-ghost):not(.cb-earlier)').length;max=Math.max(max,n);
      const e=document.querySelector('.cb-earlier');if(e&&!e.hidden)earlier.add(e.textContent);
      for(const a of document.getAnimations()){if(a.animationName==='shimmer'||a.animationName==='spin')continue;if(a.effect&&a.effect.getKeyframes)for(const k of a.effect.getKeyframes())for(const p of Object.keys(k))if(!['offset','easing','composite','computedOffset'].includes(p))anim.add(p)}
      if(document.querySelector('.cb-chips')||performance.now()-t0>12000)r({max,earlier:[...earlier],props:[...anim]});else requestAnimationFrame(f)};f()})""")
    check(seen["max"] <= 6 and "1 étape plus tôt" in seen["earlier"] and "8 étapes plus tôt" in seen["earlier"], "live: never more than 4 steps (+ words) in the thread, « N étapes plus tôt » counts up", seen)
    check(seen["props"] and set(seen["props"]) <= {"transform", "opacity"}, "live: every animation of B moves transform / opacity only (no height, no layout per frame; the existing ring and « Travaille… » shimmer aside)", seen["props"])
    time.sleep(.6)
    check(cdp.js("!document.querySelector('.cb-ghost') && !document.querySelector('.cb-thread')") and cdp.js("document.querySelector('.turn').classList.contains('live')") is False,
          "live: after the switch, the ghosts are gone and the turn is no longer « live »")
    # the frame strip of a list opening and closing: each animation frozen, then stepped through 0 → 100 % of its time
    load("cb-replie")
    frames = []
    for phase in ("ouvre", "ferme"):
        cdp.js("document.querySelector('.cb-chip.cb-mod').click(); window.__an=document.getAnimations().filter(a=>a.animationName!=='spin'&&a.animationName!=='shimmer'&&!a.transitionProperty); window.__an.forEach(a=>a.pause()); window.__an.length")
        for i in range(6):
            cdp.js(f"window.__an.forEach(a=>{{const e=a.effect.getComputedTiming().endTime;a.currentTime=e*{i}/5}})")
            frames.append(shot(f"anim-{phase}-{i}", {"x": 0, "y": 150, "width": 380, "height": 548}))
        cdp.js("window.__an.forEach(a=>a.finish())"); time.sleep(.5)
    try:
        from PIL import Image
        ims = [Image.open(f) for f in frames]
        strip = Image.new("RGB", (sum(i.width for i in ims[:6]) + 5 * 8, ims[0].height * 2 + 8), (255, 0, 255))
        for k, im in enumerate(ims):
            strip.paste(im, ((k % 6) * (im.width + 8), (k // 6) * (im.height + 8)))
        strip.save(os.path.join(OUT, "animation-liste.png"))
        if COMPARE: strip.save(os.path.join(COMPARE, "animation-liste-images.png"))
    except Exception as e:
        print("     NOTE: frame strip animation-liste.png not written (" + type(e).__name__ + ": Pillow needed); no check depends on it")
    # reduced motion: nothing slides
    load("cb-replie", reduced=True)
    cdp.js("document.querySelector('.cb-chip.cb-mod').click()")
    ra = cdp.js("document.getAnimations().filter(a=>!(a.transitionProperty&&['background-color','color'].includes(a.transitionProperty))).map(a=>(a.animationName||a.transitionProperty||'waapi')+':'+(a.effect&&a.effect.target?a.effect.target.className:''))")
    check(ra == [] and cdp.js("!!document.querySelector('.cb-list')"), "reduced motion: the list opens at once, no animation", ra)
    nav("cb-direct", reduced=True)
    rm = cdp.js("new Promise(r=>{let n=0;const t0=performance.now();const f=()=>{n=Math.max(n,document.getAnimations().filter(a=>a.animationName!=='spin'&&a.effect&&a.effect.getKeyframes().some(k=>'transform' in k)).length);if(document.querySelector('.cb-chips')||performance.now()-t0>12000)r(n);else requestAnimationFrame(f)};f()})")
    check(rm == 0, "reduced motion: the live thread and the switch to done move nothing", rm)

    # ------------------------------------------------------------------ hundreds of steps, streamed
    load("cb-600")
    perf = cdp.js("""new Promise(r=>{const t0=performance.now();let sent=0,frames=[],last=performance.now(),mut=0;
      const mo=new MutationObserver(l=>{for(const m of l)mut+=m.addedNodes.length});mo.observe(document.querySelector('.cb-thread')||document.body,{childList:true,subtree:true});
      const step=()=>{for(let k=0;k<6&&sent<600;k++,sent++){devHost.send({type:'toolCall',turnId:'t1',id:'b'+sent,title:'Read f'+sent+'.css',kind:sent%3?'read':'edit',status:'in_progress',locations:[{path:'src/f'+sent+'.css'}]});
          devHost.send({type:'toolCallUpdate',id:'b'+sent,status:'completed',diff:{path:'src/f'+sent+'.css',added:1,removed:0,lines:[]}})}
        const now=performance.now();frames.push(now-last);last=now;
        if(sent<600)requestAnimationFrame(step);else setTimeout(()=>{mo.disconnect();frames.sort((a,b)=>a-b);r({ms:Math.round(performance.now()-t0),p95:Math.round(frames[Math.floor(frames.length*.95)]),
          rows:document.querySelectorAll('.cb-thread > .cb-row:not(.cb-ghost)').length,earlier:document.querySelector('.cb-earlier').textContent,mut,nodes:document.querySelectorAll('.cb-thread *').length})},400)};requestAnimationFrame(step)})""")
    check(perf["rows"] == 5 and perf["earlier"] == "596 étapes plus tôt" and perf["nodes"] < 60, "600 steps streamed (2 events each, 6 steps a frame): the thread keeps 1 + 4 rows, « 596 étapes plus tôt »", perf)
    check(perf["p95"] <= 50 and perf["mut"] < 4000, "600 steps: frames stay short (p95 ≤ 50 ms headless) and the DOM only gets the new rows (no full re-render)", perf)
    cdp.js("document.querySelector('.cb-earlier').click()"); time.sleep(.6)
    check(cdp.js("document.querySelectorAll('.cb-thread > .cb-row:not(.cb-ghost)').length") == 601, "600 steps: unfolding shows them all (1 + 600 rows)", cdp.js("document.querySelectorAll('.cb-thread > .cb-row').length"))

    # ------------------------------------------------------------------ the browser's words: English
    load("cb-en")
    en = cdp.js("[Array.from(document.querySelectorAll('.cb-chip')).map(b=>b.getAttribute('aria-label')), (document.querySelector('.cb-view')||{}).textContent, document.querySelector('.cb-chip.cb-mod .cb-lb').textContent]")
    check(en[0][1:] == ["6 files read", "2 commands", "2 searches"] and en[1] == "View changes" and en[2] == "7 files changed", "English (hello.strings): the chips, their names and « View changes »", en)
    shot("en")
    # undo (not drawn): the modified chip says it, its list closes and stays closed
    load("cb-annule")
    un = cdp.js("(()=>{const b=document.querySelector('.cb-chip.cb-mod');return [b.textContent,b.getAttribute('aria-disabled'),b.classList.contains('undone')]})()")
    check(un == ["Modifications annulées", "true", True], "after « Tout annuler »: the chip reads « Modifications annulées »", un)
    cdp.js("document.querySelector('.cb-chip.cb-mod').click()"); time.sleep(.3)
    check(cdp.js("!document.querySelector('.cb-list')"), "after « Tout annuler »: the chip no longer opens a list")
    # the comment-mode bubble is not touched by B
    load("c-3-historique", 1200, 1400)
    check(cdp.js("!document.querySelector('.cb-thread, .cb-chips') && !!document.querySelector('.bt-bar')"), "comment bubble: unchanged (no compact thread, its own « fichier modifié » bar)")

    # ================================================================== round 2 · the 11 cases Designer drew (« … B · cas 1a » to « … cas 11 »)
    CAS = os.path.join(PAPER, "cas")
    cas_shots = {}
    def turn_shot(name, paper_png, full=False):
        """The turn's zone at the artboard's size: from 16 px above the turn's top (the board's padding), 380 wide."""
        ps = png_size(os.path.join(CAS, paper_png)) if os.path.exists(os.path.join(CAS, paper_png)) else None
        ph = ps[1] if ps else 300
        if full: clip = {"x": 0, "y": 0, "width": 380, "height": ph}
        else:
            top = cdp.js("(()=>{const t=document.querySelector('.turn[data-turn=t1]')||document.querySelector('.turn');return Math.max(0,Math.round(t.getBoundingClientRect().top)-16)})()")
            clip = {"x": 0, "y": top, "width": 380, "height": ph}
        cas_shots[name] = (shot("cas-" + name, clip), paper_png)
    def hover(sel, ms=0.2):
        c = cdp.js(f"(()=>{{const n=document.querySelector({json.dumps(sel)});if(!n)return null;const r=n.getBoundingClientRect();return [r.left+r.width/2,r.top+r.height/2]}})()")
        if c: cdp.call("Input.dispatchMouseEvent", type="mouseMoved", x=c[0], y=c[1]); time.sleep(ms)
        return c
    def unhover(): cdp.call("Input.dispatchMouseEvent", type="mouseMoved", x=5, y=5); time.sleep(.2)
    vis = lambda sel: cdp.js(f"(()=>{{const n=document.querySelector({json.dumps(sel)});return !!n&&!n.hidden&&n.getClientRects().length>0}})()")
    tipNow = lambda: cdp.js("(()=>{const t=document.getElementById('cb-tip');return t&&!t.hidden&&t.classList.contains('on')?t.textContent:null})()")

    # cas 1a · files read: name + folder; annotations apart under a rule, outside the count
    load("cb-cas-1a", h=700)
    r1a = cdp.js("""(()=>{const l=document.querySelector('.cb-list');const rows=Array.from(l.querySelectorAll('.cb-item:not(.cb-notes)')).map(r=>[r.querySelector('.cb-nm').textContent,(r.querySelector('.cb-dir')||{}).textContent||'']);
      const n=l.querySelector('.cb-notes');const c=(s)=>{const e=l.querySelector(s);if(!e)return null;const k=getComputedStyle(e);return [k.color,k.fontSize,k.lineHeight]};
      return {rows,notes:n?[n.querySelector('.cb-nt').textContent,(n.querySelector('.cb-dir')||{}).textContent,n.getBoundingClientRect().height]:null,rule:!!l.querySelector('.cb-rule'),h:l.getBoundingClientRect().height,
        dir:c('.cb-dir'),nt:c('.cb-nt'),name:c('.cb-nm'),buttons:l.querySelectorAll('button').length,chip:document.querySelector('.cb-chip[data-cb=read]').getAttribute('aria-label'),n:document.querySelector('.cb-chip[data-cb=read]').innerText}})()""")
    check(r1a["rows"] == [["Checkout.tsx", "src/pages/checkout"], ["Form.module.css", "src/components/form"], ["Field.tsx", "src/components/form"], ["tokens.css", "src/styles"], ["breakpoints.css", "src/styles"],
                          ["Address.module.css", "src/components/checkout/shipping-address/fields"]] and r1a["notes"] and r1a["notes"][0] == "2 annotations" and r1a["notes"][2] == 32 and r1a["rule"]
          and r1a["n"] == "6" and r1a["chip"] == "6 fichiers lus · 2 annotations" and r1a["buttons"] == 0 and r1a["h"] == 6 * 28 + 1 + 32 + 8,
          "cas 1a: each file read with its folder in grey; « 2 annotations » apart under a rule (32 px), not in the « 6 »; « 6 fichiers lus · 2 annotations »; nothing to click; 209 px", r1a)
    check(r1a["notes"] and r1a["notes"][1] is None, "cas 12: « 2 annotations » alone — no page nor site after it (the browser is not told where they were read)", r1a["notes"])
    check(r1a["dir"] == ["rgba(255, 255, 255, 0.4)", "12px", "16px"] and (r1a["nt"] or [None])[0] == "rgba(255, 255, 255, 0.6)" and r1a["name"] == ["rgba(255, 255, 255, 0.8)", "13px", "18px"],
          "cas 1a: values — name 13/18 #FFFFFFCC, folder 12/16 #FFFFFF66, « N annotations » #FFFFFF99", [r1a["name"], r1a["dir"], r1a["nt"]])
    turn_shot("1a-lus-annotations", "1a-lus-annotations.png")

    # cas 1a with the host's real messages (our list / get are kind « other », the ids read in « notesRead »): the « lus » chip
    # counts each annotation once, after the end of the turn. Before the fix the host's message gave no annotation at all.
    chipOf = lambda: cdp.js("(()=>{const b=document.querySelector('.cb-chip[data-cb=read]');return b?[b.getAttribute('aria-label'),b.innerText]:null})()")
    listOf = lambda: cdp.js("(()=>{const l=document.querySelector('.cb-list');if(!l)return null;return {files:l.querySelectorAll('.cb-item:not(.cb-notes):not(.cb-notefail)').length,notes:Array.from(l.querySelectorAll('.cb-notes .cb-nt')).map(n=>n.textContent)}})()")
    load("cb-notes-direct", h=700); time.sleep(.4)
    dchip = chipOf(); hover(".cb-chip[data-cb=read]", .9); dtip = tipNow(); unhover()
    cdp.js("(document.querySelector('.cb-chip[data-cb=read]')||{click(){}}).click()"); time.sleep(.3); dlist = listOf()
    check(dchip and dchip[0] == "2 annotations lues" and dchip[1].strip() == "2" and dtip == "2 annotations lues" and dlist == {"files": 0, "notes": ["2 annotations"]},
          "cas 1a (host's real messages, live then turn end): a list of 2 then a get of one of them — chip « 2 annotations lues », bubble the same, its list the one row « 2 annotations »", [dchip, dtip, dlist])
    load("cb-notes-liste-get", h=700)
    lg = [chipOf(), listOf()]
    check(lg[0] and lg[0][0] == "1 fichier lu · 2 annotations · 1 échec" and lg[1] == {"files": 1, "notes": ["2 annotations"]},
          "cas 1a: list + get of the same annotation counts once; refused, stopped, unfinished reads and « aucune annotation » count nothing; the failed get is « 1 échec » (cas 14), never in the number", lg)
    load("cb-notes-seules", h=700)
    so = [chipOf(), listOf()]
    check(so[0] and so[0][0] == "2 annotations lues" and so[0][1].strip() == "2" and so[1] == {"files": 0, "notes": ["2 annotations"]},
          "cas 1a: annotations only — the chip says « 2 », its list has only that row", so)
    load("cb-notes-seules-sans-modif", h=700)
    sm = [chipOf(), listOf()]
    check(sm[0] and sm[0][0] == "2 annotations lues" and "2" in sm[0][1] and sm[1] == {"files": 0, "notes": ["2 annotations"]},
          "cas 1a + cas 8: annotations only and no modified file — the chip with its words, its list only the annotations row", sm)
    load("cb-notes-aucune", h=700)
    check(chipOf() is None, "cas 1a: « aucune annotation » (0) makes no chip", chipOf())
    load("cb-notes-ancienne", h=700)
    an = chipOf()
    check(an and an[0] == "1 fichier lu", "cas 1a: a conversation saved before « notesRead » opens with the file chip only, never a false number of annotations", an)
    # cas 14 for annotations (Chief, 17 Dec 2026): a list / get of ours that failed shows as a failed file read does — counted in
    # « échec », its row marked under the annotations (its step's words), its bubble « Lecture en échec · … »; before: in no chip
    nfail = lambda: cdp.js("(()=>{const l=document.querySelector('.cb-list');return l?Array.from(l.querySelectorAll('.cb-notefail')).map(r=>[r.querySelector('.cb-nm').dataset.full,r.getAttribute('aria-label'),r.classList.contains('cb-failed'),(r.querySelector('.cb-state')||{}).textContent||'']):null})()")
    load("cb-notes-echec", h=700)
    ne = [chipOf(), listOf(), nfail()]
    check(ne[0] and ne[0][0] == "1 fichier lu · 2 annotations · 2 échecs" and ne[1] == {"files": 1, "notes": ["2 annotations"]} and ne[2] and [r[0] for r in ne[2]] == ["Lire les annotations en attente de ce site", "Ouvrir l'annotation « Titre »"]
          and all(r[2] and r[1].endswith(", échec") for r in ne[2]),
          "cas 14 · annotations: a failed list and a failed get — « 2 échecs » in the chip, two marked rows under « 2 annotations », in the step's words", ne)
    load("cb-notes-echec-seul", h=700)
    es = chipOf(); cdp.js("document.querySelector('.cb-chip[data-cb=read]').focus({focusVisible:true})"); time.sleep(.25); estip = tipNow(); cdp.js("document.activeElement.blur()")
    check(es and es[0] == "Lecture en échec · Lire les annotations en attente de ce site" and es[1].strip() == "1 échec" and estip and estip.startswith("Lecture en échec · Lire les annotations") and (estip == es[0] or estip.endswith("…")),
          "cas 14 · annotations: a failed list alone — « 1 échec » in red, its bubble « Lecture en échec · Lire les annotations… » (cut at its end when too long, as a command)", [es, estip])

    # ================================================================== cas 15 · the chip of finished annotations (Designer, 17 Dec 2026)
    ann = lambda: cdp.js("""(()=>{const b=document.querySelector('.cb-chip[data-cb=ann]');if(!b)return null;const c=getComputedStyle(b),ic=b.querySelector('svg'),n=b.querySelector('.cb-n'),lf=b.querySelector('.cb-left');
      const f=(e)=>{if(!e)return null;const k=getComputedStyle(e);return [e.textContent,k.fontSize+'/'+k.lineHeight,k.fontWeight,k.color]};
      return {order:Array.from(document.querySelectorAll('.cb-chip')).map(x=>x.dataset.cb),label:b.getAttribute('aria-label'),exp:b.getAttribute('aria-expanded'),h:b.getBoundingClientRect().height,pad:c.paddingLeft+' '+c.paddingRight,rad:c.borderTopLeftRadius,gap:c.columnGap,bg:c.backgroundColor,
        icon:ic?[ic.getBoundingClientRect().width,getComputedStyle(ic).opacity,(ic.querySelector('path')||{getAttribute(){return ''}}).getAttribute('d').slice(0,12)]:null,n:f(n),left:f(lf),text:b.textContent}})()""")
    annList = lambda: cdp.js("""(()=>{const l=document.querySelector('.cb-list');if(!l)return null;const rows=Array.from(l.querySelectorAll('.cb-ann'));const k=(e)=>getComputedStyle(e);
      return {rows:rows.map(r=>({left:r.classList.contains('cb-annleft'),note:r.querySelector('.cb-fn').textContent,why:(r.querySelector('.cb-annwhy')||{}).textContent||null,label:r.getAttribute('aria-label'),tag:r.tagName,h:Math.round(r.getBoundingClientRect().height),
          pad:k(r).paddingTop+' '+k(r).paddingLeft,align:k(r).alignItems,ic:Math.round(r.querySelector('.cb-annic').getBoundingClientRect().height),noteFont:k(r.querySelector('.cb-fn')).fontSize+'/'+k(r.querySelector('.cb-fn')).lineHeight+' '+k(r.querySelector('.cb-fn')).color,
          whyFont:r.querySelector('.cb-annwhy')?k(r.querySelector('.cb-annwhy')).fontSize+'/'+k(r.querySelector('.cb-annwhy')).lineHeight+' '+k(r.querySelector('.cb-annwhy')).color:null})),
        rule:(()=>{const u=l.querySelector('.cb-annrule');return u?[k(u).marginTop,k(u).marginBottom,k(u).height,k(u).backgroundColor]:null})(),bg:k(l).backgroundColor,rad:k(l).borderTopLeftRadius,padL:k(l).paddingLeft,in:l.classList.contains('cb-in'),anim:k(l).animationName,role:l.getAttribute('role')}})()""")
    load("cb-cas-15", h=700)
    a0 = ann(); hover(".cb-chip[data-cb=ann]", .9); a0tip = tipNow(); unhover()
    check(a0 and a0["order"] == ["mod", "read", "find", "ann"] and a0["label"] == "2 annotations terminées · 1 non traitée" and a0["exp"] == "false" and a0tip == a0["label"],
          "cas 15 · closed: the chip comes last; its name and its bubble « 2 annotations terminées · 1 non traitée », folded", [a0, a0tip])
    check(a0 and a0["h"] == 28 and a0["pad"] == "8px 8px" and a0["rad"] == "6px" and a0["gap"] == "6px" and a0["bg"] == "rgb(31, 31, 31)" and a0["icon"] and a0["icon"][0] == 12 and a0["icon"][1] == "0.5" and a0["icon"][2] == "M232.49,80.4"
          and a0["n"] == ["2", "12px/16px", "500", "rgba(255, 255, 255, 0.8)"] and a0["left"] == ["· 1 non traitée", "12px/16px", "400", "rgba(255, 255, 255, 0.5)"],
          "cas 15 · closed, the values: 28 high, 0 8, radius 6, gap 6, #1F1F1F; the check 12 px at 50 %; « 2 » 12/16 500 #FFFFFFCC; « · 1 non traitée » 12/16 400 #FFFFFF80", a0)
    load("cb-cas-15-liste", h=700)
    a1 = ann(); l1 = annList()
    turn_shot("15-annotations-terminees", "15-annotations-terminees.png")
    check(a1 and a1["exp"] == "true" and a1["bg"] == "rgb(51, 51, 51)" and l1 and [r["note"] for r in l1["rows"]] == ["Aligne le bouton à droite", "Titre sur une seule ligne", "Agrandis le logo"]
          and [r["left"] for r in l1["rows"]] == [False, False, True] and l1["rows"][2]["why"] == "non traitée · introuvable dans le code" and l1["rows"][2]["label"] == "Agrandis le logo, non traitée · introuvable dans le code",
          "cas 15 · open: done first, then under a rule the one given back with « non traitée · introuvable dans le code » (the reason, its first letter lowered)", [a1, l1])
    check(l1 and l1["bg"] == "rgb(31, 31, 31)" and l1["rad"] == "8px" and l1["padL"] == "4px" and l1["rule"] == ["4px", "4px", "1px", "rgba(255, 255, 255, 0.06)"] and l1["role"] == "group"
          and all(r["tag"] == "BUTTON" for r in l1["rows"]) and [r["h"] for r in l1["rows"][:2]] == [28, 28] and l1["rows"][0]["noteFont"] == "13px/18px rgba(255, 255, 255, 0.8)"
          and l1["rows"][2]["pad"] == "5px 8px" and l1["rows"][2]["align"] in ("flex-start", "flow-start") and l1["rows"][2]["ic"] == 18 and l1["rows"][2]["whyFont"] == "12px/16px rgba(255, 255, 255, 0.4)" and l1["rows"][2]["h"] == 5 + 18 + 2 + 16 + 5,
          "cas 15 · the list's values: #1F1F1F radius 8 padding 4; rows 28; the rule 1 px #FFFFFF0F 4 above and under; the given-back row 5 8, at the top, the arrow in 18, its reason 12/16 #FFFFFF66 2 under the note", l1)
    check(l1 and l1["in"] and l1["anim"] == "drop", "cas 15 · the list opens with the other lists' motion (cb-in, « drop »), nothing new", l1 and [l1["in"], l1["anim"]])
    cdp.js("document.querySelectorAll('.cb-list .cb-annleft')[0].focus({focusVisible:true})"); time.sleep(.25); t1 = tipNow(); cdp.js("document.activeElement.blur()")
    check(t1 == "Non traitée : introuvable dans le code. Elle reste en attente et reviendra au prochain lot.", "cas 15 · the given-back row's bubble « Non traitée : <raison>. Elle reste en attente et reviendra au prochain lot. »", t1)
    cdp.js("window.__posted.length=0; document.querySelectorAll('.cb-list .cb-ann')[1].click()"); time.sleep(.2)
    check(posted("annotation.show") == [{"type": "annotation.show", "id": "ann_t2m6ra4qx7wz3kc5ne2hu6dy4f"}], "cas 15 · a click on a row asks the host to show it on the page (« annotation.show » with its id)", posted("annotation.show"))
    # keyboard: the chip opens with Entrée, Tab goes into its list, Entrée on a row shows it; the chip again closes it
    load("cb-cas-15", h=700)
    cdp.js("window.__posted.length=0; document.querySelector('.cb-chip[data-cb=ann]').focus({focusVisible:true})"); time.sleep(.1)
    cdp.call("Input.dispatchKeyEvent", type="keyDown", key="Enter", code="Enter", windowsVirtualKeyCode=13, text=chr(13)); cdp.call("Input.dispatchKeyEvent", type="keyUp", key="Enter", code="Enter", windowsVirtualKeyCode=13); time.sleep(.35)
    k1 = cdp.js("[document.querySelector('.cb-chip[data-cb=ann]').getAttribute('aria-expanded'), !!document.querySelector('.cb-list .cb-ann'), document.querySelector('.cb-chip[data-cb=ann]').getAttribute('aria-controls')===(document.querySelector('.cb-list')||{}).id]")
    cdp.call("Input.dispatchKeyEvent", type="keyDown", key="Tab", code="Tab", windowsVirtualKeyCode=9); cdp.call("Input.dispatchKeyEvent", type="keyUp", key="Tab", code="Tab", windowsVirtualKeyCode=9); time.sleep(.1)
    k2 = cdp.js("(document.activeElement.querySelector('.cb-fn')||{}).textContent||null")
    cdp.call("Input.dispatchKeyEvent", type="keyDown", key="Enter", code="Enter", windowsVirtualKeyCode=13, text=chr(13)); cdp.call("Input.dispatchKeyEvent", type="keyUp", key="Enter", code="Enter", windowsVirtualKeyCode=13); time.sleep(.2)
    k3 = [m["id"] for m in posted("annotation.show")]
    check(k1 == ["true", True, True] and k2 == "Aligne le bouton à droite" and k3 == ["ann_p4ya2kq7wm3zt6hc5nr2vd4bx"],
          "cas 15 · keyboard: Entrée opens the chip's list (aria-expanded, aria-controls), Tab reaches its first row, Entrée shows it", [k1, k2, k3])
    # given back only: the return arrow, « 1 non traitée », its bubble and name « 1 annotation non traitée »; « tour arrêté »
    load("cb-cas-15-rendues", h=700)
    a2 = ann(); l2 = annList()
    check(a2 and a2["icon"] and a2["icon"][2] == "M236,144a68." and a2["n"] is None and a2["left"] and a2["left"][0] == "1 non traitée" and a2["label"] == "1 annotation non traitée"
          and l2 and [(r["note"], r["why"]) for r in l2["rows"]] == [("Agrandis le logo", "non traitée · tour arrêté")] and l2["rule"] is None,
          "cas 15 · given back only: the return arrow and « 1 non traitée »; a stopped turn's line « non traitée · tour arrêté », no rule", [a2, l2])
    # Designer's section 6: the check counts only the real « terminées »; to precise and dismissed under the rule after the given back
    load("cb-cas-15-etats", h=800)
    a3 = ann(); l3 = annList(); tips3 = []
    for i in range(4):
        cdp.js(f"document.querySelectorAll('.cb-list .cb-annleft')[{i}].focus({{focusVisible:true}})"); time.sleep(.25); tips3.append(tipNow()); cdp.js("document.activeElement.blur()")
    check(a3 and a3["label"] == "1 annotation terminée · 4 non traitées" and a3["text"] == "1· 4 non traitées" and l3
          and [(r["note"], r["why"]) for r in l3["rows"]] == [("Aligne le bouton à droite", None), ("Bouton Payer", "non traitée"), ("Annotation sans note", "non traitée"),
                                                              ("Change la police du site", "écartée · hors de ce projet"), ("Mets-le en couleur", "à préciser · quelle couleur voulez-vous ?")],
          "cas 15 · §6: « 1 annotation terminée · 4 non traitées »; given back (no note: the element's name, else « Annotation sans note »), then dismissed and to precise", [a3, l3 and [(r["note"], r["why"]) for r in l3["rows"]]])
    check(tips3 == ["Non traitée. Elle reste en attente et reviendra au prochain lot.", "Non traitée. Elle reste en attente et reviendra au prochain lot.",
                    "Écartée par l’agent : hors de ce projet. Annotez à nouveau l’élément si besoin.",
                    "À préciser : quelle couleur voulez-vous ? Répondez à l’agent dans le chat pour continuer."],
          "cas 15 · §7.3–7.4 bubbles: given back without a reason, dismissed, to precise — no « historique », the « ? » kept and no period after it", tips3)
    check(l3 and len({r["noteFont"] for r in l3["rows"]}) == 1, "cas 15 · §6: a name or « Annotation sans note » in the notes' own colour", l3 and [r["noteFont"] for r in l3["rows"]])
    # §7.5 (Designer): a failed answer's annotations — the chat's short reason, or none; they count in « non traitées »; « ! » kept
    def tipsOf(n):
        out = []
        for i in range(n):
            cdp.js(f"document.querySelectorAll('.cb-list .cb-annleft')[{i}].focus({{focusVisible:true}})"); time.sleep(.25); out.append(tipNow()); cdp.js("document.activeElement.blur()")
        return out
    load("cb-cas-15-erreur", h=800)
    a5 = ann(); l5 = annList(); tips5 = tipsOf(4)
    check(a5 and a5["label"] == "4 annotations non traitées" and l5
          and [(r["note"], r["why"]) for r in l5["rows"]] == [("Agrandis le logo", "non traitée · l’agent n’a pas pu terminer : limite d'utilisation atteinte"), ("Titre sur une seule ligne", "non traitée · l’agent n’a pas pu terminer"),
                                                              ("Change la police du site", "écartée"), ("Mets-le en couleur", "à préciser · pas dans la charte !")],
          "cas 15 · §7.5: « non traitée · l’agent n’a pas pu terminer : … » (the chat's reason, lowered), without a reason the short line; counted in « non traitées »", [a5, l5 and [(r["note"], r["why"]) for r in l5["rows"]]])
    check(tips5 == ["L’agent n’a pas pu terminer : limite d'utilisation atteinte. Renvoyez votre message pour réessayer.", "L’agent n’a pas pu terminer. Renvoyez votre message pour réessayer.",
                    "Écartée par l’agent, sans raison donnée. Annotez à nouveau l’élément si besoin.", "À préciser : pas dans la charte ! Répondez à l’agent dans le chat pour continuer."],
          "cas 15 · §7.3–7.5 bubbles: failed with and without a reason, dismissed without a reason, « ! » kept with no period after it", tips5)
    load("cb-cas-15-erreur-en", h=800)
    l6 = annList(); tips6 = tipsOf(2)
    check(l6 and [r["why"] for r in l6["rows"]][:2] == ["not handled · the agent couldn’t finish: limite d'utilisation atteinte", "not handled · the agent couldn’t finish"]
          and tips6 == ["The agent couldn’t finish: limite d'utilisation atteinte. Send your message again to retry.", "The agent couldn’t finish. Send your message again to retry."],
          "cas 15 · §7.5 English: « not handled · the agent couldn’t finish… » and its bubbles", [l6, tips6])
    # 320 px: the note cut with « … » (its bubble the whole note), the reason wrapped and never cut, the list inside the panel
    load("cb-cas-15-long", w=320, h=800)
    lw = cdp.js("""(()=>{const l=document.querySelector('.cb-list'),a=document.getElementById('app').getBoundingClientRect(),r=l.getBoundingClientRect();const fns=Array.from(l.querySelectorAll('.cb-fn')),why=l.querySelector('.cb-annwhy');
      return {cut:fns.map(f=>f.scrollWidth>f.clientWidth+0.5&&getComputedStyle(f).textOverflow==='ellipsis'),whyLines:Math.round(why.getBoundingClientRect().height/16),whyCut:why.scrollWidth>why.clientWidth+0.5,inside:r.left>=a.left&&r.right<=a.right+0.5,
        chips:Math.round(document.querySelector('.cb-chips').getBoundingClientRect().height)}})()""")
    hover(".cb-list .cb-ann", .9); lwtip = tipNow(); unhover()
    check(lw["cut"] == [True, True] and lw["whyLines"] >= 2 and not lw["whyCut"] and lw["inside"] and lwtip == "Aligne le bouton de paiement à droite sur grand écran et en pleine largeur sous 640 px dans le panier",
          "cas 15 · 320 px: the notes cut with « … » (the whole note in the done row's bubble), the reason on several lines, never cut, the list inside the panel", [lw, lwtip])
    # an older conversation (no « notesDone »): no chip, no error
    load("cb-cas-15-ancienne", h=700)
    check(ann() is None and cdp.js("Array.from(document.querySelectorAll('.cb-chip')).map(x=>x.dataset.cb)") == ["mod", "read", "find"], "cas 15 · a conversation saved before: no chip of annotations, the others as they were")
    # English (hello.strings)
    load("cb-cas-15-en", h=800)
    a4 = ann(); l4 = annList()
    cdp.js("document.querySelectorAll('.cb-list .cb-annleft')[0].focus({focusVisible:true})"); time.sleep(.25); t4 = tipNow(); cdp.js("document.activeElement.blur()")
    check(a4 and a4["label"] == "1 annotation done · 4 not handled" and l4 and [r["why"] for r in l4["rows"]] == [None, "not handled", "not handled", "dismissed · hors de ce projet", "needs details · quelle couleur voulez-vous ?"]
          and l4["rows"][2]["note"] == "Annotation without a note" and t4 == "Not handled. It stays pending and comes back in the next batch.",
          "cas 15 · English: « 1 annotation done · 4 not handled », « not handled », « dismissed · … », « needs details · … », « Annotation without a note », the bubbles", [a4, l4, t4])
    # cas 1b · commands in mono, the state column; the chip « 2 · 1 échec »
    load("cb-cas-1b", h=700)
    r1b = cdp.js("""(()=>{const b=document.querySelector('.cb-chip[data-cb=cmd]'),l=document.querySelector('.cb-list');const rows=Array.from(l.querySelectorAll('.cb-item'));
      const code=getComputedStyle(rows[1].querySelector('.cb-code')),st=rows[0].querySelector('.cb-state'),fc=getComputedStyle(rows[0].querySelector('.cb-code')).color,sw=rows[1].querySelector('.cb-state').getBoundingClientRect().width;
      return {chip:b.innerText,name:b.getAttribute('aria-label'),sep:getComputedStyle(b.querySelector('.cb-sep')).color,fail:getComputedStyle(b.querySelector('.cb-m')).color,
        rows:rows.map(r=>[r.querySelector('.cb-code').textContent,r.querySelector('.cb-state').innerText,!!r.querySelector('.cb-state svg')]),code:[code.fontFamily.split(',')[0],code.fontSize,code.lineHeight,code.color,code.fontVariantLigatures],
        stw:st.getBoundingClientRect().width,sw,fc,stc:getComputedStyle(st.querySelector('span')).color,x:getComputedStyle(st.querySelector('svg')).color,h:l.getBoundingClientRect().height,rows2:document.querySelector('.cb-chips').getBoundingClientRect().height}})()""")
    check(r1b["chip"] == "2 · 1 échec" and r1b["name"] == "2 commandes · 1 échec" and r1b["sep"] == "rgba(255, 255, 255, 0.4)" and r1b["fail"] == "rgb(255, 138, 128)"
          and r1b["rows"] == [['npx stylelint "src/**/*.css"', "échec", True], ["npx vitest run src/components/form", "", True]] and r1b["code"] == ['"JetBrains Mono"', "11px", "16px", "rgba(255, 255, 255, 0.8)", "none"]
          and r1b["stw"] == 64 and r1b["sw"] == 64 and r1b["fc"] == "rgba(255, 255, 255, 0.5)" and r1b["stc"] == "rgb(255, 138, 128)" and r1b["x"] == "rgb(255, 123, 110)" and r1b["h"] == 64,
          "cas 1b + Chief's decision: « 2 · 1 échec »; each command in JetBrains Mono 11/16; a failed one « × échec » (cross #FF7B6E, word #FF8A80, 64 px, cas 13's drawing), else a check; 64 px", r1b)
    turn_shot("1b-commandes", "1b-commandes.png")
    # cas 1c · searches: text in mono, « dans » the folder in grey; no count (the agents do not tell it)
    load("cb-cas-1c", h=700)
    r1c = cdp.js("Array.from(document.querySelectorAll('.cb-list .cb-item')).map(r=>[r.querySelector('.cb-code').textContent,(r.querySelector('.cb-dir')||{}).textContent||''])")
    check(r1c == [["--space-", "dans src"], ["@media (max-width: 640px)", "dans src/components/checkout"], ["<Field", "dans src/pages"]], "cas 1c: the text searched in mono, « dans » its folder in grey (no result count: not in the protocol)", r1c)
    turn_shot("1c-recherches", "1c-recherches.png")
    # cas 2 · the bubble: 600 ms of hover, none on « modifiés » nor on an open chip, Échap hides it
    load("cb-cas-2", h=700)
    hover(".cb-chip[data-cb=read]", .3); early = tipNow(); time.sleep(.55); late = tipNow()
    bg = cdp.js("getComputedStyle(document.querySelector('.cb-chip[data-cb=read]')).backgroundColor")
    turn_shot("2-bulle", "2-bulle.png")
    cdp.call("Input.dispatchKeyEvent", type="keyDown", key="Escape", code="Escape", windowsVirtualKeyCode=27); cdp.call("Input.dispatchKeyEvent", type="keyUp", key="Escape", code="Escape", windowsVirtualKeyCode=27); time.sleep(.2)
    esc = tipNow()
    hover(".cb-chip.cb-mod", .9); onMod = tipNow()
    cdp.js("document.querySelector('.cb-chip[data-cb=find]').click()"); time.sleep(.3); hover(".cb-chip[data-cb=find]", .9); onOpen = tipNow(); unhover()
    check(early is None and late == "6 fichiers lus" and bg == "rgb(41, 41, 41)" and esc is None and onMod is None and onOpen is None,
          "cas 2: hover — nothing at 300 ms, « 6 fichiers lus » at 850 ms, chip #292929; Échap hides it; no bubble on « modifiés » nor on a chip whose list is open", [early, late, bg, esc, onMod, onOpen])
    # cas 4 · hovers: open chip #3E3E3E, a list row's veil (radius 4, name white), « Voir les changements », « N étapes plus tôt »
    load("cb-deplie", h=PANEL_H["deplie"])
    hover(".cb-chip.cb-mod", .3); h4 = cdp.js("getComputedStyle(document.querySelector('.cb-chip.cb-mod')).backgroundColor")
    hover(".cb-list .cb-file", .3)
    h4r = cdp.js("(()=>{const r=document.querySelector('.cb-list .cb-file');const c=getComputedStyle(r);return [c.backgroundColor,c.borderTopLeftRadius,getComputedStyle(r.querySelector('.cb-fn')).color]})()")
    turn_shot("4-survol-ligne", "4-survol-ligne.png")
    hover(".cb-view", .3); h4v = cdp.js("(()=>{const v=document.querySelector('.cb-view');return [getComputedStyle(v).backgroundColor,getComputedStyle(v.querySelector('span')).color,getComputedStyle(v.querySelector('svg')).opacity]})()")
    unhover()
    load("cb-en-cours", h=PANEL_H["en-cours"]); hover(".cb-earlier", .3)
    h4e = cdp.js("(()=>{const e=document.querySelector('.cb-earlier');return [getComputedStyle(e).color,getComputedStyle(e.querySelector('svg')).opacity,getComputedStyle(e).backgroundColor]})()"); unhover()
    check(h4 == "rgb(62, 62, 62)" and h4r == ["rgba(255, 255, 255, 0.06)", "4px", "rgb(255, 255, 255)"] and h4v == ["rgba(255, 255, 255, 0.06)", "rgb(255, 255, 255)", "0.8"]
          and h4e == ["rgba(255, 255, 255, 0.8)", "0.8", "rgba(0, 0, 0, 0)"],
          "cas 4: open chip #3E3E3E; a row: veil #FFFFFF0F radius 4, its name white; « Voir les changements »: white, chevron 0.8; « N étapes plus tôt »: #FFFFFFCC, chevron 0.8, no background", [h4, h4r, h4v, h4e])
    # cas 3 · unfolding: the older rows fade in (no slide) and the line clicked stays where it was
    load("cb-en-cours", h=PANEL_H["en-cours"])
    y0 = cdp.js("document.querySelector('.cb-earlier').getBoundingClientRect().top")
    cdp.js("document.querySelector('.cb-earlier').click()"); time.sleep(.02)
    u3 = cdp.js("(()=>{const an=document.getAnimations();const fading=new Set(an.filter(a=>a.animationName==='fade').map(a=>a.effect.target));return [document.querySelector('.cb-earlier').getBoundingClientRect().top, fading.size, an.filter(a=>!a.animationName&&!a.transitionProperty&&fading.has(a.effect&&a.effect.target)).length]})()")
    check(abs(u3[0] - y0) <= 1 and u3[1] >= 8 and u3[2] == 0, "cas 3: unfolding — the older rows only fade in (150 ms, no slide; what they push slides) and « 8 étapes plus tôt » stays under the pointer", [y0, u3])
    load("cb-plus-tot-ouvert", h=455); turn_shot("3-deplie", "3-deplie.png")
    # cas 5 · step states: refused, failed, waiting; a command run again with success is no longer a failure
    load("cb-cas-5-refus", h=500)
    r5 = rows()
    check(r5 == ["A modifié Form.module.css  +14 −11", "Le bouton a encore une largeur fixe. Je le passe en pleine largeur.", "Modification refusée · Checkout.tsx",
                 "D'accord, je garde sa largeur. Je règle seulement l'espace autour.", "Modifie Address.module.css…"], "cas 5 · 4: the refused change stays as a grey row « Modification refusée · Checkout.tsx »", r5)
    turn_shot("5-refus", "5-refus.png")
    load("cb-cas-5-echec", h=500)
    r5e = cdp.js("(()=>{const n=document.querySelector('.cb-row.cb-fail');return [n.querySelector('.cb-tx').textContent,getComputedStyle(n).color,!!n.querySelector('.fail-tag'),getComputedStyle(n.querySelector('.cb-mk')).color]})()")
    check(r5e == ["Échec de npm run build", "rgba(255, 255, 255, 0.5)", False, "rgb(255, 123, 110)"], "cas 5 · 3 (as cas 14 words it): a failed command — red cross #FF7B6E, « Échec de npm run build » #FFFFFF80, no « (échec) »", r5e)
    turn_shot("5-echec", "5-echec.png")
    load("cb-cas-5-attente", h=698)
    r5w = cdp.js("(()=>{const n=document.querySelector('.cb-row.cb-want'),w=document.querySelector('.cb-wait');return [n.querySelector('.cb-tx').textContent,getComputedStyle(n).color,w?w.textContent:null,w?[getComputedStyle(w).color,getComputedStyle(w).fontSize,getComputedStyle(w).fontWeight,getComputedStyle(w).lineHeight,getComputedStyle(w).animationName]:null,document.querySelector('.turn .working').hidden]})()")
    check(r5w == ["Veut modifier Checkout.tsx  +2 −2", "rgb(166, 166, 166)", "Attend votre accord…", ["rgb(166, 166, 166)", "14px", "500", "16px", "none"], True],
          "cas 5 · 2: the waiting row « Veut modifier Checkout.tsx +2 −2 » #A6A6A6; « Attend votre accord… » (14/16 500, still) in the place of « Travaille… »", r5w)
    load("cb-cas-5-relance", h=700)
    r5r = cdp.js("[document.querySelector('.cb-chip[data-cb=cmd]').innerText, document.querySelector('.cb-chip[data-cb=cmd]').getAttribute('aria-label'), Array.from(document.querySelectorAll('.cb-list .cb-item')).map(r=>r.querySelector('.cb-code').textContent+'|'+r.querySelector('.cb-state').innerText)]")
    check(r5r[0] == "3 · 1 échec" and r5r[1] == "3 commandes · 1 échec" and r5r[2] == ["npm run build|échec", "npm run build|", "npm test|échec"],
          "cas 5 · 5 (Designer's check): « npm run build » failed then passed — it no longer counts; « npm test » still red → « 3 · 1 échec »", r5r)
    # cas 6 · stopped by Val: the thread goes, the chips stay, « Arrêté. Checkout.tsx n'a pas été modifié. » last; the error card last, files kept
    load("cb-cas-6-arrete", h=423)
    r6 = cdp.js("(()=>{const t=document.querySelector('.turn');return Array.from(t.children).filter(n=>!n.hidden&&!n.classList.contains('actions')).map(n=>n.className.split(' ')[0]+':'+(n.classList.contains('note')||n.classList.contains('text')?n.textContent:''))})()")
    check(r6[-2:] == ["cb-acts:", "note:Arrêté. Checkout.tsx n'a pas été modifié."] and "text:Les espacements sont écrits en dur. Je les remplace par les variables du thème." in r6
          and cdp.js("document.querySelector('.cb-chip.cb-mod').getAttribute('aria-label')").startswith("3 fichiers modifiés") and not vis(".cb-thread"),
          "cas 6: stopped — the last words, the chips of what really changed (3 files), then « Arrêté. Checkout.tsx n'a pas été modifié. » last", r6)
    turn_shot("6-arrete", "6-arrete.png", full=True)
    load("cb-cas-6-erreur", h=700)
    r6e = cdp.js("(()=>{const t=document.querySelector('.turn');const k=Array.from(t.children).filter(n=>!n.hidden&&!n.classList.contains('actions')).map(n=>n.className.split(' ')[0]);return [k.slice(-2),(t.querySelector('.err .err-m')||{}).textContent]})()")
    check(r6e[0] == ["cb-acts", "err"] and r6e[1] == "La connexion avec Claude Code sur cet ordinateur a été perdue. Les 3 fichiers déjà modifiés sont gardés.",
          "cas 6: in error — the error card comes last, under the chips, and says « Les 3 fichiers déjà modifiés sont gardés. »", r6e)
    # cas 7 · long names cut in the middle, long steps cut at the end, an announcement at 3 lines; the whole text in the bubble
    load("cb-cas-7-fil", h=500)
    r7 = cdp.js("""(()=>{const rs=Array.from(document.querySelectorAll('.cb-thread > .cb-row:not(.cb-ghost)'));      const done=rs.find(r=>r.classList.contains('cb-done')&&r.querySelector('.cb-p')),say=rs.find(r=>r.classList.contains('cb-say')),find=rs.find(r=>r.textContent.startsWith('A cherché')),run=rs.find(r=>r.classList.contains('cb-run'));
      const cut=(r)=>r.querySelector('.cb-tx').scrollWidth-r.querySelector('.cb-tx').clientWidth;
      return {done:done.querySelector('.cb-tx').textContent,doneOver:cut(done),run:run.querySelector('.cb-tx').textContent,findOver:cut(find),sayH:say.getBoundingClientRect().height}})()""")
    check(r7["done"].startswith("A modifié Checkout") and "…" in r7["done"] and r7["done"].endswith(".module.css  +14 −11") and r7["doneOver"] <= 1
          and "…" in r7["run"] and r7["run"].endswith("Suggestions.tsx…") and r7["findOver"] > 0 and r7["sayH"] == 54,
          "cas 7: a long file name is cut in the middle (start, extension and +/− stay), a long search at the end, an announcement at 3 lines (54 px)", r7)
    hover(".cb-thread .cb-row.cb-done .cb-p", .9)
    t7 = tipNow(); unhover()
    check(t7 == "A modifié CheckoutShippingAddressFormValidation.module.css", "Designer's check · the bubble on a truncated row of the thread: its whole words", t7)
    turn_shot("7-fil-long", "7-fil-long.png")
    load("cb-cas-7-liste", h=700)
    r7l = cdp.js("Array.from(document.querySelectorAll('.cb-list .cb-file .cb-fn')).map(n=>n.textContent)")
    check(r7l[0].startswith("CheckoutShipping") and "…" in r7l[0] and r7l[0].endswith("Validation.module.css") and r7l[3] == "index.tsx  forms/" and r7l[4] == "index.tsx  address/" and r7l[2] == "tokens.css",
          "cas 7: in the list, the same cut in the middle; two « index.tsx » keep their folder in grey", r7l)
    hover(".cb-list .cb-file", .9); t7l = tipNow()
    t7b = cdp.js("(()=>{const t=document.getElementById('cb-tip').getBoundingClientRect();return t.left>=8&&t.right<=document.getElementById('app').getBoundingClientRect().right-8})()")
    turn_shot("7-liste-longue", "7-liste-longue.png"); unhover()
    check(t7l == "src/checkout/\nCheckoutShippingAddressFormValidation.module.css" and t7b, "Designer's check · the bubble on a truncated line: the whole path of the cut name", t7l)
    load("cb-cas-7-pastilles", h=700)
    r7p = cdp.js("[document.querySelector('.cb-chips').getBoundingClientRect().height, document.querySelector('.cb-chip.cb-mod').textContent, Array.from(document.querySelectorAll('.cb-chip')).map(b=>b.getBoundingClientRect().width>0)]")
    check(r7p[0] == 60 and r7p[1] == "12 fichiers modifiés+1 248−796", "cas 7: too many chips wrap to a second row (4 px between rows), none shrinks; « +1 248 » keeps a non-breaking space", r7p)
    turn_shot("7-pastilles", "7-pastilles.png")
    # cas 8 · one file: its preview under the row; no file: the chips say their name
    load("cb-cas-8-un", h=700)
    r8 = cdp.js("""(()=>{const p=document.querySelector('.cb-prev');if(!p)return null;const c=getComputedStyle(p),ls=Array.from(p.children);const k=(n)=>{const s=getComputedStyle(n);return [n.textContent,s.color,s.backgroundColor]};
      return {bg:c.backgroundColor,radius:c.borderTopLeftRadius,max:c.maxHeight,font:getComputedStyle(ls[0]).fontFamily.split(',')[0]+' '+getComputedStyle(ls[0]).fontSize+'/'+getComputedStyle(ls[0]).lineHeight,rows:ls.map(k),wrap:getComputedStyle(p.parentNode).paddingTop+' '+getComputedStyle(p.parentNode).paddingBottom}})()""")
    check(r8 and r8["bg"] == "rgb(14, 14, 14)" and r8["radius"] == "4px" and r8["max"] == "186px" and r8["font"] == '"JetBrains Mono" 12px/18px' and r8["wrap"] == "2px 4px"
          and r8["rows"][0] == ["ligne 42 · .pay {", "rgba(255, 255, 255, 0.4)", "rgba(0, 0, 0, 0)"] and r8["rows"][1] == ["−  margin-top: 12px;", "rgb(255, 179, 171)", "rgba(255, 123, 110, 0.1)"]
          and r8["rows"][2] == ["+  margin-top: var(--space-4);", "rgb(166, 227, 184)", "rgba(111, 208, 135, 0.1)"],
          "cas 8: one file — its preview under the row (#0E0E0E, radius 4, JetBrains Mono 12/18, « ligne 42 · .pay { », − #FFB3AB on red 10 %, + #A6E3B8 on green 10 %, 186 px at most)", r8)
    turn_shot("8-un-fichier", "8-un-fichier.png")
    load("cb-cas-8-aucun", h=700)
    r8a = cdp.js("[Array.from(document.querySelectorAll('.cb-chip')).map(b=>b.innerText), document.querySelector('.cb-chips').getBoundingClientRect().height, !!document.querySelector('.cb-chip.cb-mod')]")
    check(r8a == [["4 fichiers lus", "1 commande", "2 recherches"], 28, False], "cas 8: no file changed — no « modifiés » chip, the others write their name in full on one row", r8a)
    turn_shot("8-aucun-fichier", "8-aucun-fichier.png")
    # cas 9 · « Modifications annulées » and the conflict line
    load("cb-cas-9-annule", h=700)
    r9 = cdp.js("(()=>{const b=document.querySelector('.cb-chip.cb-mod');return [b.innerText,getComputedStyle(b.querySelector('.cb-lb')).color,b.getAttribute('aria-disabled'),document.querySelectorAll('.cb-chip').length]})()")
    check(r9 == ["Modifications annulées", "rgba(255, 255, 255, 0.5)", "true", 4], "cas 9: after « Tout annuler » — « Modifications annulées » at 50 %, the other chips stay", r9)
    turn_shot("9-annule", "9-annule.png")
    load("cb-cas-9-conflit", h=700)
    r9c = cdp.js("(()=>{const n=document.querySelector('.cb-conflict');const c=getComputedStyle(n);return [n.textContent,c.color,c.fontSize+'/'+c.lineHeight,Math.round(n.getBoundingClientRect().top-document.querySelector('.cb-chips').getBoundingClientRect().bottom),n.getAttribute('role')]})()")
    check(r9c == ["Rien n'a été annulé : Form.module.css, Field.tsx ont changé depuis. Aucun fichier n'a été écrasé.", "rgb(255, 123, 110)", "12px/16px", 4, "alert"],
          "cas 9: a conflict — the app's red line (12/16 #FF7B6E) 4 px under the chips, file names only, read at once", r9c)
    turn_shot("9-conflit", "9-conflit.png")
    # cas 10 · web pages (a tab each), an external tool, a move with the modified files
    load("cb-cas-10-pages", h=700)
    r10 = cdp.js("[Array.from(document.querySelectorAll('.cb-chip')).map(b=>b.dataset.cb+':'+b.getAttribute('aria-label')), Array.from(document.querySelectorAll('.cb-list .cb-page .cb-fn')).map(n=>n.querySelector('.cb-dom').textContent+((n.querySelector('.cb-path')||{dataset:{}}).dataset.full||''))]")
    check(r10[0] == ["mod:3 fichiers modifiés, 18 lignes ajoutées, 9 retirées", "read:4 fichiers lus", "find:1 recherche", "web:2 pages web consultées", "mcp:1 outil externe"]
          and r10[1] == ["developer.mozilla.org/fr/docs/Web/CSS/Media_queries", "web.dev/articles/responsive-web-design-basics"],
          "cas 10: one chip per type, only when there are some (pages web, outils); each page in the list", r10)
    turn_shot("10-pages", "10-pages.png")
    cdp.js("window.__posted.length=0; document.querySelector('.cb-list .cb-page').click()"); time.sleep(.2)
    check(posted("link.open") == [{"type": "link.open", "url": "https://developer.mozilla.org/fr/docs/Web/CSS/Media_queries"}], "cas 10: a page opens in a new tab (link.open)", posted("link.open"))
    cdp.js("document.querySelector('.cb-chip[data-cb=mcp]').click()"); time.sleep(.3)
    r10t = cdp.js("Array.from(document.querySelectorAll('.cb-list .cb-item')).map(r=>r.innerText.replace(/\\n/g,' | '))")
    check(len(r10t) == 1 and "Annotations du navigateur" in r10t[0], "cas 10: the tools' list — the tool's name and its server", r10t)
    load("cb-cas-10-deplacement", h=700)
    r10m = cdp.js("Array.from(document.querySelectorAll('.cb-list button.cb-file')).map(r=>[r.querySelector('.cb-fn').textContent,(r.querySelector('.tag')||{}).textContent||'',r.querySelectorAll('.cb-num')[0].textContent,r.querySelectorAll('.cb-num')[1].textContent])")
    check(r10m == [["Field.tsx", "", "+13", "−5"], ["Address.tsx  address/ → forms/", "déplacé", "", ""], ["index.tsx", "", "+5", "−4"]],
          "cas 10: a move is one of the modified files — « déplacé », old → new folder in grey, +/− empty", r10m)
    turn_shot("10-deplacement", "10-deplacement.png")
    cdp.js("window.__posted.length=0; document.querySelector('.cb-view').click()"); time.sleep(.3)
    cdp.js("Array.from(document.querySelectorAll('#changes .btn-s')).find(b=>/Tout annuler/.test(b.textContent)).click()"); time.sleep(.2)
    check(posted("undo.turn") == [{"type": "undo.turn", "turnId": "t1"}], "Designer's check · a move is undone with « Tout annuler » (the turn's undo; the snapshots' own test restores the moved file: tests/snapshots)", posted("undo.turn"))
    # cas 11 · the words become an announcement when an action follows
    load("cb-cas-11", h=500)
    r11 = rows()
    check(r11 == ["A lu Checkout.tsx", "A lu Form.module.css", "Les marges du formulaire sont écrites en dur, et la grille garde deux colonnes partout. Je commence par les variables du thème.", "Modifie tokens.css…"]
          and cdp.js("!document.querySelector('.turn > .text')"), "cas 11: once an action follows, the words are a row of the thread (a dot), nothing under it", r11)
    turn_shot("11-texte-rejoint", "11-texte-rejoint.png")
    # cas 7 · the middle cut holds whatever the moment and the width (server, bf0bf075: 8 px over when the thread's scrollbar
    # came after the cut; a narrower panel 48 px): never wider than its row — at its first image, after the faces, after 500 ms,
    # in a narrower panel, at 125 %; « +14 −11 » never clipped
    OVER = """Array.from(document.querySelectorAll('.cb-thread > .cb-row:not(.cb-ghost) .cb-tx.cb-fitbox')).filter(r=>r.querySelector('.cb-nm.cb-cut')).map(r=>Math.round((r.scrollWidth-r.clientWidth)*10)/10)"""
    cdp.call("Emulation.setDeviceMetricsOverride", width=380, height=500, deviceScaleFactor=1, mobile=False)
    cdp.call("Page.navigate", url=f"{BASE}/chat-panel/dev.html?scenario=cb-cas-7-fil")
    cdp.js("new Promise(r=>{const f=()=>{if(window.__scenarioDone)r(1);else setTimeout(f,5)};f()})")
    moments = {"first image": cdp.js(OVER)}
    cdp.js("document.fonts.ready"); moments["faces ready"] = cdp.js(OVER)
    time.sleep(.5); moments["500 ms"] = cdp.js(OVER)
    cdp.call("Emulation.setDeviceMetricsOverride", width=340, height=500, deviceScaleFactor=1, mobile=False); time.sleep(.3); moments["panel 340 px"] = cdp.js(OVER)
    cdp.call("Emulation.setDeviceMetricsOverride", width=380, height=500, deviceScaleFactor=1.25, mobile=False); time.sleep(.3); moments["125 %"] = cdp.js(OVER)
    cdp.call("Emulation.setDeviceMetricsOverride", width=380, height=698, deviceScaleFactor=1, mobile=False)
    check(all(v and max(v) <= 1 for v in moments.values()), "cas 7: a name cut in the middle is never wider than its row — at its first image, faces ready, 500 ms later, a narrower panel, 125 % (its +/− never clipped)", moments)

    # ================================================================== steps cut by « Arrêter » (Designer, 15 Dec 2026)
    STOPPROBE = """(()=>{const chips=Array.from(document.querySelectorAll('.cb-chip')).map(b=>[b.dataset.cb,b.innerText.replace(/\\n/g,''),b.getAttribute('aria-label')]);
      const red=Array.from(document.querySelectorAll('.cb-chip .cb-m, .cb-chip .cb-fails')).filter(n=>/arr/.test(n.textContent)).length;
      const st=Array.from(document.querySelectorAll('.cb-chip .cb-stopw')).map(n=>getComputedStyle(n).color);
      const rows=Array.from(document.querySelectorAll('.cb-list:not(.cb-ghost) .cb-cmdrow')).map(r=>[r.querySelector('.cb-code').textContent,(r.querySelector('.cb-state')||{}).innerText||'',r.querySelector('.cb-sq')?'sq':r.querySelector('.cb-state svg')?'svg':'']);
      const note=(document.querySelector('.turn .note, .turn .cb-note')||{}).textContent||'';return {chips,red,st,rows,note}})()"""
    load("cb-arret-commande", h=600); r_a = cdp.js(STOPPROBE)
    check(["cmd", "2 · 1 arrêtée", "2 commandes · 1 arrêtée"] in r_a["chips"] and r_a["st"] == ["rgba(255, 255, 255, 0.5)"] and r_a["red"] == 0 and "échec" not in json.dumps(r_a["chips"], ensure_ascii=False)
          and r_a["rows"] == [["npm run lint", "", "svg"], ["npm run build", "arrêtée", "sq"]] and "landing.css n'a pas été modifié" in r_a["note"],
          "stop during a command: it counts in N, « 2 · 1 arrêtée » white 50 % (never red, never « échec »); list ■ « arrêtée »; « Arrêté. landing.css n'a pas été modifié. » stays", r_a)
    load("cb-arret-pas-commence", h=600); r_b = cdp.js(STOPPROBE)
    check(["cmd", "2 · 1 arrêtée", "2 commandes · 1 arrêtée"] in r_b["chips"] and not any(c[0] == "find" for c in r_b["chips"]) and [r[0] for r in r_b["rows"]] == ["npm run lint", "npm run build"],
          "stop with steps never started (pending, or reported failed after the stop without having run): not counted at all — a running one stopped counts", r_b)
    load("cb-arret-tout", h=600); r_c = cdp.js(STOPPROBE)
    check(["cmd", "2 arrêtées", "2 commandes · 2 arrêtées"] in r_c["chips"] and r_c["red"] == 0 and [r[1] for r in r_c["rows"]] == ["arrêtée", "arrêtée"],
          "all commands stopped: « 2 arrêtées » (white 50 %), each row ■ « arrêtée »", r_c)
    load("cb-arret-et-echec", h=600); r_d = cdp.js(STOPPROBE)
    check(["cmd", "3 · 1 échec · 1 arrêtée", "3 commandes · 1 échec · 1 arrêtée"] in r_d["chips"] and not any(c[0] in ("find", "web") for c in r_d["chips"])
          and r_d["rows"] == [["npm run lint", "", "svg"], ["npx stylelint src", "échec", "svg"], ["npm run build", "arrêtée", "sq"]],
          "a real failure and a stop in the same turn: « × échec » red stays, the stopped one ■ « arrêtée »; a search / page cut by the stop is not counted (provisional wording « 3 · 1 échec · 1 arrêtée »)", r_d)
    # ■ in the cross's slot: same 12 px box, same centre line as the ×
    load("cb-arret-et-echec", h=600)
    slot = cdp.js("""(()=>{const rows=Array.from(document.querySelectorAll('.cb-list:not(.cb-ghost) .cb-cmdrow'));const x=rows[1].querySelector('.cb-state svg').getBoundingClientRect(),q=rows[2].querySelector('.cb-sq').getBoundingClientRect(),
      tx=rows[1].querySelector('.cb-state span').getBoundingClientRect(),tq=rows[2].querySelector('.cb-state span').getBoundingClientRect(),c=getComputedStyle(rows[2].querySelector('.cb-sq'));
      return {x:[x.left,x.width,x.top-rows[1].getBoundingClientRect().top],q:[q.left-2,q.width+4,q.top-2-rows[2].getBoundingClientRect().top],sq:[q.width,q.height,c.borderTopLeftRadius,c.backgroundColor],word:[tx.right,tq.right,getComputedStyle(rows[2].querySelector('.cb-state span')).color]}})()""")
    check(abs(slot["x"][1] - slot["q"][1]) < 0.01 and abs(slot["x"][2] - slot["q"][2]) < 0.6 and slot["sq"] == [8, 8, "1px", "rgba(255, 255, 255, 0.5)"]   # same box and line; its x follows the longer word (right-aligned column)
          and abs(slot["word"][0] - slot["word"][1]) < 0.6 and slot["word"][2] == "rgba(255, 255, 255, 0.5)",
          "the ■ takes the ×'s slot: the same 12 px box on the same line (right-aligned column: « arrêtée » is longer than « échec »), the square 8 x 8 radius 1 #FFFFFF80, « arrêtée » white 50 % ending where « échec » ends", slot)

    # ================================================================== cas 12 · 13 (Designer's decisions after round 2)
    # cas 12 · pages web: the address — domain 500 in clear, path in grey, cut in the middle of the path
    load("cb-cas-12-pages", h=700)
    r12 = cdp.js("""Array.from(document.querySelectorAll('.cb-list .cb-page')).map(r=>{const d=r.querySelector('.cb-dom'),p=r.querySelector('.cb-path');
      return [d.textContent,getComputedStyle(d).fontWeight,getComputedStyle(d).color,p?p.dataset.full:'',p?getComputedStyle(p).color:'']})""")
    check(r12 == [["developer.mozilla.org", "500", "rgba(255, 255, 255, 0.8)", "/fr/docs/Web/CSS/Media_queries", "rgba(255, 255, 255, 0.4)"], ["web.dev", "500", "rgba(255, 255, 255, 0.8)", "/articles/responsive-web-design-basics", "rgba(255, 255, 255, 0.4)"]],
          "cas 12: a web page's address — the domain in clear (500, #FFFFFFCC), the path in grey (#FFFFFF66), no https:// nor www.", r12)
    cdp.call("Emulation.setDeviceMetricsOverride", width=300, height=700, deviceScaleFactor=1, mobile=False); time.sleep(.3)
    cdp.js("window.dispatchEvent(new Event('resize'))"); time.sleep(.2)
    r12c = cdp.js("Array.from(document.querySelectorAll('.cb-list .cb-page')).map(r=>[r.querySelector('.cb-dom').textContent,r.querySelector('.cb-path').textContent,r.querySelector('.cb-fn').scrollWidth<=r.querySelector('.cb-fn').clientWidth+1])")
    check(r12c[0][0] == "developer.mozilla.org" and "…" in r12c[0][1] and r12c[0][1].startswith("/") and r12c[0][1].endswith("queries") and r12c[0][2],
          "cas 12: too long, the address is cut in the middle of its path — the domain and the end stay", r12c)
    cdp.call("Emulation.setDeviceMetricsOverride", width=380, height=700, deviceScaleFactor=1, mobile=False)
    # cas 13 · 1: a change that fails — in the thread, then counted and marked
    load("cb-cas-13-modif-live", h=500)
    r13a = cdp.js("Array.from(document.querySelectorAll('.cb-thread > .cb-row.cb-fail')).map(r=>[r.querySelector('.cb-tx').textContent,getComputedStyle(r.querySelector('.cb-tx')).color,getComputedStyle(r.querySelector('.cb-mk svg')).color,!!r.querySelector('.fail-tag')])")
    check(r13a == [["N'a pas pu modifier Checkout.tsx", "rgba(255, 255, 255, 0.5)", "rgb(255, 123, 110)", False]],
          "cas 13 · 1: in the thread — the red cross and « N'a pas pu modifier Checkout.tsx » at 50 %, no « (échec) », no +/−", r13a)
    load("cb-cas-13-modif", h=700)
    r13b = cdp.js("""(()=>{const b=document.querySelector('.cb-chip.cb-mod'),f=b.querySelector('.cb-fails');return {chip:b.innerText.replace(/\\n/g,''),name:b.getAttribute('aria-label'),
      fail:[getComputedStyle(f).color,getComputedStyle(f).fontWeight,getComputedStyle(f.querySelector('.cb-sep')).color],
      rows:Array.from(document.querySelectorAll('.cb-list > .cb-file')).map(r=>[r.querySelector('.cb-nm').textContent,r.tagName,r.innerText.replace(/\\n/g,' ').trim()]),
      failed:(()=>{const r=document.querySelector('.cb-list .cb-failed');const st=r.querySelector('.cb-fstate');return [getComputedStyle(r.querySelector('.cb-fn')).color,st.getBoundingClientRect().width,getComputedStyle(st.querySelector('svg')).color,getComputedStyle(st.querySelector('span')).color]})()}})()""")
    check(r13b["chip"] == "3 fichiers modifiés+21−18·  1 échec" and r13b["fail"] == ["rgb(255, 138, 128)", "500", "rgba(255, 255, 255, 0.4)"] and r13b["name"].endswith(", 1 échec"),
          "cas 13 · 1: the chip counts what changed — « 3 fichiers modifiés +21 −18 ·  1 échec » (« 1 échec » #FF8A80 500)", r13b)
    check([r[0] for r in r13b["rows"]] == ["Form.module.css", "Field.tsx", "Checkout.tsx", "Address.module.css"] and r13b["rows"][2][1] == "DIV" and r13b["rows"][2][2].endswith("échec")
          and r13b["failed"] == ["rgba(255, 255, 255, 0.5)", 64, "rgb(255, 123, 110)", "rgb(255, 138, 128)"],
          "cas 13 · 1: in the list the failed change keeps its place — its name at 50 %, « × échec » in the +/− columns (64 px), it opens nothing", r13b)
    # cas 13 · 2: a read that fails
    load("cb-cas-13-lecture", h=700)
    r13c = cdp.js("""(()=>{const b=document.querySelector('.cb-chip[data-cb=read]');const r=document.querySelector('.cb-list .cb-failed');
      return {chip:b.innerText,name:b.getAttribute('aria-label'),rows:Array.from(document.querySelectorAll('.cb-list .cb-item .cb-nm')).map(n=>n.textContent),
        f:[r.querySelector('.cb-nm').textContent,getComputedStyle(r.querySelector('.cb-nm')).color,getComputedStyle(r.querySelector('.cb-dir')).color,r.querySelector('.cb-fstate').innerText.trim()]}})()""")
    check(r13c["chip"] == "4 · 1 échec" and r13c["name"] == "4 fichiers lus · 1 échec" and r13c["rows"] == ["Checkout.tsx", "Form.module.css", "config.json", "vite.config.ts", "Field.tsx"]
          and r13c["f"] == ["config.json", "rgba(255, 255, 255, 0.5)", "rgba(255, 255, 255, 0.3)", "échec"],
          "cas 13 · 2: « 4 · 1 échec » (« 4 fichiers lus · 1 échec »); the failed read keeps its place in reading order, name and folder greyed, « × échec » at the right", r13c)
    # cas 13 · 3 and 4: refusals, worded by their kind, never counted
    load("cb-cas-13-refus", h=500)
    r13d = cdp.js("Array.from(document.querySelectorAll('.cb-thread > .cb-row.cb-refused .cb-tx')).map(n=>n.textContent)")
    check(r13d == ["Commande refusée · npm run build", "Lecture refusée · notes-client.md"], "cas 13 · 3: « Commande refusée · npm run build », « Lecture refusée · notes-client.md »", r13d)
    load("cb-cas-13-refus-web", h=700)
    r13e = cdp.js("Array.from(document.querySelectorAll('.cb-thread > .cb-row.cb-refused .cb-tx')).map(n=>n.textContent)")
    load("cb-cas-13-refus-autres", h=500)
    r13e += cdp.js("Array.from(document.querySelectorAll('.cb-thread > .cb-row.cb-refused .cb-tx')).map(n=>n.textContent)")
    check(r13e == ["Page web refusée · web.dev", "Outil refusé · Capturer la page", "Déplacement refusé · Address.tsx", "Suppression refusée · Legacy.tsx", "Étape refusée · Switch the grid to subgrid"],
          "cas 13 · 4: « Page web refusée · web.dev », « Outil refusé · Capturer la page », « Déplacement refusé · … », « Suppression refusée · … », any other kind « Étape refusée · » its title", r13e)
    load("cb-cas-13-refus-fin", h=500)
    r13f = cdp.js("Array.from(document.querySelectorAll('.cb-chip')).map(b=>b.dataset.cb+':'+b.getAttribute('aria-label'))")
    check(r13f == ["mod:3 fichiers modifiés, 25 lignes ajoutées, 15 retirées", "read:4 fichiers lus"], "cas 13 · 3: after the turn nothing refused is counted — no « commandes » chip, « 4 » lus without the refused read", r13f)
    load("cb-cas-13-refus-web-fin", h=500)
    r13g = cdp.js("Array.from(document.querySelectorAll('.cb-chip')).map(b=>b.dataset.cb+':'+b.getAttribute('aria-label'))")
    check([c for c in r13g if c.startswith(("web", "mcp"))] == ["web:1 page web consultée"], "cas 13 · 4: « pages web » counts the page visited only; no « outils externes » chip (its one tool was refused)", r13g)

    # cas 14 · failures of the other steps
    load("cb-cas-14-direct", h=500)
    cdp.js("document.querySelector('.cb-earlier')&&document.querySelector('.cb-earlier').click()"); time.sleep(.4)   # the four failures, older ones unfolded
    r14a = cdp.js("Array.from(document.querySelectorAll('.cb-thread > .cb-row.cb-fail')).map(r=>[r.querySelector('.cb-tx').textContent,getComputedStyle(r.querySelector('.cb-tx')).color,!!r.querySelector('.fail-tag')])")
    check(r14a == [["N'a pas pu chercher « (max-width »", "rgba(255, 255, 255, 0.5)", False], ["N'a pas pu ouvrir web.dev/learn/css", "rgba(255, 255, 255, 0.5)", False],
                   ["N'a pas pu utiliser Capturer la page", "rgba(255, 255, 255, 0.5)", False], ["Échec de npm run build", "rgba(255, 255, 255, 0.5)", False]],
          "cas 14: in the thread — « N'a pas pu chercher / ouvrir / utiliser … », « Échec de npm run build », at 50 %, never « (échec) »", r14a)
    load("cb-cas-14", h=700)
    r14b = cdp.js("""Array.from(document.querySelectorAll('.cb-chip')).map(b=>[b.dataset.cb,b.innerText.replace(/\\n/g,''),b.getAttribute('aria-label'),
      (b.querySelector('.cb-fails')?getComputedStyle(b.querySelector('.cb-fails')).color:'')])""")
    check(r14b == [["mod", "2 fichiers modifiés+18−9", "2 fichiers modifiés, 18 lignes ajoutées, 9 retirées", ""], ["read", "3", "3 fichiers lus", ""],
                   ["cmd", "2 · 1 échec", "2 commandes · 1 échec", ""], ["find", "1 · 1 échec", "1 recherche · 1 échec", ""],
                   ["web", "1 échec", "Page web en échec · web.dev", "rgb(255, 138, 128)"], ["mcp", "1 échec", "Outil en échec · Capturer la page", "rgb(255, 138, 128)"]],
          "cas 14: chips — a failed command counts (« 2 · 1 échec »), a failed search does not (« 1 · 1 échec »); a chip with only failures: its icon and « 1 échec » in red, no « 0 »", r14b)
    r14c = cdp.js("Array.from(document.querySelectorAll('.cb-list .cb-item')).map(r=>[r.querySelector('.cb-code').textContent,r.classList.contains('cb-failed'),getComputedStyle(r.querySelector('.cb-code')).color,Array.from(r.querySelector('.cb-state').children).map(n=>n.tagName.toLowerCase()).join('+'),Math.round(r.querySelector('.cb-state').getBoundingClientRect().width)])")
    check(r14c == [["npm run build", True, "rgba(255, 255, 255, 0.5)", "svg+span", 64], ["npm run typecheck", False, "rgba(255, 255, 255, 0.8)", "svg", 64]],
          "cas 14: commands list — the failed one at 50 %, the red cross BEFORE « échec », a 64 px column for every row", r14c)
    for k, want in (("find", ["(max-width", True]), ("web", ["web.dev", True]), ("mcp", ["Capturer la page", True])):
        cdp.js(f"document.querySelector('.cb-chip[data-cb={k}]').click()"); time.sleep(.35)
        rk = cdp.js("(()=>{const r=document.querySelector('.cb-list:not(.cb-ghost) .cb-failed');return r?[(r.querySelector('.cb-code,.cb-dom,.cb-nm')||{}).textContent,!!r.querySelector('.cb-fstate'),r.tagName]:null})()")
        check(rk and rk[:2] == want and rk[2] == "DIV", f"cas 14: the « {k} » list — the failed row keeps its place, « × échec » at the right, it opens nothing", rk)
    load("cb-cas-14-que-echecs", h=500)
    r14d = cdp.js("""(()=>{const b=document.querySelector('.cb-chip.cb-mod');return {chip:b.innerText,name:b.getAttribute('aria-label'),c:getComputedStyle(b.querySelector('.cb-fails')).color,
      list:Array.from(document.querySelectorAll('.cb-list:not(.cb-ghost) > *')).map(n=>n.className),read:document.querySelector('.cb-chip[data-cb=read]').innerText}})()""")
    check(r14d == {"chip": "1 échec", "name": "Modification en échec · Checkout.tsx", "c": "rgb(255, 138, 128)", "list": ["cb-file cb-failed"], "read": "1"},
          "cas 14: only failures — « 1 échec » in red (no « 0 fichiers modifiés », no +/−), its bubble « Modification en échec · Checkout.tsx »; open, the failed row only, no « Voir les changements »", r14d)

    # cas 14 · 3: the bubble of a chip that has only failures (keyboard focus shows it at once, as cas 2)
    def tips(scen):
        load(scen, h=500)
        out = {}
        for k in ("mod", "read", "cmd", "find", "web", "mcp"):
            if not cdp.js(f"!!document.querySelector('.cb-chip[data-cb={k}]')"): continue
            cdp.js(f"document.querySelector('.cb-chip[data-cb={k}]').focus({{focusVisible:true}})"); time.sleep(.25)
            out[k] = cdp.js("""(()=>{const t=document.getElementById('cb-tip');if(!t||t.hidden||!t.classList.contains('on'))return null;const c=getComputedStyle(t),r=t.getBoundingClientRect(),a=document.getElementById('app').getBoundingClientRect();
              return [t.textContent,c.backgroundColor,c.fontSize+'/'+c.lineHeight,Math.round(r.height),r.left>=a.left+7.5&&r.right<=a.right-7.5]})()""")
            cdp.js("document.activeElement.blur()"); time.sleep(.15)
        return out
    t1 = tips("cb-cas-14-bulles-un")
    want1 = {"mod": "Modification en échec · Checkout.tsx", "read": "Lecture en échec · config.json", "cmd": "Commande en échec · npm run build",
             "find": "Recherche en échec · (max-width", "web": "Page web en échec · web.dev", "mcp": "Outil en échec · Capturer la page"}
    check({k: v and v[0] for k, v in t1.items()} == want1 and all(v[1:] == ["rgb(23, 23, 23)", "14px/20px", 28, True] for v in t1.values()),
          "cas 14 · 3: one failure — the bubble says its type, then what failed (C5 bubble of cas 2: #171717, 14/20, one line of 28 px, inside the panel)", t1)
    check(cdp.js("Array.from(document.querySelectorAll('.cb-chip')).map(b=>b.innerText)") == ["1 échec"] * 6, "cas 14 · 3: each chip with only failures says « 1 échec » (a failed command alone too)",
          cdp.js("Array.from(document.querySelectorAll('.cb-chip')).map(b=>b.innerText)"))
    t2 = tips("cb-cas-14-bulles-plusieurs")
    check({k: v and v[0] for k, v in t2.items()} == {"mod": "2 modifications en échec", "cmd": "2 commandes en échec", "web": "2 pages web en échec", "mcp": "2 outils en échec"},
          "cas 14 · 3: several failures — the number and the type (« 2 pages web en échec », « 2 outils en échec »)", t2)
    t3 = tips("cb-cas-14-bulles-longues")
    c3, r3, w3 = (t3.get(k) and t3[k][0] for k in ("cmd", "read", "web"))
    check(c3 and c3.startswith("Commande en échec · npx vitest run") and c3.endswith("…") and r3 and r3.startswith("Lecture en échec · Checkout") and "…" in r3 and r3.endswith(".module.css")
          and w3 == "Page web en échec · developer.mozilla.org" and all(v[3] == 28 and v[4] for v in t3.values()),
          "cas 14 · 3: too long for one line — a command cut at its end, a file in the middle (its end stays); a page says its domain only; one line, inside the panel", t3)
    # Designer's values (cas 14 · 3): C5 bubble — 28 px, padding 8, #171717, border 1 px #FFFFFF14, radius 6, no shadow, 14/20 400
    # #FFFFFFE6; 4 px under the chip, centred, held 8 px from the chat's edges; « 2 échecs » chip 12/16 500 #FF8A80
    load("cb-cas-14-bulles-plusieurs", h=500)
    geo = []
    for k in ("mod", "cmd", "web", "mcp"):
        cdp.js(f"document.querySelector('.cb-chip[data-cb={k}]').focus({{focusVisible:true}})"); time.sleep(.25)
        geo.append(cdp.js("""(()=>{const b=document.activeElement,t=document.getElementById('cb-tip'),r=b.getBoundingClientRect(),q=t.getBoundingClientRect(),a=document.getElementById('app').getBoundingClientRect(),c=getComputedStyle(t),n=b.querySelector('.cb-fails'),nc=getComputedStyle(n);
          const ap=document.getElementById('app'),L=a.left+ap.clientLeft,R=L+ap.clientWidth,centre=(r.left+r.width/2)-(q.left+q.width/2),held=Math.min(q.left-L,R-q.right);
          return {gap:Math.round(q.top-r.bottom),centredOrHeld:Math.abs(centre)<=1||Math.abs(held-8)<=1,inside:held>=7.5,h:q.height,pad:c.paddingLeft,bg:c.backgroundColor,bd:c.borderTopWidth+' '+c.borderTopColor,rad:c.borderTopLeftRadius,sh:c.boxShadow,
            font:c.fontSize+'/'+c.lineHeight+' '+c.fontWeight+' '+c.color,ring:getComputedStyle(b).boxShadow,chip:[n.textContent,nc.fontSize+'/'+nc.lineHeight,nc.fontWeight,nc.color]}})()"""))
        cdp.js("document.activeElement.blur()"); time.sleep(.15)
    gok = lambda g: (g["gap"] == 4 and g["centredOrHeld"] and g["inside"] and g["h"] == 28 and g["pad"] == "8px" and g["bg"] == "rgb(23, 23, 23)" and g["bd"] == "1px rgba(255, 255, 255, 0.08)" and g["rad"] == "6px"
              and g["sh"] == "none" and g["font"] == "14px/20px 400 rgba(255, 255, 255, 0.9)" and g["ring"] == "rgba(255, 255, 255, 0.5) 0px 0px 0px 1px inset"
              and g["chip"][1:] == ["12px/16px", "500", "rgb(255, 138, 128)"] and g["chip"][0] in ("1 échec", "2 échecs"))
    check(all(gok(g) for g in geo), "cas 14 · 3 (Designer's values): 4 px under the chip, centred or held 8 px from the chat's edge; 28 px, padding 8, #171717, border 1 px #FFFFFF14, radius 6, no shadow, 14/20 400 #FFFFFFE6; keyboard ring 1 px #FFFFFF80; « 2 échecs » 12/16 500 #FF8A80", [g for g in geo if not gok(g)])
    # hover: after 600 ms (not before); none while the chip's list is open; Échap hides it
    c = hover(".cb-chip[data-cb=web]", .35); early = tipNow(); time.sleep(.45); late = tipNow()
    cdp.call("Input.dispatchKeyEvent", type="keyDown", key="Escape", code="Escape", windowsVirtualKeyCode=27); cdp.call("Input.dispatchKeyEvent", type="keyUp", key="Escape", code="Escape", windowsVirtualKeyCode=27); time.sleep(.2)
    esc = tipNow(); unhover()
    cdp.js("document.querySelector('.cb-chip[data-cb=web]').click()"); time.sleep(.3)
    hover(".cb-chip[data-cb=web]", .8); opened = tipNow(); unhover()
    load("cb-cas-14-3-survol", h=500)
    named = cdp.js("Array.from(document.querySelectorAll('.cb-chip')).map(b=>b.innerText)")
    hover(".cb-chip[data-cb=cmd]", .9); ex1 = tipNow(); unhover()
    check(named == ["2", "1 échec"] and ex1 == "Commande en échec · npm run build", "cas 14 · 3 (board, example 1): with a chip of only failures the chips stay short (« 2 », « 1 échec »), and hovering the commands' chip shows « Commande en échec · npm run build »", [named, ex1])
    check(early is None and late == "2 pages web en échec" and esc is None and opened is None, "cas 14 · 3: on hover after 600 ms (not at 350 ms), gone with Échap, none while the chip's list is open", [early, late, esc, opened])
    load("cb-cas-14-bulles-longues", h=500)
    aria = cdp.js("document.querySelector('.cb-chip[data-cb=cmd]').getAttribute('aria-label')")
    check(aria == "Commande en échec · npx vitest run src/components/checkout/shipping-address --reporter=verbose --coverage", "cas 14 · 3: the chip's name (screen reader) is the whole sentence, never cut", aria)

    if COMPARE:
        try:
            from PIL import Image, ImageCms
            import io as _io
            dst = os.path.join(COMPARE, "cas"); os.makedirs(dst, exist_ok=True)
            for name, (mine, paper_png) in cas_shots.items():
                p = Image.open(os.path.join(CAS, paper_png)); icc = p.info.get("icc_profile"); p = p.convert("RGB")
                if icc: p = ImageCms.profileToProfile(p, ImageCms.ImageCmsProfile(_io.BytesIO(icc)), ImageCms.createProfile("sRGB"), outputMode="RGB")
                m = Image.open(mine).convert("RGB")
                s2 = Image.new("RGB", (p.width + m.width + 24, max(p.height, m.height)), (14, 14, 14)); s2.paste(p, (0, 0)); s2.paste(m, (p.width + 24, 0))
                s2.save(os.path.join(dst, "comparaison-" + name + ".png"))
        except ImportError:
            print("     NOTE: Pillow not importable here: the cases' side-by-side images are not written; no check depends on them")

    # ================================================================== frame by frame (coordinator, after Val's trial: « no animation
    # may jump »). Every element of the turn and the thread is followed on every frame (real time, headless): its place must
    # go one way only, no single frame may carry more than half of its whole way (no teleport), its opacity one way only, and
    # nothing may live for a single frame (no flash of another state). Both scroll situations (glued to the end, scrolled up),
    # at 100 % and 150 %, and interrupted halfway.
    cdp.call("Page.addScriptToEvaluateOnNewDocument", source="""
      window.__frames = (act, ms) => new Promise((res) => {
        const ids = new WeakMap(); let next = 1; const seen = new Map(); let frame = 0; const t0 = performance.now();
        const sel = '.cb-ghosts > *, .cb-list, .cb-chips, .cb-acts, .turn > *:not(.actions):not(.cb-thread), .log > :not(.turn), .cb-thread > .cb-row, .cb-rail, .cb-prev';
        const look = () => { frame++; for (const n of document.querySelectorAll(sel)) { if (!n.isConnected || n.hidden) continue;
            let id = ids.get(n); if (!id) { id = next++; ids.set(n, id); }
            const r = n.getBoundingClientRect(); if (!r.height) continue;
            const v = document.querySelector('.scroller').getBoundingClientRect(), on = r.bottom > v.top + 0.5 && r.top < v.bottom - 0.5;
            const s = seen.get(id) || { cls: n.className, f: [] }; s.f.push([frame, r.top, +getComputedStyle(n).opacity, on, n.className.replace('cb-row ', '') + '/' + n.getAnimations().map((x) => (x.animationName || (x.effect && x.effect.getKeyframes().some((k) => 'transform' in k) ? 'T' : 'O')) + x.playState[0]).join(',') + '/' + (n.querySelector('.cb-tx') || n).textContent.slice(0, 12)]); seen.set(id, s); } };
        look(); act(); const f = () => { look(); if (performance.now() - t0 < ms) requestAnimationFrame(f); else done(); }; requestAnimationFrame(f);
        const done = () => { const bad = [];
          for (const [id, s] of seen) {
            const f = s.f; if (f.length < 2) { if (f[0][0] !== 1 && f[0][0] !== frame) bad.push([s.cls, 'one frame only', f[0]]); continue; }
            for (let i = 1; i < f.length; i++) if (f[i][0] !== f[i - 1][0] + 1) { bad.push([s.cls, 'vanished and came back', f[i - 1][0], f[i][0]]); break; }
            // motion segments: runs of frames that move, split by a still frame or a change of direction (a list opened then
            // closed goes one way, then the other). In a segment no single frame carries more than 3/4 of the way: a teleport
            // carries all of it in one frame, an ease-out at 60 fps about a third. Only steps where it is on screen count.
            const segs = []; let cur = null;
            for (let i = 1; i < f.length; i++) {
              const d = f[i][1] - f[i - 1][1], vis = f[i][3] || f[i - 1][3];
              if (Math.abs(d) <= 0.75) { cur = null; continue; }
              if (!cur || Math.sign(d) !== cur.dir) { cur = { dir: Math.sign(d), steps: [], seen: [] }; segs.push(cur); }
              cur.steps.push(Math.abs(d));
              // a step made while a movement animation runs on it is its animated path (a slide cut short stops there); a jump
              // is a move with no animation (Val's bug: the whole thread shifted by the list's height when its ghost went)
              const moving = (x) => /(^|[/,])(Tr|riser|dropr)/.test(x[4] || '');
              if (vis && !moving(f[i]) && !moving(f[i - 1])) cur.seen.push(Math.abs(d));
            }
            for (const g of segs) { const D = g.steps.reduce((a, b) => a + b, 0), big = g.seen.length ? Math.max(...g.seen) : 0;
              if (big > 1.5 && big > D * 0.75) { bad.push([s.cls, 'jump in one frame', Math.round(big), 'of', Math.round(D), f.map((x) => Math.round(x[1])).slice(0, 16), f.slice(0, 4).map((x) => x[4])]); break; } }
            // opacity: no flash (more than 0.6 in one frame) and no going back within a fade
            for (let i = 1; i < f.length; i++) if (Math.abs(f[i][2] - f[i - 1][2]) > 0.6) { bad.push([s.cls, 'opacity flash', f.map((x) => Math.round(x[2] * 100) / 100).slice(0, 16)]); break; }
            if (s.cls.includes('cb-ghost')) { for (let i = 1; i < f.length; i++) if (f[i][2] - f[i - 1][2] > 0.02) { bad.push([s.cls, 'a leaving ghost brightens', f.map((x) => Math.round(x[2] * 100) / 100).slice(0, 16)]); break; } }
          }
          res({ frames: frame, bad }); };
      });""")
    def place(where):
        if where == "end": cdp.js("(()=>{const s=document.querySelector('.scroller');s.scrollTop=s.scrollHeight;s.dispatchEvent(new Event('scroll'))})()")
        else: cdp.js("(()=>{const s=document.querySelector('.scroller');s.scrollTop=Math.max(0,(s.scrollHeight-s.clientHeight)/2-40);s.dispatchEvent(new Event('scroll'))})()")
        time.sleep(.15)
        return cdp.js("(()=>{const s=document.querySelector('.scroller');return [Math.round(s.scrollTop),s.scrollHeight-s.clientHeight]})()")
    def run_frames(label, scen, prep, act, h=300, ms=700):
        results = []
        for scale in (1, 1.5):
            for where in ("end", "up"):
                cdp.call("Emulation.setDeviceMetricsOverride", width=380, height=h, deviceScaleFactor=scale, mobile=False)
                cdp.call("Emulation.setEmulatedMedia", features=[{"name": "prefers-reduced-motion", "value": "no-preference"}])
                cdp.call("Page.navigate", url=f"{BASE}/chat-panel/dev.html?scenario={scen}")
                cdp.js("new Promise(r=>{const f=()=>{if(window.__scenarioDone)r(true);else setTimeout(f,20)};f()})"); cdp.js("document.fonts.ready.then(()=>new Promise(r=>setTimeout(r,450)))")
                if prep: cdp.js(prep); time.sleep(.5)
                pos = place(where)
                r = cdp.js(f"window.__frames(()=>{{(async()=>{{{act}}})()}}, {ms})")
                results.append([scale, where, pos, r["frames"], r["bad"][:3]])
        bad = [x for x in results if x[4]]
        check(not bad and all(x[3] >= 15 for x in results), f"frames · {label} — 100 % / 150 %, glued to the end / scrolled up: no jump, no flash, one way only", bad or results)
    W = "await new Promise(r=>setTimeout(r,{}))"
    chip = lambda k: f"document.querySelector('.cb-chip[data-cb={k}]').click()"
    run_frames("a chip's list opens", "cb-replie", None, chip("mod"), h=380)
    run_frames("a chip's list closes (Val's jump)", "cb-replie", chip("mod"), chip("mod"), h=380)
    run_frames("one list to another", "cb-replie", chip("mod"), chip("read"), h=380)
    run_frames("a list closed halfway through its opening", "cb-replie", None, chip("mod") + ";" + W.format(70) + ";" + chip("mod"), h=380)
    run_frames("a list opened halfway through its closing", "cb-replie", chip("mod"), chip("mod") + ";" + W.format(60) + ";" + chip("mod"), h=380)
    for k in ("read", "find", "web", "mcp"):
        run_frames(f"the « {k} » list opens and closes", "cb-cas-10-pages", None, chip(k) + ";" + W.format(300) + ";" + chip(k), h=360, ms=800)
    run_frames("the commands' list opens and closes", "cb-cas-1b", None, chip("cmd") + ";" + W.format(300) + ";" + chip("cmd"), h=360, ms=800)
    run_frames("one file's list with its preview opens and closes", "cb-cas-8-un", None, chip("mod") + ";" + W.format(300) + ";" + chip("mod"), h=360, ms=800)
    run_frames("« N étapes plus tôt » unfolds", "cb-en-cours", None, "document.querySelector('.cb-earlier').click()", h=330)
    run_frames("« N étapes plus tôt » folds", "cb-en-cours", "document.querySelector('.cb-earlier').click()", "document.querySelector('.cb-earlier').click()", h=330)
    run_frames("« N étapes plus tôt » unfolded and folded halfway", "cb-en-cours", None, "document.querySelector('.cb-earlier').click();" + W.format(60) + ";document.querySelector('.cb-earlier').click()", h=330)
    STEP = "devHost.send({type:'toolCallUpdate',id:'e3',status:'completed',diff:{path:'src/pages/Checkout.tsx',added:3,removed:3,lines:[]}});devHost.send({type:'toolCall',turnId:'t1',id:'z1',title:'Edit a.css',kind:'edit',status:'in_progress',locations:[{path:'src/a.css'}]})"
    run_frames("a step arrives, the oldest row leaves the live window", "cb-en-cours", None, STEP, h=330)
    run_frames("two steps a frame apart (interrupted)", "cb-en-cours", None, STEP + ";await new Promise(r=>requestAnimationFrame(r));devHost.send({type:'toolCall',turnId:'t1',id:'z2',title:'Read b.css',kind:'read',status:'completed',locations:[{path:'src/b.css'}]})", h=330)
    END = ("devHost.send({type:'toolCallUpdate',id:'e3',status:'completed'});devHost.send({type:'message.agentChunk',turnId:'t1',messageId:'mz',text:'C\\'est fait.'});"
           "devHost.send({type:'turn.end',turnId:'t1',stopReason:'end_turn',durationMs:72000,changes:[{path:'src/styles/tokens.css',status:'modified',added:6,removed:0},{path:'src/styles/Form.module.css',status:'modified',added:14,removed:11}]})")
    run_frames("the thread goes, the chips rise in (end of the turn)", "cb-en-cours", None, END, h=330)
    run_frames("a stopped turn", "cb-en-cours", None, "devHost.send({type:'turn.end',turnId:'t1',stopReason:'cancelled',durationMs:41000,changes:[{path:'src/styles/tokens.css',status:'modified',added:6,removed:0}]})", h=330)
    run_frames("« Modifications annulées » (its list open)", "cb-replie", chip("mod"), "devHost.send({type:'turn.undone',turnId:'t1',ok:true})", h=380)
    run_frames("cas 13: a failed change arrives in the thread", "cb-cas-13-modif-live", None, "devHost.send({type:'toolCall',turnId:'t1',id:'f9',title:'Edit src/a.css',kind:'edit',status:'failed',locations:[{path:'src/a.css'}]})", h=330)
    run_frames("cas 13: a running step refused (its grey row)", "cb-cas-13-modif-live", None, "devHost.send({type:'toolCallUpdate',id:'e3',status:'failed',refused:true})", h=330)
    run_frames("cas 13: the failed change's list opens and closes", "cb-cas-13-modif", chip("mod"), chip("mod") + ";" + W.format(300) + ";" + chip("mod"), h=380, ms=800)
    run_frames("cas 14: a command fails, then a search that could not happen", "cb-cas-14-direct", None, "devHost.send({type:'toolCallUpdate',id:'x1',status:'failed'});devHost.send({type:'toolCall',turnId:'t1',id:'s9',title:'Search grid',kind:'search',status:'failed',args:{pattern:'grid'}})", h=330)
    # cas 15: the chip of finished annotations and its list move as the other chips and lists (nothing of their own)
    run_frames("cas 15: the annotations' list opens and closes", "cb-cas-15", None, chip("ann") + ";" + W.format(300) + ";" + chip("ann"), h=420, ms=800)
    run_frames("cas 15: from the « lus » list to the annotations' list, interrupted", "cb-cas-15", chip("read"), chip("ann") + ";" + W.format(70) + ";" + chip("read"), h=420)
    run_frames("cas 15: the turn ends with finished annotations — their chip rises in with the others", "cb-en-cours", None,
               END.replace("changes:[", "notesDone:[{id:'ann_p4ya2kq7wm3zt6hc5nr2vd4bx',state:'resolved',note:'Aligne le bouton à droite'},{id:'ann_l7c3yb5pe2qx4mt6ra2vn5wz3k',state:'released',note:'Agrandis le logo',reason:'tour arrêté'}],changes:["), h=330)
    run_frames("a chip clicked during the end of the turn (interrupted)", "cb-en-cours", None, END + ";" + W.format(90) + ";document.querySelector('.cb-chip.cb-mod').click()", h=330)
    cdp.call("Emulation.setDeviceMetricsOverride", width=380, height=698, deviceScaleFactor=1, mobile=False)

    # ------------------------------------------------------------------ side by side with the Paper export
    # The size checks read the PNG headers: they run on every machine. They used to need Pillow and vanished without a word
    # where it is not importable (the server runs `python -I`: 189 checks there, 192 here). Only the images need Pillow.
    for st_name in ("en-cours", "replie", "deplie"):
        ps, ms = png_size(os.path.join(PAPER, st_name + ".png")), png_size(os.path.join(OUT, st_name + ".png"))
        check(ps is not None and ps == ms, f"render « {st_name} »: same size as the artboard's panel ({ps[0] if ps else '?'} × {ps[1] if ps else '?'})", [ps, ms])
    try:
        from PIL import Image, ImageCms
        import io as _io
        for st_name in ("en-cours", "replie", "deplie"):
            p = Image.open(os.path.join(PAPER, st_name + ".png")); icc = p.info.get("icc_profile"); p = p.convert("RGB")
            if icc: p = ImageCms.profileToProfile(p, ImageCms.ImageCmsProfile(_io.BytesIO(icc)), ImageCms.createProfile("sRGB"), outputMode="RGB")
            m = Image.open(os.path.join(OUT, st_name + ".png")).convert("RGB")
            s = Image.new("RGB", (p.width + m.width + 24, max(p.height, m.height)), (14, 14, 14)); s.paste(p, (0, 0)); s.paste(m, (p.width + 24, 0))
            s.save(os.path.join(OUT, "comparaison-" + st_name + ".png"))
            if COMPARE:
                os.makedirs(COMPARE, exist_ok=True)
                s.save(os.path.join(COMPARE, "comparaison-" + st_name + ".png"))
    except ImportError:
        print("     NOTE: Pillow not importable here: the side-by-side images comparaison-*.png are not written; no check depends on them")
finally:
    try: srv.shutdown()
    except Exception: pass
    kill_tree(proc)

print(f"\n{count[0] - len(failures)} / {count[0]} checks — renders in {OUT}")
sys.exit(1 if failures else 0)
