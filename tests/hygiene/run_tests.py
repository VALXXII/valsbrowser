#!/usr/bin/env python3
"""Windowless tests of the test hygiene (tests/hygiene/hygiene.py and its PowerShell wrapper hygiene.ps1).

    python -I tests/hygiene/run_tests.py

  - tidy after a success: app copies, profiles (past MAX_PATH too), downloads, screenshots and read-only files go; the
    reports stay (*.md anywhere but in a copy / profile, small top-level *.json / *.txt / *.log);
  - tidy after a failure: evidence.zip holds the browser's log first, the other logs, then the newest screenshots, within
    the cap; a profile's own logs and an app copy's pages are never evidence; MANIFEST.txt names what was left out;
  - a junction inside the folder: the link goes, its target (with its file) is untouched; a junction as the folder: refused;
  - refused: the repository, build/ itself, %TEMP% itself, the home folder, a drive, the installed browser's folder,
    build/lottie-backend, anything outside build/ and %TEMP% â€” and nothing is deleted there;
  - BROWSER_TEST_KEEP=1 keeps everything;
  - a file still held open is named as left behind (the rest goes), then goes once closed; one closed during the wait goes;
  - track(): a folder removed when its process ends, after an exit code or an uncaught exception;
  - the size guard: build/ (lottie-backend excluded), the tests' %TEMP% folders and the agents' scratch folders counted;
    over the limit: banner + build/test-cache-alert.md; under it: that file removed;
  - the command line and the PowerShell wrapper (Invoke-TestTidy, Remove-TestTemp, Test-TestCache);
  - every heavy harness calls the hygiene (static check of the files named in HARNESSES).
Everything happens under build/hygiene-test and %TEMP%/hygiene-test-<pid>; nothing else is touched. Exit 0 = all passed.
"""
from __future__ import annotations

import _winapi
import io
import json
import os
import pathlib
import shutil
import subprocess
import sys
import threading
import time
import zipfile

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
import hygiene as H   # noqa: E402

NO_WINDOW = 0x08000000
OUT = ROOT / 'build' / 'hygiene-test'
TMP = pathlib.Path(os.environ['TEMP']) / f'hygiene-test-{os.getpid()}'
MB = 1 << 20
failures: list = []
checks = 0

# the heavy harnesses (owner's list, 26 Nov 2026) and what each must call
HARNESSES = {
    'tests/annotation-general/run.py': ['hygiene.guard(', 'hygiene.discard(', "env['BROWSER_TEST_GENERAL'] = '1'", "data.get('testCache'"],
    'tests/update-integration/run_all.py': ['hygiene.guard('],
    'tests/chat/chat_qa.py': ['def tidy(', 'hygiene.discard(APP', 'hygiene.discard(WORK', "BROWSER_TEST_GENERAL"],
    'tests/chat/chat_qa_run.py': ['C.tidy('],
    'tests/chat/final/qa_final.py': ['C.tidy('],
    'tests/focus/annotation_focus_journey.py': ['C.tidy('],
    'tests/downloads/held_download_e2e.py': ['hygiene.tidy('],
    'tests/downloads/download_navigation_e2e.py': ['hygiene.tidy('],
    'tests/downloads/download_engine_probe.py': ['hygiene.tidy('],
    'tests/downloads/morph_flash_qa.py': ['hygiene.tidy('],
    'tests/e2e/about_entry_e2e.py': ['hygiene.tidy('],
    'tests/e2e/release_notes_e2e.py': ['hygiene.tidy('],
    'tests/e2e/fullscreen_steps.py': ['hygiene.discard(', 'hygiene.tidy('],
    'tests/e2e/fullscreen_e2e.py': ['hygiene.discard('],
    'tests/e2e/taskbar_identity_e2e.py': ['hygiene.tidy('],
    'tests/e2e/adblock_update_e2e.py': ['hygiene.tidy('],
    'tests/e2e/address_selection_e2e.ps1': ['hygiene.ps1', 'Remove-StaleTestTemp'],
    'tests/e2e/bookmark_rename_e2e.ps1': ['hygiene.ps1', 'Remove-StaleTestTemp'],
    'tests/e2e/profiles_switch_e2e.ps1': ['hygiene.ps1', 'Remove-StaleTestTemp'],
    'tests/print/print_qa.py': ['hygiene.tidy('],
    'tests/focus/edge_zone_slot.py': ['hygiene.discard('],
    'tests/focus/banner_shortcut_qa.py': ['hygiene.tidy('],
    'tests/setup/e2e_real.py': ['hygiene.remove('],
    'tests/update-integration/e2e_install.py': ['hygiene.tidy('],
}


