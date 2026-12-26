"""Mocked end-to-end update through the production host code (no WebView2, no network).

Builds:
  * host_e2e.exe   - production src/main.cpp + real update-core/update-package/update-toast,
                     stamped 0.3.2103 exactly like a release build (BROWSER_HAS_BUILD_INFO);
  * update-helper.exe from src (the real helper);
  * fake browser 0.6.2 (tests/update-core/fake_browser.cpp, owned by update-core): the
    "new version" the helper starts. It only calls UpdateCore::NoteStartup and logs.
    The real browser.exe is never started by anything here.
Packs 0.6.2 with the real packer (tools/update-package/make_update_package.py) and serves
it from a local directory through a fake Transport.

Scenarios (each in its own fresh directory under build/update-integration-tests/e2e):
  installed  <root>\\versions\\0.3.2103\\browser.exe -> install 0.6.2; stable data preserved.
  portable   <tmp>\\portable\\browser.exe (legacy exe-adjacent profile/session) -> first install
             into a temp root with a one-time COPY of profile/session; legacy left untouched.
  cancel     cancel mid-download, dismiss, manual re-check, close during download (bounded).
  offline    network failure: silent startup, manual check shows Error (Retry).
  norelease  no published release (404): silent startup, manual check ends up-to-date.
  periodic   mocked clock: one-shot due-aware timer finds a release published while running.
  updated-*  the first start after an update, never restarted: « Nouveautés » or the « installée » card, then the state
             ends, « À propos » offers « Rechercher » and the automatic search comes back; a failed installation is told.
The portable scenario then starts the legacy exe again (old shortcut target): it must hand over to the
installed current version on the stable data folder, with guard runs that must NOT hand over.
Data checks use SHA-256 canary hashes of whole directory trees; the download history (upstream
drawer) is checked for preservation (installed) and exact one-time migration (portable).
"""
from __future__ import annotations
import hashlib, json, os, shutil, subprocess, sys, time
from pathlib import Path
os.environ.setdefault('BROWSER_NO_ONBOARDING', '1')   # fresh installed layout: not the first-run window (src/onboarding-flow.h)

ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT / 'tools/release'))
import build as B  # noqa: E402
import version as V  # noqa: E402
sys.path.insert(0, str(ROOT / 'tests' / 'hygiene')); import hygiene  # noqa: E402  (tests/hygiene: no heavy leftovers)

OUT = ROOT / 'build/update-integration-tests'
GXX = str(B.BIN / 'g++.exe')
OLD, NEW = '0.3.2103', '0.6.2'
FLAGS = ['-std=c++17', '-O2', *B.WARNINGS, '-static', '-municode', '-Isrc']
CORE = ['src/update-core.cpp', 'src/update-package.cpp']
NET_LIBS = ['-lwinhttp', '-lbcrypt', '-lshlwapi', '-lshell32', '-ladvapi32', '-lole32']
failures: list[str] = []


def sh(cmd, **kw):
    print('+', ' '.join(str(c) for c in cmd)[:240], flush=True)
    return subprocess.run([str(c) for c in cmd], cwd=ROOT, check=True, **kw)


def check(ok: bool, what: str):
    print(('PASS ' if ok else 'FAIL ') + what, flush=True)
    if not ok:
        failures.append(what)


def tree_hash(path: Path) -> str:
    h = hashlib.sha256()
    for f in sorted((p for p in path.rglob('*') if p.is_file()), key=lambda p: p.as_posix().lower()):
        h.update(f.relative_to(path).as_posix().encode() + b'\0' + hashlib.sha256(f.read_bytes()).digest())
    return h.hexdigest()


def make_profile(path: Path, tag: str):
    for rel, data in {'EBWebView/Local State': '{"canary":"%s"}' % tag,
                      'EBWebView/Default/Network/Cookies': 'cookie-canary-' + tag,
                      'EBWebView/Default/Login Data': 'login-canary-' + tag,
                      'unknown-future-file.bin': os.urandom(4096).hex()}.items():
        f = path / rel
        f.parent.mkdir(parents=True, exist_ok=True)
        f.write_text(data, encoding='utf-8')


HISTORY_ROW = 'C\t1234\t1780000000000\tC:\\canary\\old-report.pdf\thttps://example.com/old-report.pdf\t\n'


