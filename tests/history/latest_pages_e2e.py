"""The small « Historique » window opened by resting on its icon (ticket 252): real window, real pointer.

    python tests/history/latest_pages_e2e.py --app <built app dir> --out <dir> [--only top,side,compact,morph,after,pictures,focus,few,damaged,full]

A SCREEN test, as tests/downloads/hover_drag_e2e.py, whose session, pointer and keyboard it uses (never the owner's computer).
One browser per layout: tabs on top (light page), normal column (dark page), compact column (light page, reduced motion).

  - hover:   opens in 100 to 400 ms, takes neither the front nor the typing; crossing the icon opens nothing; out of both it
             closes; the window where the Downloads one is (compact column: level with its own icon);
  - change:  from the History icon to the Downloads one and back, several times: one window replaces the other, never an
             instant without any, never two once settled;
  - Échap:   closes it and nothing else; a click on the icon keeps it, the next one closes it;
  - rows:    a click opens the page here, « + » in a new tab, « x » removes it with its « Annuler », which puts it back;
             « Voir tout » and Ctrl+H open the full history;
  - morph:   the same change seen on the composed screen, one look per composition: the frame's top and bottom, read from the
             picture itself (never the window's rectangle: it is larger, transparent around the frame), slowly, then back and
             forth before each change ends; no jump, never a gap; what the frame has left is the page's again; reduced motion;
  - after:   a window that took the other one's place, against one opened as usual, pixel by pixel on the screen, its corners
             and what is around it included: as it landed, then a page removed, a file downloaded; its « Voir tout »;
  - pictures: the three layouts at the mockup's size, light and dark page, with the mockup's pages;
  - focus:   Mode Focus: from the column at the window's edge, the icon opens it, it stays under the pointer;
  - few:     the last page removed: the empty window; damaged: a file with unreadable lines shows its readable pages, one
             whose first line is wrong too (damaged as well since ticket 255); the file of a newer Browser (« browser-history
             <a greater number> ») shows none and is never touched; full: a history of 1000 pages opens as fast.

The history is a fake file written before the start; the pages that are opened are all on 127.0.0.1. Isolation: that of
tests/downloads/held_download_e2e.py (throwaway copy of the app, sealed home, agent guard, KILL_ON_JOB_CLOSE job).
"""
from __future__ import annotations
import argparse, ctypes, ctypes.wintypes as W, datetime, http.server, importlib.util, json, shutil, sys, threading, time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('hover_drag_e2e', ROOT / 'tests' / 'downloads' / 'hover_drag_e2e.py')
H = importlib.util.module_from_spec(spec); spec.loader.exec_module(H)
hd, dn, u32, hygiene, fastgrab = H.hd, H.dn, H.u32, H.hygiene, H.fastgrab
move, glide, click, key, rect, pointer = H.move, H.glide, H.click, H.key, H.rect, H.pointer
OURS, THEIRS, DRAWER = 'LisiereHistory', 'LisiereDownloads', 'LisiereHistoryDrawer'
VK_CONTROL, VK_ESCAPE = H.VK_CONTROL, H.VK_ESCAPE
HISTORY = {'text': ''}   # the fake file of the next browser


class Browser(hd.Browser):
    def __init__(self, app, *a, **k):
        if HISTORY['text']:
            (app / 'history').write_text(HISTORY['text'], encoding='utf-8', newline='\n')
        super().__init__(app, *a, **k)


hd.Browser = Browser
DARK = {'on': False}
PAGE = """<!doctype html><meta charset="utf-8"><title>{title}</title><body style="margin:0;height:100vh;background:{back}">
<input id="t" autofocus><script>window.escapes=0;addEventListener('keydown',e=>{{if(e.key==='Escape')++escapes;}},true);</script>"""


