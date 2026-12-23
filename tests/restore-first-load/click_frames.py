#!/usr/bin/env python3
"""What is on screen between the click on a restored tab that waits and its first image: a picture at every frame.

Two restored tabs on local pages of one flat colour each: the one on screen blue, the one that waits dark green, answered
after --delay ms. The tab is chosen, the window is copied at every composition of the desktop (DwmFlush) until after its page
shows. Per frame:
  * the page's place: the blue page, the canvas (the window's own grey), the green page, or anything else;
  * no pixel near white there, ever; the blue page never comes back once gone; nothing but the canvas in between;
  * the loading bar in the address field: brighter than the same field at rest once the tab is loaded. It must be there
    within --bar-ms of the blue page leaving, and still there at the last frame before the green page.
The pictures of every change are kept in --out. The canvas and the bar are drawn by the window itself, which only the REAL
desktop composes: --screen (a screen slot). Without it, on a desktop never displayed, the page's place alone is judged.
  python -I tests/restore-first-load/click_frames.py --build build/restore-on-demand-app --layout top|side [--reduced] [--screen]
Exit code 0 = every check passed. No agent of this computer (tests/agent-guard).
"""
from __future__ import annotations
import argparse
import ctypes
import ctypes.wintypes as W
import http.server
import importlib.util
import json
import pathlib
import shutil
import sys
import threading
import time

HERE = pathlib.Path(__file__).resolve().parent
_spec = importlib.util.spec_from_file_location('restore_on_demand', HERE / 'on_demand.py')
O = importlib.util.module_from_spec(_spec); sys.modules[_spec.name] = O; _spec.loader.exec_module(O)
R, check, wait = O.R, O.check, O.wait
BLUE, GREEN, CANVAS = (0x2E, 0x7D, 0xF6), (0x10, 0x38, 0x20), (0x17, 0x17, 0x17)
u32, g32, dwm = R.u32, ctypes.WinDLL('gdi32'), ctypes.WinDLL('dwmapi')
for f, args, res in [
    (u32.GetDpiForWindow, [W.HWND], W.UINT), (u32.GetDC, [W.HWND], W.HDC), (u32.ReleaseDC, [W.HWND, W.HDC], ctypes.c_int),
    (u32.GetClientRect, [W.HWND, ctypes.POINTER(W.RECT)], W.BOOL), (u32.ClientToScreen, [W.HWND, ctypes.POINTER(W.POINT)], W.BOOL),
    (u32.SetWindowPos, [W.HWND, W.HWND] + [ctypes.c_int] * 4 + [W.UINT], W.BOOL), (u32.SetForegroundWindow, [W.HWND], W.BOOL),
    (u32.PrintWindow, [W.HWND, W.HDC, W.UINT], W.BOOL),
    (g32.BitBlt, [W.HDC] + [ctypes.c_int] * 4 + [W.HDC, ctypes.c_int, ctypes.c_int, W.DWORD], W.BOOL),
    (g32.CreateCompatibleDC, [W.HDC], W.HDC), (g32.DeleteDC, [W.HDC], W.BOOL), (g32.DeleteObject, [W.HGDIOBJ], W.BOOL),
    (g32.CreateDIBSection, [W.HDC, ctypes.c_void_p, W.UINT, ctypes.POINTER(ctypes.c_void_p), W.HANDLE, W.DWORD], W.HBITMAP),
    (g32.SelectObject, [W.HDC, W.HGDIOBJ], W.HGDIOBJ)]:
    f.argtypes, f.restype = args, res


class BIH(ctypes.Structure):
    _fields_ = [('biSize', W.DWORD), ('biWidth', W.LONG), ('biHeight', W.LONG), ('biPlanes', W.WORD), ('biBitCount', W.WORD), ('biCompression', W.DWORD),
                ('biSizeImage', W.DWORD), ('biXPelsPerMeter', W.LONG), ('biYPelsPerMeter', W.LONG), ('biClrUsed', W.DWORD), ('biClrImportant', W.DWORD)]


