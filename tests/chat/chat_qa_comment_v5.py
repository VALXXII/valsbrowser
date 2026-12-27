#!/usr/bin/env python3
"""Mode Commentaire v5, real-window pass of the host (fake agent), frame by frame.

    CHAT_QA_BUILD=chat-cv5 python tests/chat/chat_qa_comment_v5.py   # -> build/chat-qa/comment-v5/report.json + frames

  R39   the bubble stays glued to its element at every image while the page scrolls: wheel, fast wheel, scrollbar, keyboard.
        Measured on the screen's pixels (GDI, ~8 ms): a magenta element and the bubble's dark surface, one column each;
        the gap between their edges must not change (a lag of one image shows as the scroll's step in pixels).
  R39b  the element passes under the page area's top / bottom edge: the bubble passes under it like the content (never
        drawn over the browser's bars, same offset to the last image).
  R40   the diff « en grand »: the handle (real mouse drag) widens / heightens the bubble, its anchored corner fixed, never
        beyond the page area, never below 320 × its size before; Échap gives the size of before back.
  R41   menu -> menu (model -> mode, mode -> model, model -> Effort): every image the PAGE draws (its menus, their
        shadows) inside the window region the host had set at that image and one image later, on one clock; the region
        holding the new menu from its first image; the new menu shown within 1 s; no image without a menu (gap), no black
        image (flash). One named exception, bounded and printed at every run: the new menu's shadow top on its first
        picture, at the page area's top edge (see R41_PROBE / r41_judge).

Same guards as tests/chat/chat_qa.py. The real pointer and keyboard are used: only when the computer is free.
"""
from __future__ import annotations
import ctypes
import ctypes.wintypes as W
import json
import subprocess
import sys
import threading
import time
import traceback

import chat_qa as C
from chat_qa import Q
import chat_qa_comment as CC
import chat_qa_comment_v2 as V
import chat_qa_comment_v3 as V3
import chat_qa_comment_v4b as V4

OUT = C.QA / 'comment-v5'
report = {'steps': [], 'measures': {}, 'captures': []}
u32 = ctypes.windll.user32
grab = V4.fast_grab


def step(name, ok, detail=''):
    report['steps'].append({'step': name, 'ok': bool(ok), 'detail': str(detail)})
    print(('PASS ' if ok else 'FAIL ') + name + (' — ' + str(detail) if detail else ''), flush=True)
    return bool(ok)


def mark():
    return len(C.log_text())


def logged(pattern, after=0, timeout=15.0):
    return C.wait_log(pattern, timeout, after)


def capture(name):
    try:
        path = C.grab(f'comment-v5/{name}')
        report['captures'].append(path.name)
    except Exception as e:
        print('capture failed', name, e)


def save_png(frame, name):
    from PIL import Image
    w, h, raw = frame
    Image.frombuffer('RGBA', (w, h), raw, 'raw', 'BGRA', 0, 1).convert('RGB').save(OUT / name)
    report['captures'].append(name)


def save_raw(data, name):
    """A red R41 switch's raw inputs (probe, region samples, clock), for tests/chat/r41_rejudge.py."""
    (OUT / name).write_text(json.dumps(data, ensure_ascii=False, default=str), encoding='utf-8')
    report['captures'].append(name)


def r41_red_lines(label, j, m):
    """One line per red image of an R41 switch: which bound failed, and the region sample it was judged on (its age)."""
    pc = j.get('pageClock') or {}
    sp = j.get('sampler') or {}
    out = [f"R41 · {label}: RED detail — clock trips {m.get('clockTripsMs')} ms (best half {j.get('clockErrorMs')}); "
           f"page clock from its click: first new image {pc.get('firstNewMs')}, answers {pc.get('answers')}; "
           f"region samples kept {sp.get('kept')}, dropped {sp.get('dropped')} {sp.get('droppedMs')}, longest hole {sp.get('maxHoleMs')} ms; "
           f"page area before {m.get('pageArea')} after {m.get('pageAreaAfter')}"]
    for o in j.get('out', []):
        for d in o['menus']:
            b = d.get('bounds') or {}
            failed = [n for n, bad in (('not the new menu', not d['new']), ('no region sample', d['over'] is None),
                                       ('not its first picture', (b.get('firstPictureDiffPx') or 0) > R41_PX),
                                       ('another side', (b.get('otherSidesOverPx') or 0) > R41_PX),
                                       ('beyond its shadow top', (b.get('topOverPx') or 0) > (b.get('topBoundPx') or 0)),
                                       ('its surface above', (b.get('surfaceTopBelowRegionTopPx') or 0) < -R41_PX),
                                       ('region top not at the page area top', abs(b.get('regionTopMinusPageTopPx') or 0) > R41_EDGE_PX),
                                       ('more than the images allowed', (b.get('exceptionImagesBefore') or 0) >= R41_EXCEPTION_IMAGES)) if bad]
            out.append(f"R41 · {label}: OUT image {o['ms']} ms — menu {d['id']} {d['c']!r} new={d['new']} judged on the {d['which']} sample "
                       f"{d['sampleMs']} ms (age {d['sampleAgeMs']} ms) region {d['region']}: over L/T/R/B {d['over']}; "
                       f"surface {d['r']} box {d['b']} shadow {d['sh']} op {d['op']}/{d['kop']}; bounds {b}; exception refused by: {failed or ['nothing (count)']}; "
                       f"excuse refused: {o.get('excuseRefused')}")
    for x in j.get('late', []):
        out.append(f"R41 · {label}: LATE image {x['ms']} ms — menu {x['menuR']} judged on the sample {x['sampleMs']} ms (age {x['sampleAgeMs']} ms) "
                   f"region {x['region']}; next sample {x['nextSampleMs']} ms region {x['nextRegion']}; new box {j.get('newBox')}; excuse refused: {x.get('excuseRefused')}")
    return out


def mouse(flags, data=0):
    i = V._IN(); i.type = 0; i.mi = V._MI(0, 0, ctypes.c_uint32(data).value, flags, 0, 0); u32.SendInput(1, ctypes.byref(i), ctypes.sizeof(V._IN))


def wheel(notches, every):
    for _ in range(abs(notches)):
        mouse(0x0800, -120 if notches > 0 else 120); time.sleep(every)


# ---------------------------------------------------------------- pixels
def px(frame, x, y):
    w, h, raw = frame
    i = (y * w + x) * 4; return raw[i + 2], raw[i + 1], raw[i]


def magenta(c):
    r, g, b = c; return r > g + 80 and b > g + 80


def dark(c):
    return sum(c) < 200


def black(c):
    return sum(c) < 12


def run_of(frame, x, test, y0=0, y1=None):
    """First and last row (in [y0, y1)) whose pixel at column x passes `test`, or None."""
    w, h, _ = frame; y1 = h if y1 is None else y1
    rows = [y for y in range(y0, y1) if test(px(frame, x, y))]
    if not rows:
        return None
    runs = [[rows[0], rows[0]]]   # the longest continuous run (gaps of a few rows: text inside the surface)
    for y in rows[1:]:
        if y - runs[-1][1] <= 8: runs[-1][1] = y
        else: runs.append([y, y])
    best = max(runs, key=lambda r: r[1] - r[0])
    return tuple(best) if best[1] - best[0] >= 16 else None


class Strips(threading.Thread):
    """Two thin columns of the screen (the element's, the bubble's), grabbed together every ~6 ms."""
    def __init__(self, xs, top, bottom, limit=400):
        super().__init__(daemon=True); self.xs = xs; self.top = top; self.bottom = bottom; self.frames = []; self.stop = False; self.limit = limit
    def run(self):
        while not self.stop and len(self.frames) < self.limit:
            t = time.perf_counter()
            self.frames.append((t, [grab((x - 1, self.top, x + 2, self.bottom)) for x in self.xs]))
            time.sleep(max(0.0, 0.006 - (time.perf_counter() - t)))


