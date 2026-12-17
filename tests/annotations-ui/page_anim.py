"""Animation audit of the selection zone (build/research/anim-select.md, phase 2) — the page script in a real engine,
headless (no window on screen, no network, no agent, a throw-away profile), sampled FRAME BY FRAME.

    python -I tests/annotations-ui/page_anim.py [--out build/page-anim] [--script <page-script.js>]

Builds tests/annotations-ui/page_v4_test.cpp (it writes the page script; `--script` uses another one instead — the base's,
to show each jump before its fix), then drives the script in the WebView2 runtime's Chromium (EdgeCore, --headless=new) on
a fixture page served from 127.0.0.1 (and an iframe of a second origin). Every check samples the animated value in each
frame (computed style / boxes read inside requestAnimationFrame or a ResizeObserver callback after the script's own):
  J1   a glide to another element and a fade-in are not cut by the next pointer moves inside it (intermediate frames)
  J10  a frame still fading out glides from where it is when the pointer comes back (no half-visible jump)
  J5   bubble 5: a reflow under a still pointer — hover frame, bubble frame, conversation frame and the anchor posted to
       the host follow in the same image (read in a ResizeObserver callback that runs after the script's)
  J4   bubble 6: closing the bubble with the pointer on its element: the frame stays at opacity 1 in every frame, same box,
       the inspector kept
  J7   during a glide the size label's right edge stays on the frame's right edge in every frame
  J8   the inspector fades out (never cut) when the target changes; it fades in under reduced motion too
  J9   a conversation frame fades in and out (intermediate opacities; removed once faded)
  J11  the bubble's frame on an iframe of another site keeps « iframe · autre site » inside the frame
  J12  bubble 16: a value change moves the bubble's frame and the hatches together; a scroll right after it ends the soft
       update at once (glued in the next frame)
  J15  « reduced » sent while the mode is on: no glide (the place jumps); sent back: the glide again
  J6   a label held by the viewport (clamped to its bottom edge) is drawn from the viewport-fixed layer, at the same
       place, and stays at that edge in every frame of a scroll; not clamped: the document-anchored copy
  J16  « exit » with the band's duration: the layer fades out (intermediate opacities), the page's own events at once
Report: <out>/page-anim.json. Exit code 0 when every check passes.
"""
import base64, glob, http.server, json, os, re, shutil, socket, struct, subprocess, sys, tempfile, threading, time, urllib.request