def serve(delay_ms):
    asked = []

    class H(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            colour = {'/blue': BLUE, '/green': GREEN}.get(self.path)
            if colour:
                asked.append((time.perf_counter(), self.path))
            if self.path == '/green':
                time.sleep(delay_ms / 1000)
            # a corner changing by one level at every frame: the page presents all the time, so every composition is new
            body = ('<!doctype html><meta name="color-scheme" content="dark"><title>%s</title><style>@keyframes t{from{opacity:0}to{opacity:.01}}'
                    '#t{position:fixed;left:0;top:0;width:2px;height:2px;background:#fff;animation:t .05s linear infinite alternate}</style>'
                    '<body style="margin:0;background:#%02x%02x%02x"><div id="t"></div>' % ((self.path[1:],) + colour)).encode() if colour else b''
            self.send_response(200 if colour else 404); self.send_header('Content-Type', 'text/html'); self.send_header('Content-Length', str(len(body)))
            self.send_header('Cache-Control', 'no-store'); self.end_headers(); self.wfile.write(body)

        def log_message(self, *a):
            pass
    s = http.server.ThreadingHTTPServer(('127.0.0.1', 0), H); threading.Thread(target=s.serve_forever, daemon=True).start()
    return s, f'http://127.0.0.1:{s.server_address[1]}', asked


def capture(win, screen, act, until, seconds):
    """Copies of the window's client area at every composition: [(ms since the click, BGRA bytes)], width, height."""
    r = W.RECT(); u32.GetClientRect(win, ctypes.byref(r)); w, h = r.right, r.bottom
    dc = u32.GetDC(None if screen else win); mem = g32.CreateCompatibleDC(dc); bi = BIH(ctypes.sizeof(BIH), w, -h, 1, 32); bits = ctypes.c_void_p()
    dib = g32.CreateDIBSection(dc, ctypes.byref(bi), 0, ctypes.byref(bits), None, 0); old = g32.SelectObject(mem, dib)

    def grab():
        if screen:
            o = W.POINT(0, 0); u32.ClientToScreen(win, ctypes.byref(o)); g32.BitBlt(mem, 0, 0, w, h, dc, o.x, o.y, 0x40CC0020)   # SRCCOPY | CAPTUREBLT
        else:
            u32.PrintWindow(win, mem, 2)   # PW_RENDERFULLCONTENT
        return ctypes.string_at(bits, w * h * 4)
    frames = []; clicked = None; start = time.perf_counter(); done = None
    while time.perf_counter() - start < seconds:
        if clicked is None and time.perf_counter() - start > 0.15:
            clicked = time.perf_counter(); act()
        dwm.DwmFlush(); d = grab(); now = time.perf_counter()
        if not frames or d != frames[-1][1]:
            frames.append((now, d))
        if done is None and clicked and until(d, w, h):
            done = now
        if done and now - done > 1.2:   # past the bar's end (360 + 200 ms)
            break
    g32.SelectObject(mem, old); g32.DeleteObject(dib); g32.DeleteDC(mem); u32.ReleaseDC(None if screen else win, dc)
    return [((t - clicked) * 1000, d) for t, d in frames], w, h, clicked


def near(p, c, by=6):
    return all(abs(p[i] - c[i]) <= by for i in range(3))


def px(d, w, x, y):
    o = (y * w + x) * 4; return d[o + 2], d[o + 1], d[o]


def judge(d, w, h, box):
    """What fills the page's place (a grid of it) and how many of its points are near white."""
    seen = {'blue': 0, 'green': 0, 'canvas': 0, 'other': 0}; white = 0
    for y in range(box[1], box[3], 12):
        for x in range(box[0], box[2], 12):
            p = px(d, w, x, y); white += min(p) >= 200
            seen['blue' if near(p, BLUE) else 'green' if near(p, GREEN) else 'canvas' if near(p, CANVAS) else 'other'] += 1
    return max(seen, key=seen.get) if max(seen.values()) >= 0.98 * sum(seen.values()) else 'mixed ' + '/'.join(f'{k} {v}' for k, v in seen.items() if v), white


def bar_width(d, rest, w, rows, right):
    """The loading bar: the longest run of points brighter by the same small step than the window at rest, in the chrome."""
    best = 0
    for y in rows:
        a, b = d[y * w * 4:(y * w + right) * 4], rest[y * w * 4:(y * w + right) * 4]
        if a == b:
            continue
        run = 0
        for x in range(right):
            step = [a[x * 4 + i] - b[x * 4 + i] for i in range(3)]
            run = run + 1 if 6 <= min(step) and max(step) <= 30 and max(step) - min(step) <= 4 else 0
            best = max(best, run)
    return best


def png(path, d, w, h):
    from PIL import Image
    Image.frombuffer('RGBA', (w, h), d, 'raw', 'BGRA', 0, 1).convert('RGB').save(path)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--build', required=True); p.add_argument('--layout', choices=('top', 'side'), default='top')
    p.add_argument('--reduced', action='store_true', help='« Réduire les animations » on'); p.add_argument('--screen', action='store_true')
    p.add_argument('--delay', type=int, default=700, help='ms before the waiting page answers')
    p.add_argument('--bar-ms', type=float, default=100.0); p.add_argument('--out', help='default: build/restore-first-load/frames-<layout>…')
    a = p.parse_args(); build = (O.ROOT / a.build).resolve(); assert (build / 'browser.exe').is_file(), f'no browser.exe in {build}'
    name = f'frames-{a.layout}{"-reduced" if a.reduced else ""}{"-screen" if a.screen else ""}'
    R.WORK.mkdir(parents=True, exist_ok=True); out = pathlib.Path(a.out).resolve() if a.out else R.WORK / f'{name}-pictures'
    assert out.is_relative_to(O.ROOT / 'build'), f'pictures under build/ only, not {out}'
    shutil.rmtree(out, ignore_errors=True); out.mkdir(parents=True)
    s, base, asked = serve(a.delay); b = O.Browser(build, name)
    on = (lambda fn: fn()) if a.screen else b.desk
    try:
        b.fresh(); b.write_settings(False)
        with open(b.app / 'settings', 'a', encoding='utf-8', newline='\n') as f:
            f.write(f'reduce-motion={1 if a.reduced else 0}\n')
        b.seed(O.session([base + '/blue', base + '/green'], 0)); b.start(R.free_port(), args=(f'--tab-layout={a.layout}',), screen=a.screen); pid = b.pid
        win = [None]
        check(wait(lambda: win.__setitem__(0, on(lambda: R.find_main(pid))) or win[0], 40), 'the window is there'); win = win[0]

        def place():
            k = u32.GetDpiForWindow(win) / 96; u32.SetWindowPos(win, None, 40, 40, round(1000 * k), round(640 * k), 0x0014)
            if a.screen:
                u32.SetForegroundWindow(win)
            return k
        k = on(place); left, top = round((8 if a.layout == 'top' else 256) * k), round((90 if a.layout == 'top' else 48) * k)
        box = lambda w, h: (left + 8, top + 8, w - round(16 * k), h - round(16 * k))
        check(wait(lambda: any(q == '/blue' for _, q in asked), 60), 'the page on screen is asked for'); time.sleep(3)
        frames, w, h, clicked = on(lambda: capture(win, a.screen, lambda: u32.PostMessageW(win, O.SHORTCUT, O.SELECT_TAB + 1, 0),
                                                   lambda d, w, h: near(px(d, w, w // 2 + left // 2, h // 2), GREEN), 12))
        rest = frames[-1][1]; rows = range(round(2 * k), round((81 if a.layout == 'top' else 90) * k), 2); right = w if a.layout == 'top' else left
        told = []; last = None
        for t, d in frames:
            what, white = judge(d, w, h, box(w, h)); bar = bar_width(d, rest, w, rows, right) / k if a.screen and t >= 0 and what != 'blue' else 0
            told.append({'ms': round(t, 1), 'page': what, 'white': white, 'bar': round(bar, 1)})
            if what != last or white or (0 <= t < 250):
                try:
                    png(out / f'{len(told):04d}-{round(t):+05d}ms-{what.split(" ")[0]}.png', d, w, h)
                except ImportError:
                    pass
            last = what
        (out / 'frames.json').write_text(json.dumps(told, indent=1), encoding='utf-8')
        gone = next((i for i, f in enumerate(told) if f['ms'] >= 0 and f['page'] != 'blue'), None); green = next((i for i, f in enumerate(told) if f['page'] == 'green'), None)
        steps = [f['page'] for i, f in enumerate(told) if not i or told[i - 1]['page'] != f['page']]
        print(f'     {len(told)} different frames; the page\'s place: {" > ".join(steps)}', flush=True)
        if check(told[0]['page'] == 'blue' and gone is not None and green is not None, 'the blue page before the click, the green one at the end'):
            at = next(t for t, q in asked if q == '/green')
            print(f'     after the click: blue page gone {told[gone]["ms"]:.0f} ms, its page asked for {(at - clicked) * 1000:.0f} ms, green page {told[green]["ms"]:.0f} ms', flush=True)
            check(not any(f['white'] for f in told), f'no white in any frame ({sum(f["white"] > 0 for f in told)} with)')
            check(all(f['page'] != 'blue' and 'blue' not in f['page'] for f in told[gone:]), 'the previous page never comes back')
            check(all(f['page'] == 'green' for f in told[green:]), 'once there, its page stays')
            if a.screen:
                between = told[gone:green]
                check(between and all(f['page'] == 'canvas' for f in between), f'in between, the window\'s own background and nothing else ({len(between)} frames)')
                first = next((f for f in between if f['bar'] >= 4), None)   # it grows from nothing: a few DIP at the first frame in a narrow column
                check(first and first['ms'] - told[gone]['ms'] <= a.bar_ms, f'the loading bar with it ({first["ms"] - told[gone]["ms"]:.0f} ms after, {first["bar"]:.0f} DIP)' if first else 'the loading bar with it (never seen)')
                check(between and between[-1]['bar'] >= 12, f'… and until the page shows ({between[-1]["bar"] if between else 0} DIP at the last frame before)')
        O.G.check_log(b.log, None, expect_agent=False); O.G.check_agents_quiet(b.log); check(True, 'agent guard: no agent of this computer')
    finally:
        b.close(); s.shutdown()
    print(f'{"FAIL" if O.failures else "PASS"} click on a waiting tab, frame by frame ({name}): {O.failures} failure(s); pictures in {out}', flush=True)
    return 1 if O.failures else 0


if __name__ == '__main__':
    sys.exit(main())
