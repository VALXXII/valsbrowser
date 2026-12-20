#!/usr/bin/env python3
"""O11 (design/annotation-plan-2026-11-24.md §2.2, lot 5) — what the browser costs at rest with a bubble open. REAL window.

    python tests/chat/chat_qa_idle_bubble.py [--settle 8] [--window 30]      (CHAT_QA_BUILD=<folder under build/>, default annotation-general-app)

From 0.3.630 to 0.3.769 a thread posted a message to the bubble's window every 10 ms while a bubble was open (a QA
diagnostic left in the published browser). It now starts only in test mode (tests/chat/o11_watch_contract_test.py).
This suite measures both, each in its own fresh copy of the browser (same guards as tests/chat/final: a copy of the
build, its own profile, the fake agent, BROWSER_ANNOTATIONS_TEST=1, agent configurations redirected under build/):

  publie       BROWSER_CHAT_UI_WATCH=0 — the watch off, as in the published browser
  diagnostic   the watch on, as every published version from 0.3.630 to 0.3.769 ran it

For each: annotation mode on (Commentaire), a real click on the page's title, the bubble open and left alone; after
`--settle` seconds, the CPU time of browser.exe (user + kernel, GetProcessTimes — its WebView2 processes are not
counted, as in tests/annotations/idle_measure.py) over `--window` seconds, in % of one core.

Checks (blocking): the bubble is open for the whole window; « publie » never starts the watch thread (its log line is
absent) while « diagnostic » does (the line exists, so its absence means something); both measures were taken.
The two CPU figures are MEASURES, written in the report at every run: no threshold was decided for them.
-> build/chat-qa/o11-idle.json. Only when the computer is free: one real-window suite at a time, nobody at the keyboard.
"""
from __future__ import annotations
import argparse
import ctypes
import ctypes.wintypes as W
import json
import os
import pathlib
import sys
import time
import traceback

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE)); sys.path.insert(0, str(HERE / 'final'))
os.environ.setdefault('CHAT_QA_BUILD', 'annotation-general-app')   # the general test's build (tests/annotation-general/run.py sets it too)
import qa_final as F   # noqa: E402
from qa_final import C, Q   # noqa: E402

k32 = ctypes.windll.kernel32
k32.OpenProcess.restype = W.HANDLE
k32.OpenProcess.argtypes = [W.DWORD, W.BOOL, W.DWORD]
k32.GetProcessTimes.argtypes = [W.HANDLE] + [ctypes.POINTER(W.FILETIME)] * 4
k32.CloseHandle.argtypes = [W.HANDLE]
WATCH_LINE = 'UI thread watch started'
ELEMENT = 'h1.hero-title'
VARIANTS = [('publie', {'BROWSER_CHAT_UI_WATCH': '0'}), ('diagnostic', {})]


def cpu_ms(handle):
    c, e, kt, ut = W.FILETIME(), W.FILETIME(), W.FILETIME(), W.FILETIME()
    if not k32.GetProcessTimes(handle, ctypes.byref(c), ctypes.byref(e), ctypes.byref(kt), ctypes.byref(ut)):
        return None
    return ((kt.dwHighDateTime << 32 | kt.dwLowDateTime) + (ut.dwHighDateTime << 32 | ut.dwLowDateTime)) / 1e4


def measure(name, env, settle, window):
    """One variant in its own browser. Returns (the % of one core used at rest with the bubble open or None, the failed steps)."""
    R = F.Report('o11-idle/' + name); before = C.fingerprints(); got = {'percent': None}

    def body():
        F.launch(extra_env=env)
        F.mode_on('comment')
        F.front(); p = F.element_point(ELEMENT); m = F.log_mark()
        F.click_at(*p)
        shown = F.wait_bubble_shown(5.0)
        if not R.step(f'{name}: a click on the title opens the bubble', shown is not None, F.bubble_shown()):
            return
        F.wait_log(r'CHAT bubble opened on', m, 5)
        time.sleep(settle)
        handle = k32.OpenProcess(0x1000, False, Q.our_pid())   # PROCESS_QUERY_LIMITED_INFORMATION
        if not R.step(f'{name}: the browser process can be measured', bool(handle)):
            return
        try:
            c0 = cpu_ms(handle); t0 = time.perf_counter(); open_all = True
            while time.perf_counter() - t0 < window:   # nothing is sent to the browser during the window: the user reading
                time.sleep(1.0)
                open_all = open_all and F.bubble_shown()[0]
            c1 = cpu_ms(handle); seconds = time.perf_counter() - t0
        finally:
            k32.CloseHandle(handle)
        R.step(f'{name}: the bubble stayed open during the whole window', open_all)
        if R.step(f'{name}: the measure was taken', c0 is not None and c1 is not None and seconds > 1):
            got['percent'] = round((c1 - c0) / (seconds * 1000.0) * 100.0, 2)
        started = WATCH_LINE in C.log_text()[m:]
        if name == 'publie':
            R.step('publie: the watch thread never starts (no 10 ms beat while a bubble is open)', not started)
        else:
            R.step('diagnostic: the watch thread starts in test mode (its log line exists)', started)
        R.data['measures'] = {'cpuPercentOfOneCore': got['percent'], 'windowSeconds': round(seconds, 1), 'settleSeconds': settle, 'watchStarted': started}
        R.capture('bulle-au-repos')

    try:
        body()
    except BaseException:
        traceback.print_exc()
        R.step(f'{name}: run without exception', False, traceback.format_exc()[-800:])
    finally:
        F.finish(R, before)
    return got['percent'], R.failed


def main():
    for s in (sys.stdout, sys.stderr):
        try:
            s.reconfigure(encoding='utf-8')
        except Exception:
            pass
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--settle', type=float, default=8.0); ap.add_argument('--window', type=float, default=30.0)
    a = ap.parse_args()
    out = {'element': ELEMENT, 'variants': {}}; failed = []
    for name, env in VARIANTS:
        print(f'===== {name}', flush=True)
        percent, bad = measure(name, env, a.settle, a.window)
        out['variants'][name] = {'cpuPercentOfOneCore': percent, 'failed': bad}; failed += bad
        print(f'MESURE o11 {name}: {percent} % d\'un cœur au repos, bulle ouverte ({a.window:.0f} s)', flush=True)
    p, d = out['variants']['publie']['cpuPercentOfOneCore'], out['variants']['diagnostic']['cpuPercentOfOneCore']
    if p is not None and d is not None:
        out['saved'] = round(d - p, 2)
        print(f'MESURE o11 écart : le diagnostic coûtait {out["saved"]} point(s) de cœur de plus que la version publiée', flush=True)
    C.QA.mkdir(parents=True, exist_ok=True)
    (C.QA / 'o11-idle.json').write_text(json.dumps(out, indent=2, ensure_ascii=False), encoding='utf-8')
    print(('FAILED ' + ' · '.join(failed)) if failed else 'o11 idle: all checks passed', flush=True)
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
