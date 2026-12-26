"""Build identity for browser releases.

The version is WRITTEN with the release's notes: "version" in release-notes/notes.json, the file every release
replaces (release-notes/README.md). One step per published version: 0.6.2, 0.6.3, 0.6.4... The release tag is
"v<version>". Every job of a run, a re-run, the public copy of the code and an offline build read the same number, and
a release that failed does not use it up. A forgotten number stops at once: update-release.yml passes --check-feed,
which compares it with the newest published version before anything is built (check_step below); publish.py refuses it
again at the end.

Until 0.3.2103 (25 Dec 2026) the version was "0.3.<number of commits>". Those versions keep their numbers, and
release_notes.py still finds them that way. Installed browsers compare the three numbers in order, so 0.6.2 is newer
than any 0.3.N.

"build" is still that number of commits (`git rev-list --count HEAD`, full history; a shallow clone is refused): a mark
of where a build comes from, in version.json, never in the version. A dev build carries the version being prepared, so
it says what it is: the blue icon, « 0.6.2-dev.<build> » in À propos, 0.6.2.<build> in the file's properties (a release:
0.6.2.0). For its updates it counts as 0.6.2: neither 0.6.2 nor anything older is ever offered to it.

App icon policy (the icon is part of the build identity, stamped into the binaries and
never decided from the launch directory):
  channel "release" -> live icon (cream). Only builds of a commit already on main may
                       use it: the CI release job on main, or a local release build of main.
  channel "dev"     -> preview icon (blue). The default of build.py / build.ps1, so every
                       local build, every worktree or branch build and every portable
                       preview looks distinct from the installed live browser.
"""
from __future__ import annotations
import argparse, json, re, subprocess, sys, time, urllib.error, urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
NOTES = 'release-notes/notes.json'
COUNTED = (0, 3)   # the series whose third number was the number of commits, up to 0.3.2103
# What the installed browsers read (src/update-package.cpp ParseVersion, src/release-notes.h ValidVersion: 5 digits at most)
# and what fits a Windows version resource.
VERSION_RE = re.compile(r'(0|[1-9][0-9]{0,4})\.(0|[1-9][0-9]{0,4})\.(0|[1-9][0-9]{0,4})')
MANIFEST = 'update-manifest-win-x64.txt'
APP_ICONS = {'release': 'live', 'dev': 'preview'}
MAIN_REFS = ('origin/main', 'main')


def git(*args: str, repo: Path = ROOT) -> str:
    return subprocess.run(['git', *args], cwd=repo, check=True, capture_output=True,
                          text=True, encoding='utf-8').stdout.strip()   # UTF-8 always: notes.json read through git show (CI runner's code page is cp1252)


def parts(version: str) -> tuple[int, int, int]:
    """(major, minor, patch): the order of the versions, as numbers (0.6.10 after 0.6.9, 0.6.2 after 0.3.2103)."""
    m = VERSION_RE.fullmatch(version) if isinstance(version, str) else None
    numbers = tuple(int(x) for x in m.groups()) if m else ()
    if not m or max(numbers) > 65534 or not any(numbers):
        raise SystemExit(f'Not a version: {version!r} (three numbers, such as 0.6.2)')
    return numbers


def written(repo: Path = ROOT) -> str:
    """The version being prepared: "version" in release-notes/notes.json."""
    try:
        version = json.loads((repo / NOTES).read_text(encoding='utf-8')).get('version')
    except (OSError, ValueError, AttributeError) as e:
        raise SystemExit(f'{NOTES}: cannot read the version of this release: {e}')
    if version is None:
        raise SystemExit(f'{NOTES} has no "version": write the number of this release there, for example "version": "0.6.2"')
    parts(version)
    return version


def identity(build: int | None = None, commit: str | None = None,
             channel: str = 'dev', repo: Path = ROOT, version: str | None = None) -> dict:
    """The identity of a build. `version`: another version than the written one; `build`: another build number, which is
    then the third number too (tests, and local builds that must be older or newer than a published version)."""
    if version is None:
        version = written(repo) if build is None else '{}.{}.{}'.format(*parts(written())[:2], build)
    if build is None:
        if git('rev-parse', '--is-shallow-repository', repo=repo) == 'true':
            raise SystemExit('Shallow clone: the build number would be wrong. Fetch full history.')
        build = int(git('rev-list', '--count', 'HEAD', repo=repo))
    if commit is None:
        commit = git('rev-parse', 'HEAD', repo=repo)
    if not (0 < build < 65535):
        raise SystemExit(f'Build number out of range for a Windows version resource: {build}')
    if not re.fullmatch(r'[0-9a-f]{40}', commit):
        raise SystemExit(f'Unexpected commit id: {commit!r}')
    if channel not in ('dev', 'release'):
        raise SystemExit(f'Unknown channel: {channel}')
    major, minor, patch = parts(version)
    return {'version': version, 'build': build, 'major': major, 'minor': minor, 'patch': patch,
            'commit': commit, 'tag': f'v{version}', 'channel': channel}


