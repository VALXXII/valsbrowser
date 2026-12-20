#!/usr/bin/env python3
"""O8 — the first launch of a new user, in the REAL browser: four journeys on a brand-new profile
(design/annotation-plan-2026-11-24.md §3.2, row O8). Every other suite starts from a fake agent that is installed,
signed in, prepared, and that says its models at once: none of these four states had ever been played.

    python tests/chat/first_launch_o8.py [--journey absent|non-connecte|node|liste|non-prouve[,…]] [--real-window]
                                         (no --journey: all, in this order; « liste » uses what « node » downloaded)
    CHAT_QA_BUILD=<folder under build/>   the build to copy (default lot2-app); its fake agent is <build>-test/
    -> build/chat-qa/o8/report[-<journey>].json (+ <journey>-*.png, the chat page as drawn; <journey>.log, the browser's log)

No window on the user's screen: the browser runs on a Windows desktop of its own (tests/chat/lot2_desktop.py); with
--real-window, on the user's desktop (night round). The « new user's computer » is an empty home under build/: the real
Claude / Codex of this machine cannot be seen. The agent's CLI is the tests' fake CLI (tests/acp/fake_cli.cpp), found,
asked for its version and its login by the product's own detection; the launched agent is the fake ACP agent
(BROWSER_CHAT_FAKE_AGENT_LAUNCH_ONLY=1: everything before the launch is the real code). The downloads are the real ones:
the pinned Node.js from nodejs.org and the pinned adapter from registry.npmjs.org (about 60 MB, twice), into the test
profile only.

  absent        no agent on the computer. A click still opens a bubble; it says the agent is not installed, nothing can be
                sent to nowhere, the words stay. Since « Ton agent » (#145) the empty chat shows its block (both agents
                « Pas installé », « Installer »); the model menu's « Installer » opens the « Ton agent » screen, downloads
                nothing, never says « installé »; Échap closes it. Same state in the panel.
  non-connecte  the CLI is there, signed out, nothing downloaded. « Ton agent »'s block: ONE click on « Se connecter » runs
                the CLI's own sign-in (`claude auth login`, nothing else) — not a download first. Sign-in left open, then
                « Annuler »: back to « Se connecter », no error, nothing stuck. Signed in at the next click: the agent
                starts, says its models; a message is answered.
  node          the CLI is there, signed in, nothing downloaded. The first message starts the download: the bubble says
                what it is doing with a measure that only grows, stays whole in the page, then the agent starts and the
                message is answered — once. Node.js and the adapter are where the product says, with the pinned sizes.
  liste         no saved list of models (new profile), an agent that takes 8 s to say them. The button names a model at
                once, never the tool; the menu has rows; a message sent before the lists arrive is not lost; when they
                arrive the button and the mode follow without a click, and the mode never shows « Auto » on the way. At
                the SECOND launch of the same profile the lists are there from the first opening.
  non-prouve    the negative proof of the agent guard: the same fake CLI copied as claude.exe but NOT declared to the guard
                (an unknown claude.exe on the new user's PATH). The guard stops this browser and records why.

The fake CLI of the first journeys is declared to the agent guard (install_cli -> lot2_desktop Browser.fake_clis): the
guard proves it before the launch (inside this suite's work folder, byte-identical to build/o8-tools/fake-cli.exe) and
lets a claude.exe run only when it read that process's path and it is this copy (tests/agent-guard/agent_guard.py).
"""
from __future__ import annotations
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import time
import traceback

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import lot2_desktop as D   # noqa: E402
from lot2_desktop import C, G, V   # noqa: E402

ROOT = D.ROOT
REAL = '--real-window' in sys.argv
ONLY = (sys.argv[sys.argv.index('--journey') + 1].split(',') if '--journey' in sys.argv else None)
B = D.Browser('o8', page_port=5207, cdp_port=9381, real_window=REAL)
R = D.Report(B.out)
CACHE = ROOT / 'build' / 'o8-cache'            # Node.js and the adapter as the product downloaded them (journey « node »): seeds « liste »
EL = 'h1.hero-title'
TOOL_NAMES = ('Claude Code', 'Codex')


def pins():
    """The pinned versions the product wants (src/agent-runtime-pins.inc): Node, the Claude adapter, the CLI line."""
    text = (ROOT / 'src' / 'agent-runtime-pins.inc').read_text(encoding='utf-8')
    m = re.search(r'kBuiltInPins = \{\s*\{"([\d.]+)", "[^"]+",\s*"[0-9a-f]+", \d+ull,\s*"[0-9a-f]+", (\d+)ull\},\s*\{"[^"]+", "([\d.]+)", "([^"]+)",\s*"([\d.]+)"[^}]*?"([0-9a-f]+)"\}', text)
    assert m, 'pins not read'
    return {'node': m.group(1), 'nodeExeBytes': int(m.group(2)), 'adapter': m.group(3), 'entry': m.group(4), 'cli': m.group(5), 'digest': m.group(6)}


