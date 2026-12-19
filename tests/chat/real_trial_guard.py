#!/usr/bin/env python3
"""The guards of the real-agent trials (O9, owner's decision 4 of 24 Nov 2026) — no window, no agent, no network.

Used by tests/chat/chat_qa_real_agents.py (the trial itself), tested by tests/chat/real_trial_guard_test.py.

    python -I tests/chat/real_trial_guard.py            # the preflight: what a trial would use on this computer (read only)

What it holds:
  user_environment   the environment the PUBLISHED browser gives an agent: the user's own, built fresh by Windows
                     (CreateEnvironmentBlock) — never the environment of the terminal that starts the trial. A trial
                     started from an agent's terminal would otherwise hand the real Claude Code that agent's session
                     variables (CLAUDE_CONFIG_DIR of a tool profile, CLAUDECODE, a messaging socket…).
  make_copy          the TEST COPY: sandbox/chat/site copied to a folder outside this repository and made its own git
                     repository (one commit): for an agent the copy is the whole project, whatever lies above it (on
                     this computer the user's profile folder is itself a repository). `git status` there says afterwards
                     exactly which files an agent changed.
  snapshot/compare   the fingerprints of the real Claude / Codex configuration, three tiers:
                       strict    the configuration files proper (settings, instructions, hooks, commands, prompts, MCP
                                 list of the desktop app): SHA-256, must be byte-identical
                       meaning   two files the tools rewrite at every run and that also hold configuration
                                 (~/.claude.json, ~/.codex/config.toml): compared by MEANING — the MCP servers, the
                                 permissions and trust of every project. The only difference accepted is an entry about
                                 the test copy itself, and it is said.
                       state     everything else under ~/.claude and ~/.codex (history, sessions, caches, tokens the
                                 tools refresh): listed by name with counts, never compared — a tool that runs writes there
                     Only hashes, names and counts are kept: never a file's content.
  check_edit         the expected change: `margin-left: auto` added to the `.btn-primary` rule of styles/checkout.css,
                     every other byte of the file as it was.
  decide             which permission card the trial may accept: the edit of styles/checkout.css, or a command that only
                     READS inside the copy. Everything else is refused.
"""
from __future__ import annotations
import ctypes
import ctypes.wintypes as W
import hashlib
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
SANDBOX_SITE = ROOT / 'sandbox' / 'chat' / 'site'
EDIT_FILE = 'styles/checkout.css'
EDIT_SELECTOR = '.btn-primary'
EDIT_DECLARATION = ('margin-left', 'auto')
# The one request of a trial. One file, one line, nothing to run.
PROMPT = ("Dans styles/checkout.css, ajoute « margin-left: auto; » dans la règle .btn-primary pour aligner ce bouton à droite. "
          "Ne change rien d'autre et ne lance aucune commande. Réponds en une phrase.")
# Codex: the same request without « ne lance aucune commande ». Codex reads and edits a file THROUGH commands (its
# shell, its patch tool): told to run none, in a read-only sandbox, it would have every reason to refuse. What it may
# run is decided card by card (decide), not by the request.
PROMPT_CODEX = ("Dans styles/checkout.css, ajoute « margin-left: auto; » dans la règle .btn-primary pour aligner ce bouton à droite. "
                "Ne change rien d'autre. Réponds en une phrase.")


def prompt_for(agent: str) -> str:
    return PROMPT_CODEX if agent == 'codex' else PROMPT
# Variables that belong to an agent's own session or tooling: never handed to the browser of a trial.
SESSION_VAR = re.compile(r'^(CLAUDE|ANTHROPIC|CODEX|OPENAI|ORCA|MCP)(_|$)|^CLAUDECODE$', re.I)


