"""Animation audit, selection zone, phase 2 — the native copy of the selection frame (src/annotation-frame.h) on a REAL
window: does it show a stale state, or freeze the page under it, while the shot is taken? (build/research/anim-select.md
J2, J3). For the test server's visible desktop only, under its screen lock (C:/Users/<user>/orca/vps-tools/VPS-HOWTO.md):
it starts the browser and grabs the screen. Never on the owner's PC.

    python -X utf8 -I tests/annotations/native_copy_probe.py <app-dir> <label> [--ports 5197,9361]

<app-dir> holds browser.exe (a dev-channel build). Copy, profile, log, report and key frames: build/native-copy-<label>/.
SAFETY (tests/agent-guard): no agent at all (the browser's test mode refuses every agent), a sealed home, the profile and
the store under the job's folder, our processes only (stopped by PID), ports of our own.

Scenarios (layout « panel »; a first click opens the panel, then each scenario clicks one element of a fixture page):
  J2  quick click: the pointer reaches an element with a padding and clicks 20 ms later (its inspector not yet shown on
      hover). While the native copy is up, are the hatches missing, and do they appear only when it goes?
  J3a click on an element whose content moves (a CSS animation): while the copy is up, is that area frozen (identical
      consecutive grabs) although it moves before and after?
  J3b click, then a wheel scroll at once: while the copy is up and the page has scrolled around it, does the copy's area
      stay as it was (a rectangle not glued to the page)?
Each grab records the copy layer's visibility and rectangle (its HWND: class BrowserAnnotationLayer, click-through, no
title). Report: report.json (verdict per scenario: reproduced / not reproduced / inconclusive, with the numbers).
--scenario j3b (layout « panel »): the click + wheel scroll of J3b, `--repeat` times, each with its timeline on ONE clock (ms
since 1970): the wheel dispatched, the page's first scroll event and first scrolled frame, the host's « select », copy up +
handoff, « hidden », « moved » received and the copy hidden (its log, UTC), and in the screen grabs the first moved frame and
the frame where the copy is really gone. Pass: gone within 60 ms of the first moved frame, and no grab without any frame
outline in between (no flash). `--late`: the same build without the early « moved » (to measure the cause).
--scenario growth (layout « comment »; the chat team's item, Fix's bubble audit #3): the bubble open on an element, lines
added to its composer one by one; every grab compares the bubble's bottom corners with its rounded rest state — a square
corner (the surface's bottom cut by the window region) in any grab while it grows = reproduced.
"""
import argparse, ctypes, ctypes.wintypes as W, hashlib, json, os, pathlib, re, shutil, subprocess, sys, threading, time, urllib.request

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tests' / 'annotations'))
import sandbox_qa as Q   # noqa: E402  (CDP WebSocket)
from fastgrab import Grabber   # noqa: E402
sys.path.insert(0, str(ROOT / 'tests' / 'agent-guard'))
import agent_guard as G   # noqa: E402
sys.path.insert(0, str(ROOT / 'tests' / 'chat'))
import chat_qa as C   # noqa: E402  (the tutorial marked as seen)

ap = argparse.ArgumentParser()
ap.add_argument('app'); ap.add_argument('label'); ap.add_argument('--ports', default='5197,9361')
ap.add_argument('--scenario', default='copy', choices=('copy', 'growth', 'j3b', 'restless'))
ap.add_argument('--repeat', type=int, default=10)   # j3b: runs
ap.add_argument('--late', action='store_true')      # j3b: BROWSER_ANNOTATIONS_QA_J3B_LATE (the behaviour before the early « moved »)
args = ap.parse_args()
SRC = pathlib.Path(args.app).resolve()
PAGE_PORT, CDP_PORT = (int(x) for x in args.ports.split(','))
BASE = ROOT / 'build' / f'native-copy-{args.label}'
APP, WORK = BASE / 'app', BASE / 'work'; SITE = WORK / 'site'
URL = f'http://127.0.0.1:{PAGE_PORT}/'
k32 = ctypes.WinDLL('kernel32', use_last_error=True); u32 = ctypes.WinDLL('user32', use_last_error=True)
u32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
report = {'scenarios': {}}
# VPS-HOWTO: Windows' « animations in windows » (SPI_GETCLIENTAREAANIMATION): off = the browser's reduced-motion path; written in the report
_anim = W.BOOL(); u32.SystemParametersInfoW(0x1042, 0, ctypes.byref(_anim), 0); report['windows_animations'] = 'on' if _anim.value else 'off'
T0 = time.perf_counter()
def say(s): print(f'{time.perf_counter() - T0:8.3f}  {s}', flush=True)

FIXTURE = """<!doctype html><html><head><meta charset="utf-8"><title>native copy</title>
<style>body{margin:0;font:14px sans-serif;background:#f4f4f3}
.first{margin:30px 0 0 60px;width:160px;height:40px;background:#ddd}
.pad{margin:50px 0 0 60px;width:300px;padding:24px;display:flex;gap:16px;background:#dfe3ea}
.pad>div{width:60px;height:40px;background:#9aa}
.anim{margin:50px 0 0 60px;width:240px;height:70px;background:#eee;overflow:hidden}
.anim>i{display:block;width:60px;height:70px;background:#c33;animation:sl .6s linear infinite alternate}
@keyframes sl{to{transform:translateX(180px)}}
.live{margin:50px 0 0 60px;width:300px;height:60px;background:#cde}
.text{margin:50px 0 0 60px;width:420px;height:90px;background:repeating-linear-gradient(0deg,#cfd6e0 0 6px,#f4f4f3 6px 12px)}
.spacer{height:3000px}</style></head><body>
<div class="first"></div><div class="pad"><div></div><div></div><div></div></div><div class="anim"><i></i></div><div class="text"></div><div class="live"></div><div class="spacer"></div>
<script>function startLive(){var e=document.querySelector('.live'),k=0;(function f(){k++;e.style.height=(60+(k%2))+'px';requestAnimationFrame(f)})()}</script></body></html>"""