PIN = pins()


def fake_cli_exe():
    """tests/acp/fake_cli.cpp, compiled once for the suite (the build makes only the fake agent)."""
    out = ROOT / 'build' / 'o8-tools' / 'fake-cli.exe'; src = ROOT / 'tests' / 'acp' / 'fake_cli.cpp'
    if not out.is_file() or out.stat().st_mtime < src.stat().st_mtime:
        out.parent.mkdir(parents=True, exist_ok=True)
        gxx = ROOT / 'tools' / 'w64devkit' / 'bin' / 'g++.exe'
        r = subprocess.run([str(gxx), '-std=c++17', '-O2', '-static', '-municode', str(src), '-o', str(out)], cwd=str(ROOT), capture_output=True, text=True)
        assert r.returncode == 0 and out.is_file(), 'fake CLI not compiled: ' + r.stderr[-400:]
    return out


def install_cli(login, declare=True):
    """A Claude Code CLI where the official installer puts it, in the new user's home: `--version` answers the pinned line,
    `auth status` exits `login` (0 signed in, 1 signed out). Returns the file its calls are written to.
    declare: the copy is declared to the agent guard (lot2_desktop Browser.fake_clis), which proves it before the launch
    and lets it run only at that path with those bytes; it waits 1 s at each call (<exe>.linger) so the guard reads its
    path while it runs (every 0.2 s). declare=False: the journey « non-prouve », where the guard must stop it."""
    exe = B.home / '.local' / 'bin' / 'claude.exe'
    exe.parent.mkdir(parents=True, exist_ok=True)
    source = fake_cli_exe()
    shutil.copy2(source, exe)
    pathlib.Path(str(exe) + '.linger').write_text('1000', encoding='utf-8')
    if declare:
        B.fake_cli_source = source; B.fake_clis.append(exe)
    pathlib.Path(str(exe) + '.version').write_text(PIN['cli'] + ' (Claude Code)', encoding='utf-8')
    pathlib.Path(str(exe) + '.login').write_text(str(login), encoding='utf-8')
    return pathlib.Path(str(exe) + '.calls')


def calls(f):
    try:
        return [l for l in f.read_text(encoding='utf-8', errors='replace').splitlines() if l.strip()]
    except OSError:
        return []


def agent_env(*extra):
    fake = B.tools / 'fake-acp-agent.exe'
    assert fake.is_file(), f'missing {fake}: build first (tools/release/build.py --channel dev)'
    return {'BROWSER_CHAT_FAKE_AGENT': f'"{fake}" --resume --log "{B.work / "fake-agent.log"}" ' + ' '.join(extra), 'BROWSER_CHAT_FAKE_AGENT_LAUNCH_ONLY': '1'}


def fake_log():
    try:
        return (B.work / 'fake-agent.log').read_text(encoding='utf-8', errors='replace')
    except OSError:
        return ''


# ---------------------------------------------------------------- what the chat page shows (read in the page, never set)
DOM = """(function(){
  var q=function(s){return document.querySelector(s)},t=function(n){return n?(n.innerText||n.textContent||'').replace(/\\s+/g,' ').trim():''};
  var strip=q('.strip'),bar=strip&&strip.querySelector('[role=progressbar]'),send=q('button.send'),m=q('button.m'),mode=q('.tb.mode'),cin=q('[contenteditable]');
  return {strip:strip?t(strip.querySelector('.tx')):'',action:strip&&strip.querySelector('.btn-s')?t(strip.querySelector('.btn-s')):'',danger:!!(strip&&strip.classList.contains('danger')),
    progress:bar?Number(bar.getAttribute('aria-valuenow')):null,
    send:send?(send.classList.contains('stop')?'stop':send.getAttribute('aria-disabled')==='true'?'off':'on'):'none',
    model:m&&m.offsetParent?t(m.querySelector('.mn')):'',effort:m&&m.offsetParent&&m.querySelector('.e')&&!m.querySelector('.e').hidden?t(m.querySelector('.e')):'',
    mode:mode&&!mode.hidden?(mode.getAttribute('aria-label')||''):'',input:cin?t(cin):'',
    errors:Array.from(document.querySelectorAll('.err,.bt-err,.error')).map(t).filter(Boolean).slice(0,3),
    users:document.querySelectorAll('.um,.bu').length,text:t(document.body).slice(0,400),
    tas:Array.from(document.querySelectorAll('.tas-nm')).map(function(n){var row=n.closest('.tas-tx')&&n.closest('.tas-tx').parentElement;
      var st=row&&row.querySelector('.tas-st'),bt=row&&row.querySelector('.tas-btn');return {name:t(n),status:st?t(st):'',action:bt?t(bt):''}})}})()"""


