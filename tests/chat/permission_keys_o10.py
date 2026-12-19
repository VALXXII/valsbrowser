#!/usr/bin/env python3
"""O10 — the permission card answered from the keyboard in the REAL browser, bubble and panel, after the security change
of 0.3.690 (SEC-23): the card never focused on « Autoriser », no key allows in its first 600 ms, a held key never allows
(design/annotation-plan-2026-11-24.md §3.2, row O10). The page alone is tests/chat-panel/permission_keys_o10.py; this one
proves what only the browser can: the keyboard really reaches the card when it appears (the host's focus chain: main
window -> chat WebView -> card), and what Échap does once the card's window is gone.

    python tests/chat/permission_keys_o10.py [--journey bulle|panneau[,…]] [--real-window]
    CHAT_QA_BUILD=<folder under build/>   the build to copy (default lot2-app)
    -> build/chat-qa/o10/report[-<journey>].json

No window on the user's screen (tests/chat/lot2_desktop.py). Keys are window messages posted to the window that HOLDS the
keyboard on the browser's desktop at that moment (WM_KEYDOWN / WM_KEYUP; an auto-repeat carries « the key was already
down ») — never sent to the page directly: if the card did not have the keyboard, the key would not reach it. The page's
own clock proves each « too early » key early. The fake agent asks one permission per message that says « permission ».

  bulle    the card takes the keyboard; Entrée at once and Entrée held answer nothing; Tab walks the card; Entrée on
           « Autoriser » after 600 ms allows (the agent got « allow »); then the keyboard is back in the input. « Refuser »
           from the keyboard. Échap closes the bubble only: the request waits, the mode stays on, the agent is not stopped;
           the bubble opened again shows the card, armed again. A held Échap does no more than one Échap.
  panneau  the same in the panel, with its two differences. (1) The user has just written in the input: by SEC-23 the card
           is then NOT given the keyboard (no key meant for a message may answer it) — Entrée answers nothing, Tab enters
           the card at its first control, and « Autoriser » is reached in 5 Tab. (2) Échap refuses. Two cards in a row (a
           second message waiting): the Entrée that allows the first, pressed again as the second card comes, answers
           nothing. A held Échap refuses the card it was pressed on and nothing else: the agent's next request is not
           refused unseen, its turn is not stopped, the panel stays open, the mode stays on.
"""
from __future__ import annotations
import json
import pathlib
import re
import sys
import time
import traceback

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import lot2_desktop as D   # noqa: E402
from lot2_desktop import C, V   # noqa: E402

REAL = '--real-window' in sys.argv
ONLY = (sys.argv[sys.argv.index('--journey') + 1].split(',') if '--journey' in sys.argv else None)
B = D.Browser('o10', page_port=5208, cdp_port=9382, real_window=REAL)
R = D.Report(B.out)
EL = 'h1.hero-title'
VK_RETURN, VK_TAB, VK_ESCAPE, VK_SPACE, VK_A = 0x0D, 0x09, 0x1B, 0x20, 0x41
ARM = 600   # assets/chat-panel/panel.js, PERM_ARM_MS

# every keydown the chat page really gets: which key, auto-repeat or not, when (the page's clock), on what, trusted or not
WATCH = ("window.__keys=[];if(!window.__kw){window.__kw=1;window.addEventListener('keydown',function(e){window.__keys.push({k:e.key,r:e.repeat,"
         "t:Math.round(performance.now()),on:String(e.target.className||e.target.tagName).slice(0,40),trusted:e.isTrusted})},true)}1")
CARD = ("(function(){var c=document.querySelector('.bperm,.perm');if(!c)return null;var a=document.activeElement;"
        "function nm(n){return n?(n.getAttribute('aria-label')||n.getAttribute('placeholder')||(n===c?'[carte]':'')||n.textContent||n.className||n.tagName).replace(/\\s+/g,' ').trim().slice(0,60):''}"
        "return {shownAt:Math.round(c.__shownAt),now:Math.round(performance.now()),active:nm(a),onCard:a===c,onAllow:a===c.querySelector('.btn.primary'),inCard:c.contains(a),"
        "focus:document.hasFocus(),title:(document.getElementById('perm-t')||{}).textContent||'',keys:window.__keys||[]}})()")


