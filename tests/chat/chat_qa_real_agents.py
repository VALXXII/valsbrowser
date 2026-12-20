#!/usr/bin/env python3
"""O9 — THE real trials: one small request to the real Claude Code, one to the real Codex, in the browser's own chat
(owner's decision 4 of 24 Nov 2026, design/annotation-plan-2026-11-24.md §3.2). REAL window, and with --real the owner's
REAL account of that agent: never part of an automatic suite, run only in a slot the owner gave.

    python tests/chat/chat_qa_real_agents.py --agent claude --rehearsal     # same steps with the FAKE agent: no account used
    python tests/chat/chat_qa_real_agents.py --agent codex  --rehearsal
    python tests/chat/chat_qa_real_agents.py --agent claude --real          # the one real send to Claude Code
    python tests/chat/chat_qa_real_agents.py --agent codex  --real          # the one real send to Codex
    python tests/chat/chat_qa_real_agents.py --plan                         # what a trial would use here; nothing is started

THE REQUEST (one; tests/chat/real_trial_guard.py PROMPT, PROMPT_CODEX):
    « Dans styles/checkout.css, ajoute « margin-left: auto; » dans la règle .btn-primary pour aligner ce bouton à droite.
      Ne change rien d'autre et ne lance aucune commande. Réponds en une phrase. »
    For Codex (second trial) the same without « et ne lance aucune commande »: Codex reads and edits through commands.
EXPECTED: in the test copy, styles/checkout.css gets `margin-left: auto` in its .btn-primary rule — that file, that rule,
nothing else; the page shows the « Payer » button on the right.

WHERE: a TEST COPY of sandbox/chat/site made for the run in %TEMP%\\browser-agent-trial\\<agent>\\site — outside this
repository, its own git repository (for an agent it is the whole project) — served on 127.0.0.1. The browser is a COPY of the build (build/chat-qa-app) with its
own new profile, BROWSER_ANNOTATIONS_TEST=1, the one-click agent connection redirected under build/. Never the installed
browser, never the owner's browser profile.

WHAT IS CHECKED, in order:
   1. before anything starts: the fingerprints of the real Claude / Codex configuration (three tiers, real_trial_guard.py)
      and this repository's `git status`
   2. the browser starts in the USER's own environment (as the published browser gives it to an agent), not the terminal's
   3. a real click on « Payer » opens the bubble (nothing is sent by that)
   4. the chat linked the site to the test copy by itself and is set on the agent asked for (remembered for the site in
      the new profile, so the other agent is never started) — otherwise nothing is sent
   5. the request is sent ONCE; first use downloads the private Node.js and the adapter (pinned fingerprints)
   6. the session is put in « Demander » before the request; nothing is written before the owner's « Autoriser »
      (the script accepts only the edit of checkout.css, a plain read inside the copy, or Codex's « Additional sandbox
      permissions » when they stay in the copy without network; any other request is refused and fails the trial)
   7. the turn ends normally; git says the copy changed in styles/checkout.css only; the edit is the expected one
   8. the page shows the button on the right; the element's annotation is closed in the store
   9. O9, observed: which of the browser's annotation tools the agent called by itself (read, take, finish)
  10. « Tout annuler », from the chat panel (the bubble has none, by design), puts the file back — no agent involved;
      the copy is left as it was
  11. the browser is closed, nothing is left running; the fingerprints again: no configuration file changed, this
      repository untouched. What the tools write when they run (their history, a session, a refreshed token) is listed.

OUTPUT: build/chat-qa/real-trials/<agent>[-rehearsal]/report.json and captures; record.json (no name, no path, no
content of the owner's files). They stay under build/ on the owner's PC and are NEVER committed: the repository is
published (tests/chat/real-trials/ is in .gitignore).
A real send is remembered (build/chat-qa/real-trials/sent-<agent>.json): a second one for the same agent is refused
unless --again "<why>" is given. A run that stops BEFORE the send can be run again freely.
"""
from __future__ import annotations
import argparse
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import time
import traceback

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE)); sys.path.insert(0, str(HERE / 'final'))
import real_trial_guard as G   # noqa: E402

