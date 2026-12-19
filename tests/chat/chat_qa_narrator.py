#!/usr/bin/env python3
"""Narrator pass over the annotation mode, REAL-window part (plan design/annotation-plan-2026-11-24.md, lot 5).

    python tests/chat/chat_qa_narrator.py [--with-narrator]      (CHAT_QA_BUILD=<folder under build/>, default annotation-general-app)

The windowless part (tests/chat-panel/narrator.py) reads what the chat PAGE gives a screen reader. This one checks, in
the real browser, what only a real window can show: that the same things reach UI Automation — the interface the
Narrator reads — from ANOTHER process, through the browser's own windows (the main window, the band, the bubble's
separate window), with the real keyboard.

Same guards as tests/chat/final: a copy of the build, its own profile, the fake agent, BROWSER_ANNOTATIONS_TEST=1.

  1. the band's two layout buttons are named buttons for UI Automation
  2. a real click on a title opens the bubble: the keyboard focus, read system wide, is the bubble's input, named
  3. the bubble is in the tree of one of the browser's windows, as a named area (« Commentaire sur … »)
  4. real Tab presses: every stop is a named control of the browser; Maj+Tab comes back
  5. a turn that asks a permission (fake agent): the page's announcement of the question is in the tree (its urgency
     is read when the client can read it — else it is the one proven by tests/chat-panel/narrator.py);
     « Refuser » and « Autoriser » are named, enabled buttons on screen; Tab reaches « Autoriser » from where the focus
     was, Entrée on it answers
  6. Échap closes the bubble and the keyboard focus is back in the browser, out of the bubble

--with-narrator starts the REAL Narrator (it speaks aloud for about a minute; started by this script, stopped by it;
left alone when it was already running) and plays the same steps while it reads: the browser must answer as fast, the
same facts must hold. What the Narrator SAYS is not recorded — it speaks from the very properties checked here (name,
type, state, live setting). -> build/chat-qa/narrator-window/report.json, captures.
Only when the computer is free: one real-window suite at a time, nobody at the keyboard.
"""
from __future__ import annotations
import argparse
import ctypes
import json
import os
import pathlib
import subprocess
import sys
import threading
import time
import traceback

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE)); sys.path.insert(0, str(HERE / 'final'))
os.environ.setdefault('CHAT_QA_BUILD', 'annotation-general-app')   # the general test's build (tests/annotation-general/run.py sets it too)
import qa_final as F   # noqa: E402
from qa_final import C, Q   # noqa: E402

VK_TAB, VK_RETURN, VK_ESCAPE = 0x09, 0x0D, 0x1B
SPOKEN = {'Button', 'Edit', 'Hyperlink', 'MenuItem', 'CheckBox', 'RadioButton', 'ComboBox', 'ListItem', 'Document', 'Group', 'Text', 'Pane', 'Custom', 'TabItem', 'SplitButton'}
TITLE = 'h1.hero-title'


class Uia:
    """tests/chat/uia_narrator.ps1, kept running: one question per line, one JSON answer."""
    def __init__(self):
        self.p = subprocess.Popen(['powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', str(HERE / 'uia_narrator.ps1')],
                                  stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, encoding='utf-8', errors='replace')
        self.slowest = 0.0

    def ask(self, line, timeout=90.0):
        t0 = time.time(); out = []; box = {}
        self.p.stdin.write(line + '\n'); self.p.stdin.flush()

        def read():
            while True:
                l = self.p.stdout.readline()
                if not l or l.strip() == 'END':
                    break
                out.append(l)
            box['done'] = True
        t = threading.Thread(target=read, daemon=True); t.start(); t.join(timeout)
        self.slowest = max(self.slowest, time.time() - t0)
        if not box.get('done'):
            return {'error': 'timeout'}
        try:
            return json.loads(''.join(out) or 'null')
        except ValueError:
            return {'error': ''.join(out)[:300]}

    def focus(self):
        r = self.ask(f'focus {Q.our_pid()}')
        return r if isinstance(r, dict) else {'error': str(r)}

    def find(self, needle):
        r = self.ask(f'find {Q.our_pid()} {needle}')
        return r if isinstance(r, list) else []

    def ids(self, names):
        r = self.ask(f'ids {Q.our_pid()} {",".join(names)}')
        return r if isinstance(r, dict) else {}

    def close(self):
        try:
            self.p.stdin.write('quit\n'); self.p.stdin.flush(); self.p.wait(5)
        except Exception:
            self.p.kill()


def narrator_running():
    return 'narrator.exe' in subprocess.run(['tasklist', '/FI', 'IMAGENAME eq Narrator.exe', '/NH'], capture_output=True, text=True).stdout.lower()


def screen_reader_flag():
    v = ctypes.c_int(0); ctypes.windll.user32.SystemParametersInfoW(0x0046, 0, ctypes.byref(v), 0)   # SPI_GETSCREENREADER
    return bool(v.value)


