#!/usr/bin/env python3
"""Restored tabs load at their first click: the REAL browser and engine, on a Windows desktop of its own (never displayed).

At the start only the tab on screen loads (both pages of a split view); the others are there with their title and have no
page until they are shown (src/main.cpp TabsToLoad). A local server of this script counts what is really asked for.

  start      five tabs: one page asked for, one page in the engine, the session file untouched
  killed     the browser killed right after its start, several times in a row: the five tabs still in the file
  closed     closed normally: addresses, order and active tab the same, the titles kept
  click      two fast clicks on a waiting tab: its page asked for once and shown, the others still wait
  split      a split view on screen: its two pages, not the others
  closes     ten tabs closed one after the other (Ctrl+W): of the tabs shown in between, only the last one loads
  offline    no name resolves: the page on screen fails, a tab chosen still opens (a local one) or says why (another)
  silent     the page on screen never answers: a tab chosen still opens, nothing lost at the close
  first      a page is placed within 500 ms of its load: both pages of a split view chosen, a page stopped by an alert()
             as soon as it is loaded (it cannot draw); an alert() during its load is shown and answered, then the page is
  other      with --other <build of the published version's session code>: it reads the file written here with every tab,
             and this build reads the file that one wrote (going back and forth after an update)

Same harness as run.py (its desktop, its job object, its redirected user folders), plus the agent guard: no agent of this
computer. Before the fix « start » fails: every page is asked for at once.
  python -I tests/restore-first-load/on_demand.py --build build/restore-on-demand-app [--other build/main-app]
Exit code 0 = every check passed. Screen-free: allowed in the daytime.
"""
from __future__ import annotations
import argparse
import ctypes
import ctypes.wintypes as W
import http.server
import importlib.util
import json
import pathlib
import subprocess
import sys
import threading
import time
import urllib.request

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / 'tests' / 'agent-guard'))
import agent_guard as G   # noqa: E402
_spec = importlib.util.spec_from_file_location('restore_first_load_run', HERE / 'run.py')
R = importlib.util.module_from_spec(_spec); sys.modules[_spec.name] = R; _spec.loader.exec_module(R)
R.u32.GetParent.argtypes, R.u32.GetParent.restype = [W.HWND], W.HWND
SHORTCUT, SELECT_TAB = 0x8001, 3010   # src/main.cpp Shortcut (WM_APP+1), SelectTabBase
failures = 0


def check(ok, what):
    global failures
    print(('ok   ' if ok else 'FAIL ') + what, flush=True)
    failures += 0 if ok else 1
    return bool(ok)


def wait(pred, seconds):
    end = time.time() + seconds
    while time.time() < end:
        if pred():
            return True
        time.sleep(0.1)
    return bool(pred())