def check(ok, label, detail=''):
    global checks
    checks += 1
    if not ok:
        failures.append(label)
        print(f'FAIL {label}' + (f' â€” {detail}' if detail else ''), flush=True)
    return bool(ok)


def write(p: pathlib.Path, data=b'x', size=None):
    p.parent.mkdir(parents=True, exist_ok=True)
    if size is not None:
        data = os.urandom(size)
    with open(H._long(p), 'wb') as f:
        f.write(data if isinstance(data, bytes) else data.encode('utf-8'))
    return p


def exists(p) -> bool:
    return os.path.lexists(H._long(p))


def fresh(folder: pathlib.Path):
    if exists(folder):
        H.remove(folder)
        if exists(folder):
            shutil.rmtree(H._long(folder))
    folder.mkdir(parents=True)


def make_run(folder: pathlib.Path):
    """A finished run as the e2e harnesses leave it: reports, an app copy with its profile, downloads, screenshots."""
    fresh(folder)
    write(folder / 'result.json', json.dumps({'failures': []}))
    write(folder / 'report.md', '# report')
    write(folder / 'run.log', 'FAIL something\n')
    write(folder / 'big.json', size=3 * MB)                       # over the size of a report: goes
    app = folder / 'case1' / 'app'
    write(app / 'browser.exe', size=MB)
    write(app / 'assets' / 'page.js', 'x')
    write(app / 'assets' / 'README.md', 'an app copy page, not a report')
    write(app / 'prototype.log', 'BROWSER LOG\n')
    write(app / 'EBWebView' / 'Default' / 'Local Storage' / 'leveldb' / '000003.log', 'profile log, never evidence')
    deep = app / 'EBWebView' / 'Default' / 'Service Worker' / ('d' * 60) / ('e' * 60) / ('f' * 60) / ('g' * 60) / 'x.bin'
    write(deep, size=1000)                                         # past MAX_PATH
    write(folder / 'case1' / 'downloads' / 'held.exe', size=2 * MB)
    write(folder / 'case1' / 'notes.md', 'case notes')
    ro = write(app / 'readonly.bin', size=1000)
    os.chmod(H._long(ro), 0o444)
    write(folder / 'shots' / 'a.png', size=MB)
    time.sleep(0.05)
    write(folder / 'shots' / 'b.png', size=MB)                     # newest
    return deep


def junction(link: pathlib.Path, target: pathlib.Path):
    link.parent.mkdir(parents=True, exist_ok=True)
    _winapi.CreateJunction(str(target), str(link))


def test_tidy_success():
    run = OUT / 'success'
    deep = make_run(run)
    r = H.tidy(run, failed=False, quiet=True)
    check(not r.get('refused'), 'success: not refused', r.get('refused', ''))
    for keep in ('result.json', 'report.md', 'run.log', 'case1/notes.md'):
        check(exists(run / keep), f'success: report kept: {keep}')
    for gone in ('big.json', 'case1/app', 'case1/downloads', 'shots', 'case1/app/assets/README.md'):
        check(not exists(run / gone), f'success: removed: {gone}')
    check(not exists(deep), 'success: a profile file past MAX_PATH removed')
    check(not exists(run / H.EVIDENCE_NAME), 'success: no evidence.zip')
    check(r['freed'] >= 7 * MB and not r['left'], 'success: freed counted, nothing left behind', f"{r['freed']} {r['left']}")


def test_tidy_failure():
    run = OUT / 'failure'
    make_run(run)
    r = H.tidy(run, failed=True, cap_mb=2, quiet=True)
    z = run / H.EVIDENCE_NAME
    if not check(exists(z), 'failure: evidence.zip written', json.dumps(r, default=str)):
        return
    with zipfile.ZipFile(z) as f:
        names = f.namelist()
        manifest = f.read('MANIFEST.txt').decode('utf-8')
    check(names[0] == 'case1/app/prototype.log', "failure: the browser's log comes first", str(names[:3]))
    for want in ('run.log', 'result.json', 'report.md', 'case1/notes.md', 'shots/b.png'):
        check(want in names, f'failure: in the evidence: {want}', str(names))
    check('shots/a.png' not in names and 'shots/a.png' in manifest.split('Left out')[1], 'failure: the older screenshot over the cap is left out and named')
    check(not any('EBWebView' in n or 'assets/' in n for n in names), "failure: no profile log nor app page in the evidence", str(names))
    check(os.path.getsize(z) <= 2 * MB + 64 * 1024, 'failure: evidence within the cap', str(os.path.getsize(z)))
    check(not exists(run / 'case1' / 'app') and not exists(run / 'shots'), 'failure: the copies and screenshots are gone after zipping')
    check(exists(run / 'result.json') and exists(run / 'report.md'), 'failure: reports kept')


