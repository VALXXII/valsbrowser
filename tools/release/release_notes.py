"""« Nouveautés » card: the notes of every release, per version (release-notes/README.md).

release-notes/notes.json holds the notes of the NEXT release, French and English, and its version (« version »: the
number of the release, tools/release/version.py), written by whoever merges the release.
The notes of the earlier releases are NOT copied anywhere by hand: they are read back from the history
of that file on main's first-parent chain. Each commit C of that chain that changed the file gives one
entry, keyed by the version written in it. The files written before that key existed belong to the versions numbered by
commits: 0.3.<git rev-list --count C>, the first build that carried that text. When several commits carry the same
version (a release that failed, then went out with a correction), the last one says its notes.

tools/release/build.py calls write_header() on every build: the current file is checked (strictly),
the history is read, and every entry up to this build is compiled into browser.exe through
<out>-obj/gen/release-notes-data.h (src/release-notes.h includes it). After an update the browser shows
the notes of every version newer than the last one whose notes the user saw (cumulative, newest first,
de-duplicated, at most DISPLAY_LINES per section, the Full view scrolling past 480 DIP): select() below mirrors that choice.

  python tools/release/release_notes.py            check release-notes/notes.json, print it and the history
  python tools/release/release_notes.py --header F [--version V]   write the generated header (what build.py does)
"""
from __future__ import annotations
import argparse, hashlib, json, subprocess, sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
import version as version_mod  # noqa: E402

REL = 'release-notes/notes.json'
NOTES = ROOT / REL
VERSION = 'version'   # the number of this release
SECTIONS = ('ajouts', 'corrections')   # « Ajouts » / « Corrections » (Paper p-L-0 142E-0 / 144O-0)
LANGS = ('fr', 'en')
MAX_ITEMS = 10      # per section in the file
DISPLAY_LINES = 10  # per section on a card gathering several versions (src/release-notes.h DisplayLines, Paper 26KJ-0)
MAX_CHARS = 80      # per line and language: two lines of the 343 DIP card (≈ 70 recommended)
# Optional « fete » key: a small celebration in the card of the release that brings a feature (Paper « 09 · Cartes ·
# Mise à jour & Nouveautés », « Nouveautés · fête des icônes », variant A). Set only in that release's notes.json;
# the card shows it whenever that version is among the versions it gathers (src/release-notes.h Content::fete).
FETE = 'fete'
FETES = ('icones-verre',)   # the glass icons: house, star folder, heart folder in the profile's colour


def check(data) -> list[str]:
    """Every problem of a parsed notes.json, in French (the release worker reads them)."""
    errors = []
    if not isinstance(data, dict):
        return ['le fichier doit être un objet JSON { "ajouts": [...], "corrections": [...] }']
    for key in data:
        if key not in SECTIONS and key not in (FETE, VERSION):
            errors.append(f'clé inconnue « {key} » (seules « {VERSION} », « ajouts », « corrections » et « {FETE} » existent)')
    if VERSION in data:
        try:
            version_mod.parts(data[VERSION])
        except SystemExit:
            errors.append(f'« {VERSION} » : {json.dumps(data[VERSION], ensure_ascii=False)} n’est pas un numéro de version (trois nombres, par exemple "0.6.2")')
    if FETE in data:
        if data[FETE] not in FETES:
            errors.append(f'« {FETE} » : valeur inconnue {json.dumps(data[FETE], ensure_ascii=False)} (possibles : {", ".join(FETES)})')
        elif not any(isinstance(data.get(s), list) and data[s] for s in SECTIONS):
            errors.append(f'« {FETE} » sans aucune ligne : la carte ne s’ouvre pas sans notes (ajoutez la ligne qui annonce la nouveauté)')
    for section in SECTIONS:
        items = data.get(section)
        if not isinstance(items, list):
            errors.append(f'« {section} » manque ou n’est pas une liste (mettre [] si rien)')
            continue
        if len(items) > MAX_ITEMS:
            errors.append(f'« {section} » : {len(items)} lignes, {MAX_ITEMS} au maximum (gardez les plus visibles)')
        for n, item in enumerate(items, 1):
            where = f'{section} n° {n}'
            if not isinstance(item, dict) or set(item) != set(LANGS):
                errors.append(f'{where} : il faut exactement {{"fr": "…", "en": "…"}}')
                continue
            for lang in LANGS:
                text = item[lang]
                if not isinstance(text, str) or not text.strip():
                    errors.append(f'{where} ({lang}) : texte vide')
                    continue
                if text != text.strip() or '  ' in text:
                    errors.append(f'{where} ({lang}) : espaces en trop au début, à la fin ou en double')
                if any(ord(c) < 32 or 0x7f <= ord(c) <= 0x9f or c in '  ' for c in text):
                    errors.append(f'{where} ({lang}) : caractère de contrôle ou retour à la ligne interdit')
                if len(text) > MAX_CHARS:
                    errors.append(f'{where} ({lang}) : {len(text)} caractères, {MAX_CHARS} au maximum (deux lignes de la carte)')
                if "'" in text:
                    errors.append(f'{where} ({lang}) : apostrophe droite \' : utilisez l’apostrophe typographique ’')
            if isinstance(item.get('fr'), str) and item.get('fr') == item.get('en'):
                errors.append(f'{where} : l’anglais est identique au français (traduction oubliée ?)')
    return errors


