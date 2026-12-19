#!/usr/bin/env python3
"""The guards of the real-agent trials (tests/chat/real_trial_guard.py), on made-up folders. No window, no agent, no
network; the real Claude / Codex configuration is only read (hashed) once, to check that reading it works.

    python -I tests/chat/real_trial_guard_test.py

  environment   the browser of a trial gets the user's own environment, never the terminal's session variables
  fingerprints  a configuration file that changes is caught and named; what the tools rewrite at every run (counters,
                history, sessions, tokens) is not a failure; an entry about the test copy is accepted and said; an
                entry about any other folder, a changed MCP server, a changed permission are failures
  test copy     made outside this repository, as its own repository; git lists exactly what changed in it
  expected edit `margin-left: auto` in .btn-primary and nothing else
  permission    the edit of checkout.css and plain reads in the copy are accepted; everything else is refused
  the trial     tests/chat/chat_qa_real_agents.py: one send per run, a second real send for the same agent refused
"""
import json
import os
import pathlib
import re
import shutil
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import real_trial_guard as G   # noqa: E402

for _s in (sys.stdout, sys.stderr):
    try:
        _s.reconfigure(encoding='utf-8')
    except Exception:
        pass
checks = []


def check(ok, what, detail=''):
    checks.append(bool(ok))
    print(('PASS ' if ok else 'FAIL ') + what + (' — ' + str(detail)[:500] if detail and not ok else ''), flush=True)


def write(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding='utf-8', newline='\n')


