#!/usr/bin/env python3
"""R41's judge (tests/chat/chat_qa_comment_v5.py r41_judge) on made-up images and regions: what makes the real-window
check red or green, without a window. Pure computation (the judge is taken out of the file, not imported: that module
needs the browser harness).

    python -X utf8 -I tests/chat/r41_judge_test.py

Cases: the published bug (menus drawn outside a late region), the fix (the region first, the menu then), the one named
exception (shadow top on the first picture at the page area's top edge) and each of its bounds, a region late in images,
a region that never comes, too few images, an imprecise clock.
"""
import ast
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

failures = []
def check(name, ok, detail=''):
    print(('ok   ' if ok else 'FAIL ') + name + ('' if ok else f' — {detail}'))
    if not ok: failures.append(name)

K = 1.0
WIN = (100, 38, 900, 900)        # the bubble's window on screen (screen = CSS + its left / top)
PG = (0, 113, 1280, 1000)        # the page area: its top at 113 (the old menu's top 25 px under it)
OLD = [152, 100, 452, 440]       # the model menu (CSS px, no shadow)
NEW = [104, 160, 400, 440]       # where the mode menu ends (CSS px)
SH = [48, 32, 48, 64]            # its shadow's reach (0 16px 48px)
EDGE = PG[1]                     # the region may not go above the page area's top

def scr(b): return (WIN[0] + b[0], WIN[1] + b[1], WIN[0] + b[2], WIN[1] + b[3])
def grow(b, sh): return [b[0] - sh[0], b[1] - sh[1], b[2] + sh[2], b[3] + sh[3]]
def union(a, b): return [min(a[0], b[0]), min(a[1], b[1]), max(a[2], b[2]), max(a[3], b[3])]
def clip_top(r): return (r[0], max(r[1], EDGE), r[2], r[3])
OLD_REGION = clip_top(scr(OLD))
BOTH_REGION = clip_top(scr(union(grow(OLD, SH), grow(NEW, SH))))

def menu(i, b, sh=SH, ghost=False, surf=True):
    return {'id': i, 'c': 'menu' + (' menu-ghost' if ghost else ''), 'r': b, 'b': grow(b, sh) if surf else b, 'sh': sh if surf else [0, 0, 0, 0], 'surf': surf, 'op': 1, 'kop': 1}

def lerp(a, b, p): return [x + (y - x) * p for x, y in zip(a, b)]

def scenario(region_at_ms, menu_from_ms, steps=None, n_images=40, region_never=False, shadow_first=None, first_repeats=1, start_box=None):
    """The page's images every 16.7 ms from the click (t_click = 0, page clock offset 0): the old menu until menu_from_ms,
    then the new one from start_box (the old box) to NEW over 200 ms; the region: OLD until region_at_ms, then both."""
    start_box = start_box or OLD
    pics, shown = [], 0
    for i in range(n_images):
        t = 16.7 * (i + 1)
        if t < menu_from_ms:
            pics.append((t, [menu(1, OLD, sh=[0, 0, 0, 0])]))
            continue
        # its first picture (on the old box) for first_repeats images, then var(--ease-out)-like over 200 ms
        lin = 0.0 if shown < first_repeats else min(1.0, (shown - first_repeats + 1) * 16.7 / 200.0)
        p = 1 - (1 - lin) ** 3
        shown += 1
        ms = [menu(2, lerp(start_box, NEW, p), sh=shadow_first or SH)]
        if lin < 0.6:
            ms.insert(0, menu(1, OLD, sh=[0, 0, 0, 0], ghost=True, surf=False))
        pics.append((t, ms))
    frames = [[t, ms] for t, ms in pics]
    rt = {'start': [1], 'frames': frames, 'ev': [[10.0, 'click']]}
    samples = []
    for j in range(0, int(16.7 * n_images + 60), 4):
        reg = OLD_REGION if (region_never or j < region_at_ms) else BOTH_REGION
        samples.append((j / 1000.0, (reg, WIN)))
    return rt, samples

def run(rt, samples, off=(0.0, 1.0)):
    return judge(0.0, off, rt, samples, K, PG)

# 1. the fix: the region at 60 ms, the new menu from 80 ms -> green, the exception used (its shadow top above the edge)
rt, s = scenario(60, 80)
j = run(rt, s)
check('fix: region first, menu then: green', not j['reasons'], j['reasons'])
check('fix: the exception is the shadow top at the edge, one image, <= 32 px', len(j['exception']) == 1 and j['exception'][0]['topPx'] <= 32, j['exception'])

# 2. the published bug: the menu drawn at once, the region 110 ms later -> red (images out, late in images)
rt, s = scenario(110, 10)
j = run(rt, s)
check('bug: menu before its region: red, images out', j['outImages'] >= 3 and any('outside' in r for r in j['reasons']), j)
check('bug: late in images', j['lateImages'] >= 3, j['lateImages'])

# 3. a region that never comes (the page shows its menu after 1 s anyway) -> red
rt, s = scenario(10 ** 6, 1010, n_images=90, region_never=True)
j = run(rt, s)
check('stuck region: red (not shown within the limit, images out)', any('not shown within' in r for r in j['reasons']) and j['outImages'] > 0, j['reasons'])

# 4. a page that waits but the region lags in images (menu shown, region 3 images later): red even without being out?
rt, s = scenario(130, 80)
j = run(rt, s)
check('region late in images: red', j['lateImages'] >= 2 and j['reasons'], j['reasons'])

# 5. the exception's bounds: the same first picture for 3 images (> 2) -> red
rt, s = scenario(60, 80, first_repeats=3)
j = run(rt, s)
check('exception: 3 identical first images (> 2): red', j['outImages'] >= 1, j)
rt, s = scenario(60, 80, first_repeats=2)
j = run(rt, s)
check('exception: 2 identical first images: green', not j['reasons'] and len(j['exception']) == 2, (j['reasons'], j['exception']))