def dom():
    try:
        return C.panel(DOM) or {}
    except Exception as e:
        return {'unreadable': str(e)[:120]}


def menu_rows():
    """Opens the model menu, reads its provider headers and rows, closes it."""
    C.click_panel('button.m'); time.sleep(0.6)
    r = C.panel("({heads:Array.from(document.querySelectorAll('.menu:not(.menu-ghost) .mm-hn')).map(function(n){return n.textContent}),"
                "acts:Array.from(document.querySelectorAll('.menu:not(.menu-ghost) .mm-act')).map(function(n){return n.textContent}),"
                "rows:Array.from(document.querySelectorAll('.menu:not(.menu-ghost) .mi .lb')).map(function(n){return n.textContent})})") or {}
    if C.panel("!!document.querySelector('.menu:not(.menu-ghost)')"):   # Échap with no menu open would close the bubble
        C.key_panel('Escape', 'Escape', 27); time.sleep(0.4)
    return r


def panel_errors(since):
    """What the chat page reported to the host as its own errors (panel.log), and the host's refused messages."""
    return [l for l in D.log_since(since).splitlines() if re.search(r'CHAT panel (error|warn)|panel message (unreadable|with another|too large)|panel renderer failed', l)]


def bubble_whole(label):
    rb, pg = B.bubble_region(), B.page_area()
    return R.step(label, D.inside(rb, pg), {'bubble': rb, 'page': pg})


def open_bubble(j, first=True):
    """Mode on, the first-use « Connecter un agent » window dismissed as a user does, Commentaire, a click on the title."""
    R.step(f'{j} · the mode turns on (Ctrl+Maj+A)', B.mode_on()); time.sleep(1.2)
    if B.window('BrowserAnnotationLayer', 'Connecter un agent'):
        R.measures.setdefault('connectWindowAtFirstModeOn', []).append(j)
        ok = B.invoke('AnnotationConnectLater') or B.invoke('AnnotationConnectClose'); time.sleep(0.8)
        R.step(f'{j} · the « Connecter un agent » window of a first use closes with its own button', ok and not B.window('BrowserAnnotationLayer', 'Connecter un agent'))
    if first:
        R.step(f'{j} · « Mode Commentaire » from the band', B.layout(D.BANNER_COMMENT))
    # (a second launch: the profile remembers « Commentaire » — the click below opens a bubble without choosing it again)
    m = D.mark(); t0 = time.time(); C.click_page(EL)
    opened = C.wait_log(r'CHAT bubble opened on', 3.0, m); dt = time.time() - t0
    R.measures[f'{j}-click-to-bubble-s'] = round(dt, 2)
    R.step(f'{j} · a click on the title opens a bubble in less than 3 s (profile of a first launch)', opened and B.bubble_region(), f'{dt:.2f} s')
    time.sleep(2.0)   # the detection of the agents (their CLI asked for its version and login) comes back
    return m


def send(text):
    V.focus_composer(); C.type_panel(text); time.sleep(0.2); C.enter_panel()


def start(j, env, prepare=None):
    ok = B.launch(env, fresh=True, prepare=prepare)
    R.step(f'{j} · the browser starts on a brand-new profile: its restored page loads by itself (never asked again)', ok,
           [l for l in C.log_text().splitlines() if 'NAVIGATION' in l][-3:])
    R.measures.setdefault('restoredPageLoadedAfterSeconds', {})[j] = B.load_seconds   # None = not loaded in 90 s
    if not REAL:
        seen = B.on_user_desktop()
        R.step(f'{j} · nothing of the test browser is on the user\'s desktop', not seen, seen)
    return ok