def parse(text: str, where: str) -> dict:
    """{'ajouts': [(fr, en), …], 'corrections': [(fr, en), …], 'fete': '' or one of FETES, 'version': '' when the text
    has none} of a notes.json text. SystemExit on any problem."""
    try:
        data = json.loads(text)
    except json.JSONDecodeError as e:
        raise SystemExit(f'{where}: JSON illisible : {e}')
    errors = check(data)
    if errors:
        raise SystemExit(f'{where}: notes refusées :\n  - ' + '\n  - '.join(errors))
    return {**{s: [(i['fr'], i['en']) for i in data[s]] for s in SECTIONS}, FETE: data.get(FETE, ''), VERSION: data.get(VERSION, '')}


def same_lines(a: str, b: str) -> bool:
    """Two texts of notes.json with the same notes, whatever their versions."""
    try:
        a, b = parse(a, ''), parse(b, '')
    except SystemExit:
        return False
    return bool(notes_id(a)) and notes_id(a) == notes_id(b)


def load(path: Path = NOTES) -> dict:
    """The checked notes of the next release (the file on disk)."""
    try:
        text = path.read_text(encoding='utf-8')
    except FileNotFoundError:
        raise SystemExit(f'{path}: introuvable (release-notes/README.md)')
    except UnicodeDecodeError as e:
        raise SystemExit(f'{path}: illisible : {e}')
    notes = parse(text, str(path))
    if not notes[VERSION]:
        raise SystemExit(f'{path}: « version » manque : écrivez le numéro de cette sortie, par exemple "version": "0.6.2" (release-notes/README.md)')
    return notes


def notes_id(notes: dict) -> str:
    """'notes-<16 hex>' of the text: what builds 0.3.842 to 0.3.898 recorded as « seen » (src/release-notes.h maps
    it back to its version). '' when there is nothing to show."""
    if not any(notes[s] for s in SECTIONS):
        return ''
    canonical = json.dumps([[list(p) for p in notes[s]] for s in SECTIONS], ensure_ascii=False, separators=(',', ':'))
    return 'notes-' + hashlib.sha256(canonical.encode('utf-8')).hexdigest()[:16]


def version_text(build: int) -> str:
    """The version of a build numbered by its commits (up to 0.3.2103)."""
    return f'{version_mod.COUNTED[0]}.{version_mod.COUNTED[1]}.{build}'


def _git(root: Path, *args: str) -> str:
    return subprocess.run(['git', *args], cwd=root, check=True, capture_output=True, text=True,
                          encoding='utf-8').stdout


