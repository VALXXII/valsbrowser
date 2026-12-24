#!/usr/bin/env python3
"""R41 (comment bubble: one menu replaces another), real window: the check of chat_qa_comment_v5 (morph, unchanged: every
page image against the window region on one clock, see r41_judge) run N rounds in a row in one browser session, three
switches per round, idle or under a load of your own.

    CHAT_QA_BUILD=<dir under build/> python -X utf8 tests/chat/menu_region_trace.py [--rounds 20] [--out <dir>] [--load-note <text>] [--keep-frames N]

Per switch (model -> mode, mode -> model, model -> Effort), one line: the check's verdict and its reasons, the click's
delivery to the page, the first image of the new menu, images out, images late, the named exception (used or not, its
pixels). trace.json keeps every measure. Frames of the check are written for its red switches (at most 6) and for the
first N switches (--keep-frames, captures). Every red switch also writes rNN-r41-<switch>-raw.json (the judge's raw inputs:
python tests/chat/r41_rejudge.py <file> replays it with no window) and prints one « RED detail » line per red image: the
bound of the named exception that refused it, the region sample it was judged on and that sample's age. Same guards as chat_qa_comment_v5 (fake agent only, agent guard, fingerprints,
our processes by PID), and no « AGENTS <cli>: ready <version> » line in the log afterwards. Exit code 0 only when every
switch is green.
Run without -I: the check's frames need Pillow (the user's site-packages on the test server).
"""
from __future__ import annotations
import json
import os
import pathlib
import re
import sys
import time
import traceback

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import chat_qa as C   # noqa: E402
import chat_qa_comment_v2 as V   # noqa: E402
import chat_qa_comment_v5 as V5   # noqa: E402

args = sys.argv[1:]
opt = lambda n, d=None: args[args.index(n) + 1] if n in args else d
ROUNDS = int(opt('--rounds', '20'))
OUT = pathlib.Path(opt('--out', str(C.QA / 'menu-region-trace'))).resolve()
NOTE = opt('--load-note', '')
KEEP = int(opt('--keep-frames', '0'))   # the check's images of the first N switches are written even when green (captures)
V5.OUT = OUT

# the check's frames: kept in memory, written only for a red switch or the first KEEP switches
_pending = []
_save = V5.save_png
V5.save_png = lambda frame, name: _pending.append((frame, name))
# a red switch's raw inputs (small): always written, under its round's name (tests/chat/r41_rejudge.py replays them)
_raws = []
_save_raw = V5.save_raw
V5.save_raw = lambda data, name: _raws.append((data, name))

SWITCHES = [('modele-vers-mode', lambda: C.click_panel('button.m'), lambda: C.click_panel('button.tb.mode')),
            ('mode-vers-modele', lambda: None, lambda: C.click_panel('button.m')),
            ('modele-vers-effort', lambda: C.click_panel('button.m'), lambda: C.click_panel(text='Effort'))]