def make_history(path: Path):
    path.write_text('browser-downloads 2\n' + HISTORY_ROW, encoding='utf-8', newline='\n')


def check_history(path: Path, what: str):
    text = path.read_text(encoding='utf-8') if path.exists() else ''
    check('https://example.com/old-report.pdf' in text and 'https://example.com/canary-download.bin' in text,
          f'{what}: download history keeps the old row and the row saved on close')


def fixture_compiles(work: Path) -> list:
    """Its build-info.h written (gen), the three fixtures' compile commands: (label, command)."""
    gen = work / 'gen'
    B.write_build_info(gen, V.identity(1, 'f' * 40, 'dev', version=OLD), 'VALXXII/browser-releases')
    notes = {'ajouts': [('Une ligne.', 'One line.')], 'corrections': []}   # one version with notes: « Nouveautés » after an update to it
    (gen / 'release-notes-data.h').write_text(B.notes_mod.header([{'version': OLD, 'id': 'notes-test', 'notes': notes}]), encoding='ascii', newline='\n')
    return [
        ('host_e2e (src/main.cpp with the update modules)',
         [GXX, *FLAGS, '-mconsole', f'-I{gen}', '-DBROWSER_HAS_BUILD_INFO', '-DTVG_STATIC', '-Ideps/thorvg-1.1.3/inc',
          f'-I{B.SDK / "include"}', 'tests/update-integration/host_e2e.cpp', 'src/native-lottie.cpp', *CORE,
          'src/update-toast.cpp', 'src/annotations.cpp', 'src/agent-connect.cpp',   # stamped dev identity: main.cpp compiles the annotation mode in
          *B.CHAT_SOURCES,   # … and the chat that lives inside it (src/chat-host.h)
          B.THORVG, '-o', work / 'host_e2e.exe', *B.BROWSER_LIBS, *B.CHAT_LIBS]),
        ('update-helper', [GXX, *FLAGS, '-mwindows', *B.HELPER_SOURCES, '-o', work / 'update-helper.exe', *B.HELPER_LIBS]),
        ('fake-browser', [GXX, *FLAGS, '-mwindows', f'-DFAKE_VERSION=L"{NEW}"', '-Itests/update-core',
                          'tests/update-core/fake_browser.cpp', *CORE, '-o', work / 'fake-browser.exe', *NET_LIBS]),
    ]


def build_fixtures(work: Path, prebuilt: bool = False) -> dict:
    """prebuilt: tests/update-integration/run_all.py's pool compiled them (--prebuilt), only the payload is made here."""
    if not prebuilt:
        for _label, command in fixture_compiles(work):
            sh(command)
    host, helper, fake = work / 'host_e2e.exe', work / 'update-helper.exe', work / 'fake-browser.exe'
    payload = work / 'payload'
    shutil.rmtree(payload, ignore_errors=True)
    (payload / 'assets').mkdir(parents=True)
    shutil.copy2(fake, payload / 'browser.exe')
    shutil.copy2(helper, payload / 'update-helper.exe')
    shutil.copytree(ROOT / 'assets/fonts', payload / 'assets/fonts')
    shutil.copy2(ROOT / 'src/icons/browser-live.ico', payload / 'assets/browser.ico')  # as build.py stamps it
    shutil.copy2(ROOT / 'third_party/thorvg/LICENSE', payload / 'ThorVG-LICENSE.txt')
    (payload / 'version.json').write_text(json.dumps({'version': NEW, 'arch': 'x64'}), encoding='utf-8')
    serve = work / 'serve'
    shutil.rmtree(serve, ignore_errors=True)
    sh([sys.executable, '-I', ROOT / 'tools/update-package/make_update_package.py', '--input', payload,
        '--version', NEW, '--out', serve])
    return {'host': host, 'helper': helper, 'serve': serve}


def place_app(dest: Path, fx: dict, exe_name: str = 'browser.exe') -> Path:
    dest.mkdir(parents=True, exist_ok=True)
    shutil.copy2(fx['host'], dest / exe_name)
    shutil.copy2(fx['helper'], dest / 'update-helper.exe')
    shutil.copytree(ROOT / 'assets', dest / 'assets', dirs_exist_ok=True)  # toast fonts + download panel icons
    return dest / exe_name


