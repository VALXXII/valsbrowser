"""Animation audit #16 and #30 — to confirm in the REAL browser on the test server's desktop (real clicks: SendInput),
before any fix. Run ONLY on the test server, inside its screen lock (C:\\work\\locks\\screen.lock); never on a person's PC.

    python -X utf8 -I tests/annotations/cards_menu_real_window.py <build-dir> [--rounds 30]

<build-dir> holds browser.exe and its fake agent in <build-dir>-test/. A copy, its profile and log: build/cards-menu-real/
(replay.txt: every line timed; captures/: the screen around the menu).
  - #16 the live-site card (« Annoter » on a page the mode does not take: here a data: page) is opened by the browser's own
    command, then « Annoter » is clicked again with the real mouse. Expected: the card goes. The audit's suspicion: the click
    first deactivates the card (it starts to fade), then the button's handler finds it « not visible » and opens a NEW card
    (its window destroyed and made again, a new fade-in). Evidence: the card windows sampled every ~2 ms (handle, shown,
    opacity) and the log's « live-site card shown » lines.
  - #30 the shared menu with reduced motion (setting reduce-motion=1): opened twice in a row on different targets (a link,
    then the page), the second time its reused window is shown before it is painted. The screen around the menu is captured
    (BitBlt of the composed desktop) as fast as possible from the moment the window is visible, then once settled; a first
    capture that differs from the settled one is a frame of something else (the previous menu's image, or nothing painted).
SAFETY: the fake agent only (absolute existing path, sealed home, PATH = Windows only, tests/agent-guard watching); our own
processes only, stopped by PID; the desktop left clean (our windows closed). Exit code 1 on a setup failure only: the two
measures are reported (confirmed or not), never « failed »."""
import argparse, ctypes, ctypes.wintypes as W, hashlib, json, os, pathlib, re, shutil, subprocess, sys, time

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tests' / 'agent-guard'))
import agent_guard as G   # noqa: E402
sys.path.insert(0, str(ROOT / 'tests' / 'chat'))
import chat_qa as C   # noqa: E402  (mark_tutorial_seen)

ap = argparse.ArgumentParser(); ap.add_argument('build'); ap.add_argument('--rounds', type=int, default=30)
args = ap.parse_args()
BUILD = pathlib.Path(args.build).resolve(); SRC = BUILD if (BUILD / 'browser.exe').is_file() else BUILD / 'app'
FAKE = (BUILD.parent / (BUILD.name + '-test') / 'fake-acp-agent.exe').resolve()
assert FAKE.is_absolute() and FAKE.is_file(), 'the fake agent must be an absolute, existing path'
BASE = ROOT / 'build' / 'cards-menu-real'; APP, WORK = BASE / 'app', BASE / 'work'; AGENTS = WORK / 'agent-configs'; FLOG = WORK / 'fake.log'
CAPS = BASE / 'captures'; OUT = BASE / 'replay.txt'
PAGE = ('data:text/html,<meta charset=utf-8><body style="margin:0;background:%23f4f3f1;font:16px sans-serif">'
        '<a href="http://link.invalid/" style="position:fixed;left:40px;top:40px;width:260px;height:160px;display:block;background:%23dde">un lien</a>'
        '<p style="position:fixed;left:40px;top:320px">la page</p></body>')
k32 = ctypes.WinDLL('kernel32', use_last_error=True); u32 = ctypes.WinDLL('user32', use_last_error=True); g32 = ctypes.WinDLL('gdi32')
u32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))   # per monitor v2: real pixels
lines_out, setup_failures = [], []
T0 = time.perf_counter()
def say(s): t = time.perf_counter() - T0; lines_out.append(f'{t:8.3f}  {s}'); print(f'{t:8.3f}  {s}', flush=True)

shutil.rmtree(BASE, ignore_errors=True); APP.mkdir(parents=True); WORK.mkdir(parents=True); CAPS.mkdir(parents=True)
for f in SRC.iterdir(): (shutil.copytree(f, APP / f.name) if f.is_dir() else shutil.copy2(f, APP / f.name))
(APP / 'session').write_text('browser-session-2\n0\n1\n' + json.dumps(PAGE) + '\n0\n', encoding='utf-8', newline='\n')
C.mark_tutorial_seen(APP)
for sub in ('AppData/Roaming/Claude', 'AppData/Local', 'home/.codex'): (AGENTS / sub).mkdir(parents=True, exist_ok=True)

