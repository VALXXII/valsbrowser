#!/usr/bin/env python3
"""Cas 15 in the real browser, through the REAL annotation bridge — real window, fake agent, about 4 minutes:

    python tests/chat/chat_qa_pont.py   # -> build/chat-qa/pont/report.json + captures (100 % and 200 %)

  1  Four elements of the sandbox page sent with a message the fake agent only answers (« reply »): nothing changed, so
     the elements go back to waiting and the answer has NO chip of annotations (Designer, cas-15-valeurs §7.1).
  2  « pont-annotations »: the fake agent starts the browser's own bridge (the MCP server the chat hands to the session)
     and, as Claude's adapter announces a call (arguments {} first, the whole ones in a later update), lists the open
     annotations, reads the first, claims each, resolves « resolved » / « needs_info » (« Quel bouton ? ») /
     « dismissed » (« Hors de ce projet ! »), gives the last back (« Introuvable dans le code. ») and then resolves it
     again with its old token: the bridge's error, reported « completed », must count for nothing.
     The chip: « 1 annotation terminée · 3 non traitées »; its list: the done one, then « non traitée · introuvable dans
     le code », « à préciser · quel bouton ? », « écartée · hors de ce projet ! ».
  3  A row clicked: its element is framed on the page (the page's pixels around it change for a moment).
  4  The conversation reopened after a restart (this session never saw its annotations): the same chip, and a row
     clicked still frames its element (its selector read from the annotation store).

Same guards as tests/chat/chat_qa.py: own copy of the build (build/chat-qa-app, its own profile), the fake agent only
(the agent guard checks the environment before anything starts and watches the run), real agent configurations
fingerprinted. Nothing left running.
"""
from __future__ import annotations
import base64
import json
import os
import pathlib
import sys
import time
import traceback

import chat_qa as C
from chat_qa import Q

OUT = C.QA / 'pont'
report = {'steps': [], 'measures': {}, 'captures': []}
pids = []
ELEMENTS = ['.btn-primary', '.hint', '.brand', '#cart']
CHIP = "document.querySelector('.cb-chip[data-cb=ann]')"


def step(name, ok, detail=''):
    report['steps'].append({'step': name, 'ok': bool(ok), 'detail': str(detail)[:600]})
    print(('PASS ' if ok else 'FAIL ') + name + (' — ' + str(detail)[:300] if detail else ''), flush=True)
    return bool(ok)


def mark():
    return len(C.log_text())


def logged(pattern, after=0, timeout=15.0):
    return C.wait_log(pattern, timeout, after)


def fake_log():
    try:
        return (C.WORK / 'fake-agent.log').read_text(encoding='utf-8', errors='replace')
    except OSError:
        return ''


def capture(name):
    try:
        report['captures'].append(str(C.grab(f'pont/{name}').relative_to(C.QA)))
    except Exception as e:
        print('capture failed', name, e)


def capture_200(name):
    """The panel drawn at 200 % (device scale 2 through the panel's own DevTools), then back to 100 %. The server's single
    screen is 100 %: the native window stays as it is, the panel's content is what a 200 % screen shows."""
    ws = C.ws_for(C.PANEL)
    size = C.panel('[innerWidth, innerHeight]') or [400, 800]
    try:
        ws.call('Emulation.setDeviceMetricsOverride', {'width': size[0], 'height': size[1], 'deviceScaleFactor': 2, 'mobile': False})
        time.sleep(0.6)
        data = ws.call('Page.captureScreenshot', {'format': 'png'}).get('data', '')
        path = OUT / f'{name}-200.png'
        path.write_bytes(base64.b64decode(data))
        report['captures'].append(str(path.relative_to(C.QA)))
    except Exception as e:
        print('capture 200 % failed', name, e)
    finally:
        try:
            ws.call('Emulation.clearDeviceMetricsOverride', {})
        except Exception:
            pass
        time.sleep(0.4)


def chip():
    return C.panel(f"(function(){{var b={CHIP};return b?{{label:b.getAttribute('aria-label'),text:b.innerText.replace(/\\s+/g,' ').trim()}}:null}})()")


