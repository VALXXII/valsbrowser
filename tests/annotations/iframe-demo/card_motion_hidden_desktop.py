"""Animation audit #13, #14, #15 — the iframe card in the REAL browser, on a never-displayed Windows desktop (the pattern of
card_hidden_desktop.py: nothing on the shared screen, no SendInput, the fake agent only, our own processes stopped by PID).

    python -X utf8 -I tests/annotations/iframe-demo/card_motion_hidden_desktop.py <build-dir> [--ports 5198,5199,9363]

The card's window is sampled every ~2 ms (its rectangle and its layered opacity) — its state frame by frame:
  - #14 the pointer from « Paiement sécurisé » straight onto « Carte » (both of the other site): the card glides there —
    at full opacity, through positions between the two places, ending exactly at the new one (it used to jump);
  - #15 (probable, to confirm) the pointer leaves « Paiement », then enters « Carte » while the card fades out: does the
    card move to its new place while it is still seen (opacity > 2 %)? Tried at several delays after the leave;
  - #13 the page scrolled under the still pointer: the card is hidden at once (no fade where the iframe was).
Evidence: build/iframes-card-motion/replay.txt (every sample timed) and samples.json. Exit code 1 on any failure."""
import argparse, ctypes, ctypes.wintypes as W, json, os, pathlib, re, shutil, subprocess, sys, threading, time, urllib.request

ROOT = pathlib.Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / 'tests' / 'annotations'))
import sandbox_qa as Q   # noqa: E402  (CDP WebSocket)
sys.path.insert(0, str(ROOT / 'tests' / 'agent-guard'))
import agent_guard as G   # noqa: E402  (no agent of this computer: tests/agent-guard)

ap = argparse.ArgumentParser(); ap.add_argument('build'); ap.add_argument('--ports', default='5198,5199,9363')
ap.add_argument('--layout', choices=('top', 'side', 'compact'), default='top',
                help='tabs position: the drawers (and the help panel) dock on the right in « top », on the left against the side panel otherwise (#143)')
args = ap.parse_args()
BUILD = pathlib.Path(args.build).resolve(); SRC = BUILD if (BUILD / 'browser.exe').is_file() else BUILD / 'app'
FAKE = (BUILD.parent / (BUILD.name + '-test') / 'fake-acp-agent.exe').resolve()
assert FAKE.is_absolute() and FAKE.is_file(), 'the fake agent must be an absolute, existing path (the browser runs from its own folder)'
SHOP, OTHER, CDP_PORT = (int(x) for x in args.ports.split(','))
BASE = ROOT / 'build' / 'iframes-card-motion'; APP, WORK = BASE / 'app', BASE / 'work'; AGENTS = WORK / 'agent-configs'; FLOG = WORK / 'fake.log'
URL = f'http://localhost:{SHOP}/'
OUT = BASE / 'replay.txt'
k32 = ctypes.WinDLL('kernel32', use_last_error=True); u32 = ctypes.WinDLL('user32', use_last_error=True)
u32.CreateDesktopW.restype = W.HANDLE
DESK = f'iframes-card-motion-{os.getpid()}'
hdesk = u32.CreateDesktopW(DESK, None, None, 0, 0x10000000, None)
lines_out, failures = [], []
T0 = time.perf_counter()
def say(s): t = time.perf_counter() - T0; lines_out.append(f'{t:8.3f}  {s}'); print(f'{t:8.3f}  {s}', flush=True)
def check(ok, what, detail=''):
    say(('ok   ' if ok else 'FAIL ') + what + (f' — {detail}' if detail != '' else ''))
    if not ok: failures.append(what)
    return ok

# ---------------------------------------------------------------- the copy
shutil.rmtree(BASE, ignore_errors=True); APP.mkdir(parents=True); WORK.mkdir(parents=True)
for f in SRC.iterdir():
    (shutil.copytree(f, APP / f.name) if f.is_dir() else shutil.copy2(f, APP / f.name))
(APP / 'session').write_text('browser-session-2\n0\n1\n' + json.dumps(URL) + '\n0\n', encoding='utf-8', newline='\n')
sys.path.insert(0, str(ROOT / 'tests' / 'chat'))
import chat_qa as C   # noqa: E402  (the tutorial marked as seen: its veil never covers the page)
C.mark_tutorial_seen(APP)
with open(APP / 'settings', 'a', encoding='utf-8', newline='\n') as f: f.write(f'tabs-position={args.layout}\n')   # the layout under test
cfg = APP / 'annotations-chat'; cfg.mkdir(parents=True, exist_ok=True)
(cfg / 'projects.json').write_text(json.dumps({'v': 1, 'layout': 'comment', 'sites': {}}), encoding='utf-8')   # Mode Commentaire
for sub in ('AppData/Roaming/Claude', 'AppData/Local', 'home/.codex'): (AGENTS / sub).mkdir(parents=True, exist_ok=True)

