#!/usr/bin/env python3
"""R41: replays a red switch with no window. Reads the raw inputs a red switch wrote (r41-<switch>-raw.json, or
rNN-r41-<switch>-raw.json from menu_region_trace.py), runs the same judge on them (taken out of chat_qa_comment_v5.py,
not imported: that module needs the browser harness), and prints the verdict with, in the order they happened, every
region sample that changed or was dropped, and every page image: its menus and the region sample it is judged on.

    python -X utf8 -I tests/chat/r41_rejudge.py <raw.json> [--from -20] [--to 400]
"""
import ast
import json
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
SRC = (ROOT / 'tests' / 'chat' / 'chat_qa_comment_v5.py').read_text(encoding='utf-8')
tree = ast.parse(SRC)
keep = [n for n in tree.body if (isinstance(n, ast.FunctionDef) and n.name == 'r41_judge')
        or (isinstance(n, ast.Assign) and any(isinstance(t, ast.Name) and t.id.startswith('R41_') and t.id != 'R41_PROBE' for t in n.targets))]
ns = {}
exec(compile(ast.Module(body=keep, type_ignores=[]), 'r41_judge', 'exec'), ns)
judge = ns['r41_judge']


def tup(v):
    """JSON lists back to the tuples the judge expects (a sample is (region or None, window rect), or ('error', text))."""
    if isinstance(v, list):
        return tuple(tup(x) for x in v)
    return v


def load(path):
    d = json.loads(pathlib.Path(path).read_text(encoding='utf-8'))
    d['samples'] = [(t, tup(v)) for t, v in d['samples']]
    d['off'] = tup(d['off']) if d.get('off') else None
    d['pageArea'] = tup(d['pageArea'])
    return d


def rejudge(d):
    return judge(d['tClick'], d['off'], d['probe'], d['samples'], d['k'], d['pageArea'])


def timeline(d, lo, hi):
    """(ms, text) lines: region samples (changes and drops) and page images, on this process's clock."""
    o = d['off'][0]; tc = d['tClick'] * 1000
    rows, prev = [], None
    for t, v in d['samples']:
        ms = t * 1000 - tc
        ok = isinstance(v, tuple) and isinstance(v[0], tuple) and len(v[0]) == 4
        cur = v[0] if ok else None
        if lo <= ms <= hi and (not ok or cur != prev):
            rows.append((ms, f'region  {cur} window {v[1] if ok else None}' if ok else f'region  dropped ({v!r})'))
        if ok:
            prev = cur
    start = set(d['probe'].get('start', []))
    for e, menus in d['probe'].get('frames', []):
        ms = e - o - tc
        if lo <= ms <= hi:
            txt = '; '.join(f"{m['id']}{'*' if m['id'] not in start and 'menu-ghost' not in m['c'] else ''} {m['c']} r {m['r']} b {m['b']} op {m.get('op')}" for m in menus)
            rows.append((ms, f'image   {txt or "no menu"}'))
    for e, n in d['probe'].get('ev', []):
        if lo <= e - o - tc <= hi:
            rows.append((e - o - tc, f'page    {n}'))
    for a in d['probe'].get('answers', []):
        if lo <= a[0] - o - tc <= hi:
            rows.append((a[0] - o - tc, f'answer  {a[1]} seq {a[2]}'))
    for p in d['probe'].get('posts', []):
        if lo <= p[0] - o - tc <= hi:
            rows.append((p[0] - o - tc, f'post    bubble.size seq {p[1]} overflow {p[2:]}'))
    return sorted(rows, key=lambda r: r[0])


def main(argv):
    if not argv:
        print(__doc__); return 2
    opt = lambda n, dflt: float(argv[argv.index(n) + 1]) if n in argv else dflt
    d = load(argv[0])
    j = rejudge(d)
    print(f"{d.get('label')}: {'GREEN' if not j['reasons'] else 'RED'} — {'; '.join(j['reasons']) or 'every image inside'}")
    print(f"recorded reasons: {d.get('reasons')}")
    for key in ('clockErrorMs', 'clickMs', 'firstNewMs', 'pageImages', 'outImages', 'lateImages', 'newBox', 'sampler', 'pageClock', 'exception', 'out', 'late'):
        print(f'{key}: {j.get(key)}')
    print(f"clock trips {d.get('clockTripsMs')} ms; page area {d.get('pageArea')} after {d.get('pageAreaAfter')}; k {d.get('k')}")
    print('--- in order (ms after the click; * = the new menu)')
    for ms, txt in timeline(d, opt('--from', -20.0), opt('--to', 400.0)):
        print(f'{ms:8.1f}  {txt}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
