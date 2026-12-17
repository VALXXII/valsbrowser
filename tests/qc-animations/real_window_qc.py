"""QC animations (16/12 quality pass): real-window checks of the motions it fixed, on the built app.

    python tests/qc-animations/real_window_qc.py --app <built app dir> --out <dir> [--only find,downloads,tabs]

For the test server's own desktop only, with its screen lock held by the caller (VPS-HOWTO): it presses keys and clicks
there (keybd_event / mouse_event), so it needs that desktop to itself. Isolation as tests/downloads/download_navigation_e2e.py,
whose Browser it uses: a throwaway copy of the app with its own profile, session, settings and log beside the exe, the agent
guard checked before every launch (no agent at all), a job object, a local HTTP fixture on 127.0.0.1 only. Each scenario
samples the real windows frame by frame (rectangles, layered alpha, extended styles, screen pixels of the tab strip). The
server has no GPU: positions and frames, never smoothness. Every scenario runs twice: animations on, then the system's
« animations in windows » off (reduced motion), put back as it was in the end.

  find       Ctrl+F then Échap: the bar fades out over several frames, click-through meanwhile; a click on the page during
             the exit reaches the page; Ctrl+F in the middle brings it back from where it was. Reduced: hidden at once.
  downloads  a second download while the popover is open: its height grows over several frames, no single-frame jump; a
             third one on its heels carries on from where it is. Reduced: one step.
  tabs       30 tabs, Ctrl+1 then Ctrl+9: the strip glides over several frames; the wheel scrolls it at once.
"""
from __future__ import annotations
import argparse, ctypes, ctypes.wintypes as W, hashlib, http.server, json, os, shutil, struct, sys, threading, time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tests' / 'downloads'))
import download_navigation_e2e as dn   # noqa: E402  (its guarded Browser, job object, CDP transport and file fixture)

user = ctypes.WinDLL('user32', use_last_error=True)
gdi = ctypes.WinDLL('gdi32')
user.GetDC.restype = W.HDC; user.GetDC.argtypes = [W.HWND]
user.ReleaseDC.argtypes = [W.HWND, W.HDC]
gdi.CreateCompatibleDC.restype = W.HDC; gdi.CreateCompatibleDC.argtypes = [W.HDC]
gdi.CreateCompatibleBitmap.restype = W.HBITMAP; gdi.CreateCompatibleBitmap.argtypes = [W.HDC, ctypes.c_int, ctypes.c_int]
gdi.SelectObject.restype = W.HGDIOBJ; gdi.SelectObject.argtypes = [W.HDC, W.HGDIOBJ]
gdi.BitBlt.argtypes = [W.HDC, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, W.HDC, ctypes.c_int, ctypes.c_int, W.DWORD]
gdi.GetDIBits.argtypes = [W.HDC, W.HBITMAP, W.UINT, W.UINT, ctypes.c_void_p, ctypes.c_void_p, W.UINT]
gdi.DeleteObject.argtypes = [W.HGDIOBJ]; gdi.DeleteDC.argtypes = [W.HDC]
user.GetWindowLongW.argtypes = [W.HWND, ctypes.c_int]
user.GetLayeredWindowAttributes.argtypes = [W.HWND, ctypes.POINTER(W.DWORD), ctypes.POINTER(ctypes.c_ubyte), ctypes.POINTER(W.DWORD)]
user.SystemParametersInfoW.argtypes = [W.UINT, W.UINT, ctypes.c_void_p, W.UINT]
user.SetWindowPos.argtypes = [W.HWND, W.HWND, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, W.UINT]
user.SetForegroundWindow.argtypes = [W.HWND]
user.GetClientRect.argtypes = [W.HWND, ctypes.POINTER(W.RECT)]
user.ClientToScreen.argtypes = [W.HWND, ctypes.POINTER(W.POINT)]

VK_CONTROL, VK_ESCAPE, VK_MENU = 0x11, 0x1B, 0x12
SPI_GET, SPI_SET = 0x1042, 0x1043   # SPI_GET/SETCLIENTAREAANIMATION
FRAME = .008                          # sampling step (s)


def animations() -> bool:
    v = W.BOOL(); user.SystemParametersInfoW(SPI_GET, 0, ctypes.byref(v), 0); return bool(v.value)