# ---------------------------------------------------------------- the user's fresh environment
def user_environment() -> dict:
    """What CreateEnvironmentBlock builds for this user now (inherit = FALSE): the registry's system and user variables,
    nothing of the calling process. The same call as src/acp-client.cpp BuildEnvironmentBlock (freshUserEnvironment)."""
    adv, uenv, k32 = ctypes.WinDLL('advapi32', use_last_error=True), ctypes.WinDLL('userenv', use_last_error=True), ctypes.WinDLL('kernel32', use_last_error=True)
    k32.GetCurrentProcess.restype = W.HANDLE
    adv.OpenProcessToken.argtypes = [W.HANDLE, W.DWORD, ctypes.POINTER(W.HANDLE)]
    uenv.CreateEnvironmentBlock.argtypes = [ctypes.POINTER(ctypes.c_void_p), W.HANDLE, W.BOOL]
    uenv.DestroyEnvironmentBlock.argtypes = [ctypes.c_void_p]
    k32.CloseHandle.argtypes = [W.HANDLE]
    token = W.HANDLE()
    if not adv.OpenProcessToken(k32.GetCurrentProcess(), 0x0008 | 0x0002 | 0x0004, ctypes.byref(token)):   # QUERY | DUPLICATE | IMPERSONATE
        raise OSError(ctypes.get_last_error(), 'OpenProcessToken')
    try:
        block = ctypes.c_void_p()
        if not uenv.CreateEnvironmentBlock(ctypes.byref(block), token, False):
            raise OSError(ctypes.get_last_error(), 'CreateEnvironmentBlock')
        try:
            out, at = {}, block.value
            while True:
                entry = ctypes.wstring_at(at)
                if not entry:
                    break
                at += (len(entry) + 1) * ctypes.sizeof(ctypes.c_wchar)
                name, sep, value = entry.partition('=') if not entry.startswith('=') else ('', '', '')
                if sep and name:
                    out[name] = value
            return out
        finally:
            uenv.DestroyEnvironmentBlock(block)
    finally:
        k32.CloseHandle(token)


def session_variables(env: dict) -> list:
    """Names (never values) of the variables of `env` that belong to an agent's session or tooling."""
    return sorted(n for n in env if SESSION_VAR.match(n))


# ---------------------------------------------------------------- where the real configuration lives
def homes(env: dict) -> dict:
    """The folders the real CLIs use under `env` (the browser's environment): the tools' own rules — CLAUDE_CONFIG_DIR and
    CODEX_HOME when the user set them for the whole account, else the defaults under the profile."""
    get = lambda n: next((v for k, v in env.items() if k.upper() == n), '')
    profile = pathlib.Path(get('USERPROFILE') or pathlib.Path.home())
    appdata = pathlib.Path(get('APPDATA') or profile / 'AppData' / 'Roaming')
    claude_dir = pathlib.Path(get('CLAUDE_CONFIG_DIR')) if get('CLAUDE_CONFIG_DIR') else profile / '.claude'
    return {'profile': profile,
            'claudeDir': claude_dir,
            'claudeJson': (claude_dir / '.claude.json') if get('CLAUDE_CONFIG_DIR') else profile / '.claude.json',
            'codexHome': pathlib.Path(get('CODEX_HOME')) if get('CODEX_HOME') else profile / '.codex',
            'desktopConfig': appdata / 'Claude' / 'claude_desktop_config.json'}


STRICT_CLAUDE_FILES = ['settings.json', 'settings.local.json', 'CLAUDE.md', 'keybindings.json']
STRICT_CLAUDE_DIRS = ['agents', 'commands', 'hooks', 'output-styles', 'rules', 'skills']
# Under a strict folder, what the TOOL itself rewrites when it starts — not the user's configuration: Claude Code's skills
# synchronised from the account (~/.claude/skills/synced: a sync marker and the skills' files, downloaded again at a
# launch). They are in the « state » tier: counted, never compared.
TOOL_MANAGED = ('claude/skills/synced/',)
STRICT_CODEX_FILES = ['AGENTS.md', 'hooks.json']
STRICT_CODEX_DIRS = ['prompts', 'rules']
# In a project's entry of ~/.claude.json and at its top level: the keys that are configuration (everything else is the
# tool's own counters, tips, caches and history — rewritten at every run).
CONFIG_KEY = re.compile(r'mcp|allowed|permission|trust|ignore|hook|env|apikey|approved', re.I)


def _sha(path: pathlib.Path) -> str:
    try:
        return hashlib.sha256(path.read_bytes()).hexdigest() if path.is_file() else 'absent'
    except OSError as e:
        return 'unreadable: ' + type(e).__name__


def _digest(value) -> str:
    return hashlib.sha256(json.dumps(value, sort_keys=True, ensure_ascii=False, default=str).encode('utf-8')).hexdigest()


