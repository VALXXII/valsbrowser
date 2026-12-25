"""How the Downloads icon leaves its ring when the downloads end (tickets 251 and 254): real window, real pointer.

    python tests/downloads/icon_end_e2e.py --app <built app dir> --out <dir> [--layouts top,side] [--only done,hover,after,two,again,resumed,ranged,cancelled,failed,held]

A SCREEN test, like hover_drag_e2e.py (its helpers): the server's `screen` queue, never the owner's computer. The screen
around the icon is copied as fast as it can while a download ends, then read frame by frame:

  - done:      ring -> ripple -> check, held -> ring unrolls -> the icon of before the download, the same pixels;
  - hover:     the same with the pointer resting on the icon, its popover open, during and after the end;
  - after:     the same with the pointer arriving on the icon just after the end;
  - two:       two downloads at once: the first end keeps the ring, the last one plays the whole end, once;
  - again:     a download that starts and ends while the icon still plays the end of the one before: the end once more;
  - resumed:   the connection breaks once, the engine takes the download again by itself: one row, the same end (the site
               sends the whole file again);
  - ranged:    the same with a site that sends only the rest (206);
  - cancelled, failed: no ripple, no check, back to the icon of before;
  - held:      a file waiting for « Conserver » (« À confirmer »): no ripple, no check, back to the icon of before.
Each case leaves its frames in <out>/<layout>-<case>.png (one frame per change, time in ms from the end).
"""
from __future__ import annotations
import argparse, ctypes, http.server, importlib.util, json, re, shutil, sys, threading, time
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageStat

spec = importlib.util.spec_from_file_location('hover_drag_e2e', Path(__file__).with_name('hover_drag_e2e.py'))
hv = importlib.util.module_from_spec(spec); spec.loader.exec_module(hv)
hd, dn, u32 = hv.hd, hv.dn, hv.u32

GATES: dict[str, str] = {}   # file name -> '' (goes on), 'end' (all the rest at once), 'cut' (the connection dies), 'once' (it dies, the next one goes to its end)
SIZE = 4 << 20
RANGED: list[int] = []   # where the engine took ranged.bin up again


