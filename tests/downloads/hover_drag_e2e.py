"""The Downloads popover opened by resting on its icon, and its files dragged out (ticket 251): real window, real pointer.

    python tests/downloads/hover_drag_e2e.py --app <built app dir> --out <dir> [--only top,side,compact,focus,refused,held,own] [--size 1044x788]

A SCREEN test: it moves the real pointer, presses keys and needs the session's desktop for itself (the server's `screen`
queue, never the owner's computer). One browser per layout (tabs on top, normal column, compact column), one in Mode Focus,
one for a file waiting for « Conserver ».

  - hover:   opens in 100 to 400 ms, takes neither the front nor the typing; crossing the icon opens nothing; icon -> popover,
             straight and in diagonal; out of both it closes after the grace; no tooltip over it;
  - click:   right after the hover it stays, with the pointer far away; the next click closes it and it does not come back
             under the still pointer; Ctrl+J the same;
  - Échap:   closes it and nothing else (the page does not see the key, even held down), the typing stays in the page or
             in the address field; it does not come back under the still pointer; the next Échap is the page's again;
  - never at hover: a button held, a menu open, « Voir tout » open, another application in front;
  - rows:    captures at rest and hovered (download-rest / download-hover), the row being the one in progress; a click as
             fast as the pointer on a hidden button only shows it, the next one acts;
  - drag:    to an Explorer folder, with and without Maj, and to a local page: copied each time, the original and its zone
             mark still there, nothing opened, a running download goes on; Échap: nothing copied;
  - own:     a file let go on the popover it comes from, after a few pixels or more, or given up with Échap there: nothing
             opens, no new tab, the popover stays under the pointer (open at hover or kept by a click), Windows' pointer says
             « not allowed », and it closes after the grace once the pointer is out; dropped on another application the front
             stays that application's. In the three layouts, and in a window of --size pixels when given;
  - refused: Windows refuses to drag (the browser's own test hook, BROWSER_TEST_DRAG): the toast, and its button that opens the
             folder;
  - held:    a popover opened by itself for « Conserver » does not close because the pointer is elsewhere.

Isolation: tests/downloads/held_download_e2e.py's (throwaway copy of the app, sealed home, agent guard, one KILL_ON_JOB_CLOSE
job per browser, fixture on 127.0.0.1). The Explorer window opened here shows a folder of <out> only and is closed by its
handle. Explorer lives in the session's own process: nothing of it is stopped.
"""
from __future__ import annotations
import argparse, ctypes, ctypes.wintypes as W, http.server, importlib.util, json, os, shutil, subprocess, sys, threading, time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path); mod = importlib.util.module_from_spec(spec); spec.loader.exec_module(mod); return mod


hd = load('held_download_e2e', Path(__file__).with_name('held_download_e2e.py'))
fastgrab = load('fastgrab', ROOT / 'tests' / 'annotations' / 'fastgrab.py')
dn, hygiene = hd.dn, hd.hygiene
u32 = ctypes.WinDLL('user32', use_last_error=True)
u32.WindowFromPoint.argtypes = [W.POINT]; u32.WindowFromPoint.restype = W.HWND
u32.GetAncestor.argtypes = [W.HWND, W.UINT]; u32.GetAncestor.restype = W.HWND
u32.GetForegroundWindow.restype = W.HWND
u32.SetForegroundWindow.argtypes = [W.HWND]
u32.SetWindowPos.argtypes = [W.HWND, W.HWND, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, W.UINT]
u32.PostMessageW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM]
u32.IsWindowVisible.argtypes = [W.HWND]
u32.GetWindowRect.argtypes = [W.HWND, ctypes.POINTER(W.RECT)]
u32.ClientToScreen.argtypes = [W.HWND, ctypes.POINTER(W.POINT)]
u32.GetClientRect.argtypes = [W.HWND, ctypes.POINTER(W.RECT)]
u32.GetDpiForWindow.argtypes = [W.HWND]

FINISHED = ['drag-explorer.txt', 'drag-shift.txt', 'drag-page.txt']   # downloaded in this order: the last is on top
SLOW = threading.Event()   # set: the slow file goes to its end
PAGE = b"""<!doctype html><meta charset="utf-8"><title>DROP</title><body style="margin:0;height:100vh;background:#223">
<input id="t" autofocus><script>
window.dropped=[];window.escapes=0;addEventListener('keydown',e=>{if(e.key==='Escape')++escapes;},true);const stop=e=>e.preventDefault();addEventListener('dragover',stop);addEventListener('dragenter',stop);
addEventListener('drop',async e=>{e.preventDefault();for(const f of e.dataTransfer.files)dropped.push({name:f.name,size:f.size,text:await f.text(),effect:e.dataTransfer.effectAllowed});});
</script>"""


def body_of(name):
    return (name + '\n').encode() * 200