def copy_app():
    shutil.rmtree(BASE, ignore_errors=True); APP.mkdir(parents=True); WORK.mkdir(parents=True)
    for f in SRC.iterdir():
        if f.name in ('profile', 'session', 'sessions', 'annotations', 'prototype.log', 'annotations-chat', 'profiles', 'profiles.txt', 'settings'):
            continue
        (shutil.copytree(f, APP / f.name) if f.is_dir() else shutil.copy2(f, APP / f.name))
    (APP / 'session').write_text('browser-session-2\n0\n1\n' + json.dumps(URL + 'probe.html') + '\n0\n', encoding='utf-8', newline='\n')
    C.mark_tutorial_seen(APP)
    cfg = APP / 'annotations-chat'; cfg.mkdir(parents=True, exist_ok=True)
    (cfg / 'projects.json').write_text(json.dumps({'v': 1, 'layout': 'comment' if args.scenario == 'growth' else 'panel', 'sites': {}}), encoding='utf-8')
    SITE.mkdir(parents=True); (SITE / 'probe.html').write_text(FIXTURE, encoding='utf-8')


class PI(ctypes.Structure):
    _fields_ = [('hProcess', W.HANDLE), ('hThread', W.HANDLE), ('dwProcessId', W.DWORD), ('dwThreadId', W.DWORD)]
class SI(ctypes.Structure):
    _fields_ = [('cb', W.DWORD), ('lpReserved', W.LPWSTR), ('lpDesktop', W.LPWSTR), ('lpTitle', W.LPWSTR), ('dwX', W.DWORD), ('dwY', W.DWORD),
                ('dwXSize', W.DWORD), ('dwYSize', W.DWORD), ('dwXCountChars', W.DWORD), ('dwYCountChars', W.DWORD), ('dwFillAttribute', W.DWORD),
                ('dwFlags', W.DWORD), ('wShowWindow', W.WORD), ('cbReserved2', W.WORD), ('lpReserved2', ctypes.c_void_p),
                ('hStdInput', W.HANDLE), ('hStdOutput', W.HANDLE), ('hStdError', W.HANDLE)]
class RECT(ctypes.Structure): _fields_ = [('l', W.LONG), ('t', W.LONG), ('r', W.LONG), ('b', W.LONG)]

proc = None; server = None
def launch():
    global proc, server
    server = subprocess.Popen([sys.executable, '-m', 'http.server', str(PAGE_PORT), '--bind', '127.0.0.1'], cwd=str(SITE),
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=0x08000000)
    env = dict(os.environ)
    for k in list(env):
        if k.upper().startswith(('BROWSER_CHAT_', 'BROWSER_ANNOTATIONS_', 'WEBVIEW2_')): env.pop(k)
    env['WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS'] = f'--remote-debugging-port={CDP_PORT} --remote-allow-origins=http://127.0.0.1:{CDP_PORT}'
    env['BROWSER_ANNOTATIONS_TEST'] = '1'
    if args.late: env['BROWSER_ANNOTATIONS_QA_J3B_LATE'] = '1'
    home = BASE / 'home'
    for sub in ('AppData/Roaming', 'AppData/Local', '.local/bin'): (home / sub).mkdir(parents=True, exist_ok=True)
    env['USERPROFILE'] = str(home); env['HOMEDRIVE'] = str(home)[:2]; env['HOMEPATH'] = str(home)[2:]
    env['APPDATA'] = str(home / 'AppData' / 'Roaming'); env['LOCALAPPDATA'] = str(home / 'AppData' / 'Local')
    env['PATH'] = r'C:\Windows\System32;C:\Windows;C:\Windows\System32\WindowsPowerShell\v1.0'
    for k in [k for k in env if k.upper() in ('CLAUDE_CONFIG_DIR', 'CODEX_HOME', 'ANTHROPIC_API_KEY', 'OPENAI_API_KEY', 'NODE_OPTIONS')]: env.pop(k)
    for n in ('claude', 'codex', 'node', 'npx', 'npm'):
        assert shutil.which(n, path=env['PATH']) is None, f'{n} reachable from the sealed PATH: refused'
    env = G.secure_env(env, work=WORK, exe=APP / 'browser.exe', agent=False)   # no agent at all: the test mode refuses every one
    assert env.get('BROWSER_ANNOTATIONS_TEST') == '1', 'agent guard: the test mode must be on'
    block = ''.join(f'{k}={v}\0' for k, v in env.items()) + '\0'
    si = SI(); si.cb = ctypes.sizeof(si); si.dwFlags = 1; si.wShowWindow = 3   # maximized, on the visible desktop
    pi = PI()
    ok = k32.CreateProcessW(str(APP / 'browser.exe'), None, None, None, False, 0x00000400, ctypes.create_unicode_buffer(block), str(APP), ctypes.byref(si), ctypes.byref(pi))
    assert ok, ctypes.get_last_error()
    proc = pi; say(f'browser started (pid {pi.dwProcessId})')
    G.watch(pi.dwProcessId, env, log=APP / 'prototype.log', work=WORK)
    end = time.time() + 60
    while time.time() < end and not page_target(): time.sleep(0.2)
    assert page_target(), 'page target never came'