def test_big_log_tail():
    run = OUT / 'bigLog'
    fresh(run)
    write(run / 'huge.log', b'A' * (H.TEXT_TAIL + MB) + b'THE END')
    H.tidy(run, failed=True, quiet=True)
    with zipfile.ZipFile(run / H.EVIDENCE_NAME) as f:
        data = f.read('huge.log.tail')
    check(len(data) == H.TEXT_TAIL and data.endswith(b'THE END'), 'evidence: a log bigger than 4 MB goes in by its end')


def test_junctions():
    run = OUT / 'junction'
    fresh(run)
    target = TMP / 'junction-target'
    fresh(target)
    write(target / 'sentinel.txt', 'must survive')
    write(target / 'sub' / 'deep.bin', size=100)
    junction(run / 'case' / 'tools-link', target)
    write(run / 'case' / 'big.bin', size=MB)
    r = H.tidy(run, failed=False, quiet=True)
    check(not exists(run / 'case' / 'tools-link'), 'junction: the link inside the folder is removed', json.dumps(r, default=str))
    check((target / 'sentinel.txt').exists() and (target / 'sub' / 'deep.bin').exists(), 'junction: its target is untouched')
    # the folder itself is a junction: refused
    link = OUT / 'junction-as-folder'
    if exists(link):
        os.rmdir(H._long(link))
    junction(link, target)
    r = H.tidy(link, failed=False, quiet=True)
    check(r.get('refused') and (target / 'sentinel.txt').exists(), 'junction: a folder that is a link is refused', str(r))
    r = H.remove(link)
    check(not exists(link) and (target / 'sentinel.txt').exists() and r.get('links') == 1, 'junction: remove() of a link removes the link only', str(r))


def test_refusals():
    sentinel = OUT / 'refusal-sentinel.txt'
    write(sentinel, 'stays')
    local = os.environ.get('LOCALAPPDATA', '')
    cases = {'the repository': ROOT, 'build/ itself': ROOT / 'build', 'a drive': pathlib.Path('C:\\'),
             '%TEMP% itself': pathlib.Path(os.environ['TEMP']), 'the home folder': pathlib.Path.home(),
             'build/lottie-backend': ROOT / 'build' / 'lottie-backend', 'outside build/ and %TEMP%': HERE,
             "another worktree's build/": ROOT.parent / 'another-worktree' / 'build' / 'fh-e2e'}
    if local:
        cases['the installed browser'] = pathlib.Path(local) / 'browser' / 'versions'
    for label, p in cases.items():
        why = H.refusal(p)
        check(bool(why), f'refused: {label}', str(p))
    r = H.tidy(HERE, failed=False, quiet=True)
    check(r.get('refused') and (HERE / 'hygiene.py').exists() and (HERE / 'run_tests.py').exists(), 'refused: tidy outside build/ deletes nothing')
    r = H.remove(ROOT / 'build')
    check(r.get('refused') and sentinel.exists(), 'refused: remove(build/) deletes nothing')
    check(not H.refusal(OUT / 'x') and not H.refusal(TMP / 'x'), 'allowed: a folder in build/ or in %TEMP%')


def test_keep_env():
    run = OUT / 'keepEnv'
    make_run(run)
    os.environ[H.KEEP_ENV] = '1'
    try:
        r = H.tidy(run, failed=True, quiet=True)
        r2 = H.remove(run / 'case1')
    finally:
        os.environ.pop(H.KEEP_ENV, None)
    check(r.get('kept') and r2.get('kept') and exists(run / 'case1' / 'app' / 'browser.exe') and not exists(run / H.EVIDENCE_NAME),
          'BROWSER_TEST_KEEP=1 keeps everything')