class RECT(ctypes.Structure): _fields_ = [('l', W.LONG), ('t', W.LONG), ('r', W.LONG), ('b', W.LONG)]
def windows_of(pid, cls):
    found = []
    @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def cb(h, _):
        c = ctypes.create_unicode_buffer(64); u32.GetClassNameW(h, c, 64); p = W.DWORD(); u32.GetWindowThreadProcessId(h, ctypes.byref(p))
        if c.value == cls and p.value == pid: found.append(h)
        return True
    u32.EnumWindows(cb, 0); return found
def rect(h): r = RECT(); u32.GetWindowRect(h, ctypes.byref(r)); return (r.l, r.t, r.r, r.b)
def alpha_of(h):
    key = W.DWORD(); a = ctypes.c_ubyte(); flags = W.DWORD()
    return a.value if u32.GetLayeredWindowAttributes(h, ctypes.byref(key), ctypes.byref(a), ctypes.byref(flags)) else -1
def visible_of(cls):
    for h in windows_of(proc_pid, cls):
        if u32.IsWindowVisible(h): return h
    return None

# ---------------------------------------------------------------- real input (SendInput)
class MI(ctypes.Structure): _fields_ = [('dx', W.LONG), ('dy', W.LONG), ('mouseData', W.DWORD), ('dwFlags', W.DWORD), ('time', W.DWORD), ('dwExtraInfo', ctypes.c_void_p)]
class KI(ctypes.Structure): _fields_ = [('wVk', W.WORD), ('wScan', W.WORD), ('dwFlags', W.DWORD), ('time', W.DWORD), ('dwExtraInfo', ctypes.c_void_p)]
class _U(ctypes.Union): _fields_ = [('mi', MI), ('ki', KI), ('pad', ctypes.c_byte * 32)]
class INPUT(ctypes.Structure): _fields_ = [('type', W.DWORD), ('u', _U)]
def send(*inputs): arr = (INPUT * len(inputs))(*inputs); u32.SendInput(len(inputs), arr, ctypes.sizeof(INPUT))
def mouse(flags, data=0): i = INPUT(); i.type = 0; i.u.mi = MI(0, 0, data, flags, 0, None); return i
def key(vk, up=False): i = INPUT(); i.type = 1; i.u.ki = KI(vk, 0, 2 if up else 0, 0, None); return i
def point(x, y): u32.SetCursorPos(int(x), int(y)); time.sleep(0.02)
def click(x, y, right=False, hold=0.06):
    point(x, y); send(mouse(0x0008 if right else 0x0002)); time.sleep(hold); send(mouse(0x0010 if right else 0x0004))
def press(vk): send(key(vk)); time.sleep(0.03); send(key(vk, True))

