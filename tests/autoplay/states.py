#!/usr/bin/env python3
"""The autoplay rule in the states of a tab and of the engine, in the REAL browser on a hidden desktop:
  tabs     a restored tab in the background, brought to front; left and seen again; frozen and woken; the private window;
  sleep    (--only sleep, 32 minutes) a tab the browser itself put to sleep, then opened again;
  engine   the switch is fixed when the engine starts: what a person gets after an update (--old then --new), after a
           clean restart, with an old window left open, and right after a crash with the old engine still ending.

  python tests/autoplay/states.py --old build/before --new build/after
  python tests/autoplay/states.py --old build/app --new build/app --new-policy document-user-activation-required   # one build
Local pages, no agent, own profile, nothing on the screen."""
from __future__ import annotations
import argparse
import importlib.util
import json
import pathlib
import re
import shutil
import subprocess
import sys
import time

HERE = pathlib.Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location('autoplay_run', HERE / 'run.py'); A = importlib.util.module_from_spec(spec); spec.loader.exec_module(A)
R, G = A.R, A.G
GOOD, BLOCKED = 'document-user-activation-required', 'user-gesture-required'
SHORTCUT, SELECT_TAB = 0x8001, 3010   # src/main.cpp: Shortcut = WM_APP+1, SelectTabBase
bad = []


def check(ok, what):
    print(('PASS ' if ok else 'FAIL ') + what, flush=True)
    if not ok:
        bad.append(what)


def switches(folder):
    """The autoplay switches of the engines running on a profile under `folder` (their own command lines)."""
    out = subprocess.run(['powershell', '-NoProfile', '-Command', "Get-CimInstance Win32_Process -Filter \"name='msedgewebview2.exe'\" | ForEach-Object { $_.CommandLine }"],
                         capture_output=True, text=True, errors='replace').stdout
    return sorted({m[1] for l in out.splitlines() if '--type=' not in l and str(folder).lower() in l.lower() for m in [re.search(r'--autoplay-policy=(\S+)', l)] if m})


class Session:
    """One launch, watched by the agent guard."""

    def __init__(self, b, args=()):
        self.b, self.cdp = b, R.free_port(); b.start(self.cdp, args); self.guard = G.watch(b.pid, b.env(self.cdp), log=b.log, work=b.home)

    def page(self, url, seconds=60):
        """The page of this address a person sees. A restart can reopen the same address in two tabs: the hidden one loads
        no video yet, so only the shown one is asked, once its own document is there."""
        end = time.time() + seconds; seen = []
        while time.time() < end:
            seen = []
            for t in R.page_targets(self.cdp):
                if not t.get('url', '').startswith(url):
                    continue
                try:
                    ws = R.WS(t['webSocketDebuggerUrl'])
                except OSError as e:   # closed since the list was read
                    seen.append(f'no answer ({e})'); continue
                state = A.ev(ws, 'location.href+" "+document.visibilityState+" "+document.readyState')
                if state == f'{url} visible complete':
                    return ws
                seen.append(state); ws.close()
            time.sleep(0.2)
        raise RuntimeError(f'no visible page {url} in {seconds} s (seen: {seen or "none"}): read prototype.log in the test copy')

    def command(self, n):
        h = self.b.main_window(); self.b.desk(lambda: R.u32.PostMessageW(h, SHORTCUT, n, 0))

    def end(self):
        self.guard.stop(); clean = self.b.quit(); self.guard.check(); return clean


def playing(ws, ident='background'):
    return A.ev(ws, f'(()=>{{const v=document.getElementById("{ident}");return !v.paused&&v.currentTime>0}})()')


def moves(ws):
    a = A.ev(ws, 'document.getElementById("background").currentTime'); time.sleep(1); return A.ev(ws, 'document.getElementById("background").currentTime') != a


def make(build, name, policy):
    b = A.Browser(build.resolve(), name); b.policy = policy; b.fresh(); b.write_settings(adblock=False); return b


