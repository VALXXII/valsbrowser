"""Lot 4, replayed with the REAL browser on a never-displayed Windows desktop: nothing on the shared screen, no SendInput, no
real agent (design/annotation-plan-2026-11-24.md §3.3, §4.4; harness of tests/chat/final/c1_hidden_desktop.py).

What it proves, on a fixture page of our own (a card in the flow of the page, nothing else that moves):
  reflow      the card narrows from 491 to 428 px (monkey seed 3 #117 #125, seed 1 #252: the bubble ended 37.6 CSS px from
              it) — its bubble, at its right, is 12 px from its right edge again, its top at -4; pushed down by what is above
              it (+50 px): the same
  rule 5      the page scrolled until the card is near the bottom of the page area: the bubble is whole (8 px above the
              bottom), never cut; the card out of the screen: no bubble held at the edge (rule 6); scrolled back: the bubble
              at its place (+12, -4)
  E4          after the scroll settles, the room the host told the page (`layout.room`) is the room where the bubble is now
              (before: only at the next click)
  #98 #173    the log never says « R39: a scroll step changed the bubble's frame »
Every measure is the host's real window (GetWindowRect + its region) against the engine's rectangle of the card.

    python -X utf8 -I tests/chat/final/lot4_hidden_desktop.py <build-dir> <label> [--ports 5195,9359]

<build-dir> holds browser.exe (its fake agent in <build-dir>-test/). Copy, profile and log: build/lot4-run-<label>/
(replay.txt). Exit code 1 when a check fails. SAFETY as c1_hidden_desktop.py: the fake agent is an absolute existing path,
the home is sealed (no real CLI, no sign-in reachable), any sign of a real agent kills our browser at once; our processes only,
stopped by PID; ports of our own. Nothing on screen. Not for the CI runner (it starts the browser): a day check on this PC,
or the night run."""
import argparse, ctypes, ctypes.wintypes as W, json, os, pathlib, re, shutil, subprocess, sys, threading, time, urllib.request

ROOT = pathlib.Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / 'tests' / 'annotations'))
import sandbox_qa as Q   # noqa: E402  (CDP WebSocket)
sys.path.insert(0, str(ROOT / 'tests' / 'agent-guard'))
import agent_guard as G   # noqa: E402  (no agent of this computer: tests/agent-guard)

ap = argparse.ArgumentParser()
ap.add_argument('build'); ap.add_argument('label')
ap.add_argument('--ports', default='5195,9359')
args = ap.parse_args()
BUILD = pathlib.Path(args.build).resolve(); SRC = BUILD if (BUILD / 'browser.exe').is_file() else BUILD / 'app'
FAKE = next(p for p in (BUILD.parent / (BUILD.name + '-test') / 'fake-acp-agent.exe', BUILD / 'app-test' / 'fake-acp-agent.exe') if p.is_file()).resolve()
assert FAKE.is_absolute() and FAKE.is_file(), 'the fake agent must be an absolute, existing path'
PAGE_PORT, CDP_PORT = (int(x) for x in args.ports.split(','))
BASE = ROOT / 'build' / f'lot4-run-{args.label}'
APP, WORK = BASE / 'app', BASE / 'work'; SITE = WORK / 'site'; AGENTS = WORK / 'agent-configs'; FLOG = WORK / 'fake.log'
URL = f'http://127.0.0.1:{PAGE_PORT}/'
OUT = BASE / 'replay.txt'
k32 = ctypes.WinDLL('kernel32', use_last_error=True); u32 = ctypes.WinDLL('user32', use_last_error=True); gdi = ctypes.WinDLL('gdi32')
u32.CreateDesktopW.restype = W.HANDLE
DESK = f'lot4-{args.label}'
hdesk = u32.CreateDesktopW(DESK, None, None, 0, 0x10000000, None)
lines_out, results = [], []
T0 = time.perf_counter()
def say(s): t = time.perf_counter() - T0; lines_out.append(f'{t:8.3f}  {s}'); print(f'{t:8.3f}  {s}', flush=True)
def check(ok, name, detail=''):
    results.append((bool(ok), name)); say(('PASS ' if ok else 'FAIL ') + name + ('' if ok or detail == '' else ' — ' + json.dumps(detail)[:700]))
    return bool(ok)