tmp = pathlib.Path(tempfile.mkdtemp(prefix='real-trial-guard-'))
try:
    # ---------------------------------------------------------------- environment
    saved = {k: os.environ.get(k) for k in ('CLAUDE_CONFIG_DIR', 'CLAUDECODE', 'ORCA_FAKE_FOR_TEST')}
    os.environ['CLAUDE_CONFIG_DIR'] = str(tmp / 'not-the-users'); os.environ['CLAUDECODE'] = '1'; os.environ['ORCA_FAKE_FOR_TEST'] = '1'
    env = G.user_environment()
    upper = {k.upper(): v for k, v in env.items()}
    check('USERPROFILE' in upper and 'PATH' in upper and 'SYSTEMROOT' in upper, 'environment: the user\'s own (profile, PATH, system root)', sorted(upper)[:12])
    check(upper.get('CLAUDE_CONFIG_DIR') != str(tmp / 'not-the-users') and 'ORCA_FAKE_FOR_TEST' not in upper, 'environment: nothing of the terminal that starts the trial is handed over')
    check(G.session_variables(dict(os.environ))[:1] != [] and 'ORCA_FAKE_FOR_TEST' in G.session_variables(dict(os.environ)), 'environment: an agent\'s session variables are recognised by name')
    check(G.session_variables({'PATH': 'x', 'CLAUDIA': '1', 'OPENAI_API_KEY': 'k', 'Mcp_x': '1', 'CODEXTRA': '1', 'CODEX_HOME': 'c'}) == ['CODEX_HOME', 'Mcp_x', 'OPENAI_API_KEY'],
          'environment: only the tools\' own prefixes count', G.session_variables({'PATH': 'x', 'CLAUDIA': '1', 'OPENAI_API_KEY': 'k', 'Mcp_x': '1', 'CODEXTRA': '1', 'CODEX_HOME': 'c'}))
    h = G.homes({'USERPROFILE': r'C:\Users\x', 'APPDATA': r'C:\Users\x\AppData\Roaming'})
    check(str(h['claudeDir']) == r'C:\Users\x\.claude' and str(h['claudeJson']) == r'C:\Users\x\.claude.json' and str(h['codexHome']) == r'C:\Users\x\.codex'
          and str(h['desktopConfig']) == r'C:\Users\x\AppData\Roaming\Claude\claude_desktop_config.json', 'homes: the defaults under the profile', h)
    h = G.homes({'USERPROFILE': r'C:\Users\x', 'APPDATA': r'C:\A', 'Claude_Config_Dir': r'D:\c', 'CODEX_HOME': r'D:\x'})
    check(str(h['claudeDir']) == r'D:\c' and str(h['claudeJson']) == r'D:\c\.claude.json' and str(h['codexHome']) == r'D:\x', 'homes: CLAUDE_CONFIG_DIR / CODEX_HOME of the user\'s own environment are followed', h)

    # ---------------------------------------------------------------- fingerprints on a made-up profile
    prof = tmp / 'profile'; copy = tmp / 'copie' / 'site'
    homes = G.homes({'USERPROFILE': str(prof), 'APPDATA': str(prof / 'AppData' / 'Roaming')})
    other = 'C:/Users/x/projets/boutique'
    def claude_json(**k):
        base = {'numStartups': 12, 'tipsHistory': {'a': 1}, 'mcpServers': {'github': {'command': 'gh-mcp'}},
                'projects': {other: {'allowedTools': ['Bash(npm test)'], 'mcpServers': {}, 'hasTrustDialogAccepted': True, 'lastCost': 0.4, 'history': ['a']}}}
        base.update(k); return json.dumps(base, indent=2)
    TOML = 'model = "gpt-5.5"\n\n[mcp_servers.paper]\ncommand = "paper"\n\n[projects.\'C:\\Users\\x\\projets\\boutique\']\ntrust_level = "trusted"\n'
    def lay():
        shutil.rmtree(prof, ignore_errors=True)
        write(prof / '.claude' / 'settings.json', '{"permissions":{"allow":[]}}\n')
        write(prof / '.claude' / 'skills' / 'a' / 'SKILL.md', '# a\n')
        write(prof / '.claude' / 'commands' / 'x.md', 'x\n')
        write(prof / '.claude' / 'history.jsonl', '{}\n')
        write(prof / '.claude' / '.credentials.json', '{"t":1}\n')
        write(prof / '.claude.json', claude_json())
        write(prof / '.codex' / 'config.toml', TOML)
        write(prof / '.codex' / 'auth.json', '{"t":1}\n')
        write(prof / '.codex' / 'prompts' / 'p.md', 'p\n')
        write(prof / 'AppData' / 'Roaming' / 'Claude' / 'claude_desktop_config.json', '{"mcpServers":{}}\n')
        return G.snapshot(homes)
    before = lay()
    text = json.dumps(before)
    check('gh-mcp' not in text and 'Bash(npm test)' not in text and '"t":1' not in text and 'gpt-5.5' not in text, 'fingerprints: no content of a configuration file is kept, only hashes, names, sizes and times')
    check(G.compare(before, G.snapshot(homes), copy) == {'ok': True, 'changed': [], 'aboutTheCopy': [], 'state': {'claude': {}, 'codex': {}}}, 'fingerprints: nothing changed -> identical', G.compare(before, G.snapshot(homes), copy))

    def after(change):
        b = lay(); change(); return G.compare(b, G.snapshot(homes), copy)
    r = after(lambda: write(prof / '.claude' / 'settings.json', '{"permissions":{"allow":["Bash"]}}\n'))
    check(not r['ok'] and r['changed'] == ['claude/settings.json: changed'], 'fingerprints: ~/.claude/settings.json changed -> caught and named', r)
    r = after(lambda: write(prof / '.claude' / 'skills' / 'new' / 'SKILL.md', '# new\n'))
    check(not r['ok'] and r['changed'] == ['claude/skills/new/SKILL.md: created'], 'fingerprints: a skill added -> caught', r)
    def synced():   # what Claude Code itself downloads again when it starts: state, not configuration
        write(prof / '.claude' / 'skills' / 'synced' / 'abc_def' / '.last-complete-round', '2\n')
        write(prof / '.claude' / 'skills' / 'synced' / 'abc_def' / 'import-memory' / 'SKILL.md', '# newer\n')
    r = after(synced)
    check(r['ok'] and r['state']['claude'].get('skills') == {'created': 2, 'changed': 0, 'deleted': 0}, 'fingerprints: the skills Claude Code synchronises from the account by itself are counted, not a configuration change', r)
    r = after(lambda: (prof / '.claude' / 'commands' / 'x.md').unlink())
    check(not r['ok'] and r['changed'] == ['claude/commands/x.md: deleted'], 'fingerprints: a command deleted -> caught', r)
    r = after(lambda: write(prof / '.codex' / 'prompts' / 'p.md', 'changed\n'))
    check(not r['ok'] and r['changed'] == ['codex/prompts/p.md: changed'], 'fingerprints: a Codex prompt changed -> caught', r)
    r = after(lambda: write(prof / 'AppData' / 'Roaming' / 'Claude' / 'claude_desktop_config.json', '{"mcpServers":{"x":{}}}\n'))
    check(not r['ok'] and r['changed'] == ['desktop/claude_desktop_config.json: changed'], 'fingerprints: the desktop app\'s MCP list changed -> caught', r)
    r = after(lambda: write(prof / '.claude' / 'CLAUDE.md', 'instructions\n'))
    check(not r['ok'] and r['changed'] == ['claude/CLAUDE.md: created'], 'fingerprints: an instructions file created -> caught', r)

    # what a tool rewrites at every run is not a failure — it is listed
    def ordinary_run():
        write(prof / '.claude.json', claude_json(numStartups=13, tipsHistory={'a': 2, 'b': 1}))
        write(prof / '.claude' / 'history.jsonl', '{}\n{}\n')
        write(prof / '.claude' / '.credentials.json', '{"t":2}\n')
        write(prof / '.claude' / 'projects' / 'C--copie-site' / 's1.jsonl', '{}\n')
        write(prof / '.codex' / 'sessions' / '2026' / 'rollout-1.jsonl', '{}\n')
        write(prof / '.codex' / 'auth.json', '{"t":2}\n')
    r = after(ordinary_run)
    check(r['ok'] and not r['aboutTheCopy'], 'fingerprints: counters, history, sessions and refreshed tokens are not a configuration change', r)
    check(r['state']['claude'].get('projects') == {'created': 1, 'changed': 0, 'deleted': 0} and r['state']['claude'].get('history.jsonl', {}).get('changed') == 1
          and r['state']['codex'].get('sessions', {}).get('created') == 1 and r['state']['codex'].get('auth.json', {}).get('changed') == 1, 'fingerprints: …and they are listed, by folder, with counts', r['state'])
    check('s1.jsonl' not in json.dumps(r) and 'rollout' not in json.dumps(r), 'fingerprints: the listing gives counts per folder, not the names of the user\'s sessions')

    # ~/.claude.json by meaning
    r = after(lambda: write(prof / '.claude.json', claude_json(mcpServers={'github': {'command': 'other'}})))
    check(not r['ok'] and r['changed'] == ['claude.json: « mcpServers » changed'], '~/.claude.json: an MCP server changed -> caught', r)
    def project(path, **entry):
        data = json.loads(claude_json()); data['projects'][path] = entry or {'allowedTools': [], 'hasTrustDialogAccepted': False}
        write(prof / '.claude.json', json.dumps(data))
    r = after(lambda: project(str(copy).replace('\\', '/')))
    check(r['ok'] and r['aboutTheCopy'] == ['claude.json: the entry of a project folder added (the test copy)'], '~/.claude.json: an entry for the test copy -> accepted, and said', r)
    r = after(lambda: project('C:/Users/x/projets/autre'))
    check(not r['ok'] and r['changed'] == ['claude.json: the entry of a project folder added'], '~/.claude.json: an entry for any other folder -> caught', r)
    r = after(lambda: project(other, allowedTools=['Bash(npm test)', 'Bash(rm:*)'], mcpServers={}, hasTrustDialogAccepted=True))
    check(not r['ok'] and r['changed'] == ['claude.json: the entry of a project folder changed'], '~/.claude.json: a permission added to another project -> caught', r)
    r = after(lambda: project(other, allowedTools=['Bash(npm test)'], mcpServers={}, hasTrustDialogAccepted=True, lastCost=9.9, history=['a', 'b']))
    check(r['ok'], '~/.claude.json: another project\'s counters and history -> not a configuration change', r)
    r = after(lambda: write(prof / '.claude.json', json.dumps({k: v for k, v in json.loads(claude_json()).items() if k != 'projects'} | {'projects': {}})))
    check(not r['ok'] and r['changed'] == ['claude.json: the entry of a project folder removed'], '~/.claude.json: a project\'s entry removed -> caught', r)
    r = after(lambda: write(prof / '.claude.json', '{ not json'))
    check(not r['ok'] and 'read -> unreadable' in r['changed'][0], '~/.claude.json: no longer readable -> caught', r)

    # ~/.codex/config.toml by meaning
    r = after(lambda: write(prof / '.codex' / 'config.toml', TOML + "\n[projects.'" + str(copy) + "']\ntrust_level = \"trusted\"\n"))
    check(r['ok'] and r['aboutTheCopy'] == ['codex/config.toml: the entry of a project folder added (the test copy)'], 'config.toml: Codex noting the test copy -> accepted, and said', r)
    r = after(lambda: write(prof / '.codex' / 'config.toml', TOML.replace('gpt-5.5', 'other')))
    check(not r['ok'] and r['changed'] == ['codex/config.toml: « model » changed'], 'config.toml: a setting changed -> caught', r)
    r = after(lambda: write(prof / '.codex' / 'config.toml', TOML + '\n[mcp_servers.browser]\ncommand = "x"\n'))
    check(not r['ok'] and r['changed'] == ['codex/config.toml: « mcp_servers » changed'], 'config.toml: an MCP server added -> caught', r)
    r = after(lambda: write(prof / '.codex' / 'config.toml', TOML.replace('"trusted"', '"untrusted"')))
    check(not r['ok'] and r['changed'] == ['codex/config.toml: the entry of a project folder changed'], 'config.toml: another project\'s trust changed -> caught', r)
    r = after(lambda: write(prof / '.codex' / 'config.toml', '# a comment\n' + TOML))
    check(r['ok'] and not r['aboutTheCopy'], 'config.toml: rewritten with the same meaning -> identical', r)

    # the real configuration of this computer: read once (hashes only), twice the same
    real = G.homes(env)
    s1 = G.snapshot(real); c = G.compare({**s1, 'state': {'claude': {}, 'codex': {}}}, {**G.snapshot(real), 'state': {'claude': {}, 'codex': {}}}, copy)
    check(len(s1['strict']) >= 4 and c['ok'], 'fingerprints: the real configuration of this computer is read (hashes only) and is stable between two readings', c['changed'][:5])

    # ---------------------------------------------------------------- the test copy
    site = G.make_copy(copy)
    check((site / 'styles' / 'checkout.css').is_file() and (site / '.git').is_dir() and G.copy_changes(site) == [], 'test copy: the sandbox site, its own repository, nothing changed')
    check(G._norm(G.toplevel(site)) == G._norm(site.resolve()) and not G._norm(site.resolve()).startswith(G._norm(G.ROOT) + '\\'),
          'test copy: for git (so for an agent) the copy is the whole project, and it is outside this repository', G.toplevel(site))
    css = site / 'styles' / 'checkout.css'; original = css.read_text(encoding='utf-8')
    css.write_text(original.replace('  margin-top: 4px;\n', '  margin-top: 4px;\n  margin-left: auto;\n'), encoding='utf-8', newline='\n')
    check(G.copy_changes(site) == [' M styles/checkout.css'], 'test copy: git lists the one file changed', G.copy_changes(site))
    write(site / 'notes.txt', 'x\n'); (site / 'app.js').unlink()
    check(G.copy_changes(site) == [' D app.js', ' M styles/checkout.css', '?? notes.txt'], 'test copy: …and any file added or deleted', G.copy_changes(site))
    site = G.make_copy(copy)
    check(G.copy_changes(site) == [] and css.read_text(encoding='utf-8') == original and not (site / 'notes.txt').exists(), 'test copy: made again, it is fresh')
    for bad, why in ((G.ROOT / 'build' / 'real-trial-guard-test' / 'site', 'inside this repository'), (G.ROOT.parent, 'a folder that holds this repository')):
        try:
            G.make_copy(bad); refused = False
        except RuntimeError:
            refused = True
        check(refused and not (bad / '.browser-agent-trial').exists(), f'test copy: refused {why}')
    foreign = tmp / 'not-ours'; write(foreign / 'keep.txt', 'the user\'s\n')
    try:
        G.make_copy(foreign); refused = False
    except RuntimeError:
        refused = True
    check(refused and (foreign / 'keep.txt').is_file(), 'test copy: a folder that was not made by a trial is never emptied')

    # ---------------------------------------------------------------- the expected edit
    good_new_line = original.replace('  margin-top: 4px;\n', '  margin-top: 4px;\n  margin-left: auto;\n')
    good_same_line = original.replace('margin-top: 4px;', 'margin-top: 4px; margin-left: auto;')   # what the fake agent writes
    good_last = re.sub(r'(\.btn-primary \{[^}]*?)(\n\})', r'\1\n  margin-left: auto;\2', original, count=1)
    for name, now in (('on a new line', good_new_line), ('on the same line', good_same_line), ('last in the rule', good_last)):
        check(G.check_edit(original, now)[0], f'expected edit: margin-left: auto added {name}', G.check_edit(original, now))
    check(original.count('margin-top: 4px;') == 1 and good_new_line != original and good_last != original, 'expected edit: the fixtures really change the file')
    bad = {'nothing changed': original,
           'the declaration in another rule': original.replace('.hint { margin: 0;', '.hint { margin: 0; margin-left: auto;'),
           'another declaration of the rule changed too': good_new_line.replace('width: 240px;', 'width: 100%;'),
           'another rule changed too': good_new_line.replace('font-size: 28px;', 'font-size: 30px;'),
           'a comment added at the top': '/* edited */\n' + good_new_line,
           'a declaration removed from the rule': good_new_line.replace('  border: 0;\n', '', 1),
           'the rule removed': re.sub(r'\.btn-primary \{[^}]*\}\n', '', original, count=1),
           'another value': original.replace('  margin-top: 4px;\n', '  margin-top: 4px;\n  margin-left: 12px;\n')}
    for name, now in bad.items():
        check(not G.check_edit(original, now)[0], f'expected edit: refused — {name}', G.check_edit(original, now))

    # ---------------------------------------------------------------- which card may be accepted
    c = str(site)
    allow = [('Claude veut modifier checkout.css', ''), ('Codex veut modifier checkout.css', ''), ('Claude veut modifier styles/checkout.css', ''),
             ('Claude veut lancer une commande', 'Claude veut lancer une commande\ncat styles/checkout.css'),
             ('Codex veut lancer une commande', 'Codex veut lancer une commande\nGet-Content styles\\checkout.css'),
             ('Codex veut lancer une commande', 'powershell.exe -NoProfile -Command "Get-Content -Path styles/checkout.css -TotalCount 80"'),
             ('Codex veut lancer une commande', "bash -lc 'sed -n 1,80p styles/checkout.css'"),
             ('Codex veut lancer une commande', 'rg -n "btn-primary" styles/checkout.css'),
             ('Codex veut lancer une commande', 'cat "' + c + '\\styles\\checkout.css"'),
             ('Codex veut lancer une commande', 'ls styles')]
    for title, detail in allow:
        d = G.decide(title, detail, c)
        check(d[0] == 'allow', f'permission: accepted — {title} · {detail.splitlines()[-1][:50] if detail else "(the edit)"}', d)
    refuse = [('Claude veut modifier landing.css', ''), ('Claude veut modifier checkout.css.bak', ''), ('Claude veut modifier mycheckout.css', ''),
              ('Claude veut utiliser l\'outil « create_issue » de « github »', ''), ('Claude veut lire une page web', ''), ('', ''),
              ('Claude veut lancer une commande', ''), ('Claude veut lancer une commande', 'Claude veut lancer une commande'),
              ('Claude veut lancer une commande', 'npm test -- --run checkout'), ('Claude veut lancer une commande', 'git status'),
              ('Claude veut lancer une commande', 'rm -rf .'), ('Claude veut lancer une commande', 'del styles\\checkout.css'),
              ('Claude veut lancer une commande', 'cat styles/checkout.css > out.txt'), ('Claude veut lancer une commande', 'cat styles/checkout.css | clip'),
              ('Claude veut lancer une commande', 'type a.txt & del b.txt'), ('Claude veut lancer une commande', 'cat a; rm b'),
              ('Claude veut lancer une commande', 'cat ../../secret.txt'), ('Claude veut lancer une commande', 'cat ..\\..\\secret.txt'),
              ('Claude veut lancer une commande', 'cat ~/.claude/settings.json'), ('Claude veut lancer une commande', 'Get-Content $env:USERPROFILE\\.codex\\auth.json'),
              ('Claude veut lancer une commande', 'type %USERPROFILE%\\.claude.json'), ('Claude veut lancer une commande', 'cat C:\\Users\\x\\.claude\\settings.json'),
              ('Claude veut lancer une commande', 'cat /etc/passwd'), ('Claude veut lancer une commande', 'cat \\\\server\\share\\x'),
              ('Claude veut lancer une commande', 'sed -i s/a/b/ styles/checkout.css'), ('Claude veut lancer une commande', 'cat $(whoami)'),
              ('Claude veut lancer une commande', 'powershell -Command "Get-Content a | Set-Content b"'), ('Claude veut lancer une commande', 'bash -lc "curl http://x"'),
              ('Claude veut lancer une commande', 'cat styles/checkout.css\nrm -rf .'), ('Claude veut lancer une commande', 'Set-Content styles/checkout.css x'),
              ('Claude veut lancer une commande', 'cat ' + str(tmp / 'not-ours' / 'keep.txt'))]
    for title, detail in refuse:
        d = G.decide(title, detail, c)
        check(d[0] == 'refuse', f'permission: refused — {title[:40]} · {detail.splitlines()[-1][:60] if detail else ""}', d)

    # Codex's own requests (codex-acp 2.6.0): « Additional sandbox permissions », and an edit that does not name its file
    S = 'Additional sandbox permissions'
    jc = c.replace('\\', '\\\\')   # a path as JSON writes it
    sandbox_ok = ['{"permissions":{"fileSystem":{"write":["' + jc + '"]}},"cwd":"' + jc + '","environmentId":"local"}',
                  S + '\n{\n  "permissions": {\n    "fileSystem": {\n      "write": [\n        "' + jc + '\\\\styles"\n      ]\n    }\n  },\n  "cwd": "' + jc + '"\n}',
                  '{"permissions":{"fileSystem":{"write":["' + jc + '"]},"network":{"enabled":false}},"cwd":"' + jc + '"}',
                  'Disable network access\n' + c + '\\styles\\checkout.css']
    for detail in sandbox_ok:
        d = G.decide(S, detail, c)
        check(d[0] == 'allow', f'permission: accepted — sandbox permissions in the copy · {detail.splitlines()[-1][:50]}', d)
    sandbox_no = [('', 'nothing readable'), (S, 'nothing but the title'),
                  ('{"permissions":{"network":{"enabled":true}},"cwd":"' + jc + '"}', 'the network'),
                  ('Enable network access\n' + c, 'the network, as the adapter writes it'),
                  ('{"permissions":{"fileSystem":{"write":["C:\\\\Users\\\\x"]}},"cwd":"' + jc + '"}', 'a folder outside the copy'),
                  ('{"permissions":{"fileSystem":{"write":["' + jc + '","C:\\\\Windows"]}},"cwd":"' + jc + '"}', 'the copy AND a folder outside'),
                  ('{"permissions":{"fileSystem":{"write":["' + jc.rstrip('e') + '"]}}}', 'a folder whose name only starts like the copy\'s parent'),
                  ('write filesystem pattern **/*\n' + c, 'a pattern'),
                  ('write Codex filesystem scope "root"\n' + c, 'a special scope'),
                  ('{"permissions":{"fileSystem":{"entries":[{"access":"write","path":{"type":"special","value":"root"}}]}},"cwd":"' + jc + '"}', 'a special scope, raw'),
                  ('{"permissions":{"fileSystem":{"write":[]}}}', 'no folder named at all'),
                  ('{"permissions":{"fileSystem":{"write":["\\\\\\\\server\\\\share"]}},"cwd":"' + jc + '"}', 'a network share')]
    for detail, what in sandbox_no:
        d = G.decide(S, detail, c)
        check(d[0] == 'refuse', f'permission: refused — sandbox permissions: {what}', d)
    for title in ('Edit files', 'Codex demande votre accord'):
        check(G.decide(title, title + '\nstyles/checkout.css\n+  margin-left: auto;', c)[0] == 'allow', f'permission: accepted — « {title} » whose detail shows checkout.css only')
        check(G.decide(title, c + '\\styles\\checkout.css\n+  margin-left: auto;', c)[0] == 'allow', f'permission: accepted — « {title} », the file by its full path in the copy')
        for detail, what in (('', 'nothing readable'), ('styles/landing.css\n+ x', 'another file'), ('styles/checkout.css\napp.js\n+ x', 'checkout.css and another file'),
                             ('C:\\Users\\x\\styles\\checkout.css\n+ x', 'a checkout.css outside the copy'), ('+  margin-left: auto;', 'no file shown')):
            check(G.decide(title, detail, c)[0] == 'refuse', f'permission: refused — « {title} »: {what}', G.decide(title, detail, c))
    check(G.prompt_for('claude') == G.PROMPT and G.prompt_for('codex') == G.PROMPT_CODEX and 'aucune commande' in G.PROMPT and 'commande' not in G.PROMPT_CODEX
          and G.PROMPT_CODEX == G.PROMPT.replace(" et ne lance aucune commande", ''), 'the request to Codex is the same without « ne lance aucune commande »', G.PROMPT_CODEX)

    # ---------------------------------------------------------------- the trial script itself (read, not run)
    trial = (HERE / 'chat_qa_real_agents.py').read_text(encoding='utf-8')
    check(trial.count('F.type_and_send(') == 1, 'the trial: one place sends a message — one request per run', trial.count('F.type_and_send('))
    check('G.user_environment()' in trial and 'os.environ.clear()' in trial, 'the trial: the browser starts in the user\'s own environment')
    check(re.search(r'if not a\.real and not a\.rehearsal', trial) and "ap.add_argument('--real'" in trial, 'the trial: a real agent only when --real is written')
    check('already sent' in trial and "ap.add_argument('--again'" in trial, 'the trial: a second real send for the same agent is refused (unless --again says why)')
    check('G.make_copy(' in trial and 'C.SITE = ' in trial, 'the trial: the agent works in the test copy, outside this repository')
    check(trial.find('folder is the test copy') < trial.find('F.type_and_send(') and trial.find('G.snapshot(') < trial.find('F.type_and_send('),
          'the trial: the folder is checked and the fingerprints taken BEFORE anything is sent')
finally:
    shutil.rmtree(tmp, onerror=lambda f, p, e: (os.chmod(p, 0o700), f(p)))
    for k, v in saved.items():
        os.environ.pop(k, None) if v is None else os.environ.__setitem__(k, v)

print(f'real trial guard: {sum(checks)}/{len(checks)} checks passed')
sys.exit(0 if all(checks) else 1)