def set_animations(on: bool):
    user.SystemParametersInfoW(SPI_SET, 0, ctypes.c_void_p(1 if on else 0), 0x2)   # SPIF_SENDCHANGE


def key(vk, down=True):
    user.keybd_event(vk, 0, 0 if down else 2, 0)


def chord(*vks):
    for vk in vks:
        key(vk)
    time.sleep(.03)
    for vk in reversed(vks):
        key(vk, False)


def click(x, y):
    user.SetCursorPos(int(x), int(y)); time.sleep(.02)
    user.mouse_event(0x2, 0, 0, 0, 0); time.sleep(.02); user.mouse_event(0x4, 0, 0, 0, 0)


def wheel(x, y, notches):
    user.SetCursorPos(int(x), int(y)); time.sleep(.02); user.mouse_event(0x800, 0, 0, int(120 * notches) & 0xFFFFFFFF, 0)


def windows_of(pid: int, cls: str) -> list:
    own = []

    @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def find(hwnd, _):
        p = W.DWORD(); user.GetWindowThreadProcessId(hwnd, ctypes.byref(p))
        name = ctypes.create_unicode_buffer(64); user.GetClassNameW(hwnd, name, 64)
        if p.value == pid and name.value == cls:
            own.append(hwnd)
        return True
    user.EnumWindows(find, 0)
    return own


def rect(h):
    r = W.RECT(); user.GetWindowRect(h, ctypes.byref(r)); return (r.left, r.top, r.right, r.bottom)


def alpha(h):
    k, a, f = W.DWORD(), ctypes.c_ubyte(), W.DWORD()
    return a.value if user.GetLayeredWindowAttributes(h, ctypes.byref(k), ctypes.byref(a), ctypes.byref(f)) and f.value & 2 else 255


def exstyle(h):
    return user.GetWindowLongW(h, -20) & 0xFFFFFFFF


def grab(x, y, w, h) -> bytes:
    """Screen pixels (32-bit BGRA rows, bottom-up), as the desktop composes them (layered windows included)."""
    screen = user.GetDC(None); dc = gdi.CreateCompatibleDC(screen); bmp = gdi.CreateCompatibleBitmap(screen, w, h)
    old = gdi.SelectObject(dc, bmp); gdi.BitBlt(dc, 0, 0, w, h, screen, x, y, 0x00CC0020)
    info = struct.pack('<IiiHHIIiiII', 40, w, h, 1, 32, 0, 0, 0, 0, 0, 0); buf = ctypes.create_string_buffer(w * h * 4)
    gdi.GetDIBits(dc, bmp, 0, h, buf, info, 0)
    gdi.SelectObject(dc, old); gdi.DeleteObject(bmp); gdi.DeleteDC(dc); user.ReleaseDC(None, screen)
    return buf.raw


def save_bmp(path: Path, w, h, pixels: bytes):
    head = struct.pack('<2sIHHI', b'BM', 54 + len(pixels), 0, 0, 54) + struct.pack('<IiiHHIIiiII', 40, w, h, 1, 32, 0, len(pixels), 2835, 2835, 0, 0)
    path.write_bytes(head + pixels)


def foreground(h):
    key(VK_MENU); key(VK_MENU, False)   # the foreground lock lets a process that just "pressed" a key bring a window up
    user.ShowWindow(h, 9); user.SetForegroundWindow(h); time.sleep(.3)


PAGE = """<!doctype html><title>QC</title><body style="margin:0;height:100vh;background:#203040">
<p style="color:#fff;font:16px sans-serif;padding:40px">Real-window QC page</p>
<script>window.clicks=0;document.addEventListener('mousedown',()=>window.clicks++);</script>"""


class Fixture(dn.Fixture):
    def do_GET(self):
        if self.path.startswith('/qc'):
            body = PAGE.encode()
            self.send_response(200); self.send_header('Content-Type', 'text/html; charset=utf-8')
            self.send_header('Content-Length', str(len(body))); self.send_header('Cache-Control', 'no-store'); self.end_headers(); self.wfile.write(body); return
        return super().do_GET()


