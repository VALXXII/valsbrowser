"""Quality review 16/12, « Onglets » lot 3, first point: a crash must not lose the open tabs. Real app, OUR fixture copy only.

Copies the built browser into build/e2e-crash-save (portable layout: its data stays in that folder), serves a few local
pages on 127.0.0.1 (no real site), seeds two window sessions of three tabs each and starts the browser ONCE (one window
adopted, one relaunched). In each window the active tab and both background tabs move by themselves (a script after
2-3 s; one background tab through a 302 redirect). Then both processes are killed (TerminateProcess, by process id, our
fixture's processes only) and:
  - each session file already holds the moved addresses, the background tabs' included (written while browsing);
  - the next start brings both windows back (orphan adoption + relaunch) and each loads its moved pages;
  - killed again with « Rouvrir les onglets » off, the next start brings nothing back: one window, no page requested.
Before the fix (a build without the automatic save) the first check fails: the files still hold the seeded addresses.
Agent guard (tests/agent-guard): the test switch on, no agent of this computer, the log checked afterwards.
Usage: python -I tests/e2e/crash_save_e2e.py <build dir>
"""
import ctypes, ctypes.wintypes as wt, http.server, os, shutil, subprocess, sys, threading, time
from urllib.parse import parse_qs, urlparse

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, 'tests', 'agent-guard'))
import agent_guard as G   # noqa: E402  (no agent of this computer: tests/agent-guard)
SRC = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'build', 'real-integration-check'))
FIX = os.path.join(ROOT, 'build', 'e2e-crash-save')
k32, u32 = ctypes.windll.kernel32, ctypes.windll.user32
k32.OpenMutexW.restype = wt.HANDLE
failures = 0
hits, hits_lock = [], threading.Lock()


def check(ok, what):
    global failures
    print(('ok   ' if ok else 'FAIL ') + what, flush=True)
    if not ok: failures += 1