class Frames(threading.Thread):
    def __init__(self, region, limit=80, every=0.008):
        super().__init__(daemon=True); self.region = region; self.frames = []; self.stop = False; self.limit = limit; self.every = every
    def run(self):
        while not self.stop and len(self.frames) < self.limit:
            t = time.perf_counter(); self.frames.append((t, grab(self.region)))
            time.sleep(max(0.0, self.every - (time.perf_counter() - t)))


def bubble_surface():
    """The bubble's surface on screen (#app's box in its window), or None."""
    b = V.bubble_hwnd()
    if not b:
        return None
    r = C.panel("(function(){var a=document.getElementById('app')||document.body;var r=a.getBoundingClientRect();return [r.left,r.top,r.right,r.bottom,devicePixelRatio]})()")
    wr = b[0][3]; k = r[4]
    return [int(wr[0] + r[0] * k), int(wr[1] + r[1] * k), int(wr[0] + r[2] * k), int(wr[1] + r[3] * k)]


def region_box(hwnd):
    """The window's region on screen; None when empty or when the window moved during the reading (two reads disagree).
    GetWindowRgnBox answering 0 (ERROR) is a read in the middle of a region change (test server, 10 runs a head: 2 on the jumps
    head, 9 on main, 9 on the group, in about 17 700 reads each; an immediate new read finds the region, the browser's bar never
    changes): read again at once, up to 5 times. Still 0: the window really has no region — its whole rect is returned, so the
    check stays red for a real defect (never hidden as None)."""
    w0 = V3.win_rect(hwnd)
    rg = W.RECT(); kind = u32.GetWindowRgnBox(hwnd, ctypes.byref(rg))
    for _ in range(5):
        if kind != 0:
            break
        rg = W.RECT(); kind = u32.GetWindowRgnBox(hwnd, ctypes.byref(rg))
    wr = V3.win_rect(hwnd)
    if kind == 1 or wr != w0:
        return None
    if kind == 0:
        return wr
    return (wr[0] + rg.left, wr[1] + rg.top, wr[0] + rg.right, wr[1] + rg.bottom)


def find_scrollbar(pg):
    """The page's vertical scrollbar as the screen shows it: its width as the page counts it (innerWidth - clientWidth: 0
    for an overlay scrollbar), the thumb drawn in the last 20 px of the page area once the pointer rests there (an overlay
    scrollbar appears on hover), the press point in the middle of the thumb, and the page's hit test at that point."""
    out = {'width': C.page('innerWidth-document.documentElement.clientWidth'), 'scrollY': C.page('scrollY')}
    l, t, r, b = pg[2] - 20, pg[1], pg[2], pg[3]
    out['pointer'] = (pg[2] - 4, pg[1] + 60); u32.SetCursorPos(*out['pointer'])
    for _ in range(12):   # up to ~1.2 s for the thumb to be drawn
        time.sleep(0.1)
        w, h, raw = grab((l, t, r, b))
        rows = {}
        for y in range(h):
            hit = [x for x in range(w) if sum(px((w, h, raw), x, y)) < 600]   # not the page's white: the thumb (grey)
            if len(hit) >= 2: rows[y] = hit
        runs = []   # the longest vertical run of such rows (a 1 px border line of the page is not a thumb)
        for y in sorted(rows):
            if runs and y - runs[-1][-1] <= 2: runs[-1].append(y)
            else: runs.append([y])
        best = max(runs, key=len) if runs else []
        if len(best) >= 20:
            cols = [x for y in best for x in rows[y]]
            out['thumb'] = (l + min(cols), t + best[0], l + max(cols) + 1, t + best[-1] + 1)
            break
    if out.get('thumb'):
        th = out['thumb']; x = (th[0] + th[2]) // 2; y = th[1] + min(20, (th[3] - th[1]) // 2)
        out['press'] = (x, y)
        dpr = C.page('devicePixelRatio') or 1
        out['hit'] = C.page(f"(function(){{var e=document.elementFromPoint({(x - pg[0]) / dpr},{(y - pg[1]) / dpr});"
                            "return e?e.tagName.toLowerCase()+(e.id?'#'+e.id:'')+(e.className&&e.className.baseVal===undefined?'.'+String(e.className).split(' ').join('.'):''):null})()")
    return out