def test_locked():
    run = OUT / 'locked'
    fresh(run)
    write(run / 'free.bin', size=1000)
    held = open(write(run / 'case' / 'held.bin', size=1000), 'rb')    # CPython opens without FILE_SHARE_DELETE
    try:
        r = H.tidy(run, failed=False, wait=1.0, quiet=True)
    finally:
        held.close()
    check(len(r['left']) == 1 and r['left'][0][0].endswith('held.bin') and not exists(run / 'free.bin'),
          'locked: a file still open is named as left behind, the rest goes', str(r['left']))
    r = H.tidy(run, failed=False, quiet=True)
    check(not exists(run / 'case') and not r['left'], 'locked: gone once closed')
    # closed while tidy waits: removed in the same call
    held = open(write(run / 'case' / 'held.bin', size=1000), 'rb')
    threading.Timer(0.8, held.close).start()
    r = H.tidy(run, failed=False, wait=6.0, quiet=True)
    check(not exists(run / 'case') and not r['left'], 'locked: a file closed during the wait is removed', str(r['left']))


def test_track():
    for how, code in (('raise SystemExit(3)', 3), ("raise RuntimeError('boom')", 1)):
        target = TMP / f'tracked-{code}'
        src = (f"import sys; sys.path.insert(0, {str(HERE)!r}); import hygiene, pathlib\n"
               f"p = hygiene.track(pathlib.Path({str(target)!r})); (p / 'profile').mkdir(parents=True, exist_ok=True)\n"
               f"(p / 'profile' / 'f.bin').write_bytes(b'x' * 1000)\n{how}\n")
        r = subprocess.run([sys.executable, '-I', '-c', src], capture_output=True, creationflags=NO_WINDOW)
        check(r.returncode == code and not exists(target), f'track: removed at exit after `{how}`', f'{r.returncode} {r.stderr[-300:]!r}')


def test_discard_crashed_sweep():
    copy = OUT / 'discard-copy'; reports = OUT / 'discard-reports'
    make_run(copy); fresh(reports)
    r = H.discard(copy, failed=True, evidence_to=reports, cap_mb=3, quiet=True)
    z = reports / f'discard-copy-{H.EVIDENCE_NAME}'
    check(not exists(copy) and exists(z), 'discard: the whole copy goes, its evidence lands in the report folder', json.dumps(r, default=str))
    with zipfile.ZipFile(z) as f:
        check('case1/app/prototype.log' in f.namelist(), "discard: the browser's log is in that evidence")
    write(reports / 'r.json', '{}')
    H.tidy(reports, failed=True, quiet=True)
    check(exists(z), 'tidy keeps an evidence zip already in the folder')
    make_run(copy)
    H.discard(copy, failed=False, evidence_to=reports, quiet=True)
    check(not exists(copy), 'discard after a success: the copy goes')
    # crashed(): inside a finally
    seen = {}
    for label, exc in (('none', None), ('exit0', SystemExit(0)), ('exit3', SystemExit(3)), ('error', RuntimeError('x'))):
        try:
            try:
                if exc is not None:
                    raise exc
            finally:
                seen[label] = H.crashed()
        except BaseException:
            pass
    check(seen == {'none': False, 'exit0': False, 'exit3': True, 'error': True}, 'crashed(): an exception or a non-zero exit, not exit 0', str(seen))
    # sweep_stale: the old one of the prefix goes, a young one and another prefix stay
    temp = TMP / 'sweep-temp'; fresh(temp)
    old = write(temp / 'browser-selqa-old1' / 'profile' / 'x.bin', size=1000).parent.parent
    young = write(temp / 'browser-selqa-young' / 'x.bin', size=1000).parent
    other = write(temp / 'browser-other-old' / 'x.bin', size=1000).parent
    past = time.time() - 13 * 3600
    for d in (old, other):
        for p in [d] + [x for x in d.rglob('*')]:
            os.utime(p, (past, past))
    H.sweep_stale(['browser-selqa-'], hours=12, temp=temp, quiet=True)
    check(not exists(old) and exists(young) and exists(other), 'sweep: only the stale folders of that prefix go')


