#!/usr/bin/env python3
"""Test hygiene: a test run leaves nothing heavy behind (26 Nov 2026: 54 GB of test copies, profiles and captures piled up
on C: in one day, until the disk ran low). Shared by the Python and PowerShell harnesses.

    sys.path.insert(0, str(ROOT / 'tests' / 'hygiene')); import hygiene
    hygiene.tidy(out, failed=bool(failures))     # at the end of a run, success OR failure (in a `finally`)
    hygiene.track(tempfile.mkdtemp(prefix='browser-'))   # a throwaway folder removed when the process ends
    hygiene.guard()                              # a loud warning when the test cache is over 10 GB

From PowerShell (tests/hygiene/hygiene.ps1 wraps it):  python tests/hygiene/hygiene.py tidy <folder> --failed 0|1
                                                       python tests/hygiene/hygiene.py remove <path>
                                                       python tests/hygiene/hygiene.py guard [--limit-gb 10]

tidy(folder, failed):
  - when the run failed: the evidence found in the folder — logs first (prototype.log, *.log, *.txt, *.json), then the
    newest screenshots — is zipped into <folder>/evidence.zip, capped at 40 MB (BROWSER_TEST_EVIDENCE_MB); what did not
    fit is named in the zip's MANIFEST.txt. Browser profiles (EBWebView, User Data, AppData…) and app copies (assets/)
    are never evidence;
  - then everything in the folder goes, except the reports: *.md anywhere, small *.json / *.txt / *.log / *.html at
    the folder's top level, evidence.zip, and the names passed in `keep`;
  - a junction or a symbolic link is never followed: the link itself is removed, what it points to is never touched
    (21 Nov: a recursive delete through a junction emptied the main checkout's toolchain);
  - a file still held by a closing browser is retried for a few seconds, then named as left behind;
  - only under THIS checkout's build/ folder or under %TEMP%: anything else (another worktree's build/ — each test
    cleans only what it made —, the repository, build/ itself, %TEMP% itself, the installed browser and its profile in
    %LOCALAPPDATA%\\browser, a drive) is refused;
  - BROWSER_TEST_KEEP=1 keeps everything (a person who wants to look at a run).

guard(): the test cache = this checkout's build/ test folders + the test folders of %TEMP% (browser-*, probe-*,
chat-panel-qa-*, sb-e2e-*, cc*.s, the agents' scratch folders %TEMP%\\claude\\*\\*\\scratchpad). Above 10 GB
(BROWSER_TEST_CACHE_LIMIT_GB) it prints a loud banner with the biggest folders and writes build/test-cache-alert.md
(read by the night report); under the limit that file is removed.

Windowless tests: python -I tests/hygiene/run_tests.py
"""
from __future__ import annotations

import argparse
import atexit
import fnmatch
import json
import os
import pathlib
import stat
import sys
import time
import zipfile

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
BUILD = ROOT / 'build'
MB = 1 << 20
GB = 1e9

KEEP_ENV = 'BROWSER_TEST_KEEP'
EVIDENCE_ENV = 'BROWSER_TEST_EVIDENCE_MB'
LIMIT_ENV = 'BROWSER_TEST_CACHE_LIMIT_GB'
EVIDENCE_NAME = 'evidence.zip'
ALERT_NAME = 'test-cache-alert.md'

REPORT_TOP = {'.json', '.txt', '.log', '.html', '.csv'}      # kept at the folder's top level when small
REPORT_TOP_MAX = 2 * MB
EVIDENCE_TEXT = {'.log', '.txt', '.json', '.md', '.html', '.csv', '.xml'}
EVIDENCE_IMAGE = {'.png', '.jpg', '.jpeg', '.bmp', '.gif', '.webp'}
TEXT_TAIL = 4 * MB          # a bigger log goes in by its end
# never evidence: browser profiles, app copies, sealed agent homes, toolchains
NOT_EVIDENCE = {'ebwebview', 'user data', 'appdata', 'assets', 'agent-home', 'home', 'deps', 'tools', 'node_modules', '.git',
                'lottie-backend', 'extensions', 'cache', 'code cache', 'gpucache', 'indexeddb', 'local storage',
                'service worker', 'session storage', 'blob_storage', 'shared_proto_db', 'webstorage', 'crashpad'}