def _norm(path) -> str:
    return str(path).replace('/', '\\').rstrip('\\').lower()


def _tree(folder: pathlib.Path, hashed: bool, limit=200000) -> dict:
    """Every file under `folder`: its SHA-256 (hashed) or its size and time of change. Links are not followed."""
    out = {}
    if not folder.is_dir():
        return out
    stack = [folder]
    while stack and len(out) < limit:
        d = stack.pop()
        try:
            entries = list(os.scandir(d))
        except OSError:
            continue
        for e in entries:
            try:
                if e.is_dir(follow_symlinks=False):
                    stack.append(pathlib.Path(e.path))
                elif e.is_file(follow_symlinks=False):
                    rel = os.path.relpath(e.path, folder).replace('\\', '/')
                    if hashed:
                        out[rel] = _sha(pathlib.Path(e.path))
                    else:
                        st = e.stat(follow_symlinks=False); out[rel] = [st.st_size, st.st_mtime_ns]
            except OSError:
                continue
    return out


def claude_json_meaning(path: pathlib.Path) -> dict:
    """The configuration held by ~/.claude.json, by digest: the MCP servers, each project's permissions and trust."""
    try:
        data = json.loads(path.read_text(encoding='utf-8'))
    except (OSError, ValueError) as e:
        return {'state': 'absent' if not path.exists() else 'unreadable: ' + type(e).__name__}
    if not isinstance(data, dict):
        return {'state': 'not an object'}
    projects = data.get('projects') if isinstance(data.get('projects'), dict) else {}
    return {'state': 'read',
            'top': {k: _digest(v) for k, v in data.items() if k != 'projects' and CONFIG_KEY.search(k)},
            'projects': {_norm(k): _digest({ck: cv for ck, cv in (v.items() if isinstance(v, dict) else []) if CONFIG_KEY.search(ck)}) for k, v in projects.items()}}


def toml_meaning(path: pathlib.Path) -> dict:
    """~/.codex/config.toml by meaning: every table and value, by digest, the per-project tables apart."""
    if not path.is_file():
        return {'state': 'absent'}
    try:
        import tomllib
        data = tomllib.loads(path.read_text(encoding='utf-8'))
    except Exception as e:   # an unreadable file is compared by its bytes only
        return {'state': 'unreadable: ' + type(e).__name__, 'sha': _sha(path)}
    projects = data.get('projects') if isinstance(data.get('projects'), dict) else {}
    return {'state': 'read', 'sha': _sha(path),
            'top': {k: _digest(v) for k, v in data.items() if k != 'projects'},
            'projects': {_norm(k): _digest(v) for k, v in projects.items()}}


def snapshot(h: dict) -> dict:
    """The three tiers, read only. Nothing but hashes, names, sizes and times."""
    strict = {'desktop/claude_desktop_config.json': _sha(h['desktopConfig'])}
    for f in STRICT_CLAUDE_FILES:
        strict['claude/' + f] = _sha(h['claudeDir'] / f)
    for d in STRICT_CLAUDE_DIRS:
        for rel, sha in _tree(h['claudeDir'] / d, True).items():
            if not f'claude/{d}/{rel}'.startswith(TOOL_MANAGED):
                strict[f'claude/{d}/{rel}'] = sha
    for f in STRICT_CODEX_FILES:
        strict['codex/' + f] = _sha(h['codexHome'] / f)
    for d in STRICT_CODEX_DIRS:
        for rel, sha in _tree(h['codexHome'] / d, True).items():
            strict[f'codex/{d}/{rel}'] = sha
    return {'strict': strict,
            'meaning': {'claude.json': claude_json_meaning(h['claudeJson']), 'codex/config.toml': toml_meaning(h['codexHome'] / 'config.toml')},
            'state': {'claude': _tree(h['claudeDir'], False), 'codex': _tree(h['codexHome'], False)}}