def run():
    OUT.mkdir(parents=True, exist_ok=True)
    summary = {'build': os.environ.get('CHAT_QA_BUILD', ''), 'note': NOTE, 'rounds': [], 'started': time.strftime('%Y-%m-%d %H:%M:%S')}
    before = C.fingerprints()
    flog = C.WORK / 'fake-agent.log'
    try:
        flog.unlink()
    except OSError:
        pass
    fake = C.TOOLS / 'fake-acp-agent.exe'
    C.launch(extra_env={'BROWSER_CHAT_PANEL_IDLE_MS': '60000', 'BROWSER_CHAT_AGENT_IDLE_MS': '600000',
                        'BROWSER_CHAT_FAKE_AGENT': f'"{fake}" --resume --claude-like --log "{flog}" --edit "{V.GAP_EDIT}"'})
    written = n = 0
    try:
        time.sleep(1.0)
        C.shortcut('A'); V5.step('mode on', V5.logged(r'ANNOTATE mode on', 0, 10)); time.sleep(1.2)
        if C.invoke('AnnotationConnectLater') or C.invoke('AnnotationConnectClose'):
            time.sleep(0.6)
        V.front()
        m1 = V5.mark(); C.invoke('AnnotationLayoutComment'); V5.logged(r'CHAT layout: Commentaire', m1, 5); time.sleep(1.5)
        C.page("(function(){document.documentElement.style.background='#fff';document.body.style.background='#fff';"
               "var d=document.createElement('div');d.id='qa-mag';d.style.cssText='position:absolute;left:40px;top:320px;width:220px;height:90px;background:#ff00ff;z-index:5';"
               "document.body.appendChild(d);window.scrollTo(0,0);return 1})()")
        time.sleep(0.6)
        m2 = V5.mark(); C.click_page('#qa-mag'); V5.step('the bubble opens on the element', V5.logged(r'CHAT bubble opened on', m2, 10)); V5.logged(r'CHAT panel ready', 0, 5); time.sleep(1.2)
        V.front(); time.sleep(0.3)
        anim = __import__('ctypes').c_int(0); __import__('ctypes').windll.user32.SystemParametersInfoW(0x1042, 0, __import__('ctypes').byref(anim), 0)
        summary['clientAreaAnimation'] = bool(anim.value)   # off = the reduced-motion path (one image, no movement)
        print(f"animations in windows: {'on' if anim.value else 'OFF (reduced motion)'}", flush=True)
        for rnd in range(ROUNDS):
            C.guard_check()
            row = {'round': rnd + 1, 'switches': {}}
            for label, first, then in SWITCHES:
                if label == 'modele-vers-effort':
                    V5.close_menus()   # as in chat_qa_comment_v5: its click on the model button must open the model menu, not close it
                _pending.clear(); _raws.clear(); V5.report['measures'].pop('r41-' + label, None)   # a switch that stops early leaves none (never the last round's)
                ok = V5.morph(label, first, then)
                for data, name in _raws:
                    _save_raw(data, f'r{rnd + 1:02d}-{name}')
                _raws.clear()
                m = dict(V5.report['measures'].get('r41-' + label, {}))
                m['check'] = ok
                row['switches'][label] = m
                if (not ok and written < 6) or n < KEEP:
                    for fr, name in _pending:
                        _save(fr, f'r{rnd + 1:02d}-{name}')
                    written += not ok
                _pending.clear(); n += 1
                e = m.get('exception') or []
                print(f"round {rnd + 1} {label}: check {'PASS' if ok else 'FAIL'} click {m.get('clickMs')} first-new {m.get('firstNewMs')} "
                      f"images {m.get('pageImages')} out {m.get('outImages')} late {m.get('lateImages')} empty {m.get('emptyImages')} black {m.get('blackImages')} "
                      f"exception {len(e)} img {max([x['topPx'] for x in e] or [0])} px excused {len(m.get('excused') or [])} out {len(m.get('excusedLate') or [])} late"
                      + ('' if ok else f" — {'; '.join(m.get('reasons') or ['see report'])}"), flush=True)
            V5.close_menus()
            summary['rounds'].append(row)
            (OUT / 'trace.json').write_text(json.dumps(summary, indent=1, ensure_ascii=False, default=str), encoding='utf-8')
    except Exception:
        traceback.print_exc()
        summary['exception'] = traceback.format_exc()[-800:]
    finally:
        C.quit_all()
        after = C.fingerprints()
        summary['fingerprintsUnchanged'] = before == after
        log = C.LOG.read_text(encoding='utf-8', errors='replace') if C.LOG.exists() else ''
        summary['realAgentReadyLines'] = [l for l in log.splitlines() if re.search(r'AGENTS [^:\r\n]+: ready \d', l)][:5]   # « AGENTS <cli>: ready <version> »: a real agent
        (OUT / 'trace.json').write_text(json.dumps(summary, indent=1, ensure_ascii=False, default=str), encoding='utf-8')
    checks = [(lab, s) for r in summary['rounds'] for lab, s in r['switches'].items()]
    for lab, _, _ in SWITCHES:
        mine = [s for l, s in checks if l == lab]
        exc = [s for s in mine if s.get('exception')]
        print(f"{lab}: green {sum(1 for s in mine if s.get('check'))}/{len(mine)}; named exception used in {len(exc)} "
              f"(at most {max([len(s['exception']) for s in exc] or [0])} image(s), {max([x['topPx'] for s in exc for x in s['exception']] or [0])} px); "
              f"excuse (region read before its change) used in {sum(1 for s in mine if s.get('excused') or s.get('excusedLate'))}")
    red = sum(1 for _, s in checks if not s.get('check'))
    print(f"{len(checks)} switches: check red {red}; fingerprints unchanged {summary['fingerprintsUnchanged']}; AGENTS ready lines {len(summary['realAgentReadyLines'])}")
    good = 'exception' not in summary and summary['fingerprintsUnchanged'] and not summary['realAgentReadyLines']
    return 0 if good and red == 0 and checks else 1


if __name__ == '__main__':
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding='utf-8')
        except Exception:
            pass
    sys.exit(run())