# ---------------------------------------------------------------- the hidden desktop
class SI(ctypes.Structure):
    _fields_ = [('cb', W.DWORD), ('lpReserved', W.LPWSTR), ('lpDesktop', W.LPWSTR), ('lpTitle', W.LPWSTR), ('dwX', W.DWORD), ('dwY', W.DWORD),
                ('dwXSize', W.DWORD), ('dwYSize', W.DWORD), ('dwXCountChars', W.DWORD), ('dwYCountChars', W.DWORD), ('dwFillAttribute', W.DWORD),
                ('dwFlags', W.DWORD), ('wShowWindow', W.WORD), ('cbReserved2', W.WORD), ('lpReserved2', ctypes.c_void_p),
                ('hStdInput', W.HANDLE), ('hStdOutput', W.HANDLE), ('hStdError', W.HANDLE)]
class PI(ctypes.Structure):
    _fields_ = [('hProcess', W.HANDLE), ('hThread', W.HANDLE), ('dwProcessId', W.DWORD), ('dwThreadId', W.DWORD)]
class RECT(ctypes.Structure): _fields_ = [('l', W.LONG), ('t', W.LONG), ('r', W.LONG), ('b', W.LONG)]
def on_desk(fn):
    out = {}
    def body(): u32.SetThreadDesktop(W.HANDLE(hdesk)); out['r'] = fn()
    t = threading.Thread(target=body); t.start(); t.join(); return out.get('r')
def windows_of(pid, cls):
    found = []
    @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def cb(h, _):
        c = ctypes.create_unicode_buffer(64); u32.GetClassNameW(h, c, 64); p = W.DWORD(); u32.GetWindowThreadProcessId(h, ctypes.byref(p))
        if c.value == cls and p.value == pid: found.append(h)
        return True
    u32.EnumWindows(cb, 0); return found
def rect(h): r = RECT(); u32.GetWindowRect(h, ctypes.byref(r)); return (r.l, r.t, r.r, r.b)
def shown(cls):
    """(hwnd, rect) of our visible window of that class, else None."""
    pid = proc.dwProcessId
    def body():
        for h in windows_of(pid, cls):
            if u32.IsWindowVisible(h): return (h, rect(h))
        return None
    return on_desk(body)

