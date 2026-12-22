#!/usr/bin/env python3
"""A session goes from this build to the PUBLISHED browser and back: both real programs, on one profile folder, on a
Windows desktop of its own (never displayed). The titles this build adds to a session (src/session.h) must cost nothing
to the version people already have, in the three files that hold a session:

  session    six tabs, two split views, titles: written here, opened by the published version, opened here again, twice
  closed     the « closed windows » file: a window closed here is reopened by the published version (Ctrl+Maj+T), the
             one it closes is reopened here with its titles, its split views and one split view loaded
  handover   the file a window is handed over with (--restore-window), written here, opened by the published version

The published program is copied beside this build's under another name: they share the data, as an old and a new window
do after an update. No agent of this computer (tests/agent-guard).
  python -I tests/restore-first-load/published_e2e.py --build build/restore-on-demand-app --published <its unpacked folder>
Exit code 0 = every check passed. Screen-free.
"""
from __future__ import annotations
import argparse
import ctypes
import ctypes.wintypes as W
import hashlib
import importlib.util
import pathlib
import shutil
import sys
import time

HERE = pathlib.Path(__file__).resolve().parent
_spec = importlib.util.spec_from_file_location('restore_on_demand', HERE / 'on_demand.py')
O = importlib.util.module_from_spec(_spec); sys.modules[_spec.name] = O; _spec.loader.exec_module(O)
R, G, check, wait = O.R, O.G, O.check, O.wait
THEIRS = 'browser-published.exe'
GROUPS = '2\n0 2 1 1.5 2 1\n1 2 3 1 4 1\n'   # tabs 1 and 2 side by side, 3 and 4 one above the other


def groups_of(text):
    lines = text.split('\n'); n = int(lines[2]); k = int(lines[3 + n]); return lines[4 + n:4 + n + k]


def state(text):
    """(active, addresses, split views): what must never change."""
    active, urls, _ = O.parts(text); return active, urls, groups_of(text) if urls else []


def windows(b):
    """{pid: window} of every browser window on the test's desktop."""
    def look():
        found = {}

        @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
        def cb(h, _):
            n = ctypes.create_unicode_buffer(64); R.u32.GetClassNameW(h, n, 64)
            if n.value == 'LisiereBrowser' and R.u32.IsWindowVisible(h):
                q = W.DWORD(); R.u32.GetWindowThreadProcessId(h, ctypes.byref(q)); found[q.value] = h
            return True
        R.u32.EnumWindows(cb, 0); return found
    return b.desk(look)


def new_window(b, before, seconds=40):
    wait(lambda: set(windows(b)) - set(before), seconds); fresh = set(windows(b)) - set(before)
    return fresh.pop() if len(fresh) == 1 else 0


def post(b, pid, message, w):
    h = windows(b)[pid]; b.desk(lambda: R.u32.PostMessageW(h, message, w, 0))


def closed_files(b):
    d = b.app / 'sessions' / 'closed'; return [f for f in d.iterdir() if f.is_file()] if d.is_dir() else []


def closed_session(f):
    text = f.read_text(encoding='utf-8'); assert text.startswith('browser-closed-window-1\n'), text[:60]
    return text[text.index('browser-session-2\n'):], text[:text.index('browser-session-2\n')]


def session_files(b):
    return {f.name: f for f in (b.app / 'sessions').iterdir() if f.is_file() and not f.suffix}