# ---------------------------------------------------------------- 1. agent absent
def absent():
    j = 'absent'
    if not start(j, {}):   # no CLI in the new user's home, no fake agent: nothing to launch
        return
    m0 = open_bubble(j)
    log = D.log_since(0)
    R.step(f'{j} · the detection says both agents are missing', re.search(r'agent claude: notInstalled', log) and re.search(r'agent codex: notInstalled', log),
           [l for l in log.splitlines() if 'CHAT agent ' in l])
    d = dom(); R.measures[f'{j}-bubble'] = d
    # « Ton agent » (#145): while no agent is ready, the empty chat shows its block in place of the agent's strip — each
    # agent with its state and its action (src/chat-ton-agent.h, TonAgentRow)
    rows = {r.get('name'): r for r in d.get('tas', [])}
    R.step(f'{j} · the bubble shows the « Ton agent » block: both agents « Pas installé », each with « Installer »',
           set(rows) == {'Claude Code', 'Codex'} and all(r.get('status') == 'Pas installé' and r.get('action') == 'Installer' for r in rows.values()), d.get('tas'))
    bubble_whole(f'{j} · the whole bubble is in the page area, the block included')
    R.step(f'{j} · the model button never names the tool (R13)', d.get('model') not in TOOL_NAMES, d.get('model'))
    rows = menu_rows(); R.measures[f'{j}-menu'] = rows
    R.step(f'{j} · the model menu is never empty (#129): each provider with its state and its action',
           len(rows.get('heads', [])) == 2 and all('pas installé' in h for h in rows['heads']) and len(rows.get('acts', [])) == 2, rows)
    m = D.mark(); send('Mets le titre en bleu'); time.sleep(1.5)
    after = D.log_since(m); d2 = dom()
    R.step(f'{j} · a message cannot leave for an agent that is not there (no turn, no session start)', 'turn ' not in after and 'session starting' not in after and d2.get('users') == 0, after[-300:])
    R.step(f'{j} · the words typed stay in the input', 'Mets le titre en bleu' in d2.get('input', ''), d2.get('input'))
    # « Installer » of the model menu: the « Ton agent » screen, where the user's click on its own strong button is the consent
    # to install. Nothing is downloaded before that click, and the agent is never shown as installed. (The block's own
    # « Installer » IS that consent — it runs the official installer from the network: never pressed by this journey.)
    m = D.mark(); C.click_panel('button.m'); time.sleep(0.6)
    C.click_panel('.menu:not(.menu-ghost) .mm-act'); seen = []
    end = time.time() + 8
    while time.time() < end:
        s = dom(); key = (s.get('strip'), s.get('send'), tuple(r.get('status') for r in s.get('tas', [])))
        if key not in seen:
            seen.append(key)
        if 'TON AGENT opened by the chat' in D.log_since(m) or (B.app / 'agents').exists():
            break
        time.sleep(0.3)
    R.measures[f'{j}-after-installer'] = seen
    downloading = (B.app / 'agents').exists() or 'prepare claude' in D.log_since(m) or any('Installation' in ' '.join(x[2]) for x in seen)
    R.step(f'{j} · « Installer » with the CLI missing downloads and installs nothing by itself', not downloading,
           {'shown': seen, 'agents folder': (B.app / 'agents').exists(), 'log': [l for l in D.log_since(m).splitlines() if 'CHAT' in l or 'TON AGENT' in l][-6:]})
    if downloading:
        B.quit(); return
    R.step(f'{j} · « Installer » opens the « Ton agent » screen', 'TON AGENT opened by the chat' in D.log_since(m), [l for l in D.log_since(m).splitlines() if 'TON AGENT' in l][-4:])
    # Échap to the screen itself (its window, src/annotation-onboarding.h « BrowserAnnotationOnboarding »); which window
    # holds the keyboard when it opens is written to the report (first server run: Échap to the focus closed nothing)
    scr = B.window('BrowserAnnotationOnboarding'); R.measures[f'{j}-focus-with-ton-agent'] = B.focus_window()[1]
    mt = D.mark(); (B.post_key(0x1B, target=scr) if scr else B.key_to_focus(0x1B)); end = time.time() + 5
    while time.time() < end and 'TON AGENT closed' not in D.log_since(mt): time.sleep(0.2)
    R.step(f'{j} · Échap closes the « Ton agent » screen (« plus tard »)', 'TON AGENT closed' in D.log_since(mt), D.log_since(mt)[-300:])
    d3 = dom()
    R.step(f'{j} · afterwards both agents are still « Pas installé », and nothing can be sent', [r.get('status') for r in d3.get('tas', [])] == ['Pas installé', 'Pas installé'] and d3.get('users') == 0, d3)
    D.panel_shot(B, f'{j}-bulle')
    # the same state in the panel (« Chat à droite »)
    R.step(f'{j} · « Chat à droite » from the band', B.layout(D.BANNER_CHAT)); time.sleep(1.0)
    p = dom(); R.measures[f'{j}-panel'] = p
    R.step(f'{j} · the panel shows the same block: both agents « Pas installé » with « Installer »',
           len(p.get('tas', [])) == 2 and all(r.get('status') == 'Pas installé' and r.get('action') == 'Installer' for r in p.get('tas', [])), p.get('tas'))
    D.panel_shot(B, f'{j}-panneau')
    R.step(f'{j} · the chat page reported no error', not panel_errors(m0), panel_errors(m0))
    R.step(f'{j} · the browser closes cleanly', B.quit())