FIXTURE = """<!doctype html><html><head><meta charset="utf-8"><title>lot 4</title>
<style>body{margin:0;font:14px sans-serif;background:#f4f4f3}#above{margin:0;height:200px}
#card{margin-left:40px;width:491px;height:120px;background:#ccd}.spacer{height:3000px}</style></head><body>
<p id="above"></p><div id="card"></div><div class="spacer"></div></body></html>"""

# ---------------------------------------------------------------- the copy
def copy_app():
    APP.mkdir(parents=True, exist_ok=True); WORK.mkdir(parents=True, exist_ok=True)
    for n in ('profile', 'session', 'sessions', 'annotations', 'prototype.log', 'annotations-connect', 'annotations-chat', 'chat-snapshots', 'agents', 'profiles', 'profiles.txt'):
        p = APP / n
        shutil.rmtree(p, ignore_errors=True) if p.is_dir() else (p.unlink() if p.exists() else None)
    for f in SRC.iterdir():
        (shutil.copytree(f, APP / f.name, dirs_exist_ok=True) if f.is_dir() else shutil.copy2(f, APP / f.name))
    try: (APP / 'prototype.log').unlink()
    except OSError: pass
    shutil.rmtree(APP / 'sessions', ignore_errors=True)
    (APP / 'session').write_text('browser-session-2\n0\n1\n' + json.dumps(URL + 'lot4.html') + '\n0\n', encoding='utf-8', newline='\n')
    sys.path.insert(0, str(ROOT / 'tests' / 'chat'))
    import chat_qa as C   # the tutorial marked as seen (its veil never covers the page)
    C.mark_tutorial_seen(APP)
    shutil.rmtree(SITE, ignore_errors=True); shutil.copytree(ROOT / 'sandbox' / 'chat' / 'site', SITE)
    (SITE / 'lot4.html').write_text(FIXTURE, encoding='utf-8')
    cfg = APP / 'annotations-chat'; cfg.mkdir(parents=True, exist_ok=True)
    (cfg / 'projects.json').write_text(json.dumps({'v': 1, 'layout': 'comment', 'sites': {}}), encoding='utf-8')   # Mode Commentaire
    for sub in ('AppData/Roaming/Claude', 'AppData/Local', 'home/.codex'):
        (AGENTS / sub).mkdir(parents=True, exist_ok=True)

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
def win_rect(h): r = RECT(); u32.GetWindowRect(h, ctypes.byref(r)); return (r.l, r.t, r.r, r.b)
def region_box(h):
    rg = gdi.CreateRectRgn(0, 0, 0, 0); kind = u32.GetWindowRgn(h, rg); r = RECT(); gdi.GetRgnBox(rg, ctypes.byref(r)); gdi.DeleteObject(rg)
    return None if kind == 0 else (r.l, r.t, r.r, r.b)

