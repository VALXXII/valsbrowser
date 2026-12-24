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

# 16. the excuse (region read before its change), on the four real reds of 23 Dec as their logs give them (screen px =
#     CSS px: k 1, window at 0,0; times in ms after the click on both clocks, the page clock offset 0 with the error logged)
PGR = (4, 113, 1176, 811)
MODEL, MODE = [252, 138, 552, 469], [312, 245, 602, 469]

def real(first_new, regions, dropped=(), posts=(), answers=(), click=40.0, err=2.0, old=MODEL, new=MODE, sh_first=(48, 32, 48, 64),
         sh_end=(0, 0, 44, 44), sh_old=(0, 0, 44, 44), n_before=5, n_after=40, next_override=None):
    """Page images every 16.7 ms: the old menu, then from first_new the new one on the old box (its first picture), moving
    to its own box over 200 ms (ease-out), its shadow sh_end once there. Region readings every 4 ms plus one at each change
    of `regions` [(from_ms, box)], none (dropped) inside each `dropped` (a, b); next_override (a, b, box) replaces readings."""
    frames = []
    for i in range(n_before, 0, -1):
        t = first_new - 16.7 * i
        if t > -40:
            frames.append([t, [menu(1, old, sh=list(sh_old))]])
    for i in range(n_after):
        t = first_new + 16.7 * i
        lin = 0.0 if i == 0 else min(1.0, i * 16.7 / 200.0); p = 1 - (1 - lin) ** 3
        sh = list(sh_first) if lin < 1.0 else list(sh_end)
        frames.append([t, [menu(2, lerp(old, new, p), sh=sh)]])
    rt = {'start': [1], 'frames': frames, 'ev': [[click, 'click']], 'posts': [list(p) for p in posts], 'answers': [list(a) for a in answers]}
    times = sorted(set([x * 4.0 for x in range(-12, int((first_new + 16.7 * n_after + 40) / 4))] + [r[0] for r in regions]))
    def region_at(t):
        cur = regions[0][1]
        for t0, b in regions:
            if t0 <= t: cur = b
        if next_override and next_override[0] <= t < next_override[1]: cur = next_override[2]
        return tuple(cur)
    samples = [(t / 1000.0, (None if any(a < t < b for a, b in dropped) else region_at(t), (0, 0, 1280, 900))) for t in times]
    return rt, samples, (0.0, err)

def jr(rt, s, off): return judge(0.0, off, rt, s, 1.0, PGR)

R18 = dict(first_new=106.0, click=83.7, err=2.87, regions=[(-50, (252, 138, 596, 513)), (93, (252, 138, 650, 533)), (117, (204, 113, 650, 533)), (337, (264, 213, 650, 533))],
           posts=[(87.9, 191, 291, 54, 20, 24), (88.9, 192, 316, 54, 20, 72), (326.0, 193, 216, 54, 20, 12)],
           answers=[(97.9, 'layout', 0), (98.1, 'bubble.region', 191), (99.6, 'layout', 0), (104.7, 'bubble.region', 192), (332.7, 'bubble.region', 193)],
           sh_end=(48, 32, 48, 64))
R20 = dict(first_new=84.1, click=58.4, err=7.62, regions=[(-50, (252, 138, 596, 513)), (80, (252, 138, 650, 533)), (86, (204, 113, 650, 533)), (313, (264, 213, 650, 533))],
           posts=[(63.7, 213, 291, 54, 20, 24), (65.4, 214, 316, 54, 20, 72), (303.9, 215, 216, 54, 20, 12)],
           answers=[(73.5, 'layout', 0), (73.6, 'bubble.region', 213), (77.3, 'layout', 0), (81.3, 'bubble.region', 214), (309.6, 'bubble.region', 215)],
           sh_end=(48, 32, 48, 64))
G13 = dict(first_new=65.9, click=42.2, err=2.24, regions=[(-50, (264, 213, 650, 533)), (75, (252, 138, 650, 533)), (374, (252, 138, 596, 513))],
           posts=[(46.8, 139, 291, 54, 20, 24), (287.1, 140, 291, 0, 0, 24)], answers=[(56.2, 'layout', 0), (64.4, 'bubble.region', 139), (375.4, 'bubble.region', 140)],
           old=MODE, new=MODEL, sh_old=(48, 32, 48, 64), sh_first=(0, 0, 48, 64), sh_end=(0, 0, 44, 44))