# ---- Local pages: /<w>/<n>[?move=<path>][&after=<ms>] moves by itself; /redirect?to=<path> answers 302 --------------
class Pages(http.server.BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def do_GET(self):
        u = urlparse(self.path); q = parse_qs(u.query)
        with hits_lock: hits.append((time.time(), u.path))
        if u.path == '/redirect':
            self.send_response(302); self.send_header('Location', q.get('to', ['/'])[0]); self.end_headers(); return
        if u.path == '/favicon.ico':
            self.send_response(404); self.end_headers(); return
        move = q.get('move', [''])[0]; after = int(q.get('after', ['2000'])[0])
        script = f'<script>setTimeout(function(){{location.href={move!r};}},{after});</script>' if move else ''
        body = f'<!doctype html><meta charset="utf-8"><title>{u.path}</title><p>{u.path}</p>{script}'.encode()
        self.send_response(200); self.send_header('Content-Type', 'text/html; charset=utf-8'); self.send_header('Content-Length', str(len(body)))
        self.send_header('Cache-Control', 'no-store'); self.end_headers(); self.wfile.write(body)


def requested_since(t0):
    with hits_lock: return {p for t, p in hits if t >= t0}


# ---- Fixture processes (same keys as tests/e2e/windows_e2e.py) --------------------------------------------------------
def final_path(path):
    k32.CreateFileW.restype = wt.HANDLE
    h = k32.CreateFileW(path, 0, 7, None, 3, 0x02000000, None)
    if not h or h == ctypes.c_void_p(-1).value: return path
    buf = ctypes.create_unicode_buffer(1024); n = k32.GetFinalPathNameByHandleW(wt.HANDLE(h), buf, 1024, 1); k32.CloseHandle(wt.HANDLE(h))
    return buf.value if 0 < n < 1024 else path


def profile_hash(data_dir):
    key = final_path(os.path.abspath(data_dir)).rstrip('\\/')
    h = 1469598103934665603
    for ch in key.replace('/', '\\').lower():
        h ^= ord(ch); h = (h * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return '%016x' % h


def live(window_id):
    h = k32.OpenMutexW(0x00100000, False, 'Local\\browser-window-%s-%s' % (profile_hash(FIX), window_id))
    if h: k32.CloseHandle(h); return True
    return False


def image_is_ours(pid):
    hp = k32.OpenProcess(0x1000, False, pid); ok = False
    if hp:
        buf = ctypes.create_unicode_buffer(32768); n = wt.DWORD(32768)
        ok = bool(k32.QueryFullProcessImageNameW(hp, 0, buf, ctypes.byref(n))) and os.path.normcase(buf.value) == os.path.normcase(os.path.join(FIX, 'browser.exe'))
        k32.CloseHandle(hp)
    return ok


def windows():
    found = []
    @ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
    def each(hwnd, _):
        cls = ctypes.create_unicode_buffer(64); u32.GetClassNameW(hwnd, cls, 64)
        if cls.value == 'LisiereBrowser':
            pid = wt.DWORD(); u32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
            if image_is_ours(pid.value): found.append((pid.value, hwnd))
        return True
    u32.EnumWindows(each, 0)
    return found


class PE(ctypes.Structure):
    _fields_ = [('dwSize', wt.DWORD), ('cntUsage', wt.DWORD), ('th32ProcessID', wt.DWORD), ('th32DefaultHeapID', ctypes.c_void_p), ('th32ModuleID', wt.DWORD),
                ('cntThreads', wt.DWORD), ('th32ParentProcessID', wt.DWORD), ('pcPriClassBase', ctypes.c_long), ('dwFlags', wt.DWORD), ('szExeFile', ctypes.c_wchar * 260)]


def fixture_pids():
    """Every process whose image is the fixture's browser.exe (our own copy: never another browser)."""
    pids = []; snap = k32.CreateToolhelp32Snapshot(0x2, 0); e = PE(); e.dwSize = ctypes.sizeof(PE)
    ok = k32.Process32FirstW(snap, ctypes.byref(e))
    while ok:
        if e.szExeFile.lower() == 'browser.exe' and image_is_ours(e.th32ProcessID): pids.append(e.th32ProcessID)
        ok = k32.Process32NextW(snap, ctypes.byref(e))
    k32.CloseHandle(snap); return pids


def kill_ours():
    """The crash: each fixture browser process (and its WebView2 children) killed by process id."""
    for pid in fixture_pids():
        G.kill_tree(pid)
    return wait(lambda: not fixture_pids(), 15)


def wait(pred, seconds):
    end = time.time() + seconds
    while time.time() < end:
        if pred(): return True
        time.sleep(0.25)
    return pred()


def log_path():
    for name in ('prototype.log', os.path.join('data', 'browser.log')):
        if os.path.exists(os.path.join(FIX, name)): return os.path.join(FIX, name)
    return os.path.join(FIX, 'prototype.log')


def start(env):
    exe = os.path.join(FIX, 'browser.exe'); log = log_path(); since = os.path.getsize(log) if os.path.exists(log) else 0
    p = subprocess.Popen([exe], cwd=FIX, env=env)
    G.watch(p.pid, env, log=log, work=FIX)
    return p, since


def read(path):
    try: return open(path, encoding='utf-8', errors='replace').read()
    except OSError: return ''


def session(urls, active=0):
    return 'browser-session-2\n%d\n%d\n%s0\n' % (active, len(urls), ''.join('"%s"\n' % u for u in urls))


def open_every_tab(since):
    """Restored tabs load at their first click: each tab of each window shown (Ctrl+2, Ctrl+3, back to Ctrl+1) until its page is asked for."""
    for tab in (1, 2, 0):
        for _, hwnd in windows(): u32.PostMessageW(hwnd, 0x8001, 3010 + tab, 0)   # src/main.cpp Shortcut, SelectTabBase
        wait(lambda: all(any(p.startswith('/%s/%d' % (w, tab + 1)) for p in requested_since(since)) for w in ('a', 'b')), 20)


def settings(restore):
    with open(os.path.join(FIX, 'settings'), 'w', newline='\n') as f:
        f.write('browser-settings 1\nrestore-tabs=%d\nconfirm-close-tabs=0\n' % (1 if restore else 0))


def main():
    server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Pages); port = server.server_address[1]
    threading.Thread(target=server.serve_forever, daemon=True).start()
    base = 'http://127.0.0.1:%d' % port
    kill_ours()
    shutil.rmtree(FIX, ignore_errors=True); os.makedirs(FIX)
    for name in ('browser.exe', 'WebView2Loader.dll', 'version.json'):
        shutil.copy2(os.path.join(SRC, name), FIX)
    shutil.copytree(os.path.join(SRC, 'assets'), os.path.join(FIX, 'assets'))
    sessions = os.path.join(FIX, 'sessions'); os.makedirs(sessions)
    settings(True)
    # Each window: the active tab moves after 2 s, a background tab after 3 s, another background tab through a 302.
    plan = {}
    for w in ('a', 'b'):
        moved = ['/%s/1-moved' % w, '/%s/2-moved' % w, '/%s/3-redirected' % w]
        seeded = [base + '/%s/1?move=%s&after=2000' % (w, moved[0]),
                  base + '/%s/2?move=%s&after=3000' % (w, moved[1]),
                  base + '/%s/3?move=/redirect?to=%s&after=3500' % (w, moved[2])]
        plan['wcrash' + w] = (seeded, moved)
        with open(os.path.join(sessions, 'wcrash' + w), 'w', newline='\n') as f: f.write(session(seeded))
        time.sleep(0.05)
    env = dict(os.environ, BROWSER_NO_ONBOARDING='1')
    env = G.secure_env(env, work=FIX, exe=os.path.join(FIX, 'browser.exe'), agent=False)   # the test switch on, no agent of this computer

    # ---- Start: both windows back, every tab moves by itself ----------------------------------------------------------
    t0 = time.time(); p, since = start(env)
    check(wait(lambda: live('wcrasha') and live('wcrashb'), 45), 'one start brings both windows back (one adopted, one relaunched)')
    first = {'/%s/1' % w for w in ('a', 'b')}; later = {'/%s/%d' % (w, n) for w in ('a', 'b') for n in (2, 3)}
    check(wait(lambda: first <= requested_since(t0), 40) and not later & requested_since(t0), 'each window loads its tab on screen only (%s)' % sorted(requested_since(t0)))
    open_every_tab(t0)
    every = {m for _, moved in plan.values() for m in moved}
    check(wait(lambda: every <= requested_since(t0), 40), 'every tab moved by itself, the background ones included (%d of %d pages)' % (len(every & requested_since(t0)), len(every)))
    # ---- Saved while browsing: within the automatic save's delay (2 s after the last change, checked 4 times a second) --
    def saved(wid):
        text = read(os.path.join(sessions, wid)); return all((base + m) in text for m in plan[wid][1])
    check(wait(lambda: saved('wcrasha') and saved('wcrashb'), 20), 'both session files hold the moved addresses before any close (the background tabs\' too)')
    for wid in plan:
        text = read(os.path.join(sessions, wid))
        print('     %s: %s' % (wid, ' | '.join(line for line in text.splitlines() if line.startswith('"'))), flush=True)
    check(not [f for f in os.listdir(sessions) if f.endswith('.tmp')], 'no temporary file left beside the sessions')

    # ---- The crash: both processes killed; the next start brings both windows back with their moved pages ------------
    check(kill_ours(), 'both browser processes killed (by process id, our fixture only)')
    # session files only: a window's sidecar (<id>.hwnd, src/profiles.h: which window holds which profile) sits beside its
    # session and is no session; nor is a folder (closed windows)
    left = sorted(f for f in os.listdir(sessions) if not f.endswith(('.tmp', '.hwnd')) and os.path.isfile(os.path.join(sessions, f)))
    check(left == ['wcrasha', 'wcrashb'], 'the killed windows leave their two sessions (sidecars aside): %s' % left)
    t1 = time.time(); p, since2 = start(env)
    check(wait(lambda: live('wcrasha') and live('wcrashb'), 45) and wait(lambda: len(windows()) == 2, 20), 'after the crash, the next start brings both windows back')
    check(wait(lambda: {'/a/1-moved', '/b/1-moved'} <= requested_since(t1), 40), '  … each on its first tab, at the page it had moved to')
    open_every_tab(t1)
    check(wait(lambda: every <= requested_since(t1), 40), 'each window loads the pages its tabs had moved to (%d of %d)' % (len(every & requested_since(t1)), len(every)))

    # ---- « Rouvrir les onglets » off: killed again, nothing comes back ------------------------------------------------
    check(kill_ours(), 'killed again')
    settings(False)
    t2 = time.time(); p, since3 = start(env)
    check(wait(lambda: len(windows()) >= 1, 45), 'with « Rouvrir les onglets » off, the browser starts')
    time.sleep(8)
    back = {path for path in requested_since(t2) if path != '/favicon.ico'}
    check(len(windows()) == 1 and not back, '  … one window, no tab brought back (%d window(s), pages requested: %s)' % (len(windows()), sorted(back) or 'none'))

    # ---- End: our windows closed, then the agent guard's reading of the log --------------------------------------------
    for _, hwnd in windows(): u32.PostMessageW(hwnd, 0x0010, 0, 0)
    if not wait(lambda: not fixture_pids(), 20): kill_ours()
    server.shutdown()
    check('ERROR MoveFocus' not in read(log_path()), 'a page refusing the keyboard never stops the browser (nor its saving)')
    try:
        G.check_log(log_path(), None, expect_agent=False); G.check_agents_quiet(log_path()); G.check_marker(FIX)
        check(True, 'agent guard: no agent of this computer started, no « AGENTS … ready » line')
    except G.AgentGuardError as e:
        check(False, 'agent guard: %s' % e)
    print(('FAIL crash save e2e: %d' % failures) if failures else 'PASS crash save e2e: saved while browsing, both windows back after a kill, nothing back with « Rouvrir les onglets » off', flush=True)
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