def _meaning_diff(name, before, after, copy) -> tuple:
    """(changes outside the copy, changes about the copy only) between two meanings of one file."""
    if before.get('state') != after.get('state'):
        return [f'{name}: {before.get("state")} -> {after.get("state")}'], []
    if before.get('state') != 'read':
        return ([f'{name}: its bytes changed and it cannot be read by meaning'] if before.get('sha') != after.get('sha') else []), []
    bad, about_copy = [], []
    for k in sorted(set(before['top']) | set(after['top'])):
        if before['top'].get(k) != after['top'].get(k):
            bad.append(f'{name}: « {k} » ' + ('added' if k not in before['top'] else 'removed' if k not in after['top'] else 'changed'))
    cp = _norm(copy)
    for k in sorted(set(before['projects']) | set(after['projects'])):
        if before['projects'].get(k) == after['projects'].get(k):
            continue
        what = 'added' if k not in before['projects'] else 'removed' if k not in after['projects'] else 'changed'
        (about_copy if (k == cp or k.startswith(cp + '\\')) else bad).append(f'{name}: the entry of a project folder {what}' + (' (the test copy)' if k == cp or k.startswith(cp + '\\') else ''))
    return bad, about_copy


def compare(before: dict, after: dict, copy) -> dict:
    """ok = the strict tier is byte-identical and the meaning tier differs at most by entries about the test copy."""
    changed = [f'{k}: ' + ('created' if before['strict'].get(k, 'absent') == 'absent' else 'deleted' if after['strict'].get(k, 'absent') == 'absent' else 'changed')
               for k in sorted(set(before['strict']) | set(after['strict'])) if before['strict'].get(k, 'absent') != after['strict'].get(k, 'absent')]
    about_copy = []
    for name in before['meaning']:
        bad, mine = _meaning_diff(name, before['meaning'][name], after['meaning'][name], copy)
        changed += bad; about_copy += mine
    state = {}
    for tool in ('claude', 'codex'):
        b, a = before['state'][tool], after['state'][tool]
        groups = {}
        for rel in sorted(set(b) | set(a)):
            if b.get(rel) == a.get(rel):
                continue
            g = groups.setdefault(rel.split('/')[0], {'created': 0, 'changed': 0, 'deleted': 0})
            g['created' if rel not in b else 'deleted' if rel not in a else 'changed'] += 1
        state[tool] = groups
    return {'ok': not changed, 'changed': changed, 'aboutTheCopy': about_copy, 'state': state}


# ---------------------------------------------------------------- the test copy
def git(folder, *args) -> subprocess.CompletedProcess:
    return subprocess.run(['git', '-C', str(folder), '-c', 'user.name=trial', '-c', 'user.email=trial@localhost', '-c', 'core.autocrlf=false',
                           '-c', 'commit.gpgsign=false', *args], capture_output=True, text=True, encoding='utf-8', errors='replace')


def repository_above(folder: pathlib.Path):
    """The first folder above `folder` (itself excluded) that holds a .git, or None."""
    for parent in pathlib.Path(folder).resolve().parents:
        if (parent / '.git').exists():
            return parent
    return None


def toplevel(folder):
    """The root of the repository `folder` is in, as git says it (the nearest .git above or at it), or None."""
    r = git(folder, 'rev-parse', '--show-toplevel')
    return pathlib.Path(r.stdout.strip()) if r.returncode == 0 and r.stdout.strip() else None


def make_copy(dest: pathlib.Path, source: pathlib.Path = SANDBOX_SITE) -> pathlib.Path:
    """A fresh copy of the sandbox site in `dest` (emptied first), outside this repository, as its own repository."""
    dest = pathlib.Path(dest)
    if _norm(dest) == _norm(ROOT) or _norm(dest).startswith(_norm(ROOT) + '\\'):
        raise RuntimeError(f'the test copy would be inside this repository ({ROOT}): an agent could reach its files')
    if _norm(ROOT).startswith(_norm(dest) + '\\'):
        raise RuntimeError('the test copy cannot be a folder that holds this repository')
    if dest.exists():
        marker = dest / '.browser-agent-trial'
        if not marker.exists() and any(dest.iterdir()):
            raise RuntimeError(f'{dest} exists and was not made by a trial: not emptied')
        shutil.rmtree(dest, onerror=lambda f, p, e: (os.chmod(p, 0o700), f(p)))
    shutil.copytree(source, dest)
    (dest / '.browser-agent-trial').write_text('Copie de test des essais avec un vrai agent (tests/chat/chat_qa_real_agents.py). Peut être supprimée.\n', encoding='utf-8', newline='\n')
    for a in (['init', '-q'], ['add', '-A'], ['commit', '-q', '-m', 'test copy']):
        r = git(dest, *a)
        if r.returncode != 0:
            raise RuntimeError(f'git {a[0]} in the test copy failed: {(r.stdout + r.stderr).strip()[:300]}')
    top = toplevel(dest)
    if top is None or _norm(top) != _norm(dest.resolve()):
        raise RuntimeError(f'the test copy is not its own repository (git says its root is {top})')
    return dest