NAMES = {'claude': 'Claude Code', 'codex': 'Codex'}
SHORT = {'claude': 'Claude', 'codex': 'Codex'}
BUTTON = 'button.btn-primary'
STATE_LISTENER = ("(function(){if(window.__qaListening)return 1;window.__qaListening=1;window.chrome.webview.addEventListener('message',function(e){"
                  "var d=e&&e.data;if(d&&d.type==='state'&&d.agentId)window.__qaAgent=d.agentId});return 1})()")
CARD_JS = ("(function(){var p=document.querySelector('.bperm,.perm');if(!p)return null;var t=p.querySelector('#perm-t,.t');"
           "var v=document.querySelector('.bview');return {title:t?t.textContent.trim():'',view:v&&v.getClientRects().length?v.innerText:''}})()")


def main() -> int:
    for s in (sys.stdout, sys.stderr):
        try:
            s.reconfigure(encoding='utf-8')
        except Exception:
            pass
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--agent', choices=('claude', 'codex')); ap.add_argument('--real', action='store_true'); ap.add_argument('--rehearsal', action='store_true')
    ap.add_argument('--plan', action='store_true'); ap.add_argument('--again', default='')
    a = ap.parse_args()
    if a.plan:
        print(json.dumps(G.preflight(), indent=2, ensure_ascii=False))
        print('\nla demande à Claude Code : ' + G.PROMPT + '\nla demande à Codex : ' + G.PROMPT_CODEX)
        return 0
    if not a.agent or a.real == a.rehearsal:
        print('choose --agent claude|codex and ONE of --rehearsal (fake agent, no account) or --real (the owner\'s account, one send)')
        return 2
    if not a.real and not a.rehearsal:
        return 2

    # ---- 2. the user's own environment, before anything of the harness reads it (the browser inherits this process's)
    build = os.environ.get('CHAT_QA_BUILD') or 'annotation-general-app'
    terminal_vars = G.session_variables(dict(os.environ))
    fresh = G.user_environment()
    os.environ.clear(); os.environ.update(fresh)
    os.environ['CHAT_QA_BUILD'] = build; os.environ['PYTHONIOENCODING'] = 'utf-8'
    import qa_final as F       # noqa: E402  (after the environment: chat_qa reads CHAT_QA_BUILD when it is imported)
    from qa_final import C     # noqa: E402

    label = a.agent + ('' if a.real else '-rehearsal')
    R = F.Report('../real-trials/' + label)
    out = (C.QA / 'real-trials'); out.mkdir(parents=True, exist_ok=True)
    R.data.update({'agent': a.agent, 'real': a.real, 'prompt': G.prompt_for(a.agent), 'observed': {}, 'cards': []})
    sent_file = out / f'sent-{a.agent}.json'
    if a.real and sent_file.exists() and not a.again:
        print(f'a real request was already sent to {NAMES[a.agent]} ({sent_file.read_text(encoding="utf-8").strip()}): the owner approved ONE trial per agent.\n'
              'Run with --again "<why>" only if the owner agreed to another send.')
        return 2
    R.step('the browser gets the user\'s own environment: none of the starting terminal\'s session variables',
           not [n for n in terminal_vars if n in os.environ and n not in G.session_variables(fresh)], terminal_vars)
    R.data['observed']['sessionVariablesOfTheTerminalLeftOut'] = len([n for n in terminal_vars if n not in fresh])
    R.data['observed']['sessionVariablesInTheUsersOwnEnvironment'] = G.session_variables(fresh)

    # ---- 1. fingerprints and the test copy
    homes = G.homes(fresh)
    before = G.snapshot(homes)
    repo_before = subprocess.run(['git', '-C', str(G.ROOT), 'status', '--porcelain'], capture_output=True, text=True).stdout
    site = G.make_copy(pathlib.Path(tempfile.gettempdir()) / 'browser-agent-trial' / a.agent / 'site')
    css = site / 'styles' / 'checkout.css'; original = css.read_text(encoding='utf-8')
    R.step('the test copy is its own repository, outside this repository, unchanged', G._norm(G.toplevel(site)) == G._norm(site.resolve()) and G.copy_changes(site) == [], str(site))
    R.data['observed']['repositoryAboveTheCopy'] = G.repository_above(site) is not None   # e.g. the user's profile folder: the copy's own .git is the nearest
    C.SITE = site   # chat_qa serves and launches from C.SITE (read when it launches)
    sent = False; code = 1
    try:
        env = {'BROWSER_CHAT_PANEL_IDLE_MS': '60000', 'BROWSER_CHAT_AGENT_IDLE_MS': '600000'}
        if not a.real:
            fake = F.fake_agent_exe()
            assert fake.is_file(), f'missing {fake}: build first'
            try:
                F.FLOG.unlink()
            except OSError:
                pass
            # the fake agent plays the adapter of the agent rehearsed: Claude's (starts in « auto ») or Codex's (starts in
            # « agent »; in « read-only » it asks « Edit files » only when told that an edit needing approval is asked for)
            like = '--codex-like' if a.agent == 'codex' else '--claude-like --start-mode auto'
            env['BROWSER_CHAT_FAKE_AGENT'] = f'"{fake}" --resume {like} --log "{F.FLOG}" --edit "{C.FAKE_EDIT}"'
            if a.agent == 'codex':
                env['FAKE_AGENT_CODEX_LIKE'] = '1'
        # A new profile for the run (what C.launch(fresh=True) removes), with ONE thing remembered: the agent this site used
        # last (annotations-chat/projects.json, as the browser writes it). The chat then starts with that agent by itself:
        # in the Codex trial no Claude Code session is ever started, and the other way round.
        C.APP.mkdir(parents=True, exist_ok=True)
        for n in ('annotations', 'annotations-connect', 'annotations-chat', 'chat-snapshots', 'profiles'):
            shutil.rmtree(C.APP / n, ignore_errors=True)
        for n in ('settings', 'prototype.log', 'profiles.txt'):
            try:
                (C.APP / n).unlink()
            except OSError:
                pass
        (C.APP / 'annotations-chat').mkdir(parents=True, exist_ok=True)
        (C.APP / 'annotations-chat' / 'projects.json').write_text(json.dumps(
            {'v': 1, 'sites': {C.URL.rstrip('/'): {'folder': '', 'agentId': a.agent, 'chosen': False, 'usedAt': int(time.time())}}}) + '\n', encoding='utf-8', newline='\n')
        C.launch(real=a.real, fresh=False, reset_site=False, extra_env=env)
        F._ws.clear(); F.set_page_size(*F.USER_PAGE)
        R.step('the copy of the browser runs from build/ with its own profile', str(C.APP).lower().startswith(str(G.ROOT / 'build').lower()) and (C.APP / 'qa.pid').exists())
        left0 = F.page(f"document.querySelector({json.dumps(BUTTON)}).getBoundingClientRect().left")
        F.mode_on('comment')
        # what the browser tells the chat page about itself (« state »: the agent in use), kept for the check before the send
        listen = lambda: F.chat(STATE_LISTENER, 'bubble')
        try:
            listen()
        except Exception:
            pass   # the bubble's page is not there yet: asked again once it is open

        # ---- 4. a real click on « Payer »: the bubble (nothing is sent by opening it)
        F.front(); p = F.element_point(BUTTON); m = F.log_mark(); F.click_at(*p)
        if not R.step('a real click on « Payer » opens the bubble', F.wait_bubble_shown(5.0) is not None and F.wait_log(r'CHAT bubble opened on', m, 5)):
            return 1
        listen()
        R.capture('01-bulle')

        # ---- 3. the folder and the agent, before anything is sent
        linked = F.wait_log(r'CHAT folder used without asking \(sure\): ([^\r\n]+)', 0, 20)
        folder = linked.group(1).strip() if linked else ''
        if not R.step('the chat\'s folder is the test copy, found by itself', bool(folder) and G._norm(folder) == G._norm(site), folder or C.log_text()[-400:]):
            return 1
        found = None
        for _ in range(80):
            hits = re.findall(r'CHAT agent ' + a.agent + r': cli (found|missing) (\S*) \((\S*)\), node (\w+), adapter (\w+)', C.log_text())
            if hits:
                found = hits[-1]; break
            time.sleep(0.5)
        if a.real:
            if not R.step(f'{NAMES[a.agent]} is found on this computer', found is not None and found[0] == 'found', found):
                return 1
            R.data['observed'].update({'cliVersion': found[1], 'cliFrom': found[2], 'runtimeAlreadyThere': found[3] == 'ready' and found[4] == 'ready'})
        # the model menu's own message « this provider » (assets/chat-panel/panel.js): nothing changes when the chat is already
        # on it, and the browser answers with its state — read back here, so the agent is known BEFORE anything is sent
        F.chat("(function(){window.chrome.webview.postMessage({v:1,type:'setAgent',id:" + json.dumps(a.agent) + "});return 1})()", 'bubble')
        using = C.wait_for(lambda: F.chat('window.__qaAgent||null', 'bubble'), 20, 0.5)
        time.sleep(1.0)
        early = re.findall(r'CHAT session starting: (\w+) in ([^\r\n]+)', C.log_text())
        if not R.step(f'the chat is set on {NAMES[a.agent]} before anything is sent', using == a.agent and all(x[0] == a.agent and G._norm(x[1].strip()) == G._norm(site) for x in early),
                      {'state': using, 'sessions': early}):
            return 1
        # a session may already have been started for the open bubble (the runtime was there): it must not have failed
        starts = re.findall(r'CHAT session start: ([^\r\n]+)', C.log_text())
        if not R.step('no session start failed before the request', all(s.startswith(('ready', 'needs_prepare')) for s in starts), starts):
            return 1
        shown, _ = F.bubble_shown()
        if not R.step('the bubble is still open, ready to be written in', shown):
            return 1

        # ---- 5. THE request, once
        R.step('nothing changed in the copy before the request', G.copy_changes(site) == [], G.copy_changes(site))
        mark = F.log_mark(); t0 = time.time()
        if a.real:   # remembered BEFORE it is typed: whatever happens next, this agent had its one request
            sent_file.write_text(json.dumps({'at': time.strftime('%d/%m/%Y %H:%M'), 'again': a.again or None}, ensure_ascii=False), encoding='utf-8')
        sent = True
        F.type_and_send(G.prompt_for(a.agent) if a.real else 'apply ' + C.FAKE_EDIT, 'bubble')
        started = F.wait_log(r'CHAT turn (t\d+) started', mark, 15)
        if not R.step('the request is sent (turn started)', started is not None, C.log_text()[-600:]):
            return 1
        turn = started.group(1)
        log = lambda: C.log_text()[mark:]
        # first use: the private Node.js and the adapter are downloaded (shown in the bubble), then the session starts
        # (the session may also have started with the bubble, before the send: the whole log is read)
        session_starts = lambda: [s for s in re.findall(r'CHAT session start: ([^\r\n]+)', C.log_text()) if not s.startswith('needs_prepare')]
        end = time.time() + 900; prepared = False
        while time.time() < end and not session_starts() and not re.search(r'CHAT turn ' + turn + ' ended', log()):
            if not prepared and re.search(r'CHAT prepare ' + a.agent, C.log_text()):
                prepared = True; R.capture('02-preparation')
            time.sleep(0.5)
        prep = re.findall(r'CHAT prepare ' + a.agent + r': (\w+)', C.log_text())
        if prep:
            R.step('the private Node.js and the adapter are prepared (pinned fingerprints)', prep[-1] == 'none', prep)
        ready = session_starts()
        if not R.step('the agent\'s session is ready', bool(ready) and ready[-1].startswith('ready'), ready or log()[-600:]):
            R.capture('00-pas-pret'); return 1
        where = re.findall(r'CHAT session starting: (\w+) in ([^\r\n]+)', C.log_text())
        R.step(f'the session is {NAMES[a.agent]}\'s, in the test copy', bool(where) and all(x[0] == a.agent and G._norm(x[1].strip()) == G._norm(site) for x in where), where)
        R.data['measures']['sendToSessionReadyS'] = round(time.time() - t0, 1)
        mode = F.wait_log(r'CHAT mode (?:set to « ([\w-]+) » \(the session started in « ([\w-]+) »\)|« ([\w-]+) » kept)', 0, 15)
        R.data['observed']['mode'] = mode.group(0) if mode else None
        if a.agent == 'claude':
            R.step('« Demander » is set before the request (Claude Code starts in « auto »)', mode is not None and (mode.group(1) or mode.group(3)) == 'default', mode.group(0) if mode else '')
        else:
            R.step('the session\'s mode is set before the request', mode is not None, log()[-400:])

        # ---- 6. the cards: only the expected edit (or a plain read in the copy) is accepted
        answered = 0; refused = []; deadline = time.time() + 360; wrote_before = False
        while time.time() < deadline and not re.search(r'CHAT turn ' + turn + ' ended', log()):
            asked = len(re.findall(r'CHAT permission asked', log())); done = len(re.findall(r'CHAT permission answered', log()))
            if asked > done:
                time.sleep(0.7)
                card = F.chat(CARD_JS, 'bubble') or {}
                title = card.get('title', ''); detail = card.get('view', '')
                if answered == 0 and not refused:
                    wrote_before = css.read_text(encoding='utf-8') != original or G.copy_changes(site) != []
                    R.capture('03-autorisation')
                if G.decide(title, '', site)[0] != 'allow' and not detail:   # anything but the plain edit of checkout.css is judged
                    # on what it asks: a command, Codex's sandbox permissions, an edit that does not name its file — all in the card's detail view
                    if F.chat("(function(){var b=document.querySelector('button.bperm-file');return b?1:0})()", 'bubble'):
                        F.real_click_chat('button.bperm-file', kind='bubble', tries=4); time.sleep(0.6)
                        detail = (F.chat(CARD_JS, 'bubble') or {}).get('view', '')
                verdict, why = G.decide(title, detail, site)
                if answered + len(refused) >= 6:
                    verdict, why = 'refuse', 'more than 6 requests for one line in one file'
                R.data['cards'].append({'title': title, 'detail': detail[-300:], 'answer': verdict, 'why': why})
                print(f'card: {title} -> {verdict} ({why})', flush=True)
                ok = F.answer_permission('Autoriser' if verdict == 'allow' else 'Refuser', 'bubble', mark + log().rfind('CHAT permission asked'))
                if verdict == 'allow':
                    answered += 1
                else:
                    refused.append(title)
                if not ok:
                    R.step('the card takes the answer', False, title); break
                time.sleep(0.5)
            time.sleep(0.3)
        R.step('nothing is written before « Autoriser »', not wrote_before)
        R.step('the agent asked before writing (a card for the edit of checkout.css)', any(c['answer'] == 'allow' and 'modifier' in c['title'] for c in R.data['cards']), R.data['cards'])
        R.step('no request other than the expected edit or a plain read in the copy', not refused, refused)
        ended = re.search(r'CHAT turn ' + turn + r' ended: (\w+) in (\d+) ms(?:, (\d+) file\(s\) changed \(\+(\d+) -(\d+)\))?', log())
        if not R.step('the turn ends normally', ended is not None and ended.group(1) == 'end_turn', ended.group(0) if ended else log()[-800:]):
            R.capture('00-tour'); return 1
        first = re.search(r'CHAT first agent text (\d+) ms after the send', log())
        R.data['measures'].update({'turnMs': int(ended.group(2)), 'promptToFirstAgentTextMs': int(first.group(1)) if first else None, 'cardsAccepted': answered})

        # ---- 7. the copy: one file, the expected edit
        changes = G.copy_changes(site)
        R.step('git: the copy changed in styles/checkout.css only', changes == [' M ' + G.EDIT_FILE], changes)
        ok, why = G.check_edit(original, css.read_text(encoding='utf-8'))
        R.step('the edit is the expected one (margin-left: auto in .btn-primary, nothing else)', ok, why)
        R.data['observed']['diff'] = G.git(site, 'diff', '--unified=0', '--', G.EDIT_FILE).stdout[-1200:]

        # ---- 8. the page and the store
        R.step('the page shows the change (reload, or the new values glide in)',
               F.wait_log(r'ANNOTATE mode re-armed after a reload|the page shows them \(transition\)|the page glided its new values', mark, 15))
        time.sleep(1.5)
        left1 = F.page(f"document.querySelector({json.dumps(BUTTON)}).getBoundingClientRect().left")
        R.step('« Payer » is on the right in the page', left0 is not None and left1 is not None and left1 - left0 > 100, {'before': left0, 'after': left1})
        R.step('the element\'s annotation is closed in the store (resolved)', F.wait_log(r'CHAT annotation ann_\w+: resolved ok', mark, 15))
        R.capture('04-fait')

        # ---- 9. O9, observed: the browser's annotation tools the agent called by itself
        tools = re.findall(r'CHAT annotation tool allowed without a card: (\w+)', log())
        R.data['observed']['annotationToolsCalledByTheAgent'] = tools
        R.data['observed']['agentAnswer'] = (F.chat("(function(){var l=document.querySelector('[role=log]');return l?l.innerText:''})()", 'bubble') or '')[-500:]
        print('O9 — annotation tools the agent called by itself: ' + (', '.join(tools) or 'none (the browser takes and closes the element\'s annotation itself)'), flush=True)

        # ---- 10. « Tout annuler »
        # The bubble has no undo by design (Paper 1AE7-0: no « Revenir », no « Tout annuler » in it — assets/chat-panel/panel.js):
        # the button is in the chat panel (« Chat à droite »). Tried there; when the panel does not offer it for this
        # conversation, that is written down and the script puts its own copy back itself (git, in the copy only).
        mu = F.log_mark(); clicked = False
        try:
            F.escape_chat('bubble'); time.sleep(0.6)
            F.set_layout('panel'); time.sleep(1.5)
            clicked = F.real_click_chat(text='Tout annuler', kind='panel', tries=8)
        except Exception as e:
            R.data['observed']['undoError'] = str(e)[:300]
        undone = F.wait_log(r'CHAT undo turn: (\w+)', mu, 20) if clicked else None
        time.sleep(1.0)
        R.capture('05-annule')
        if clicked:
            R.step('« Tout annuler » (chat panel) puts the file back', undone is not None and undone.group(1) == 'ok' and css.read_text(encoding='utf-8') == original and G.copy_changes(site) == [],
                   {'log': undone.group(0) if undone else None, 'git': G.copy_changes(site)})
        else:
            R.data['observed']['undo'] = 'no « Tout annuler » reachable for this conversation (none in the bubble by design, not shown in the panel): the copy was put back by the script'
            print('à savoir — « Tout annuler » was not reachable from the chat: the script puts its copy back itself', flush=True)
            G.git(site, 'checkout', '--', G.EDIT_FILE)
        R.step('the test copy is left as it was', css.read_text(encoding='utf-8') == original and G.copy_changes(site) == [], G.copy_changes(site))
        code = 0
    except BaseException:
        traceback.print_exc()
        R.step('run without exception', False, traceback.format_exc()[-900:])
    finally:
        # ---- 11. closed, nothing left, nothing else changed
        try:
            F.release_all()
        except Exception:
            pass
        C.quit_all(); time.sleep(2.0)
        left = F.leftover_from_app()
        R.step('nothing left running from the browser copy', not left, left)
        if not a.real:
            fake_left = 'fake-acp-agent' in subprocess.run(['tasklist', '/FI', 'IMAGENAME eq fake-acp-agent.exe', '/NH'], capture_output=True, text=True).stdout
            R.step('nothing left running (fake agent)', not fake_left)
        agents = subprocess.run(['powershell', '-NoProfile', '-Command',
                                 "Get-CimInstance Win32_Process | Where-Object { $_.ProcessId -ne $PID -and $_.CommandLine -and $_.CommandLine.ToLower().Contains('" + str(site).lower().replace("'", "''") + "') } | ForEach-Object { $_.Name }"],
                                capture_output=True, text=True, timeout=120).stdout.split()
        R.step('no process is left working in the test copy', not agents, agents)
        cmp = G.compare(before, G.snapshot(homes), site)
        R.step('no file of the real Claude / Codex configuration changed', cmp['ok'], cmp['changed'])
        if cmp['aboutTheCopy']:
            print('à savoir — the tool noted the test copy in its own configuration: ' + ' · '.join(cmp['aboutTheCopy']), flush=True)
        R.data['fingerprints'] = {'strictFiles': len(before['strict']), 'changed': cmp['changed'], 'aboutTheCopy': cmp['aboutTheCopy'], 'state': cmp['state']}
        repo_after = subprocess.run(['git', '-C', str(G.ROOT), 'status', '--porcelain'], capture_output=True, text=True).stdout
        R.step('this repository is untouched', repo_after == repo_before, [l for l in repo_after.splitlines() if l not in repo_before.splitlines()][:10])
        R.data['sent'] = sent
        R.save()
        failed = R.failed
        record = {'agent': a.agent, 'real': a.real, 'at': time.strftime('%d/%m/%Y %H:%M'), 'sent': sent,
                  'commit': subprocess.run(['git', '-C', str(G.ROOT), 'rev-parse', 'HEAD'], capture_output=True, text=True).stdout.strip(),
                  'build': json.loads((C.SRC / 'version.json').read_text(encoding='utf-8')) if (C.SRC / 'version.json').exists() else None,
                  'cliVersion': R.data['observed'].get('cliVersion'), 'prompt': G.prompt_for(a.agent) if a.real else 'apply ' + C.FAKE_EDIT,
                  'steps': [{'step': s['step'], 'ok': s['ok']} for s in R.data['steps']], 'failed': failed,
                  'cards': [{'title': c['title'], 'answer': c['answer']} for c in R.data['cards']],
                  'annotationToolsCalledByTheAgent': R.data['observed'].get('annotationToolsCalledByTheAgent'),
                  'measures': R.data['measures'],
                  'fingerprints': {'strictFiles': len(before['strict']), 'configurationChanged': cmp['changed'], 'aboutTheCopy': cmp['aboutTheCopy'], 'state': cmp['state']}}
        (R.dir / 'record.json').write_text(json.dumps(record, indent=2, ensure_ascii=False) + '\n', encoding='utf-8', newline='\n')
        print(f"\n{len(R.data['steps']) - len(failed)}/{len(R.data['steps'])} steps passed" + (' — FAILED: ' + ' · '.join(failed) if failed else '') +
              f"\nreport: {R.dir / 'report.json'}\nrecord: {R.dir / 'record.json'}", flush=True)
        if failed:
            code = 1
    return code


if __name__ == '__main__':
    sys.exit(main())