# ---------------------------------------------------------------- the browser
proc = None; proc_pid = 0
def launch():
    global proc, proc_pid
    env = dict(os.environ)
    for k in list(env):
        if k.upper().startswith(('BROWSER_CHAT_', 'BROWSER_ANNOTATIONS_', 'WEBVIEW2_')): env.pop(k)
    env['BROWSER_ANNOTATIONS_CONNECT_ROOT'] = str(AGENTS); env['BROWSER_ANNOTATIONS_TEST'] = '1'
    env['BROWSER_CHAT_FAKE_AGENT'] = f'"{FAKE}" --resume --claude-like --start-mode auto --log "{FLOG}"'
    home = BASE / 'home'
    for sub in ('AppData/Roaming', 'AppData/Local', '.local/bin'): (home / sub).mkdir(parents=True, exist_ok=True)
    env['USERPROFILE'] = str(home); env['HOMEDRIVE'] = str(home)[:2]; env['HOMEPATH'] = str(home)[2:]
    env['APPDATA'] = str(home / 'AppData' / 'Roaming'); env['LOCALAPPDATA'] = str(home / 'AppData' / 'Local')
    env['PATH'] = r'C:\Windows\System32;C:\Windows;C:\Windows\System32\WindowsPowerShell\v1.0'
    for k in [k for k in env if k.upper() in ('CLAUDE_CONFIG_DIR', 'CODEX_HOME', 'ANTHROPIC_API_KEY', 'OPENAI_API_KEY', 'NODE_OPTIONS')]: env.pop(k)
    for n in ('claude', 'codex', 'node', 'npx', 'npm'):
        assert shutil.which(n, path=env['PATH']) is None, f'{n} reachable from the sealed PATH: refused'
    assert env['BROWSER_ANNOTATIONS_TEST'] == '1' and str(AGENTS).startswith(str(ROOT / 'build')), 'test environment: refused'
    env = G.secure_env(env, work=WORK, exe=APP / 'browser.exe', fake=FAKE)
    proc = subprocess.Popen([str(APP / 'browser.exe')], cwd=str(APP), env=env)
    proc_pid = proc.pid; say(f'>>> browser started (pid {proc_pid}) on the desktop')
    G.watch(proc_pid, env, log=APP / 'prototype.log', work=WORK)
    end = time.time() + 40
    while time.time() < end and not main_hwnd(): time.sleep(0.2)
    assert main_hwnd(), 'no browser window'
def main_hwnd():
    hs = [h for h in windows_of(proc_pid, 'LisiereBrowser') if u32.IsWindowVisible(h)]; return hs[0] if hs else None
def quit_browser():
    if not proc: return
    for h in windows_of(proc_pid, 'LisiereBrowser'): u32.PostMessageW(h, 0x10, 0, 0)
    try: proc.wait(20); say('>>> browser closed')
    except subprocess.TimeoutExpired: subprocess.run(['taskkill', '/T', '/F', '/PID', str(proc_pid)], capture_output=True); say('>>> browser killed (did not close in 20 s)')
LOG = APP / 'prototype.log'
def log_lines():
    try: return LOG.read_text(encoding='utf-8', errors='replace').splitlines()
    except OSError: return []
def guard():
    for l in log_lines():
        if re.match(r'AGENTS (claude|codex): ready \d', l):
            say('!!! NOT THE FAKE AGENT: ' + l[:160]); subprocess.run(['taskkill', '/T', '/F', '/PID', str(proc_pid)], capture_output=True); os._exit(3)
def wait_for(fn, timeout, every=0.02):
    end = time.time() + timeout
    while time.time() < end:
        v = fn()
        if v: return v
        time.sleep(every)
    return fn()

# ---------------------------------------------------------------- screen captures (the composed desktop)
class BIH(ctypes.Structure):
    _fields_ = [('biSize', W.DWORD), ('biWidth', W.LONG), ('biHeight', W.LONG), ('biPlanes', W.WORD), ('biBitCount', W.WORD), ('biCompression', W.DWORD),
                ('biSizeImage', W.DWORD), ('biXPelsPerMeter', W.LONG), ('biYPelsPerMeter', W.LONG), ('biClrUsed', W.DWORD), ('biClrImportant', W.DWORD)]
u32.GetDC.restype = W.HDC; u32.GetDC.argtypes = [W.HWND]; u32.ReleaseDC.argtypes = [W.HWND, W.HDC]
g32.CreateCompatibleDC.restype = W.HDC; g32.CreateCompatibleDC.argtypes = [W.HDC]
g32.CreateCompatibleBitmap.restype = W.HBITMAP; g32.CreateCompatibleBitmap.argtypes = [W.HDC, ctypes.c_int, ctypes.c_int]
g32.SelectObject.restype = W.HGDIOBJ; g32.SelectObject.argtypes = [W.HDC, W.HGDIOBJ]
g32.BitBlt.argtypes = [W.HDC, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, W.HDC, ctypes.c_int, ctypes.c_int, W.DWORD]
g32.GetDIBits.argtypes = [W.HDC, W.HBITMAP, W.UINT, W.UINT, ctypes.c_void_p, ctypes.c_void_p, W.UINT]
g32.DeleteObject.argtypes = [W.HGDIOBJ]; g32.DeleteDC.argtypes = [W.HDC]
def grab(r):
    w, h = r[2] - r[0], r[3] - r[1]
    sdc = u32.GetDC(None); mdc = g32.CreateCompatibleDC(sdc); bmp = g32.CreateCompatibleBitmap(sdc, w, h); old = g32.SelectObject(mdc, bmp)
    g32.BitBlt(mdc, 0, 0, w, h, sdc, r[0], r[1], 0x00CC0020)
    bi = BIH(); bi.biSize = ctypes.sizeof(BIH); bi.biWidth = w; bi.biHeight = -h; bi.biPlanes = 1; bi.biBitCount = 32
    buf = (ctypes.c_ubyte * (w * h * 4))(); g32.GetDIBits(mdc, bmp, 0, h, buf, ctypes.byref(bi), 0)
    g32.SelectObject(mdc, old); g32.DeleteObject(bmp); g32.DeleteDC(mdc); u32.ReleaseDC(None, sdc)
    return bytes(buf), w, h
