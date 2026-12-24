#!/usr/bin/env python3
"""A session goes from this build to the PUBLISHED browser and back: both real programs, on one profile folder, on a
Windows desktop of its own (never displayed). The titles this build adds to a session (src/session.h) must cost nothing
to the version people already have, in the three files that hold a session:

  session    six tabs, two split views, titles: written here, opened by the published version, opened here again, twice
  closed     the « closed windows » file: a window closed here is reopened by the published version (Ctrl+Maj+T), the
             one it closes is reopened here with its titles, its split views and one split view loaded
  handover   the file a window is handed over with (--restore-window), written here, opened by the published version
  profiles   two profiles in one window and favourites in each: both versions in turn, nothing changed in any of them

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
import json
import pathlib
import re
import shutil
import sys
import time

HERE = pathlib.Path(__file__).resolve().parent
_spec = importlib.util.spec_from_file_location('restore_on_demand', HERE / 'on_demand.py')
O = importlib.util.module_from_spec(_spec); sys.modules[_spec.name] = O; _spec.loader.exec_module(O)
R, G, check, wait = O.R, O.G, O.check, O.wait
THEIRS = 'browser-published.exe'
LOADS_AT_CLICK = 2043   # the first published build that loads a restored tab at its click, as this one does: before it, all at once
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


FAVOURITES = 'browser-bookmarks 1\n16\t1\tL\t1700000000\tBarre\thttp://127.0.0.1/a\n17\t1\tF\t1700000000\tDossier\t\n18\t17\tL\t1700000000\tDedans\thttp://127.0.0.1/b\nend\t3\n'
PROFILES = 'browser-profiles 1\nlast=default\np=default|house|0|0|1|Personnel\np=ptravail01|briefcase|150|140|0|Travail\n'


def household(b):
    """Everything a restart may not change: each profile's favourites and tabs, the profiles' own lines, who shares the window."""
    places = {'default': b.app, 'ptravail01': b.app / 'profiles' / 'ptravail01'}; read = lambda f: f.read_text(encoding='utf-8') if f.is_file() else ''
    tabs = {k: [state(f.read_text(encoding='utf-8')) for f in (d / 'sessions').iterdir() if f.is_file() and not f.suffix] for k, d in places.items()}
    sets = [sorted(re.sub(r'\|[^|]*\|', '|', l) for l in f.read_text(encoding='utf-8').split('\n')[1:] if l) for f in (b.app / 'windows').iterdir() if f.is_file()]
    return tabs, {k: read(d / 'bookmarks') for k, d in places.items()}, [l for l in read(b.app / 'profiles.txt').split('\n') if l.startswith('p=')], sets


def profiles(b, site, at_click):
    paths = lambda *n: [f'/p/{i}' for i in n]
    home, work = [site.url(i) for i in range(3)], [site.url(i) for i in range(10, 14)]; far = b.app / 'profiles' / 'ptravail01'
    shutil.rmtree(b.app / 'sessions', ignore_errors=True); shutil.rmtree(b.app / 'windows', ignore_errors=True); shutil.rmtree(far, ignore_errors=True)
    for d in (b.app / 'sessions', b.app / 'windows', far / 'sessions'):
        d.mkdir(parents=True)
    put = lambda f, text: f.write_text(text, encoding='utf-8', newline='\n')
    put(b.app / 'profiles.txt', PROFILES); put(b.app / 'windows' / '00000000deadbeef', 'browser-window-set 1\nslot=default|wqaA|active\nslot=ptravail01|wqaB|cached\n')
    put(b.app / 'sessions' / 'wqaA', O.session(home, 2, '1\n0 2 0 1 2 1\n')); put(far / 'sessions' / 'wqaB', O.session(work, 1, '1\n0 2 2 3 1 1\n'))
    put(b.app / 'bookmarks', FAVOURITES); put(far / 'bookmarks', FAVOURITES.replace('Barre', 'Bureau')); shutil.copy2(b.app / 'settings', far / 'settings'); want = household(b)
    for turn, exe in enumerate((THEIRS, 'browser.exe', THEIRS, 'browser.exe'), 1):
        who = 'the published version' if exe == THEIRS else 'this build'; site.hits.clear(); b.start(R.free_port(), exe)
        pages = paths(0, 1, 2) if exe == THEIRS and not at_click else paths(0, 2)   # the split view on screen only
        check(wait(lambda: sorted(set(site.hits)) == pages, 60), f'profiles, start {turn}, {who}: the window opens ({sorted(set(site.hits))})'); time.sleep(3)
        check(sorted(set(site.hits)) == pages and b.quit(), f'profiles, start {turn}: … and nothing more; closed'); got = household(b)
        for name, a, z in zip(('tabs and split views', 'favourites', 'profiles', 'window'), want, got):
            check(a == z, f'profiles, start {turn}, {who}: {name} of both profiles unchanged' + ('' if a == z else f' (was {a}, now {z})'))


def run(build, published):
    site = O.Site(); urls = [site.url(i) for i in range(6)]; b = O.Browser(build, 'published')
    paths = lambda *n: sorted(f'/p/{i}' for i in n)
    asked = lambda: sorted(set(site.hits))
    at_click = json.loads((published / 'version.json').read_text(encoding='utf-8'))['build'] >= LOADS_AT_CLICK
    theirs_load = paths(1, 2) if at_click else paths(*range(6)); what = 'the split view on screen only' if at_click else 'the six tabs'
    titles = [f'Page « {i} »' if 0 < i < 5 or not at_click else '127.0.0.1' for i in range(6)]   # a page never loaded has its site's name
    try:
        b.fresh(); b.write_settings(False); shutil.copy2(published / 'browser.exe', b.app / THEIRS)
        print('     published program: sha256', hashlib.sha256((b.app / THEIRS).read_bytes()).hexdigest(), flush=True)

        b.seed(O.session(urls, 1, GROUPS)); O.launched(b, site, urls[1:3], 1.0); b.tab(3)
        check(wait(lambda: asked() == paths(1, 2, 3, 4), 30), f'session: written here, its two split views opened ({asked()})')
        time.sleep(2); b.tab(1); time.sleep(1); check(b.quit(), 'session: closed'); text = b.saved(); want = state(text)
        check(want[:2] == (1, urls) and len(want[2]) == 2 and O.parts(text)[2][1:5] == [f'Page « {i} »' for i in range(1, 5)], f'session: tabs, split views and titles in the file ({O.parts(text)[2]})')
        for turn in (1, 2):
            site.hits.clear(); b.start(R.free_port(), THEIRS)
            check(wait(lambda: asked() == theirs_load, 60), f'session, turn {turn}: the published version opens {what} ({asked()})')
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
        check(reopened and wait(lambda: asked() == theirs_load, 60) and not closed_files(b), f'closed: Ctrl+Maj+T there reopens it, {what} ({asked()})'); time.sleep(3)
        post(b, reopened, R.WM_CLOSE, 0); check(wait(lambda: len(closed_files(b)) == 1 and reopened not in windows(b), 20), 'closed: closed by the published version, set aside')
        body, head = closed_session(closed_files(b)[0]); check(state(body) == want and titles[5] in head and 'Page « 4 »' in head, 'closed: … its file has the six tabs, split views and titles')
        before = windows(b); known = set(session_files(b)); site.hits.clear(); post(b, mine, O.SHORTCUT, ord('U')); back = new_window(b, before)
        check(back and wait(lambda: asked() == paths(1, 2), 40), f'closed: Ctrl+Maj+T here reopens that one: the split view on screen only ({asked()})'); time.sleep(4)
        handed = set(session_files(b)) - known; check(len(handed) == 1, f'handover: its file ({len(handed)})'); name = handed.pop(); file = (b.app / 'sessions' / name).read_text(encoding='utf-8')
        check(state(file) == want and O.parts(file)[2] == titles, f'handover: tabs, split views and every title in it, the tabs not opened too ({O.parts(file)[2]})')

        b.kill(); shutil.rmtree(b.app / 'sessions'); (b.app / 'sessions').mkdir(); (b.app / 'sessions' / name).write_text(file, encoding='utf-8', newline='\n')
        site.hits.clear(); b.start(R.free_port(), THEIRS, ('--restore-window', name))
        check(wait(lambda: asked() == theirs_load, 60), f'handover: the published version started on it opens {what} ({asked()})'); time.sleep(2)
        check(b.quit() and state(b.saved()) == want, f'handover: … and saves them as they were ({state(b.saved())})')
        O.launched(b, site, urls[1:3], 1.0); check(b.quit() and state(b.saved()) == want, 'handover: opened here again, nothing lost')
        profiles(b, site, at_click)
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