def run_host(exe: Path, mode: str, root: Path, serve: Path, report: Path, arg: str = OLD) -> int:
    proc = subprocess.run([str(exe), mode, str(root), str(serve), arg, str(report)], cwd=exe.parent, timeout=120)
    print(report.read_text(encoding='utf-8') if report.exists() else '(no report)')
    return proc.returncode


def wait_install(root: Path, timeout=120.0) -> str:
    log = root / 'fake-launches.txt'
    end = time.time() + timeout
    while time.time() < end:  # bounded wait for the separate helper process
        if log.exists() and f'start {NEW}' in log.read_text(encoding='utf-8'):
            time.sleep(1.0)
            return log.read_text(encoding='utf-8')
        if (root / 'updates/last-result').exists() and 'fail' in (root / 'updates/last-result').read_text(errors='replace'):
            break
        time.sleep(0.25)
    return log.read_text(encoding='utf-8') if log.exists() else ''


def common_install_checks(root: Path, launches: str, session_file: Path):
    check(f'start {NEW} phase=6' in launches, f'new version {NEW} started by the helper and acknowledged (Installed once)')
    check((root / 'current').read_text().strip() == NEW, 'current points to the new version')
    check((root / 'versions' / NEW / 'browser.exe').is_file(), 'new version installed in versions\\' + NEW)
    check((root / 'browser.exe').is_file(), 'stable launcher installed at <root>\\browser.exe')
    check((root / 'browser.ico').read_bytes() == (ROOT / 'src/icons/browser-live.ico').read_bytes(),
          'stable <root>\\browser.ico refreshed from the installed version (shortcut icon follows updates)')
    check(not (root / 'versions' / NEW / 'profile').exists() and not (root / 'versions' / NEW / 'session').exists(),
          'no profile/session inside the version directory')
    if session_file.exists():
        text = session_file.read_text(encoding='utf-8')
        check('https://example.org/b?q=canary' in text, 'session written by the host survives the install')
    else:
        check(False, f'session file missing: {session_file}')


def scenario_installed(base: Path, fx: dict):
    root = base / 'root'
    app = root / 'versions' / OLD
    place_app(app, fx)
    (root / 'current').write_text(OLD + '\n')
    make_profile(root / 'data/profile', 'installed')
    make_history(root / 'data/downloads')
    saved_bookmarks=b'browser-bookmarks 1\n3\t1\tL\t1\tCanary\thttps://bookmarks.example/\nend\t1\n'
    (root / 'data/bookmarks').write_bytes(saved_bookmarks)
    saved_language = b'browser-ui-language 1\nlanguage=en\n'   # Reglages > Langue (src/ui-language.h)
    (root / 'data/ui-language').write_bytes(saved_language)
    before = tree_hash(root / 'data/profile')
    rc = run_host(app / 'browser.exe', 'install', root, fx['serve'], base / 'host-report.txt')
    check(rc == 0, 'host flow (installed): Available -> Download -> Ready -> RestartInstall -> session saved -> clean exit')
    launches = wait_install(root)
    common_install_checks(root, launches, root / 'data/session')
    check((app / 'browser.exe').is_file(), f'previous version {OLD} retained for rollback')
    check(tree_hash(root / 'data/profile') == before, 'stable profile byte-identical after install (canary hash)')
    check_history(root / 'data/downloads', 'installed')
    check((root / 'data/bookmarks').read_bytes()==saved_bookmarks,'installed bookmarks survive the update byte-for-byte')
    check((root / 'data/ui-language').read_bytes()==saved_language,'installed interface language preference survives the update byte-for-byte')
    check(not (app / 'ui-language').exists(), 'no language preference written inside the version directory')
    check(not (app / 'downloads').exists(), 'no download history written inside the version directory')