def card():
    try:
        return C.panel(CARD)
    except Exception:
        return None


def fake_log():
    try:
        return (B.work / 'fake-agent.log').read_text(encoding='utf-8', errors='replace')
    except OSError:
        return ''


def outcomes():
    return re.findall(r'permission-outcome (\S+) ?(\S*)', fake_log())


def answered(since):
    return re.findall(r'permission answered: (\S+)', D.log_since(since))


def key(vk, repeat=False, down=True, up=True, pause=0.06):
    cls = B.key_to_focus(vk, repeat=repeat, down=down, up=up)
    if pause:
        time.sleep(pause)
    return cls


def hold(vk, repeats, every=0.033, first=True, release=True):
    if first:
        key(vk, up=False, pause=every)
    for _ in range(repeats):
        key(vk, repeat=True, up=False, pause=every)
    if release:
        key(vk, down=False)


def ask(text='permission svp'):
    """A message that makes the agent ask a permission; returns (log mark, the card as first seen)."""
    # « Envoyer » does nothing before the chat has its folder and its agent session (panel.js canSend, as the C1 harness
    # learnt on 14 Dec): on a busy machine that comes seconds after the bubble — wait for it, once per launch
    C.wait_for(lambda: 'CHAT session start: ready' in D.log_since(0), timeout=30, every=0.3)
    C.panel(WATCH)
    m = D.mark(); V.focus_composer(); C.type_panel(text); time.sleep(0.15); C.enter_panel()
    c = C.wait_for(card, timeout=25, every=0.03)
    return m, c


def wait_armed(c):
    """Sleeps until the card shown is past its 600 ms (by the page's clock)."""
    now = card()
    if now and now['now'] < now['shownAt'] + ARM + 80:
        time.sleep((now['shownAt'] + ARM + 80 - now['now']) / 1000.0)


TABS = []   # what each Tab of the last tab_to() landed on


def tab_to(label, limit=8):
    """Tab until the keyboard is on that control of the card (« Autoriser » = the button itself, not the « toujours autoriser » switch)."""
    def there(c):
        return bool(c and c['inCard'] and (c['onAllow'] if label == 'Autoriser' else label.lower() in c['active'].lower()))
    TABS.clear()
    for _ in range(limit):
        if there(card()):
            return True
        key(VK_TAB, pause=0.12); c = card(); TABS.append(c['active'] if c else '?')
    return there(card())


def turn_over(m, timeout=20):
    ok = C.wait_log(r'turn \S+ ended', timeout, m); time.sleep(0.8); return bool(ok)