class Fixture(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def do_GET(self):
        name = self.path.strip('/').split('?')[0]
        if name == 'page':
            self.send_response(200); self.send_header('Content-Type', 'text/html; charset=utf-8'); self.send_header('Content-Length', str(len(PAGE)))
            self.end_headers(); self.wfile.write(PAGE); return
        held = hd.FILES.get(name)
        if name not in FINISHED and name != 'running.bin' and not held:
            self.send_response(404); self.send_header('Content-Length', '0'); self.end_headers(); return
        size = 8 << 20 if name == 'running.bin' else len(held[0] if held else body_of(name))
        self.send_response(200); self.send_header('Content-Type', 'application/octet-stream'); self.send_header('Content-Length', str(size))
        self.send_header('Content-Disposition', f'attachment; filename="{held[1] if held else name}"'); self.send_header('Cache-Control', 'no-store'); self.end_headers()
        if name != 'running.bin':
            self.wfile.write(held[0] if held else body_of(name)); return
        sent = 0
        while sent < size:   # 16 KB every 100 ms until the test lets it end
            piece = min(size - sent, size if SLOW.is_set() else 16 << 10)
            try:
                self.wfile.write(b'\0' * piece); self.wfile.flush()
            except OSError:
                return
            sent += piece
            if not SLOW.is_set():
                time.sleep(.1)

    def log_message(self, *a):
        pass


# ---- the real pointer and keyboard ------------------------------------------------------------------------------------
class MouseInput(ctypes.Structure):
    _fields_ = [('dx', W.LONG), ('dy', W.LONG), ('mouseData', W.DWORD), ('dwFlags', W.DWORD), ('time', W.DWORD), ('dwExtraInfo', ctypes.c_size_t)]


class KeyInput(ctypes.Structure):
    _fields_ = [('wVk', W.WORD), ('wScan', W.WORD), ('dwFlags', W.DWORD), ('time', W.DWORD), ('dwExtraInfo', ctypes.c_size_t)]


class InputUnion(ctypes.Union):
    _fields_ = [('mi', MouseInput), ('ki', KeyInput)]


class Input(ctypes.Structure):
    _fields_ = [('type', W.DWORD), ('u', InputUnion)]


def send(kind, **fields):
    i = Input(); i.type = kind; part = i.u.mi if kind == 0 else i.u.ki
    for k, v in fields.items():
        setattr(part, k, v)
    if u32.SendInput(1, ctypes.byref(i), ctypes.sizeof(Input)) != 1:
        raise OSError(f'SendInput refused ({ctypes.get_last_error()}): the session is locked or its desktop is not displayed')


def move(x, y):
    w, h = u32.GetSystemMetrics(0), u32.GetSystemMetrics(1)
    send(0, dx=int((x + .5) * 65536 / w), dy=int((y + .5) * 65536 / h), dwFlags=0x8001)   # absolute


def pointer():
    p = W.POINT(); u32.GetCursorPos(ctypes.byref(p)); return p.x, p.y


def glide(to, ms):
    a = pointer(); t0 = time.perf_counter()
    while True:
        k = min(1.0, (time.perf_counter() - t0) * 1000 / ms)
        move(round(a[0] + (to[0] - a[0]) * k), round(a[1] + (to[1] - a[1]) * k))
        if k >= 1:
            return
        time.sleep(.006)


def button(down, right=False):
    send(0, dwFlags=(0x8 if down else 0x10) if right else (0x2 if down else 0x4)); time.sleep(.03)


def click(right=False):
    button(True, right); button(False, right)


def key(vk, down=None):
    for d in ((True, False) if down is None else (down,)):
        send(1, wVk=vk, dwFlags=0 if d else 2); time.sleep(.02)


VK_SHIFT, VK_CONTROL, VK_ESCAPE = 0x10, 0x11, 0x1B


def rect(h):
    r = W.RECT(); u32.GetWindowRect(h, ctypes.byref(r)); return r.left, r.top, r.right, r.bottom


def files(explorer):
    """A point of the Explorer window's list of files, never of its folders on the left, at any scale."""
    l, t, r, b = rect(explorer); return r - 30, t + (b - t) * 3 // 5


def zone(path):
    try:
        return open(str(path) + ':Zone.Identifier', encoding='utf-8', errors='replace').read()
    except OSError:
        return ''


def strangers(pid):
    """The titled windows on screen that are not the browser's: a file opened by mistake adds one."""
    found = set()

    @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def each(h, _):
        p = W.DWORD(); u32.GetWindowThreadProcessId(W.HWND(h), ctypes.byref(p))
        if p.value != pid and u32.IsWindowVisible(h) and u32.GetWindowTextLengthW(W.HWND(h)):
            t = ctypes.create_unicode_buffer(200); u32.GetWindowTextW(W.HWND(h), t, 200); found.add((h, t.value))
        return True
    u32.EnumWindows(each, 0); return found


def explorer_windows():
    found = {}

    @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def each(h, _):
        c = ctypes.create_unicode_buffer(64); u32.GetClassNameW(W.HWND(h), c, 64)
        if c.value == 'CabinetWClass' and u32.IsWindowVisible(h):
            t = ctypes.create_unicode_buffer(300); u32.GetWindowTextW(W.HWND(h), t, 300); found[h] = t.value
        return True
    u32.EnumWindows(each, 0); return found


class CursorInfo(ctypes.Structure):
    _fields_ = [('cbSize', W.DWORD), ('flags', W.DWORD), ('hCursor', W.HANDLE), ('pt', W.POINT)]


def cursor():
    c = CursorInfo(); c.cbSize = ctypes.sizeof(c); u32.GetCursorInfo(ctypes.byref(c)); return c.hCursor


class Session:
    """One browser of one layout, its window placed at the top left of the screen."""
    size = None   # --size: that many pixels instead of the usual ones

    def __init__(self, src, out, name, base, layout, focus=False, extra_settings='', extra_env=None, beside=False):
        self.name, self.out, self.base, self.layout = name, out / name, base, layout
        app = self.out / 'app'; app.mkdir(parents=True)
        for f in ('browser.exe', 'WebView2Loader.dll', 'version.json'):
            if (src / f).exists():
                shutil.copy2(src / f, app / f)
        shutil.copytree(src / 'assets', app / 'assets')
        self.downloads = self.out / 'downloads'; self.downloads.mkdir()
        self.b = hd.Browser(app, base, self.downloads, hd.Desk(False), extra_env=extra_env,
                            extra_settings=f'tabs-position={layout}\nfocus-mode={int(focus)}\nannotation-onboarded=1\nannotation-connect-prompt=0\n{extra_settings}')
        try:
            self.page = self.b.connect(lambda t: t.get('url', '') == base + '/page', 60)
            if not self.page or not dn.wait(lambda: 'NAVIGATION OK ' + base + '/page' in self.b.log(), 30):
                raise RuntimeError(f'{name}: the fixture page did not load')
            self.h = dn.wait(lambda: next(iter(hd.windows_of(self.b.pid, 'LisiereBrowser')), None), 20)
            self.s = u32.GetDpiForWindow(self.h) / 96
            work = W.RECT(); u32.SystemParametersInfoW(0x30, 0, ctypes.byref(work), 0)   # 125 and 150 %: within the screen, beside the Explorer window when there is one
            wide = round(810 * self.s) if layout == 'side' else 0   # under 800 DIP the column turns compact by itself (src/sidebar.h autoCompactBelow)
            width = min(round(860 * self.s), (work.right - 390 if beside else work.right) - 20); x = 0 if width < wide else 10
            width, height = self.size or (max(width, wide), min(round(700 * self.s), work.bottom - 20))
            u32.SetWindowPos(self.h, None, x, 10, width, height, 0x4)
            time.sleep(1.2); self.front()
        except BaseException:
            self.b.close(); raise

    def front(self):
        """Ours in front, by a real click on its page (a background script may not take the front)."""
        for _ in range(5):
            if u32.GetForegroundWindow() == self.h:
                return True
            u32.SetWindowPos(self.h, W.HWND(-1), 0, 0, 0, 0, 0x13); move(*self.away()); time.sleep(.2)
            if u32.GetAncestor(u32.WindowFromPoint(W.POINT(*self.away())), 2) == self.h:
                click(); time.sleep(.3)
            u32.SetWindowPos(self.h, W.HWND(-2), 0, 0, 0, 0, 0x13); time.sleep(.2)
        raise RuntimeError(f'{self.name}: our window did not come in front')

    def away(self):
        """A point of the page far from the icon and from its popover."""
        l, t, r, b = rect(self.h)
        return (l + round(300 * self.s), t + round(560 * self.s)) if self.layout == 'top' else (r - round(120 * self.s), t + round(220 * self.s))

    def shown(self, cls='LisiereDownloads'):
        return next((h for h in hd.windows_of(self.b.pid, cls) if u32.IsWindowVisible(h)), None)

    def icon(self):
        """The Downloads button on screen (src/chrome-layout.h; the places read in the three layouts, in DIP)."""
        c = W.RECT(); u32.GetClientRect(self.h, ctypes.byref(c)); o = W.POINT(0, 0); u32.ClientToScreen(self.h, ctypes.byref(o))
        w, h = c.right / self.s, c.bottom / self.s
        x, y = {'top': (w - 55, 60), 'side': (153, h - 24), 'compact': (20, h - 64)}[self.layout]
        return o.x + round(x * self.s), o.y + round(y * self.s)

    def find_icon(self):
        """The place above checked in the real window: the button is what a click there opens. The column's tools share
        the width of the bottom row, so the click looks for it around the computed place."""
        x, y = self.icon(); step = round(14 * self.s)
        for n in (0, 1, -1, 2, -2, 3, -3, 4, -4, 5, -5):
            at = (x, y + n * step) if self.layout == 'compact' else (x + n * step, y)
            move(*self.away()); time.sleep(.5); mark = len(self.b.log()); move(*at)
            if dn.wait(lambda: 'DOWNLOADS opened at hover' in self.b.log()[mark:], 1.0, .02):
                move(*self.away()); dn.wait(lambda: not self.shown(), 2); return at
        return None

    def rest_away(self):
        move(*self.away()); dn.wait(lambda: not self.shown(), 2); time.sleep(.35)

    def open_at_hover(self, at):
        t0 = time.perf_counter(); move(*at)
        ok = dn.wait(self.shown, 1.5, .005)
        return round((time.perf_counter() - t0) * 1000) if ok else None

    def row(self, index):
        """The middle of a row's icon, on screen (NativeChrome::Downloads::Panel: 16 DIP, then one row every 48)."""
        l, t, _, _ = rect(self.shown()); return l + round(32 * self.s), t + round((32 + 48 * index) * self.s)

    def place(self):
        """The popover against its window: (seen, expected), pixels; expected from its place in DIP (src/downloads.h Panel, the
        three layouts' anchors) at this scale. Its own scale too: the same as the window's, so Windows never stretches it."""
        p = self.shown(); l, t, r, b = rect(p); wl, wt, wr, wb = rect(self.h); k = lambda dip: round(dip * self.s)
        x, y = {'top': (wr - k(6 + 268), wt + k(84)), 'side': (wl + k(8), wb - k(48) - (b - t)), 'compact': (wl + k(48), wb - k(40) - (b - t))}[self.layout]
        seen = (l, t, r - l, b - t, u32.GetDpiForWindow(p)); expected = (x, y, k(268), k(240), round(96 * self.s))
        return seen, expected, all(abs(a - e) <= 2 for a, e in zip(seen[:4], expected[:4])) and seen[4] == expected[4]

    def action(self, index, slot):
        """The middle of a row's button (NativeChrome::Downloads::Panel::ActionBox): 0 = left, 1 = right."""
        l, t, _, _ = rect(self.shown()); return l + round((202 + 32 * slot) * self.s), t + round((32 + 48 * index) * self.s)

    def uia(self, script, hwnd, automation_id, probe=False):
        """hd.Browser.uia on another window of the browser than its popover."""
        popover, self.b.popover = self.b.popover, lambda: hwnd
        try:
            return self.b.uia(script, automation_id, probe)
        finally:
            self.b.popover = popover

    def shoot(self, tag):
        l, t, r, b = rect(self.shown()); m = round(56 * self.s)
        g = fastgrab.Grabber((max(0, l - m), max(0, t - m), r + m, b + m)); g.image(g.grab()).save(self.out.parent / f'{self.name}-{tag}.png'); g.close()

    def download(self, name, end=True):
        self.front(); self.rest_away(); click(); time.sleep(.2)   # a real click on the page: without one the engine asks before a site's second download
        mark = len(self.b.log()); dn.ev(self.page, f"location.href='{self.base}/{name}'")
        if not dn.wait(lambda: ('DOWNLOAD state=2 ' if end else 'DOWNLOAD started ') + name in self.b.log()[mark:], 25):
            raise RuntimeError(f'{self.name}: {name} did not {"finish" if end else "start"}')


def main() -> int:
    ap = argparse.ArgumentParser(); ap.add_argument('--app', required=True); ap.add_argument('--out', required=True); ap.add_argument('--only', default=''); ap.add_argument('--size', default='')
    a = ap.parse_args(); Session.size = tuple(int(x) for x in a.size.split('x')) if a.size else None; src, out = Path(a.app).resolve(), Path(a.out).resolve()
    shutil.rmtree(out, ignore_errors=True); out.mkdir(parents=True)
    u32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    only = {n for n in a.only.split(',') if n}; res = {'checks': {}, 'failures': []}
    anim = W.BOOL(); u32.SystemParametersInfoW(0x1042, 0, ctypes.byref(anim), 0)   # read only
    res['screen'] = {'size': (u32.GetSystemMetrics(0), u32.GetSystemMetrics(1)), 'monitors': u32.GetSystemMetrics(80), 'windows_animations': bool(anim.value)}
    before = pointer()

    def check(name, ok, **seen):
        res['checks'][name] = {'ok': bool(ok), **seen}
        if not ok:
            res['failures'].append(name)
        print(('ok   ' if ok else 'FAIL ') + name + ' ' + json.dumps(seen, ensure_ascii=False, default=str)[:1500], flush=True)
        return bool(ok)

    def hover_checks(s, at):
        n = s.name; page_has = lambda: dn.ev(s.page, 'document.hasFocus()&&document.activeElement.id')
        dn.ev(s.page, "document.getElementById('t').focus();document.getElementById('t').value=''")
        times = []
        for _ in range(5):
            s.rest_away(); times.append(s.open_at_hover(at))
        check(f'{n}: resting on the icon opens the popover, felt as immediate', all(t is not None and 90 <= t <= 400 for t in times), ms=times)
        fg, typing = u32.GetForegroundWindow() == s.h, page_has()
        key(ord('A')); time.sleep(.2)
        check(f'{n}: open at hover, neither the front nor the typing left the page', fg and typing == 't' and dn.ev(s.page, "document.getElementById('t').value") == 'a',
              front=fg, focus=typing, typed=dn.ev(s.page, "document.getElementById('t').value"))
        time.sleep(1.0)
        check(f'{n}: no tooltip over the popover', s.shown() and not s.shown('LisiereTooltip'))
        s.rest_away(); mark = len(s.b.log()); dx, dy = (0, 90) if s.layout == 'compact' else (90, 0)   # across the icon, at an ordinary speed
        move(at[0] - dx, at[1] - dy); time.sleep(.3)
        for _ in range(3):
            glide((at[0] + dx, at[1] + dy), 220); time.sleep(.1); glide((at[0] - dx, at[1] - dy), 220); time.sleep(.1)
        time.sleep(.4)
        check(f'{n}: crossing the icon opens nothing', 'opened at hover' not in s.b.log()[mark:] and not s.shown())
        kept = []
        for where in range(4):   # to each corner of the popover and back, straight and in diagonal
            for ms in (150, 600):
                s.rest_away(); s.open_at_hover(at); mark = len(s.b.log()); r = rect(s.shown()); m = round(6 * s.s)
                glide(((r[0] + m) if where % 2 == 0 else (r[2] - m), (r[1] + m) if where < 2 else (r[3] - m)), ms); time.sleep(.5)
                glide(at, ms); time.sleep(.5); kept.append(bool(s.shown()) and 'closed at hover' not in s.b.log()[mark:])
        check(f'{n}: from the icon to every corner of the popover and back, it stays open', all(kept), kept=kept)
        closing = []
        for _ in range(3):
            s.rest_away(); s.open_at_hover(at); time.sleep(.2); t0 = time.perf_counter(); move(*s.away()); dn.wait(lambda: not s.shown(), 2, .005); closing.append(round((time.perf_counter() - t0) * 1000))
        check(f'{n}: out of both, it closes after the grace', all(270 <= t <= 480 for t in closing), ms=closing)

    def click_checks(s, at):
        n = s.name
        s.rest_away(); s.open_at_hover(at); click(); time.sleep(.3); stays = bool(s.shown()); move(*s.away()); time.sleep(1.0)
        check(f'{n}: a click right after the hover keeps it open, the pointer away too', stays and s.shown(), after_click=stays, away=bool(s.shown()))
        move(*at); time.sleep(.2); click(); time.sleep(.2); closed = not s.shown(); time.sleep(1.0)
        check(f'{n}: the next click closes it, and it does not come back under the still pointer', closed and not s.shown(), closed=closed)
        s.rest_away(); s.open_at_hover(at); key(VK_CONTROL, True); key(ord('J')); key(VK_CONTROL, False); time.sleep(.3); move(*s.away()); time.sleep(.8); kept = bool(s.shown())
        key(VK_ESCAPE); time.sleep(.4)
        check(f'{n}: Ctrl+J keeps it as well, Échap closes it', kept and not s.shown(), kept=kept)
        s.front()

    def escape_checks(s, at):
        n = s.name; escapes = lambda: dn.ev(s.page, 'escapes'); value = lambda: dn.ev(s.page, "document.getElementById('t').value")
        dn.ev(s.page, "escapes=0;document.getElementById('t').focus();document.getElementById('t').value=''")
        s.rest_away(); s.open_at_hover(at)
        for _ in range(6):   # held down: Windows repeats the key
            key(VK_ESCAPE, True); time.sleep(.03)
        key(VK_ESCAPE, False); time.sleep(.3); closed, seen = not s.shown(), escapes(); time.sleep(1.0); back = bool(s.shown())
        key(ord('C')); time.sleep(.2)
        check(f'{n}: Échap closes the popover open at hover and nothing else, the typing stays in the page', closed and seen == 0 and not back and value() == 'c' and u32.GetForegroundWindow() == s.h,
              closed=closed, page_saw=seen, came_back=back, typed=value())
        key(VK_ESCAPE); time.sleep(.3); check(f'{n}: closed, Échap is the page\'s again', escapes() == 1, page_saw=escapes())
        s.rest_away(); key(VK_CONTROL, True); key(ord('L')); key(VK_CONTROL, False); time.sleep(.4); field = lambda: u32.IsWindowVisible(u32.FindWindowExW(W.HWND(s.h), None, 'Edit', None) or 0)
        opened = field(); s.open_at_hover(at); shown = bool(s.shown()); key(VK_ESCAPE); time.sleep(.3); one = (not s.shown(), bool(field())); key(VK_ESCAPE); time.sleep(.4)
        check(f'{n}: from the address field: the first Échap closes the popover, the field stays; the second leaves it as before', opened and shown and one == (True, True) and not field(),
              field=bool(opened), popover=shown, after_one=one, after_two=bool(field()))
        s.front()

    def never_checks(s, at):
        n = s.name

        def none(what, prepare, undo):
            s.rest_away(); mark = len(s.b.log()); prepare(); time.sleep(.3); glide(at, 200); time.sleep(.8)
            opened = 'opened at hover' in s.b.log()[mark:]; undo(); time.sleep(.5); check(f'{n}: {what}: nothing opens at hover', not opened); s.front()
        none('a mouse button held', lambda: button(True), lambda: (move(*s.away()), button(False)))
        seen = {}
        none('a menu open', lambda: (click(right=True), time.sleep(.6), seen.update(menu=bool(s.shown('LisiereContextMenu')))), lambda: key(VK_ESCAPE))
        check(f'{n}: the menu of the check above was really open', seen.get('menu'))

        def drawer():
            uia = out / 'uia.ps1'; uia.write_text(hd.UIA, encoding='utf-8'); s.open_at_hover(at); seen['invoke'] = s.b.uia(uia, 'DownloadsViewAll')
            seen['drawer'] = bool(dn.wait(lambda: s.shown('LisiereDownloadsDrawer'), 3)); move(*s.away()); time.sleep(.6); seen['mark'] = len(s.b.log())
        s.rest_away(); drawer(); glide(at, 200); time.sleep(.8)
        check(f'{n}: « Voir tout » open: nothing opens at hover', seen['drawer'] and 'opened at hover' not in s.b.log()[seen['mark']:] and not s.shown(), invoke=seen['invoke'], drawer=seen['drawer'])
        key(VK_ESCAPE); time.sleep(.8); s.front()

    def rows_and_drag(s, at, explorer, folder):
        n = s.name; b = s.b
        s.rest_away(); s.download('running.bin', end=False); time.sleep(1.5); s.rest_away()
        s.open_at_hover(at); time.sleep(.5); seen, expected, ok = s.place()
        check(f'{n}: the popover where the layout puts it, four rows and « Voir tout », at the scale of its window', ok, seen=seen, expected=expected, scale=s.s)
        s.shoot('rest'); glide(s.row(0), 200); time.sleep(.5); s.shoot('hover')
        uia = out / 'uia.ps1'; uia.write_text(hd.UIA, encoding='utf-8'); has = lambda what: s.uia(uia, s.shown(), what, True) == 'found'
        s.rest_away(); s.open_at_hover(at); time.sleep(.3); move(*s.action(0, 0)); click(); quick = has('DownloadPause'); click(); time.sleep(.5); second = has('DownloadResume')
        if second:
            click(); time.sleep(.5)
        check(f'{n}: a click as fast as the pointer on the hidden « Pause » only shows it; the next one pauses, then resumes', quick and second and has('DownloadPause'), after_first=quick, after_second=second)
        s.front(); s.rest_away(); s.open_at_hover(at); time.sleep(.3)
        mark = len(b.log()); at_row = s.row(0); button(True); glide((at_row[0] + 80, at_row[1] + 4), 200); time.sleep(.3); button(False); time.sleep(.2)
        check(f'{n}: a row in progress is not dragged', 'DOWNLOAD drag ' not in b.log()[mark:])
        progress = lambda: next((p.stat().st_size for p in s.downloads.iterdir() if p.name.startswith(('running', 'Unconfirmed')) or p.suffix == '.crdownload'), 0)

        def drag(name, target, shift=False, escape=False):
            """The row of `name` to `target` (screen). The rows: running.bin, then the finished files, the last one first."""
            s.front(); s.rest_away(); s.open_at_hover(at); index = 1 + list(reversed(FINISHED)).index(name); glide(s.row(index), 150); time.sleep(.25)
            mark, size, others = len(b.log()), progress(), {h for h, _ in strangers(b.pid)}; start = pointer(); button(True); time.sleep(.05); glide((start[0] + 12, start[1] + 6), 80); time.sleep(.4)
            if shift:
                key(VK_SHIFT, True)
            glide(target, 500); time.sleep(.6); during = bool(s.shown()); grew = progress() - size
            if tag := {'drag-explorer.txt': 'explorer', 'drag-page.txt': 'page'}.get(name) if not escape else None:
                g = fastgrab.Grabber((0, 0, u32.GetSystemMetrics(0), u32.GetSystemMetrics(1))); g.image(g.grab()).save(out / f'{n}-drag-{tag}.png'); g.close()
            if escape:
                key(VK_ESCAPE); time.sleep(.3)
            button(False); time.sleep(.2)
            if shift:
                key(VK_SHIFT, False)
            line = dn.wait(lambda: next((l for l in b.log()[mark:].splitlines() if 'DOWNLOAD drag ' in l or 'DOWNLOAD not dragged' in l), ''), 5)
            closes = bool(dn.wait(lambda: not s.shown(), 2)); time.sleep(1.2)
            return {'line': line, 'popover_during': during, 'closes_after': closes, 'running_grew': grew, 'opened_a_file': [t for h, t in strangers(b.pid) if h not in others]}
        whole = lambda p: p.is_file() and p.read_bytes() == body_of(p.name)
        for name, shift in (('drag-explorer.txt', False), ('drag-shift.txt', True)):
            r = drag(name, files(explorer), shift=shift); copy = folder / name; dn.wait(lambda: whole(copy), 2 if shift else 6); kept = s.downloads / name
            safe = whole(kept) and zone(kept) and r['popover_during'] and r['closes_after'] and r['running_grew'] > 0 and not r['opened_a_file']
            seen = dict(copy=whole(copy), original=whole(kept), original_zone=zone(kept)[:60], copy_zone=zone(copy)[:60], **r)
            if shift:   # Maj asks Explorer for a move; only a copy is offered, so Windows takes nothing: the file is never moved away
                check(f'{n}: dragged to an Explorer folder, Maj held: never moved, the original stays with its zone mark', safe and not copy.exists() and 'dropped, not taken' in r['line'], **seen)
            else:
                check(f'{n}: dragged to an Explorer folder: copied, the original stays with its zone mark', safe and whole(copy) and 'dropped, effect=1' in r['line'], **seen)
        dn.ev(s.page, 'dropped.length=0'); r = drag('drag-page.txt', s.away()); got = dn.wait(lambda: dn.ev(s.page, 'JSON.stringify(dropped)') not in ('[]', None) and dn.ev(s.page, 'JSON.stringify(dropped)'), 5)
        got = json.loads(got) if got else []; kept = s.downloads / 'drag-page.txt'
        check(f'{n}: dragged to a web page: the page receives the file, the original stays', len(got) == 1 and got[0]['name'] == 'drag-page.txt' and got[0]['text'].encode() == body_of('drag-page.txt')
              and whole(kept) and not r['opened_a_file'], got=[{k: v for k, v in g.items() if k != 'text'} for g in got], original=whole(kept), **r)
        copies = sorted(p.name for p in folder.iterdir()); r = drag('drag-page.txt', files(explorer), escape=True)
        check(f'{n}: Échap gives the gesture up: nothing copied, nothing opened', 'cancelled' in r['line'] and sorted(p.name for p in folder.iterdir()) == copies and not r['opened_a_file'], copies=copies, **r)
        dn.ev(s.page, "document.getElementById('t').focus();document.getElementById('t').value=''"); s.front(); key(ord('B')); time.sleep(.2)
        check(f'{n}: after the gestures the keyboard types in the page again', u32.GetForegroundWindow() == s.h, typed=dn.ev(s.page, "document.getElementById('t').value"))
        (s.downloads / 'drag-page.txt').unlink(); mark = len(b.log())   # deleted behind the browser's back
        s.rest_away(); s.open_at_hover(at); glide(s.row(1), 150); time.sleep(.2); start = pointer(); button(True); glide((start[0] + 60, start[1] + 6), 200); time.sleep(.5); button(False); time.sleep(.3)
        check(f'{n}: a file deleted meanwhile is not dragged', 'DOWNLOAD drag ' not in b.log()[mark:])
        SLOW.set(); dn.wait(lambda: 'DOWNLOAD state=2 running.bin' in b.log(), 20)
        check(f'{n}: the running download ended normally', (s.downloads / 'running.bin').is_file() and (s.downloads / 'running.bin').stat().st_size == 8 << 20)

    def own_checks(s, at, explorer):
        """A file let go on the popover it comes from (its owner, the browser, opens the files dropped on it)."""
        n, b = s.name, s.b; pages = lambda: sum(t.get('type') == 'page' for t in b.targets()); seen = []; cursors = set()
        s.front(); s.rest_away(); count = pages(); u32.GetClientRect(s.h, ctypes.byref(c := W.RECT())); wide = c.right

        def one(kept, dist, escape):
            s.front(); s.rest_away(); s.open_at_hover(at)
            if kept:
                click(); time.sleep(.3)
            glide(s.row(0), 150); time.sleep(.3); mark, others = len(b.log()), {h for h, _ in strangers(b.pid)}
            a = pointer(); button(True); time.sleep(.05); glide((a[0] + dist, a[1] + min(dist // 3, 14)), 80 if dist < 20 else 250); time.sleep(.45); cursors.add(cursor())
            if escape:
                key(VK_ESCAPE); time.sleep(.05)
            button(False); time.sleep(1.2); stays = bool(s.shown()); log = b.log()[mark:]
            line = next((l for l in log.splitlines() if 'DOWNLOAD drag ' in l), ''); front = u32.GetForegroundWindow(); t0 = time.perf_counter(); move(*s.away()); gone = dn.wait(lambda: not s.shown(), 1.2, .005); ms = round((time.perf_counter() - t0) * 1000)
            if kept:   # by a click: it stays with the pointer away, the icon closes it
                move(*at); time.sleep(.2); click(); dn.wait(lambda: not s.shown(), 2)
            ok = (stays and ('cancelled' if escape else 'dropped, not taken') in line and 'OPEN dropped files' not in log and pages() == count and not {h for h, _ in strangers(b.pid)} - others
                  and (not gone if kept else bool(gone) and 270 <= ms <= 480 and front == s.h))
            seen.append((('click ' if kept else 'hover ') + f'{dist}px' + (' Échap' if escape else ''), 'ok' if ok else [stays, line[-60:], bool(gone), ms, front == s.h, pages() - count, 'OPEN dropped files' in log]))
            return ok
        good = [one(kept, dist, escape) for kept in (False, True) for dist, escape in ((5, False), (10, False), (60, False), (60, True))] + [one(False, 60, e) for e in (False, True, False, True)]
        check(f'{n}: a file let go on the popover, or given up there: nothing opens, it stays, then closes by its own rules', all(good), window=wide, seen=seen)
        s.front(); s.rest_away(); s.open_at_hover(at); glide(s.row(0), 150); time.sleep(.3); a = pointer(); button(True); time.sleep(.05); glide((a[0] + 40, a[1] + 8), 150); time.sleep(.4); no = cursor()
        glide(s.away(), 300); time.sleep(.5); yes = cursor(); glide((a[0] + 40, a[1] + 8), 300); time.sleep(.5); again = cursor(); key(VK_ESCAPE); button(False); time.sleep(.3)
        check(f'{n}: over the popover the pointer says « not allowed », another one over the page', no and no == again and no != yes and no in cursors and len(cursors) == 1, popover=no, page=yes, all=sorted(cursors, key=str))
        if explorer:   # the other application comes to the front as it takes the file: nobody takes it back from it
            s.front(); s.rest_away(); s.open_at_hover(at); glide(s.row(0), 150); time.sleep(.3); a = pointer(); button(True); time.sleep(.05); glide((a[0] + 14, a[1] + 6), 80); time.sleep(.4); glide(files(explorer), 500); time.sleep(.5)
            u32.SwitchToThisWindow(W.HWND(explorer), True); time.sleep(.3); its = u32.GetForegroundWindow() == explorer; button(False); time.sleep(1.5); after = u32.GetForegroundWindow()
            check(f'{n}: dropped on another application in front: the front stays its own, the popover closes', its and after == explorer and not s.shown(), in_front=its, kept=after == explorer, shown=bool(s.shown()))

    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Fixture); base = f'http://127.0.0.1:{srv.server_port}'
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    explorer = None; s = None
    try:
        folder = out / f'drop-{os.getpid()}'; folder.mkdir()
        if not only or only & {'top', 'side', 'compact', 'own'}:
            subprocess.Popen(['explorer.exe', str(folder)])   # hands over to the session's own Explorer
            explorer = dn.wait(lambda: next((h for h, t in explorer_windows().items() if folder.name in t), None), 20)
            if not explorer:
                raise RuntimeError('the Explorer window of the test folder did not open')
            w = u32.GetSystemMetrics(0); u32.SetWindowPos(explorer, None, w - 390, 200, 380, 560, 0x4); time.sleep(.5)
            l, _, right, _ = rect(explorer); u32.SetWindowPos(explorer, None, w - (right - l), 200, 0, 0, 0x5)   # its least width grows with the scale
        for name, layout, focus, extra in (('top', 'top', False, ''), ('side', 'side', False, ''), ('compact', 'compact', False, 'reduce-motion=1\n'), ('focus', 'side', True, '')):
            if only and name not in only:
                continue
            SLOW.clear(); s = Session(src, out, name, base, layout, focus, extra, beside=bool(explorer))
            try:
                if focus:   # the column is hidden: the pointer at the window's left edge brings it, then the icon is as in the normal column
                    for f in FINISHED:
                        s.download(f)
                    s.front(); s.rest_away(); click(); dn.wait(lambda: not s.shown(), 2); time.sleep(1.0)   # the one the last download opened by itself: never closed by the pointer
                    mark = len(s.b.log()); l, t, _, bottom = rect(s.h); time.sleep(.5); glide((l + 3, (t + bottom) // 2), 300); time.sleep(.8)
                    at = s.icon(); glide(at, 300); opened = dn.wait(s.shown, 1.5, .01) and dn.wait(lambda: 'DOWNLOADS opened at hover' in s.b.log()[mark:], 1); time.sleep(.5)   # said once it shows
                    if opened:
                        s.shoot('rest'); glide(s.row(1), 250); time.sleep(.8)
                    check('focus: from the column at the edge, the icon opens the popover, which stays under the pointer', opened and s.shown(), opened=bool(opened))
                    move(*s.away()); gone = dn.wait(lambda: not s.shown(), 2)
                    check('focus: the pointer out, it closes', bool(gone)); continue
                for f in FINISHED:
                    s.download(f)
                time.sleep(1.0); s.front(); at = s.find_icon()
                if not check(f'{name}: the Downloads icon found, resting on it opens the popover', at, computed=s.icon(), found=at):
                    continue
                hover_checks(s, at); click_checks(s, at); escape_checks(s, at); never_checks(s, at); rows_and_drag(s, at, explorer, folder)
                for p in folder.iterdir():
                    p.unlink()
            finally:
                for vk in (VK_SHIFT, VK_CONTROL):
                    key(vk, False)
                button(False); s.b.close()
        for layout in ('top', 'side', 'compact'):
            if only and 'own' not in only:
                continue
            s = Session(src, out, f'own-{layout}', base, layout, beside=bool(explorer))
            try:
                for f in FINISHED:
                    s.download(f)
                time.sleep(1.0); s.front(); at = s.find_icon()
                if check(f'own-{layout}: the Downloads icon found', at):
                    own_checks(s, at, explorer)
                for p in folder.iterdir():
                    p.unlink()
            finally:
                button(False); s.b.close()
        for name, layout, by_click in (('refused', 'top', False), ('refused-side', 'side', True)):   # the second: the popover, kept by a click, over the page's corner where the toast is
            if only and 'refused' not in only:
                continue
            s = Session(src, out, name, base, layout, extra_env={'BROWSER_TEST_DRAG': 'refuse'}); folders = set(explorer_windows())
            try:
                for f in FINISHED:
                    s.download(f)
                time.sleep(1.0); s.front(); at = s.find_icon()
                if not check(f'{name}: the Downloads icon found', at):
                    continue
                s.rest_away(); s.open_at_hover(at)
                if by_click:
                    click(); time.sleep(.3)
                glide(s.row(0), 150); time.sleep(.3); start = pointer()
                button(True); glide((start[0] + 60, start[1] + 10), 200); time.sleep(.4); button(False); toast = dn.wait(lambda: s.shown('LisiereContextToast'), 3)
                if not by_click:
                    move(*s.away())
                time.sleep(1.0); popover = s.shown(); clear = True; places = {}
                if toast:
                    l, t, r, bottom = rect(toast); wl, wt, wr, wb = rect(s.h); places = {'toast': (l, t, r, bottom), 'popover': rect(popover) if popover else None}
                    for tag, box in (('toast', (l - 20, t - 20, r + 20, bottom + 20)), ('window', (max(0, wl), max(0, wt), wr, wb))):
                        g = fastgrab.Grabber(box); g.image(g.grab()).save(out / f'{name}-{tag}.png'); g.close()
                    if popover:   # src/context-toast.h: the text and, under it, the button start 39 DIP in (border, padding, icon, gap)
                        px, py, pr, pb = rect(popover); clear = pr <= l + round(39 * s.s) or px >= r or pb <= t or py >= bottom
                if by_click:
                    check(f'{name}: the popover kept by a click hides neither the toast text nor its button', bool(toast) and bool(popover) and clear, **places)
                uia = out / 'uia.ps1'; uia.write_text(hd.UIA, encoding='utf-8'); r = s.uia(uia, toast, 'DownloadDragRefusedToastAction') if toast else 'no toast'
                named = lambda: {h for h, t in explorer_windows().items() if h not in folders and 'downloads' in t}   # « File Explorer » first, then the folder's name
                dn.wait(named, 20); opened = set(explorer_windows()) - folders; titles = [explorer_windows().get(h) for h in opened]
                check(f'{name}: the toast says it, its button opens the folder of the file', bool(toast) and 'DOWNLOAD drag failed' in s.b.log() and r.startswith('invoked') and any('downloads' in (x or '') for x in titles), invoke=r, folders=titles)
            finally:
                button(False)
                for h in set(explorer_windows()) - folders:
                    if 'downloads' in explorer_windows().get(h, ''):
                        u32.PostMessageW(h, 0x10, 0, 0)
                s.b.close()
        if not only or 'held' in only:
            hd.FILES['held.exe'] = (hd.fresh_exe(out, 'held'), 'held.exe')
            s = Session(src, out, 'held', base, 'top')
            try:
                mark = len(s.b.log()); dn.ev(s.page, f"location.href='{base}/held.exe'")
                held = dn.wait(lambda: 'DOWNLOAD held by the engine' in s.b.log()[mark:], 60); shown = dn.wait(s.shown, 3); time.sleep(.5)
                if shown:
                    s.shoot('waiting')
                glide(s.icon(), 200); time.sleep(.6); glide(s.away(), 200); time.sleep(1.5)
                check('held: a popover opened by itself stays while the pointer passes over the icon and leaves', bool(held) and shown and s.shown(), held=bool(held), shown=bool(shown))
            finally:
                s.b.close()
    except Exception as e:   # noqa: BLE001 - reported as a failure
        check('harness', False, error=repr(e))
    finally:
        SLOW.set()
        if explorer:
            u32.PostMessageW(explorer, 0x10, 0, 0)
        move(*before); srv.shutdown()
    (out / 'result.json').write_text(json.dumps(res, ensure_ascii=False, indent=1, default=str), encoding='utf-8')
    print('FAILED: ' + ', '.join(res['failures']) if res['failures'] else 'Downloads at hover and dragged files: all checks passed', flush=True)
    hygiene.tidy(out, failed=bool(res['failures']), keep=('*.png',))
    return 1 if res['failures'] else 0


if __name__ == '__main__':
    sys.exit(main())