def scenario_portable(base: Path, fx: dict):
    portable, root = base / 'portable', base / 'root'
    # Real dev builds are named like build2rowser-main-78f5340.exe, not browser.exe.
    exe = place_app(portable, fx, 'browser-main-78f5340.exe')
    make_profile(portable / 'profile', 'portable')
    (portable / 'session').write_text('browser-session-1\n0\n1\n"https://legacy.example"\n', encoding='utf-8')
    make_history(portable / 'downloads')
    saved_bookmarks=b'browser-bookmarks 1\n3\t1\tL\t1\tCanary\thttps://bookmarks.example/\nend\t1\n'
    (portable / 'bookmarks').write_bytes(saved_bookmarks)
    saved_language = b'browser-ui-language 1\nlanguage=en\n'   # Reglages > Langue chosen in the portable copy
    (portable / 'ui-language').write_bytes(saved_language)
    # Stable identities of imported bookmark folders (src/browser-import.h FolderMap), default profile and another one;
    # two candidates for one key (the state a failed or interrupted import leaves) must travel byte for byte.
    saved_imports = b'browser-bookmark-imports 1\nchromium:Chrome/Default\t9\t1700000000001\nchromium:Chrome/Default\t3\t1700000000000\n'
    (portable / 'bookmark-imports').write_bytes(saved_imports)
    (portable / 'bookmark-imports.tmp4242').write_bytes(b'browser-bookmark-imports 1\n')   # an interrupted atomic write
    other_imports = b'browser-bookmark-imports 1\nfirefox:Firefox/Profiles/x.default\t4\t1700000000002\n'
    (portable / 'profiles/ptravail01').mkdir(parents=True, exist_ok=True)
    (portable / 'profiles/ptravail01/bookmark-imports').write_bytes(other_imports)
    rc = run_host(exe, 'install', root, fx['serve'], base / 'host-report.txt')
    check(rc == 0, 'host flow (portable/legacy exe-adjacent data): install requested and clean exit')
    legacy_before = tree_hash(portable / 'profile')  # after host exit, before/while helper migrates
    session_before = (portable / 'session').read_bytes()
    history_before = (portable / 'downloads').read_bytes()
    launches = wait_install(root)
    common_install_checks(root, launches, root / 'data/session')
    check(tree_hash(root / 'data/profile') == legacy_before, 'one-time migration copied the legacy profile exactly (canary hash)')
    check(tree_hash(portable / 'profile') == legacy_before, 'legacy profile left untouched (copy, never move)')
    check((portable / 'session').read_bytes() == session_before, 'legacy session left untouched')
    check_history(portable / 'downloads', 'portable (written by the legacy app on close)')
    migrated = root / 'data/downloads'
    check(migrated.exists() and migrated.read_bytes() == history_before, 'one-time migration copied the download history exactly')
    check((portable / 'downloads').read_bytes() == history_before, 'legacy download history left untouched')
    check((root / 'data/bookmarks').read_bytes()==saved_bookmarks,'portable bookmarks are copied to the installed data directory')
    check((portable / 'bookmarks').read_bytes()==saved_bookmarks,'portable bookmarks remain untouched')
    check((root / 'data/bookmarks.bak').read_bytes()==saved_bookmarks,'portable bookmarks recovery copy is migrated too')
    check((root / 'data/ui-language').read_bytes()==saved_language,'portable interface language preference is copied to the installed data directory')
    check((portable / 'ui-language').read_bytes()==saved_language,'portable interface language preference remains untouched')
    check((root / 'data/bookmark-imports').read_bytes()==saved_imports,'portable import folder identities are copied with the bookmarks (both candidates)')
    check((portable / 'bookmark-imports').read_bytes()==saved_imports,'portable import folder identities remain untouched')
    check(not (root / 'data/bookmark-imports.tmp4242').exists(),'an interrupted identities write (temp file) is not migrated')
    check((root / 'data/profiles/ptravail01/bookmark-imports').read_bytes()==other_imports,'another profile keeps its import folder identities (profile tree copy)')
    relaunch_legacy(base, root, portable, exe, fx)


def launches(root: Path) -> list[str]:
    log = root / 'fake-launches.txt'
    return log.read_text(encoding='utf-8').splitlines() if log.exists() else []


def wait_new_line(root: Path, count: int, prefix: str, timeout=20.0) -> str:
    end = time.time() + timeout
    while time.time() < end:  # bounded wait for the launched fake process
        lines = launches(root)
        if len(lines) > count and any(l.startswith(prefix) for l in lines[count:]):
            return next(l for l in lines[count:] if l.startswith(prefix))
        time.sleep(0.2)
    return ''