def common(j, panel):
    """What the bubble and the panel share: focus, the 600 ms, a held key, Tab, « Autoriser », « Refuser »."""
    n0 = len(outcomes())
    m, c = ask()
    R.step(f'{j} · the agent\'s request shows its card', c, D.log_since(m)[-300:])
    if not c:
        return False
    time.sleep(0.12); c = card()   # the card's own focus is asked in a frame
    hwnd, cls = B.focus_window()
    R.measures[f'{j}-focus-window'] = cls
    if panel:   # SEC-23: the user was in the input (they just sent their message) — the card is not given the keyboard
        R.step(f'{j} · the keyboard stays in the chat page; the card that follows the user\'s own message is not given it (SEC-23), « Autoriser » never',
               c['focus'] and not c['inCard'] and not c['onAllow'], {k: c[k] for k in ('focus', 'active', 'onCard', 'onAllow')} | {'window': cls})
    else:
        R.step(f'{j} · the keyboard is in the chat (its page has the focus), on the card itself — never on « Autoriser »', c['focus'] and c['onCard'] and not c['onAllow'], {k: c[k] for k in ('focus', 'active', 'onCard', 'onAllow')} | {'window': cls})
    # Entrée at once: a real key message to the window that holds the keyboard. It stays DOWN: the held key below prolongs
    # this same press (a fresh press after the 600 ms allows, rightly — SEC-23; design/annotation-check-published-2026-12-14.md §3.2)
    key(VK_RETURN, up=False); c = card()
    got = [k for k in (c or {}).get('keys', []) if k['k'] == 'Enter' and k['t'] >= c['shownAt']]   # (the Entrée before it sent the message)
    R.step(f'{j} · Entrée pressed as the card appears reaches the chat page (trusted key, not a repeat' + ('' if panel else ', on the card') + ') inside the card\'s first 600 ms',
           c and got and got[0]['trusted'] and not got[0]['r'] and got[0]['t'] < c['shownAt'] + ARM and (panel or 'perm' in got[0]['on']), {'shownAt': c and c['shownAt'], 'keys': got[:3]})
    R.step(f'{j} · …and answers nothing', c and not answered(m) and len(outcomes()) == n0, answered(m))
    # Entrée held from now until well after the 600 ms
    hold(VK_RETURN, repeats=30, release=False, first=False); c = card()
    reps = [k for k in (c or {}).get('keys', []) if k['k'] == 'Enter' and k['r']]
    R.step(f'{j} · Entrée held down: the page sees auto-repeats past the 600 ms', c and len(reps) >= 15 and reps[-1]['t'] > c['shownAt'] + ARM + 100, {'repeats': len(reps), 'last': reps[-1:] if reps else None, 'shownAt': c and c['shownAt']})
    R.step(f'{j} · …and a held key never allows', c and not answered(m) and len(outcomes()) == n0, answered(m))
    key(VK_RETURN, down=False)
    hold(VK_SPACE, repeats=6)
    R.step(f'{j} · Espace, pressed or held on the card, answers nothing', card() and not answered(m), answered(m))
    # Tab walks the card
    seq = []
    for _ in range(5):
        key(VK_TAB, pause=0.14); c = card(); seq.append(c['active'] if c else '?')
    want = ['modifier', "Dire à l'agent quoi faire à la place", 'oujours autoriser', 'Refuser', 'Autoriser'] if not panel else ['Aperçu du changement', "Dire à l'agent quoi faire à la place", 'oujours autoriser', 'Refuser', 'Autoriser']
    R.step(f'{j} · Tab walks the card in order: detail, « à la place », the switch, Refuser, Autoriser', len(seq) == 5 and all(want[i].lower() in seq[i].lower() for i in range(5)), seq)
    R.step(f'{j} · walking the card answers nothing', not answered(m), answered(m))
    # Entrée on « Autoriser », armed
    wait_armed(card()); key(VK_RETURN); time.sleep(0.5)
    R.step(f'{j} · Entrée on « Autoriser » after 600 ms allows — once', answered(m) == ['allow'] and outcomes()[n0:] == [('selected', 'allow')], {'host': answered(m), 'agent': outcomes()[n0:]})
    R.step(f'{j} · the turn goes on to its end', turn_over(m))
    # the keyboard is back where the user writes
    C.panel(WATCH); key(VK_A, pause=0.25)
    typed = C.panel("(function(){var t=document.querySelector('[contenteditable=true]');return t?t.innerText:''})()") or ''
    R.step(f'{j} · after the answer the keyboard is back in the input (a letter typed lands in it)', 'a' in typed.lower(), {'input': typed, 'focus window': B.focus_window()[1], 'keys': C.panel('window.__keys')})
    C.panel("(function(){var t=document.querySelector('[contenteditable=true]');if(t){t.focus();document.execCommand('selectAll');document.execCommand('delete')}return 1})()")
    # « Refuser » from the keyboard
    n1 = len(outcomes()); m, c = ask()
    ok = bool(c) and tab_to('Refuser')
    key(VK_RETURN); time.sleep(0.5)
    R.step(f'{j} · Tab to « Refuser », Entrée: refused at once (the agent got « reject »)', ok and answered(m) == ['reject'] and outcomes()[n1:] == [('selected', 'reject')], {'host': answered(m), 'agent': outcomes()[n1:]})
    R.step(f'{j} · the turn ends', turn_over(m))
    return True