def copy_changes(copy) -> list:
    """What differs in the copy from its commit: git's own list (« M styles/checkout.css »), sorted."""
    r = git(copy, 'status', '--porcelain', '--untracked-files=all')
    return sorted(l.rstrip() for l in r.stdout.splitlines() if l.strip())


# ---------------------------------------------------------------- the expected edit
def _rule(css: str, selector: str):
    """(start, end, body) of the first rule whose selector is exactly `selector`."""
    for m in re.finditer(r'([^{}]*)\{([^{}]*)\}', css):
        if re.sub(r'/\*.*?\*/', '', m.group(1), flags=re.S).strip() == selector:
            return m.start(2), m.end(2), m.group(2)
    return None


def _declarations(body: str) -> list:
    return [(p.strip().lower(), v.strip().lower()) for p, _, v in (d.partition(':') for d in re.sub(r'/\*.*?\*/', '', body, flags=re.S).split(';')) if p.strip()]


def check_edit(original: str, now: str) -> tuple:
    """(ok, why): `now` is `original` with `margin-left: auto` added to the .btn-primary rule and nothing else."""
    a, b = _rule(original, EDIT_SELECTOR), _rule(now, EDIT_SELECTOR)
    if not a or not b:
        return False, f'no {EDIT_SELECTOR} rule'
    if original[:a[0]] != now[:b[0]] or original[a[1]:] != now[b[1]:]:
        return False, 'the file changed outside the .btn-primary rule'
    before, after = _declarations(a[2]), _declarations(b[2])
    if EDIT_DECLARATION in before:
        return False, 'the original already had the declaration'
    if EDIT_DECLARATION not in after:
        return False, 'margin-left: auto is not in the .btn-primary rule'
    rest = [d for d in after if d != EDIT_DECLARATION]
    if rest != before:
        return False, 'other declarations of the rule changed: ' + str([d for d in after if d not in before and d != EDIT_DECLARATION] + [d for d in before if d not in after])[:200]
    return True, 'margin-left: auto added to .btn-primary, nothing else'


# ---------------------------------------------------------------- which permission card may be accepted
READ_COMMAND = re.compile(r'^(cat|type|get-content|gc|head|tail|sed\s+-n|rg|grep|findstr|select-string|ls|dir|get-childitem|gci|pwd|get-location|nl|wc|more)\b', re.I)
SHELL_WRAP = re.compile(r'^(?:"[^"]*(?:powershell|pwsh|bash|sh|cmd)(?:\.exe)?"|\S*(?:powershell|pwsh|bash|sh|cmd)(?:\.exe)?)\s+(?:-NoLogo\s+|-NoProfile\s+|-NonInteractive\s+|-l\s+)*(?:-Command|-c|-lc|/c)\s+(.*)$', re.I | re.S)


# Codex (codex-acp 2.6.0, read in its code): besides « Edit files » (worded « Codex veut modifier <fichier> » by the browser
# when the request names its file) and « Run command? », it may ask for « Additional sandbox permissions » — kind "other",
# its paths as locations, its text « Enable network access » / « <access> filesystem pattern … » / « … Codex filesystem
# scope … », its raw input {permissions: {fileSystem: {read, write, entries}, network: {enabled}}, cwd, environmentId}.
SANDBOX_TITLE = re.compile(r'additional sandbox permissions', re.I)
EDIT_WITHOUT_FILE = re.compile(r'^(edit files|make edits\??)$|\bdemande votre accord\b', re.I)
FILE_NAME = re.compile(r'[\w.\-]+\.(?:css|html?|jsx?|tsx?|mjs|cjs|json|md|py|toml|ya?ml|txt|sh|ps1|bat|cmd|exe)\b', re.I)
ABSOLUTE = re.compile(r'[A-Za-z]:[\\/][^\s"\'<>|,\]\}]*|\\\\[^\s"\'<>|,\]\}]+')