# 6. a deeper shadow than its reach is not excused: the menu's own surface above the region -> red
rt, s = scenario(60, 80, start_box=[152, 70, 452, 440])
j = run(rt, s)
check('exception: the surface itself above the region: red', j['outImages'] >= 1, j)

# 7. a cut on another side (left) is never excused
rt, s = scenario(60, 80, shadow_first=[160, 32, 48, 64])
j = run(rt, s)
check('exception: a cut on the left: red', j['outImages'] >= 1, j)

# 8. the region's top not at the page area's top (no edge there): the shadow cut is red
PG_LOW = (0, 60, 1280, 1000)
rt, s = scenario(60, 80)
j = judge(0.0, (0.0, 1.0), rt, s, K, PG_LOW)
check('exception: region top not at the page area top: red', j['outImages'] >= 1, j)

# 9. a page image after the first picture (moved) that is cut is red
def moved_cut():
    rt, s = scenario(60, 80)
    for f in rt['frames']:
        if 120 < f[0] < 140:
            f[1] = [menu(2, [104, 60, 400, 440])]   # its surface itself above the region, after it moved
    return rt, s
rt, s = moved_cut()
j = run(rt, s)
check('a cut image after the first picture: red', j['outImages'] >= 1, j)

# 10. too few images, and an imprecise clock -> red
rt, s = scenario(60, 80, n_images=5)
j = run(rt, s)
check('too few page images: red', any('page images judged' in r for r in j['reasons']), j['reasons'])
rt, s = scenario(60, 80)
j = run(rt, s, off=(0.0, 25.0))
check('page clock tied within 25 ms: red', any('page clock' in r for r in j['reasons']), j['reasons'])

# 11. the next image counts: a region that shrinks under a menu one image later -> red
rt, s = scenario(60, 80)
s = [(t, (OLD_REGION, WIN)) if 0.3 < t < 0.32 else (t, v) for t, v in s]
j = run(rt, s)
check('region shrinking under a drawn menu (next image): red', j['outImages'] >= 1, j['reasons'])
check('region shrinking: every other sample kept (the case is well formed)', j['sampler']['dropped'] == 0 and j['sampler']['maxHoleMs'] <= 4.5, j['sampler'])

# 12. what a red records (never a verdict): which bound refused the exception, the region sample judged and its age
rt, s = moved_cut()
j = run(rt, s)
cut = [d for o in j['out'] for d in o['menus'] if d['new'] and d.get('bounds')]
check('recorded: a moved cut says « not its first picture » and its sample age',
      cut and cut[0]['bounds']['firstPictureDiffPx'] > 0.5 and cut[0]['sampleAgeMs'] is not None and 0 <= cut[0]['sampleAgeMs'] <= 4.5, j['out'])
rt, s = scenario(130, 80)
j = run(rt, s)
check('recorded: a late image with the sample judged, its age and the next sample',
      j['late'] and all(x['sampleAgeMs'] is not None and x['nextSampleMs'] is not None and x['nextSampleMs'] > x['ms'] for x in j['late']), j['late'])

# 13. a hole in the region samples (reads dropped in the middle of a change) is recorded with its length
rt, s = scenario(60, 80)
s = [(t, (None, WIN)) if 0.040 <= t <= 0.075 else (t, v) for t, v in s]
j = run(rt, s)
check('recorded: dropped region samples and the longest hole', j['sampler']['dropped'] >= 8 and j['sampler']['maxHoleMs'] >= 36, j['sampler'])

# 14. the page's own clock: its click, the host's answers, its first new image (no tie to this process needed)
rt, s = scenario(60, 80)
rt['answers'] = [[65.0, 'bubble.region', 7]]; rt['posts'] = [[40.0, 7, 30, 0, 0, 0]]
j = run(rt, s)
check('recorded: page clock (answer before the first new image)',
      j['pageClock'].get('answers') == [[55.0, 'bubble.region', 7]] and j['pageClock'].get('firstNewMs') == round(16.7 * 5 - 10.0, 1), j['pageClock'])

# 15. the raw file of a red replays to the same verdict (r41_rejudge.py: JSON lists back to tuples)
import importlib.util, json as _json
spec = importlib.util.spec_from_file_location('r41_rejudge', ROOT / 'tests' / 'chat' / 'r41_rejudge.py')
RJ = importlib.util.module_from_spec(spec); spec.loader.exec_module(RJ)
rt, s = scenario(110, 10)
direct = run(rt, s)
raw = _json.loads(_json.dumps({'label': 'bug', 'tClick': 0.0, 'off': (0.0, 1.0), 'k': K, 'pageArea': PG, 'probe': rt,
                               'samples': [[t, v] for t, v in s] + [[0.5, None], [0.6, ['error', 'x']]], 'reasons': direct['reasons']}))
tmp = ROOT / 'build' / 'r41-rejudge-test-raw.json'
tmp.parent.mkdir(parents=True, exist_ok=True); tmp.write_text(_json.dumps(raw), encoding='utf-8')
try:
    again = RJ.rejudge(RJ.load(tmp))
    check('rejudge: the raw file gives the same verdict', again['reasons'] == direct['reasons'] and again['outImages'] == direct['outImages']
          and again['lateImages'] == direct['lateImages'], (again['reasons'], direct['reasons']))
    check('rejudge: the timeline lists images and region changes', any('image' in r[1] for r in RJ.timeline(RJ.load(tmp), -20, 400))
          and any('region' in r[1] for r in RJ.timeline(RJ.load(tmp), -20, 400)))
finally:
    tmp.unlink()

print(f'{len(failures)} failure(s)')
sys.exit(1 if failures else 0)