proc = None; server = None
def launch():
    global proc, server
    server = subprocess.Popen([sys.executable, str(ROOT / 'sandbox' / 'chat' / 'serve.py'), '--root', str(SITE), '--port', str(PAGE_PORT)],
                              cwd=str(SITE), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=0x08000000)
    env = dict(os.environ)
    for k in list(env):
        if k.upper().startswith(('BROWSER_CHAT_', 'BROWSER_ANNOTATIONS_', 'WEBVIEW2_')): env.pop(k)
    env['WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS'] = f'--remote-debugging-port={CDP_PORT} --remote-allow-origins=http://127.0.0.1:{CDP_PORT}'
    env['BROWSER_ANNOTATIONS_CONNECT_ROOT'] = str(AGENTS); env['BROWSER_ANNOTATIONS_TEST'] = '1'
    env['BROWSER_CHAT_PANEL_IDLE_MS'] = '60000'; env['BROWSER_CHAT_AGENT_IDLE_MS'] = '600000'
    env['BROWSER_CHAT_FAKE_AGENT'] = f'"{FAKE}" --resume --claude-like --start-mode auto --log "{FLOG}"'
    # SAFETY, BEFORE launching (rule of 25 Nov): a sealed home — the real Claude / Codex CLIs and their sign-ins cannot be reached
    home = BASE / 'home'
    for sub in ('AppData/Roaming', 'AppData/Local', '.local/bin'): (home / sub).mkdir(parents=True, exist_ok=True)
    env['USERPROFILE'] = str(home); env['HOMEDRIVE'] = str(home)[:2]; env['HOMEPATH'] = str(home)[2:]
    env['APPDATA'] = str(home / 'AppData' / 'Roaming'); env['LOCALAPPDATA'] = str(home / 'AppData' / 'Local')
    env['PATH'] = r'C:\Windows\System32;C:\Windows;C:\Windows\System32\WindowsPowerShell\v1.0'
    for k in [k for k in env if k.upper() in ('CLAUDE_CONFIG_DIR', 'CODEX_HOME', 'ANTHROPIC_API_KEY', 'OPENAI_API_KEY', 'NODE_OPTIONS')]: env.pop(k)
    for n in ('claude', 'codex', 'node', 'npx', 'npm'):
        assert shutil.which(n, path=env['PATH']) is None, f'{n} reachable from the sealed PATH: refused'
        for d in (home / '.local' / 'bin', home / 'AppData' / 'Roaming' / 'npm'):
            assert not any((d / (n + x)).exists() for x in ('', '.exe', '.cmd')), f'{n} in the sealed home: refused'
    assert pathlib.Path(env['BROWSER_CHAT_FAKE_AGENT'].split('"')[1]).is_absolute() and FAKE.is_file(), 'fake agent path: refused'
    assert env['BROWSER_ANNOTATIONS_TEST'] == '1' and str(AGENTS).startswith(str(ROOT / 'build')), 'test environment: refused'
    env = G.secure_env(env, work=WORK, exe=APP / 'browser.exe', fake=FAKE)   # the same, through tests/agent-guard
    block = ''.join(f'{k}={v}\0' for k, v in env.items()) + '\0'
    si = SI(); si.cb = ctypes.sizeof(si); si.lpDesktop = 'WinSta0\\' + DESK; si.dwFlags = 1; si.wShowWindow = 3   # maximized, as a user window
    pi = PI()
    ok = k32.CreateProcessW(str(APP / 'browser.exe'), None, None, None, False, 0x00000400, ctypes.create_unicode_buffer(block), str(APP), ctypes.byref(si), ctypes.byref(pi))
    assert ok, ctypes.get_last_error()
    proc = pi; say(f'>>> browser started (pid {pi.dwProcessId}) on the hidden desktop')
    G.watch(pi.dwProcessId, env, log=APP / 'prototype.log', work=WORK)   # agent processes and launches; pump_log reads the rest
    end = time.time() + 60
    while time.time() < end and not page_target(): time.sleep(0.2)
    assert page_target(), 'page target never came'

def quit_browser():
    global proc, server
    pid = proc.dwProcessId
    for h in on_desk(lambda: windows_of(pid, 'LisiereBrowser')) or []: u32.PostMessageW(h, 0x10, 0, 0)
    if k32.WaitForSingleObject(proc.hProcess, 20000) != 0: subprocess.run(['taskkill', '/T', '/F', '/PID', str(pid)], capture_output=True); say('>>> browser killed (did not close in 20 s)')
    else: say('>>> browser closed')
    k32.CloseHandle(proc.hProcess); k32.CloseHandle(proc.hThread)
    subprocess.run(['taskkill', '/T', '/F', '/PID', str(server.pid)], capture_output=True)
    proc = None; server = None   # never a PID again once ours ended (it may be reused)