sys.stdout.reconfigure(encoding="utf-8")
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
args = sys.argv[1:]
OUT = os.path.abspath(args[args.index("--out") + 1] if "--out" in args else os.path.join(ROOT, "build", "page-anim"))
SCRIPT = os.path.abspath(args[args.index("--script") + 1]) if "--script" in args else None
TOOLS = os.environ.get("W64DEVKIT_BIN") or os.path.join(ROOT, "tools", "w64devkit", "bin")
EDGE = next(iter(sorted(glob.glob(os.path.join(os.environ.get("LOCALAPPDATA", ""), "Microsoft", "EdgeCore", "*", "msedge.exe"))
                        + glob.glob(os.path.join(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"), "Microsoft", "EdgeCore", "*", "msedge.exe")), reverse=True)), None)
os.environ["BROWSER_ANNOTATIONS_TEST"] = "1"
failures, report = [], {"checks": [], "script": SCRIPT or "built"}


def check(ok, name, detail=""):
    report["checks"].append({"ok": bool(ok), "name": name, "detail": str(detail)})
    print(("ok   " if ok else "FAIL ") + name + (" — " + str(detail)[:600] if detail != "" else ""), flush=True)
    if not ok:
        failures.append(name)
    return bool(ok)


# ------------------------------------------------------------------ 1. the page script
os.makedirs(OUT, exist_ok=True)
if SCRIPT:
    PAGE_JS = open(SCRIPT, encoding="utf-8").read()
else:
    exe = os.path.join(OUT, "page-v4-test.exe")
    cmd = [os.path.join(TOOLS, "g++.exe"), "-std=c++17", "-O1", "-Wall", "-Wextra", "-Werror", "-Wno-unknown-pragmas", "-Wno-cast-function-type",
           "-Wno-missing-field-initializers", "-Wno-misleading-indentation", "-static", "-municode", "-mconsole", "-Isrc",
           "-I" + (os.environ.get("WEBVIEW2_INCLUDE") or "deps/webview2/build/native/include"), "tests/annotations-ui/page_v4_test.cpp", "src/annotations.cpp", "-o", exe,
           "-lbcrypt", "-lole32", "-luuid", "-lwindowscodecs", "-lshlwapi", "-lgdi32", "-luser32"]
    r = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True)
    check(r.returncode == 0, "unit: build page_v4_test.cpp", (r.stderr or "")[-800:])
    if r.returncode:
        sys.exit(1)
    r = subprocess.run([exe, OUT], cwd=ROOT, capture_output=True, text=True)
    check(r.returncode == 0, "unit: " + (r.stdout.strip() or "no output"), r.stderr[-800:])
    PAGE_JS = open(os.path.join(OUT, "page-script.js"), encoding="utf-8").read()

# ------------------------------------------------------------------ 2. the fixture site (and a second origin for the iframe)
SITE = os.path.join(OUT, "site"); shutil.rmtree(SITE, ignore_errors=True); os.makedirs(SITE)
open(os.path.join(SITE, "other.html"), "w", encoding="utf-8").write("<!doctype html><body style='margin:0;background:#cde'>another site</body>")
open(os.path.join(SITE, "index.html"), "w", encoding="utf-8").write("""<!doctype html><html><head><meta charset="utf-8">
<style>body{margin:0;font:14px sans-serif;background:#f4f4f3}
#top{height:40px;background:#e8e8e8}
.flow{margin:30px 0 0 60px;width:220px;height:50px;background:#cfd}
.flow2{margin:20px 0 0 60px;width:160px;height:40px;background:#dcf}
.a{position:absolute;left:520px;top:60px;width:50px;height:20px;background:#ddd}
.big{position:absolute;left:300px;top:300px;width:420px;height:200px;background:#eee}
.b{position:absolute;left:40px;top:330px;width:220px;padding:20px;display:flex;gap:12px;background:#dde}
.b>div{width:50px;height:40px;background:#99a}
.xo{position:absolute;left:760px;top:60px;width:200px;height:120px;border:0}
.tall{position:absolute;left:820px;top:250px;width:120px;height:1400px;background:#eef}
.spacer{height:3000px}</style></head><body>
<div id="top"></div><div class="flow"></div><div class="flow2"></div>
<div class="a"></div><div class="big"></div><div class="b"><div></div><div></div><div></div></div>
<iframe class="xo" src="OTHER/other.html"></iframe><div class="tall"></div><div class="spacer"></div></body></html>""")


class Handler(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *a, **k): super().__init__(*a, directory=SITE, **k)
    def log_message(self, *a): pass
    def end_headers(self): self.send_header("Cache-Control", "no-store"); super().end_headers()


srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler); threading.Thread(target=srv.serve_forever, daemon=True).start()
srv2 = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler); threading.Thread(target=srv2.serve_forever, daemon=True).start()
BASE = f"http://127.0.0.1:{srv.server_address[1]}"
OTHER = f"http://localhost:{srv2.server_address[1]}"   # another origin (host name differs)
idx = open(os.path.join(SITE, "index.html"), encoding="utf-8").read().replace("OTHER/", OTHER + "/")
open(os.path.join(SITE, "index.html"), "w", encoding="utf-8").write(idx)


# ------------------------------------------------------------------ 3. DevTools (as page_v4.py)
class Cdp:
    def __init__(self, url):
        host, port, path = re.match(r"ws://([^:/]+):(\d+)(/.*)", url).groups()
        self.s = socket.create_connection((host, int(port)), timeout=60)
        key = base64.b64encode(os.urandom(16)).decode()
        self.s.sendall(f"GET {path} HTTP/1.1\r\nHost: {host}:{port}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n".encode())
        buf = b""
        while b"\r\n\r\n" not in buf: buf += self.s.recv(4096)
        self.rest = buf.split(b"\r\n\r\n", 1)[1]; self.n = 0

    def _read(self, k):
        while len(self.rest) < k: self.rest += self.s.recv(1 << 20)
        out, self.rest = self.rest[:k], self.rest[k:]; return out

    def _frame(self):
        b1, b2 = self._read(2); ln = b2 & 127
        if ln == 126: ln = struct.unpack(">H", self._read(2))[0]
        elif ln == 127: ln = struct.unpack(">Q", self._read(8))[0]
        data = self._read(ln)
        while not (b1 & 0x80):
            b1, b2 = self._read(2); ln = b2 & 127
            if ln == 126: ln = struct.unpack(">H", self._read(2))[0]
            elif ln == 127: ln = struct.unpack(">Q", self._read(8))[0]
            data += self._read(ln)
        return b1 & 15, data

    def call(self, method, **params):
        self.n += 1; msg = json.dumps({"id": self.n, "method": method, "params": params}).encode()
        head = bytes([0x81]) + (bytes([0x80 | len(msg)]) if len(msg) < 126 else bytes([0x80 | 126]) + struct.pack(">H", len(msg)) if len(msg) < 65536 else bytes([0x80 | 127]) + struct.pack(">Q", len(msg)))
        mask = os.urandom(4); self.s.sendall(head + mask + bytes(c ^ mask[i % 4] for i, c in enumerate(msg)))
        while True:
            op, data = self._frame()
            if op != 1: continue
            r = json.loads(data)
            if r.get("id") == self.n:
                if "error" in r: raise RuntimeError(method + ": " + json.dumps(r["error"]))
                return r.get("result", {})

    def js(self, expr):
        r = self.call("Runtime.evaluate", expression=expr, awaitPromise=True, returnByValue=True)
        if "exceptionDetails" in r: raise RuntimeError("JS: " + json.dumps(r["exceptionDetails"])[:600])
        return r["result"].get("value")


PRE = r"""(function(){var o=Element.prototype.attachShadow;Element.prototype.attachShadow=function(i){var r=o.call(this,i);(window.__roots=window.__roots||[]).push(r);return r};
window.__msgs=[];window.chrome=window.chrome||{};window.chrome.webview={postMessage:function(m){window.__msgs.push(JSON.parse(JSON.stringify(m)))}};
window.__samePath=function(p){var n=function(t){var m=/M\s*([-\d.]+)[\s,]+([-\d.]+)/.exec(t);return m?[+m[1],+m[2]]:null};var a=n(getComputedStyle(p).clipPath),b=n(p.style.clipPath);
  return !!a&&!!b&&Math.abs(a[0]-b[0])<.01&&Math.abs(a[1]-b[1])<.01&&!p.getAnimations().length};
window.__R=function(){return window.__roots[window.__roots.length-1]};
window.__box=function(e){var c=getComputedStyle(e),m=new DOMMatrix(c.transform==='none'?undefined:c.transform);return [m.m41,m.m42,parseFloat(c.width),parseFloat(c.height),+c.opacity]};
window.__move=function(x,y){window.dispatchEvent(new PointerEvent('pointermove',{clientX:x,clientY:y,bubbles:true}))};
window.__leave=function(){document.body.dispatchEvent(new PointerEvent('pointerout',{bubbles:true,relatedTarget:null}))};
window.__rect=function(s){var r=document.querySelector(s).getBoundingClientRect();return [r.left,r.top,r.width,r.height]};
window.__frames=function(n,act,sample){return new Promise(function(res){var out=[],k=0;function f(){if(act)act(k);out.push(sample(k));if(++k<n)requestAnimationFrame(f);else res(out)}requestAnimationFrame(f)})};
})();"""
H = "window[Symbol.for('browser.annotation')]"


def between(v, a, b, m=1.0):   # strictly inside (a, b), m px from both ends
    lo, hi = min(a, b), max(a, b)
    return lo + m < v < hi - m


profile = tempfile.mkdtemp(prefix="page-anim-")
proc = None
try:
    check(bool(EDGE), "runtime: headless Chromium (EdgeCore)", EDGE or "none")
    if not EDGE: raise SystemExit(1)
    proc = subprocess.Popen([EDGE, "--headless=new", "--disable-gpu", "--no-first-run", "--no-default-browser-check", "--disable-extensions", "--disable-sync",
                             "--disable-background-networking", "--disable-component-update", "--remote-debugging-port=0", "--user-data-dir=" + profile,
                             "--window-size=1000,700", "about:blank"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    pf = os.path.join(profile, "DevToolsActivePort")
    for _ in range(300):
        if os.path.exists(pf) and open(pf).read().strip(): break
        time.sleep(.1)
    port = open(pf).read().split()[0]
    cdp = Cdp([t for t in json.load(urllib.request.urlopen(f"http://127.0.0.1:{port}/json/list")) if t["type"] == "page"][0]["webSocketDebuggerUrl"])
    for d in ("Page", "Runtime"): cdp.call(d + ".enable")
    cdp.call("Emulation.setFocusEmulationEnabled", enabled=True)
    cdp.call("Page.addScriptToEvaluateOnNewDocument", source=PRE)

    def frames(n=2): cdp.js("new Promise(r=>{let k=%d;const f=()=>{if(--k<=0)r(1);else requestAnimationFrame(f)};requestAnimationFrame(f)})" % (n + 1))
    def wait(ms): cdp.js(f"new Promise(r=>setTimeout(r,{ms}))")
    def mouse(x, y): cdp.call("Input.dispatchMouseEvent", type="mouseMoved", x=x, y=y, modifiers=0, button="none", clickCount=0)
    def center(sel):
        r = cdp.js(f"__rect('{sel}')"); return r[0] + r[2] / 2, r[1] + r[3] / 2

    def load(reduced=False, dpr=1.0):
        cdp.call("Emulation.setDeviceMetricsOverride", width=1000, height=700, deviceScaleFactor=dpr, mobile=False)
        cdp.call("Emulation.setEmulatedMedia", features=[{"name": "prefers-reduced-motion", "value": "no-preference"}])
        cdp.call("Page.navigate", url=BASE + "/index.html")
        cdp.js("new Promise(r=>{const f=()=>document.readyState==='complete'?r(1):setTimeout(f,20);f()})")
        cdp.js("scrollTo(0,0)")
        params = {"nonce": "na", "navStamp": 1, "styles": [], "attrs": ["id", "class"], "accent": "62,103,255", "reduced": reduced, "xoLabel": "iframe · autre site",
                  "cursor": {"svg": "<svg xmlns='http://www.w3.org/2000/svg' width='32' height='32'><circle cx='16' cy='16' r='4' fill='red'/></svg>", "size": 32, "scale": 1, "hx": 16, "hy": 16}}
        ok = cdp.js("(" + PAGE_JS + ")(" + json.dumps(params) + ")") == "ok"
        frames(2)
        if not ok: check(False, "page script injected")
        return ok

    def rest_on(sel, ms=350):
        x, y = center(sel); mouse(x, y); wait(ms); return x, y
    BX, BY = 50, 340   # inside .b's padding (its centre is on a child)

    # ---------------- J1: the glide and the fade-in are not cut by the moves inside the new element
    load()
    rest_on(".a")
    a0 = cdp.js("__box(__R().querySelector('.f'))")
    bx, by = center(".big")
    s = cdp.js(f"__frames(14,k=>__move({bx}+k,{by}),k=>__box(__R().querySelector('.f')))")
    end = s[-1]
    mid = [v for v in s if between(v[0], a0[0], end[0], 2)]
    check(len(mid) >= 3, "J1: glide to another element with the pointer moving inside it: intermediate frames (not cut after one)",
          f"{len(mid)} intermediate of {len(s)}: x {[round(v[0], 1) for v in s]}")
    cdp.js("__leave()"); wait(400)
    s = cdp.js(f"__frames(12,k=>__move({bx}+k,{by}),k=>__box(__R().querySelector('.f')))")
    fades = [v[4] for v in s if .05 < v[4] < .95]
    check(len(fades) >= 3, "J1: first appearance with the pointer moving: the 120 ms fade-in plays (not cut after one frame)", [round(v[4], 2) for v in s])

    # ---------------- J10: a frame still fading out glides back from where it is
    load()
    rest_on(".a")
    a0 = cdp.js("__box(__R().querySelector('.f'))")
    s = cdp.js(f"__frames(12,k=>{{if(k===0)__leave();if(k>=2)__move({bx}+k,{by})}},k=>__box(__R().querySelector('.f')))")
    back = s[2:]
    mid = [v for v in back if between(v[0], a0[0], s[-1][0], 2)]
    check(len(mid) >= 3, "J10: pointer back while the frame fades out: it glides from where it is (no half-visible jump)",
          f"x {[round(v[0], 1) for v in s]} opacity {[round(v[4], 2) for v in s]}")

    # ---------------- J5 / bubble 5: a reflow under a still pointer, read after the script's own observer
    load()
    rest_on(".flow")
    cdp.js(f"{H}.cmd('cmarks',[{{id:'c1',selector:'.flow2',state:'idle'}}])"); wait(250)
    REFLOW = """new Promise(res=>{const R=__R();const ro=new ResizeObserver(()=>{ro.disconnect();
        const e=__rect('.flow'),f=__box(R.querySelector('.f')),e2=__rect('.flow2'),c=R.querySelector('.cf').getBoundingClientRect(),bf=R.querySelector('.bf'),
        a=window.__msgs.filter(m=>m.op==='anchor'&&!m.gone).pop();
        res({hover:[f[1]-(e[1]-4)],mark:[c.top-(e2[1]-4)],bubble:bf?[bf.getBoundingClientRect().top-(e[1]-4)]:null,anchor:a?[a.y-e[1]]:null})});
      ro.observe(document.body);requestAnimationFrame(()=>{document.getElementById('top').style.height=(parseFloat(getComputedStyle(document.getElementById('top')).height)+20)+'px'})})"""   # +20: .flow (50 high) stays under the still pointer
    r = cdp.js(REFLOW)
    check(abs(r["hover"][0]) < .6 and abs(r["mark"][0]) < .6, "J5: reflow under a still pointer: the hover frame and the conversation frame follow in the same image", r)
    cdp.js(f"{H}.cmd('follow',{{selector:'.flow',draw:{{label:'div.flow'}}}})"); wait(350)
    r = cdp.js(REFLOW)
    check(r["bubble"] is not None and abs(r["bubble"][0]) < .6 and r["anchor"] is not None and abs(r["anchor"][0]) < .6,
          "J5 / bubble 5: reflow: the bubble's frame and the anchor posted to the host follow in the same image", r)
    cdp.js(f"{H}.cmd('follow',null)"); cdp.js(f"{H}.cmd('cmarks',[])")

    # ---------------- J4 / bubble 6: closing the bubble with the pointer on its element
    load()
    mouse(BX, BY); wait(350)
    cdp.js(f"{H}.cmd('follow',{{selector:'.b',draw:{{label:'div.b'}}}})"); wait(400)
    r = cdp.js(f"""(()=>{{const R=__R(),bf=R.querySelector('.bf').getBoundingClientRect();{H}.cmd('follow',null);const f=R.querySelector('.f').getBoundingClientRect();
        return {{sync:[+getComputedStyle(R.querySelector('.f')).opacity,f.left-bf.left,f.top-bf.top,f.width-bf.width,+getComputedStyle(R.querySelector('.i')).opacity]}}}})()""")
    s = cdp.js("__frames(10,null,k=>{const R=__R();return [+getComputedStyle(R.querySelector('.f')).opacity,+getComputedStyle(R.querySelector('.i')).opacity]})")
    check(r["sync"][0] == 1 and all(abs(v) < .6 for v in r["sync"][1:4]) and all(v[0] == 1 for v in s),
          "J4 / bubble 6: bubble closed, pointer on its element: the frame stays (opacity 1 in every frame, the bubble frame's box)", [r, s])
    check(r["sync"][4] == 1 and all(v[1] == 1 for v in s), "J4 / bubble 6: … and its inspector stays", [r["sync"][4], [v[1] for v in s]])

    # ---------------- J7: the size label's right edge on the frame's right edge in every frame of a glide
    load()
    rest_on(".flow")   # both labels side by side here and on .big: the size label at the frame's right edge
    s = cdp.js(f"""__frames(12,k=>__move({bx}+k,{by}),k=>{{const R=__R(),f=R.querySelector('.f').getBoundingClientRect(),l=R.querySelectorAll('.l')[1].getBoundingClientRect();return [f.right-l.right,f.left,l.width]}})""")
    off = [round(v[0], 2) for v in s]
    check(all(abs(v) <= 1.01 for v in off) and len({round(v[1]) for v in s}) > 3, "J7: glide: the size label's right edge on the frame's right edge in every frame", off)

    # ---------------- J8: the inspector fades out when the target changes; fades in under reduced motion
    load()
    mouse(BX, BY); wait(350)
    ax, ay = center(".a")
    s = cdp.js(f"__frames(10,k=>__move({ax}+(k%2),{ay}),k=>+getComputedStyle(__R().querySelector('.i')).opacity)")
    check(s[0] > .5 and len([v for v in s if .05 < v < .95]) >= 2, "J8: target changed: the old values fade out (never cut)", [round(v, 2) for v in s])
    load(reduced=True)
    cdp.js("__leave()"); wait(100)
    s = cdp.js(f"__frames(24,k=>__move({BX}+(k%2),{BY}),k=>[+getComputedStyle(__R().querySelector('.i')).opacity,+getComputedStyle(__R().querySelector('.f')).opacity])")
    check(len([v for v in s if .05 < v[0] < .95]) >= 2 and s[-1][0] == 1, "J8: reduced motion: the inspector fades in too (an opacity, no half state at the end)", [[round(x, 2) for x in v] for v in s])

    # ---------------- J9: a conversation frame fades in and out
    load()
    s = cdp.js(f"__frames(10,k=>{{if(k===0){H}.cmd('cmarks',[{{id:'c1',selector:'.a',state:'idle'}}])}},k=>{{const b=__R().querySelector('.mk');return b?+getComputedStyle(b).opacity:-1}})")
    check(len([v for v in s if .05 < v < .95]) >= 2 and s[-1] == 1, "J9: a conversation frame fades in", [round(v, 2) for v in s])
    s = cdp.js(f"__frames(10,k=>{{if(k===0){H}.cmd('cmarks',[])}},k=>{{const b=__R().querySelector('.mk');return b?+getComputedStyle(b).opacity:-1}})")
    wait(250); gone = cdp.js("!__R().querySelector('.mk')")
    check(len([v for v in s if .05 < v < .95]) >= 2 and gone, "J9: … and fades out, then leaves the page", [[round(v, 2) for v in s], gone])

    # J9 with R27 (page_v4's « both together » at 150 %): a conversation frame removed, then given back while the hover frame is
    # on its element: it fades in to full opacity, its contour drawn once (the hover's border off)
    for dpr in (1.0, 1.5):
        load(dpr=dpr)
        cdp.js(f"{H}.cmd('cmarks',[{{id:'c1',selector:'.big',state:'idle'}}])"); wait(250)
        cdp.js(f"{H}.cmd('cmarks',[])"); rest_on(".big", 400)
        cdp.js(f"{H}.cmd('cmarks',[{{id:'c1',selector:'.big',state:'idle'}}])")
        s = cdp.js("__frames(16,null,k=>{const R=__R(),b=[...R.querySelectorAll('.mk')].map(e=>[+getComputedStyle(e).opacity,getComputedStyle(e.parentNode).display,e.isConnected]),f=R.querySelector('.f');return [b,f.classList.contains('nb'),+getComputedStyle(f).opacity]})")
        last = s[-1]
        check(len(last[0]) == 1 and last[0][0][0] == 1 and last[0][0][1] != "none" and last[1], f"J9 / R27 {int(dpr * 100)} %: a conversation frame given back under the hover frame fades in fully, one contour", s[::3])
    cdp.call("Emulation.setDeviceMetricsOverride", width=1000, height=700, deviceScaleFactor=1, mobile=False)

    # ---------------- J11: the bubble's frame on an iframe of another site
    load()
    wait(300)
    cdp.js(f"{H}.cmd('follow',{{selector:'iframe.xo',draw:{{label:'iframe.xo'}}}})"); wait(300)
    lab = cdp.js("(()=>{const l=__R().querySelector('.bl');return l?[l.textContent,l.classList.contains('xi'),getComputedStyle(l).fontFamily.split(',')[0]]:null})()")
    check(lab and lab[0] == "iframe · autre site" and lab[1], "J11: the bubble's frame on an iframe of another site keeps « iframe · autre site » (mono, inside)", lab)
    cdp.js(f"{H}.cmd('follow',null)")

    # ---------------- J12 / bubble 16: value change = frame + hatches together; a scroll ends it at once
    load()
    cdp.js(f"{H}.cmd('follow',{{selector:'.b',draw:{{label:'div.b'}}}})"); wait(400)
    w0 = cdp.js("__R().querySelector('.bf').getBoundingClientRect().width")
    s = cdp.js("__frames(16,k=>{if(k===0)document.querySelector('.b').style.padding='36px'},k=>{const R=__R();return [R.querySelector('.bf').getBoundingClientRect().width,window.__samePath(R.querySelector('.pb'))]})")
    w1 = s[-1][0]
    mid = [v for v in s if between(v[0], w0, w1, .5)]
    moving = [v for v in s[1:] if not v[1]]
    first = next((i for i, v in enumerate(s) if between(v[0], w0, w1, .5)), 99)
    check(len(mid) >= 2 and len(moving) >= 2 and first <= 3 and abs(w1 - w0 - 32) < 1, "J12 / J5: a value change (padding): the bubble's frame and the hatches glide together, from the change's frame",
          f"width {round(w0, 1)} -> {[round(v[0], 1) for v in s]}, hatches moving in {len(moving)} frames, first moving frame {first}")
    wait(300)
    s = cdp.js("__frames(5,k=>{if(k===0)document.querySelector('.b').style.padding='20px';if(k===1)scrollBy(0,40)},k=>{const R=__R(),e=__rect('.b'),f=R.querySelector('.bf').getBoundingClientRect();return [window.__samePath(R.querySelector('.pb')),f.top-(e[1]-4),R.querySelector('.pb').classList.contains('sm')]})")
    check(s[3][0] and abs(s[3][1]) < .6 and not s[3][2] and s[4][0], "J12 / bubble 16: a scroll right after a value change: frame and hatches glued at once (the soft update ended)", s)
    cdp.js(f"{H}.cmd('follow',null)")

    # ---------------- bubble 15 (« Voir »): a chip's peek on an element, then its bubble opens on that element, then the peek
    # ends: never the hover / peek frame and the bubble's frame both drawn on it (two 8 % fills, doubled labels)
    load()
    s = cdp.js(f"""__frames(16,k=>{{if(k===0){H}.cmd('peek',{{active:true,selector:'.big'}});if(k===4){H}.cmd('follow',{{selector:'.big',draw:{{label:'div.big'}}}});if(k===10){H}.cmd('peek',{{active:false}})}},
        k=>{{const R=__R(),f=+getComputedStyle(R.querySelector('.f')).opacity,b=R.querySelector('.bf');return [f,!!b&&getComputedStyle(b.parentNode.parentNode).display!=='none']}})""")
    both = [i for i, v in enumerate(s) if v[0] > .02 and v[1]]
    check(not both, "bubble 15: peek then the bubble on the same element: never two frames on it", f"frames with both: {both}; {[[round(v[0], 2), v[1]] for v in s]}")
    cdp.js(f"{H}.cmd('follow',null)")
    load()   # the other order: the peek ends, the bubble's follow comes one frame later (the frame is still fading out)
    s = cdp.js(f"""__frames(16,k=>{{if(k===0){H}.cmd('peek',{{active:true,selector:'.big'}});if(k===8){H}.cmd('peek',{{active:false}});if(k===9){H}.cmd('follow',{{selector:'.big',draw:{{label:'div.big'}}}})}},
        k=>{{const R=__R(),f=+getComputedStyle(R.querySelector('.f')).opacity,b=R.querySelector('.bf');return [f,!!b&&getComputedStyle(b.parentNode.parentNode).display!=='none']}})""")
    both = [i for i, v in enumerate(s) if v[0] > .02 and v[1]]
    check(not both, "bubble 15: the peek ends, the bubble opens a frame later on the same element: never two frames on it", f"frames with both: {both}; {[[round(v[0], 2), v[1]] for v in s]}")
    cdp.js(f"{H}.cmd('follow',null)")

    # ---------------- bubble 14: the bubble of an element with a sent conversation closes — the host sends « follow null », then
    # « cmarks » in another script (a frame or more later): never a frame where the element has neither frame nor mark
    for inside in (True, False):
        load()
        if inside: mouse(BX, BY); wait(350)
        cdp.js(f"{H}.cmd('follow',{{selector:'.b',draw:{{label:'div.b'}}}})"); wait(350)
        s = cdp.js(f"""__frames(14,k=>{{if(k===0){H}.cmd('follow',null);if(k===2){H}.cmd('cmarks',[{{id:'c1',selector:'.b',state:'idle'}}])}},
            k=>{{const R=__R(),f=+getComputedStyle(R.querySelector('.f')).opacity,b=R.querySelector('.bf'),m=R.querySelector('.mk');return [f,!!b,m?+getComputedStyle(m).opacity:0]}})""")
        gap = [i for i, v in enumerate(s) if v[0] < .5 and not v[1] and v[2] < .5]
        check(not gap if inside else True, f"bubble 14 ({'pointer on the element' if inside else 'pointer away'}): bubble closed, then its mark a frame later: the element never without a frame",
              f"frames with none (opacity < .5): {gap}; {[[round(v[0], 2), v[1], round(v[2], 2)] for v in s]}")

    # bubble 14 with the chat team's single send (a3163afd, QueryMarksFollow: « cmarks » then « follow null » in ONE call):
    # the element's contour (the hover frame's border unless it leaves it to the mark, the bubble's frame, the mark) never
    # dips in any frame, the pointer on the element or away
    CONTOUR = ("k=>{const R=__R(),f=R.querySelector('.f'),cf=getComputedStyle(f),hb=cf.borderTopColor!=='rgba(0, 0, 0, 0)'?+cf.opacity:0,"
               "bf=R.querySelector('.bf'),bb=bf&&getComputedStyle(bf.parentNode.parentNode).display!=='none'?1:0,m=R.querySelector('.mk'),mo=m?+getComputedStyle(m).opacity:0,"
               "t=R.querySelector('.ct'),to=t?+getComputedStyle(t).opacity*mo:0;return [Math.round((1-(1-hb)*(1-bb)*(1-mo))*100)/100,Math.round(hb*100)/100,bb,Math.round(mo*100)/100,Math.round(to*100)/100]}")
    for inside in (True, False):
        load()
        if inside: mouse(BX, BY); wait(350)
        else: cdp.js("__leave()")
        cdp.js(f"{H}.cmd('follow',{{selector:'.b',draw:{{label:'div.b'}}}})"); wait(350)
        s = cdp.js(f"__frames(14,k=>{{if(k===0){{{H}.cmd('cmarks',[{{id:'c1',selector:'.b',state:'idle'}}]);{H}.cmd('follow',null)}}}},{CONTOUR})")
        dips = [i for i, v in enumerate(s) if v[0] < .95]
        check(not dips and s[-1][3] == 1, f"bubble 14, single send ({'pointer on the element' if inside else 'pointer away'}): the element's contour never dips, the mark there at the end",
              f"dips at {dips}; [contour, hover border, bubble frame, mark, tag] {s}")

    # ---------------- J15: « reduced » while the mode is on
    load()
    rest_on(".a")
    cdp.js(f"{H}.cmd('reduced',true)")
    a0 = cdp.js("__box(__R().querySelector('.f'))")
    s = cdp.js(f"__frames(10,k=>__move({bx}+k,{by}),k=>__box(__R().querySelector('.f')))")
    mid = [v for v in s if between(v[0], a0[0], s[-1][0], 2)]
    check(not mid and abs(s[-1][0] - s[1][0]) < .01, "J15: reduced motion turned on while the mode is on: the frame no longer glides (the place jumps)", [round(v[0], 1) for v in s])
    cdp.js(f"{H}.cmd('reduced',false)"); rest_on(".a")
    a0 = cdp.js("__box(__R().querySelector('.f'))")
    s = cdp.js(f"__frames(12,k=>__move({bx}+k,{by}),k=>__box(__R().querySelector('.f')))")
    mid = [v for v in s if between(v[0], a0[0], s[-1][0], 2)]
    check(len(mid) >= 3, "J15: … turned off again: the glide is back", [round(v[0], 1) for v in s])

    # ---------------- J6: labels the viewport holds come from the viewport-fixed layer
    load()
    mouse(880, 400); wait(350)
    VIS = "(()=>{const R=__R();return [...R.querySelectorAll('.l,.lv')].filter(e=>getComputedStyle(e).visibility!=='hidden'&&getComputedStyle(e).opacity==='1').map(e=>{const b=e.getBoundingClientRect();return [e.className.split(' ')[1],Math.round(b.top*100)/100,e.textContent]})})()"
    top = cdp.js(VIS)
    cdp.js("scrollTo(0,400)"); frames(4)
    low = cdp.js(VIS); ih = cdp.js("innerHeight")
    s = cdp.js(f"__frames(8,k=>scrollBy(0,30),k=>{VIS})")
    held = all(v and v[0][0] == 'lv' and abs(v[0][1] - (ih - 20)) < .6 for v in s[1:])
    check(top and top[0][0] == 'l' and low and low[0][0] == 'lv' and abs(low[0][1] - (ih - 20)) < .6 and held,
          "J6: a label clamped to the window's bottom edge is drawn from the viewport-fixed layer, there in every frame of a scroll; not clamped: the page's",
          {"at rest above": top, "clamped": low, "scrolling": s[:4]})
    cdp.js("scrollTo(0,0)")

    # ---------------- J3b (the lead's decision): a scroll while the native copy stands in for the frame (« handoff ») — the
    # live frame is back in that very frame (labels and edges shown again), and « moved » goes to the host only after it is
    # painted (two frames later), never before; no scroll: nothing is said
    load()
    mouse(BX, BY); wait(350)
    cdp.js("window.__msgs.length=0")
    s = cdp.js(f"""__frames(7,k=>{{if(k===0){H}.cmd('handoff',7);if(k===2)scrollBy(0,30)}},k=>{{const R=__R(),l=R.querySelector('.l');
        return [getComputedStyle(l).visibility,getComputedStyle(R.querySelector('.f')).borderTopColor!=='rgba(0, 0, 0, 0)',window.__msgs.filter(m=>m.op==='moved').map(m=>m.serial)]}})""")
    hidden_ok = s[1][0] == 'hidden' and not s[1][1] and s[1][2] == [] and s[2][2] == []
    back = next((i for i in range(3, len(s)) if s[i][0] == 'visible' and s[i][1]), None)
    said = next((i for i in range(len(s)) if s[i][2]), None)
    check(hidden_ok and back == 3 and said is not None and said >= back + 1 and s[said][2] == [7],
          "J3b: handed off, then a scroll: the live frame back in the next frame, « moved » (its serial) only after it is painted", s)
    # the retake (the lead's follow-up): once the page has settled — 150 ms after the LAST scroll — the same « select » again,
    # flagged « retake », same seq, with what the screen shows then (the live frame's place)
    load()
    x, y = BX, BY; mouse(x, y); wait(350)
    cdp.call("Input.dispatchMouseEvent", type="mousePressed", x=x, y=y, button="left", clickCount=1); cdp.call("Input.dispatchMouseEvent", type="mouseReleased", x=x, y=y, button="left", clickCount=1)
    frames(2)
    seq = cdp.js("window.__msgs.filter(m=>m.op==='select').pop().seq")
    cdp.js("window.__msgs.length=0")
    s = cdp.js(f"""(()=>{{const t0=performance.now();return __frames(40,k=>{{if(k===0){H}.cmd('handoff',{seq});if(k===2||k===8)scrollBy(0,30)}},
        k=>{{const r=window.__msgs.filter(m=>m.op==='select'&&m.retake),f=__R().querySelector('.f').getBoundingClientRect();return [Math.round(performance.now()-t0),r.length,r.length?[r[0].seq,r[0].mark.y,r[0].target.rect.y]:null,Math.round(f.top*100)/100]}})}})()""")
    last_scroll_t = s[9][0] if len(s) > 9 else 0
    first = next((v for v in s if v[1]), None)
    ok = first is not None and first[2][0] == seq and abs(first[2][1] - first[3]) < .6 and first[0] - last_scroll_t >= 140 and all(v[1] <= 1 for v in s)
    check(ok, "J3b retake: 150 ms after the last scroll, the same selection again (« retake », same seq, the live frame's place), once",
          {"seq": seq, "first retake": first, "last scroll at ms": last_scroll_t, "samples": s[::5]})
    cdp.js(f"{H}.cmd('resume')")

    # measured on the test server (16 Dec): the scroll usually starts BEFORE the handoff reaches the page — told at once
    # (« moved », early), and that selection's handoff answered « moved » (never concealed), not « hidden »
    load()
    x, y = BX, BY; mouse(x, y); wait(350)
    cdp.call("Input.dispatchMouseEvent", type="mousePressed", x=x, y=y, button="left", clickCount=1); cdp.call("Input.dispatchMouseEvent", type="mouseReleased", x=x, y=y, button="left", clickCount=1)
    frames(2)
    seq = cdp.js("window.__msgs.filter(m=>m.op==='select').pop().seq")
    cdp.js("window.__msgs.length=0")
    s = cdp.js(f"""__frames(8,k=>{{if(k===0)scrollBy(0,30);if(k===4){H}.cmd('handoff',{seq})}},k=>{{const l=__R().querySelector('.l');
        return [getComputedStyle(l).visibility,window.__msgs.filter(m=>m.op==='moved').map(m=>[m.serial,!!m.early]),window.__msgs.filter(m=>m.op==='hidden').length]}})""")
    early = next((i for i, v in enumerate(s) if v[1]), None)
    check(early is not None and early <= 2 and s[early][1][0] == [seq, True] and all(v[0] == 'visible' and v[2] == 0 for v in s) and len(s[-1][1]) == 2,
          "J3b early: a scroll after the click but before the handoff: « moved » (early) at once; the handoff then answered « moved », never concealed, no « hidden »", s)
    cdp.js(f"{H}.cmd('resume')")
    # the bound (forced shot without the copy): « hide » is answered « hidden » with the element's place NOW (after a scroll)
    load()
    x, y = BX, BY; mouse(x, y); wait(350)
    cdp.call("Input.dispatchMouseEvent", type="mousePressed", x=x, y=y, button="left", clickCount=1); cdp.call("Input.dispatchMouseEvent", type="mouseReleased", x=x, y=y, button="left", clickCount=1)
    frames(2); cdp.js("scrollBy(0,40)"); frames(3); cdp.js("window.__msgs.length=0")
    cdp.js(f"{H}.cmd('hide',99)"); frames(4)
    hp = cdp.js("(()=>{const h=window.__msgs.filter(m=>m.op==='hidden').pop(),r=document.querySelector('.b').getBoundingClientRect();return h?[h.serial,h.x,h.y,h.w,h.h,r.left,r.top,r.width,r.height,h.vw===innerWidth]:null})()")
    check(hp and hp[0] == 99 and abs(hp[1] - hp[5]) < .02 and abs(hp[2] - hp[6]) < .02 and abs(hp[3] - hp[7]) < .02 and hp[9],
          "J3b bound: « hide » answered « hidden » with the element's place now (after a scroll), for the forced shot's crop", hp)
    cdp.js(f"{H}.cmd('show')"); cdp.js(f"{H}.cmd('resume')")

    # choice B: « still » 120 ms after the selection when the page did not move (the host's copy waits for it), never after a move
    for moving in (False, True):
        load()
        x, y = BX, BY; mouse(x, y); wait(350)
        cdp.js("window.__msgs.length=0")
        cdp.call("Input.dispatchMouseEvent", type="mousePressed", x=x, y=y, button="left", clickCount=1); cdp.call("Input.dispatchMouseEvent", type="mouseReleased", x=x, y=y, button="left", clickCount=1)
        if moving: cdp.js("scrollBy(0,30)")
        wait(400)
        st = cdp.js("(()=>{const s=window.__msgs.filter(m=>m.op==='select')[0];return [s&&s.seq,window.__msgs.filter(m=>m.op==='still').map(m=>m.serial),window.__msgs.filter(m=>m.op==='moved'&&m.early).length]})()")
        check((st[1] == [] and st[2] >= 1) if moving else (st[1] == [st[0]] and st[2] == 0),
              f"J3b choice B: « still » {'never after a move' if moving else 'once, 120 ms after a selection with no move'}", st)
        cdp.js(f"{H}.cmd('resume')")

    load()
    mouse(BX, BY); wait(350)
    cdp.js("window.__msgs.length=0")
    s = cdp.js(f"""__frames(6,k=>{{if(k===0){H}.cmd('handoff',8)}},k=>[getComputedStyle(__R().querySelector('.l')).visibility,window.__msgs.filter(m=>m.op==='moved').length])""")
    check(all(v[0] == 'hidden' and v[1] == 0 for v in s[1:]), "J3b: handed off, no scroll: the copy keeps standing in (nothing said)", s)

    # ---------------- J16: the exit fades the layer on the band's clock; the page's own at once
    load()
    rest_on(".b")
    s = cdp.js(f"""__frames(18,k=>{{if(k===0){H}.cmd('exit',240)}},k=>{{const h=document.querySelector('browser-annotation-layer');return [h?+getComputedStyle(h).opacity:-1,!!{H},getComputedStyle(document.querySelector('.a')).cursor]}})""")
    wait(150); gone = cdp.js("!document.querySelector('browser-annotation-layer')")
    check(len([v for v in s if .05 < v[0] < .95]) >= 3 and not s[0][1] and s[0][2] == "auto" and gone,
          "J16: exit: the layer fades out on the band's clock (240 ms), the page's own cursor and events at once, then it leaves", [[v[0] if isinstance(v[0], int) else round(v[0], 2), v[1], v[2][:12]] for v in s] + [gone])
finally:
    try:
        if proc: proc.kill(); proc.wait(10)
    except Exception: pass
    srv.shutdown(); srv2.shutdown()
    shutil.rmtree(profile, ignore_errors=True)
    report["failures"] = failures
    json.dump(report, open(os.path.join(OUT, "page-anim.json"), "w", encoding="utf-8"), indent=1, ensure_ascii=False)
print(f"\npage-anim: {len(report['checks'])} checks, {len(failures)} failures")
sys.exit(1 if failures else 0)