def history(root: Path = ROOT, head: str = 'HEAD', build: int | None = None, worktree: bool = True,
            warn=lambda m: print(m, file=sys.stderr)) -> list[dict]:
    """Every version that brought notes, newest first: {'build', 'version', 'commit', 'notes', 'id'}.
    From the first-parent history of release-notes/notes.json up to `head`; with `worktree`, an uncommitted change
    of the file counts as the notes of this build (`build`, default: the count of `head`)."""
    entries, seen = [], set()
    try:
        commits = _git(root, 'log', '--first-parent', '--format=%H', head, '--', REL).split()
        head_text = _git(root, 'show', f'{head}:{REL}') if commits else None
        head_build = int(_git(root, 'rev-list', '--count', head).strip())
    except (subprocess.CalledProcessError, FileNotFoundError, ValueError):
        commits, head_text, head_build = [], None, None
    for commit in commits:
        try:
            text = _git(root, 'show', f'{commit}:{REL}')
        except subprocess.CalledProcessError:
            break   # the file was removed there: nothing older is history of this file
        n = int(_git(root, 'rev-list', '--count', commit).strip())
        try:
            notes = parse(text, f'{REL} @ {commit[:10]}')
        except SystemExit as e:
            warn(f'release notes: version {version_text(n)} skipped ({str(e).splitlines()[0]})')
            continue
        version = notes[VERSION] or version_text(n)
        if version not in seen:   # newest commit first: a version's last text is the one it went out with
            seen.add(version)
            if notes_id(notes):
                entries.append({'build': n, 'version': version, 'commit': commit, 'notes': notes, 'id': notes_id(notes)})
    if worktree and (root / REL).exists():
        current = parse((root / REL).read_text(encoding='utf-8'), str(root / REL))
        committed = parse(head_text, f'{REL} @ {head}') if head_text is not None else None
        if current != committed:
            # Not committed yet: it ships in a later commit, so after `head`; or a build of this very tree (`build`).
            n = (head_build or 0) + 1 if build is None else build
            version = current[VERSION] or version_text(n)
            entries = [e for e in entries if e['version'] != version]
            if notes_id(current):
                entries.insert(0, {'build': n, 'version': version, 'commit': None, 'notes': current, 'id': notes_id(current)})
    entries.sort(key=lambda e: version_mod.parts(e['version']), reverse=True)
    # A release that only took the next number and kept the lines of the one before has no notes of its own.
    entries = [e for e, before in zip(entries, [*entries[1:], None]) if before is None or e['id'] != before['id']]
    return entries


def select(entries: list[dict], after: str | None, upto: str, cap: int = DISPLAY_LINES) -> dict:
    """What the card shows (mirror of ReleaseNotes::Unseen): every entry with after < version <= upto (after None:
    all), newest first, lines de-duplicated on their French text, at most `cap` per section (0: no cap)."""
    out = {**{s: [] for s in SECTIONS}, FETE: ''}
    order = version_mod.parts
    for e in sorted(entries, key=lambda e: order(e['version']), reverse=True):
        if order(e['version']) > order(upto) or (after is not None and order(e['version']) <= order(after)):
            continue
        out[FETE] = out[FETE] or e['notes'].get(FETE, '')
        for s in SECTIONS:
            for pair in e['notes'][s]:
                if all(pair[0] != p[0] for s2 in SECTIONS for p in out[s2]) and (not cap or len(out[s]) < cap):
                    out[s].append(pair)
    return out


def wide_literal(text: str) -> str:
    """An ASCII-only C++ wide literal: no source-encoding assumption, no trigraph, no escape left open."""
    out = []
    for c in text:
        o = ord(c)
        if c in '"\\?':
            out.append('\\' + c)
        elif 32 <= o < 127:
            out.append(c)
        elif o <= 0xFFFF:
            out.append(f'\\u{o:04X}')
        else:
            out.append(f'\\U{o:08X}')
    return 'L"' + ''.join(out) + '"'