# %TEMP% folders the tests make (counted by the guard)
TEMP_PATTERNS = ('browser-*', 'probe-*', 'chat-panel-qa-*', 'sb-e2e-*', 'cc*.s', 'hygiene-*')
KEEP_IN_BUILD = {'lottie-backend'}     # a dependency, not a test folder (and often a junction)


def _keep_everything() -> bool:
    return os.environ.get(KEEP_ENV, '').strip() not in ('', '0', 'no', 'false')


def _long(p) -> str:
    """Extended-length form: profiles of the engine go past MAX_PATH."""
    s = os.path.abspath(str(p))
    if s.startswith('\\\\?\\'):
        return s
    return '\\\\?\\UNC\\' + s[2:] if s.startswith('\\\\') else '\\\\?\\' + s


def _short(s: str) -> str:
    return s[8:] if s.startswith('\\\\?\\UNC\\') else s[4:] if s.startswith('\\\\?\\') else s


def _is_link(st) -> bool:
    return bool(getattr(st, 'st_file_attributes', 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT) or stat.S_ISLNK(st.st_mode)


def _norm(p) -> str:
    return os.path.normcase(os.path.abspath(str(p))).rstrip('\\/')


def _temp_dirs() -> list:
    out = []
    for v in ('TEMP', 'TMP'):
        if os.environ.get(v):
            out.append(_norm(os.environ[v]))
    import tempfile
    out.append(_norm(tempfile.gettempdir()))
    return sorted(set(out))


def refusal(path) -> str:
    """Why `path` may not be deleted ('' = it may): only strictly inside build/ or %TEMP%, never one of the protected
    places, never a link."""
    p = _norm(path)
    if len(p) <= 3:
        return 'a drive'
    protected = [_norm(ROOT), _norm(BUILD), _norm(pathlib.Path.home())] + _temp_dirs()
    if os.environ.get('LOCALAPPDATA'):
        protected += [_norm(os.environ['LOCALAPPDATA']), _norm(os.path.join(os.environ['LOCALAPPDATA'], 'browser'))]
        if p == protected[-1] or p.startswith(protected[-1] + os.sep):
            return 'the installed browser and its profile'
    if p in protected:
        return 'a protected folder itself'
    inside = [b for b in [_norm(BUILD)] + _temp_dirs() if p.startswith(b + os.sep)]
    if not inside:
        return f'outside {BUILD} and %TEMP%'
    if p.startswith(_norm(BUILD) + os.sep):
        first = p[len(_norm(BUILD)) + 1:].split(os.sep)[0]
        if first in KEEP_IN_BUILD:
            return 'build/lottie-backend (a dependency)'
    try:
        if _is_link(os.lstat(p)):
            return ''   # a link itself may go (its target never does): handled by _purge
    except OSError:
        pass
    return ''


class _Purge:
    def __init__(self):
        self.freed = 0
        self.left = []      # (path, why)
        self.links = 0

    def file(self, path: str, size: int):
        try:
            os.remove(path)
        except PermissionError:
            try:
                os.chmod(path, stat.S_IWRITE)
                os.remove(path)
            except OSError as e:
                self.left.append((path, e.__class__.__name__)); return
        except FileNotFoundError:
            return
        except OSError as e:
            self.left.append((path, e.__class__.__name__)); return
        self.freed += size

    def link(self, path: str, st):
        """The link itself; its target is never opened."""
        try:
            if stat.S_ISDIR(st.st_mode) or (getattr(st, 'st_file_attributes', 0) & stat.FILE_ATTRIBUTE_DIRECTORY):
                os.rmdir(path)    # RemoveDirectoryW on a junction / directory link removes the link only
            else:
                os.unlink(path)
            self.links += 1
        except OSError as e:
            self.left.append((path, 'link: ' + e.__class__.__name__))

    def tree(self, d: str, keep=None, depth=0):
        """Everything under d, except what keep(entry, st, depth) says; never through a link."""
        try:
            entries = list(os.scandir(d))
        except FileNotFoundError:
            return
        except OSError as e:
            self.left.append((d, e.__class__.__name__)); return
        for e in entries:
            try:
                st = e.stat(follow_symlinks=False)
            except OSError:
                continue
            if keep and keep(e, st, depth):
                continue
            if _is_link(st):
                self.link(e.path, st)
            elif stat.S_ISDIR(st.st_mode):
                self.tree(e.path, keep, depth + 1)
                try:
                    os.rmdir(e.path)
                except OSError:
                    pass      # something kept inside, or left behind (named by its file)
            else:
                self.file(e.path, st.st_size)


def _retry(fn, wait: float):
    """Runs fn() -> _Purge until nothing is left behind or `wait` seconds have passed (a browser that is closing)."""
    p = fn(); total = p.freed; links = p.links
    end = time.time() + wait
    while p.left and time.time() < end:
        time.sleep(0.5)
        p = fn(); total += p.freed; links += p.links
    p.freed, p.links = total, links
    return p


def remove(path, wait: float = 10.0) -> dict:
    """Deletes a throwaway folder or file (a temp profile, a portable copy) — never through a link."""
    if _keep_everything():
        return {'path': str(path), 'kept': f'{KEEP_ENV}=1', 'freed': 0, 'left': []}
    why = refusal(path)
    if why:
        return {'path': str(path), 'refused': why, 'freed': 0, 'left': []}
    lp = _long(path)
    if not os.path.lexists(lp):
        return {'path': str(path), 'freed': 0, 'left': []}

    def once():
        p = _Purge()
        try:
            s = os.lstat(lp)
        except FileNotFoundError:
            return p
        if _is_link(s):
            p.link(lp, s)
        elif stat.S_ISDIR(s.st_mode):
            p.tree(lp)
            try:
                os.rmdir(lp)
            except FileNotFoundError:
                pass
            except OSError as e:
                if not p.left:
                    p.left.append((lp, e.__class__.__name__))
        else:
            p.file(lp, s.st_size)
        return p
    p = _retry(once, wait)
    return {'path': str(path), 'freed': p.freed, 'left': [(_short(a), b) for a, b in p.left], 'links': p.links}


# ---------------------------------------------------------------- evidence
def _evidence_candidates(root: str):
    texts, images = [], []
    stack = [(root, 0)]
    while stack:
        d, depth = stack.pop()
        try:
            entries = list(os.scandir(d))
        except OSError:
            continue
        for e in entries:
            try:
                st = e.stat(follow_symlinks=False)
            except OSError:
                continue
            if _is_link(st):
                continue
            if stat.S_ISDIR(st.st_mode):
                if e.name.lower() not in NOT_EVIDENCE:
                    stack.append((e.path, depth + 1))
                continue
            ext = os.path.splitext(e.name)[1].lower()
            if e.name.endswith(EVIDENCE_NAME):
                continue
            if ext in EVIDENCE_TEXT:
                texts.append((e.path, st))
            elif ext in EVIDENCE_IMAGE:
                images.append((e.path, st))
    # the browser's own log first, then the other logs (newest first), the small reports (smallest first), the newest
    # screenshots, and last the big data files
    def rank(x):
        name = os.path.basename(x[0]).lower()
        if name == 'prototype.log':
            return (0, -x[1].st_mtime)
        if name.endswith(('.log', '.txt')):
            return (1, -x[1].st_mtime)
        return (2, x[1].st_size) if x[1].st_size <= MB else (4, x[1].st_size)
    order = [(rank(t), t) for t in texts] + [((3, -i[1].st_mtime), i) for i in images]
    order.sort(key=lambda x: x[0])
    return [t for _, t in order]


def zip_evidence(folder, cap_mb: float | None = None) -> dict:
    """<folder>/evidence.zip: logs then the newest screenshots, at most cap_mb (compressed); MANIFEST.txt names the rest."""
    cap = int((cap_mb if cap_mb is not None else float(os.environ.get(EVIDENCE_ENV) or 40)) * MB)
    root = _long(folder)
    candidates = _evidence_candidates(root)
    dest = os.path.join(root, EVIDENCE_NAME)
    added, skipped = [], []
    if not candidates:
        return {'zip': None, 'added': 0, 'skipped': 0}
    with open(dest, 'wb') as raw, zipfile.ZipFile(raw, 'w', zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        for path, st in candidates:
            arc = os.path.relpath(path, root).replace(os.sep, '/')
            image = os.path.splitext(path)[1].lower() in EVIDENCE_IMAGE
            room = cap - raw.tell() - 4096          # a zip entry's own headers
            # an image is already compressed: it goes in whole or not at all; a text goes in whole, or by its end (the
            # last lines of a log say what failed) when it is bigger than 4 MB or than the room left
            if (image and st.st_size > room) or (not image and room < 16 * 1024):
                skipped.append(arc); continue
            try:
                take = min(st.st_size, TEXT_TAIL, room)
                if not image and take < st.st_size:
                    with open(path, 'rb') as f:
                        f.seek(st.st_size - take)
                        z.writestr(arc + '.tail', f.read())
                else:
                    z.write(path, arc)
                added.append(arc)
            except OSError:
                skipped.append(arc + ' (unreadable)')
        z.writestr('MANIFEST.txt', 'Evidence of a failed run (tests/hygiene/hygiene.py), capped at %d MB.\n\nIn the zip:\n%s\n\nLeft out (over the cap):\n%s\n'
                   % (cap // MB, '\n'.join(added) or '(none)', '\n'.join(skipped) or '(none)'))
    return {'zip': _short(dest), 'added': len(added), 'skipped': len(skipped), 'bytes': os.path.getsize(dest)}


# ---------------------------------------------------------------- tidy
def tidy(folder, failed: bool, keep=(), wait: float = 10.0, cap_mb: float | None = None, quiet: bool = False) -> dict:
    """End of a run: evidence zipped when it failed, then only the reports stay (see the module's doc)."""
    folder = pathlib.Path(folder)
    res = {'folder': str(folder), 'failed': bool(failed), 'freed': 0, 'left': [], 'evidence': None}
    if _keep_everything():
        res['kept'] = f'{KEEP_ENV}=1'
        _say(quiet, f'hygiene: {folder} kept ({KEEP_ENV}=1)')
        return res
    why = refusal(folder)
    if why:
        res['refused'] = why
        _say(quiet, f'hygiene: {folder} NOT cleaned — {why}')
        return res
    if not os.path.isdir(_long(folder)):
        return res
    try:
        if _is_link(os.lstat(_long(folder))):
            res['refused'] = 'the folder is a link'
            _say(quiet, f'hygiene: {folder} NOT cleaned — it is a link'); return res
    except OSError:
        pass
    if failed:
        try:
            res['evidence'] = zip_evidence(folder, cap_mb)
        except OSError as e:
            res['evidence'] = {'zip': None, 'error': repr(e)}
    keep_names = {k.lower() for k in keep}
    base = _long(folder)

    def keeper(e, st, depth):
        name = e.name.lower()
        if depth == 0 and (name in keep_names or any(fnmatch.fnmatch(name, k) for k in keep_names) or name.endswith(EVIDENCE_NAME)):
            return True
        if _is_link(st) or stat.S_ISDIR(st.st_mode):
            return False
        ext = os.path.splitext(name)[1]
        if ext == '.md' and st.st_size <= REPORT_TOP_MAX:   # a report, wherever it is — not a page of an app copy or a profile
            return not ({s.lower() for s in os.path.relpath(e.path, base).split(os.sep)[:-1]} & NOT_EVIDENCE)
        return depth == 0 and ext in REPORT_TOP and st.st_size <= REPORT_TOP_MAX

    def once():
        p = _Purge(); p.tree(_long(folder), keeper); return p
    p = _retry(once, wait)
    res['freed'] = p.freed
    res['left'] = [(_short(a), b) for a, b in p.left]
    ev = res['evidence'] or {}
    _say(quiet, f"hygiene: {folder} — {p.freed / GB:.2f} GB freed" +
         (f", evidence {os.path.basename(ev['zip'])} ({ev['bytes'] / MB:.1f} MB, {ev['added']} file(s))" if ev.get('zip') else '') +
         (f", {len(p.left)} item(s) left behind (still open): {res['left'][0][0]}" if p.left else ''))
    return res


def discard(folder, failed: bool, evidence_to=None, wait: float = 10.0, cap_mb: float | None = None, quiet: bool = False) -> dict:
    """A throwaway folder (a copy of the app with its profile, a sealed home): when the run failed, its evidence is zipped
    into <evidence_to>/<folder name>-evidence.zip first (evidence_to: a report folder that stays); then the whole folder
    goes."""
    folder = pathlib.Path(folder)
    res = {'folder': str(folder), 'failed': bool(failed), 'evidence': None}
    if _keep_everything():
        res['kept'] = f'{KEEP_ENV}=1'; return res
    why = refusal(folder)
    if why:
        res['refused'] = why
        _say(quiet, f'hygiene: {folder} NOT removed — {why}'); return res
    if failed and evidence_to and os.path.isdir(_long(folder)):
        try:
            z = zip_evidence(folder, cap_mb)
            if z.get('zip'):
                dest = pathlib.Path(evidence_to); dest.mkdir(parents=True, exist_ok=True)
                target = dest / f'{folder.name}-{EVIDENCE_NAME}'
                os.replace(_long(z['zip']), _long(target))
                res['evidence'] = dict(z, zip=str(target))
        except OSError as e:
            res['evidence'] = {'zip': None, 'error': repr(e)}
    r = remove(folder, wait)
    res.update(freed=r.get('freed', 0), left=r.get('left', []))
    ev = res['evidence'] or {}
    _say(quiet, f"hygiene: {folder} removed — {res['freed'] / GB:.2f} GB freed" +
         (f", evidence in {ev['zip']}" if ev.get('zip') else '') +
         (f", {len(res['left'])} item(s) left behind (still open)" if res['left'] else ''))
    return res


def crashed() -> bool:
    """In a `finally`: True when an exception is on its way out (a SystemExit with code 0 is not one)."""
    t, v, _ = sys.exc_info()
    if t is None:
        return False
    if issubclass(t, SystemExit):
        return getattr(v, 'code', 1) not in (0, None)
    return True


def sweep_stale(prefixes, hours: float = 12.0, temp=None, quiet: bool = False) -> list:
    """%TEMP% folders of a harness (named <prefix>…) that nothing touched for `hours`: left by a run that stopped early.
    A run still going (another worker's) is younger than that and is never touched."""
    temp = pathlib.Path(temp) if temp else pathlib.Path(os.environ.get('TEMP') or os.environ.get('TMP') or '.')
    out = []
    if _keep_everything() or not temp.is_dir():
        return out
    limit = time.time() - hours * 3600
    for e in os.scandir(temp):
        if not any(p and e.name.startswith(p) and e.name != p for p in prefixes):
            continue
        try:
            st = e.stat(follow_symlinks=False)
        except OSError:
            continue
        if _is_link(st):
            continue
        if stat.S_ISDIR(st.st_mode):
            _, newest, ok = _size(_long(e.path), time.time() + 30)
            newest = max(newest, st.st_mtime)
        else:
            newest, ok = st.st_mtime, True
        if not ok or newest > limit:     # still in use, or too big to be sure in 30 s: left alone
            continue
        r = remove(e.path)
        out.append(r)
        _say(quiet, f"hygiene: stale {e.name} (untouched for {hours:g} h) removed — {r.get('freed', 0) / GB:.2f} GB")
    return out


def _say(quiet, line):
    if not quiet:
        print(line, flush=True)


# ---------------------------------------------------------------- throwaway folders of this process
_tracked: list = []


def track(path):
    """`path` (a temp profile, a portable copy) is removed when this process ends, whatever happened."""
    p = pathlib.Path(path)
    if p not in _tracked:
        _tracked.append(p)
    return p


def finish(quiet: bool = True) -> list:
    """Removes the tracked paths now (also run at exit)."""
    out = []
    while _tracked:
        out.append(remove(_tracked.pop(), wait=5.0))
    if not quiet:
        for r in out:
            print('hygiene:', r, flush=True)
    return out


atexit.register(finish)


# ---------------------------------------------------------------- the size guard
def _size(path: str, deadline: float):
    total = 0; newest = 0.0; stack = [path]
    while stack:
        if time.time() > deadline:
            return total, newest, False
        d = stack.pop()
        try:
            entries = list(os.scandir(d))
        except OSError:
            continue
        for e in entries:
            try:
                st = e.stat(follow_symlinks=False)
            except OSError:
                continue
            if _is_link(st):
                continue
            newest = max(newest, st.st_mtime)
            if stat.S_ISDIR(st.st_mode):
                stack.append(e.path)
            else:
                total += st.st_size
    return total, newest, True


def cache_report(root=None, temp=None, budget_s: float = 90.0) -> dict:
    """Sizes of the test cache: build/ test folders (lottie-backend excluded), the tests' %TEMP% folders and the agents'
    scratch folders. Stops after budget_s seconds (then `complete` is False and the total is a lower bound)."""
    root = pathlib.Path(root) if root else ROOT
    temp = pathlib.Path(temp) if temp else pathlib.Path(os.environ.get('TEMP') or os.environ.get('TMP') or '.')
    deadline = time.time() + budget_s
    rows = []

    def add(kind, p):
        try:
            st = os.lstat(p)
        except OSError:
            return
        if _is_link(st):
            return
        if stat.S_ISDIR(st.st_mode):
            size, newest, ok = _size(_long(p), deadline)
        else:
            size, newest, ok = st.st_size, st.st_mtime, True
        rows.append({'kind': kind, 'path': str(p), 'bytes': size, 'newest': newest, 'complete': ok})

    build = root / 'build'
    if build.is_dir():
        for e in sorted(os.scandir(build), key=lambda e: e.name):
            if e.name.lower() in KEEP_IN_BUILD or e.name == ALERT_NAME:
                continue
            add('build', pathlib.Path(e.path))
    if temp.is_dir():
        for e in os.scandir(temp):
            if any(fnmatch.fnmatch(e.name.lower(), pat) for pat in TEMP_PATTERNS):
                add('temp', pathlib.Path(e.path))
        claude = temp / 'claude'
        if claude.is_dir():
            for scratch in claude.glob('*/*/scratchpad'):   # one row per agent session: its copies are spread over many folders
                add('scratch', scratch)
    rows.sort(key=lambda r: -r['bytes'])
    total = sum(r['bytes'] for r in rows)
    return {'bytes': total, 'complete': all(r['complete'] for r in rows) and time.time() <= deadline, 'rows': rows,
            'byKind': {k: sum(r['bytes'] for r in rows if r['kind'] == k) for k in ('build', 'temp', 'scratch')}}


def guard(root=None, temp=None, limit_gb: float | None = None, budget_s: float = 90.0, quiet: bool = False) -> dict:
    """The size guard: above the limit, a loud banner and build/test-cache-alert.md; under it, that file is removed."""
    limit = float(limit_gb if limit_gb is not None else (os.environ.get(LIMIT_ENV) or 10))
    root = pathlib.Path(root) if root else ROOT
    rep = cache_report(root, temp, budget_s)
    rep['limitGb'] = limit
    rep['over'] = rep['bytes'] > limit * GB
    alert = root / 'build' / ALERT_NAME
    gb = rep['bytes'] / GB
    rep['line'] = (f"Cache de tests : {gb:.1f} Go{'' if rep['complete'] else ' (au moins)'} pour une limite de {limit:g} Go"
                   f" (build/ {rep['byKind']['build'] / GB:.1f} Go, %TEMP% {rep['byKind']['temp'] / GB:.1f} Go,"
                   f" scratch des agents {rep['byKind']['scratch'] / GB:.1f} Go)")
    if not rep['over']:
        try:
            alert.unlink()
        except OSError:
            pass
        _say(quiet, 'hygiene: ' + rep['line'] + ' — OK')
        return rep
    top = rep['rows'][:10]
    when = lambda t: time.strftime('%d/%m %H:%M', time.localtime(t)) if t else '?'
    bar = '!' * 100
    lines = [bar, f"!!  TEST CACHE TOO BIG: {gb:.1f} GB{'' if rep['complete'] else ' (at least)'} — limit {limit:g} GB"
             f" (BROWSER_TEST_CACHE_LIMIT_GB)", '!!  biggest folders:']
    lines += [f"!!    {r['bytes'] / GB:7.2f} GB  {when(r['newest'])}  {r['path']}" for r in top]
    lines += ['!!  finished runs: python tests/hygiene/hygiene.py tidy <folder> --failed 0 (keeps the reports);'
              ' never a folder a running test or worker still uses', bar]
    if not quiet:
        streams = [sys.stdout] + ([sys.stderr] if getattr(sys.stderr, 'isatty', lambda: False)() else [])
        for stream in streams:
            try:
                print('\n'.join(lines), file=stream, flush=True)
            except Exception:
                pass
    md = ['# Alerte : cache de tests trop gros', '',
          f"Mesuré le {time.strftime('%d/%m/%Y à %H:%M')} par tests/hygiene/hygiene.py (garde de taille).", '',
          f"**{rep['line']}.**", '', '| Taille | Dernière écriture | Dossier |', '|---|---|---|']
    md += [f"| {r['bytes'] / GB:.2f} Go | {when(r['newest'])} | `{r['path']}` |" for r in top]
    md += ['', 'À mentionner dans le rapport de nuit. Nettoyer les passages finis :',
           '`python tests/hygiene/hygiene.py tidy <dossier> --failed 0` (garde les rapports), jamais un dossier encore utilisé.', '']
    try:
        alert.parent.mkdir(parents=True, exist_ok=True)
        alert.write_text('\n'.join(md), encoding='utf-8')
        rep['alertFile'] = str(alert)
    except OSError:
        pass
    return rep


# ---------------------------------------------------------------- command line (PowerShell harnesses)
def main(argv=None) -> int:
    for s in (sys.stdout, sys.stderr):
        try:
            s.reconfigure(encoding='utf-8')
        except Exception:
            pass
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    t = sub.add_parser('tidy'); t.add_argument('folder'); t.add_argument('--failed', default='0'); t.add_argument('--keep', nargs='*', default=[])
    t.add_argument('--cap-mb', type=float, default=None)
    r = sub.add_parser('remove'); r.add_argument('paths', nargs='+')
    s = sub.add_parser('sweep'); s.add_argument('--prefix', nargs='+', required=True); s.add_argument('--hours', type=float, default=12.0)
    g = sub.add_parser('guard'); g.add_argument('--limit-gb', type=float, default=None); g.add_argument('--root', default=None)
    g.add_argument('--json', action='store_true')
    a = ap.parse_args(argv)
    if a.cmd == 'tidy':
        res = tidy(a.folder, a.failed not in ('0', 'false', 'False', ''), keep=a.keep, cap_mb=a.cap_mb)
        return 2 if res.get('refused') else 0
    if a.cmd == 'remove':
        bad = 0
        for p in a.paths:
            res = remove(p)
            if res.get('refused'):
                print(f'hygiene: {p} NOT removed — {res["refused"]}', flush=True); bad += 1
            elif res['left']:
                print(f'hygiene: {p} — {len(res["left"])} item(s) left behind (still open)', flush=True)
        return 2 if bad else 0
    if a.cmd == 'sweep':
        sweep_stale(a.prefix, a.hours)
        return 0
    rep = guard(a.root, limit_gb=a.limit_gb)
    if a.json:
        print(json.dumps({k: v for k, v in rep.items() if k != 'rows'}, ensure_ascii=False))
    return 0


if __name__ == '__main__':
    sys.exit(main())