class Site:
    def __init__(self):
        self.hits = []; self.release = threading.Event(); site = self

        class H(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                alert = {'/alert/after': "setTimeout(()=>alert('a'),0)", '/alert/during': "alert('a')"}.get(self.path)
                known = self.path.startswith('/p/') or alert
                if known or self.path.startswith('/silent/'):
                    site.hits.append(self.path)
                if self.path.startswith('/silent/'):   # asked for, never answered
                    site.release.wait(); return
                n = self.path.rsplit('/', 1)[-1]
                script = '' if not alert else f'<script>{alert}</script>' if n == 'during' else f'<script>onload=()=>{{{alert}}}</script>'
                body = f'<!doctype html><meta charset="utf-8"><title>Page « {n} »</title>{script}<body><h1>{n}</h1></body>'.encode() if known else b''
                self.send_response(200 if known else 404); self.send_header('Content-Type', 'text/html; charset=utf-8')
                self.send_header('Content-Length', str(len(body))); self.send_header('Cache-Control', 'no-store'); self.end_headers(); self.wfile.write(body)

            def log_message(self, *a):
                pass
        self.httpd = http.server.ThreadingHTTPServer(('127.0.0.1', 0), H)
        threading.Thread(target=self.httpd.serve_forever, daemon=True).start()
        self.base = f'http://127.0.0.1:{self.httpd.server_address[1]}'

    def url(self, i):
        return f'{self.base}/p/{i}'


class Browser(R.Browser):
    """run.py's browser with the agent guard on its environment and its processes."""

    engine_args = ''

    def env(self, cdp_port, exe='browser.exe'):
        env = super().env(cdp_port); env['WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS'] += self.engine_args
        return G.secure_env(env, work=self.app.parent, exe=self.app / exe, agent=False)

    def spawn(self, cdp_port, exe='browser.exe', args=(), screen=False):
        """One more browser process in this launch's job, watched by the agent guard before it runs. Returns (pid, handle)."""
        env = self.env(cdp_port, exe); si = R.STARTUPINFO(); si.cb = ctypes.sizeof(si); pi = R.PROCESS_INFORMATION()
        si.lpDesktop = None if screen else 'WinSta0\\' + self.desk_name
        block = ''.join(f'{k}={v}\0' for k, v in sorted(env.items(), key=lambda kv: kv[0].upper())) + '\0'
        line = ctypes.create_unicode_buffer(subprocess.list2cmdline([str(self.app / exe), *args]))
        if not R.k32.CreateProcessW(None, line, None, None, False, 0x00000400 | 0x00000004, ctypes.create_unicode_buffer(block),
                                    str(self.app), ctypes.byref(si), ctypes.byref(pi)):
            raise ctypes.WinError(ctypes.get_last_error())
        R.k32.AssignProcessToJobObject(self.job, pi.hProcess)
        G.watch(pi.dwProcessId, env, log=self.log, work=self.app.parent, expect_agent=False)
        R.k32.ResumeThread(pi.hThread); R.k32.CloseHandle(pi.hThread)
        return pi.dwProcessId, pi.hProcess

    def start(self, cdp_port, exe='browser.exe', args=(), screen=False):
        assert not self.pid
        self.job = R.new_job(); self.pid, self.hproc = self.spawn(cdp_port, exe, args, screen)
        return time.time()

    def write_settings(self, adblock=True):
        super().write_settings(adblock)
        with open(self.app / 'settings', 'a', encoding='utf-8', newline='\n') as f:
            f.write('restore-tabs=1\nconfirm-close-tabs=0\n')

    def seed(self, text):
        self.write_session(None); (self.app / 'session').write_text(text, encoding='utf-8', newline='\n')

    def saved(self):
        """The window's session: its own file under sessions/, else the file it was started on."""
        d = self.app / 'sessions'
        files = [f for f in d.iterdir() if f.is_file() and not f.suffix] if d.is_dir() else []
        f = files[0] if len(files) == 1 else self.app / 'session'
        return f.read_text(encoding='utf-8') if f.exists() and len(files) <= 1 else ''

    def kill(self):
        R.k32.TerminateJobObject(self.job, 1); R.k32.WaitForSingleObject(self.hproc, 10000)
        R.k32.CloseHandle(self.job); R.k32.CloseHandle(self.hproc); self.pid, self.hproc, self.job = 0, None, None
        time.sleep(1.0)

    def command(self, c):
        h = self.main_window(); self.desk(lambda: R.u32.PostMessageW(h, SHORTCUT, c, 0))

    def tab(self, n):
        self.command(SELECT_TAB + n)


def session(urls, active, groups=''):
    return f'browser-session-2\n{active}\n{len(urls)}\n' + ''.join(f'"{u}"\n' for u in urls) + (groups or '0\n')


def parts(text):
    """(active, addresses, titles) of a session file."""
    lines = text.split('\n')
    if len(lines) < 3 or lines[0] != 'browser-session-2':
        return -1, [], []
    n = int(lines[2]); rest = lines[3 + n:]
    at = next((i for i, l in enumerate(rest) if l.startswith('titles ')), None)
    return int(lines[1]), [l.strip('"') for l in lines[3:3 + n]], [l[1:-1] for l in rest[at + 1:at + 1 + n]] if at is not None else []


def engine_of(cdp):
    """The engine's own id: another one when it ended and started again."""
    try:
        return json.loads(urllib.request.urlopen(f'http://127.0.0.1:{cdp}/json/version', timeout=5).read())['webSocketDebuggerUrl']
    except (OSError, KeyError, ValueError):
        return ''


def launched(b, site, wanted, settle=4.0):
    """Starts the browser; waits for the pages wanted, then `settle` more seconds. Returns the DevTools port."""
    site.hits.clear(); cdp = R.free_port(); at = b.log.stat().st_size if b.log.exists() else 0
    b.start(cdp)
    log = lambda: b.log.read_bytes()[at:].decode('utf-8', 'replace') if b.log.exists() else ''
    check(wait(lambda: all(f'NAVIGATION OK {u}' in log() for u in wanted), 60), f'     loaded by itself: {", ".join(u.rsplit("/", 1)[-1] for u in wanted)}')
    time.sleep(settle)
    return cdp


def inside(b):
    """How many page windows are at their place, in the window (a page not drawn yet is beside it: src/main.cpp FirstImage)."""
    main = b.main_window()

    def look():
        c = W.RECT(); R.u32.GetClientRect(main, ctypes.byref(c)); n = [0]

        @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
        def cb(h, _):
            name = ctypes.create_unicode_buffer(64); R.u32.GetClassNameW(h, name, 64)
            if name.value.startswith('Chrome_WidgetWin') and R.u32.GetParent(h) == main and R.u32.IsWindowVisible(h):
                r = W.RECT(); at = W.POINT(0, 0); R.u32.GetWindowRect(h, ctypes.byref(r)); R.u32.ClientToScreen(main, ctypes.byref(at)); n[0] += r.left - at.x < c.right
            return True
        R.u32.EnumChildWindows(main, cb, 0); return n[0]
    return b.desk(look)


def first_image(b, site):
    b.seed(session([site.url(0), site.url(1), site.url(2), f'{site.base}/alert/after', f'{site.base}/alert/during'], 0, '1\n0 2 1 1 2 1\n')); launched(b, site, [site.url(0)], 2.0)

    def placed(tab, wanted, urls, what):
        at = b.log.stat().st_size; read = lambda: b.log.read_bytes()[at:].decode('utf-8', 'replace'); b.tab(tab); loaded = None; end = time.time() + 30
        while time.time() < end:
            if loaded is None and all(f'NAVIGATION OK {u}' in read() for u in urls):
                loaded = time.perf_counter()
            if loaded and inside(b) >= wanted:
                ms = (time.perf_counter() - loaded) * 1000; return check(ms <= 650, f'first: {what}: at its place {ms:.0f} ms after it is loaded (500 at most, and the look itself)')
            time.sleep(0.01)
        return check(False, f'first: {what}: loaded {loaded is not None}, {inside(b)} page(s) at their place')
    placed(1, 2, [site.url(1), site.url(2)], 'a split view chosen, its two pages'); time.sleep(1)
    dialog = lambda at: wait(lambda: 'DIALOG kind=' in b.log.read_bytes()[at:].decode('utf-8', 'replace'), 20)

    def answer():   # Entrée in the dialog's own window
        def go():
            found = []

            @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
            def cb(h, _):
                q = W.DWORD(); R.u32.GetWindowThreadProcessId(h, ctypes.byref(q)); name = ctypes.create_unicode_buffer(64); R.u32.GetClassNameW(h, name, 64)
                if q.value == b.pid and R.u32.IsWindowVisible(h) and 'Modal' in name.value:
                    found.append(h)
                return True
            R.u32.EnumWindows(cb, 0)
            for h in found:
                R.u32.PostMessageW(h, 0x0100, 0x0D, 0)
            return len(found)
        return b.desk(go)
    at = b.log.stat().st_size; placed(3, 1, [f'{site.base}/alert/after'], 'an alert() as soon as it is loaded')
    check(dialog(at) and answer() and wait(lambda: 'DIALOG accepted' in b.log.read_bytes()[at:].decode('utf-8', 'replace'), 10), 'first: … its alert shown and answered'); time.sleep(1)
    at = b.log.stat().st_size; b.tab(4); shown = dialog(at)
    check(shown and answer() and wait(lambda: f'NAVIGATION OK {site.base}/alert/during' in b.log.read_bytes()[at:].decode('utf-8', 'replace') and inside(b) == 1, 20), f'first: an alert() during the load: shown, answered, then the page ({shown})')
    check(b.quit(), 'first: closed')


def run(build, other):
    site = Site(); urls = [site.url(i) for i in range(5)]; b = Browser(build, 'on-demand')
    try:
        b.fresh(); b.write_settings(False); b.seed(session(urls, 1))
        cdp = launched(b, site, [urls[1]])
        check(site.hits == ['/p/1'], f'start: five tabs, one page asked for, the one on screen ({site.hits})')
        check(len(R.page_targets(cdp)) == 1, f'start: one page in the engine ({len(R.page_targets(cdp))})')
        check(parts(b.saved())[:2] == (1, urls), 'start: the session still has the five tabs')
        b.kill()
        for pause in (0.3, 1.0, 2.5):   # killed during the start, just after, and once the first automatic save may run
            b.start(R.free_port()); time.sleep(pause); b.kill()
        check(parts(b.saved())[:2] == (1, urls), 'killed three more times during and just after the start: the five tabs, in order, the same one active')
        launched(b, site, [urls[1]], 1.0); check(b.quit(), 'closed normally')
        active, saved, titles = parts(b.saved())
        check((active, saved) == (1, urls) and len(titles) == 5 and titles[1] == 'Page « 1 »', f'closed: addresses, order and active tab the same, the title kept ({titles})')

        cdp = launched(b, site, [urls[1]], 1.0); b.tab(3); b.tab(3)
        check(wait(lambda: '/p/3' in site.hits, 20), 'click: the waiting tab asks for its page')
        time.sleep(3)
        check(sorted(site.hits) == ['/p/1', '/p/3'], f'click: two fast clicks, its page once, the other tabs still wait ({site.hits})')
        shown = [t['url'] for t in R.page_targets(cdp) if R.document_of(t)['state'] == 'complete']
        check(sorted(shown) == sorted([urls[1], urls[3]]), f'click: two pages in the engine ({shown})')
        check(b.quit(), 'closed normally')
        text = b.saved(); active, saved, titles = parts(text)
        check((active, saved) == (3, urls) and len(titles) == 5 and titles[1] == 'Page « 1 »' and titles[3] == 'Page « 3 »', f'closed: the tab chosen is the active one, its title kept ({titles})')

        if other:
            o = Browser(other, 'on-demand-other')
            try:
                o.fresh(); o.write_settings(False); o.seed(text); launched(o, site, [urls[3]], 6.0)
                check(o.quit() and parts(o.saved())[:2] == (3, urls), 'other: the published version reads this file, every tab in its place, the same one active')
                back = o.saved()
            finally:
                o.close()
            b.seed(back); launched(b, site, [urls[3]], 2.0)
            check(site.hits == ['/p/3'], f'other: its file read back here: one page asked for ({site.hits})')
            check(b.quit() and parts(b.saved())[:2] == (3, urls), 'other: … and every tab still there')

        b.seed(session(urls, 1, '1\n0 2 1 1 2 1\n')); launched(b, site, [urls[1], urls[2]])
        check(sorted(site.hits) == ['/p/1', '/p/2'], f'split: a split view on screen: its two pages, not the others ({site.hits})')
        check(b.quit() and '\n1\n0 2 1 1 2 1\n' in b.saved(), 'split: the group saved as it was')

        many = [site.url(i) for i in range(20, 34)]
        b.seed(session(many, 1)); cdp = launched(b, site, [many[1]], 1.0); engine = engine_of(cdp)
        for _ in range(10):   # as Ctrl+W pressed again and again: each close its own message
            b.command(ord('W')); time.sleep(0.12)
        check(wait(lambda: '/p/31' in site.hits, 20), 'closes: ten tabs closed in a row, the tab left on screen loads')
        time.sleep(2); check(site.hits == ['/p/21', '/p/31'], f'closes: … and none of those shown in between ({site.hits})')
        check(engine and engine_of(cdp) == engine and len(R.page_targets(cdp)) == 1, f'closes: the same engine, never left without a page, one page in it ({len(R.page_targets(cdp))})')
        check(b.quit() and parts(b.saved())[:2] == (1, [many[0]] + many[11:]), 'closes: the four tabs left are saved')

        first_image(b, site)
        log = lambda at: b.log.read_bytes()[at:].decode('utf-8', 'replace')
        far = ['http://one.offline.test/', site.url(1), 'http://two.offline.test/', site.url(3)]
        b.engine_args = ' --host-resolver-rules="MAP * ~NOTFOUND , EXCLUDE 127.0.0.1"'
        b.seed(session(far, 0)); at = b.log.stat().st_size; site.hits.clear(); b.start(R.free_port())
        check(wait(lambda: 'NAVIGATION FAILED' in log(at), 60), 'offline: the page on screen fails'); b.tab(1)
        check(wait(lambda: f'NAVIGATION OK {far[1]}' in log(at), 20) and site.hits == ['/p/1'], f'offline: a tab chosen after it opens, alone ({site.hits})')
        failed = log(at).count('NAVIGATION FAILED'); b.tab(2)
        check(wait(lambda: log(at).count('NAVIGATION FAILED') > failed, 20), 'offline: a tab that cannot be reached is asked for at its click, and says so')
        b.tab(3); check(wait(lambda: f'NAVIGATION OK {far[3]}' in log(at), 20), 'offline: … the next one still opens')
        check(b.quit() and parts(b.saved())[:2] == (3, far), 'offline: every tab and address kept'); b.engine_args = ''

        mute = [f'{site.base}/silent/0', site.url(1), f'{site.base}/silent/2', site.url(3)]
        b.seed(session(mute, 0)); at = b.log.stat().st_size; site.hits.clear(); b.start(R.free_port())
        check(wait(lambda: '/silent/0' in site.hits, 60), 'silent: the page on screen is asked for and never answers'); b.tab(1)
        check(wait(lambda: f'NAVIGATION OK {mute[1]}' in log(at), 20), 'silent: a tab chosen meanwhile opens')
        b.tab(2); wait(lambda: '/silent/2' in site.hits, 20); b.tab(3)
        check(wait(lambda: f'NAVIGATION OK {mute[3]}' in log(at), 20) and sorted(set(site.hits)) == ['/p/1', '/p/3', '/silent/0', '/silent/2'], f'silent: … and after a second silent one too ({site.hits})')
        check(b.quit() and parts(b.saved())[:2] == (3, mute), 'silent: closed normally, every tab and address kept')
        stopped = [l for l in b.log.read_text(encoding='utf-8', errors='replace').splitlines() if l.startswith('WEBVIEW2 ERROR')]
        check(not stopped, f'the engine never stopped in any of these starts ({stopped[:2]})')
        G.check_log(b.log, None, expect_agent=False); G.check_agents_quiet(b.log); check(True, 'agent guard: no agent of this computer')
    finally:
        b.close(); site.release.set(); site.httpd.shutdown()


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--build', required=True, help='a build folder (tools/release/build.py --out)')
    p.add_argument('--other', help="a build of main before this change: the published version's session code")
    p.add_argument('--only-first', action='store_true', help='the « first » scenario alone')
    a = p.parse_args()
    folders = [(ROOT / x).resolve() if x else None for x in (a.build, a.other)]
    for f in folders:
        assert f is None or (f / 'browser.exe').is_file(), f'no browser.exe in {f}'
    R.WORK.mkdir(parents=True, exist_ok=True)
    if a.only_first:
        site = Site(); b = Browser(folders[0], 'first')
        try:
            b.fresh(); b.write_settings(False); first_image(b, site)
        finally:
            b.close(); site.release.set(); site.httpd.shutdown()
    else:
        run(*folders)
    print(f'{"FAIL" if failures else "PASS"} restore on demand: {failures} failure(s)', flush=True)
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