# ---------------------------------------------------------------- 2. agent not connected
def non_connecte():
    j = 'non-connecte'
    auth = B.work / 'signed-in.txt'
    if not start(j, agent_env('--auth-file', f'"{auth}"'), lambda: (install_cli(1), auth.unlink(missing_ok=True))):
        return
    cli_calls = pathlib.Path(str(B.home / '.local' / 'bin' / 'claude.exe') + '.calls')
    m0 = open_bubble(j)
    log = D.log_since(0)
    R.step(f'{j} · the detection found the CLI in the new user\'s home (and only there)', re.search(r'agent claude: needsSignIn ' + re.escape(PIN['cli']), log) and re.search(r'agent codex: notInstalled', log),
           [l for l in log.splitlines() if 'CHAT agent ' in l])
    R.step(f'{j} · the CLI was only asked for its version and its login', set(calls(cli_calls)) <= {'--version', 'auth status'} and 'auth status' in calls(cli_calls), calls(cli_calls))
    d = dom(); R.measures[f'{j}-bubble'] = d
    # « Ton agent » (#145): no agent ready, so the empty chat shows its block — Claude Code « Pas connecté » with « Se
    # connecter », Codex « Pas installé » — in place of the agent's strip (src/chat-ton-agent.h)
    rows = {r.get('name'): r for r in d.get('tas', [])}
    R.step(f'{j} · the bubble shows the « Ton agent » block: Claude Code « Pas connecté » with « Se connecter »',
           rows.get('Claude Code', {}).get('status') == 'Pas connecté' and rows.get('Claude Code', {}).get('action') == 'Se connecter'
           and rows.get('Codex', {}).get('status') == 'Pas installé', d.get('tas'))
    bubble_whole(f'{j} · the whole bubble is in the page area, the block included')
    D.panel_shot(B, f'{j}-1-deconnecte')
    claude_row = lambda: next((r for r in dom().get('tas', []) if r.get('name') == 'Claude Code'), {})
    signin = pathlib.Path(str(B.home / '.local' / 'bin' / 'claude.exe') + '.signin')

    # first click: the user leaves the sign-in console open (tests/acp/fake_cli.cpp « hang »), then « Annuler »
    signin.write_text('hang', encoding='utf-8')
    n0 = len(calls(cli_calls)); m = D.mark(); C.click_panel('.tas-btn[data-tas="claude"]')
    ran = C.wait_for(lambda: any(c.startswith('auth login') for c in calls(cli_calls)[n0:]), timeout=12, every=0.3)
    R.step(f'{j} · ONE click on « Se connecter » runs the CLI\'s own sign-in (claude auth login)', ran,
           {'CLI calls since the click': calls(cli_calls)[n0:], 'log': [l for l in D.log_since(m).splitlines() if 'CHAT' in l or 'AGENTS' in l][-8:]})
    busy = C.wait_for(lambda: claude_row().get('action') == 'Annuler', timeout=8, every=0.3)
    R.step(f'{j} · while it signs in, the row says so and offers « Annuler »', busy, claude_row())
    C.click_panel('.tas-btn[data-tas="claude"]')
    back = C.wait_for(lambda: claude_row().get('action') == 'Se connecter', timeout=15, every=0.3)
    d = dom()
    R.step(f'{j} · sign-in abandoned: back to « Se connecter », nothing stuck, no error', back and claude_row().get('status') == 'Pas connecté' and not d.get('errors'), {'now': d.get('tas'), 'errors': d.get('errors')})
    signin.unlink(missing_ok=True)
    bubble_whole(f'{j} · the whole bubble is still in the page area')

    # the user signs in this time: the CLI's sign-in ends signed in, the agent is detected ready, the chat prepares and starts
    auth.write_text('signed-in\n', encoding='utf-8')
    m = D.mark(); C.click_panel('.tas-btn[data-tas="claude"]')
    ready = C.wait_log(r'session start: ready', 240, m)
    R.step(f'{j} · « Se connecter » again, signed in this time: one click and the agent starts', ready, [l for l in D.log_since(m).splitlines() if 'CHAT' in l][-8:])
    time.sleep(1.5); d = dom(); R.measures[f'{j}-ready'] = d
    R.step(f'{j} · the strip is gone, a message can be sent, the button names a model', not d.get('strip') and d.get('send') == 'on' and d.get('model') and d.get('model') not in TOOL_NAMES, d)
    R.step(f'{j} · the CLI was never run with anything but its version, its status and its own sign-in', all(c in ('--version', 'auth status') or c.startswith('auth login') for c in calls(cli_calls)), sorted(set(calls(cli_calls))))
    answered(j, 'Bonjour, tu es là ?')
    D.panel_shot(B, f'{j}-2-connecte')
    R.step(f'{j} · the chat page reported no error', not panel_errors(m0), panel_errors(m0))
    R.step(f'{j} · the browser closes cleanly', B.quit())