def relaunch_legacy(base: Path, root: Path, portable: Path, exe: Path, fx: dict):
    """The old Start Menu shortcut target (the legacy portable exe itself) is started again."""
    profile_before = tree_hash(portable / 'profile')
    n = len(launches(root))
    rc = run_host(exe, 'relaunch', root, fx['serve'], base / 'relaunch-report.txt', 'expect-forward')
    check(rc == 0, 'legacy shortcut target relaunched after migration hands over (production ForwardToInstalled)')
    line = wait_new_line(root, n, f'start {NEW} ')
    data = str((root / 'data').resolve())
    check(bool(line) and line.lower().endswith('data=' + data.lower()),
          f'installed current {NEW} started on the stable data folder ({line!r})')
    check(tree_hash(portable / 'profile') == profile_before, 'legacy profile still untouched after the hand-over')
    # Guards (no hand-over): tampered migration record, failed install of current, bogus current pointer.
    record = root / 'data' / 'migrated-from.txt'
    original = record.read_bytes()
    record.write_text(str(base / 'somewhere-else') + '\n', encoding='utf-8')
    check(run_host(exe, 'relaunch', root, fx['serve'], base / 'guard1.txt', 'expect-stay') == 0,
          'guard: migration record of another folder -> legacy stays portable')
    record.write_bytes(original)
    result = root / 'updates' / 'last-result'
    saved_result = result.read_bytes() if result.exists() else None
    result.write_text(f'browser-result 1\nstatus failed\nversion {NEW}\nreason no-startup-ack\nreported 0\n', encoding='utf-8')
    check(run_host(exe, 'relaunch', root, fx['serve'], base / 'guard2.txt', 'expect-stay') == 0,
          'guard: install of current recorded as failed (rollback) -> never forwards to it')
    if saved_result is None:
        result.unlink()
    else:
        result.write_bytes(saved_result)
    current = root / 'current'
    current.write_text('..\\..\\evil\n', encoding='utf-8')
    check(run_host(exe, 'relaunch', root, fx['serve'], base / 'guard3.txt', 'expect-stay') == 0,
          'guard: bogus current pointer -> legacy stays portable')
    current.write_text(NEW + '\n', encoding='utf-8')
    # Installed kind never forwards (no loop): the installed copy of the host exe in a versions dir.
    installed_host = root / 'versions' / '9.9.9' / 'browser.exe'
    installed_host.parent.mkdir(parents=True)
    shutil.copy2(fx['host'], installed_host)
    shutil.copytree(ROOT / 'assets', installed_host.parent / 'assets')
    check(run_host(installed_host, 'relaunch', root, fx['serve'], base / 'guard4.txt', 'expect-stay') == 0,
          'guard: installed-kind exe never forwards (no launch loop)')
    shutil.rmtree(installed_host.parent)
    check(len([l for l in launches(root)[n:] if l.startswith('start ')]) == 1, 'exactly one hand-over launch across all guard runs')
    check(exe.is_file(), 'legacy portable app (browser-main-78f5340.exe) left in place')


def scenario_periodic(base: Path, fx: dict):
    """Running browser, mocked clock: startup finds nothing, the one-shot due-aware timer later finds 0.6.2."""
    root = base / 'root'
    app = root / 'versions' / OLD
    place_app(app, fx)
    (root / 'current').write_text(OLD + '\n')
    make_profile(root / 'data/profile', 'periodic')
    before = tree_hash(root / 'data/profile')
    rc = run_host(app / 'browser.exe', 'periodic', root, fx['serve'], base / 'host-report.txt')
    check(rc == 0, 'periodic: newer release found without restart, TTL respected, timer bounded and cancelled on close')
    check(not (root / 'fake-launches.txt').exists(), 'periodic: nothing installed or launched without RestartInstall')
    check(tree_hash(root / 'data/profile') == before, 'periodic: profile untouched')