def wait_focus(uia, ok, timeout=4.0):
    end = time.time() + timeout; f = {}
    while time.time() < end:
        f = uia.focus()
        if ok(f):
            return f
        time.sleep(0.25)
    return f


def walk(R, uia, label):
    """Steps 1 to 6, once. `label` prefixes the steps (« sans Narrateur » / « avec le Narrateur »)."""
    said = []   # what a screen reader is given at each step: written in the report
    def note(what, f):
        said.append({'step': what, 'name': f.get('name'), 'type': f.get('type'), 'localized': f.get('localized'), 'ours': f.get('ours'), 'path': f.get('path')})

    # 1. the band
    band = uia.ids(['AnnotationLayoutComment', 'AnnotationAskAgent'])
    R.step(f'{label} · 1 the band\'s two layout buttons are named buttons for UI Automation',
           len(band) == 2 and all(b.get('name') and b.get('type') == 'Button' and b.get('enabled') for b in band.values()), band)

    # 2. the bubble takes the keyboard on its input
    F.front(); p = F.element_point(TITLE); m = F.log_mark(); F.click_at(*p)
    if not R.step(f'{label} · 2 a real click on the title opens the bubble', F.wait_bubble_shown(5.0) is not None and F.wait_log(r'CHAT bubble opened on', m, 5)):
        return said
    f = wait_focus(uia, lambda x: x.get('type') == 'Edit' and x.get('ours'))
    note('bubble opened', f)
    R.step(f'{label} · 2 the keyboard focus is the bubble\'s input, named, in the browser', f.get('type') == 'Edit' and bool(f.get('name')) and f.get('ours') is True, f)

    # 3. the bubble as a named area of the browser's tree
    area = uia.find('Commentaire sur')
    R.step(f'{label} · 3 the bubble is a named area in the tree of one of the browser\'s windows', len(area) >= 1, area[:3])

    # 4. Tab, Maj+Tab
    stops = []
    for _ in range(4):   # after the input: Joindre, the mode, the model, Envoyer (the page's own order, tests/chat-panel/narrator.py)
        F.tap(VK_TAB); time.sleep(0.35)
        f = uia.focus(); stops.append(f); note('Tab', f)
    R.step(f'{label} · 4 every Tab stop is a named control of the browser',
           all(s.get('name') and s.get('ours') and s.get('type') in SPOKEN for s in stops), [(s.get('name'), s.get('type'), s.get('ours')) for s in stops])
    R.step(f'{label} · 4 Tab moves through several controls (no trap on one)', len({(s.get('name'), s.get('type')) for s in stops}) >= 3, [(s.get('name'), s.get('type')) for s in stops])
    F.tap(VK_TAB, shift=True); time.sleep(0.35)
    back = uia.focus(); note('Maj+Tab', back)
    R.step(f'{label} · 4 Maj+Tab comes back to the stop before', len(stops) >= 2 and (back.get('name'), back.get('type')) == (stops[-2].get('name'), stops[-2].get('type')), {'back': (back.get('name'), back.get('type')), 'stops': [(s.get('name'), s.get('type')) for s in stops]})

    # where Tab goes past the bubble's last control: never lost outside the browser (observed, written in the report)
    F.tap(VK_TAB); time.sleep(0.2); F.tap(VK_TAB); time.sleep(0.5)
    past = uia.focus(); note('Tab past the last control', past)
    R.step(f'{label} · 4 past the bubble\'s last control, the focus stays in the browser', past.get('ours') is True, past)

    # 5. a permission
    m = F.log_mark(); F.type_and_send('vrai-autorisation jetonnarrateur', 'bubble')
    if not R.step(f'{label} · 5 the fake agent asks a permission', F.wait_log(r'CHAT permission asked', m, 25)):
        return said
    time.sleep(1.0)
    f0 = uia.focus(); note('permission asked', f0)
    question = uia.find('veut modifier')
    R.step(f'{label} · 5 the question is in the tree', len(question) >= 1, question[:4])
    # what the page puts in its assertive region (« …. Autoriser avec Entrée. », assets/chat-panel/panel.js shout()) reaches the tree
    spoken = [q for q in question if 'Autoriser avec Entr' in (q.get('name') or '')]
    R.step(f'{label} · 5 the announcement of the question (the page\'s « said at once » region) is in the tree', len(spoken) >= 1, [(q.get('name'), q.get('type')) for q in question])
    # its urgency (LiveSetting = assertive): read when this UI Automation client can read the property at all. The managed
    # client of Windows PowerShell answers « unreadable » (-1) for every element of the browser (first real-window pass,
    # 24 Nov 2026): then the urgency is the one proven on the accessibility tree by tests/chat-panel/narrator.py, and it is said.
    readable = any((q.get('live') or -1) >= 0 or (q.get('liveUp') or -1) >= 0 for q in question)
    if readable:
        R.step(f'{label} · 5 the announcement is in an assertive live region (said at once)', any(q.get('liveUp') == 2 for q in spoken), [(q.get('name'), q.get('live'), q.get('liveUp')) for q in question])
    else:
        R.data['measures'][label + ' · live setting'] = 'not readable by this UI Automation client (proven on the accessibility tree by narrator-page)'
        print('NOTE the live setting is not readable by this UI Automation client: urgency proven by tests/chat-panel/narrator.py', flush=True)
    for name in ('Refuser', 'Autoriser'):
        b = [x for x in uia.find(name) if x.get('type') == 'Button' and x.get('name') == name]
        R.step(f'{label} · 5 « {name} » is a named button, enabled, on screen', len(b) >= 1 and b[0].get('enabled') and not b[0].get('offscreen'), b[:2])
    R.capture(('avec' if 'avec' in label else 'sans') + '-autorisation')
    reached = []
    for _ in range(10):
        F.tap(VK_TAB); time.sleep(0.35)
        f = uia.focus(); reached.append(f.get('name')); note('Tab (card)', f)
        if f.get('name') == 'Autoriser':
            break
    if R.step(f'{label} · 5 from where the focus was, Tab reaches « Autoriser »', reached and reached[-1] == 'Autoriser', {'focusWhenAsked': (f0.get('name'), f0.get('type')), 'tab': reached}):
        time.sleep(0.4); F.tap(VK_RETURN)
    else:
        F.answer_permission('Autoriser', 'bubble', m)
    R.step(f'{label} · 5 Entrée on « Autoriser » answers', F.wait_log(r'CHAT permission answered', m, 8))
    R.step(f'{label} · 5 the turn ends', F.wait_log(r'CHAT turn t\d+ ended', m, 30)); time.sleep(0.8)

    # 6. Échap
    F.focus_composer('bubble'); time.sleep(0.3)
    F.tap(VK_ESCAPE)
    closed = C.wait_for(lambda: not F.bubble_shown()[0], 4, 0.1)
    R.step(f'{label} · 6 Échap closes the bubble', bool(closed))
    f = wait_focus(uia, lambda x: x.get('ours') and not any('Commentaire sur' in p for p in (x.get('path') or [])), 3.0)
    note('bubble closed', f)
    R.step(f'{label} · 6 the keyboard focus is back in the browser, out of the bubble', f.get('ours') is True and not any('Commentaire sur' in p for p in (f.get('path') or [])), f)
    return said