proc = None; server = None
def launch():
    global proc, server
    server = subprocess.Popen([sys.executable, str(ROOT / 'tests' / 'annotations' / 'iframe-demo' / 'serve.py'), '--shop', str(SHOP), '--other', str(OTHER)],
                              cwd=str(WORK), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=0x08000000)
    env = dict(os.environ)
    for k in list(env):
        if k.upper().startswith(('BROWSER_CHAT_', 'BROWSER_ANNOTATIONS_', 'WEBVIEW2_')): env.pop(k)
    env['WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS'] = f'--remote-debugging-port={CDP_PORT} --remote-allow-origins=http://127.0.0.1:{CDP_PORT}'
    env['BROWSER_ANNOTATIONS_CONNECT_ROOT'] = str(AGENTS); env['BROWSER_ANNOTATIONS_TEST'] = '1'
    env['BROWSER_CHAT_FAKE_AGENT'] = f'"{FAKE}" --resume --claude-like --start-mode auto --log "{FLOG}"'
    home = BASE / 'home'
    for sub in ('AppData/Roaming', 'AppData/Local', '.local/bin'): (home / sub).mkdir(parents=True, exist_ok=True)
    env['USERPROFILE'] = str(home); env['HOMEDRIVE'] = str(home)[:2]; env['HOMEPATH'] = str(home)[2:]
    env['APPDATA'] = str(home / 'AppData' / 'Roaming'); env['LOCALAPPDATA'] = str(home / 'AppData' / 'Local')
    env['PATH'] = r'C:\Windows\System32;C:\Windows;C:\Windows\System32\WindowsPowerShell\v1.0'
    for k in [k for k in env if k.upper() in ('CLAUDE_CONFIG_DIR', 'CODEX_HOME', 'ANTHROPIC_API_KEY', 'OPENAI_API_KEY', 'NODE_OPTIONS')]: env.pop(k)
    # SAFETY, BEFORE launching: no real CLI reachable, the fake agent the one used, a test environment
    for n in ('claude', 'codex', 'node', 'npx', 'npm'):
        assert shutil.which(n, path=env['PATH']) is None, f'{n} reachable from the sealed PATH: refused'
        for d in (home / '.local' / 'bin', home / 'AppData' / 'Roaming' / 'npm'):
            assert not any((d / (n + x)).exists() for x in ('', '.exe', '.cmd')), f'{n} in the sealed home: refused'
    assert pathlib.Path(env['BROWSER_CHAT_FAKE_AGENT'].split('"')[1]).is_absolute() and FAKE.is_file(), 'fake agent path: refused'
    assert env['BROWSER_ANNOTATIONS_TEST'] == '1' and str(AGENTS).startswith(str(ROOT / 'build')), 'test environment: refused'
    env = G.secure_env(env, work=WORK, exe=APP / 'browser.exe', fake=FAKE)   # the same, through tests/agent-guard
    block = ''.join(f'{k}={v}\0' for k, v in env.items()) + '\0'
    si = SI(); si.cb = ctypes.sizeof(si); si.lpDesktop = 'WinSta0\\' + DESK; si.dwFlags = 1; si.wShowWindow = 1   # normal (1180 x 740 or as restored)
    pi = PI()
    ok = k32.CreateProcessW(str(APP / 'browser.exe'), None, None, None, False, 0x00000400, ctypes.create_unicode_buffer(block), str(APP), ctypes.byref(si), ctypes.byref(pi))
    assert ok, ctypes.get_last_error()
    proc = pi; say(f'>>> browser started (pid {pi.dwProcessId}) on the hidden desktop')
    G.watch(pi.dwProcessId, env, log=APP / 'prototype.log', work=WORK)   # agent processes and launches; pump_log reads the rest
    end = time.time() + 60
    while time.time() < end and not page_target(): time.sleep(0.2)
    assert page_target(), 'page target never came'
    say('>>> page target up')

def quit_browser():
    if not proc: return
    pid = proc.dwProcessId
    for h in on_desk(lambda: windows_of(pid, 'LisiereBrowser')) or []: u32.PostMessageW(h, 0x10, 0, 0)
    if k32.WaitForSingleObject(proc.hProcess, 20000) != 0: subprocess.run(['taskkill', '/T', '/F', '/PID', str(pid)], capture_output=True); say('>>> browser killed (did not close in 20 s)')
    else: say('>>> browser closed')
    if server: subprocess.run(['taskkill', '/T', '/F', '/PID', str(server.pid)], capture_output=True)

# ---------------------------------------------------------------- CDP and the log
def targets():
    try: return json.loads(urllib.request.urlopen(f'http://127.0.0.1:{CDP_PORT}/json', timeout=3).read())
    except Exception: return []
def page_target(): return next((t for t in targets() if t.get('type') == 'page' and t.get('url', '').startswith(URL)), None)
_ws = {}
def ws(t):
    if t['id'] not in _ws: _ws[t['id']] = Q.WS(t['webSocketDebuggerUrl'])
    return _ws[t['id']]
def ev(js):
    t = page_target()
    if not t: return None
    try:
        r = ws(t).call('Runtime.evaluate', {'expression': js, 'returnByValue': True, 'awaitPromise': True}); return r.get('result', {}).get('value')
    except Exception:
        _ws.pop(t['id'], None); return None
def move(x, y): ws(page_target()).call('Input.dispatchMouseEvent', {'type': 'mouseMoved', 'x': x, 'y': y})
def box(sel): return ev("(function(){var e=document.querySelector(%s);if(!e||document.readyState!=='complete')return null;var r=e.getBoundingClientRect();return [r.left,r.top,r.width,r.height,devicePixelRatio]})()" % json.dumps(sel))
def main_hwnd():
    hs = on_desk(lambda: windows_of(proc.dwProcessId, 'LisiereBrowser')) or []; return hs[0] if hs else None
def page_origin():
    """The page's top-left corner in screen pixels: its input window (Chrome_RenderWidgetHostHWND, the largest visible one)."""
    main = main_hwnd(); found = []
    def body():
        @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
        def cb(h, _):
            c = ctypes.create_unicode_buffer(64); u32.GetClassNameW(h, c, 64)
            if c.value == 'Chrome_RenderWidgetHostHWND' and u32.IsWindowVisible(h):
                r = rect(h); found.append(((r[2] - r[0]) * (r[3] - r[1]), r))
            return True
        u32.EnumChildWindows(main, cb, 0)
    on_desk(body)
    return max(found)[1] if found else None