def ann_rows():
    return C.panel("""(function(){var l=document.querySelector('.cb-list');if(!l)return null;
      return Array.from(l.querySelectorAll('.cb-ann')).map(function(b){var n=b.querySelector('.cb-fn'),w=b.querySelector('.cb-annwhy');
        return {note:n?n.textContent:'',why:w?w.textContent:null,left:b.classList.contains('cb-annleft')}})})()""")


def open_chip():
    C.panel(f"(function(){{var b={CHIP};if(b)b.click();return !!b}})()")
    time.sleep(0.5)


def send(text):
    C.panel("document.getElementById('composer-input').focus()"); C.type_panel(text); time.sleep(0.2)
    m = mark(); C.enter_panel()
    started = logged(r'turn t\d+ started', m, 20) is not None
    ended = logged(r'turn t\d+ ended: \w+', m, 90) is not None
    time.sleep(1.2)
    return started and ended, m


def framed_after_click(row_index, sel):
    """Click a row of the chip's list; True when the page around its element changed (the peek's frame)."""
    try:
        from PIL import ImageChops
    except ImportError:
        return None, 'PIL missing'
    C.panel("document.activeElement && document.activeElement.blur && document.activeElement.blur()")
    time.sleep(0.4)
    before = C.grab('pont/_avant')
    m = mark()
    C.panel(f"(function(){{var b=document.querySelectorAll('.cb-list .cb-ann')[{row_index}];if(b)b.click();return !!b}})()")
    time.sleep(0.7)
    after = C.grab('pont/_apres')
    from PIL import Image
    a, b = Image.open(before).convert('RGB'), Image.open(after).convert('RGB')
    if a.size != b.size:
        return None, f'sizes {a.size} {b.size}'
    diff = ImageChops.difference(a, b).getbbox()
    seg = C.log_text()[m:]
    for p in (before, after):
        try:
            p.unlink()
        except OSError:
            pass
    return diff, seg[-300:]


def turn_one():
    m = mark(); C.shortcut('A'); logged(r'ANNOTATE mode on', m, 8); time.sleep(1.5)
    if C.invoke('AnnotationConnectLater') or C.invoke('AnnotationConnectClose'):
        time.sleep(0.6)
    for sel in ELEMENTS:
        try:
            C.click_page(sel)
        except RuntimeError as e:
            step(f'1 · element {sel} on the page', False, e)
        time.sleep(0.9)
    n = C.panel("document.querySelectorAll('.cin .chip').length") or 0
    step('1 · four elements in the composer', n == 4, f'{n} chip(s)')
    ok, m1 = send('reply Regardez ces quatre éléments, répondez seulement.')
    step('1 · the answer only (« reply ») ends', ok, C.log_text()[m1:][-300:])
    report['measures']['turn1'] = {'log': C.log_text()[m1:][-1500:]}
    step('1 · §7.1: an answer only — no chip of annotations under it', chip() is None, chip())
    capture('1-reponse-seule')


def turn_two():
    ok, m = send('pont-annotations')
    said = fake_log()
    step('2 · « pont-annotations » ends', ok, C.log_text()[m:][-300:])
    step('2 · the fake agent ran the REAL bridge: 3 resolved and 1 given back of 4', 'pont: 4 / 4' in said, [l for l in said.splitlines() if l.startswith('pont')][-12:])
    step('2 · …and its last resolve, with an old token, was the bridge\'s error (reported « completed »)',
         any(l.startswith('pont browser_annotation_resolve error') for l in said.splitlines()), [l for l in said.splitlines() if 'resolve' in l][-4:])
    c = chip()
    report['measures']['chip'] = c
    step('2 · the chip « 1 annotation terminée · 3 non traitées » (the error counted for nothing)', c and c['label'] == '1 annotation terminée · 3 non traitées', c)
    capture('2-pastille')
    open_chip()
    rows = ann_rows()
    report['measures']['rows'] = rows
    whys = [r['why'] for r in rows or []]
    step('2 · its list: the done one, then « non traitée · introuvable dans le code », « à préciser · quel bouton ? », « écartée · hors de ce projet ! »',
         whys == [None, 'non traitée · introuvable dans le code', 'à préciser · quel bouton ?', 'écartée · hors de ce projet !'], rows)
    capture('2-liste')
    capture_200('2-liste')
    diff, seg = framed_after_click(1, ELEMENTS[0])
    report['measures']['click'] = {'diff': diff, 'log': seg}
    step('3 · a row clicked: the page around its element changes (framed a moment)', diff is not None, [diff, seg])
    time.sleep(2.0)
    capture('3-apres-clic')