def run(build, published):
    site = O.Site(); urls = [site.url(i) for i in range(6)]; b = O.Browser(build, 'published')
    paths = lambda *n: sorted(f'/p/{i}' for i in n)
    asked = lambda: sorted(set(site.hits))
    try:
        b.fresh(); b.write_settings(False); shutil.copy2(published / 'browser.exe', b.app / THEIRS)
        print('     published program: sha256', hashlib.sha256((b.app / THEIRS).read_bytes()).hexdigest(), flush=True)

        b.seed(O.session(urls, 1, GROUPS)); O.launched(b, site, urls[1:3], 1.0); b.tab(3)
        check(wait(lambda: asked() == paths(1, 2, 3, 4), 30), f'session: written here, its two split views opened ({asked()})')
        time.sleep(2); b.tab(1); time.sleep(1); check(b.quit(), 'session: closed'); text = b.saved(); want = state(text)
        check(want[:2] == (1, urls) and len(want[2]) == 2 and O.parts(text)[2][1:5] == [f'Page « {i} »' for i in range(1, 5)], f'session: tabs, split views and titles in the file ({O.parts(text)[2]})')
        for turn in (1, 2):
            site.hits.clear(); b.start(R.free_port(), THEIRS)
            check(wait(lambda: asked() == paths(*range(6)), 60), f'session, turn {turn}: the published version opens the six tabs ({asked()})')
            time.sleep(2); check(b.quit() and state(b.saved()) == want, f'session, turn {turn}: … and saves them as they were ({state(b.saved())})')
            O.launched(b, site, urls[1:3], 2.0); check(asked() == paths(1, 2), f'session, turn {turn}: opened here again: the split view on screen only ({asked()})')
            check(b.quit() and state(b.saved()) == want, f'session, turn {turn}: … nothing lost ({state(b.saved())})')

        shutil.rmtree(b.app / 'sessions', ignore_errors=True); b.seed(O.session([site.url(9)], 0)); port = O.launched(b, site, [site.url(9)], 1.0); mine = b.pid
        (b.app / 'sessions' / 'handed-1').write_text(text, encoding='utf-8', newline='\n'); before = windows(b); site.hits.clear()
        b.spawn(port, args=('--restore-window', 'handed-1')); second = new_window(b, before)
        check(second and wait(lambda: asked() == paths(1, 2), 40), f'closed: a second window here, six tabs ({asked()})'); time.sleep(2)
        post(b, second, R.WM_CLOSE, 0); check(wait(lambda: len(closed_files(b)) == 1 and second not in windows(b), 20), 'closed: closed here, set aside')
        check(state(closed_session(closed_files(b)[0])[0]) == want, 'closed: … with its tabs and split views')
        before = windows(b); b.spawn(port, THEIRS); theirs = new_window(b, before); check(theirs, 'closed: a window of the published version beside it'); time.sleep(3)
        before = windows(b); site.hits.clear(); post(b, theirs, O.SHORTCUT, ord('U')); reopened = new_window(b, before)
        check(reopened and wait(lambda: asked() == paths(*range(6)), 60) and not closed_files(b), f'closed: Ctrl+Maj+T there reopens it, six tabs ({asked()})'); time.sleep(3)
        post(b, reopened, R.WM_CLOSE, 0); check(wait(lambda: len(closed_files(b)) == 1 and reopened not in windows(b), 20), 'closed: closed by the published version, set aside')
        body, head = closed_session(closed_files(b)[0]); check(state(body) == want and 'Page « 5 »' in head, 'closed: … its file has the six tabs, split views and titles')
        before = windows(b); known = set(session_files(b)); site.hits.clear(); post(b, mine, O.SHORTCUT, ord('U')); back = new_window(b, before)
        check(back and wait(lambda: asked() == paths(1, 2), 40), f'closed: Ctrl+Maj+T here reopens that one: the split view on screen only ({asked()})'); time.sleep(4)
        handed = set(session_files(b)) - known; check(len(handed) == 1, f'handover: its file ({len(handed)})'); name = handed.pop(); file = (b.app / 'sessions' / name).read_text(encoding='utf-8')
        check(state(file) == want and O.parts(file)[2] == [f'Page « {i} »' for i in range(6)], f'handover: tabs, split views and every title in it, the tabs not opened too ({O.parts(file)[2]})')

        b.kill(); shutil.rmtree(b.app / 'sessions'); (b.app / 'sessions').mkdir(); (b.app / 'sessions' / name).write_text(file, encoding='utf-8', newline='\n')
        site.hits.clear(); b.start(R.free_port(), THEIRS, ('--restore-window', name))
        check(wait(lambda: asked() == paths(*range(6)), 60), f'handover: the published version started on it opens the six tabs ({asked()})'); time.sleep(2)
        check(b.quit() and state(b.saved()) == want, f'handover: … and saves them as they were ({state(b.saved())})')
        O.launched(b, site, urls[1:3], 1.0); check(b.quit() and state(b.saved()) == want, 'handover: opened here again, nothing lost')
        G.check_log(b.log, None, expect_agent=False); G.check_agents_quiet(b.log); check(True, 'agent guard: no agent of this computer')
    finally:
        b.close(); site.release.set(); site.httpd.shutdown()


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--build', required=True, help='a build folder of this branch (tools/release/build.py --out)')
    p.add_argument('--published', required=True, help='the published release, unpacked')
    a = p.parse_args(); folders = [(O.ROOT / x).resolve() for x in (a.build, a.published)]
    for f in folders:
        assert (f / 'browser.exe').is_file(), f'no browser.exe in {f}'
    R.WORK.mkdir(parents=True, exist_ok=True); run(*folders)
    print(f'{"FAIL" if O.failures else "PASS"} session with the published version: {O.failures} failure(s)', flush=True)
    return 1 if O.failures else 0


if __name__ == '__main__':
    sys.exit(main())