# ---------------------------------------------------------------- bubble
def bulle():
    j = 'bulle'
    R.step(f'{j} · « Mode Commentaire » from the band', B.layout(D.BANNER_COMMENT))
    m = D.mark(); C.click_page(EL)
    R.step(f'{j} · a click opens the bubble', C.wait_log(r'CHAT bubble opened on', 5, m) and B.bubble_region()); time.sleep(2.5)
    if not common(j, panel=False):
        return
    # Échap: closes the bubble only
    n0 = len(outcomes()); m, c = ask()
    R.step(f'{j} · a new request shows its card', c)
    key(VK_ESCAPE); time.sleep(1.0)
    since = D.log_since(m)
    R.step(f'{j} · Échap closes the bubble', 'bubble closed' in since and not B.bubble_region(), [l for l in since.splitlines() if 'bubble' in l][-3:])
    R.step(f'{j} · …answers nothing: the request waits, the agent is not stopped', not answered(m) and len(outcomes()) == n0 and not re.search(r'turn \S+ ended', since), {'host': answered(m), 'agent': outcomes()[n0:]})
    R.step(f'{j} · …and the Annotation mode is still on', 'ANNOTATE mode off' not in since and B.window('BrowserAnnotationLayer', 'Mode Annotation'), [l for l in since.splitlines() if 'ANNOTATE' in l][-3:])
    # a held Échap after that: the keys go to whatever holds the keyboard now
    m2 = D.mark(); hold(VK_ESCAPE, repeats=12); time.sleep(0.8)
    since2 = D.log_since(m2)
    R.measures[f'{j}-held-escape-log'] = [l for l in since2.splitlines() if 'CHAT' in l or 'ANNOTATE' in l][-8:]
    R.step(f'{j} · Échap held down after the bubble closed still answers nothing and stops nothing', not answered(m) and len(outcomes()) == n0 and not re.search(r'turn \S+ ended', D.log_since(m)), R.measures[f'{j}-held-escape-log'])
    mode_on = 'ANNOTATE mode off' not in since2 and bool(B.window('BrowserAnnotationLayer', 'Mode Annotation'))
    R.measures[f'{j}-mode-after-held-escape'] = 'on' if mode_on else 'off'
    if not mode_on:   # Échap on the page leaves the mode (the product's rule): said, and the mode is turned on again to go on
        R.step(f'{j} · the mode comes back on (Échap on the page had left it)', B.mode_on()); time.sleep(1.2)
    # the bubble opened again: the card is back (R9), armed again
    m3 = D.mark(); C.click_page(EL); C.wait_log(r'CHAT bubble opened on', 5, m3)
    c = C.wait_for(card, timeout=10, every=0.03)
    R.step(f'{j} · the bubble opened again on its element shows the waiting request (R9)', c, D.log_since(m3)[-300:])
    if c:
        C.panel(WATCH); time.sleep(0.12); key(VK_RETURN); c2 = card()
        got = [k for k in (c2 or {}).get('keys', []) if k['k'] == 'Enter' and k['t'] >= c2['shownAt']]
        R.step(f'{j} · that card is armed again: Entrée at once answers nothing', c2 and got and got[0]['t'] < c2['shownAt'] + ARM and not answered(m), {'shownAt': c2 and c2['shownAt'], 'keys': got[:2], 'active': c2 and c2['active']})
        wait_armed(c2); C.panel("(function(){var k=document.querySelector('.bperm');if(k)k.focus();return 1})()"); key(VK_RETURN); time.sleep(0.5)
        R.step(f'{j} · Entrée after 600 ms allows it', answered(m) == ['allow'] and outcomes()[n0:] == [('selected', 'allow')], {'host': answered(m), 'agent': outcomes()[n0:]})
        R.step(f'{j} · the turn ends', turn_over(m))
    key(VK_ESCAPE); time.sleep(0.8)