def main() -> int:
    ap = argparse.ArgumentParser(); ap.add_argument('--app', required=True); ap.add_argument('--out', required=True)
    ap.add_argument('--only', default='find,downloads,tabs')
    a = ap.parse_args()
    src, out = Path(a.app).resolve(), Path(a.out).resolve()
    shutil.rmtree(out, ignore_errors=True); out.mkdir(parents=True)
    downloads = out / 'downloads'; downloads.mkdir()
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Fixture); base = f'http://127.0.0.1:{srv.server_port}'
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    job = dn.kill_on_close_job()
    res = {'animations_at_start': animations(), 'checks': {}, 'failures': []}
    print(f'client area animation (SPI 0x1042) at start: {res["animations_at_start"]}', flush=True)
    apps = []

    def check(name, ok, **seen):
        res['checks'][name] = {'ok': bool(ok), **seen}
        if not ok:
            res['failures'].append(name)
        print(('ok   ' if ok else 'FAIL ') + name + ' ' + json.dumps(seen, ensure_ascii=False, default=str)[:700], flush=True)

    def launch(tag):
        app = out / f'app-{tag}'; app.mkdir()
        for f in ('browser.exe', 'WebView2Loader.dll', 'version.json'):
            if (src / f).exists():
                shutil.copy2(src / f, app / f)
        shutil.copytree(src / 'assets', app / 'assets'); apps.append(app)
        env = dn.guarded_env(dict(os.environ), app)   # the proof before any launch: the test switch on, no agent named
        assert env.get('BROWSER_ANNOTATIONS_TEST') == '1' and 'BROWSER_CHAT_REAL_AGENT' not in env, 'agent guard'
        b = dn.Browser(app, base, downloads, False, job)   # guarded again inside (guarded_env + launch_guard + watch)
        h = dn.wait(b.window, 20)
        if not h:
            raise RuntimeError('no browser window')
        user.SetWindowPos(h, None, 40, 40, 1100, 760, 0x14)   # SWP_NOZORDER | SWP_NOACTIVATE
        foreground(h)
        page = b.connect(lambda t: '/page' in t.get('url', '') or '/qc' in t.get('url', ''), 20)
        if page:
            dn.ev(page, f"location.href='{base}/qc'"); time.sleep(1.5)
        return b, h, page

    def sample(fn, seconds):
        frames, end = [], time.monotonic() + seconds
        while time.monotonic() < end:
            frames.append((round(time.monotonic(), 4), fn())); time.sleep(FRAME)
        return frames

    def find_scenario(b, h, page, reduced):
        tag = 'reduced' if reduced else 'animated'
        foreground(h); chord(VK_CONTROL, ord('F'))
        bar = dn.wait(lambda: next((w for w in windows_of(b.proc.pid, 'LisiereFindBar') if user.IsWindowVisible(w)), None), 5)
        if not bar:
            check(f'find [{tag}]: Ctrl+F opens the bar', False); return
        time.sleep(.6)
        top0 = rect(bar)[1]
        key(VK_ESCAPE); key(VK_ESCAPE, False)
        frames = sample(lambda: (bool(user.IsWindowVisible(bar)), alpha(bar), rect(bar)[1], bool(exstyle(bar) & 0x20)), .45)
        shown = [f for f in frames if f[1][0]]
        alphas = sorted({f[1][1] for f in shown if 0 < f[1][1] < 255})
        if reduced:
            # The key's own way in (page engine -> browser) takes a few frames; then the bar goes in one step, never partly faded.
            check(f'find [{tag}]: Échap hides the bar at once (no partly faded frame)', not alphas and not frames[-1][1][0],
                  frames_visible_before_the_key_lands=len(shown), alphas=alphas)
        else:
            through = all(f[1][3] for f in shown if f[1][1] < 255)
            check(f'find [{tag}]: Échap fades the bar out over several frames, click-through meanwhile, then hides it',
                  len(alphas) >= 3 and through and not frames[-1][1][0], distinct_alphas=alphas[:12], frames_visible=len(shown),
                  hidden_at_end=not frames[-1][1][0], tops=sorted({f[1][2] for f in shown})[:8], top_before=top0)
            # A click on the page during the exit reaches the page (the bar lets it through).
            foreground(h); chord(VK_CONTROL, ord('F')); time.sleep(.6)
            r = rect(bar); before = dn.ev(page, 'window.clicks') if page else None
            key(VK_ESCAPE); key(VK_ESCAPE, False); time.sleep(.04)
            mid_alpha, mid_through = alpha(bar), bool(exstyle(bar) & 0x20)
            click((r[0] + r[2]) / 2, (r[1] + r[3]) / 2); time.sleep(.5)
            after = dn.ev(page, 'window.clicks') if page else None
            check(f'find [{tag}]: a click on the bar during its exit reaches the page under it',
                  isinstance(before, int) and isinstance(after, int) and after > before and mid_through and 0 < mid_alpha < 255,
                  clicks_before=before, clicks_after=after, alpha_at_click=mid_alpha, click_through=mid_through)
            # Ctrl+F in the middle of the exit: back from where it was, no blink.
            foreground(h); chord(VK_CONTROL, ord('F')); time.sleep(.6)
            key(VK_ESCAPE); key(VK_ESCAPE, False); time.sleep(.06)
            at = alpha(bar); chord(VK_CONTROL, ord('F'))
            again = sample(lambda: (bool(user.IsWindowVisible(bar)), alpha(bar), bool(exstyle(bar) & 0x20)), .35)
            seq = [f[1][1] for f in again]
            check(f'find [{tag}]: Ctrl+F during the exit brings the bar back from where it was (never hidden, no drop)',
                  all(f[1][0] for f in again) and min(seq) >= min(at, seq[0]) - 40 and seq[-1] == 255 and not again[-1][1][2],
                  alpha_when_interrupted=at, alphas=seq[:20], click_through_at_end=again[-1][1][2])
            key(VK_ESCAPE); key(VK_ESCAPE, False); time.sleep(.5)

    def downloads_scenario(b, h, page, reduced):
        tag = 'reduced' if reduced else 'animated'
        if not page:
            check(f'downloads [{tag}]: page reachable', False); return

        def start(name):   # as typed in the address bar: the navigation turns into a download, the page stays
            page.call('Page.navigate', {'url': f'{base}/files/download?name={name}'})

        def popover():
            return next((w for w in windows_of(b.proc.pid, 'LisiereDownloads') if user.IsWindowVisible(w)), None)
        foreground(h); mark = len(b.log())
        for attempt in range(3):   # the engine may drop a fresh profile's first download request (« no download came »): try again
            start(f'qc-{tag}-1-{attempt}.bin')
            if dn.wait(lambda: 'DOWNLOAD started' in b.log()[mark:], 5):
                break
        pop = dn.wait(popover, 10)
        if not pop:
            check(f'downloads [{tag}]: the popover opens on a download', False, foreground=user.GetForegroundWindow() == h,
                  log=[l for l in b.log()[mark:].splitlines() if 'DOWNLOAD' in l][:6]); return
        time.sleep(1.2)
        h0 = rect(pop)[3] - rect(pop)[1]
        if not user.IsWindowVisible(pop):
            check(f'downloads [{tag}]: the popover stays open', False); return
        start(f'qc-{tag}-2.bin'); time.sleep(.12); start(f'qc-{tag}-3.bin')   # same page, each with its own gesture
        frames = sample(lambda: (rect(pop), bool(user.IsWindowVisible(pop))), 1.6)
        visible = [f[1][1] for f in frames]
        heights = [f[1][0][3] - f[1][0][1] for f in frames if f[1][1]]
        steps = [b2 - a2 for a2, b2 in zip(heights, heights[1:]) if b2 != a2]
        total = (heights[-1] - h0) if heights else 0
        distinct = sorted(set(heights))
        if not heights:
            check(f'downloads [{tag}]: the popover stays open while the list changes', False, height_before=h0, visible=visible[:6],
                  log=[l for l in b.log()[mark:].splitlines() if 'DOWNLOAD' in l][:8]); return
        if reduced:
            check(f'downloads [{tag}]: the popover takes its new height at once (one step per change)', total > 0 and len(steps) <= 2,
                  height_before=h0, heights=distinct, steps=steps)
        else:
            check(f'downloads [{tag}]: the popover grows over several frames, never a jump, through a second change on its heels',
                  total > 0 and len(steps) >= 4 and max(steps) <= .6 * total and all(s > 0 for s in steps),
                  height_before=h0, height_after=heights[-1] if heights else None, steps=steps[:30])
        r = rect(pop); px = grab(r[0], r[1], r[2] - r[0], r[3] - r[1]); save_bmp(out / f'downloads-{tag}-end.bmp', r[2] - r[0], r[3] - r[1], px)
        key(VK_ESCAPE); key(VK_ESCAPE, False); time.sleep(.6)

    def tabs_scenario(b, h, page, reduced):
        tag = 'reduced' if reduced else 'animated'
        foreground(h)
        for _ in range(29):
            chord(VK_CONTROL, ord('T')); time.sleep(.12)
        time.sleep(1.5); foreground(h)
        cr = W.RECT(); user.GetClientRect(h, ctypes.byref(cr)); o = W.POINT(0, 0); user.ClientToScreen(h, ctypes.byref(o))
        strip = (o.x, o.y, cr.right, 48)
        chord(VK_CONTROL, ord('1')); time.sleep(1.0)
        before = grab(*strip)
        chord(VK_CONTROL, ord('9'))
        frames = sample(lambda: hashlib.sha1(grab(*strip)).hexdigest()[:12], .7)
        changes = sum(1 for x, y in zip(frames, frames[1:]) if x[1] != y[1])
        save_bmp(out / f'tabs-{tag}-after.bmp', strip[2], strip[3], grab(*strip)); save_bmp(out / f'tabs-{tag}-before.bmp', strip[2], strip[3], before)
        if reduced:
            check(f'tabs [{tag}]: Ctrl+9 shows the last tab at once', changes <= 3, frame_changes=changes)
        else:
            check(f'tabs [{tag}]: Ctrl+9 glides the strip to the last tab over several frames', changes >= 4, frame_changes=changes)
            chord(VK_CONTROL, ord('1')); time.sleep(.15); chord(VK_CONTROL, ord('9'))   # interrupted on its way back
            mid = sample(lambda: hashlib.sha1(grab(*strip)).hexdigest()[:12], .7)
            check(f'tabs [{tag}]: Ctrl+9 in the middle of a glide turns it around (frames keep changing, then settle)',
                  sum(1 for x, y in zip(mid, mid[1:]) if x[1] != y[1]) >= 3 and mid[-1][1] == mid[-2][1], frames=len(mid))
            time.sleep(.6)
            wheel(strip[0] + strip[2] // 2, strip[1] + 20, 3)
            wf = sample(lambda: hashlib.sha1(grab(*strip)).hexdigest()[:12], .5)
            first = next((i for i, (x, y) in enumerate(zip(wf, wf[1:])) if x[1] != y[1]), None)
            wchanges = sum(1 for x, y in zip(wf, wf[1:]) if x[1] != y[1])
            check(f'tabs [{tag}]: the wheel scrolls the strip at once (one or two frames, never a glide)', wchanges <= 3,
                  frame_changes=wchanges, first_change_frame=first)

    scenarios = [s for s in a.only.split(',') if s]
    start_anim = animations()
    try:
        for reduced in (False, True):
            set_animations(not reduced); time.sleep(.5)
            print(f'--- {"reduced motion (animations off)" if reduced else "animations on"}: SPI says {animations()}', flush=True)
            for s in scenarios:
                b = None
                try:
                    b, h, page = launch(f'{s}-{"reduced" if reduced else "animated"}')
                    {'find': find_scenario, 'downloads': downloads_scenario, 'tabs': tabs_scenario}[s](b, h, page, reduced)
                except Exception as e:   # noqa: BLE001  a scenario that could not run is a failure, the others still run
                    check(f'{s} [{"reduced" if reduced else "animated"}]: ran', False, error=repr(e)[:300])
                finally:
                    if b:
                        b.close()
                    for app in apps:
                        dn.stop_by_path(app)
    finally:
        set_animations(start_anim)
        res['animations_at_end'] = animations()
        print(f'client area animation put back: {res["animations_at_end"]}', flush=True)
        srv.shutdown()
    (out / 'result.json').write_text(json.dumps(res, ensure_ascii=False, indent=1, default=str), encoding='utf-8')
    print(f'{len(res["checks"]) - len(res["failures"])} / {len(res["checks"])} checks ok', flush=True)
    return 1 if res['failures'] else 0


if __name__ == '__main__':
    sys.exit(main())