# ---------------------------------------------------------------- CDP
def targets():
    try: return json.loads(urllib.request.urlopen(f'http://127.0.0.1:{CDP_PORT}/json', timeout=3).read())
    except Exception: return []
def page_target(): return next((t for t in targets() if t.get('type') == 'page' and t.get('url', '').startswith(URL + 'lot4')), None)
_ws = {}
def ws_of(t):
    if t['id'] not in _ws: _ws[t['id']] = Q.WS(t['webSocketDebuggerUrl'])
    return _ws[t['id']]
def ev(t, js):
    try:
        r = ws_of(t).call('Runtime.evaluate', {'expression': js, 'returnByValue': True})
        return r.get('result', {}).get('value')
    except Exception as e:
        _ws.pop(t['id'], None); return {'error': str(e)[:120]}
def chat_targets(): return [t for t in targets() if t.get('type') == 'page' and t.get('url', '').startswith('https://chat.browser.internal')]
def bubble_page():
    for t in chat_targets():
        if ev(t, "document.documentElement.classList.contains('bub')") is True: return t
    return None
def main_hwnd():
    hs = on_desk(lambda: windows_of(proc.dwProcessId, 'LisiereBrowser')) or []; return hs[0] if hs else None
def bubble_hwnd():
    hs = on_desk(lambda: windows_of(proc.dwProcessId, 'BrowserChatBubble')) or []; return hs[0] if hs else None
def command(cmd_id): u32.PostMessageW(main_hwnd(), 0x8000 + 1, cmd_id, 0)
def render_hwnd():
    """The page's own window (Chrome_RenderWidgetHostHWND under our main window, the largest one: the tab's page)."""
    main = main_hwnd(); found = []
    def body():
        @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
        def cb(h, _):
            c = ctypes.create_unicode_buffer(64); u32.GetClassNameW(h, c, 64)
            if c.value == 'Chrome_RenderWidgetHostHWND' and u32.IsWindowVisible(h):
                r = RECT(); u32.GetWindowRect(h, ctypes.byref(r)); found.append(((r.r - r.l) * (r.b - r.t), h))
            return True
        u32.EnumChildWindows(main, cb, 0)
    on_desk(body)
    return max(found)[1] if found else None

# ---------------------------------------------------------------- geometry (screen px)
def page_area(): return win_rect(render_hwnd())
def dpr(): return float(ev(page_target(), 'devicePixelRatio') or 1)
def card():
    pa = page_area(); k = dpr()
    r = ev(page_target(), "(function(){var r=document.getElementById('card').getBoundingClientRect();return [r.left,r.top,r.right,r.bottom]})()")
    return (pa[0] + r[0] * k, pa[1] + r[1] * k, pa[0] + r[2] * k, pa[1] + r[3] * k)
def bubble():
    """The bubble's visible surface on screen (its window + its region; at rest the region IS the surface, clipped to the page area)."""
    h = bubble_hwnd()
    if not h or not u32.IsWindowVisible(h): return None
    rb = region_box(h); wr = win_rect(h)
    if not rb or rb[2] - rb[0] < 2 or rb[3] - rb[1] < 2: return None
    return (wr[0] + rb[0], wr[1] + rb[1], wr[0] + rb[2], wr[1] + rb[3])
def surface_height():
    t = bubble_page(); k = dpr()
    v = ev(t, "(function(){var a=document.getElementById('app')||document.body;return a.getBoundingClientRect().height})()") if t else None
    return v * k if isinstance(v, (int, float)) else None
def scroll_to(y): ev(page_target(), f'scrollTo(0,{y})'); settle()
def settle(s=0.6):
    end = time.time() + s
    while time.time() < end: pump_log(); time.sleep(0.03)