# ---------------------------------------------------------------- R39 / R39b
def follow(label, act, edge="bottom"):
    """Scroll with `act`; per image, the gap between the element's edge and the bubble's (pixels) must not change."""
    V.front(); time.sleep(0.15)
    pg = CC.page_widget(); el = CC.element_screen('#qa-mag'); sf = bubble_surface(); bh = V.bubble_hwnd()
    if not sf or not bh:
        return step(f'R39 · {label}: the bubble is open', False)
    xm = (el[0] + el[2]) // 2; xb = (sf[0] + sf[2]) // 2
    top, bottom = pg[1], pg[3]
    s = Strips([xm, xb], top, bottom); regions = V3.Sampler(lambda: region_box(bh[0][0])); s.start(); regions.start(); time.sleep(0.12)
    m0 = mark(); act(); time.sleep(0.6); s.stop = True; regions.stop = True; s.join(); regions.join()
    y0, y1 = 0, pg[3] - pg[1]
    # R39b: the window's region never goes over the browser's bars (the page area's edges)
    t0 = regions.samples[0][0] if regions.samples else 0
    over = [(round((t - t0) * 1000), r) for t, r in regions.samples if isinstance(r, tuple) and len(r) == 4 and (r[1] < pg[1] - 1 or r[3] > pg[3] + 1)]
    bars = len(over)
    rows = []; blacks = 0
    for t, (fm, fb) in s.frames:
        rm = run_of(fm, 1, magenta, y0, y1); rb = run_of(fb, 1, dark, y0, y1)
        if rb and any(black(px(fb, 1, y)) for y in range(rb[0], rb[1] + 1)): blacks += 1
        if not rm or not rb:
            rows.append((t, None)); continue
        a, b = (rm[1], rb[1]) if edge == 'bottom' else (rm[0], rb[0])
        clipped = a <= y0 + 1 or a >= y1 - 2 or b <= y0 + 1 or b >= y1 - 2
        rows.append((t, None if clipped else (a, b - a)))
    seen = [r for _, r in rows if r]
    if len(seen) < 3:
        f0 = s.frames[0][1] if s.frames else None
        diag = {'frames': len(s.frames), 'seen': len(seen), 'element': el, 'surface': sf, 'page': pg,
                'firstMagenta': run_of(f0[0], 1, magenta, y0, y1) if f0 else None, 'firstDark': run_of(f0[1], 1, dark, y0, y1) if f0 else None}
        if f0:
            from PIL import Image
            for i, fr in enumerate(f0):
                w_, h_, raw = fr; Image.frombuffer('RGBA', (w_, h_), raw, 'raw', 'BGRA', 0, 1).convert('RGB').resize((30, h_)).save(OUT / f'r39-{label}-colonne-{i}.png')
        return step(f'R39 · {label}: measurable (element and bubble seen together)', False, diag)
    base = seen[0][1]
    devs = [g - base for _, g in seen]
    moves = [abs(b[0] - a[0]) for a, b in zip(seen, seen[1:]) if b[0] != a[0]]
    step_px = round(sorted(moves)[len(moves) // 2], 1) if moves else 0
    bad = [d for d in devs if abs(d) > 2]
    lag = [l for l in C.log_text()[m0:].splitlines() if 'anchor: the page' in l]
    m = {'frames': len(s.frames), 'measured': len(seen), 'scrolled_px': (seen[0][0] - seen[-1][0]), 'medianStepPx': step_px,
         'maxGapChangePx': max((abs(d) for d in devs), default=0), 'imagesOff': len(bad), 'offValues': bad[:12],
         'barChanged': bars, 'overBars': over[:6], 'page': pg, 'blackImages': blacks, 'hostLatency': lag[-2:]}
    report['measures']['r39-' + label] = m
    moved = abs(m['scrolled_px']) > 20
    step(f'R39 · {label}: the page scrolled and the bubble was measured against its element ({len(seen)} images)', moved, m)
    # decision 5 (24 Nov 2026): ± 2 px at every image is an objective — reported, never a failure
    C.objective('suivi-2px', moved and not bad, {'maxGapChangePx': m['maxGapChangePx'], 'imagesOff': m['imagesOff'], 'images': len(seen)}, f'comment-v5 R39 {label}')
    step(f'R39b · {label}: never drawn over the browser\'s bar, no black image', bars == 0 and blacks == 0, {'barChanged': bars, 'blackImages': blacks})
    return not bad


def edge_rule(label, show, hide):
    """#130 C rules 2 and 6 at an edge, at rest: the element whole on screen — its bubble whole in the page area (8 px from
    its edges); the element gone past the edge — its bubble gone with it (empty region, never held at the edge); back —
    whole again, next to it. `show` / `hide` scroll the page there."""
    bh = V.bubble_hwnd(); pg = CC.page_widget(); seen = {}
    for name, act in (('shown', show), ('gone', hide), ('back', show)):
        act(); time.sleep(0.5)
        r = None
        for _ in range(5):   # a reading while the window moves is None: read again
            r = region_box(bh[0][0]) if bh else None
            if r is not None: break
            time.sleep(0.1)
        seen[name] = {'element': CC.element_screen('#qa-mag'), 'region': r}
    def whole(s):
        e, r = s['element'], s['region']
        return e[1] >= pg[1] and e[3] <= pg[3] and r is not None and r[1] >= pg[1] + 7 and r[3] <= pg[3] - 7 and not (r[0] < e[2] and r[2] > e[0] and r[1] < e[3] and r[3] > e[1])
    gone = seen['gone']['element'][1] >= pg[3] and (seen['gone']['region'] is None or seen['gone']['region'][3] - seen['gone']['region'][1] <= 0)
    report['measures']['rule-' + label] = {**seen, 'page': pg}
    return step(f'R39b · {label}: element on screen — its bubble whole (8 px inside the page area, not over it); element gone past the edge — its bubble gone with it; back — whole again',
                whole(seen['shown']) and gone and whole(seen['back']), {**seen, 'page': pg})


def edge_frames(label, act, near):
    """A few full images of the bubble passing under an edge of the page area (proof for R39b)."""
    sf = bubble_surface(); pg = CC.page_widget()
    if not sf:
        return
    y = pg[1] if near == 'top' else pg[3]
    region = (max(0, sf[0] - 30), max(0, y - 60), sf[2] + 30, y + 60)
    f = Frames(region, 60, 0.012); f.start(); time.sleep(0.05); act(); time.sleep(0.5); f.stop = True; f.join()
    for i, (_, fr) in enumerate(f.frames[:: max(1, len(f.frames) // 8)][:8]):
        save_png(fr, f'r39b-{label}-{i:02d}.png')


# ---------------------------------------------------------------- R41
# R41 is judged image by image (coordinator's decision, 22 Dec 2026). Each image the page draws (its requestAnimationFrame,
# after its own callbacks) is compared with the window region the host had set then (GetWindowRgnBox, ~4 ms), on one
# clock. It used to be a fixed 60 ms from the check's click: on the test server the DevTools click alone reached the page
# 30 to 48 ms after the check's clock (median), sometimes 285 ms. The check went red with nothing drawn outside (mode ->
# model: red 5 times in 20 with 0 images out), and could not see a cut image drawn before those 60 ms.
#   red when  an image draws a menu (surface + shadow, or its fading content) outside the region of its time, or of one
#             image later (what DWM composes next);
#             the region does not hold the new menu's box at the first image that shows the new menu (late in images);
#             the new menu is not shown within R41_LIMIT_MS of the click (a region that never comes: the page waits for it);
#             fewer than R41_MIN_IMAGES page images, or a page clock tied to this one less precisely than R41_CLOCK_MS;
#             an image with no menu (gap) or a black image (flash), on the screen's own pixels as before.
#   ONE named exception, bounded and printed at every run: the top of the new menu's SHADOW on its first picture (it
#   starts on the old box), where the region stops at the page area's top edge (the host never shows the bubble over the
#   browser's bars). Only the top side, at most its shadow's top reach, its surface itself inside the region, the region's
#   top within R41_EDGE_PX of the page area's top, and only the new menu's starting picture: page images identical to its
#   first one (nothing moved yet), at most R41_EXCEPTION_IMAGES of them.
#   ONE excuse, counted and printed at every run: an image red ONLY against the region reading before it (that reading
#   can come from before the change: the window moving drops readings) is excused when, on the page's own clock, the
#   host's « bubble.region » answer for the last size the page asked before the image came before the image (the host
#   sets the region before it answers: tests/chat/r41_host_order_test.py), and the first kept reading after the image,
#   within R41_AFTER_MS, holds it (named exception's bounds as above). The same for « late ». The reading one image later
#   is never excused. No answer, an answer for an older size, no reading within R41_AFTER_MS: red, and it says which.
R41_LIMIT_MS = 1000           # generous: about ten times what the host takes; the page's own wait gives up at 1000 ms too
R41_SAMPLE_S = 1.3            # the region and the page sampled that long after the click (the limit + one image + margin)
R41_NEXT_MS = 17              # one image later
R41_CLOCK_MS = 10             # half the best DevTools round trip that ties the page's clock to this one
R41_MIN_IMAGES = 10           # the page drew at least that many images in the window judged
R41_EDGE_PX = 2               # the region's top at the page area's top: the host rounds its room to whole CSS px
R41_EXCEPTION_IMAGES = 2      # one picture, sampled twice when the page's images are late (seen 3 times in 40 under load)
R41_PX = 0.5                  # sub-pixel: CSS boxes against whole screen pixels
R41_AFTER_MS = 8              # the excuse below: the first kept region reading after the image, at most that much later

# In the bubble's page: every image (requestAnimationFrame) records each drawn menu — its surface box, its box with its
# shadow's reach, whether its surface is drawn — and the page's clicks; also its `bubble.size` / `bubble.region` traffic
# (shown in the report, not judged).
R41_PROBE = r"""(function(){
  var now = function(){ return performance.timeOrigin + performance.now(); };
  var ids = window.__r41ids || (window.__r41ids = new WeakMap()), seq = window.__r41seq || 0;
  var id = function(m){ if (!ids.has(m)) { seq += 1; window.__r41seq = seq; ids.set(m, seq); } return ids.get(m); };
  var T = window.__r41 = {start: [], frames: [], ev: [], posts: [], answers: []};
  document.querySelectorAll('.menu').forEach(function(m){ T.start.push(id(m)); });
  if (!window.__r41Wrapped) {
    try {
      var wv = window.chrome.webview, post = wv.postMessage.bind(wv);
      wv.postMessage = function(m){ try { if (m && m.type === 'bubble.size' && window.__r41) window.__r41.posts.push([now(), m.seq || 0, m.overflowTop || 0, m.overflowRight || 0, m.overflowBottom || 0, m.overflowLeft || 0]); } catch(e){} return post(m); };
      wv.addEventListener('message', function(e){ var d = e.data; if (window.__r41 && d && (d.type === 'layout' || d.type === 'bubble.region')) window.__r41.answers.push([now(), d.type, d.seq || 0]); });
      document.addEventListener('click', function(){ if (window.__r41) window.__r41.ev.push([now(), 'click']); }, true);
      window.__r41Wrapped = true;
    } catch (e) { T.wrapErr = String(e); }
  }
  var reach = function(cs){   // the shadow's reach around the box: blur + spread - offset (left, top, right, bottom)
    var s = cs.boxShadow; if (!s || s === 'none') return [0, 0, 0, 0];
    var n = (s.replace(/rgba?\([^)]*\)/g, '').match(/-?[\d.]+px/g) || []).map(parseFloat);
    if (n.length < 3) return [0, 0, 0, 0]; var ox = n[0], oy = n[1], b = n[2], sp = n[3] || 0;
    return [Math.max(0, b + sp - ox), Math.max(0, b + sp - oy), Math.max(0, b + sp + ox), Math.max(0, b + sp + oy)];
  };
  var end = now() + 3000;
  var f = function(){
    var t = now(), ms = [];
    document.querySelectorAll('.menu').forEach(function(m){
      var r = m.getBoundingClientRect(), cs = getComputedStyle(m), op = +cs.opacity;
      var kid = m.firstElementChild, kop = kid ? +getComputedStyle(kid).opacity : 0;
      var surf = op > 0.01 && cs.backgroundColor !== 'rgba(0, 0, 0, 0)' && cs.backgroundColor !== 'transparent';
      if (!surf && !(op > 0.01 && kop > 0.01)) return;   // nothing of it drawn
      var sh = surf ? reach(cs) : [0, 0, 0, 0], q = function(v){ return Math.round(v * 100) / 100; };
      ms.push({id: id(m), c: m.className, r: [q(r.left), q(r.top), q(r.right), q(r.bottom)],
               b: [q(r.left - sh[0]), q(r.top - sh[1]), q(r.right + sh[2]), q(r.bottom + sh[3])], sh: sh, surf: surf, op: q(op), kop: q(kop)});
    });
    T.frames.push([t, ms]);
    if (t < end) requestAnimationFrame(f);
  };
  requestAnimationFrame(f);
  return T.wrapErr || '';
})()"""


def r41_clock():
    """(page epoch ms - this process's perf_counter ms, error bound ms): the best of 5 timed DevTools round trips."""
    best = None; r41_clock.trips = []
    for _ in range(5):
        t0 = time.perf_counter(); p = C.panel('performance.timeOrigin + performance.now()'); t1 = time.perf_counter()
        r41_clock.trips.append(round((t1 - t0) * 1000, 2))   # recorded: each round trip (a slow DevTools on a busy machine)
        if isinstance(p, (int, float)) and (best is None or (t1 - t0) / 2 * 1000 < best[1]):
            best = (p - (t0 + t1) / 2 * 1000, (t1 - t0) / 2 * 1000)
    return best


def region_and_rect(hwnd):
    """(the window's region on screen, the window's rect) — region_box's reading, with the rect it was read against."""
    r = region_box(hwnd)
    return (r, V3.win_rect(hwnd))


def r41_judge(t_click, off, rt, samples, k, pg):
    """The page's images against the region, everything in ms after t_click. Page boxes are CSS px of the bubble's window:
    on screen through the window's rect read with each region sample (the window may move or grow meanwhile)."""
    j = {'newBox': None, 'clockErrorMs': None, 'pageImages': 0, 'outImages': 0, 'out': [], 'exception': [], 'clickMs': None,
         'firstNewMs': None, 'lateImages': 0, 'late': [], 'excused': [], 'excusedLate': [], 'excuseRefused': [],
         'regionTimelineMs': [], 'sampler': {}, 'pageClock': {}, 'reasons': []}
    if not off or not isinstance(rt, dict):
        j['reasons'].append('no page clock or no page images (probe)'); return j
    o, err = off
    j['clockErrorMs'] = round(err, 2)
    if err > R41_CLOCK_MS:
        j['reasons'].append(f'page clock tied within {err:.1f} ms (> {R41_CLOCK_MS}): images cannot be judged')
    ms = lambda e: e - o - t_click * 1000
    j['clickMs'] = next((round(ms(t), 1) for t, n in rt.get('ev', []) if n == 'click' and ms(t) > -5), None)
    rs = [((t - t_click) * 1000, v[0], v[1]) for t, v in samples if isinstance(v, tuple) and isinstance(v[0], tuple) and len(v[0]) == 4]
    for t, r, _ in rs:
        if not j['regionTimelineMs'] or j['regionTimelineMs'][-1][1] != r:
            j['regionTimelineMs'].append((round(t), r))
    j['regionTimelineMs'] = j['regionTimelineMs'][:12]
    last = rs[-1][0] if rs else 0
    # what the region samples can tell (recorded, not judged): samples read in the middle of a move or a region change are
    # dropped (None) — between two kept samples the region is not known; the longest such hole near the switch
    near = lambda t: -50 <= t <= 600
    kept_t = [t for t, _, _ in rs if near(t)]
    dropped = [(round((t - t_click) * 1000, 1), 'none' if v is None else str(v[0]) if isinstance(v, tuple) else 'other')
               for t, v in samples if near((t - t_click) * 1000) and not (isinstance(v, tuple) and isinstance(v[0], tuple) and len(v[0]) == 4)]
    j['sampler'] = {'kept': len(kept_t), 'dropped': len(dropped), 'droppedMs': dropped[:20],
                    'maxHoleMs': round(max([b - a for a, b in zip(kept_t, kept_t[1:])] or [0]), 1),
                    'holesOver8Ms': [(round(a, 1), round(b, 1)) for a, b in zip(kept_t, kept_t[1:]) if b - a > 8][:12]}
    # the page's own clock (no tie to this process): its click, the host's answers, its first image of a new menu
    pclick = next((t for t, n in rt.get('ev', []) if n == 'click' and ms(t) > -5), None)
    def at(t):
        cur = None
        for ts, r, w in rs:
            if ts <= t: cur = (r, w, ts)
            else: break
        return cur
    def after(t):
        return next(((r, w, ts) for ts, r, w in rs if ts > t), None)
    start = set(rt.get('start', []))
    first_box = None; exc = []; shown = []; final_css = None
    # the page's own clock (page epoch ms, no tie needed): the sizes it asked for, the host's answers « region set »
    posts = sorted((p[0], p[1]) for p in rt.get('posts', []) if p[1])
    acks = sorted((a[0], a[2]) for a in rt.get('answers', []) if a[1] == 'bubble.region')

    def page_ok(e):
        """The host's answer for the last size the page asked before this image (not an older one) came before the image:
        (True, detail) or (False, why). The host sets the region before it answers (r41_host_order_test.py)."""
        asked = [s for pt, s in posts if pt < e]
        if not asked:
            return False, 'no size asked before the image'
        seq = asked[-1]
        got = [(at_, s) for at_, s in acks if at_ < e]
        mine = [at_ for at_, s in got if s == seq]
        if mine:
            return True, {'seq': seq, 'answerBeforeImageMs': round(e - mine[-1], 1)}
        if got:
            return False, f'answer for an older seq before the image ({got[-1][1]}, asked {seq})'
        return False, f'no answer for seq {seq} before the image'

    def reading_after(t):
        nx = after(t)
        if nx is None or nx[2] - t > R41_AFTER_MS:
            return None, f'no kept reading within {R41_AFTER_MS} ms after the image' + ('' if nx is None else f' (next at +{nx[2] - t:.1f} ms)')
        return nx, None

    def overs(menus, rw, which):
        out = []
        for m in menus:
            if rw is None:
                out.append((m, None, None, None, which, None)); continue
            r, w = rw[0], rw[1]; sc = lambda b: (w[0] + b[0] * k, w[1] + b[1] * k, w[0] + b[2] * k, w[1] + b[3] * k)
            b, s = sc(m['b']), sc(m['r'])
            over = (r[0] - b[0], r[1] - b[1], b[2] - r[2], b[3] - r[3])
            if max(over) > R41_PX:
                out.append((m, r, over, s, which, rw[2]))
        return out

    def named_ok(entries, new_m):
        # the named exception: the new menu's shadow top, its starting picture, at the page area's top edge — nothing else
        return all(x[0] is new_m and x[1] is not None and first_box is not None
                   and all(abs(a - c) <= R41_PX for a, c in zip(new_m['b'], first_box))          # its first picture (nothing moved)
                   and max(x[2][0], x[2][2], x[2][3]) <= R41_PX                                   # only the top side
                   and x[2][1] <= new_m['sh'][1] * k + R41_PX                                     # at most its shadow's top reach
                   and x[3][1] >= x[1][1] - R41_PX                                                # its surface inside
                   and abs(x[1][1] - pg[1]) <= R41_EDGE_PX                                        # the region stops at the page area's top
                   for x in entries)

    def exc_entry(t, entries, new_m):
        return {'ms': round(t, 1), 'topPx': round(max(x[2][1] for x in entries), 1), 'boundPx': round(new_m['sh'][1] * k, 1),
                'regionTop': entries[0][1][1], 'pageAreaTop': pg[1]}

    for e, menus in rt.get('frames', []):
        t = ms(e)
        if t < 0 or t > last - R41_NEXT_MS:
            continue
        j['pageImages'] += 1
        now_, nxt = at(t), at(t + R41_NEXT_MS)
        new_m = next((m for m in menus if m['id'] not in start and 'menu-ghost' not in m['c']), None)
        if new_m and j['firstNewMs'] is None:
            j['firstNewMs'] = round(t, 1); first_box = new_m['b']
        bad_now, bad_next = overs(menus, now_, 'now'), overs(menus, nxt, 'next')
        bad = bad_now + bad_next
        if new_m:
            shown.append((t, now_, new_m['r'], e)); final_css = new_m['r']
        if not bad:
            continue
        named = named_ok(bad, new_m)
        if named and len(exc) < R41_EXCEPTION_IMAGES:
            exc.append(exc_entry(t, bad, new_m))
            continue
        # red ONLY against the reading before the image (the reading an image later is never excused): excused when, on the
        # page's own clock, the host had answered the page's last size before the image, and the first kept reading after
        # the image (within R41_AFTER_MS) holds it — with the named exception's bounds, as above
        refused = None
        if bad_now and (not bad_next or named_ok(bad_next, new_m)):
            ok, why = page_ok(e)
            if not ok:
                refused = why
            else:
                ra, why2 = reading_after(t)
                if ra is None:
                    refused = why2
                else:
                    uses = overs(menus, ra, 'after') + bad_next
                    if not uses or (named_ok(uses, new_m) and len(exc) < R41_EXCEPTION_IMAGES):
                        if uses:
                            exc.append(exc_entry(t, uses, new_m))
                        j['excused'].append({'ms': round(t, 1), 'seq': why['seq'], 'answerBeforeImageMs': why['answerBeforeImageMs'],
                                             'readingBeforeMs': None if now_ is None else round(now_[2], 1), 'regionBefore': None if now_ is None else now_[0],
                                             'readingAfterMs': round(ra[2], 1), 'regionAfter': ra[0], 'namedToo': bool(uses)})
                        continue
                    refused = f'the first reading after the image (+{ra[2] - t:.1f} ms) does not hold it either'
        else:
            refused = 'red against the reading one image later (never excused)'
        j['outImages'] += 1
        j['excuseRefused'].append(refused)
        if len(j['out']) < 4:
            # everything that makes this image red, and each bound of the named exception with its value (recorded so that one
            # red run says which bound failed: never a verdict on its own)
            def entry(x):
                m, r, over, s, which, sts = x
                d = {'id': m['id'], 'c': m['c'], 'new': m is new_m, 'which': which, 'sampleMs': None if sts is None else round(sts, 1),
                     'sampleAgeMs': None if sts is None else round((t if which == 'now' else t + R41_NEXT_MS) - sts, 1),
                     'r': m['r'], 'b': m['b'], 'sh': m['sh'], 'op': m.get('op'), 'kop': m.get('kop'),
                     'over': None if over is None else [round(v, 1) for v in over], 'region': r}
                if over is not None:
                    d['bounds'] = {'firstPictureDiffPx': None if first_box is None else round(max(abs(a - c) for a, c in zip(m['b'], first_box)), 2),
                                   'otherSidesOverPx': round(max(over[0], over[2], over[3]), 1),
                                   'topOverPx': round(over[1], 1), 'topBoundPx': round(m['sh'][1] * k + R41_PX, 1),
                                   'surfaceTopBelowRegionTopPx': round(s[1] - r[1], 1),
                                   'regionTopMinusPageTopPx': r[1] - pg[1], 'exceptionImagesBefore': len(exc)}
                return d
            j['out'].append({'ms': round(t, 1), 'named': named, 'excuseRefused': refused, 'menus': [entry(x) for x in bad][:6]})
    j['exception'] = exc
    # late in images: from the first image that shows the new menu, the region holds its final box (its surface, where it
    # ends; the window's rect of the last sample) — the region must be there before the menu is. Same excuse as above:
    # the reading before the image is late, the host had answered the page's last size before it, the first kept reading
    # after it (within R41_AFTER_MS) holds the box.
    if final_css and rs:
        w = rs[-1][2]; nb = (w[0] + final_css[0] * k, w[1] + final_css[1] * k, w[0] + final_css[2] * k, w[1] + final_css[3] * k)
        j['newBox'] = [round(v, 1) for v in nb]
        holds = lambda rw: rw is not None and rw[0][0] <= nb[0] + 1 and rw[0][1] <= nb[1] + 1 and rw[0][2] >= nb[2] - 1 and rw[0][3] >= nb[3] - 1
        for t, rw, rcss, e in shown:
            if holds(rw):
                continue
            ok, why = page_ok(e)
            if ok:
                ra, why2 = reading_after(t)
                if ra is not None and holds(ra):
                    j['excusedLate'].append({'ms': round(t, 1), 'seq': why['seq'], 'answerBeforeImageMs': why['answerBeforeImageMs'],
                                             'readingBeforeMs': None if rw is None else round(rw[2], 1), 'regionBefore': None if rw is None else rw[0],
                                             'readingAfterMs': round(ra[2], 1), 'regionAfter': ra[0]})
                    continue
                refused = why2 or f'the first reading after the image (+{ra[2] - t:.1f} ms) does not hold its box either'
            else:
                refused = why
            j['lateImages'] += 1
            j['excuseRefused'].append(refused)
            if len(j['late']) < 4:   # recorded: the sample judged (its age), and the first sample after the image
                nx = after(t)
                j['late'].append({'ms': round(t, 1), 'menuR': rcss, 'region': None if rw is None else rw[0], 'excuseRefused': refused,
                                  'sampleMs': None if rw is None else round(rw[2], 1), 'sampleAgeMs': None if rw is None else round(t - rw[2], 1),
                                  'nextSampleMs': None if nx is None else round(nx[2], 1), 'nextRegion': None if nx is None else nx[0]})
    if pclick is not None:
        pm = lambda e: round(e - pclick, 1)
        first_new = next((pm(e) for e, menus in rt.get('frames', []) if e >= pclick and any(m['id'] not in start and 'menu-ghost' not in m['c'] for m in menus)), None)
        j['pageClock'] = {'firstNewMs': first_new, 'posts': [[pm(p[0]), p[1]] for p in rt.get('posts', []) if p[0] >= pclick - 50][:6],
                          'answers': [[pm(a[0]), a[1], a[2]] for a in rt.get('answers', []) if a[0] >= pclick - 50][:8]}
    if j['pageImages'] < R41_MIN_IMAGES:
        j['reasons'].append(f"{j['pageImages']} page images judged (< {R41_MIN_IMAGES})")
    why = lambda: f" (not excused: {'; '.join(sorted(set(x for x in j['excuseRefused'] if x)))})" if j['excuseRefused'] else ''
    if j['outImages']:
        j['reasons'].append(f"{j['outImages']} image(s) drawn outside the region" + why())
    if j['firstNewMs'] is None or j['firstNewMs'] > R41_LIMIT_MS:
        j['reasons'].append(f"the new menu not shown within {R41_LIMIT_MS} ms of the click (first at {j['firstNewMs']})")
    if j['lateImages']:
        j['reasons'].append(f"{j['lateImages']} image(s) of the new menu while the region did not hold its box (late in images)" + why())
    return j


def morph(label, open_first, then):
    bw = V.bubble_hwnd()
    if not bw:
        return step(f'R41 · {label}: the bubble is open', False)
    h = bw[0][0]
    V.front(); time.sleep(0.15)
    open_first(); time.sleep(0.5)
    before = C.panel("(function(){var m=document.querySelector('.menu:not(.menu-ghost)');if(!m)return null;var r=m.getBoundingClientRect();return [r.left,r.top,r.right,r.bottom,devicePixelRatio]})()")
    wr = V3.win_rect(h)
    if not before:
        return step(f'R41 · {label}: the first menu is open', False)
    k = before[4]; scr = lambda r: (int(wr[0] + r[0] * k), int(wr[1] + r[1] * k), int(wr[0] + r[2] * k), int(wr[1] + r[3] * k))
    old = scr(before)
    pg = CC.page_widget()
    probe_err = C.panel(R41_PROBE)   # before the clock below and the click: nothing added between the click and its images
    off = r41_clock()
    big = (max(0, old[0] - 160), max(0, old[1] - 160), old[2] + 160, old[3] + 160)
    f = Frames(big, 90, 0.005)
    regions = V3.Sampler(lambda: region_and_rect(h)); regions.start(); f.start(); time.sleep(0.04)
    t_click = time.perf_counter(); then(); time.sleep(R41_SAMPLE_S); f.stop = True; regions.stop = True; f.join(); regions.join()
    rt = C.panel('window.__r41')
    clock_runs = [{'errorMs': None if not off else round(off[1], 2), 'tripsMs': list(getattr(r41_clock, 'trips', []))}]
    if not off or off[1] > R41_CLOCK_MS:
        # tied less precisely than R41_CLOCK_MS: tied again once (both clocks run on, the offset holds), the better kept;
        # still over: red as before. Both are printed.
        off2 = r41_clock()
        clock_runs.append({'errorMs': None if not off2 else round(off2[1], 2), 'tripsMs': list(getattr(r41_clock, 'trips', []))})
        if off2 and (not off or off2[1] < off[1]):
            off = off2
        print(f"R41 · {label}: page clock tied again — first {clock_runs[0]['errorMs']} ms (trips {clock_runs[0]['tripsMs']}), "
              f"again {clock_runs[1]['errorMs']} ms (trips {clock_runs[1]['tripsMs']}); kept {None if not off else round(off[1], 2)} ms", flush=True)
    after = C.panel("(function(){var m=document.querySelector('.menu:not(.menu-ghost)');if(!m)return null;var r=m.getBoundingClientRect();return [r.left,r.top,r.right,r.bottom]})()")
    if not after:
        return step(f'R41 · {label}: the second menu is open', False)
    wr2 = V3.win_rect(h); new = (int(wr2[0] + after[0] * k), int(wr2[1] + after[1] * k), int(wr2[0] + after[2] * k), int(wr2[1] + after[3] * k))
    union = (min(old[0], new[0]), min(old[1], new[1]), max(old[2], new[2]), max(old[3], new[3]))
    j = r41_judge(t_click, off, rt, regions.samples, k, pg)
    if probe_err:
        j['reasons'].append('page probe: ' + str(probe_err)[:120])
    # every image on the screen's pixels: the box the two menus share is drawn (dark surface) — an image where it is not is
    # a gap; black = a flash (only the first 0.6 s: the switch)
    inter = (max(old[0], new[0]), max(old[1], new[1]), min(old[2], new[2]), min(old[3], new[3]))
    gaps = blacks = 0; shares = []
    frames = [(t, fr) for t, fr in f.frames if t - t_click <= 0.6]
    for _, fr in frames:
        n = d = b = 0
        for y in range(inter[1] - big[1] + 4, inter[3] - big[1] - 4, 4):
            for x in range(inter[0] - big[0] + 4, inter[2] - big[0] - 4, 4):
                c = px(fr, x, y); n += 1; d += dark(c); b += black(c)
        sh = round(d / max(1, n), 2); shares.append(sh)
        if sh < 0.5: gaps += 1
        if b / max(1, n) > 0.2: blacks += 1
    if gaps: j['reasons'].append(f'{gaps} image(s) without a menu (gap)')
    if blacks: j['reasons'].append(f'{blacks} black image(s) (flash)')
    pg_after = CC.page_widget()
    m = {'old': old, 'new': new, 'union': union, 'pageArea': pg, 'pageAreaAfter': pg_after, 'images': len(frames),
         'imageMs': [round((t - t_click) * 1000) for t, _ in frames][:60], 'drawnShare': shares[:60], 'emptyImages': gaps, 'blackImages': blacks,
         **{key: j[key] for key in ('newBox', 'clickMs', 'firstNewMs', 'pageImages', 'outImages', 'lateImages', 'clockErrorMs', 'regionTimelineMs', 'out', 'exception', 'reasons',
                                    'late', 'sampler', 'pageClock', 'excused', 'excusedLate', 'excuseRefused')},
         'clockTripsMs': clock_runs[0]['tripsMs'], 'clockRuns': clock_runs,
         'posts': [[round(p[0] - off[0] - t_click * 1000, 1)] + p[1:] for p in (rt or {}).get('posts', [])][:6] if off else [],
         'answers': [[round(a[0] - off[0] - t_click * 1000, 1)] + a[1:] for a in (rt or {}).get('answers', [])][:6] if off else []}
    report['measures']['r41-' + label] = m
    for i, (_, fr) in enumerate(frames):
        save_png(fr, f'r41-{label}-{i:02d}.png')
    if j['reasons']:
        # a red switch: what one run needs to settle it — the raw inputs of the judge (r41_rejudge.py replays them anywhere,
        # with no window), and one line per red image in the log itself
        save_raw({'label': label, 'tClick': t_click, 'off': off, 'clockTripsMs': m['clockTripsMs'], 'k': k, 'pageArea': pg,
                  'pageAreaAfter': pg_after, 'windowBefore': wr, 'windowAfter': wr2, 'probe': rt,
                  'samples': [[t, v] for t, v in regions.samples], 'frameMs': m['imageMs'], 'reasons': j['reasons']}, f'r41-{label}-raw.json')
        for line in r41_red_lines(label, j, m):
            print(line, flush=True)
    # the named exception, printed at every run (used or not) so that it stays visible
    if j['exception']:
        e = j['exception']
        print(f"R41 · {label}: NAMED EXCEPTION used — the new menu's shadow top cut at the page area's top edge on its first picture: "
              f"{len(e)} page image(s), {max(x['topPx'] for x in e)} px (bound {e[0]['boundPx']} px, at most {R41_EXCEPTION_IMAGES} images), "
              f"region top {e[0]['regionTop']} / page area top {e[0]['pageAreaTop']}", flush=True)
    else:
        print(f'R41 · {label}: named exception not used', flush=True)
    # the excuse (region reading taken before its change), printed at every run (used or not), like the named exception
    xs, xl = j['excused'], j['excusedLate']
    if xs or xl:
        print(f"R41 · {label}: EXCUSED — region read before its change: {len(xs)} image(s) out, {len(xl)} late; "
              + '; '.join(f"{x['ms']} ms seq {x['seq']} answered {x['answerBeforeImageMs']} ms before, reading before {x['readingBeforeMs']} "
                          f"{x['regionBefore']}, after {x['readingAfterMs']} {x['regionAfter']}" for x in (xs + xl)[:4]), flush=True)
    else:
        print(f'R41 · {label}: no image excused', flush=True)
    return step(f'R41 · {label}: every page image inside the region (its time and one image later), the region holding the new menu from its first image, '
                f'shown within {R41_LIMIT_MS} ms, no empty or black image', not j['reasons'], m)


def close_menus():
    """Escape only while a menu is open (an Escape with none would close the bubble)."""
    for _ in range(3):
        try:
            if not C.panel("!!document.querySelector('.menu:not(.menu-ghost):not(.menu-out)')"):
                break
            C.key_panel('Escape', 'Escape', 27)
        except Exception:
            break
        time.sleep(0.3)


# ---------------------------------------------------------------- R40
def drag(x0, y0, x1, y1, steps=24, every=0.016):
    V.front(); u32.SetCursorPos(x0, y0); time.sleep(0.1); mouse(0x0002); time.sleep(0.05)
    for i in range(1, steps + 1):
        u32.SetCursorPos(int(x0 + (x1 - x0) * i / steps), int(y0 + (y1 - y0) * i / steps)); time.sleep(every)
    time.sleep(0.05); mouse(0x0004); time.sleep(0.4)


def grip_point():
    b = V.bubble_hwnd()
    r = C.panel("(function(){var g=document.querySelector('.b-grip');if(!g||g.hidden)return null;var r=g.getBoundingClientRect();return [r.left+r.width/2,r.top+r.height/2,devicePixelRatio]})()")
    if not b or not r:
        return None
    wr = b[0][3]; return (int(wr[0] + r[0] * r[2]), int(wr[1] + r[1] * r[2]))


def run_main():
    before = C.fingerprints(); report['fingerprintsBefore'] = before
    OUT.mkdir(parents=True, exist_ok=True)
    flog = C.WORK / 'fake-agent.log'
    try:
        flog.unlink()
    except OSError:
        pass
    fake = C.TOOLS / 'fake-acp-agent.exe'
    C.launch(extra_env={'BROWSER_CHAT_PANEL_IDLE_MS': '60000', 'BROWSER_CHAT_AGENT_IDLE_MS': '600000',
                        'BROWSER_CHAT_FAKE_AGENT': f'"{fake}" --resume --claude-like --log "{flog}" --edit "{V.GAP_EDIT}"',
                        **({'BROWSER_CHAT_FOLLOW_FRAMES': __import__('os').environ['BROWSER_CHAT_FOLLOW_FRAMES']} if 'BROWSER_CHAT_FOLLOW_FRAMES' in __import__('os').environ else {})})
    try:
        time.sleep(1.0)
        C.shortcut('A'); step('mode on', logged(r'ANNOTATE mode on', 0, 10)); time.sleep(1.2)
        if C.invoke('AnnotationConnectLater') or C.invoke('AnnotationConnectClose'):
            time.sleep(0.6)
        V.front()
        m1 = mark(); C.invoke('AnnotationLayoutComment'); logged(r'CHAT layout: Commentaire', m1, 5); time.sleep(1.5)

        # a long white page with one magenta element (its edges are found on the screen's pixels)
        C.page("(function(){document.documentElement.style.background='#fff';document.body.style.background='#fff';"
               "var d=document.createElement('div');d.id='qa-mag';d.style.cssText='position:absolute;left:40px;top:320px;width:220px;height:90px;background:#ff00ff;z-index:5';"
               "document.body.appendChild(d);var s=document.createElement('div');s.id='qa-long';s.style.cssText='position:absolute;left:0;top:0;width:1px;height:5200px';"
               "document.body.appendChild(s);window.scrollTo(0,0);return 1})()")
        time.sleep(0.6)
        m2 = mark(); C.click_page('#qa-mag'); step('the bubble opens on the element', logged(r'CHAT bubble opened on', m2, 10)); logged(r'CHAT panel ready', 0, 5); time.sleep(1.2)
        capture('r39-depart')
        V.front(); time.sleep(0.3)
        mw = V3.win_rect(Q.main_window()); bh = V.bubble_hwnd()
        geo = {'main': mw, 'page': CC.page_widget(), 'element': CC.element_screen('#qa-mag'), 'bubbleWindow': bh[0][3] if bh else None,
               'bubbleRegion': region_box(bh[0][0]) if bh else None, 'surface': bubble_surface(), 'dpr': C.page('devicePixelRatio'),
               'scroll': C.page('[scrollX,scrollY,innerWidth,innerHeight,document.scrollingElement.scrollHeight]')}
        report['measures']['geometry'] = geo; print('geometry', geo, flush=True)
        save_png(grab(mw), 'r39-depart-ecran.png')
        if __import__('os').environ.get('V5_PROBE'):
            raise SystemExit(0)
        pg = CC.page_widget(); park = (pg[0] + 12, (pg[1] + pg[3]) // 2)   # the pointer over the page, away from the bubble

        def reset(y):
            C.page(f"(function(){{window.scrollTo(0,{y});return 1}})()"); time.sleep(0.7)

        # ---- R39: wheel (smooth), fast wheel, scrollbar, keyboard
        reset(0); V.front(); u32.SetCursorPos(*park); time.sleep(0.2)
        follow('molette', lambda: wheel(3, 0.12))
        reset(0); u32.SetCursorPos(*park); time.sleep(0.2)
        follow('molette-rapide', lambda: wheel(8, 0.012))
        reset(0)
        # The real scrollbar, not an assumed place (comment_v5 on the test server, main ce1d4745 r2 and 7788d320 r1: the press
        # at pg.right - 7 found no scrollbar drawn there — the page is white to its last pixel at rest, an overlay scrollbar
        # shown only on hover — it reached the page and selected main.checkout; every later check then measured THAT
        # element's bubble, above the screen at the bottom-edge check). The pointer rests at the edge until the thumb is
        # drawn, the press goes in the middle of what is drawn; where it is, its hit test and what the host did are logged.
        bar = find_scrollbar(pg)
        report['measures']['scrollbar'] = bar
        print('scrollbar', bar, flush=True)
        m_bar = mark()
        if bar.get('thumb'):
            def scrollbar():
                x, y = bar['press']; drag(x, y, x, y + 110, steps=14, every=0.016)
            follow('barre-de-defilement', scrollbar)
        else:
            step('R39 · barre-de-defilement: the page\'s scrollbar is found on the screen (classic, or overlay on hover)', False, bar)
        opened = [l for l in C.log_text()[m_bar:].splitlines() if 'CHAT bubble opened on' in l]
        # never hidden by the reset below: a drag on the scrollbar that selects something is its own check
        step('R39 · barre-de-defilement: a drag on the scrollbar selects nothing (the bubble stays on #qa-mag)', not opened,
             {'press': bar.get('press'), 'thumb': bar.get('thumb'), 'hit': bar.get('hit'), 'opened': opened[:2]})
        if opened:   # the following checks measure #qa-mag's bubble, as they were written to
            reset(0); m_back = mark(); C.click_page('#qa-mag'); logged(r'CHAT bubble opened on', m_back, 10); time.sleep(1.2)
        reset(0)
        reset(0)
        def keyboard():
            # final QA: the page's right edge has no real scrollbar here (a click there selects an element): the page gets the
            # keyboard by a Ctrl+click on a plain place of the page (R31: Ctrl held = the site as usual, nothing selected)
            V4.key(0x11); u32.SetCursorPos(pg[0] + 400, pg[1] + 40); time.sleep(0.1); mouse(0x0002); time.sleep(0.03); mouse(0x0004); time.sleep(0.1); V4.key(0x11, up=True); time.sleep(0.15)
            u32.SetCursorPos(*park); time.sleep(0.1)
            for vk in (0x28, 0x28, 0x28, 0x22):   # Down x3, Page Down — real keys
                V4.key(vk); time.sleep(0.03); V4.key(vk, up=True); time.sleep(0.15)
        follow('clavier', keyboard)

        # ---- R39b: under the top edge (the element starts just below it), then under the bottom edge
        dpr = C.page('devicePixelRatio'); vh = C.page('innerHeight')
        reset(320 - 24); u32.SetCursorPos(*park); time.sleep(0.2)
        follow('bord-haut', lambda: wheel(2, 0.2), edge='bottom')
        reset(320 - 24); u32.SetCursorPos(*park); time.sleep(0.2)
        edge_frames('bord-haut', lambda: wheel(2, 0.2), 'top')
        # the element lower in the document (the bubble follows it), its top 120 px above the page area's bottom (it was 60:
        # after ~44 px of scroll the element or the bubble is cut and no longer measured — less than one image of the
        # wheel's step on the test server, 3 images at rest measured, « scrolled 1 px »)
        reset(1500 - 300); C.page("(function(){document.getElementById('qa-mag').style.top='1500px';return 1})()"); time.sleep(0.6)
        near_bottom = int(1500 - vh + 120)
        edge_rule('bord-bas', lambda: reset(near_bottom), lambda: reset(int(1500 - vh - 200)))
        reset(near_bottom); u32.SetCursorPos(*park); time.sleep(0.2)
        follow('bord-bas', lambda: wheel(-2, 0.2), edge='top')
        reset(near_bottom); u32.SetCursorPos(*park); time.sleep(0.2)
        edge_frames('bord-bas', lambda: wheel(-2, 0.2), 'bottom')
        reset(1500 - 300); C.page("(function(){document.getElementById('qa-mag').style.top='320px';return 1})()"); time.sleep(0.4)

        if __import__('os').environ.get('V5_ONLY') == 'r39':
            raise SystemExit(0)
        # ---- R41: menu -> menu (the bubble back at its place)
        reset(0); time.sleep(0.4)
        morph('modele-vers-mode', lambda: C.click_panel('button.m'), lambda: C.click_panel('button.tb.mode'))
        morph('mode-vers-modele', lambda: None, lambda: C.click_panel('button.m'))   # « + » in the bubble is the file picker itself (R22): no menu
        close_menus()
        morph('modele-vers-effort', lambda: C.click_panel('button.m'), lambda: C.click_panel(text='Effort'))
        close_menus()

        # ---- R40: the diff « en grand », its handle
        m3 = mark(); V.send_in_view('Change le gap en 8 px')
        for _ in range(16):
            try:
                C.click_panel(text='Autoriser')
            except Exception:
                pass
            if logged(r'CHAT permission answered', m3, 1):
                break
        logged(r'CHAT turn t\d+ ended', m3, 30); time.sleep(1.0)
        s0 = bubble_surface()
        C.click_panel('.bt-bar-main'); time.sleep(0.8)
        s1 = bubble_surface(); g = grip_point()
        step('R40 · the diff opens keeping the bubble\'s size, the handle shown', s0 and s1 and g and abs((s1[2] - s1[0]) - (s0[2] - s0[0])) <= 2, {'before': s0, 'view': s1, 'grip': g})
        capture('r40-diff-ouvert')
        if g:
            bw = V.bubble_hwnd()[0][0]
            reg = V3.Sampler(lambda: region_box(bw)); reg.start()
            drag(g[0], g[1], g[0] + 180, g[1] + 120, steps=30, every=0.016)
            reg.stop = True; reg.join()
            s2 = bubble_surface(); pg = CC.page_widget()
            boxes = [r for _, r in reg.samples if isinstance(r, tuple) and len(r) == 4]
            sizes = sorted(set((r[2] - r[0], r[3] - r[1]) for r in boxes)); corner = set((r[0], r[1]) for r in boxes)
            m = {'before': s1, 'after': s2, 'distinctSizes': len(sizes), 'anchoredCorners': sorted(corner)[:6]}
            report['measures']['r40-drag'] = m
            step('R40 · dragging the handle widens and heightens the bubble, many steps (fluid), its corner fixed',
                 s2 and s2[2] - s2[0] > (s1[2] - s1[0]) + 100 and s2[3] - s2[1] > (s1[3] - s1[1]) + 60 and abs(s2[0] - s1[0]) <= 1 and abs(s2[1] - s1[1]) <= 1 and len(sizes) >= 8, m)
            capture('r40-agrandi')
            g2 = grip_point()
            drag(g2[0], g2[1], pg[2] + 400, pg[3] + 400, steps=20, every=0.016); s3 = bubble_surface()
            step('R40 · never beyond the page area', s3 and s3[2] <= pg[2] and s3[3] <= pg[3], {'surface': s3, 'page': pg})
            C.key_panel('Escape', 'Escape', 27); time.sleep(0.8); s3b = bubble_surface()   # closed at its largest
            step('R40 · Échap at the largest size gives the size of before back', s3b and abs((s3b[2] - s3b[0]) - (s0[2] - s0[0])) <= 2 and abs((s3b[3] - s3b[1]) - (s0[3] - s0[1])) <= 2,
                 {'largest': s3, 'closed': s3b, 'before': s0})
            C.click_panel('.bt-bar-main'); time.sleep(0.8); s1 = bubble_surface()
            g3 = grip_point(); drag(g3[0], g3[1], g3[0] + 200, g3[1] + 100, steps=12, every=0.016)
            g3 = grip_point(); drag(g3[0], g3[1], s1[0] + 20, s1[1] + 20, steps=20, every=0.016); s4 = bubble_surface()
            step('R40 · never smaller than 320 × the size before the diff', s4 and s4[2] - s4[0] >= (s1[2] - s1[0]) - 1 and s4[3] - s4[1] >= (s1[3] - s1[1]) - 1, {'surface': s4, 'view': s1})
            g4 = grip_point(); drag(g4[0], g4[1], g4[0] + 120, g4[1] + 80, steps=12, every=0.016); s5 = bubble_surface()
            C.key_panel('Escape', 'Escape', 27); time.sleep(0.8); s6 = bubble_surface()
            step('R40 · Échap gives the size of before back', s6 and abs((s6[2] - s6[0]) - (s0[2] - s0[0])) <= 2 and abs((s6[3] - s6[1]) - (s0[3] - s0[1])) <= 2,
                 {'resized': s5, 'closed': s6, 'before': s0})
            capture('r40-ferme')
    except Exception:
        traceback.print_exc()
        step('run without exception', False, traceback.format_exc()[-400:])
    finally:
        try:
            mouse(0x0004)
        except Exception:
            pass
        C.quit_all()
        after = C.fingerprints(); report['fingerprintsAfter'] = after
        step('real Claude / Codex configuration files unchanged', before == after)
        ps = subprocess.run(['tasklist', '/FI', 'IMAGENAME eq fake-acp-agent.exe', '/NH'], capture_output=True, text=True).stdout
        step('nothing left running (fake agent)', 'fake-acp-agent' not in ps)
        (OUT / 'report.json').write_text(json.dumps(report, indent=2, ensure_ascii=False, default=str), encoding='utf-8')
    failed = [s['step'] for s in report['steps'] if not s['ok']]
    print(f"{len(report['steps']) - len(failed)} / {len(report['steps'])} steps passed")
    return 1 if failed else 0


if __name__ == '__main__':
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding='utf-8')
        except Exception:
            pass
    sys.exit(run_main())