class Fixture(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def do_GET(self):
        name = self.path.strip('/').split('?')[0]
        if name.startswith('doc'):
            body = b'%PDF-1.4 fake ' + name.encode() * 200
            self.send_response(200); self.send_header('Content-Type', 'application/pdf'); self.send_header('Content-Disposition', f'attachment; filename="{name}"'); self.send_header('Content-Length', str(len(body)))
            self.end_headers(); self.wfile.write(body); return
        if name != 'page' and not name.startswith('p'):
            self.send_response(404); self.send_header('Content-Length', '0'); self.end_headers(); return
        body = PAGE.format(title='Page ' + name, back='#0F1115' if DARK['on'] else '#FFFFFF').encode()
        self.send_response(200); self.send_header('Content-Type', 'text/html; charset=utf-8'); self.send_header('Content-Length', str(len(body)))
        self.end_headers(); self.wfile.write(body)

    def log_message(self, *a):
        pass


def today(hour, minute):
    n = datetime.datetime.now(); return int(n.replace(hour=hour, minute=minute, second=0, microsecond=0).timestamp() * 1000)


def history_of(rows):
    return 'browser-history 1\n' + ''.join(f'1\t{at}\t{url}\t{title}\n' for url, title, at in rows)


def local_pages(base, count):
    """Newer than anything visited meanwhile, so that the rows stay those of the test."""
    first = int(time.time() * 1000) + 3600000
    return [(f'{base}/p{i}', f'Page p{i}', first - i * 1000) for i in range(count)]


MOCKUP = [('https://www.lemonde.fr/planete/', 'Planète — Le Monde', (14, 32)), ('https://github.com/VALXXII/browser', 'VALXXII/browser · GitHub', (14, 5)),
          ('https://paper.design/', 'Browser Design — Paper', (11, 48)), ('https://meteofrance.com/', 'Météo Paris — 12°, nuageux', (10, 21))]


class Session(H.Session):
    def seen(self):
        ours = bool(self.shown(OURS)); theirs = bool(self.shown(THEIRS))
        return ours or (not theirs and bool(self.shown(OURS))), theirs   # looked at one after the other: a change in between is not « none »

    def history_icon(self, downloads):
        """The History button on screen: one tool before the Downloads one (src/chrome.h, src/sidebar.h)."""
        for step in {'top': [30], 'side': [58, 50, 40], 'compact': [36, 32, 40]}[self.layout]:
            d = round(step * self.s); at = (downloads[0], downloads[1] - d) if self.layout == 'compact' else (downloads[0] - d, downloads[1])
            self.leave(); mark = len(self.b.log()); move(*at)
            if dn.wait(lambda: 'HISTORY opened at hover' in self.b.log()[mark:], 1.0, .02):
                self.leave(); return at
        return None

    def leave(self):
        move(*self.away()); dn.wait(lambda: self.seen() == (False, False), 2, .01); time.sleep(.35)

    def rest(self, at, cls=OURS):
        t0 = time.perf_counter(); move(*at); ok = dn.wait(lambda: self.shown(cls), 1.5, .005)
        return round((time.perf_counter() - t0) * 1000) if ok else None

    def part(self, dx, index):
        l, t, _, _ = rect(self.shown(OURS)); return l + round(dx * self.s), t + round((32 + 48 * index) * self.s)

    def grab(self, file, box):
        g = fastgrab.Grabber(box); g.image(g.grab()).save(self.out.parent / file); g.close()

    def picture(self, tag, cls=OURS):
        l, t, r, b = rect(self.shown(cls)); m = round(56 * self.s); wl, wt, wr, wb = rect(self.h)
        self.grab(f'{self.name}-{tag}.png', (max(0, l - m), max(0, t - m), r + m, b + m)); self.grab(f'{self.name}-{tag}-window.png', (max(0, wl), max(0, wt), wr, wb))


def main() -> int:
    ap = argparse.ArgumentParser(); ap.add_argument('--app', required=True); ap.add_argument('--out', required=True); ap.add_argument('--only', default=''); ap.add_argument('--size', default='', help='1044x788: all that a screen of 1024 x 768 allows')
    a = ap.parse_args(); Session.size = tuple(int(v) for v in a.size.split('x')) if a.size else None; src, out = Path(a.app).resolve(), Path(a.out).resolve()
    shutil.rmtree(out, ignore_errors=True); out.mkdir(parents=True); u32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    only = {n for n in a.only.split(',') if n}; res = {'checks': {}, 'failures': []}; before = pointer()
    anim = W.BOOL(); u32.SystemParametersInfoW(0x1042, 0, ctypes.byref(anim), 0)   # read only
    res['screen'] = {'size': (u32.GetSystemMetrics(0), u32.GetSystemMetrics(1)), 'windows_animations': bool(anim.value)}

    def check(name, ok, **seen):
        res['checks'][name] = {'ok': bool(ok), **seen}
        if not ok:
            res['failures'].append(name)
        print(('ok   ' if ok else 'FAIL ') + name + ' ' + json.dumps(seen, ensure_ascii=False, default=str)[:900], flush=True)
        return bool(ok)

    def places(s, y, d):
        s.leave(); s.rest(d, THEIRS); time.sleep(.4); theirs = rect(s.shown(THEIRS)); s.leave(); s.rest(y); time.sleep(.4); ours = rect(s.shown(OURS))
        want = (round(268 * s.s), round(240 * s.s)); size = (ours[2] - ours[0], ours[3] - ours[1])
        if s.layout == 'top':
            ok = ours[2] == theirs[2] and ours[1] == theirs[1]
        elif s.layout == 'side':
            ok = ours[0] == theirs[0] and ours[3] == theirs[3]
        else:
            ok = ours[0] == theirs[0] and abs((theirs[3] - ours[3]) - (d[1] - y[1])) <= 1
        check(f'{s.name}: the window at its place, 268 x 240 at this scale', ok and all(abs(p - q) <= 1 for p, q in zip(size, want)), ours=ours, downloads=theirs, scale=s.s)
        l, t, r, b = rect(s.h); check(f'{s.name}: both whole inside the browser window', all(l <= q[0] and t <= q[1] and q[2] <= r and q[3] <= b for q in (ours, theirs)), window=(l, t, r, b))

    def change(s, y, d):
        """Each instant of the change is looked at every 2 ms: windows on screen."""
        s.leave(); s.rest(y); time.sleep(.3); samples, stop = [], threading.Event()

        def look():
            while not stop.is_set():
                samples.append((time.perf_counter(), *s.seen())); time.sleep(.002)
        t = threading.Thread(target=look); t.start(); settled = []
        for target, cls in ((d, THEIRS), (y, OURS)) * 4:
            glide(target, 90); dn.wait(lambda: s.shown(cls), 1.5, .005); time.sleep(.35); settled.append(s.seen())
        stop.set(); t.join()
        none = sum(1 for _, o, x in samples if not o and not x); both = sum(1 for _, o, x in samples if o and x)
        check(f'{s.name}: from one icon to the other, one window replaces the other: never none, one once settled', not none and settled == [(False, True), (True, False)] * 4,
              looks=len(samples), none=none, both=both, settled=settled)

    def watch(s, box, act, picture=None):
        """act() while each composition of the screen is looked at: [(seconds, top, bottom, whole)], None without a frame.
        One column of pixels, where the windows show nothing but their canvas, over a white page."""
        l, t, r, b = box; x = r - 7; up = t if s.layout == 'top' else t - 12   # over it, the dark bar
        # One read a look: on this kind of screen (no graphics card) a read of any size waits for the next composition.
        wide = r - l + 24; eye = fastgrab.Grabber((l - 12, t - 12, r + 12, b + 12) if picture else (x, up, x + 1, b + 12)); looks, stop, start = [], threading.Event(), time.perf_counter()

        def column(raw):
            if picture:
                raw = b''.join(raw[4 * (i * wide + x - l + 12):4 * (i * wide + x - l + 13)] for i in range(up - t + 12, b - t + 24))
            return raw

        def look():
            while not stop.is_set():
                raw = eye.grab(); looks.append((time.perf_counter() - start, raw))
        t1 = threading.Thread(target=look); t1.start()
        try:
            act()
        finally:
            stop.set(); t1.join()
        seen = []
        for at, raw in ((at, column(raw)) for at, raw in looks):
            dark = [i for i in range(len(raw) // 4) if max(raw[4 * i:4 * i + 3]) < 48]
            seen.append((at, up + dark[0], up + dark[-1] + 1, len(dark) == dark[-1] - dark[0] + 1) if dark else (at, None, None, False))
        if picture:
            moving = [i for i in range(1, len(seen)) if seen[i][1:3] != seen[i - 1][1:3]]
            if moving:
                first, last = max(0, moving[0] - 1), min(len(looks) - 1, moving[-1] + 1)
                for k in range(5):
                    eye.image(looks[first + (last - first) * k // 4][1]).save(out / f'{picture}-{k + 1}.png')
        eye.close(); return seen

    def settled(s):
        """The ad blocker, copied then installed once in a profile's life, holds the browser up for half a second."""
        ready = dn.wait(lambda: 'SETTINGS adblock installed' in s.b.log(), 40, .1); time.sleep(1.5); check(f'{s.name}: the new profile has finished settling in', bool(ready))

    def rhythm():
        """The screen's own rhythm here, and what looking at it costs (ms)."""
        g = fastgrab.Grabber((10, 10, 11, 300)); flush = ctypes.windll.dwmapi.DwmFlush; t0 = time.perf_counter()
        for _ in range(40):
            flush()
        t1 = time.perf_counter()
        for _ in range(40):
            g.grab()
        t2 = time.perf_counter(); g.close(); return {'one_composition': round((t1 - t0) * 25, 1), 'one_look': round((t2 - t1) * 25, 1)}

    def morph(s, y, d, reduced=False):
        """y, d: the two icons. The frame may go no faster than its spring does (DrawerMotion::fold: omega / e of the way)."""
        n = s.name; settled(s); s.leave(); s.rest(d, THEIRS); time.sleep(.5); theirs = rect(s.shown(THEIRS)); s.leave(); s.rest(y); time.sleep(.5); ours = rect(s.shown(OURS))
        box = (min(ours[0], theirs[0]), min(ours[1], theirs[1]), max(ours[2], theirs[2]), max(ours[3], theirs[3])); way = max(abs(ours[1] - theirs[1]), abs(ours[3] - theirs[3])); fastest = 6.2832 / .26 / 2.7183 * way

        def judge(name, seen, ends):
            gaps = sum(1 for p in seen if p[1] is None); torn = sum(1 for p in seen if p[1] is not None and not p[3]); jumps, steps = [], []
            for p, q in zip(seen, seen[1:]):
                if p[1] is None or q[1] is None:
                    continue
                step = max(abs(q[1] - p[1]), abs(q[2] - p[2])); steps.append(step)
                if not reduced and step > fastest * (q[0] - p[0] + .034) + 4:   # two compositions late at most
                    jumps.append((round(q[0], 3), p[1:3], q[1:3]))
            fixed = s.layout == 'compact' or len({p[1] if s.layout == 'top' else p[2] for p in seen if p[1] is not None}) == 1
            places_ = {p[1:3] for p in seen if p[1] is not None}
            check(f'{n}: {name}: no jump, never a gap, whole', not gaps and not torn and not jumps and fixed and ends(seen) and (reduced or len(places_) > 4),
                  looks=len(seen), places=len(places_), gaps=gaps, torn=torn, largest_step=max(steps, default=0), jumps=jumps[:4], common_edge_still=fixed, last=seen[-1][1:3], ours=(ours[1], ours[3]), downloads=(theirs[1], theirs[3]))
            res.setdefault('morph', {})[f'{n} {name}'] = [(round(p[0] * 1000), p[1], p[2]) for p in seen]
        near = lambda p, r: p[1] is not None and abs(p[1] - r[1]) <= 3 and abs(p[2] - r[3]) <= 3   # the corner's rounding, seen from this column
        judge('from History to Downloads', watch(s, box, lambda: (time.sleep(.1), glide(d, 60), time.sleep(.9)), f'{n}-to-downloads'), lambda seen: near(seen[-1], theirs))
        res.setdefault('beat', {})[n] = rhythm(); print('     ' + n + ' ' + json.dumps(res['beat'][n]), flush=True)
        if not reduced:   # the frame is shorter than its window now: what it left is the page's (and the column's)
            dn.ev(s.page, "window.presses=0;addEventListener('mousedown',()=>++presses)"); up = (theirs[3] + ours[3]) // 2 if s.layout == 'top' else (ours[1] + theirs[1]) // 2
            under = u32.GetAncestor(u32.WindowFromPoint(W.POINT(theirs[0] + 60, up)), 2) == s.h; glide((theirs[2] - 12, up), 60); time.sleep(.05); click(); time.sleep(.3)
            hit = dn.ev(s.page, 'presses'); check(f'{n}: a click where the frame was reaches the page, or the browser under it', hit == 1 and under, page_presses=hit, browser_under=under)
            s.leave(); s.rest(y); glide(d, 60); time.sleep(.9); near_ = (theirs[2] - 12, theirs[1] - 3) if s.layout != 'top' else (theirs[2] - 12, theirs[3] + 3); glide(near_, 60); time.sleep(.05); click(); time.sleep(.3)
            hit = dn.ev(s.page, 'presses'); check(f'{n}: three pixels beside the frame: the page too', hit == 2, page_presses=hit); s.front(); s.leave(); s.rest(d, THEIRS); time.sleep(.5)
        judge('from Downloads to History', watch(s, box, lambda: (time.sleep(.1), glide(y, 60), time.sleep(.9)), f'{n}-to-history'), lambda seen: near(seen[-1], ours))
        turns = []

        def trips():
            for i in range(10):
                glide(d if i % 2 == 0 else y, 50); time.sleep((.17, .2, .24, .19, .28)[i % 5])
            time.sleep(.9)
        seen = watch(s, box, trips); s_settled = s.seen(); heights = [p[2] - p[1] for p in seen if p[1] is not None]
        for a, b, c in zip(heights, heights[1:], heights[2:]):
            if (b - a) * (c - b) < 0:
                turns.append(b)
        still, run, before = [], 1, 0   # pictures in a row where the frame stands between the two places: a turn must not look like a stop
        for p, q in zip(seen, seen[1:]):
            on_the_way = p[1] is not None and not near(p, ours) and not near(p, theirs)
            if on_the_way and p[1:3] == q[1:3]:
                run += 1; continue
            if on_the_way and run > 1:
                still.append((run, round((p[0] - before) * 1000), p[2] - p[1]))
            run, before = 1, q[0]
        beat = sorted(q[0] - p[0] for p, q in zip(seen, seen[1:]))[len(seen) // 2] * 1000
        check(f'{n}: back and forth: still for two more pictures at most when it turns', not still or max(still)[0] <= 3, pictures_ms_height=sorted(still, reverse=True)[:8], one_picture_ms=round(beat, 1))
        judge('back and forth, ten times', seen, lambda q: near(q[-1], ours)); check(f'{n}: back and forth: one window at the end', s_settled == (True, False), turned_on_the_way_at=turns)
        glide(d, 60); dn.wait(lambda: s.shown(THEIRS), 1, .005); time.sleep(.06); l, t, r, b = theirs; glide(((l + r) // 2, (t + b) // 2), 200); time.sleep(.9)
        check(f'{n}: the pointer that goes into the window while it changes keeps it', bool(s.shown(THEIRS)) and not s.shown(OURS))
        glide(y, 120); dn.wait(lambda: s.shown(OURS), 1.5, .005); time.sleep(.05); key(VK_ESCAPE); time.sleep(.3); check(f'{n}: Échap on the way closes it', s.seen() == (False, False)); s.leave()

    def after(s, y, d):
        """The picture on screen of a window that took the other one's place, and of the same one opened as usual."""
        n = s.name; settled(s); from PIL import ImageChops
        s.download('doc1.pdf'); time.sleep(.6); s.front(); s.leave(); s.download('doc2.pdf'); time.sleep(.6); s.front(); s.leave()
        s.rest(d, THEIRS); time.sleep(.6); theirs = rect(s.shown(THEIRS)); s.leave(); s.rest(y); time.sleep(.6); ours = rect(s.shown(OURS)); s.leave()
        box = (min(ours[0], theirs[0]) - 14, min(ours[1], theirs[1]) - 14, max(ours[2], theirs[2]) + 14, max(ours[3], theirs[3]) + 14)

        def shot(tag):
            g = fastgrab.Grabber(box); im = g.image(g.grab()); g.close(); im.save(out / f'{n}-{tag}.png'); return im

        def alike(what, tag, target, cls):
            move(*target); time.sleep(.6); drawn = shot(tag + '-changed'); s.front() if u32.GetForegroundWindow() != s.h else None; s.leave(); s.rest(target, cls); time.sleep(.7); plain = shot(tag + '-usual')
            off = ImageChops.difference(drawn, plain); worst = max(b for _, b in off.getextrema()); check(f'{n}: {what}: the same picture as a window opened as usual, around it too', worst <= 2, off_by=worst, where=off.point(lambda v: 255 if v > 2 else 0).getbbox())
        s.rest(d, THEIRS); time.sleep(.4); glide(y, 60); time.sleep(.9); alike('to History', 'history', y, OURS)
        s.leave(); s.rest(y); time.sleep(.4); glide(d, 60); time.sleep(.9); alike('to Downloads', 'downloads', d, THEIRS)
        s.leave(); s.rest(d, THEIRS); time.sleep(.4); glide(y, 60); time.sleep(.9); cross = (ours[0] + round(234 * s.s), ours[1] + round(80 * s.s)); glide((ours[0] + round(80 * s.s), cross[1]), 200); time.sleep(.3); glide(cross, 100); time.sleep(.4)
        mark = len(s.b.log()); click(); time.sleep(.8); removed = 'HISTORY removed ' in s.b.log()[mark:]; time.sleep(6.6); check(f'{n}: « x » after a change removes the page, the window stays', removed and bool(s.shown(OURS))); alike('a page removed after a change', 'removed', y, OURS)
        s.leave(); s.rest(y); time.sleep(.4); glide(d, 60); time.sleep(.9); mark = len(s.b.log()); dn.ev(s.page, f"location.href='{s.base}/doc3.pdf'"); came = dn.wait(lambda: 'DOWNLOAD state=2 doc3.pdf' in s.b.log()[mark:], 25); time.sleep(1.2)
        check(f'{n}: a file comes after a change, the window stays', bool(came) and bool(s.shown(THEIRS))); alike('a file downloaded after a change', 'arrived', d, THEIRS); s.front()
        s.leave(); s.rest(d, THEIRS); time.sleep(.5); full = rect(s.shown(THEIRS)); s.leave(); s.rest(y); time.sleep(.4); glide(d, 60); time.sleep(.9); link = (full[0] + round(40 * s.s), full[3] - round(24 * s.s)); glide(link, 150); time.sleep(.3)
        seen = watch(s, full, lambda: (time.sleep(.1), click(), time.sleep(1.0)), f'{n}-view-all'); drawer = s.shown('LisiereDownloadsDrawer'); tops = [p[1:3] for p in seen if p[1] is not None]
        check(f'{n}: « Voir tout » after a change: the drawer grows out of the frame', bool(drawer) and not s.shown(THEIRS) and abs(tops[0][0] - full[1]) <= 3 and (s.layout != 'top' or all(p[1] is not None for p in seen)), first=tops[0], frame=(full[1], full[3]), places=len(set(tops)))
        key(VK_ESCAPE); time.sleep(.8)

    def hover(s, y):
        n = s.name; s.leave(); click(); time.sleep(.3)   # a real click on the page: the keyboard is there
        dn.ev(s.page, "document.getElementById('t').focus();document.getElementById('t').value=''"); had = dn.ev(s.page, 'document.hasFocus()'); times = []
        for _ in range(5):
            s.leave(); times.append(s.rest(y))
        check(f'{n}: resting on the icon opens it, felt as immediate', all(t is not None and 90 <= t <= 400 for t in times), ms=times)
        key(ord('A')); time.sleep(.2); typed = dn.ev(s.page, "document.getElementById('t').value")
        fg, has, tip = u32.GetForegroundWindow() == s.h, dn.ev(s.page, 'document.hasFocus()'), bool(s.shown('LisiereTooltip'))
        check(f'{n}: neither the front nor the typing left the page, no tooltip over it', fg and typed == 'a' and not tip, typed=typed, front=fg, page_had_keyboard=had, page_has_keyboard=has, tooltip=tip)
        s.leave(); mark = len(s.b.log()); dx, dy = (0, 90) if s.layout == 'compact' else (90, 0)
        move(y[0] - dx, y[1] - dy); time.sleep(.3)
        for _ in range(3):
            glide((y[0] + dx, y[1] + dy), 220); time.sleep(.1); glide((y[0] - dx, y[1] - dy), 220); time.sleep(.1)
        time.sleep(.4); check(f'{n}: crossing the icon opens nothing', 'opened at hover' not in s.b.log()[mark:])
        kept = []
        for where in range(4):
            s.leave(); mark = len(s.b.log()); s.rest(y); dn.wait(lambda: 'HISTORY opened at hover' in s.b.log()[mark:], 2); mark = len(s.b.log()); r = rect(s.shown(OURS)); m = round(6 * s.s)   # said once it shows
            glide(((r[0] + m) if where % 2 == 0 else (r[2] - m), (r[1] + m) if where < 2 else (r[3] - m)), 300); time.sleep(.45); glide(y, 300); time.sleep(.45)
            kept.append(True if s.shown(OURS) and 'at hover' not in s.b.log()[mark:] else [l for l in s.b.log()[mark:].splitlines() if 'at hover' in l])   # over the Downloads icon on the way: still this one
        check(f'{n}: from the icon to every corner and back, it stays', all(k is True for k in kept), kept=kept)
        s.leave(); s.rest(y); time.sleep(.2); t0 = time.perf_counter(); move(*s.away()); dn.wait(lambda: not s.shown(OURS), 2, .005); ms = round((time.perf_counter() - t0) * 1000)
        check(f'{n}: out of both, it closes after the grace', 270 <= ms <= 480, ms=ms)
        dn.ev(s.page, 'escapes=0'); s.rest(y); key(VK_ESCAPE); time.sleep(.3); gone, saw = not s.shown(OURS), dn.ev(s.page, 'escapes'); time.sleep(.8); back = bool(s.shown(OURS))
        check(f'{n}: Échap closes it and nothing else, it does not come back under the still pointer', gone and saw == 0 and not back, page_saw=saw, came_back=back)
        s.leave(); s.rest(y); click(); time.sleep(.3); move(*s.away()); time.sleep(.9); stays = bool(s.shown(OURS)); move(*y); time.sleep(.2); click(); time.sleep(.3); closed = not s.shown(OURS); time.sleep(.8)
        check(f'{n}: a click on the icon keeps it, the next one closes it for good', stays and closed and not s.shown(OURS), stays=stays, closed=closed); s.front()

    def rows(s, y):
        n, b = s.name, s.b; log = lambda mark: b.log()[mark:]
        s.leave(); s.rest(y); time.sleep(.3); glide(s.part(80, 1), 150); time.sleep(.4); mark = len(b.log()); glide(s.part(202, 1), 100); time.sleep(.4); click()
        plus = dn.wait(lambda: f'HISTORY open {s.base}/p1 (new tab)' in log(mark), 3); gone = dn.wait(lambda: not s.shown(OURS), 2)
        check(f'{n}: « + » opens the page in a new tab, the window closes', plus and gone); time.sleep(.8); s.front()
        s.leave(); s.rest(y); time.sleep(.3); first = s.part(80, 0); glide(first, 150); time.sleep(.2); mark = len(b.log()); click()
        here = dn.wait(lambda: f'HISTORY open {s.base}/p' in log(mark), 3)
        check(f'{n}: a click on a row opens its page in this tab', here and '(new tab)' not in log(mark), line=next((l for l in log(mark).splitlines() if 'HISTORY open' in l), '')); time.sleep(.8); s.front()
        s.leave(); s.rest(y); time.sleep(.3); glide(s.part(80, 2), 150); time.sleep(.3); glide(s.part(234, 2), 100); time.sleep(.4); mark = len(b.log()); click(); time.sleep(.05); s.picture('removing'); time.sleep(.7)
        removed = 'HISTORY removed ' in log(mark); toast = s.shown('LisiereContextToast'); s.picture('removed'); uia = out / 'uia.ps1'; uia.write_text(hd.UIA, encoding='utf-8')
        still = bool(s.shown(OURS)); r = s.uia(uia, toast, 'HistoryUndoToastAction') if toast else 'no toast'; undone = dn.wait(lambda: 'HISTORY removal undone' in log(mark), 5)
        check(f'{n}: « x » removes the page, the window stays; « Annuler » puts it back', removed and still and toast and undone, toast=bool(toast), undo=r)
        s.front(); s.leave(); s.rest(y); time.sleep(.3); l, t, _, _ = rect(s.shown(OURS)); glide((l + round(40 * s.s), t + round(216 * s.s)), 200); time.sleep(.3); click(); drawer = dn.wait(lambda: s.shown(DRAWER), 3); time.sleep(.6)
        check(f'{n}: « Voir tout » opens the full history, the small window goes', bool(drawer) and not s.shown(OURS)); mark = len(b.log()); s_away = s.away(); move(*s_away); time.sleep(.3); glide(y, 200); time.sleep(.7)
        check(f'{n}: full history open: nothing opens at hover', 'opened at hover' not in log(mark)); key(VK_ESCAPE); time.sleep(.8); s.front(); s.leave()
        key(VK_CONTROL, True); key(ord('H')); key(VK_CONTROL, False); drawer = dn.wait(lambda: s.shown(DRAWER), 3); time.sleep(.5); check(f'{n}: Ctrl+H opens the full history, as before', bool(drawer) and not s.shown(OURS))
        key(VK_ESCAPE); time.sleep(.8); s.front()

    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Fixture); base = f'http://127.0.0.1:{srv.server_port}'
    threading.Thread(target=srv.serve_forever, daemon=True).start()

    def icons(s):
        time.sleep(.8); s.front(); d = s.find_icon(); y = s.history_icon(d) if d else None
        return (y, d) if check(f'{s.name}: both icons found, resting on History opens its window', y, downloads=d, history=y) else (None, None)
    try:
        layouts = (('top', 'top', False, ''), ('side', 'side', True, ''), ('compact', 'compact', False, 'reduce-motion=1\n'))
        for name, layout, dark, extra in layouts:
            if only and name not in only:
                continue
            DARK['on'] = dark; HISTORY['text'] = history_of(local_pages(base, 8)); s = Session(src, out, name, base, layout, extra_settings=extra)
            try:
                y, d = icons(s)
                if y:
                    places(s, y, d); hover(s, y); change(s, y, d); rows(s, y)
            finally:
                key(VK_CONTROL, False); H.button(False); s.b.close()
        for name, layout, extra in (('morph-top', 'top', ''), ('morph-side', 'side', ''), ('morph-compact', 'compact', ''), ('morph-less', 'compact', 'reduce-motion=1\n')) if not only or 'morph' in only else ():
            DARK['on'] = False; HISTORY['text'] = history_of(local_pages(base, 8)); s = Session(src, out, name, base, layout, extra_settings=extra)
            try:
                y, d = icons(s)
                if y:
                    morph(s, y, d, bool(extra))
            finally:
                s.b.close()
        for name, layout in (('after-top', 'top'), ('after-compact', 'compact'), ('after-side', 'side')) if not only or 'after' in only else ():
            DARK['on'] = False; HISTORY['text'] = history_of(local_pages(base, 8)); s = Session(src, out, name, base, layout)
            try:
                y, d = icons(s)
                if y:
                    after(s, y, d)
            finally:
                s.b.close()
        for name, layout, _, extra in layouts if not only or 'pictures' in only else ():
            HISTORY['text'] = history_of([(url, title, today(*at)) for url, title, at in MOCKUP])   # the mockup's pages, none is opened
            for page in ('light', 'dark'):
                DARK['on'] = page == 'dark'; s = Session(src, out, f'{name}-{page}', base, layout, extra_settings=extra)
                try:
                    u32.SetWindowPos(s.h, None, 0, 10, *(min(round(v * s.s), limit) for v, limit in ((1180, u32.GetSystemMetrics(0)), (740, u32.GetSystemMetrics(1) - 60))), 0x4); time.sleep(1.0)   # the mockup's window
                    y, d = icons(s)
                    if y:
                        s.leave(); s.rest(y); time.sleep(.5); s.picture('rest'); glide(s.part(80, 1), 200); time.sleep(.5); s.picture('hover'); s.leave(); s.rest(d, THEIRS); time.sleep(.5); s.picture('downloads', THEIRS)
                finally:
                    s.b.close()
        DARK['on'] = False
        if not only or 'focus' in only:
            HISTORY['text'] = history_of(local_pages(base, 8)); s = Session(src, out, 'focus', base, 'side', focus=True)
            try:   # the column is hidden: the pointer at the window's left edge brings it
                settled(s); was = u32.GetForegroundWindow() == s.h; s.front(); s.leave(); l, t, _, bottom = rect(s.h); edge = (l + 3, (t + bottom) // 2); mark = len(s.b.log()); glide(edge, 300); time.sleep(.8)
                res['focus_first'] = {'in front by itself': was, 'column at the edge before any click': 'FOCUS edge zone' in s.b.log()[mark:]}; print('     ' + json.dumps(res['focus_first']), flush=True)
                if not res['focus_first']['column at the edge before any click']:   # the desktop in front, then the browser again
                    move(u32.GetSystemMetrics(0) - 60, u32.GetSystemMetrics(1) - 120); time.sleep(.1); click(); time.sleep(.5); away = u32.GetForegroundWindow() != s.h; s.front(); s.leave(); print(f'     another window in front, then back: {away}', flush=True)
                time.sleep(.5); glide((l + 3, (t + bottom) // 2), 300); time.sleep(.8); d, opened = s.icon(), None
                for dip in (58, 50, 40):
                    at = (d[0] - round(dip * s.s), d[1]); glide(at, 200); opened = dn.wait(lambda: s.shown(OURS), .8, .01)
                    if opened:
                        break
                    s.grab(f'focus-none-{dip}.png', rect(s.h))   # what was under the pointer instead
                time.sleep(.5)
                if opened:
                    s.picture('rest'); glide(s.part(80, 1), 250); time.sleep(.8)
                check('focus: from the column at the edge, the icon opens it, it stays under the pointer', opened and s.shown(OURS), downloads=d, last=at, said=[] if opened else s.b.log().splitlines()[-12:])
                if opened:   # Mode Focus: the same change, the column staying there
                    glide(at, 200); time.sleep(.4); ours = rect(s.shown(OURS)); seen = watch(s, ours, lambda: (time.sleep(.1), glide(d, 60), time.sleep(.9), glide(at, 60), time.sleep(.9)), 'focus-change')
                    spots = {p[1:3] for p in seen if p[1] is not None}; check('focus: to Downloads and back: never a gap', all(p[1] is not None and p[3] for p in seen) and len(spots) > 8 and s.seen() == (True, False), looks=len(seen), places=len(spots))
                move(*s.away()); check('focus: the pointer out, it closes', dn.wait(lambda: not s.shown(OURS), 2))
            finally:
                s.b.close()
        good = local_pages(base, 3)
        for name, text, expected in (('few', '', None), ('damaged', history_of(good[:2]) + 'not a line\n\x01\x02\n9\t9\n' + history_of(good[2:])[len('browser-history 1\n'):], 3), ('foreign', 'something else\n' + history_of(good), 3),
                                     ('newer', history_of(good).replace('browser-history 1', 'browser-history 2', 1), 0),
                                     ('full', history_of([(f'{base}/p{i}', f'Page p{i}', int(time.time() * 1000) + 3600000 - i * 1000) for i in range(1000)]), 4)):
            if only and name not in only and not (name in ('foreign', 'newer') and 'damaged' in only):
                continue
            HISTORY['text'] = text; s = Session(src, out, name, base, 'top')
            try:
                y, d = icons(s)
                if not y:
                    continue
                s.leave(); ms = s.rest(y); time.sleep(.5); r = rect(s.shown(OURS)); height = round((r[3] - r[1]) / s.s); s.picture('rest'); seen = {'ms': ms, 'height': height}
                if name == 'full':
                    check('full: a history of 1000 pages opens as fast', ms and 90 <= ms <= 400 and height == 240, **seen)
                elif name == 'few':
                    glide(s.part(80, 0), 150); time.sleep(.3); glide(s.part(234, 0), 100); time.sleep(.4); click(); time.sleep(1.0); r = rect(s.shown(OURS)) if s.shown(OURS) else (0, 0, 0, 0); s.picture('empty') if s.shown(OURS) else None
                    check('few: the last page removed, the empty window', height == 96 and round((r[3] - r[1]) / s.s) == 64, empty=r, **seen)
                else:   # the readable pages, and the page this browser just opened
                    check(f'{name}: {expected} readable pages of the file and the one just opened', height == 48 * (expected + 1) + 48, **seen)
                if name == 'newer':
                    path = s.b.app / 'history'; s.b.close_window()   # the exit saves too
                    check('newer: the file of a newer Browser as it was, nothing beside it, after the exit too', path.read_bytes() == text.encode() and [p.name for p in path.parent.glob('history*')] == ['history'], files=[p.name for p in path.parent.glob('history*')])
            finally:
                s.b.close()
    except Exception as e:   # noqa: BLE001 - reported as a failure
        check('harness', False, error=repr(e))
    finally:
        move(*before); srv.shutdown()
    (out / 'result.json').write_text(json.dumps(res, ensure_ascii=False, indent=1, default=str), encoding='utf-8')
    print('FAILED: ' + ', '.join(res['failures']) if res['failures'] else 'The small History window: all checks passed', flush=True)
    hygiene.tidy(out, failed=bool(res['failures']), keep=('*.png',))
    return 1 if res['failures'] else 0


if __name__ == '__main__':
    sys.exit(main())