def run(R, label, narrator):
    before = C.fingerprints(); uia = None; started_narrator = False; said = []
    try:
        F.launch(); F.mode_on('comment')
        if narrator:
            if narrator_running():
                R.data['measures']['narrator'] = 'already running: left as it is'
            else:
                os.startfile('Narrator.exe')   # a UI-access program: started through the shell, as the user would
                started_narrator = bool(C.wait_for(narrator_running, 15, 0.5))
            R.step('the real Narrator is running', narrator_running())
            time.sleep(5.0)
            R.data['measures']['screenReaderFlag'] = screen_reader_flag()
            F.front(); time.sleep(0.5)
        uia = Uia()
        said = walk(R, uia, label)
        R.data['measures'][label + ' · slowest UI Automation answer (s)'] = round(uia.slowest, 2)
        R.step(f'{label} · the browser answers UI Automation without hanging (every answer under 30 s)', uia.slowest < 30, uia.slowest)
        if narrator:
            R.step('the Narrator is still running at the end (it did not crash on the browser)', narrator_running())
    except BaseException:
        traceback.print_exc()
        R.step(f'{label} · run without exception', False, traceback.format_exc()[-800:])
    finally:
        if uia:
            uia.close()
        if started_narrator:
            # Windows' own shortcut, Win+Ctrl+Entrée: the Narrator is a UI-access program, taskkill is refused (« Access is
            # denied », first real run of 24 Nov 2026 — it was left running and had to be stopped by hand with this shortcut)
            kb = ctypes.windll.user32.keybd_event
            for vk in (0x5B, 0x11, 0x0D):
                kb(vk, 0, 0, 0); time.sleep(0.05)
            for vk in (0x0D, 0x11, 0x5B):
                kb(vk, 0, 2, 0); time.sleep(0.05)
            C.wait_for(lambda: not narrator_running(), 10, 0.5)
            if narrator_running():
                subprocess.run(['taskkill', '/IM', 'Narrator.exe', '/F'], capture_output=True); time.sleep(1.0)
            R.step('the Narrator started by this run is stopped', not narrator_running())
        R.data.setdefault('given', {})[label] = said
        F.finish(R, before)


def main():
    for s in (sys.stdout, sys.stderr):
        try:
            s.reconfigure(encoding='utf-8')
        except Exception:
            pass
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--with-narrator', action='store_true')
    a = ap.parse_args()
    R = F.Report('../narrator-window')
    run(R, 'sans Narrateur', False)
    if a.with_narrator:
        run(R, 'avec le Narrateur', True)
    failed = R.failed
    print(f"\nnarrator (window): {len(R.data['steps']) - len(failed)}/{len(R.data['steps'])} steps passed" + (' — FAILED: ' + ' · '.join(failed) if failed else ''), flush=True)
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