def _detail_lines(title, detail):
    return [l.strip() for l in (detail or '').splitlines() if l.strip() and l.strip() != title]


def _outside(text, copy):
    """The absolute paths named in `text` (JSON's doubled backslashes read as one) that are not the copy or inside it."""
    cp = _norm(copy)
    plain = (text or '').replace('\\\\', '\\')
    return [p for p in ABSOLUTE.findall(plain) if not (_norm(p) == cp or _norm(p).startswith(cp + '\\'))]


def _decide_sandbox(title, detail, copy) -> tuple:
    """Codex asks to widen its sandbox for the turn. Accepted only when what it asks can be READ and stays in the test copy:
    no network, no pattern or special scope, every path named inside the copy (and the copy itself named)."""
    lines = _detail_lines(title, detail); text = '\n'.join(lines)
    if not text:
        return 'refuse', 'sandbox permissions whose content could not be read'
    if re.search(r'enable network access|"network"\s*:\s*\{[^}]*"enabled"\s*:\s*true', text, re.I):
        return 'refuse', 'sandbox permissions that open the network'
    if re.search(r'filesystem pattern|glob_pattern|filesystem scope|"special"|full[- ]access|danger', text, re.I):
        return 'refuse', 'sandbox permissions wider than a folder: ' + text[:120]
    out = _outside(text, copy)
    if out:
        return 'refuse', 'sandbox permissions on a path outside the test copy: ' + out[0][:120]
    if _norm(copy) not in _norm(text.replace('\\\\', '\\')):
        return 'refuse', 'sandbox permissions that do not name the test copy: ' + text[:120]
    return 'allow', 'sandbox permissions limited to the test copy, without network'


def _decide_edit_by_detail(title, detail, copy) -> tuple:
    """An edit request that does not name its file in its title: accepted when its detail shows checkout.css and no other file."""
    text = '\n'.join(_detail_lines(title, detail))
    if not text:
        return 'refuse', 'an edit whose file could not be read: ' + title[:80]
    names = {n.lower() for n in FILE_NAME.findall(text)}
    if 'checkout.css' not in names:
        return 'refuse', 'an edit that does not show checkout.css: ' + ', '.join(sorted(names))[:120]
    if names - {'checkout.css'}:
        return 'refuse', 'an edit that shows another file: ' + ', '.join(sorted(names - {'checkout.css'}))[:120]
    out = _outside(text, copy)
    if out:
        return 'refuse', 'an edit on a path outside the test copy: ' + out[0][:120]
    return 'allow', 'the edit of checkout.css (read in the request\'s detail)'


def decide(title: str, detail: str, copy) -> tuple:
    """('allow' | 'refuse', why) for a permission card: its title (« Claude veut modifier checkout.css ») and the text of
    its detail view (a command: the title's line, then the command). Accepted: the edit of styles/checkout.css; a command
    that only reads and names no path outside the copy; Codex's sandbox permissions when they stay in the copy, without
    network. A trial asks for one line in one file: nothing else is needed."""
    t = (title or '').strip()
    if re.search(r'\bveut modifier\b', t) and re.search(r'(^|[\s/\\«"])checkout\.css(?![\w.])', t):
        return 'allow', 'the edit of checkout.css'
    if SANDBOX_TITLE.search(t):
        return _decide_sandbox(t, detail, copy)
    if EDIT_WITHOUT_FILE.search(t):
        return _decide_edit_by_detail(t, detail, copy)
    if not re.search(r'\bveut lancer une commande\b', t):
        return 'refuse', 'neither the edit of checkout.css nor a command that reads: ' + t[:120]
    lines = [l.strip() for l in (detail or '').splitlines() if l.strip() and l.strip() != t]
    if not lines:
        return 'refuse', 'a command whose text could not be read'
    if len(lines) > 1:
        return 'refuse', 'a command of several lines: ' + ' ⏎ '.join(lines)[:120]
    command = lines[0]
    for _ in range(2):   # powershell -Command "…", bash -lc '…'
        m = SHELL_WRAP.match(command)
        if not m:
            break
        command = m.group(1).strip()
        if len(command) >= 2 and command[0] == command[-1] and command[0] in '"\'':
            command = command[1:-1].strip()
    # only letters, digits, spaces and the few signs a file name, an option or a quoted pattern needs: no chaining (; & |),
    # no redirection (< >), no substitution ($ ` % ( )), no home (~), and never « .. »
    if not re.fullmatch(r'[\w\s.,:\\/\-="\'*+@\[\]]+', command) or re.search(r'\.\.', command):
        return 'refuse', 'a command that chains, redirects, substitutes or leaves the folder: ' + command[:120]
    if not READ_COMMAND.match(command):
        return 'refuse', 'a command that is not a plain read: ' + command[:120]
    cp = _norm(copy)
    for token in re.findall(r'[A-Za-z]:[\\/][^\s"\']*|\\\\[^\s"\']+|(?<![\w.-])/(?:[^\s"\']+)', command):
        if not token.startswith('/') or re.match(r'^/[a-zA-Z]/', token):   # an absolute Windows path (also in its /c/… form)
            win = re.sub(r'^/([a-zA-Z])/', lambda m: m.group(1) + ':\\', token)
            if not (_norm(win) == cp or _norm(win).startswith(cp + '\\')):
                return 'refuse', 'a command that names a path outside the test copy: ' + token[:120]
        else:
            return 'refuse', 'a command that names an absolute path: ' + token[:120]
    return 'allow', 'a command that only reads in the test copy: ' + command[:120]