def differ(a, b, w):   # share of pixels whose colour differs by more than 24 on a channel
    n = len(a) // 4; bad = 0
    for i in range(0, len(a), 16):   # every 4th pixel
        if max(abs(a[i] - b[i]), abs(a[i + 1] - b[i + 1]), abs(a[i + 2] - b[i + 2])) > 24: bad += 1
    return bad / max(1, n // 4)
def save_bmp(path, data, w, h):
    import struct
    hdr = struct.pack('<2sIHHI', b'BM', 54 + len(data), 0, 0, 54) + struct.pack('<IiiHHIIiiII', 40, w, -h, 1, 32, 0, len(data), 0, 0, 0, 0)
    path.write_bytes(hdr + data)

_anim = W.BOOL(); u32.SystemParametersInfoW(0x1042, 0, ctypes.byref(_anim), 0)   # SPI_GETCLIENTAREAANIMATION
say(f'Windows animations (SPI_GETCLIENTAREAANIMATION): {"ON" if _anim.value else "OFF"} — the browser runs in '
    f'{"its normal motion" if _anim.value else "reduced motion"} (plus its own reduce-motion setting where this script sets it)')
try:
    with open(APP / 'settings', 'a', encoding='utf-8', newline='\n') as f: f.write('reduce-motion=1\n')   # #30: reduced motion (the app's own switch)
    launch(); time.sleep(3.0); guard()
    main = main_hwnd(); u32.ShowWindow(main, 9); u32.SetForegroundWindow(main); time.sleep(0.5)
    mr = rect(main); dpi = u32.GetDpiForWindow(main) / 96.0
    say(f'    window {mr}, dpi {dpi}')
    # ---------------------------------------------------------------- #16
    res16 = []
    for round_ in range(3):
        start_shown = sum(1 for l in log_lines() if 'live-site card shown' in l)
        u32.PostMessageW(main, 0x8000 + 1, 3060, 0)   # the browser's own AnnotateCommand (Ctrl+Maj+A): on a data: page, the card
        card = wait_for(lambda: visible_of('BrowserAnnotationLocalCard'), 5)
        if not card: setup_failures.append(f'#16 round {round_}: the card never showed'); say('FAIL #16 setup: no card'); break
        time.sleep(0.5); cr = rect(card)
        bx = cr[2] + round(5 * dpi); by = cr[1] - round(8 * dpi) - round(12 * dpi)   # « Annoter »'s centre: the card is 5 left of it, 8 under it
        say(f'    #16 round {round_}: card {cr} (window {card}), « Annoter » at ({bx}, {by})')
        before = set(windows_of(proc_pid, 'BrowserAnnotationLocalCard'))
        point(bx, by); time.sleep(0.2)
        t0 = time.perf_counter(); click(bx, by)
        samples = []
        while (time.perf_counter() - t0) < 0.8:
            hs = windows_of(proc_pid, 'BrowserAnnotationLocalCard')
            samples.append(((time.perf_counter() - t0) * 1000, [(h, bool(u32.IsWindowVisible(h)), alpha_of(h)) for h in hs]))
            time.sleep(0.002)
        new_windows = sorted({h for _, s in samples for h, vis, _a in s if vis and h not in before})
        shown_after = sum(1 for l in log_lines() if 'live-site card shown' in l) - start_shown - 1
        still = visible_of('BrowserAnnotationLocalCard')
        drop = next((t for t, s in samples if not any(h == card and vis for h, vis, _a in s)), None)
        say(f'    #16 round {round_}: new card windows after the click {new_windows}; « shown » logged again {shown_after}x; old card gone at {drop and round(drop)} ms; a card shown at the end: {bool(still)}')
        res16.append(bool(new_windows) or shown_after > 0 or bool(still))
        (BASE / f'samples16-{round_}.json').write_text(json.dumps(samples), encoding='utf-8')
        if still: press(0x1B); wait_for(lambda: visible_of('BrowserAnnotationLocalCard') is None, 2)
        time.sleep(0.6); u32.SetForegroundWindow(main); time.sleep(0.3)
    say(f'RESULT #16: {"CONFIRMED" if res16 and all(res16) else "partly" if any(res16) else "NOT reproduced"} ({sum(res16)}/{len(res16)} rounds: the second click on « Annoter » reopened a card)')
    # ---------------------------------------------------------------- #30
    client = RECT(); u32.GetClientRect(main, ctypes.byref(client)); pt = W.POINT(0, 0); u32.ClientToScreen(main, ctypes.byref(pt))
    # the page's top-left: its input window (Chrome_RenderWidgetHostHWND, the largest visible one)
    found = []
    @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def cb(h, _):
        c = ctypes.create_unicode_buffer(64); u32.GetClassNameW(h, c, 64)
        if c.value == 'Chrome_RenderWidgetHostHWND' and u32.IsWindowVisible(h): r = rect(h); found.append(((r[2] - r[0]) * (r[3] - r[1]), r))
        return True
    u32.EnumChildWindows(main, cb, 0)
    page = max(found)[1] if found else None
    if not page: setup_failures.append('#30: no page window'); raise SystemExit
    zoom = dpi
    link = (page[0] + round(120 * zoom), page[1] + round(100 * zoom)); plain = (page[0] + round(500 * zoom), page[1] + round(420 * zoom))
    away = (page[0] + 20, page[3] - 20)
    stale, blank, measured = 0, 0, 0
    for i in range(args.rounds):
        for target, name in ((link, 'link'), (plain, 'page')):
            click(target[0], target[1], right=True, hold=0.03); point(*away)   # the pointer leaves: no row under it (no hover fill)
            t0 = time.perf_counter(); h = None
            while time.perf_counter() - t0 < 3 and not h: h = visible_of('LisiereContextMenu')
            if not h: say(f'    #30 {name} round {i}: no menu'); continue
            r = rect(h); first = grab(r); t_first = (time.perf_counter() - t0) * 1000
            time.sleep(0.35); settled = grab(rect(h))
            press(0x1B); wait_for(lambda: visible_of('LisiereContextMenu') is None, 2); time.sleep(0.15)
            if name == 'page' and settled[1:] == first[1:]:
                measured += 1; d = differ(first[0], settled[0], first[1])
                page = grab(r)   # the same place once the menu is gone: the page
                same_as_page = differ(first[0], page[0], first[1]) <= .05
                if d > .05 and same_as_page:
                    blank += 1   # the window not composed yet: the page behind it for a frame, then the menu (never another image)
                elif d > .05:
                    stale += 1; save_bmp(CAPS / f'r{i}-first.bmp', *first); save_bmp(CAPS / f'r{i}-settled.bmp', *settled)
                    say(f'    #30 round {i}: the first capture ({t_first:.1f} ms after the click) is neither the menu nor the page: {d:.0%} of its pixels differ from the menu')
        guard()
    say(f'RESULT #30: {"CONFIRMED" if stale else "NOT reproduced"} ({stale} of {measured} second openings showed another image first; '
        f'{blank} showed the page for a frame, then the menu — never another image; captures in {CAPS})')
finally:
    try: quit_browser()
    except Exception as e: say(f'quit: {e}')
    OUT.write_text('\n'.join(lines_out), encoding='utf-8')
say(f'{len(setup_failures)} setup failure(s)' + (': ' + '; '.join(setup_failures) if setup_failures else ''))
sys.exit(1 if setup_failures else 0)