def tabs(a, base):
    url, other = base + 'cases.html', base + 'frame.html'
    b = make(a.new, 'tabs', a.new_policy)
    try:
        shutil.rmtree(b.app / 'sessions', ignore_errors=True)
        (b.app / 'session').write_text('browser-session-2\n0\n2\n' + json.dumps(other) + '\n' + json.dumps(url) + '\n0\n', encoding='utf-8', newline='\n')
        s = Session(b); s.page(other).close(); time.sleep(3); s.command(SELECT_TAB + 1); ws = s.page(url)
        check(A.wait(ws, 'document.visibilityState==="visible"&&!document.getElementById("background").paused&&document.getElementById("background").currentTime>0', 15), 'restored background tab brought to front: its silent video starts')
        check(not playing(ws, 'sound_attr') and not playing(ws, 'audio_attr'), 'restored tab: no sound starts by itself')
        s.command(SELECT_TAB); check(A.wait(ws, 'document.visibilityState==="hidden"', 10), 'the tab is really in the background'); time.sleep(2)
        s.command(SELECT_TAB + 1); A.wait(ws, 'document.visibilityState==="visible"', 10); time.sleep(1); check(moves(ws), 'tab left then seen again: its video goes on')
        s.command(SELECT_TAB); time.sleep(1); ws.call('Page.setWebLifecycleState', {'state': 'frozen'}); time.sleep(3)
        ws.call('Page.setWebLifecycleState', {'state': 'active'}); s.command(SELECT_TAB + 1); time.sleep(2)
        check(moves(ws), 'tab frozen then woken: its video goes on'); check(not playing(ws, 'sound_attr'), 'woken tab: no sound starts by itself'); ws.close(); s.end()
        s = Session(b, ['--private', url]); ws = s.page(url); time.sleep(6)
        check(playing(ws) and playing(ws, 'muted_attr'), 'private window: silent videos start'); check(not playing(ws, 'sound_attr') and not playing(ws, 'script_sound'), 'private window: no sound starts by itself'); ws.close(); s.end()
    finally:
        b.close()


def sleeping(a, base):
    """The browser's own sleep: 30 minutes in the background is the shortest choice of the setting (src/settings.h)."""
    url, other = base + 'cases.html', base + 'frame.html'; b = make(a.new, 'sleep', a.new_policy)
    try:
        with open(b.app / 'settings', 'a', encoding='utf-8', newline='\n') as f:
            f.write('sleep-minutes=30\n')
        shutil.rmtree(b.app / 'sessions', ignore_errors=True)
        (b.app / 'session').write_text('browser-session-2\n1\n2\n' + json.dumps(other) + '\n' + json.dumps(url) + '\n0\n', encoding='utf-8', newline='\n')
        s = Session(b); ws = s.page(url); time.sleep(6); check(playing(ws), 'sleep: the silent video starts'); ws.close(); s.command(SELECT_TAB)
        end = time.time() + 33 * 60
        while time.time() < end and 'TABS sleeping' not in b.log.read_text(encoding='utf-8', errors='replace'):
            time.sleep(5)
        check('TABS sleeping' in b.log.read_text(encoding='utf-8', errors='replace'), 'sleep: the browser put the tab to sleep')
        s.command(SELECT_TAB + 1); time.sleep(3); ws = s.page(url); check(moves(ws), 'sleep: the woken tab plays its silent video'); check(not playing(ws, 'sound_attr'), 'sleep: no sound starts by itself'); ws.close(); s.end()
    finally:
        b.close()


def swap(b, build, policy):
    """The program replaced by the other build, the person's data kept (an update)."""
    for f in build.resolve().iterdir():
        if f.is_file():
            shutil.copy2(f, b.app / f.name)
    b.policy = policy