def settle(key, done, timeout):
    """Reads the chat page until `done(dom)`; returns what it showed on the way (each change once)."""
    seen = []; end = time.time() + timeout
    while time.time() < end:
        s = dom(); k = [s.get('strip'), s.get('progress'), s.get('send'), s.get('model'), s.get('mode')]
        if not seen or seen[-1] != k:
            seen.append(k)
        if done(s):
            break
        time.sleep(0.25)
    R.measures[key] = seen[-60:]
    return seen


def answered(j, text):
    before = fake_log().count('"method":"session/prompt"'); m = D.mark(); send(text)
    ended = C.wait_log(r'turn \S+ ended: end_turn', 60, m)
    time.sleep(0.8); prompts = fake_log().count('"method":"session/prompt"') - before
    said = text in fake_log()
    R.step(f'{j} · a message is answered by the agent — sent once', ended and prompts == 1 and said, {'prompts': prompts, 'in the agent\'s log': said, 'log': [l for l in D.log_since(m).splitlines() if 'CHAT turn' in l or 'prompt' in l][-5:]})


# ---------------------------------------------------------------- 3. Node.js to download
def node():
    j = 'node'
    if not start(j, agent_env(), lambda: install_cli(0)):
        return
    m0 = open_bubble(j)
    log = D.log_since(0)
    R.step(f'{j} · the detection: CLI found and signed in, Node.js and the adapter absent', re.search(r'agent claude: ready ' + re.escape(PIN['cli']) + r', runtime absent', log),
           [l for l in log.splitlines() if 'CHAT agent ' in l])
    d = dom(); R.measures[f'{j}-bubble'] = d
    R.step(f'{j} · nothing is downloaded before the first message, and the user can write', not (B.app / 'agents' / 'node').exists() and d.get('send') == 'on' and not d.get('danger'), d)
    R.step(f'{j} · the model button names a model, never the tool (R13)', d.get('model') and d.get('model') not in TOOL_NAMES, d)
    before = fake_log().count('"method":"session/prompt"'); m = D.mark(); t0 = time.time(); send('Bonjour, mets le titre en bleu')
    whole = []; shots = 0

    def done(s):
        nonlocal shots
        if s.get('progress') is not None and len(whole) < 12 and (not whole or time.time() - whole[-1][0] > 2):
            rb, pg = B.bubble_region(), B.page_area(); whole.append((time.time(), D.inside(rb, pg), rb, pg))
            if shots < 2:
                shots += 1; D.panel_shot(B, f'{j}-telechargement-{shots}')
        return 'session start: ready' in D.log_since(m) or 'prepare claude: ' in D.log_since(m) and 'prepare claude: none' not in D.log_since(m)
    seen = settle(j + '-download', done, 420)
    dt = time.time() - t0; R.measures[f'{j}-first-message-to-ready-s'] = round(dt, 1)
    since = D.log_since(m)
    R.step(f'{j} · the first message starts the preparation (session start says « needs_prepare »)', 'session start: needs_prepare' in since, [l for l in since.splitlines() if 'session' in l][:4])
    texts = [s[0] for s in seen if s[0]]
    R.step(f'{j} · the bubble says what it is doing: Node.js downloaded, then the adapter installed', any('Node.js' in t for t in texts) and any('adaptateur' in t for t in texts), texts[:12])
    node_p = [s[1] for s in seen if s[1] is not None and 'Node.js' in (s[0] or '')]; ad_p = [s[1] for s in seen if s[1] is not None and 'adaptateur' in (s[0] or '')]
    R.step(f'{j} · the measure shown only grows (Node.js, then the adapter), never an empty grey bar', node_p == sorted(node_p) and ad_p == sorted(ad_p) and all(p >= 1 for p in node_p + ad_p) and len(node_p) >= 2,
           {'node': node_p[:20], 'adapter': ad_p[:20]})
    R.step(f'{j} · the whole bubble stays in the page area while it downloads', whole and all(w[1] for w in whole), [(w[1], w[2], w[3]) for w in whole if not w[1]][:3] or 'no sample: the download was not seen')
    R.step(f'{j} · the preparation ends well, then the agent starts ({dt:.0f} s after the message)', 'prepare claude: none' in since and 'session start: ready (new)' in since, [l for l in since.splitlines() if 'prepare' in l or 'session start' in l])
    ended = C.wait_log(r'turn \S+ ended: end_turn', 60, m); time.sleep(0.8)
    prompts = fake_log().count('"method":"session/prompt"') - before
    R.step(f'{j} · the first message is answered — sent once, not lost in the download', ended and prompts == 1 and 'Bonjour, mets le titre en bleu' in fake_log(), {'prompts': prompts, 'ended': bool(ended)})
    exe = B.app / 'agents' / 'node' / PIN['node'] / 'node.exe'
    entry = B.app / 'agents' / 'adapters' / 'claude' / f"{PIN['adapter']}-{PIN['digest']}" / PIN['entry']
    R.step(f'{j} · Node.js and the adapter are in the profile, where the product says, with the pinned size', exe.is_file() and exe.stat().st_size == PIN['nodeExeBytes'] and entry.is_file(), {'node': str(exe), 'entry': str(entry)})
    left = [p.name for p in (B.app / 'agents' / 'node').iterdir() if p.name.startswith('.')] if (B.app / 'agents' / 'node').is_dir() else ['no folder']
    R.step(f'{j} · no half download is left behind', not left, left)
    d = dom(); R.measures[f'{j}-ready'] = d
    R.step(f'{j} · once started the button shows the agent\'s own model and effort', d.get('model') and d.get('model') not in TOOL_NAMES and d.get('effort'), d)
    R.step(f'{j} · the lists the agent said are saved for the next launch (R13)', (B.app / 'annotations-chat' / 'agent-options.json').is_file())
    R.step(f'{j} · the chat page reported no error', not panel_errors(m0), panel_errors(m0))
    clean = B.quit()
    R.step(f'{j} · the browser closes cleanly', clean)
    if exe.is_file() and entry.is_file():   # what the product downloaded, kept to seed the journey « liste » (no third download)
        shutil.rmtree(CACHE, ignore_errors=True); shutil.copytree(B.app / 'agents', CACHE / 'agents')