# ---------------------------------------------------------------- the log
LOG = APP / 'prototype.log'; seen = 0; log_all = []
def pump_log():
    global seen
    try: ls = LOG.read_text(encoding='utf-8', errors='replace').splitlines()
    except OSError: return []
    new = ls[seen:]; seen = len(ls); log_all.extend(new)
    for l in new:
        if l.startswith('CHAT') and ('bubble' in l or 'layout' in l or 'rule 5' in l): say('    ' + l[:200])
        # SAFETY: only the fake agent, ever (incident of 25 Nov 12:56)
        if (re.match(r'AGENTS (claude|codex): ready \d', l) or 'runtime absent' in l or 'needs_prepare' in l or re.match(r'CHAT prepare ', l) or 'downloaded' in l):
            say('!!! NOT THE FAKE AGENT: ' + l[:160] + ' -> our browser is killed now')
            if proc: subprocess.run(['taskkill', '/T', '/F', '/PID', str(proc.dwProcessId)], capture_output=True)
            if server: subprocess.run(['taskkill', '/T', '/F', '/PID', str(server.pid)], capture_output=True)
            OUT.write_text(chr(10).join(lines_out), encoding='utf-8'); os._exit(3)
    return new
def wait_log(pat, timeout):
    end = time.time() + timeout
    while time.time() < end:
        for l in pump_log():
            if re.search(pat, l): return True
        time.sleep(0.05)
    return False

import atexit
def _cleanup():
    try:
        if proc: subprocess.run(['taskkill', '/T', '/F', '/PID', str(proc.dwProcessId)], capture_output=True)
    except Exception: pass
    try:
        if server: subprocess.run(['taskkill', '/T', '/F', '/PID', str(server.pid)], capture_output=True)
    except Exception: pass
    BASE.mkdir(parents=True, exist_ok=True); OUT.write_text(chr(10).join(lines_out), encoding='utf-8')
atexit.register(_cleanup)

# ---------------------------------------------------------------- the run
copy_app(); launch(); settle(1.5)
command(3060); say('>>> AnnotateCommand (mode on)')
assert wait_log(r'ANNOTATE mode on', 15), 'mode never on'
wait_log(r'CHAT panel ready|bubble WebView created in advance', 15); settle(1.5)
scroll_to(0)
t = page_target(); w = ws_of(t)
r = ev(t, "(function(){var r=document.getElementById('card').getBoundingClientRect();return [r.left+r.width/2,r.top+r.height/2]})()")
for typ, extra in (('mouseMoved', {}), ('mousePressed', {'button': 'left', 'clickCount': 1, 'buttons': 1}), ('mouseReleased', {'button': 'left', 'clickCount': 1, 'buttons': 0})):
    w.call('Input.dispatchMouseEvent', dict({'type': typ, 'x': r[0], 'y': r[1]}, **extra)); time.sleep(0.03)
say('>>> click on #card')
if not check(wait_log(r'CHAT bubble shown', 10), 'the bubble opens on #card'):
    sys.exit(1)
settle(1.2)
k = dpr(); gap, lead, m8 = 12 * k, 4 * k, 8 * k
def paper(where):
    b, c = bubble(), card()
    ok = bool(b) and abs((b[0] - c[2]) - gap) <= 2 and abs((b[1] - c[1]) + lead) <= 2
    return check(ok, f'{where}: the bubble at the card\'s right, 12 px from its right edge, its top at -4',
                 {'gap css': round((b[0] - c[2]) / k, 1) if b else None, 'top css': round((b[1] - c[1]) / k, 1) if b else None, 'bubble': b, 'card': c})
paper('opened')

# reflow (#117 #125 #252): the card narrows, then what is above it grows — no scroll, no window resize
ev(t, "document.getElementById('card').style.width='428px'"); settle(0.5)
paper('reflow: the card narrowed 491 -> 428 px')
ev(t, "document.getElementById('above').style.height='250px'"); settle(0.5)
paper('reflow: the card pushed down by what is above it (+50 px)')
ev(t, "document.getElementById('above').style.height='200px'"); settle(0.5)