LOG = APP / 'prototype.log'; seen = 0
def pump_log():
    global seen
    try: ls = LOG.read_text(encoding='utf-8', errors='replace').splitlines()
    except OSError: return []
    new = ls[seen:]; seen = len(ls)
    for l in new:
        if l.startswith(('ANNOTATE', 'AGENTS', 'CHAT')): say('    ' + l[:200])
        if (re.match(r'AGENTS (claude|codex): ready \d', l) or 'runtime absent' in l or 'needs_prepare' in l or re.match(r'CHAT prepare ', l) or 'downloaded' in l):
            say('!!! NOT THE FAKE AGENT: ' + l[:160] + ' -> our browser is killed now')
            subprocess.run(['taskkill', '/T', '/F', '/PID', str(proc.dwProcessId)], capture_output=True)
            if server: subprocess.run(['taskkill', '/T', '/F', '/PID', str(server.pid)], capture_output=True)
            OUT.write_text('\n'.join(lines_out), encoding='utf-8'); os._exit(3)
    return new
def wait_log(pat, timeout):
    end = time.time() + timeout
    while time.time() < end:
        for l in pump_log():
            if re.search(pat, l): return True
        time.sleep(0.05)
    return False
def wait_for(fn, timeout):
    end = time.time() + timeout
    while time.time() < end:
        v = fn(); pump_log()
        if v: return v
        time.sleep(0.03)
    return fn()

GetLWA = u32.GetLayeredWindowAttributes
def alpha_of(h):
    key = W.DWORD(); a = ctypes.c_ubyte(); flags = W.DWORD()
    return a.value if GetLWA(h, ctypes.byref(key), ctypes.byref(a), ctypes.byref(flags)) else -1
samples_all = {}
def sample(name, ms, stop=None):
    """The card's (visible, rect, alpha) every ~2 ms for `ms` ms, on the hidden desktop's thread."""
    pid = proc.dwProcessId
    def body():
        out = []; t0 = time.perf_counter()
        while (time.perf_counter() - t0) * 1000 < ms:
            hs = windows_of(pid, 'BrowserAnnotationFrameCard'); h = hs[0] if hs else None
            vis = bool(h and u32.IsWindowVisible(h))
            out.append(((time.perf_counter() - t0) * 1000, vis, rect(h) if h else None, alpha_of(h) if h else -1))
            if stop and stop(out): break
            time.sleep(0.002)
        return out
    s = on_desk(body); samples_all[name] = s; return s

_anim = W.BOOL(); u32.SystemParametersInfoW(0x1042, 0, ctypes.byref(_anim), 0)   # SPI_GETCLIENTAREAANIMATION
say(f'Windows animations (SPI_GETCLIENTAREAANIMATION): {"ON" if _anim.value else "OFF"} — the browser runs in '
    f'{"its normal motion" if _anim.value else "reduced motion"} (plus its own reduce-motion setting where this script sets it)')