def header(entries: list[dict]) -> str:
    """The compiled history (src/release-notes.h declares Line and RawEntry before including it)."""
    lines = ['// Generated by tools/release/release_notes.py from the history of release-notes/notes.json. Do not edit.',
             '#pragma once', 'namespace ReleaseNotes::Data {']
    rows = []
    for k, e in enumerate(entries):
        for section, name in (('ajouts', 'Added'), ('corrections', 'Fixed')):
            pairs = ' '.join(f'{{{wide_literal(fr)}, {wide_literal(en)}}},' for fr, en in e['notes'][section])
            lines.append(f'inline const Line k{name}{k}[] = {{{pairs} {{nullptr, nullptr}}}};')
        rows.append(f'    {{"{e["version"]}", "{e["id"]}", kAdded{k}, kFixed{k}}},')
    # The versions whose notes carry a « fete » (src/release-notes.h RawFete), apart: kEntries keeps its shape.
    fetes = [f'    {{"{e["version"]}", "{e["notes"][FETE]}"}},' for e in entries if e['notes'].get(FETE) in FETES]
    lines += ['inline const RawFete kFetes[] = {', *fetes, '    {nullptr, nullptr},', '};']
    lines += ['inline const RawEntry kEntries[] = {', *rows, '    {nullptr, nullptr, nullptr, nullptr},', '};',
              '} // namespace ReleaseNotes::Data', '#define BROWSER_RELEASE_NOTES_HISTORY 1', '#define BROWSER_RELEASE_NOTES_FETES 1', '']
    return '\n'.join(lines)


def write_header(target: Path, version: str | None = None, build: int | None = None, root: Path = ROOT) -> list[dict]:
    load(root / REL)   # the next release's notes are checked strictly (refused = build refused)
    order = version_mod.parts
    entries = [e for e in history(root, build=build) if version is None or order(e['version']) <= order(version)]
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(header(entries), encoding='ascii', newline='\n')
    return entries


def main() -> int:
    if hasattr(sys.stdout, 'reconfigure'):
        sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--header', type=Path, help='write the generated header here')
    p.add_argument('--version', help='version of this build: nothing newer is written (default: everything)')
    a = p.parse_args()
    if a.header:
        entries = write_header(a.header, a.version)
        print(f'Release notes: {len(entries)} version(s) with notes, newest {entries[0]["version"] if entries else "none"}')
        return 0
    notes = load()
    print(f'Version de la prochaine sortie : {version_mod.written()}')
    if not notes_id(notes):
        print('Aucune note pour la prochaine sortie : elle n’ouvrira pas la carte « Nouveautés ».')
    for section, title in zip(SECTIONS, ('Ajouts', 'Corrections')):
        if notes[section]:
            print(title)
            for fr, en in notes[section]:
                print(f'  + {fr}  ({len(fr)})\n    {en}  ({len(en)})')
    if notes[FETE]:
        print(f'Fête : {notes[FETE]} (la carte de cette sortie la montre)')
    entries = history()
    twice = next((e for e in entries if e['id'] == notes_id(notes) and e['version'] != notes[VERSION]), None)
    if twice:
        print(f'\nATTENTION : ces lignes sont celles de la version {twice["version"]}. Remplacez-les par les nouveautés de {notes[VERSION]}.')
    print('\nVersions avec des notes, la plus récente d’abord (ajouts + corrections) :')
    for e in entries:
        counts = ' + '.join(str(len(e['notes'][s])) for s in SECTIONS)
        where = e['commit'][:10] if e['commit'] else 'pas encore commitée : prochaine sortie'
        fete = f'  fête {e["notes"][FETE]}' if e['notes'].get(FETE) else ''
        print(f'  {e["version"]:>10}  {counts:7}  {where}{fete}')
    print(f'OK : {sum(len(notes[s]) for s in SECTIONS)} lignes pour la prochaine sortie')
    return 0


if __name__ == '__main__':
    sys.exit(main())