class Fixture(hv.Fixture):
    def do_GET(self):
        name = self.path.strip('/').split('?')[0]
        if name not in GATES:
            return super().do_GET()
        ranges = name == 'ranged.bin'; asked = re.match(r'bytes=(\d+)-', self.headers.get('Range') or '') if ranges else None; sent = int(asked.group(1)) if asked else 0
        self.send_response(206 if asked else 200); self.send_header('Content-Type', 'application/octet-stream'); self.send_header('Content-Length', str(SIZE - sent))
        if ranges:
            self.send_header('Accept-Ranges', 'bytes'); self.send_header('ETag', '"one"')
        if asked:
            self.send_header('Content-Range', f'bytes {sent}-{SIZE - 1}/{SIZE}'); RANGED.append(sent)
        self.send_header('Content-Disposition', f'attachment; filename="{name}"'); self.send_header('Cache-Control', 'no-store'); self.end_headers()
        while sent < SIZE:
            if GATES[name] in ('cut', 'once'):
                GATES[name] = 'cut' if GATES[name] == 'cut' else 'end'; self.close_connection = True; self.connection.close(); return
            piece = SIZE - sent if GATES[name] == 'end' else min(64 << 10, max(0, SIZE * 6 // 10 - sent))   # waits at 60 %
            try:
                self.wfile.write(b'\0' * piece); self.wfile.flush()
            except OSError:
                return
            sent += piece; time.sleep(.05)


class Recorder(threading.Thread):
    """The screen around the icon, from start() to stop(): (time, image) per change."""

    def __init__(self, at, scale):
        super().__init__(daemon=True); self.r = round(34 * scale); self.at = at; self.over = threading.Event(); self.frames = []; self.gaps = []

    def run(self):
        g = hv.fastgrab.Grabber((self.at[0] - self.r, self.at[1] - self.r, self.at[0] + self.r, self.at[1] + self.r)); last = None; before = time.perf_counter()
        while not self.over.is_set():
            raw = g.grab(); now = time.perf_counter(); self.gaps.append(now - before); before = now
            if raw != last:
                self.frames.append((now, g.image(raw))); last = raw
            time.sleep(.004)
        g.close()

    def stop(self):
        self.over.set(); self.join(); return self.frames


def core(im, scale):
    """The icon alone, without the ripple around it."""
    c, k = im.width // 2, round(10 * scale); return im.crop((c - k, c - k, c + k, c + k))


def far(a, b):
    return sum(ImageStat.Stat(ImageChops.difference(a, b)).mean) / 3


def ripples(im, rest, scale):
    """The ripple seen right above the button, where nothing else is ever drawn."""
    c, k = im.width // 2, lambda dip: round(dip * scale); box = (c - k(10), c - k(23), c + k(10), c - k(16))
    return max(hi for _, hi in ImageChops.difference(im.crop(box), rest.crop(box)).getextrema()) > 8


def sheet(frames, zero, path):
    frames = frames[::max(1, len(frames) // 119)]; k = 3 if frames[0][1].width < 80 else 2; w = frames[0][1].width * k; n = 12
    im = Image.new('RGB', (n * (w + 4), ((len(frames) + n - 1) // n) * (w + 16))); d = ImageDraw.Draw(im)
    for i, (t, f) in enumerate(frames):
        x, y = i % n * (w + 4), i // n * (w + 16); im.paste(f.resize((w, w), Image.NEAREST), (x, y + 12)); d.text((x, y), f'{(t - zero) * 1000:.0f}', fill=(255, 255, 255))
    im.save(path)


def main() -> int:
    ap = argparse.ArgumentParser(); ap.add_argument('--app', required=True); ap.add_argument('--out', required=True); ap.add_argument('--layouts', default='top,side'); ap.add_argument('--only', default='')
    a = ap.parse_args(); src, out = Path(a.app).resolve(), Path(a.out).resolve()
    shutil.rmtree(out, ignore_errors=True); out.mkdir(parents=True); u32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    only = {n for n in a.only.split(',') if n}; res = {'checks': {}, 'failures': []}; before = hv.pointer()

    def check(name, ok, **seen):
        res['checks'][name] = {'ok': bool(ok), **seen}
        if not ok:
            res['failures'].append(name)
        print(('ok   ' if ok else 'FAIL ') + name + ' ' + json.dumps(seen, ensure_ascii=False, default=str)[:900], flush=True)

    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Fixture); base = f'http://127.0.0.1:{srv.server_port}'
    threading.Thread(target=srv.serve_forever, daemon=True).start(); s = None
    uia = out / 'uia.ps1'; uia.write_text(hd.UIA, encoding='utf-8')

    def quiet():
        """No popover, the pointer on the page: how the icon looks at rest."""
        s.front(); s.rest_away(); hv.click(); dn.wait(lambda: not s.shown(), 2); time.sleep(.6)

    def still():
        g = hv.fastgrab.Grabber((at[0] - r, at[1] - r, at[0] + r, at[1] + r)); im = g.image(g.grab()); g.close(); return im

    def start(name):
        GATES[name] = ''; s.download(name, end=False); time.sleep(.3)

    def read(tag, frames, zero, rest, celebrated):
        """The end, frame by frame, against the icon of before the download. The check is the long still part."""
        sheet(frames, zero, out / f'{tag}.png'); k = s.s
        after = [(round((t - zero) * 1000), im) for t, im in frames if t >= zero - .05]; icons = [(t, core(im, k)) for t, im in after]
        back = core(still(), k); left = round(far(back, core(rest, k)), 2)
        ripple = [t for t, im in after if ripples(im, rest, k)]
        holds = [(b[0] - a_[0], a_[0], i) for i, (a_, b) in enumerate(zip(icons, icons[1:]))]; hold = max(holds, default=(0, 0, 0))
        seen = dict(frames=len(after), ripple_ms=(ripple[0], ripple[-1]) if ripple else None, still_ms=hold[0], still_from_ms=hold[1], left_from_before=left, copies_per_s=round(1 / (sum(rec.gaps) / len(rec.gaps))))
        if celebrated:
            into = [im for t, im in icons[:hold[2] + 1]]; leaving = [im for t, im in icons[hold[2] + 1:]]
            seen.update(check_from_ring=round(far(icons[hold[2]][1], icons[0][1]), 1), frames_in=len(into), frames_out=len(leaving), biggest_step=round(max((far(x, y) for x, y in zip([i for _, i in icons], [i for _, i in icons][1:])), default=0), 1))
            check(f'{tag}: ripple, check held about 3 s, then the icon of before, without a jump', ripple and 2300 <= hold[0] <= 3800 and seen['check_from_ring'] > 1 and len(into) >= 8 and len(leaving) >= 8 and left < 1.5, **seen)
        else:
            check(f'{tag}: no ripple, no check, then the icon of before', not ripple and left < 1.5, **seen)

    try:
        for layout in a.layouts.split(','):
            s = hv.Session(src, out, layout, base, layout); r = round(34 * s.s)
            try:
                s.download('drag-page.txt'); time.sleep(5); quiet(); at = s.find_icon() or s.icon(); quiet(); rest = still(); rest.save(out / f'{layout}-rest.png')
                for case in ('done', 'hover', 'after', 'two', 'again', 'resumed', 'ranged', 'cancelled', 'failed', 'held'):
                    if only and case not in only:
                        continue
                    tag, name = f'{layout}-{case}', f'{case}.bin'; mark = len(s.b.log())
                    if case == 'held':
                        hd.FILES['held.exe'] = (hd.fresh_exe(out, f'held_{layout}'), f'held-{layout}.exe'); quiet(); rec = Recorder(at, s.s); rec.start(); dn.ev(s.page, f"location.href='{base}/held.exe'")
                        held = dn.wait(lambda: 'DOWNLOAD held by the engine' in s.b.log()[mark:], 60, .01); zero = time.perf_counter(); time.sleep(4); frames = rec.stop(); shown = bool(s.shown()); quiet()
                        read(tag, frames, zero, rest, False); check(f'{tag}: really held, its card shown by itself', held and shown, held=bool(held), shown=shown); continue
                    start(name)
                    if case == 'two':
                        start('two-last.bin')
                    quiet(); ring = still(); check(f'{tag}: the ring shows while it downloads', far(core(ring, s.s), core(rest, s.s)) > 3, away=round(far(core(ring, s.s), core(rest, s.s)), 1))
                    if case == 'hover':
                        s.open_at_hover(at); time.sleep(.5)
                    rec = Recorder(at, s.s); rec.start(); time.sleep(.2)
                    ended = lambda n: dn.wait(lambda: any(f'DOWNLOAD state={x} {n}' in s.b.log()[mark:] for x in (2, 3, 4)), 20, .005)
                    if case == 'two':
                        GATES[name] = 'end'; ended(name); time.sleep(2.5); middle = still(); early = [t for t, im in rec.frames if ripples(im, rest, s.s)]
                        check(f'{tag}: the first end keeps the ring, without a ripple', not early and far(core(middle, s.s), core(rest, s.s)) > 3, ripple=len(early)); name = 'two-last.bin'
                    if case == 'cancelled':
                        s.open_at_hover(at); said = s.uia(uia, s.shown(), 'DownloadCancel')
                    else:
                        GATES[name] = {'failed': 'cut', 'resumed': 'once', 'ranged': 'once'}.get(case, 'end'); said = ''
                    ok = ended(name); zero = time.perf_counter()
                    if case == 'again':   # the check is on: a small file comes, whole at once
                        time.sleep(2.2); dn.ev(s.page, f"location.href='{base}/drag-explorer.txt'"); ok = ok and ended('drag-explorer'); zero = time.perf_counter()
                    if case == 'after':
                        time.sleep(.3); hv.glide(at, 150)
                    if case == 'cancelled':
                        s.rest_away()
                    time.sleep(7.5 if case in ('done', 'hover', 'after', 'two', 'again', 'resumed', 'ranged') else 4); frames = rec.stop(); popover = bool(s.shown()); quiet()
                    state = [l.split('DOWNLOAD state=')[1] for l in s.b.log()[mark:].splitlines() if 'DOWNLOAD state=' in l]
                    if case in ('resumed', 'ranged', 'failed'):   # the engine tries again by itself: never a second row, and the file whole under its own name
                        saved = {p.name: p.stat().st_size for p in s.downloads.iterdir() if p.name.startswith(case)}; log = s.b.log()[mark:]
                        check(f'{tag}: one row for the whole download' + ('' if case == 'failed' else ', its file whole under its name'), log.count(f'DOWNLOAD started {case}') == 1 and (case == 'failed' or saved == {f'{case}.bin': SIZE}),
                              started=log.count(f'DOWNLOAD started {case}'), taken_up=log.count('taken up again'), files=saved, from_byte=RANGED if case == 'ranged' else None)
                    if case == 'hover':
                        check(f'{tag}: the popover stayed open under the pointer all along', popover)
                    rows = s.b.log()[mark:].count(f'DOWNLOAD started {name}'); read(tag, frames, zero, rest, case in ('done', 'hover', 'after', 'two', 'again', 'resumed', 'ranged')); print('     started', rows, 'states', state, said, 'ended' if ok else 'NOT ENDED', flush=True)
            finally:
                hv.button(False); s.b.close()
    except Exception as e:   # noqa: BLE001 - reported as a failure
        check('harness', False, error=repr(e))
    finally:
        for n in GATES:
            GATES[n] = 'end'
        hv.move(*before); srv.shutdown()
    (out / 'result.json').write_text(json.dumps(res, ensure_ascii=False, indent=1, default=str), encoding='utf-8')
    print('FAILED: ' + ', '.join(res['failures']) if res['failures'] else 'The Downloads icon at the end of downloads: all checks passed', flush=True)
    hv.hygiene.tidy(out, failed=bool(res['failures']), keep=('*.png',))
    return 1 if res['failures'] else 0


if __name__ == '__main__':
    sys.exit(main())