def reopened():
    m = mark(); C.shortcut('A'); logged(r'ANNOTATE mode on', m, 8); time.sleep(1.5)
    if C.invoke('AnnotationConnectLater') or C.invoke('AnnotationConnectClose'):
        time.sleep(0.6)
    # the history as a person opens it (its button), then the conversation by its first message (as chat_qa_run does)
    C.click_panel(selector='button[aria-label="Historique"]'); time.sleep(0.9)
    m = mark()
    C.click_panel(text='Regardez ces quatre')
    opened = logged(r'CHAT conversation reopened: c_\w+ \((\d+) items\)', m, 8)
    C.wait_for(lambda: chip(), 5)
    step('4 · the conversation reopened after a restart', opened is not None and chip() is not None, [opened is not None, chip()])
    c = chip()
    step('4 · …the same chip', c and c['label'] == '1 annotation terminée · 3 non traitées', c)
    open_chip()
    capture('4-rouverte')
    capture_200('4-rouverte')
    diff, seg = framed_after_click(1, ELEMENTS[0])
    report['measures']['reopenedClick'] = {'diff': diff, 'log': seg}
    step('4 · …a row clicked still frames its element (read from the annotation store)', diff is not None and 'no selector known' not in seg and 'not in the store' not in seg, [diff, seg])


def run_main():
    before = C.fingerprints(); report['fingerprintsBefore'] = before
    OUT.mkdir(parents=True, exist_ok=True)
    env = C.browser_env()   # the agent guard first: the fake agent and the test profile, or nothing starts
    fake = env.get('BROWSER_CHAT_FAKE_AGENT', '')
    proof = {'fakeAgent': fake, 'profile': str(C.APP), 'profileInBuild': C.APP.resolve().is_relative_to(C.ROOT / 'build'), 'test': env.get('BROWSER_ANNOTATIONS_TEST')}
    report['launchProof'] = proof
    if not step('0 · before launch: the fake agent of this build and a temporary profile under build/', 'fake-acp-agent.exe' in fake and proof['profileInBuild'] and proof['test'] == '1', proof):
        return 1
    failed = False
    try:
        first = C.launch(); pids.append(first.pid)
        turn_one()
        turn_two()
    except Exception:
        failed = True
        step('the first window ran to its end', False, traceback.format_exc()[-500:])
    finally:
        C.quit_all(); time.sleep(1.5)
    try:
        report['launchProof2'] = {'fakeAgent': C.browser_env().get('BROWSER_CHAT_FAKE_AGENT', ''), 'profile': str(C.APP)}
        again = C.launch(fresh=False, reset_site=False); pids.append(again.pid)
        reopened()
    except Exception:
        failed = True
        step('the reopened window ran to its end', False, traceback.format_exc()[-500:])
    finally:
        try:
            C.quit_all()
        except Exception as e:
            step('the agent guard saw nothing but the fake agent', False, e)
    step('real Claude / Codex configuration files unchanged', before == C.fingerprints())
    left = [pid for pid in pids if C.pid_alive(pid)]
    step('nothing of the test copy left running', not left, left)
    ok = all(s['ok'] for s in report['steps'])
    report['ok'] = ok
    (OUT / 'report.json').write_text(json.dumps(report, ensure_ascii=False, indent=1, default=str), encoding='utf-8')
    C.tidy(not ok or failed)
    print(f"\n{sum(1 for s in report['steps'] if s['ok'])} / {len(report['steps'])} steps — " + ('OK' if ok else 'FAILED'))
    return 0 if ok else 1


if __name__ == '__main__':
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding='utf-8')
        except Exception:
            pass
    sys.exit(run_main())