def quit_browser():
    global proc, server
    if proc:
        pid = proc.dwProcessId
        for h in windows_of(pid, 'LisiereBrowser'): u32.PostMessageW(h, 0x10, 0, 0)
        if k32.WaitForSingleObject(proc.hProcess, 20000) != 0: subprocess.run(['taskkill', '/T', '/F', '/PID', str(pid)], capture_output=True)
        k32.CloseHandle(proc.hProcess); k32.CloseHandle(proc.hThread); proc = None
    if server: subprocess.run(['taskkill', '/T', '/F', '/PID', str(server.pid)], capture_output=True); server = None


def windows_of(pid, cls):
    found = []
    @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def cb(h, _):
        c = ctypes.create_unicode_buffer(64); u32.GetClassNameW(h, c, 64); p = W.DWORD(); u32.GetWindowThreadProcessId(h, ctypes.byref(p))
        if c.value == cls and p.value == pid: found.append(h)
        return True
    u32.EnumWindows(cb, 0); return found
def win_rect(h): r = RECT(); u32.GetWindowRect(h, ctypes.byref(r)); return (r.l, r.t, r.r, r.b)
def main_hwnd():
    hs = windows_of(proc.dwProcessId, 'LisiereBrowser'); return hs[0] if hs else None
def children(cls):
    found = []
    @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def cb(h, _):
        c = ctypes.create_unicode_buffer(64); u32.GetClassNameW(h, c, 64)
        if c.value == cls: found.append(h)
        return True
    u32.EnumChildWindows(main_hwnd(), cb, 0); return found
def copy_layer():
    """The selection frame's native copy: a child BrowserAnnotationLayer, click-through (WS_EX_TRANSPARENT), no title."""
    for h in children('BrowserAnnotationLayer'):
        ex = u32.GetWindowLongW(h, -20); t = ctypes.create_unicode_buffer(8); u32.GetWindowTextW(h, t, 8)
        if ex & 0x20 and not t.value: return h
    return None
def render_rect():
    best = None
    for h in children('Chrome_RenderWidgetHostHWND'):
        if u32.IsWindowVisible(h):
            r = win_rect(h); a = (r[2] - r[0]) * (r[3] - r[1])
            if not best or a > best[0]: best = (a, r)
    return best[1] if best else None
def command(cmd_id): u32.PostMessageW(main_hwnd(), 0x8000 + 1, cmd_id, 0)


def targets():
    try: return json.loads(urllib.request.urlopen(f'http://127.0.0.1:{CDP_PORT}/json', timeout=3).read())
    except Exception: return []
def page_target(): return next((t for t in targets() if t.get('type') == 'page' and t.get('url', '').startswith(URL + 'probe')), None)
_ws = {}
def ws():
    t = page_target()
    if t['id'] not in _ws: _ws[t['id']] = Q.WS(t['webSocketDebuggerUrl'])
    return _ws[t['id']]
def ev(js):
    r = ws().call('Runtime.evaluate', {'expression': js, 'returnByValue': True}); return r.get('result', {}).get('value')
def mouse(typ, x, y, **extra): ws().call('Input.dispatchMouseEvent', dict({'type': typ, 'x': x, 'y': y}, **extra))
def click(x, y):
    mouse('mousePressed', x, y, button='left', clickCount=1, buttons=1); mouse('mouseReleased', x, y, button='left', clickCount=1, buttons=0)

LOG = APP / 'prototype.log'; seen = 0
def pump_log():
    global seen
    try: ls = LOG.read_text(encoding='utf-8', errors='replace').splitlines()
    except OSError: return []
    new = ls[seen:]; seen = len(ls)
    for l in new:
        if re.match(r'AGENTS (claude|codex): ready \d', l) or re.match(r'CHAT prepare ', l):
            say('!!! an agent: ' + l[:120] + ' -> stopped'); quit_browser(); os._exit(3)
    return new
def wait_log(pat, timeout):
    end = time.time() + timeout
    while time.time() < end:
        for l in pump_log():
            if re.search(pat, l): return l
        time.sleep(0.05)
    return None


def record(box, action, seconds):
    """Grabs `box` (screen px) as fast as it can while `action` runs in this thread's companion, for `seconds`."""
    g = Grabber(box); frames = []; stop = [False]
    def loop():
        while not stop[0]:
            h = copy_layer(); vis = bool(h and u32.IsWindowVisible(h)); rect = win_rect(h) if vis else None
            frames.append((time.perf_counter(), vis, rect, g.grab()))
    th = threading.Thread(target=loop); th.start()
    time.sleep(0.15); action(); time.sleep(seconds); stop[0] = True; th.join()
    return g, frames


def region_hash(g, raw, r):   # r: screen rect, clipped to the grab
    x0, y0 = max(r[0], g.x0), max(r[1], g.y0); x1, y1 = min(r[2], g.x0 + g.w), min(r[3], g.y0 + g.h)
    if x1 <= x0 or y1 <= y0: return None
    h = hashlib.sha1(); row = g.w * 4
    for y in range(y0 - g.y0, y1 - g.y0): h.update(raw[y * row + (x0 - g.x0) * 4: y * row + (x1 - g.x0) * 4])
    return h.hexdigest()
def blue_count(g, raw, r):   # hatch-like pixels: clearly bluer than the element's grey background
    x0, y0 = max(r[0], g.x0), max(r[1], g.y0); x1, y1 = min(r[2], g.x0 + g.w), min(r[3], g.y0 + g.h); n = 0; row = g.w * 4
    for y in range(y0 - g.y0, y1 - g.y0):
        b = raw[y * row + (x0 - g.x0) * 4: y * row + (x1 - g.x0) * 4]
        for i in range(0, len(b), 4):
            if b[i] - b[i + 2] > 45: n += 1   # B - R (BGRX)
    return n