# ---------------------------------------------------------------- 4. no saved list, then the list received
def liste():
    j = 'liste'
    seeded = (CACHE / 'agents').is_dir()
    R.measures[f'{j}-seeded'] = seeded

    def prepare():
        install_cli(0)
        if seeded:
            shutil.copytree(CACHE / 'agents', B.app / 'agents')
    env = agent_env('--claude-like', '--start-mode', 'auto', '--new-delay', '8000')
    if not start(j, env, prepare):
        return
    R.step(f'{j} · Node.js and the adapter are already there (from the journey « node »)', seeded, 'run the journey « node » first: this one would download at its first message')
    R.step(f'{j} · a new profile has no saved list of models', not (B.app / 'annotations-chat' / 'agent-options.json').exists())
    m0 = open_bubble(j)
    first = dom(); R.measures[f'{j}-first'] = first
    early = 'session start: ready' not in D.log_since(0)
    R.step(f'{j} · read before the agent said anything (it takes 8 s)', early)
    R.step(f'{j} · the button names a model at once, never the tool (R13)', first.get('model') and first.get('model') not in TOOL_NAMES, first)
    rows = menu_rows(); R.measures[f'{j}-menu-before'] = rows
    R.step(f'{j} · the model menu has rows before any list (#129)', len(rows.get('rows', [])) >= 1 and any('Claude Code' in h for h in rows.get('heads', [])), rows)
    before = fake_log().count('"method":"session/prompt"'); m = D.mark(); send('Bonjour, avant la liste')
    sent_early = 'session start: ready' not in D.log_since(0)
    time.sleep(0.8); d = dom()
    R.step(f'{j} · a message sent before the lists arrive is shown at once', sent_early and d.get('users', 0) >= 1, d)
    seen = settle(j + '-arrival', lambda s: re.search(r'turn \S+ ended', D.log_since(m)), 60)
    time.sleep(1.0); last = dom(); R.measures[f'{j}-after'] = last
    modes = [s[4] for s in seen if s[4]]
    R.step(f'{j} · the mode never shows « Auto » on the way (R46), and ends on « Demander »', modes and not any('Auto' in x for x in modes) and 'Demander' in last.get('mode', ''), {'modes': modes[:10], 'last': last.get('mode')})
    rows2 = menu_rows(); R.measures[f'{j}-menu-after'] = rows2
    R.step(f'{j} · the lists arrived without a click: the button shows one of the agent\'s models and an effort', last.get('model') in rows2.get('rows', []) and last.get('effort') and len(rows2.get('rows', [])) >= 3, {'button': last.get('model'), 'rows': rows2.get('rows')})
    prompts = fake_log().count('"method":"session/prompt"') - before
    R.step(f'{j} · that first message was answered — sent once', re.search(r'turn \S+ ended: end_turn', D.log_since(m)) and prompts == 1 and 'Bonjour, avant la liste' in fake_log(), {'prompts': prompts})
    R.step(f'{j} · the lists are saved in the profile (R13)', (B.app / 'annotations-chat' / 'agent-options.json').is_file())
    R.step(f'{j} · the chat page reported no error', not panel_errors(m0), panel_errors(m0))
    R.step(f'{j} · the browser closes cleanly', B.quit())

    # second launch of the same profile: the lists are there from the first opening
    j2 = 'liste (2e lancement)'
    second = D.mark()   # the browser's log goes on in the same file
    R.step(f'{j2} · the browser starts again on the same profile', B.launch(env, fresh=False))
    open_bubble(j2, first=False)
    again = dom(); R.measures['liste-2-first'] = again
    R.step(f'{j2} · read before the agent said anything (it takes 8 s)', 'session start: ready' not in D.log_since(second))
    rows3 = menu_rows(); R.measures['liste-2-menu'] = rows3
    R.step(f'{j2} · the button and the menu show the agent\'s models at once, from the saved lists', again.get('model') in rows3.get('rows', []) and len(rows3.get('rows', [])) >= 3 and again.get('effort'), {'button': again, 'rows': rows3.get('rows')})
    R.step(f'{j2} · the mode button is there at the first click (M8), on « Demander »', 'Demander' in again.get('mode', ''), again.get('mode'))
    R.step(f'{j2} · the browser closes cleanly', B.quit())