def check_step(version: str, newest: str) -> None:
    """Refuses a version that cannot follow `newest`, the newest published one: the same, an older one, or one that
    leaves a number out. Another series (0.7.0 after 0.6.12) is a decision, and accepted."""
    ours, last = parts(version), parts(newest)
    following = f'{last[0]}.{last[1]}.{last[2] + 1}'
    todo = f'Write "version": "{following}" in {NOTES}, with the notes of this release, and merge again. Nothing was built.'
    if ours == last:
        raise SystemExit(f'Version {version} is already published: this release needs the next number. {todo}')
    if ours < last:
        raise SystemExit(f'Version {version} is older than {newest}, which is published: nobody would receive it. {todo}')
    if ours[:2] == last[:2] and ours[2] != last[2] + 1:
        raise SystemExit(f'Version {version} leaves numbers out: the newest published version is {newest}. {todo} '
                         f'If {following} is still on its way out, run this one again once it is published.')


def newest_published(repo: str, attempts: int = 5) -> str:
    """The version the public feed offers now: the very file every installed browser reads."""
    url = f'https://github.com/{repo}/releases/latest/download/{MANIFEST}'
    error: object = ''
    for attempt in range(attempts):
        if attempt:
            time.sleep(2 ** attempt)
        try:
            with urllib.request.urlopen(urllib.request.Request(url, headers={'User-Agent': 'browser-release-verifier'}), timeout=30) as r:
                m = re.search(r'^version (\S+)$', r.read(1024).decode('ascii', 'replace'), re.M)
            if m:
                parts(m.group(1))
                return m.group(1)
            error = 'not an update manifest'
        except (urllib.error.URLError, OSError) as e:
            error = e
    raise SystemExit(f'Cannot read the newest published version ({url}: {error}). Without it this release cannot be '
                     'numbered safely: nothing was built. Run the workflow again when GitHub answers.')


def app_icon(channel: str) -> Path:
    """The committed ICO (tools/release/make_app_icons.py) a build of this channel embeds."""
    if channel not in APP_ICONS:
        raise SystemExit(f'Unknown channel: {channel}')
    return ROOT / 'src/icons' / f'browser-{APP_ICONS[channel]}.ico'


def require_on_main(commit: str, repo: Path = ROOT) -> str:
    """Refuse a release (live icon) identity for a commit that is not on main."""
    for ref in MAIN_REFS:
        try:
            git('rev-parse', '--verify', '--quiet', f'{ref}^{{commit}}', repo=repo)
        except subprocess.CalledProcessError:
            continue
        if subprocess.run(['git', 'merge-base', '--is-ancestor', commit, ref], cwd=repo,
                          capture_output=True).returncode == 0:
            return ref
    raise SystemExit(f'Channel "release" (live icon) requires a commit on main; {commit[:12]} is not on '
                     f'{" or ".join(MAIN_REFS)}. Build a branch or worktree with the default --channel dev.')


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--build', type=int, help='another build number, and third number of the version (local builds)')
    p.add_argument('--version', help='another version than the one of release-notes/notes.json (local builds)')
    p.add_argument('--check-feed', metavar='OWNER/REPO', help='refuse a version that does not follow the newest one published there')
    p.add_argument('--commit')
    p.add_argument('--channel', default='dev')
    p.add_argument('--github-output', help='append key=value lines (GitHub Actions $GITHUB_OUTPUT)')
    a = p.parse_args()
    info = identity(a.build, a.commit, a.channel, version=a.version)
    if a.check_feed:
        newest = newest_published(a.check_feed)
        check_step(info['version'], newest)
        print(f'{info["version"]} follows {newest}, the newest version published in {a.check_feed}.')
    print(json.dumps(info, indent=2))
    if a.github_output:
        with open(a.github_output, 'a', encoding='utf-8') as out:
            for key in ('version', 'build', 'commit', 'tag'):
                out.write(f'{key}={info[key]}\n')
    return 0


if __name__ == '__main__':
    sys.exit(main())