G7 = dict(G13, first_new=53.1, click=24.1, err=12.4, regions=[(-50, (264, 213, 650, 533)), (42, (252, 138, 650, 533)), (285, (252, 138, 596, 513))],
          posts=[(27.8, 73, 291, 54, 20, 24), (269.7, 74, 291, 0, 0, 24)], answers=[(42.5, 'layout', 0), (48.1, 'bubble.region', 73), (274.0, 'bubble.region', 74)])

j = jr(*real(**R20))
check('real main round 20 (model -> mode): green, the excuse used once (reading after +1.9 ms) with the named exception',
      not j['reasons'] and len(j['excused']) == 1 and j['excused'][0]['seq'] == 214 and j['excused'][0]['namedToo'] and len(j['exception']) == 1, (j['reasons'], j['excused'], j['out']))
j = jr(*real(**R18, dropped=[(104.7, 117)]))
check('real main round 18 as read (first reading holding the image +11 ms, the ones between dropped): red, « no kept reading within 8 ms »',
      j['outImages'] == 1 and any('no kept reading within 8 ms' in r for r in j['reasons']), (j['reasons'], j['excused']))
j = jr(*real(**R18))
check('real main round 18 with the readings between kept (still the older region): red, « does not hold it either »',
      j['outImages'] == 1 and any('does not hold it either' in r for r in j['reasons']), j['reasons'])
j = jr(*real(**G13, dropped=[(64.4, 75)]))
check('real group round 13 as read (late; first reading holding the box +9.1 ms): red, « no kept reading within 8 ms »',
      j['lateImages'] == 1 and j['outImages'] == 0 and any('no kept reading within 8 ms' in r for r in j['reasons']), (j['reasons'], j['excusedLate']))
j = jr(*real(**G7))
check('real group round 7 (clock tied within 12.4 ms): red as before', any('page clock tied within 12.4' in r for r in j['reasons']), j['reasons'])
j = jr(*real(**dict(G13, regions=[(-50, (264, 213, 650, 533)), (70, (252, 138, 650, 533)), (374, (252, 138, 596, 513))]), dropped=[(64.4, 70)]))
check('group round 13 with its reading after at +4.1 ms: green, the excuse used for « late »',
      not j['reasons'] and len(j['excusedLate']) == 1 and j['excusedLate'][0]['seq'] == 139, (j['reasons'], j['excusedLate']))

# 17. what stays red: the region really after the image, an answer for an older size, the reading an image later
late5 = dict(R20, regions=[(-50, (252, 138, 596, 513)), (80, (252, 138, 650, 533)), (89.1, (204, 113, 650, 533)), (313, (264, 213, 650, 533))],
             answers=[(73.5, 'layout', 0), (73.6, 'bubble.region', 213), (89.5, 'bubble.region', 214), (309.6, 'bubble.region', 215)])
j = jr(*real(**late5))
check('a region 5 ms after the image (its answer after it too): red, the last answer before it is for the older size',
      j['outImages'] >= 1 and any('older seq before the image (213, asked 214)' in r for r in j['reasons']), j['reasons'])
j = jr(*real(**dict(late5, answers=[(89.5, 'bubble.region', 214), (309.6, 'bubble.region', 215)])))
check('the same with no answer at all before the image: red, « no answer for seq 214 before the image »',
      j['outImages'] >= 1 and any('no answer for seq 214 before the image' in r for r in j['reasons']), j['reasons'])
late5b = dict(R20, regions=[(-50, (252, 138, 596, 513)), (80, (252, 138, 650, 533)), (89.1, (204, 113, 650, 533)), (313, (264, 213, 650, 533))])
j = jr(*real(**late5b))
check('a region 5 ms after the image, the answer said before it: red, the reading after (+3.9 ms) does not hold it',
      j['outImages'] >= 1 and any('does not hold it either' in r for r in j['reasons']), j['reasons'])
older = dict(R20, answers=[(73.5, 'layout', 0), (73.6, 'bubble.region', 213), (309.6, 'bubble.region', 215)])
j = jr(*real(**older))
check('an answer for an older seq only: red, « answer for an older seq (213, asked 214) »',
      j['outImages'] >= 1 and any('older seq before the image (213, asked 214)' in r for r in j['reasons']), j['reasons'])
j = jr(*real(**R20, next_override=(95, 110, (252, 138, 650, 533))))
check('an image outside in the reading one image later: red, never excused',
      j['outImages'] >= 1 and any('one image later (never excused)' in r for r in j['reasons']) and not j['excused'], j['reasons'])

print(f'{len(failures)} failure(s)')
sys.exit(1 if failures else 0)