# ---------------------------------------------------------------- panel
def panneau():
    j = 'panneau'
    # lot R: in « Chat à droite » the panel opens with the mode, without taking the keyboard — the band's button only if closed
    if not C.wait_for(C.panel_exists, timeout=6):
        m = D.mark(); B.banner(D.BANNER_CHAT); C.wait_log(r'CHAT panel opened on', 8, m)
    R.step(f'{j} · the panel is open (« Chat à droite »)', C.wait_for(C.panel_exists, timeout=8)); time.sleep(2.0)
    # the user gives it the keyboard: Ctrl+Maj+D on the open panel puts the caret in its input (plan §14)
    B.command('ChatCommand'); ok = C.wait_for(lambda: C.panel("document.hasFocus()"), timeout=4, every=0.2)
    R.step(f'{j} · Ctrl+Maj+D gives the keyboard to the panel (the caret in its input)', ok, B.focus_window()[1])
    if not common(j, panel=True):
        return
    # Échap refuses
    n0 = len(outcomes()); m, c = ask()
    R.step(f'{j} · a new request shows its card', c)
    key(VK_ESCAPE); time.sleep(0.5)
    R.step(f'{j} · Échap refuses the card (the agent got « reject »)', answered(m) == ['reject'] and outcomes()[n0:] == [('selected', 'reject')], {'host': answered(m), 'agent': outcomes()[n0:]})
    R.step(f'{j} · the turn ends, the panel is still open', turn_over(m) and C.panel_exists() and 'panel closed' not in D.log_since(m))
    # two cards in a row: a second message waits behind the first
    n0 = len(outcomes()); C.panel(WATCH); m = D.mark()
    C.panel("(function(){var w=window.chrome.webview;w.postMessage({v:1,type:'send',text:'permission un',elements:[],attachments:[]});w.postMessage({v:1,type:'send',text:'permission deux',elements:[],attachments:[]});return 1})()")
    c1 = C.wait_for(card, timeout=25, every=0.03)
    R.step(f'{j} · two messages, the second waiting: the first request shows its card', c1 and len(re.findall(r'turn \S+ started', D.log_since(m))) == 1, D.log_since(m)[-300:])
    if c1:
        wait_armed(c1); C.panel("(function(){var k=document.querySelector('.perm');if(k)k.focus();return 1})()")
        key(VK_RETURN, pause=0.02)            # allows the first…
        seen2 = None; presses = 0; end = time.time() + 12
        while time.time() < end:              # …and the same finger keeps tapping while the second card comes
            key(VK_RETURN, pause=0.05); presses += 1
            c = card()
            if c and c['shownAt'] != c1['shownAt']:
                seen2 = c
                if c['now'] > c['shownAt'] + ARM - 220:
                    break
        early = [k for k in (seen2 or {}).get('keys', []) if k['k'] == 'Enter' and seen2['shownAt'] <= k['t'] < seen2['shownAt'] + ARM]
        R.measures[f'{j}-deux'] = {'card1': c1['shownAt'], 'card2': seen2 and seen2['shownAt'], 'presses': presses, 'early on card 2': early[:6]}
        R.step(f'{j} · the second card came, and Entrée landed on it inside its own first 600 ms', seen2 and early, R.measures[f'{j}-deux'])
        R.step(f'{j} · the first was allowed, the second NOT answered by those keys', answered(m) == ['allow'] and outcomes()[n0:] == [('selected', 'allow')], {'host': answered(m), 'agent': outcomes()[n0:]})
        c = card()
        R.step(f'{j} · « Autoriser » of the second card never has the keyboard', c and not c['onAllow'], c and {k: c[k] for k in ('active', 'onCard', 'onAllow')})
        wait_armed(c); ok = tab_to('Autoriser'); key(VK_RETURN); time.sleep(0.5)
        R.step(f'{j} · Tab to its « Autoriser » after its 600 ms, Entrée: the second is allowed', ok and answered(m) == ['allow', 'allow'], {'host': answered(m), 'tabs': list(TABS)})
        turn_over(D.mark() - 1, 15)
    # a held Échap: the card it is pressed on, nothing else
    n0 = len(outcomes()); C.panel(WATCH); m = D.mark()
    C.panel("(function(){var w=window.chrome.webview;w.postMessage({v:1,type:'send',text:'permission trois',elements:[],attachments:[]});w.postMessage({v:1,type:'send',text:'permission quatre',elements:[],attachments:[]});return 1})()")
    c1 = C.wait_for(card, timeout=25, every=0.03)
    R.step(f'{j} · two messages again: the first request shows its card', c1)
    if c1:
        C.panel("(function(){var k=document.querySelector('.perm');if(k)k.focus();return 1})()")
        hold(VK_ESCAPE, repeats=45, every=0.033); time.sleep(1.2)   # about 1.5 s of Échap held: the second request arrives under it
        since = D.log_since(m)
        R.measures[f'{j}-held-escape'] = {'host': answered(m), 'agent': outcomes()[n0:], 'log': [l for l in since.splitlines() if re.search(r'permission|turn |panel closed|stopped', l)][-10:]}
        R.step(f'{j} · Échap held down refuses the card it was pressed on — and not the agent\'s next request, never seen', answered(m) == ['reject'], R.measures[f'{j}-held-escape'])
        R.step(f'{j} · …does not stop the agent\'s next turn, and does not close the panel', 'panel closed' not in since and C.panel_exists() and not re.search(r'turn \S+ ended: cancelled', since), R.measures[f'{j}-held-escape']['log'])
        R.step(f'{j} · …and the Annotation mode is still on', 'ANNOTATE mode off' not in since and 'store watch stopped' not in since and B.window('BrowserAnnotationLayer', 'Mode Annotation'), [l for l in since.splitlines() if 'ANNOTATE' in l][-4:])
        c = C.wait_for(card, timeout=8, every=0.05)
        if c:   # the second request, still waiting as it should: answered to end the journey
            wait_armed(c); C.panel("(function(){var k=document.querySelector('.perm');if(k)k.focus();return 1})()"); key(VK_RETURN); time.sleep(0.5)
    time.sleep(1.5)