def test_guard():
    root = TMP / 'guard-root'; temp = TMP / 'guard-temp'
    fresh(root); fresh(temp)
    write(root / 'build' / 'fh-e2e' / 'copy.bin', size=2 * MB)
    write(root / 'build' / 'lottie-backend' / 'lib.a', size=5 * MB)        # a dependency: not counted
    write(temp / 'browser-essai-x' / 'profile.bin', size=MB)
    write(temp / 'unrelated-tool' / 'big.bin', size=5 * MB)                # not a test folder: not counted
    write(temp / 'claude' / 'h1' / 's1' / 'scratchpad' / 'dcap-1' / 'cap.bin', size=MB)
    out = io.StringIO(); old = sys.stdout; sys.stdout = out
    try:
        rep = H.guard(root, temp, limit_gb=0.003)
    finally:
        sys.stdout = old
    alert = root / 'build' / H.ALERT_NAME
    k = rep['byKind']
    check(k['build'] == 2 * MB and k['temp'] == MB and k['scratch'] == MB, 'guard: build/, %TEMP% tests and scratch counted (not lottie-backend, not other temp)', str(k))
    check(rep['over'] and 'TEST CACHE TOO BIG' in out.getvalue() and 'fh-e2e' in out.getvalue(), 'guard: loud banner over the limit, biggest folders named')
    check(alert.exists() and 'Cache de tests' in alert.read_text(encoding='utf-8') and 'rapport de nuit' in alert.read_text(encoding='utf-8'),
          'guard: build/test-cache-alert.md written for the night report')
    rep = H.guard(root, temp, limit_gb=10, quiet=True)
    check(not rep['over'] and not alert.exists(), 'guard: under the limit, the alert file is removed')


def test_cli_and_powershell():
    run = OUT / 'cli'
    make_run(run)
    r = subprocess.run([sys.executable, '-I', str(HERE / 'hygiene.py'), 'tidy', str(run), '--failed', '1', '--cap-mb', '3'],
                       capture_output=True, text=True, creationflags=NO_WINDOW)
    check(r.returncode == 0 and exists(run / H.EVIDENCE_NAME) and not exists(run / 'case1' / 'app'), 'cli: tidy --failed 1', r.stdout + r.stderr)
    r = subprocess.run([sys.executable, '-I', str(HERE / 'hygiene.py'), 'tidy', str(HERE), '--failed', '0'],
                       capture_output=True, text=True, creationflags=NO_WINDOW)
    check(r.returncode == 2 and (HERE / 'hygiene.py').exists(), 'cli: a refused folder exits 2 and deletes nothing', r.stdout)
    # PowerShell wrapper
    ps_run = OUT / 'ps'
    make_run(ps_run)
    tmp = TMP / 'ps-profile'
    write(tmp / 'EBWebView' / 'x.bin', size=1000)
    script = (f". '{HERE / 'hygiene.ps1'}'\n"
              f"Invoke-TestTidy -Folder '{ps_run}' -Failed -Keep shots\n"
              f"Remove-TestTemp '{tmp}' '{TMP / 'does-not-exist'}'\n"
              "exit 0\n")
    r = subprocess.run(['powershell', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass', '-Command', script],
                       capture_output=True, text=True, creationflags=NO_WINDOW)
    check(r.returncode == 0 and exists(ps_run / H.EVIDENCE_NAME) and exists(ps_run / 'shots' / 'b.png') and not exists(ps_run / 'case1' / 'app'),
          'powershell: Invoke-TestTidy -Failed -Keep', r.stdout[-400:] + r.stderr[-400:])
    check(not exists(tmp), 'powershell: Remove-TestTemp', r.stdout[-300:] + r.stderr[-300:])


def test_harnesses_call_it():
    for rel, needles in HARNESSES.items():
        p = ROOT / rel
        if not check(p.exists(), f'harness exists: {rel}'):
            continue
        text = p.read_text(encoding='utf-8', errors='replace')
        for n in needles:
            check(n in text, f'harness uses the hygiene: {rel} ({n})')


def main():
    for s in (sys.stdout, sys.stderr):
        try:
            s.reconfigure(encoding='utf-8')
        except Exception:
            pass
    OUT.mkdir(parents=True, exist_ok=True); TMP.mkdir(parents=True, exist_ok=True)
    try:
        for t in (test_tidy_success, test_tidy_failure, test_big_log_tail, test_junctions, test_refusals, test_keep_env,
                  test_locked, test_track, test_discard_crashed_sweep, test_guard, test_cli_and_powershell, test_harnesses_call_it):
            try:
                t()
            except Exception as e:   # noqa: BLE001 - a crash of one test is a failure, the others still run
                import traceback
                check(False, f'{t.__name__} crashed', traceback.format_exc()[-800:])
    finally:
        for p in (OUT, TMP):        # the test's own folders, the same way
            H.remove(p)
    print(f"{checks - len(failures)}/{checks} checks passed" + (f"; FAILED: {', '.join(failures)}" if failures else ''), flush=True)
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