def save(g, raw, name):
    try:
        g.image(raw).save(BASE / name)
    except Exception as e:
        say(f'(no PNG: {e})')


def el_screen(sel):
    pa = render_rect(); k = ev('devicePixelRatio') or 1
    r = ev(f"(function(){{var r=document.querySelector('{sel}').getBoundingClientRect();return [r.left,r.top,r.right,r.bottom]}})()")
    return [pa[0] + r[0] * k, pa[1] + r[1] * k, pa[0] + r[2] * k, pa[1] + r[3] * k], r, k, pa


def verdict(name, reproduced, numbers):
    v = 'inconclusive' if reproduced is None else 'reproduced' if reproduced else 'not reproduced'
    report['scenarios'][name] = {'verdict': v, **numbers}; say(f'{name}: {v} {json.dumps(numbers)[:400]}')


def region_screen(h):
    gdi = ctypes.WinDLL('gdi32'); rg = gdi.CreateRectRgn(0, 0, 0, 0); kind = u32.GetWindowRgn(h, rg); r = RECT(); gdi.GetRgnBox(rg, ctypes.byref(r)); gdi.DeleteObject(rg)
    if kind == 0: return None
    w = win_rect(h); return (w[0] + r.l, w[1] + r.t, w[0] + r.r, w[1] + r.b)
def px(g, raw, x, y):
    x -= g.x0; y -= g.y0
    if not (0 <= x < g.w and 0 <= y < g.h): return None
    i = (y * g.w + x) * 4; return (raw[i + 2], raw[i + 1], raw[i])
def near(a, b, t=24): return a is not None and b is not None and all(abs(p - q) <= t for p, q in zip(a, b))