JOURNEYS = [('bulle', bulle), ('panneau', panneau)]


def main():
    before = C.fingerprints()
    unknown = [n for n in (ONLY or []) if n not in dict(JOURNEYS)]
    if unknown:
        print('unknown journey: ' + ', '.join(unknown)); return 2
    fake = B.tools / 'fake-acp-agent.exe'
    assert fake.is_file(), f'missing {fake}: build first (tools/release/build.py --channel dev)'
    env = {'BROWSER_CHAT_FAKE_AGENT': f'"{fake}" --resume --log "{B.work / "fake-agent.log"}"'}
    try:
        for name, fn in JOURNEYS:
            if ONLY and name not in ONLY:
                continue
            print(f'--- {name}', flush=True)
            try:
                try:
                    (B.work / 'fake-agent.log').unlink()
                except OSError:
                    pass
                R.step(f'{name} · the browser starts on a brand-new profile', B.launch(env, fresh=True))
                if not REAL:
                    R.step(f'{name} · nothing of the test browser is on the user\'s desktop', not B.on_user_desktop(), B.on_user_desktop())
                R.step(f'{name} · the mode turns on', B.mode_on()); time.sleep(1.2)
                if B.window('BrowserAnnotationLayer', 'Connecter un agent'):
                    B.invoke('AnnotationConnectLater') or B.invoke('AnnotationConnectClose'); time.sleep(0.8)
                m0 = D.mark()
                fn()
                errs = [l for l in D.log_since(0).splitlines() if re.search(r'CHAT panel (error|warn)|panel renderer failed', l)]
                R.step(f'{name} · the chat page reported no error', not errs, errs)
            except BaseException:
                traceback.print_exc()
                R.step(f'{name} · the journey ran to its end', False, traceback.format_exc()[-900:])
            finally:
                try:
                    (B.out / f'{name}.log').write_text(C.log_text(), encoding='utf-8')
                except Exception:
                    pass
                B.quit()
    finally:
        B.close()
        R.step('real Claude / Codex configuration files unchanged', before == C.fingerprints())
        left = D.leftovers(B)
        R.step('nothing of this suite is left running (by executable path)', not left, left)
        R.save({'journeys': ONLY or [n for n, _ in JOURNEYS], 'realWindow': REAL}, name='report' + ('-' + '-'.join(ONLY) if ONLY else ''))
    failed = R.failed
    print(f"{len(R.steps) - len(failed)} / {len(R.steps)} steps passed" + (f" (journey: {', '.join(ONLY)})" if ONLY else ''))
    return 1 if failed else 0


if __name__ == '__main__':
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding='utf-8')
        except Exception:
            pass
    sys.exit(main())