try:
    launch()
    assert wait_for(lambda: box('#pay'), 40), 'the demo page never loaded'
    time.sleep(0.5)
    u32.PostMessageW(main_hwnd(), 0x8000 + 1, 3060, 0)   # the browser's own Shortcut message: AnnotateCommand (Ctrl+Maj+A)
    check(wait_log(r'ANNOTATE mode on', 20), 'the annotation mode is on (the browser\'s command)')
    wait_log(r'mode re-armed after a reload', 6); time.sleep(1.0); pump_log()
    p = wait_for(lambda: box('#pay'), 40); m = wait_for(lambda: box('#map'), 10)
    assert p and m, 'the demo page never settled'
    say(f'    #pay {p[:4]}, #map {m[:4]} css px')
    def over(b, dx=0): move(b[0] + 60 + dx, b[1] + 40); time.sleep(0.03); move(b[0] + 70 + dx, b[1] + 50)
    # ---- #14: straight from « Paiement » onto « Carte »: the card glides, at full opacity
    over(p); card = wait_for(lambda: shown('BrowserAnnotationFrameCard'), 3)
    check(bool(card), '#14 setup: the card under « Paiement »')
    if card:
        time.sleep(0.4); start = rect(card[0])
        move(m[0] + 70, m[1] + 50)   # one move: the glide is sampled from its start
        s = sample('glide', 900)
        rects = [x[2] for x in s if x[1] and x[2]]
        distinct = []
        for r in rects:
            if not distinct or r != distinct[-1]: distinct.append(r)
        end = distinct[-1] if distinct else None
        between = [r for r in distinct[1:-1]]
        alphas = [x[3] for x in s if x[1]]
        say(f'    #14 positions: {len(distinct)} distinct, from {start} to {end}; opacity min {min(alphas) if alphas else None}')
        anim = W.BOOL(); u32.SystemParametersInfoW(0x1042, 0, ctypes.byref(anim), 0)   # SPI_GETCLIENTAREAANIMATION: off = reduced motion
        if anim.value:
            check(end is not None and end != start and len(between) >= 2 and min(alphas) >= 250,
                  '#14 another iframe: the card glides there (positions in between, at full opacity) — it used to jump in one frame', {'distinct': distinct[:12]})
        else:
            check(end is not None and end != start and min(alphas) >= 250,
                  '#14 another iframe, reduced motion (Windows animations off on this desktop): the card goes there at once, at full opacity (no glide by design)', {'distinct': distinct[:12]})
        if end and len(distinct) >= 3:
            d = lambda a, b: max(abs(a[0] - b[0]), abs(a[1] - b[1]))
            check(max(d(distinct[i], distinct[i + 1]) for i in range(len(distinct) - 1)) < d(start, end), '#14 no single step covers the whole way')
    # ---- #15 (to confirm): leave « Paiement », enter « Carte » while the card fades out
    reproduced = []
    for delay in (300, 330, 360, 390, 420):
        move(40, 20); wait_for(lambda: shown('BrowserAnnotationFrameCard') is None, 3); time.sleep(0.3)
        over(p); card = wait_for(lambda: shown('BrowserAnnotationFrameCard'), 3)
        if not card: check(False, f'#15 setup: the card under « Paiement » (delay {delay})'); continue
        time.sleep(0.4); home = rect(card[0])
        t0 = time.perf_counter(); move(40, 20)   # leave: 300 ms grace, then the 120 ms fade
        while (time.perf_counter() - t0) * 1000 < delay: time.sleep(0.001)
        over(m)
        s = sample(f'reshow-{delay}', 700)
        # a move while it is SEEN: two consecutive visible samples at different places, the first one still showing (> 2 %)
        vis = [x for x in s if x[1] and x[2]]
        moved_seen = [(a, b) for a, b in zip(vis, vis[1:]) if a[2] != b[2] and 5 < a[3] < 250 and b[0] - a[0] < 10]   # fading (not the #14 glide at full opacity)
        if moved_seen: reproduced.append((delay, moved_seen[:3]))
        say(f'    #15 delay {delay} ms: {len(s)} samples, moved while fading: {len(moved_seen)}')
    check(True, f'#15 measured at 5 delays: {"REPRODUCED " + str(reproduced) if reproduced else "not reproduced (the fading card is hidden before it moves)"}')
    # ---- #13: the page scrolls under the still pointer: hidden at once
    move(40, 20); wait_for(lambda: shown('BrowserAnnotationFrameCard') is None, 3); time.sleep(0.3)
    over(p); card = wait_for(lambda: shown('BrowserAnnotationFrameCard'), 3)
    if check(bool(card), '#13 setup: the card under « Paiement »'):
        ev("document.documentElement.style.minHeight='4000px'"); time.sleep(0.3)   # the page can scroll under the pointer
        ws(page_target()).call('Input.dispatchMouseEvent', {'type': 'mouseWheel', 'x': p[0] + 70, 'y': p[1] + 50, 'deltaX': 0, 'deltaY': 240})
        s = sample('scroll', 500, stop=lambda o: len(o) > 3 and not o[-1][1])
        seen = [x for x in s if x[1]]
        fading = [x for x in seen if 0 <= x[3] < 250]
        gone_at = next((x[0] for x in s if not x[1]), None)
        say(f'    #13 hidden after {gone_at} ms; samples seen fading: {len(fading)}')
        check(gone_at is not None and not fading, '#13 the page scrolled: the card is hidden at once (it faded where the iframe was)')
finally:
    try: quit_browser()
    except Exception as e: say(f'quit: {e}')
    OUT.write_text('\n'.join(lines_out), encoding='utf-8')
    (BASE / 'samples.json').write_text(json.dumps(samples_all), encoding='utf-8')
say(f'{len(failures)} failure(s)' + (': ' + '; '.join(failures) if failures else ''))
sys.exit(1 if failures else 0)