def scenario_updated(base: Path, fx: dict):
    """The helper's own traces around the host's first start as OLD, the last check still fresh for 3 h (mocked clock)."""
    nonce = 'c' * 32
    for mode in ('updated-notes', 'updated-card', 'updated-failed'):
        root = base / mode / 'root'
        app = root / 'versions' / OLD
        place_app(app, fx)
        (root / 'current').write_text(OLD + '\n')
        (root / 'data').mkdir()
        (root / 'updates').mkdir()
        (root / 'updates/state').write_text(f'browser-update-state 1\nnext-check {1800000000 + 3 * 3600}\nfailures 0\nnotified -\n'
                                            'available -\ndismissed -\n', encoding='utf-8', newline='\n')
        if mode == 'updated-failed':
            (root / 'updates/last-result').write_text(f'browser-result 1\nstatus failed\nversion {NEW}\nreason x\nreported 0\n', encoding='utf-8', newline='\n')
        else:
            (root / 'updates/pending').write_text(f'browser-pending 1\nnonce {nonce}\nversion {OLD}\n', encoding='utf-8', newline='\n')
            (root / 'previous').write_text('installed 0.3.1\n', encoding='utf-8', newline='\n')
        if mode == 'updated-card':   # these notes already read: no « Nouveautés », the small card instead
            (root / 'data/release-notes').write_text(f'browser-release-notes 1\nseen={OLD}\n', encoding='utf-8', newline='\n')
        rc = run_host(app / 'browser.exe', mode, root, fx['serve'], base / f'{mode}.txt')
        check(rc == 0, f'{mode}: the state of the update ends by itself' if mode != 'updated-failed' else f'{mode}: the failure is told, with its reason and what to do')


def scenario_inprocess(base: Path, fx: dict, mode: str):
    root = base / 'root'
    app = root / 'versions' / OLD
    place_app(app, fx)
    (root / 'current').write_text(OLD + '\n')
    make_profile(root / 'data/profile', mode)
    before = tree_hash(root / 'data/profile')
    serve = fx['serve'] if mode == 'cancel' else base / 'empty-feed'
    serve.mkdir(exist_ok=True)
    t0 = time.time()
    rc = run_host(app / 'browser.exe', mode, root, serve, base / 'host-report.txt')
    check(rc == 0, f'host flow ({mode})')
    check(time.time() - t0 < 60, f'{mode}: finished promptly')
    check(not list((root / 'updates').glob('install-*')) if (root / 'updates').exists() else True,
          f'{mode}: no install plan / helper launched without RestartInstall')
    check(not (root / 'fake-launches.txt').exists(), f'{mode}: nothing was launched')
    check(tree_hash(root / 'data/profile') == before, f'{mode}: profile untouched')


def main() -> int:
    # --compile-plan <file> / --prebuilt: its compiles join run_all.py's pool (compile_plan.py); the fixtures stay in e2e/fixtures
    sys.path.insert(0, str(HERE))
    import compile_plan as P
    plan, prebuilt = P.requested(sys.argv), P.prebuilt(sys.argv)
    work = OUT / 'e2e'
    if plan:
        if work.exists():
            shutil.rmtree(work)
        (work / 'fixtures').mkdir(parents=True)
        return P.write(plan, [(label, command, ROOT) for label, command in fixture_compiles(work / 'fixtures')])
    if prebuilt:   # everything of an earlier run goes but the fixtures the pool just compiled
        for child in (work.iterdir() if work.exists() else []):
            if child.name != 'fixtures':
                shutil.rmtree(child) if child.is_dir() else child.unlink()
    elif work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True, exist_ok=True)
    fx = build_fixtures(work / 'fixtures', prebuilt)
    for name, fn in (('installed', scenario_installed), ('portable', scenario_portable),
                     ('cancel', lambda b, f: scenario_inprocess(b, f, 'cancel')),
                     ('offline', lambda b, f: scenario_inprocess(b, f, 'offline')),
                     ('norelease', lambda b, f: scenario_inprocess(b, f, 'norelease')),
                     ('periodic', scenario_periodic), ('updated', scenario_updated)):
        print(f'\n===== scenario {name}', flush=True)
        base = work / name
        base.mkdir()
        fn(base, fx)
    leftovers = subprocess.run(['tasklist', '/FI', 'IMAGENAME eq update-helper*', '/FO', 'CSV', '/NH'],
                               capture_output=True, text=True).stdout
    check('update-helper' not in leftovers.lower(), 'no update helper process left running')
    print('\nE2E', 'FAILED: ' + '; '.join(failures) if failures else 'PASSED')
    hygiene.tidy(work, failed=bool(failures))   # tests/hygiene: the temp installs and fixtures go (evidence.zip when red)
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