def engine(a, base):
    url = base + 'cases.html'; b = make(a.old, 'engine', a.old_policy); other = None
    try:
        b.write_session(url); s = Session(b); ws = s.page(url); time.sleep(5)
        old = switches(b.app); print(f'before the update: engine {old}, silent video {"starts" if playing(ws) else "still"}'); check(old == [BLOCKED] and not playing(ws), 'before: the reported freeze'); ws.close()
        check(s.end(), 'before: closed normally'); check(switches(b.app) == [], 'before: no engine left after a normal close')
        swap(b, a.new, a.new_policy); s = Session(b); ws = s.page(url); time.sleep(5)
        check(switches(b.app) == [GOOD] and playing(ws), f'after the update and a restart, nothing else done: {switches(b.app)}, silent video starts'); ws.close(); s.end()
        # an old window left open while a new one starts on the same profile
        swap(b, a.old, a.old_policy); s = Session(b); ws = s.page(url); time.sleep(4); ws.close()
        other = A.Browser(a.new.resolve(), 'engine'); other.policy = a.new_policy; s2 = Session(other, [url]); time.sleep(12)
        failed = [l for l in b.log.read_text(encoding='utf-8', errors='replace').splitlines() if 'options-mismatch' in l]
        print(f'old window left open, new one started: engines {switches(b.app)}'); check(not failed, 'an old window left open: the new window opens (no « profile already in use »)')
        s2.end(); s.end(); swap(b, a.new, a.new_policy); s = Session(b); ws = s.page(url); time.sleep(5)
        now, starts = switches(b.app), playing(ws)
        check(now == [GOOD] and starts, f'once every window was closed: the next start has the new rule ({now}, silent video {"starts" if starts else "still"})'); ws.close(); s.end()
        # the browser killed, its old engine still ending, the new version started at once
        swap(b, a.old, a.old_policy); s = Session(b); s.page(url).close(); time.sleep(3); s.guard.stop()
        R.k32.TerminateProcess(b.hproc, 1); left = switches(b.app); job = b.job; b.pid, b.hproc, b.job = 0, None, None
        swap_error = None
        for _ in range(20):
            try:
                swap(b, a.new, a.new_policy); swap_error = None; break
            except OSError as e:
                swap_error = e; time.sleep(0.2)
        check(swap_error is None, 'crash: the program could be replaced'); s = Session(b); ws = s.page(url); t = time.time(); ok = A.wait(ws, '!document.getElementById("background").paused&&document.getElementById("background").currentTime>0', 30)
        state = A.ev(ws, '(()=>{const v=document.getElementById("background");return[document.visibilityState,location.href,"ready "+v.readyState,"network "+v.networkState,"paused "+v.paused,"at "+v.currentTime].join(" ")})()')
        check(ok and switches(b.app) == [GOOD], f'browser killed (engine still there: {left}) then started at once: {switches(b.app)}, silent video starts ({time.time() - t:.0f} s; {state})'); ws.close(); s.end()
        R.k32.TerminateJobObject(job, 1); R.k32.CloseHandle(job)
    finally:
        if other:
            other.close()
        b.close()


def main():
    p = argparse.ArgumentParser(); p.add_argument('--old', type=pathlib.Path); p.add_argument('--new', type=pathlib.Path, required=True)
    p.add_argument('--old-policy'); p.add_argument('--new-policy'); p.add_argument('--only', choices=['tabs', 'engine', 'sleep']); a = p.parse_args()
    base = f'http://127.0.0.1:{A.serve()}/'
    for name, fn in (('tabs', tabs), ('engine', engine), ('sleep', sleeping)):
        if (a.only or name) == name and (name != 'sleep' or a.only) and (name != 'engine' or a.old):
            try:
                fn(a, base)
            except Exception as e:
                check(False, f'{name} stopped: {type(e).__name__}: {e}')
    print(f'{"FAIL" if bad else "OK"}: {len(bad)} failure(s)')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