# ---------------------------------------------------------------- 5. negative proof: a CLI the guard cannot prove is stopped
def non_prouve():
    """The same fake CLI, copied where the others are but NOT declared to the agent guard: to the guard it is an unknown
    claude.exe on the new user's PATH. The guard must stop this browser (its process tree, by id) and write its marker."""
    j = 'non-prouve'
    marker = B.work / G.MARKER
    G.clear_marker(B.work)
    try:
        if start(j, agent_env(), lambda: install_cli(0, declare=False)):
            open_bubble(j)
            end = time.time() + 30
            while time.time() < end and not marker.exists():
                time.sleep(0.2)
    except (KeyboardInterrupt, G.AgentGuardError):
        pass   # the guard interrupts the journey when it stops the browser: what is checked is its record below
    try:
        record = json.loads(marker.read_text(encoding='utf-8'))
    except (OSError, ValueError):
        record = None
    try:
        B.quit()
    except (KeyboardInterrupt, G.AgentGuardError):
        pass
    R.measures[f'{j}-guard'] = record
    why = (record or {}).get('why', '')
    cli = str(B.home / '.local' / 'bin' / 'claude.exe')
    R.step(f'{j} · the guard stopped the browser on the undeclared claude.exe (an agent process: nothing declared, nothing let through)',
           record and 'claude.exe' in why and G.same_path((record.get('what') or {}).get('image'), cli), record)
    R.step(f'{j} · that claude.exe and its browser were ended (by process id)', record and any(k.startswith('root ') for k in record.get('killed', [])), record)
    if record:   # the stop was the expected result: its record kept for the report, the marker removed for the next journey
        (B.out / 'non-prouve-guard-violation.json').write_text(json.dumps(record, indent=2, ensure_ascii=False), encoding='utf-8')
        G.clear_marker(B.work)


JOURNEYS = [('absent', absent), ('non-connecte', non_connecte), ('node', node), ('liste', liste), ('non-prouve', non_prouve)]


def main():
    before = C.fingerprints()
    unknown = [n for n in (ONLY or []) if n not in dict(JOURNEYS)]
    if unknown:
        print('unknown journey: ' + ', '.join(unknown)); return 2
    try:
        for name, fn in JOURNEYS:
            if ONLY and name not in ONLY:
                continue
            print(f'--- {name}', flush=True)
            try:
                fn()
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
        after = C.fingerprints()
        R.step('real Claude / Codex configuration files unchanged', before == after)
        left = D.leftovers(B)
        R.step('nothing of this suite is left running (its browser, its fake CLI; by executable path)', not left, left)
        R.save({'journeys': ONLY or [n for n, _ in JOURNEYS], 'realWindow': REAL, 'pins': PIN}, name='report' + ('-' + '-'.join(ONLY) if ONLY else ''))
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
