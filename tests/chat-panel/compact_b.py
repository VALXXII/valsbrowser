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
    rows = lambda: cdp.js("Array.from(document.querySelectorAll('.cb-thread > .cb-row:not(.cb-ghost)')).map(n=>n.querySelector('.cb-tx').textContent)")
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

    # count is live: two more tool steps (one is refused: it never happened)
    cdp.js("devHost.send({type:'toolCallUpdate',id:'e3',status:'completed',diff:{path:'src/pages/Checkout.tsx',added:3,removed:3,lines:[]}});"
           "devHost.send({type:'toolCall',turnId:'t1',id:'n1',title:'Read a.css',kind:'read',status:'completed',locations:[{path:'src/a.css'}]});"
           "devHost.send({type:'toolCall',turnId:'t1',id:'n2',title:'Edit b.css',kind:'edit',status:'pending',locations:[{path:'src/b.css'}]})")
    time.sleep(.5)
    r2 = rows()
    check(r2[0] == "10 étapes plus tôt" and r2[-1] == "Modifie b.css…" and len(r2) == 5, "live: two more steps — « 10 étapes plus tôt », still 4 steps under it, the newest running", r2)
    cdp.js("devHost.send({type:'toolCallUpdate',id:'n2',status:'failed',refused:true})"); time.sleep(.4)
    r3 = rows()
    check(r3[0] == "9 étapes plus tôt" and "Modifie b.css…" not in r3, "live: a refused step leaves the thread and the count", r3)

    # unfold the older steps (not drawn: all of them, in the same rows)
    load("cb-plus-tot-ouvert")
    ro = rows()
    check(len(ro) == 15 and ro[0] == "8 étapes plus tôt" and ro[1] == "Je regarde d'abord comment le formulaire est construit." and ro[2] == "A lu Form.tsx" and ro[-1] == "Modifie Checkout.tsx…"
          and cdp.js("document.querySelector('.cb-earlier').getAttribute('aria-expanded')") == "true", "unfolded: every older step, in order, aria-expanded true", ro)
    cdp.js("document.querySelector('.cb-earlier').click()"); time.sleep(.4)
    check(rows() == RUN_ROWS, "folded again: back to the last 4", rows())

    # ------------------------------------------------------------------ « Terminé · replié »
    load("cb-replie", h=PANEL_H["replie"])
    check(cdp.js("!document.querySelector('.cb-thread') && !document.querySelector('.turn .working')"), "done: the live thread and « Travaille… » are gone")
    check(cdp.js("document.querySelector('.turn .meta').textContent") == "Sonnet 5.5 · Élevé · 1 min 12 s", "done: « Sonnet 5.5 · Élevé · 1 min 12 s »", cdp.js("document.querySelector('.turn .meta').textContent"))
    texts = cdp.js("Array.from(document.querySelectorAll('.turn > .text')).map(n=>n.textContent)")
    check(texts == [ANSWER], "done: the answer alone (the announcements left with the thread)", texts)
    chips = cdp.js("Array.from(document.querySelectorAll('.cb-chip')).map(b=>[b.textContent.replace(b.querySelector('.cb-tip')?b.querySelector('.cb-tip').textContent:'',''),b.getAttribute('aria-label'),b.getAttribute('aria-expanded'),b.tagName])")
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
    print("     chip text widths:", cdp.js("Array.from(document.querySelectorAll('.cb-chip span:not(.cb-tip)')).map(n=>[n.textContent,Math.round(n.getBoundingClientRect().width*100)/100])"))
    a, c = box(".turn > .text"), box(".cb-chips")
    widths = cdp.js("Array.from(document.querySelectorAll('.cb-chip')).map(b=>Math.round(b.getBoundingClientRect().width))")
    # Paper rounds each text box up to a whole pixel (« 6 » 7.16 → 8): the chips may be up to 1 px narrower here (same font, same values)
    check(a and c and round(c[1] - (a[1] + a[3])) == 12 and all(0 <= p - w <= 1 for p, w in zip([184, 42, 41, 41], widths)), "done: the chips 12 px under the answer; 184 / 42 / 41 / 41 px as on the board (± the board's whole-pixel text boxes)", [a, c, widths])
    shot("replie", {"x": 0, "y": 0, "width": 380, "height": PANEL_H["replie"]})
    # tooltip (not drawn): keyboard focus shows it, the name is the chip's own
    cdp.js("document.querySelectorAll('.cb-chip')[1].focus({focusVisible:true})"); time.sleep(.3)
    tip = cdp.js("(()=>{const b=document.querySelectorAll('.cb-chip')[1],t=b.querySelector('.cb-tip');return [t.textContent,getComputedStyle(t).opacity,t.getAttribute('aria-hidden'),b.matches(':focus-visible')]})()")
    check(tip[0] == "6 fichiers lus" and tip[2] == "true" and (tip[1] == "1" or not tip[3]), "chips: the hover bubble « 6 fichiers lus » also shows on keyboard focus (the name is the button's aria-label)", tip)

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
    check(st1[0] == 1 and st1[1] == ["false", "true", "false", "false"] and st1[2] == ["Form.tsx", "Form.module.css", "tokens.css", "Field.tsx", "Checkout.tsx", "breakpoints.css"],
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

    # the lists not drawn: files read, commands, searches
    for scen, words in (("cb-lus", ["Form.tsx", "Form.module.css", "tokens.css", "Field.tsx", "Checkout.tsx", "breakpoints.css"]),
                        ("cb-commandes", ["A lancé npm run lint", "A lancé npm test"]), ("cb-recherches", ["A cherché dans le projet", "A cherché dans le projet"])):
        load(scen)
        got = cdp.js("[Array.from(document.querySelectorAll('.cb-list .cb-fn')).map(n=>n.textContent), document.querySelector('.cb-list').getAttribute('role'), document.querySelector('.cb-list').getAttribute('aria-label')]")
        check(got[0] == words and got[1] == "list", f"{scen}: its list (provisional, not drawn) — {', '.join(words[:2])}…", got)
        shot(scen)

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
        print("     (no frame strip:", e, ")")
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

    # ------------------------------------------------------------------ side by side with the Paper export
    try:
        from PIL import Image, ImageCms
        import io as _io
        for st_name in ("en-cours", "replie", "deplie"):
            p = Image.open(os.path.join(PAPER, st_name + ".png")); icc = p.info.get("icc_profile"); p = p.convert("RGB")
            if icc: p = ImageCms.profileToProfile(p, ImageCms.ImageCmsProfile(_io.BytesIO(icc)), ImageCms.createProfile("sRGB"), outputMode="RGB")
            m = Image.open(os.path.join(OUT, st_name + ".png")).convert("RGB")
            check(p.size == m.size, f"render « {st_name} »: same size as the artboard's panel ({p.size[0]} × {p.size[1]})", [p.size, m.size])
            s = Image.new("RGB", (p.width + m.width + 24, max(p.height, m.height)), (14, 14, 14)); s.paste(p, (0, 0)); s.paste(m, (p.width + 24, 0))
            s.save(os.path.join(OUT, "comparaison-" + st_name + ".png"))
            if COMPARE:
                os.makedirs(COMPARE, exist_ok=True)
                s.save(os.path.join(COMPARE, "comparaison-" + st_name + ".png"))
    except ImportError:
        print("     (PIL missing: no side-by-side)")
finally:
    try: srv.shutdown()
    except Exception: pass
    kill_tree(proc)

print(f"\n{count[0] - len(failures)} / {count[0]} checks — renders in {OUT}")
sys.exit(1 if failures else 0)