# E4: once a scroll settled, the room the host tells the page for its menus (`layout.room`) is the room where the bubble is
# now — before lot 4 it was told again only at the next new size or click (the Effort sub-menu sized for the room of before)
bp = bubble_page()
ev(bp, "(function(){window.__rooms=[];window.chrome.webview.addEventListener('message',function(e){var m=e.data;if(typeof m==='string'){try{m=JSON.parse(m)}catch(x){return}}"
       "if(m&&m.type==='layout'&&m.room)window.__rooms.push(m.room)});return 1})()")
scroll_to(150); settle(0.4)
b, pa = bubble(), page_area()
rooms = ev(bp, 'window.__rooms') or []
last = rooms[-1] if rooms else None
want = {'top': int((b[1] - pa[1]) / k), 'bottom': int((pa[3] - b[3]) / k)} if b else None
check(bool(last and want) and abs(last['top'] - want['top']) <= 2 and abs(last['bottom'] - want['bottom']) <= 2,
      'E4: the scroll settled — the page was told the room around the bubble where it is now (not at the next click)', {'told': rooms[-3:], 'where it is': want})
scroll_to(0)

# rule 5: scrolled until the card (now 40 px high: shorter than the bubble) is WHOLE but near the bottom of the page area —
# at Paper's place (+12, top -4) the bubble would be cut; then the card out; then back
ev(t, "document.getElementById('card').style.height='40px'"); settle(0.4)
pa = page_area(); areaH = (pa[3] - pa[1]) / k
ev(t, f"document.getElementById('above').style.height='{int(areaH + 100)}px'"); scroll_to(0)   # the card below the fold
target = 100 + 52   # scrolled by that much: the card's top 52 CSS px above the bottom, its bottom 12 px above it
scroll_to(target)
b, c, pa = bubble(), card(), page_area(); H = surface_height() or H
whole = bool(b) and b[1] >= pa[1] + m8 - 2 and b[3] <= pa[3] - m8 + 2 and H and abs((b[3] - b[1]) - H) <= 2
check(whole, 'rule 5: the card near the bottom of the page area — the bubble is whole, 8 px above the bottom, never cut',
      {'bubble': b, 'surface height': H, 'page area': pa, 'card': c})
check(bool(b) and b[0] >= c[2] + gap - 2 and not (b[0] < c[2] and b[2] > c[0] and b[1] < c[3] and b[3] > c[1]), 'rule 5: …still at its right, never over the card', {'bubble': b, 'card': c})
above0 = ev(t, "document.getElementById('above').getBoundingClientRect().height")
ev(t, f"document.getElementById('above').style.height='{int(above0 + (pa[3] - pa[1]) / k * 0.6)}px'"); settle(0.6)   # the card goes out of the screen, below
b, c, pa = bubble(), card(), page_area()
held = bool(b) and abs(b[3] - (pa[3] - m8)) <= 2
check(c[1] >= pa[3] - 1 and not held, 'rule 6: the card out of the screen — no bubble held at the bottom edge (it left with the card)', {'bubble': b, 'card': c, 'page area': pa})
ev(t, "document.getElementById('above').style.height='200px'"); scroll_to(0); settle(0.4)
paper('rule 6: the card back — the bubble at its place again')

bad =[l for l in log_all if "R39: a scroll step changed the bubble's frame" in l]
check(not bad, "#98 #173: the log never says « R39: a scroll step changed the bubble's frame »", bad[:3])

quit_browser(); _ws.clear()
u32.CloseDesktop(W.HANDLE(hdesk))
fails = [n for ok, n in results if not ok]
say(f'lot 4 hidden desktop ({args.label}): {len(results) - len(fails)} / {len(results)} checks' + (f', FAILED: {fails}' if fails else ''))
OUT.write_text('\n'.join(lines_out), encoding='utf-8')
sys.exit(1 if fails else 0)