def growth():
    s, r, k, pa = el_screen('.first'); x, y = (r[0] + r[2]) / 2, (r[1] + r[3]) / 2
    mouse('mouseMoved', x, y); time.sleep(0.3); click(x, y)
    assert wait_log(r'bubble shown', 10), 'the bubble never showed'
    time.sleep(1.5); pump_log()
    hb = next(iter(windows_of(proc.dwProcessId, 'BrowserChatBubble')), None); assert hb, 'no bubble window'
    bub = next((t for t in targets() if t.get('type') == 'page' and t.get('url', '').startswith('https://chat.browser.internal')
                and Q.WS(t['webSocketDebuggerUrl']).call('Runtime.evaluate', {'expression': "document.documentElement.classList.contains('bub')", 'returnByValue': True}).get('result', {}).get('value')), None)
    assert bub, 'no bubble page'
    bw = Q.WS(bub['webSocketDebuggerUrl'])
    def bjs(js): return bw.call('Runtime.evaluate', {'expression': js, 'returnByValue': True}).get('result', {}).get('value')
    bjs("document.getElementById('composer-input').focus()")
    rest = region_screen(hb); assert rest, 'no bubble region'
    box = (rest[0] - 20, rest[1] - 260, rest[2] + 20, rest[3] + 280)
    g0 = Grabber(box); raw0 = g0.grab()
    cx = (rest[0] + rest[2]) // 2
    surf = px(g0, raw0, cx, rest[3] - 3); page = px(g0, raw0, rest[0] - 6, rest[3] + 6)
    corner_rest = [px(g0, raw0, rest[0] + 2, rest[3] - 2), px(g0, raw0, rest[2] - 3, rest[3] - 2)]
    if not corner_rest[0] or near(corner_rest[0], surf):
        verdict('growth', None, {'why': 'the bottom corner of the bubble is not rounded at rest (cannot judge)', 'surface': surf, 'corner': corner_rest}); return
    g = Grabber(box); frames = []; stop = [False]
    def loop():
        while not stop[0]: frames.append((time.perf_counter(), region_screen(hb), g.grab()))
    th = threading.Thread(target=loop); th.start(); time.sleep(0.15)
    for n in range(6):
        bjs(f"document.execCommand('insertText',false,'ligne {n} du message'); document.execCommand('insertLineBreak')"); time.sleep(0.18)
    for n in range(6):
        bjs(r"(function(){var c=document.getElementById('composer-input');var t=c.innerText.replace(/\n+$/,'').split('\n');t.pop();c.innerText=t.join('\n');c.dispatchEvent(new InputEvent('input',{bubbles:true}))})()"); time.sleep(0.18)
    time.sleep(0.4); stop[0] = True; th.join()
    square = []; heights = []
    for i, (t, rg, raw) in enumerate(frames):
        if not rg: continue
        heights.append(rg[3] - rg[1])
        c = [px(g, raw, rg[0] + 2, rg[3] - 2), px(g, raw, rg[2] - 3, rg[3] - 2)]
        if any(near(v, surf) and not near(v, page) for v in c): square.append(i)
    if square: save(g, frames[square[0]][2], 'growth-square-corner.png')
    save(g, frames[len(frames) // 2][2], 'growth-mid.png')
    verdict('growth', bool(square), {'grabs': len(frames), 'square_corner_grabs': len(square), 'heights_px': sorted(set(heights))[:12], 'surface': surf, 'page': page})
    # the bubble closed (Échap in it) with the pointer resting on its element (the chat team's bubble 14, one send): the
    # element's outline — its frame's left edge, then the conversation mark's, the same pixels — in every grab
    time.sleep(0.6); pump_log()
    s2, r2, k2, pa2 = el_screen('.first')
    ex, ey = int(round(s2[0] - 4 * k2 + 1)), int(round((s2[1] + s2[3]) / 2))   # 1 px inside the frame's 2 px left border
    g2 = Grabber((ex - 10, ey - 10, ex + 10, ey + 10)); out2 = []; stop2 = [False]
    def loop2():
        while not stop2[0]: out2.append((time.perf_counter(), g2.grab()))
    th2 = threading.Thread(target=loop2); th2.start(); time.sleep(0.15)
    for typ in ('keyDown', 'keyUp'):
        bw.call('Input.dispatchKeyEvent', {'type': typ, 'key': 'Escape', 'code': 'Escape', 'windowsVirtualKeyCode': 27, 'nativeVirtualKeyCode': 27})
    time.sleep(0.8); stop2[0] = True; th2.join()
    accent = (62, 103, 255)
    edge = [px(g2, raw, ex, ey) for t, raw in out2]
    weak = [i for i, v in enumerate(edge) if v and not near(v, accent, 40)]
    if weak: save(g2, out2[weak[0]][1], 'close-weak-edge.png')
    verdict('close_dip', bool(weak) if edge and near(edge[0], accent, 40) else None,
            {'grabs': len(out2), 'weak_edge_grabs': len(weak), 'first': edge[0] if edge else None, 'weakest': min(edge, key=lambda v: v[2] if v else 999) if edge else None,
             'closed': bool(wait_log(r'bubble (closed|hidden)', 2))})


UTC0 = time.time() * 1000 - time.perf_counter() * 1000   # perf_counter -> ms since 1970
def utc(perf): return UTC0 + perf * 1000
def accent_px(g, raw, r):   # pixels of the frame's accent (#3E67FF-ish) in r
    x0, y0 = max(r[0], g.x0), max(r[1], g.y0); x1, y1 = min(r[2], g.x0 + g.w), min(r[3], g.y0 + g.h); n = 0; row = g.w * 4
    for y in range(y0 - g.y0, y1 - g.y0):
        b = raw[y * row + (x0 - g.x0) * 4: y * row + (x1 - g.x0) * 4]
        for i in range(0, len(b), 4):
            if b[i] > 200 and b[i + 2] < 110 and 70 < b[i + 1] < 140: n += 1
    return n


def restless_runs(n=3):
    # the lead's review of 683e2623: an element that never stops moving (its height changes every frame: a reflow each frame)
    # never lets the page settle — the shot must still come (forced, WITHOUT the native copy, after the 1 s bound), and the
    # resume owed to the page must be sent (the page not left frozen)
    rows = []
    ev('window.scrollTo(0,0)'); time.sleep(0.4); ev('startLive()'); time.sleep(0.3)
    for run in range(n):
        s, r, k, pa = el_screen('.live'); box = (int(s[0]) - 40, int(s[1]) - 40, int(s[2]) + 40, int(s[3]) + 40)
        x, y = (r[0] + r[2]) / 2, (r[1] + r[3]) / 2
        mouse('mouseMoved', x, y); time.sleep(0.4)
        before = len(LOG.read_text(encoding='utf-8', errors='replace').splitlines()) if LOG.exists() else 0
        t0 = [0]
        def act(): t0[0] = time.time() * 1000; click(x, y)
        g, fr = record(box, act, 2.4)
        time.sleep(0.6)
        lines = LOG.read_text(encoding='utf-8', errors='replace').splitlines()[before:] if LOG.exists() else []
        def first(pat):
            for l in lines:
                m = re.search(pat, l)
                if m: return int(m.group(1))
            return None
        forced = first(r'j3b forced shot.*utc=(\d+)'); cap = next((l for l in lines if l.startswith('ANNOTATE capture ') and 'unavailable' not in l), None)
        cap_t = first(r'ANNOTATE capture \d+x\d+.* utc-ms=(\d+)'); resumed = first(r'j3b resume sent \(owed\) utc=(\d+)')
        up = [i for i, f in enumerate(fr) if f[1]]
        row = {'run': run + 1, 'forced_ms': (forced - round(t0[0])) if forced else None, 'picture_ms': (cap_t - round(t0[0])) if cap_t else None, 'picture': bool(cap),
               'copy_up_grabs': len(up), 'resume_sent_ms': (resumed - round(t0[0])) if resumed else None, 'failed': [l[:120] for l in lines if 'capture unavailable' in l]}
        rows.append(row); say(f'restless run {run + 1}: {json.dumps(row)}')
        pump_log(); time.sleep(0.5)
    ok = [r for r in rows if r['picture'] and r['forced_ms'] is not None and r['copy_up_grabs'] == 0 and r['resume_sent_ms'] is not None]
    verdict('J3b-restless', len(ok) != len(rows), {'runs': len(rows), 'pass': len(ok), 'rows': rows})


def j3b_runs():
    rows = []
    for run in range(args.repeat):
        ev('window.scrollTo(0,0)'); time.sleep(0.6); pump_log()
        s, r, k, pa = el_screen('.text'); box = (int(s[0]) - 60, int(s[1]) - 160, int(s[2]) + 60, int(s[3]) + 60)
        x, y = (r[0] + r[2]) / 2, (r[1] + r[3]) / 2
        mouse('mouseMoved', x, y); time.sleep(0.4)
        ev("(function(){window.__sc=[];window.__ff=0;var y0=scrollY;addEventListener('scroll',function(e){window.__sc.push(performance.timeOrigin+e.timeStamp)},{capture:true,passive:true});"
           "function f(){if(!window.__ff&&scrollY!==y0)window.__ff=performance.timeOrigin+performance.now();if(!window.__ff)requestAnimationFrame(f)}requestAnimationFrame(f)})()")
        logs_before = len(LOG.read_text(encoding='utf-8', errors='replace').splitlines()) if LOG.exists() else 0
        tw = [0]
        def act():
            click(x, y); time.sleep(0.01); tw[0] = time.time() * 1000; mouse('mouseWheel', x, y, deltaX=0, deltaY=100)
        g, fr = record(box, act, 1.4)
        time.sleep(1.2)   # the retake (settle 150 ms) and the resume
        sc = ev('window.__sc') or []; ff = ev('window.__ff') or 0
        lines = LOG.read_text(encoding='utf-8', errors='replace').splitlines()[logs_before:] if LOG.exists() else []
        def num(pat):
            for l in lines:
                m = re.search(pat, l)
                if m: return int(m.group(1))
            return None
        host = {'select': num(r'j3b select seq=\d+ host-got=(\d+)'), 'copy_start': num(r'j3b copy seq=\d+ start=(\d+)'), 'copy_up_handoff': num(r'j3b copy seq=\d+ start=\d+ up\+handoff-sent=(\d+)'),
                'hidden': num(r'j3b hidden seq=\d+ host-got=(\d+)'), 'moved_page_move': num(r'j3b moved.*page-move=(\d+)'), 'moved_page_post': num(r'j3b moved.*page-post=(\d+)'),
                'moved_host_got': num(r'j3b moved.*host-got=(\d+)'), 'moved_copy_hidden': num(r'j3b moved.*copy-hidden=(\d+)'), 'early': any('j3b moved early' in l for l in lines),
                'copy_hidden_after_shot': num(r'j3b copy-hidden \(after the shot\) utc=(\d+)'), 'retaken': any('shot retaken' in l for l in lines),
                'captures': [l[:120] for l in lines if l.startswith('ANNOTATE capture')]}
        up = [i for i, f in enumerate(fr) if f[1]]
        strip = [box[0] + 2, box[1] + 2, box[2] - 2, box[1] + 40]   # page above the element: moves with the page only
        hst = [region_hash(g, f[3], strip) for f in fr]
        moved = next((i for i in range(1, len(fr)) if hst[i] != hst[0]), None)
        # the original copy = the first contiguous block of grabs with the layer up; a later block is the retake's copy (put up
        # after the page settled, at the new place): judged apart — the page must not move under it
        first_end = None
        if up:
            first_end = up[0]
            while first_end + 1 < len(fr) and fr[first_end + 1][1]: first_end += 1
        last_up = first_end
        gone = (first_end + 1 if first_end + 1 < len(fr) else None) if first_end is not None else None
        later = [i for i in up if first_end is not None and i > first_end + 1]
        retake_moving = [i for i in later if i > 0 and hst[i] != hst[i - 1]]
        acc = [accent_px(g, f[3], box) for f in fr]
        base = sorted(acc[: max(1, (up[0] if up else 5))])[-1] if acc else 0
        flash = [i for i in range((up[0] if up else 0), min(len(fr), (gone or 0) + 8)) if base and acc[i] < base * 0.3]
        t_moved = utc(fr[moved][0]) if moved is not None else None
        t_gone = utc(fr[gone][0]) if gone is not None else None
        outlived = (round(t_gone - t_moved) if (t_moved and t_gone and t_gone > t_moved) else (0 if (t_moved and t_gone) else None)) if up else 0   # no copy put up: nothing outlived
        row = {'run': run + 1, 'wheel': round(tw[0]), 'page_first_scroll_event': round(sc[0]) if sc else None, 'page_first_scrolled_frame': round(ff) if ff else None,
               'screen_first_moved_grab': round(t_moved) if t_moved else None, 'screen_copy_gone_grab': round(t_gone) if t_gone else None,
               'copy_up_grabs': len(up), 'copy_outlived_first_move_ms': outlived, 'flash_grabs': len(flash), 'retake_copy_grabs': len(later),
               'page_moved_under_retake_copy': len(retake_moving), 'host': host}
        # the measure that matters (choice B): did the page scroll while a copy was up? For each copy (its « up » in the host's
        # log), the page's scroll events between that and its hiding (host log, then the screen grab where the layer is gone)
        ups = [int(m.group(1)) for l in lines for m in [re.search(r'j3b copy seq=\d+ start=\d+ up\+handoff-sent=(\d+)', l)] if m]
        hides = sorted([int(m.group(1)) for l in lines for m in [re.search(r'copy-hidden=(\d+)', l) or re.search(r'copy-hidden \(after the shot\) utc=(\d+)', l)] if m])
        stale = 0
        for u in ups:
            h = next((v for v in hides if v >= u), None)
            during = [v for v in sc if u < v < (h or u + 2000)]
            if during:
                gone_t = next((utc(f[0]) for f in fr if not f[1] and utc(f[0]) > (h or u)), None)
                stale = max(stale, round((gone_t or (h or u + 2000)) - during[0]))
        row['copy_up_while_page_scrolled_ms'] = stale; row['copies'] = len(ups)
        rows.append(row)
        rel = lambda v: (round(v - tw[0]) if v else None)
        say(f"j3b run {run + 1}: rel. to the wheel (ms): page scroll {rel(row['page_first_scroll_event'])}, page frame {rel(row['page_first_scrolled_frame'])}, "
            f"screen moved {rel(row['screen_first_moved_grab'])}; host select {rel(host['select'])}, copy start {rel(host['copy_start'])}, copy up+handoff {rel(host['copy_up_handoff'])}, "
            f"hidden {rel(host['hidden'])}, moved: page-move {rel(host['moved_page_move'])} page-post {rel(host['moved_page_post'])} host-got {rel(host['moved_host_got'])} "
            f"copy-hidden {rel(host['moved_copy_hidden'])}{' (early)' if host['early'] else ''}, after-shot hide {rel(host['copy_hidden_after_shot'])}; screen gone {rel(row['screen_copy_gone_grab'])}; "
            f"outlived {outlived} ms, flash grabs {len(flash)}, retaken {host['retaken']} (its copy {len(later)} grabs, page moving under it {len(retake_moving)}), "
            f"not put up: {any('copy not put up' in l for l in lines)}, still: {rel(num(r'j3b still seq=\d+ host-got=(\d+)'))}")
        try: ev("document.activeElement&&document.activeElement.blur&&document.activeElement.blur()")
        except Exception: pass
        pump_log()
    # every run must end with its picture (a shot, retaken if spoilt): a capture line in the log
    ok = [r for r in rows if r['copy_up_while_page_scrolled_ms'] <= 60 and r['flash_grabs'] == 0 and r['copies'] >= 1 and r['host']['captures']]
    verdict('J3b-runs', len(ok) != len(rows), {'mode': 'late (before)' if args.late else 'early (fix)', 'runs': len(rows), 'pass': len(ok),
            'copy_up_while_page_scrolled_ms': [r['copy_up_while_page_scrolled_ms'] for r in rows], 'copies': [r['copies'] for r in rows],
            'outlived_first_move_ms (screen strip, labels included)': [r['copy_outlived_first_move_ms'] for r in rows], 'flash_grabs': [r['flash_grabs'] for r in rows]})
    report['j3b_runs'] = rows


try:
    copy_app(); launch(); time.sleep(2); pump_log()
    if args.scenario == 'restless':
        command(3060); assert wait_log(r'ANNOTATE mode on', 20), 'mode never on'
        time.sleep(2)
        s0, r0, k0, pa0 = el_screen('.first'); mouse('mouseMoved', (r0[0] + r0[2]) / 2, (r0[1] + r0[3]) / 2); time.sleep(0.3); click((r0[0] + r0[2]) / 2, (r0[1] + r0[3]) / 2)
        wait_log(r'ANNOTATE capture', 10); time.sleep(3); pump_log()   # the panel opens at the first selection
        restless_runs(); raise SystemExit(0)
    if args.scenario == 'j3b':
        command(3060); assert wait_log(r'ANNOTATE mode on', 20), 'mode never on'
        time.sleep(2)
        s0, r0, k0, pa0 = el_screen('.first'); mouse('mouseMoved', (r0[0] + r0[2]) / 2, (r0[1] + r0[3]) / 2); time.sleep(0.3); click((r0[0] + r0[2]) / 2, (r0[1] + r0[3]) / 2)
        wait_log(r'ANNOTATE capture', 10); time.sleep(3); pump_log()   # the panel opens at the first selection
        j3b_runs(); raise SystemExit(0)
    if args.scenario == 'growth':
        command(3060); assert wait_log(r'ANNOTATE mode on', 20), 'mode never on'
        time.sleep(2); growth(); raise SystemExit(0)
    command(3060)
    assert wait_log(r'ANNOTATE mode on', 20), 'mode never on'
    time.sleep(2)
    # the panel opens at the first selection (its slide resizes the page): done once, before the scenarios
    s, r, k, pa = el_screen('.first'); mouse('mouseMoved', (r[0] + r[2]) / 2, (r[1] + r[3]) / 2); time.sleep(0.3); click((r[0] + r[2]) / 2, (r[1] + r[3]) / 2)
    wait_log(r'ANNOTATE capture', 10); time.sleep(3); pump_log()

    # ---- J2: a quick click (20 ms after reaching the element: its inspector not yet shown on hover)
    s, r, k, pa = el_screen('.pad'); box = (int(s[0]) - 40, int(s[1]) - 40, int(s[2]) + 40, int(s[3]) + 40)
    mouse('mouseMoved', 30, (r[1] + r[3]) / 2); time.sleep(0.4)
    band = [int(s[0]) + 2, int(s[1]) + 2, int(s[2]) - 2, int(s[1] + 20 * k)]   # the top padding band (24 px), inside the element
    def quick():
        mouse('mouseMoved', r[0] + 8, (r[1] + r[3]) / 2); time.sleep(0.02); click(r[0] + 8, (r[1] + r[3]) / 2)
    g, fr = record(box, quick, 1.6)
    up = [i for i, f in enumerate(fr) if f[1]]
    if up:
        during = [blue_count(g, fr[i][3], band) for i in up]; after = blue_count(g, fr[-1][3], band)
        before_copy = [blue_count(g, f[3], band) for f in fr[:up[0]]]
        save(g, fr[up[0]][3], 'j2-copy-first.png'); save(g, fr[-1][3], 'j2-after.png')
        verdict('J2', max(during) < after * 0.3 and after > 50, {'copy_frames': len(up), 'copy_ms': round((fr[up[-1]][0] - fr[up[0]][0]) * 1000),
                'hatch_px_during_copy': [min(during), max(during)], 'hatch_px_after': after, 'hatch_px_before_copy_last': before_copy[-3:]})
    else:
        verdict('J2', None, {'why': 'the copy layer was never seen visible', 'grabs': len(fr)})
    pump_log(); ev(f"window.scrollTo(0,0)"); time.sleep(0.5)

    # ---- J3a: an element whose content moves: frozen under the copy?
    s, r, k, pa = el_screen('.anim'); box = (int(s[0]) - 40, int(s[1]) - 40, int(s[2]) + 40, int(s[3]) + 40)
    mouse('mouseMoved', (r[0] + r[2]) / 2, (r[1] + r[3]) / 2); time.sleep(0.4)
    g, fr = record(box, lambda: click((r[0] + r[2]) / 2, (r[1] + r[3]) / 2), 1.6)
    up = [i for i, f in enumerate(fr) if f[1]]
    inner = [int(s[0]) + 4, int(s[1]) + 4, int(s[2]) - 4, int(s[3]) - 4]
    if len(up) >= 3:
        hs = [region_hash(g, f[3], inner) for f in fr]
        same_during = sum(1 for a, b in zip(up, up[1:]) if b == a + 1 and hs[a] == hs[b]); pairs_during = sum(1 for a, b in zip(up, up[1:]) if b == a + 1)
        outside = [i for i in range(1, len(fr)) if not fr[i][1] and not fr[i - 1][1]]
        changes_out = sum(1 for i in outside if hs[i] != hs[i - 1])
        save(g, fr[up[0]][3], 'j3a-copy-first.png'); save(g, fr[up[-1]][3], 'j3a-copy-last.png'); save(g, fr[-1][3], 'j3a-after.png')
        verdict('J3a', pairs_during > 0 and same_during == pairs_during and changes_out > 3, {'copy_frames': len(up), 'copy_ms': round((fr[up[-1]][0] - fr[up[0]][0]) * 1000),
                'identical_pairs_under_copy': f'{same_during}/{pairs_during}', 'changing_pairs_without_copy': f'{changes_out}/{len(outside)}'})
    else:
        verdict('J3a', None, {'why': 'the copy layer was seen in fewer than 3 grabs', 'grabs': len(fr), 'up': len(up)})
    pump_log(); time.sleep(0.5)

    # ---- J3b: click, then a wheel scroll at once: the copy's rectangle not glued to the page?
    s, r, k, pa = el_screen('.text'); box = (int(s[0]) - 60, int(s[1]) - 120, int(s[2]) + 60, int(s[3]) + 120)
    mouse('mouseMoved', (r[0] + r[2]) / 2, (r[1] + r[3]) / 2); time.sleep(0.4)
    def click_scroll():
        x, y = (r[0] + r[2]) / 2, (r[1] + r[3]) / 2
        click(x, y); time.sleep(0.01); mouse('mouseWheel', x, y, deltaX=0, deltaY=100)   # 100: not a multiple of the stripes' 12 px
    g, fr = record(box, click_scroll, 1.6)
    up = [i for i, f in enumerate(fr) if f[1]]
    if up:
        lr = fr[up[0]][2]; inside = [int(s[0] + 8 * k), int(s[1] + 8 * k), int(s[2] - 8 * k), int(s[3] - 8 * k)]   # the element's content (no mark there)
        edge = [int(s[0]), int(s[1] - 4 * k), int(s[2]), int(s[1] - 2 * k)]   # the frame's top edge where it was at the click
        strip = [box[0] + 2, box[1] + 2, box[2] - 2, min(box[1] + 30, lr[1] - 2)]   # page above the copy: scrolls with the page
        hin = [region_hash(g, f[3], inside) for f in fr]; hst = [region_hash(g, f[3], strip) for f in fr]; hed = [region_hash(g, f[3], edge) for f in fr]
        moved_while_up = [i for i in up if i > 0 and hst[i] != hst[up[0]]]
        frozen = [i for i in moved_while_up if hin[i] == hin[up[0]]]
        save(g, fr[up[0]][3], 'j3b-copy-first.png'); save(g, fr[up[-1]][3], 'j3b-copy-last.png'); save(g, fr[-1][3], 'j3b-after.png')
        sy = ev('scrollY')
        stale = [i for i in moved_while_up if hed[i] == hed[up[0]]]
        verdict('J3b', (len(frozen) > 0) if moved_while_up else None, {'copy_frames': len(up), 'copy_ms': round((fr[up[-1]][0] - fr[up[0]][0]) * 1000),
                'page_moved_while_copy_up': len(moved_while_up), 'content_frozen_meanwhile': len(frozen), 'scrollY_end': sy})
        # the lead's J3b decision (end the copy at the first scroll): the copy may outlive the page's first move only by the two
        # frames the live frame needs to be painted again (+ one message): more than 60 ms = the old behaviour (~200 ms)
        outlived = round((fr[up[-1]][0] - fr[moved_while_up[0]][0]) * 1000) if moved_while_up else None
        verdict('J3b-marks', (outlived > 60) if outlived is not None else None, {'page_moved_while_copy_up': len(moved_while_up), 'frame_edge_left_at_the_old_place': len(stale),
                'copy_outlived_the_first_move_ms': outlived})
    else:
        verdict('J3b', None, {'why': 'the copy layer was never seen visible', 'grabs': len(fr)})
    for l in pump_log():
        if 'ANNOTATE capture' in l: report.setdefault('captures', []).append(l[:300])
finally:
    try: quit_browser()
    except Exception as e: say(f'quit: {e}')
    BASE.mkdir(parents=True, exist_ok=True)
    (BASE / 'report.json').write_text(json.dumps(report, indent=1), encoding='utf-8')
    try:
        logs = (APP / 'prototype.log').read_text(encoding='utf-8', errors='replace').splitlines()
        report['captures_log'] = [l[:300] for l in logs if l.startswith('ANNOTATE capture') or 'native frame' in l][:20]
        (BASE / 'report.json').write_text(json.dumps(report, indent=1), encoding='utf-8')
    except OSError: pass
say('report: ' + str(BASE / 'report.json'))