# ---------------------------------------------------------------- preflight (read only)
def find_cli(name: str, env: dict):
    """Where the browser would find the user's CLI: PATH, then the installers' usual folders (src/agent-runtime.cpp, Detect)."""
    get = lambda n: next((v for k, v in env.items() if k.upper() == n), '')
    for folder in get('PATH').split(os.pathsep):
        p = pathlib.Path(folder.strip('"')) / (name + '.exe') if folder.strip('"') else None
        if p and p.is_file():
            return str(p)
    usual = []
    if name == 'claude' and get('USERPROFILE'):
        usual.append(pathlib.Path(get('USERPROFILE')) / '.local' / 'bin' / 'claude.exe')
    if get('LOCALAPPDATA'):
        if name == 'codex':
            usual.append(pathlib.Path(get('LOCALAPPDATA')) / 'Programs' / 'OpenAI' / 'Codex' / 'bin' / 'codex.exe')
        usual.append(pathlib.Path(get('LOCALAPPDATA')) / 'Microsoft' / 'WinGet' / 'Links' / (name + '.exe'))
    return next((str(p) for p in usual if p.is_file()), None)


def preflight() -> dict:
    """What a trial would use on this computer. Reads names and existence only; runs no CLI, contacts no account."""
    env = user_environment(); h = homes(env)
    return {'environment': {'variables': len(env), 'sessionVariablesInTheUsersOwnEnvironment': session_variables(env),
                            'sessionVariablesOfThisTerminalNotHandedOver': [n for n in session_variables(dict(os.environ)) if n not in env]},
            'claude': {'cliFound': find_cli('claude', env), 'configFolder': str(h['claudeDir']), 'signedInFilePresent': (h['claudeDir'] / '.credentials.json').is_file(),
                       'settingsPresent': (h['claudeDir'] / 'settings.json').is_file(), 'claudeJsonPresent': h['claudeJson'].is_file()},
            'codex': {'cliFound': find_cli('codex', env), 'configFolder': str(h['codexHome']), 'signedInFilePresent': (h['codexHome'] / 'auth.json').is_file(),
                      'configPresent': (h['codexHome'] / 'config.toml').is_file()},
            'desktopConfigPresent': h['desktopConfig'].is_file()}


if __name__ == '__main__':
    for _s in (sys.stdout, sys.stderr):
        try:
            _s.reconfigure(encoding='utf-8')
        except Exception:
            pass
    info = preflight()
    print(json.dumps(info, indent=2, ensure_ascii=False))
    snap = snapshot(homes(user_environment()))
    print(f"fingerprints: {len(snap['strict'])} configuration files hashed (strict), 2 read by meaning "
          f"({snap['meaning']['claude.json'].get('state')}, {snap['meaning']['codex/config.toml'].get('state')}), "
          f"{len(snap['state']['claude'])} + {len(snap['state']['codex'])} other files listed by name (state)")
