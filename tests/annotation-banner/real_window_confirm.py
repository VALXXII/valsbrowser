"""Real-window frame captures of the annotation banner's transitions (jump audit, zone banner and mode transitions).

    python -X utf8 -I tests/annotation-banner/real_window_confirm.py <build-dir> <label> [--cases entry,exit,fullscreen,tabswitch,focus]

ONLY on the test server (« Serveur OVH - PC Windows »), the screen lock held: it opens a visible window and sends keys to
it. Never on the owner's PC.

A copy of <build-dir> under build/rw-<label>/app (its own profile there), two local file pages (white / light grey), no
agent at all (BROWSER_ANNOTATIONS_TEST=1 + tests/agent-guard secure_env(agent=False): every agent refused), the home sealed.
Each case drives the browser by its own commands (WM_APP+1 = the shortcut message) and captures the composed screen as
fast as it can (BitBlt of the desktop) — the server has no GPU: positions, sizes, order of frames and stale states, not
smoothness. Per frame it measures, in the column at 2/3 of the window's width: the page's top (first light row under the
chrome) and the band's rows (bluish rows above it). Writes build/rw-<label>/report.txt and a few PNGs.

Cases
  entry       the mode on: does the page snap (one frame from rest to +32) or move over several frames with the band?
  exit        the mode off: same, the other way; is the band ever over the page?
  fullscreen  item 6: the mode on, then F11: is any band row left over the fullscreen page?
  tabswitch   item 13: the mode on in tab 1, Ctrl+Tab: is the new tab first shown 32 px low, then moved up?
  focus       item 15: the mode on (wave running), Mode Focus on: does the band's picture stay frozen during the motion?
"""
from __future__ import annotations
import argparse, ctypes, ctypes.wintypes as W, os, pathlib, shutil, struct, subprocess, sys, time, zlib

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tests' / 'agent-guard'))
import agent_guard as G   # noqa: E402

ap = argparse.ArgumentParser()
ap.add_argument('app'); ap.add_argument('label')
ap.add_argument('--cases', default='entry,exit,fullscreen,tabswitch,focus')
ap.add_argument('--reduced', action='store_true', help="Windows' « animations in windows » switched OFF for this run (reduced motion), put back in a finally block")
args = ap.parse_args()
SRC = pathlib.Path(args.app).resolve()
BASE = ROOT / 'build' / f'rw-{args.label}'
APP, WORK, SITE = BASE / 'app', BASE / 'work', BASE / 'site'
u32 = ctypes.WinDLL('user32', use_last_error=True); gdi = ctypes.WinDLL('gdi32'); k32 = ctypes.WinDLL('kernel32', use_last_error=True)
u32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
SHORTCUT = 0x8000 + 1
ANNOTATE, FULLSCREEN, FOCUS = 3060, 3052, 3070
out_lines: list[str] = []
T0 = time.perf_counter()
def say(s): line = f'{time.perf_counter() - T0:8.3f}  {s}'; out_lines.append(line); print(line, flush=True)

# ------------------------------------------------------------------ setup
def setup():
    shutil.rmtree(BASE, ignore_errors=True)
    shutil.copytree(SRC, APP); WORK.mkdir(parents=True); SITE.mkdir(parents=True)
    for n, bg in (('one', '#FFFFFF'), ('two', '#F2F2F2')):
        (SITE / f'{n}.html').write_text(f'<!doctype html><title>{n}</title><body style="margin:0;background:{bg};font:16px sans-serif">'
                                        f'<div style="padding:40px">Page {n}</div></body>', encoding='utf-8')
    urls = [(SITE / 'one.html').as_uri(), (SITE / 'two.html').as_uri()]
    (APP / 'session').write_text('browser-session-2\n0\n2\n' + ''.join(f'"{u}"\n' for u in urls) + '0\n', encoding='utf-8', newline='\n')
    (APP / 'settings').write_text('browser-settings 1\nannotation-onboarded=1\nfocus-mode=0\n', encoding='utf-8', newline='\n')
    cfg = APP / 'annotations-chat'; cfg.mkdir(parents=True, exist_ok=True)   # Mode Commentaire: the chat panel does not open with the mode
    (cfg / 'projects.json').write_text('{"v": 1, "layout": "comment", "sites": {}}', encoding='utf-8')
    for p in ('prototype.log', 'sessions'):
        q = APP / p
        shutil.rmtree(q, ignore_errors=True) if q.is_dir() else (q.unlink() if q.exists() else None)

class PI(ctypes.Structure): _fields_ = [('hProcess', W.HANDLE), ('hThread', W.HANDLE), ('dwProcessId', W.DWORD), ('dwThreadId', W.DWORD)]
class SI(ctypes.Structure):
    _fields_ = [('cb', W.DWORD), ('lpReserved', W.LPWSTR), ('lpDesktop', W.LPWSTR), ('lpTitle', W.LPWSTR), ('dwX', W.DWORD), ('dwY', W.DWORD),
                ('dwXSize', W.DWORD), ('dwYSize', W.DWORD), ('dwXCountChars', W.DWORD), ('dwYCountChars', W.DWORD), ('dwFillAttribute', W.DWORD),
                ('dwFlags', W.DWORD), ('wShowWindow', W.WORD), ('cbReserved2', W.WORD), ('lpReserved2', ctypes.c_void_p),
                ('hStdInput', W.HANDLE), ('hStdOutput', W.HANDLE), ('hStdError', W.HANDLE)]
proc = None
def launch():
    global proc
    env = dict(os.environ)
    for k in list(env):
        if k.upper().startswith(('BROWSER_CHAT_', 'BROWSER_ANNOTATIONS_', 'WEBVIEW2_')): env.pop(k)
    env['BROWSER_ANNOTATIONS_TEST'] = '1'; env['BROWSER_ANNOTATIONS_CONNECT_ROOT'] = str(WORK / 'agents')
    home = WORK / 'home'
    for sub in ('AppData/Roaming', 'AppData/Local'): (home / sub).mkdir(parents=True, exist_ok=True)
    env['USERPROFILE'] = str(home); env['APPDATA'] = str(home / 'AppData' / 'Roaming'); env['LOCALAPPDATA'] = str(home / 'AppData' / 'Local')
    env['PATH'] = r'C:\Windows\System32;C:\Windows;C:\Windows\System32\WindowsPowerShell\v1.0'
    env = G.secure_env(env, work=WORK, exe=APP / 'browser.exe', agent=False)
    block = ''.join(f'{k}={v}\0' for k, v in env.items()) + '\0'
    si = SI(); si.cb = ctypes.sizeof(si); si.dwFlags = 1; si.wShowWindow = 3   # maximized
    pi = PI()
    assert k32.CreateProcessW(str(APP / 'browser.exe'), None, None, None, False, 0x00000400, ctypes.create_unicode_buffer(block), str(APP), ctypes.byref(si), ctypes.byref(pi)), ctypes.get_last_error()
    proc = pi; say(f'browser started (pid {pi.dwProcessId})')
    G.watch(pi.dwProcessId, env, log=APP / 'prototype.log', work=WORK, expect_agent=False)

def main_hwnd():
    found = []
    @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def cb(h, _):
        c = ctypes.create_unicode_buffer(64); u32.GetClassNameW(h, c, 64); p = W.DWORD(); u32.GetWindowThreadProcessId(h, ctypes.byref(p))
        if c.value == 'LisiereBrowser' and p.value == proc.dwProcessId and u32.IsWindowVisible(h): found.append(h)
        return True
    u32.EnumWindows(cb, 0); return found[0] if found else None

_code = W.DWORD(0)
def quit_browser():
    if not proc: return
    h = main_hwnd()
    if h: u32.PostMessageW(h, 0x10, 0, 0)
    if k32.WaitForSingleObject(proc.hProcess, 20000) != 0:
        subprocess.run(['taskkill', '/T', '/F', '/PID', str(proc.dwProcessId)], capture_output=True); say('browser killed (did not close in 20 s)')
    else: say('browser closed')

def command(cmd): u32.PostMessageW(main_hwnd(), SHORTCUT, cmd, 0)
def keys(*vks):   # pressed in order, released in reverse (the window is in front: the lock is ours)
    for v in vks: u32.keybd_event(v, 0, 0, 0)
    for v in reversed(vks): u32.keybd_event(v, 0, 2, 0)

# ------------------------------------------------------------------ capture
class RECT(ctypes.Structure): _fields_ = [('l', W.LONG), ('t', W.LONG), ('r', W.LONG), ('b', W.LONG)]
class BIH(ctypes.Structure):
    _fields_ = [('biSize', W.DWORD), ('biWidth', W.LONG), ('biHeight', W.LONG), ('biPlanes', W.WORD), ('biBitCount', W.WORD), ('biCompression', W.DWORD),
                ('biSizeImage', W.DWORD), ('biXPelsPerMeter', W.LONG), ('biYPelsPerMeter', W.LONG), ('biClrUsed', W.DWORD), ('biClrImportant', W.DWORD)]
gdi.CreateDIBSection.restype = W.HBITMAP; gdi.CreateDIBSection.argtypes = [W.HDC, ctypes.c_void_p, W.UINT, ctypes.POINTER(ctypes.c_void_p), W.HANDLE, W.DWORD]
# 64-bit handles: every GDI / user call that returns or takes one is typed (an untyped return truncates it to an int)
u32.GetDC.restype = W.HDC; u32.GetDC.argtypes = [W.HWND]
gdi.CreateCompatibleDC.restype = W.HDC; gdi.CreateCompatibleDC.argtypes = [W.HDC]
gdi.SelectObject.restype = W.HGDIOBJ; gdi.SelectObject.argtypes = [W.HDC, W.HGDIOBJ]
gdi.BitBlt.argtypes = [W.HDC, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, W.HDC, ctypes.c_int, ctypes.c_int, W.DWORD]
u32.GetClientRect.argtypes = [W.HWND, ctypes.c_void_p]; u32.ClientToScreen.argtypes = [W.HWND, ctypes.c_void_p]
u32.PostMessageW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM]; u32.SetForegroundWindow.argtypes = [W.HWND]; u32.GetDpiForWindow.argtypes = [W.HWND]
k32.WaitForSingleObject.argtypes = [W.HANDLE, W.DWORD]
class Grabber:
    def __init__(self):
        r = RECT(); u32.GetClientRect(main_hwnd(), ctypes.byref(r)); pt = W.POINT(0, 0); u32.ClientToScreen(main_hwnd(), ctypes.byref(pt))
        self.x, self.y, self.w, self.h = pt.x, pt.y, r.r, r.b
        self.screen = u32.GetDC(None); self.mem = gdi.CreateCompatibleDC(self.screen)
        bi = BIH(); bi.biSize = ctypes.sizeof(BIH); bi.biWidth = self.w; bi.biHeight = -self.h; bi.biPlanes = 1; bi.biBitCount = 32
        self.bits = ctypes.c_void_p(); self.dib = gdi.CreateDIBSection(self.mem, ctypes.byref(bi), 0, ctypes.byref(self.bits), None, 0); gdi.SelectObject(self.mem, self.dib)
    def grab(self) -> bytes:
        gdi.BitBlt(self.mem, 0, 0, self.w, self.h, self.screen, self.x, self.y, 0x00CC0020 | 0x40000000)
        gdi.GdiFlush(); return ctypes.string_at(self.bits, self.w * self.h * 4)
    def px(self, buf, x, y):
        i = (y * self.w + x) * 4; return buf[i + 2], buf[i + 1], buf[i]
    def column(self, buf, x, spread=4):
        """(page top, band rows) in client px: the page = the first light row (l > 200) under 20 px, the band = the bluish
        rows (b > r + 25) above the page's top. spread: a row is light when any pixel within `spread` columns of x is: the
        entry veil's dither dots darken single pixels of the page's first rows (162 / 186 / 227 pixel by pixel), which made
        one column read the page's top 1-2 rows low while it had not moved (spread=0: the former one-column reading)."""
        page = None
        for y in range(20, self.h):
            if max(sum(self.px(buf, xx, y)) / 3 for xx in range(max(0, x - spread), min(self.w, x + spread + 1))) > 200: page = y; break
        band = [y for y in range(0, page if page else self.h) if (lambda p: p[2] > p[0] + 25)(self.px(buf, x, y))]
        return page, (min(band), max(band)) if band else None
    def save(self, buf, name):
        raw = b''.join(b'\x00' + bytes(sum(([buf[(y * self.w + x) * 4 + 2], buf[(y * self.w + x) * 4 + 1], buf[(y * self.w + x) * 4]] for x in range(0, self.w, 2)), []))
                       for y in range(0, self.h, 2))
        def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
        png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', (self.w + 1) // 2, (self.h + 1) // 2, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw, 6)) + chunk(b'IEND', b'')
        (BASE / f'{name}.png').write_bytes(png)

def series(g: Grabber, ms: int, act=None):
    frames = []; t0 = time.perf_counter()
    if act: act()
    while (time.perf_counter() - t0) * 1000 < ms: frames.append(((time.perf_counter() - t0) * 1000, g.grab()))
    return frames

def report(name, g, frames, x):
    rows = []
    for t, buf in frames:
        page, band = g.column(buf, x); rows.append((t, page, band))
    distinct = []
    for t, page, band in rows:
        if not distinct or (page, band) != distinct[-1][1:]: distinct.append((t, page, band))
    say(f'{name}: {len(frames)} captures, {len(distinct)} distinct states (page top, band rows) at x={x}:')
    for t, page, band in distinct:
        one = next(g.column(buf, x, 0)[0] for tt, buf in frames if tt == t)
        say(f'    {t:7.1f} ms  page top {page}  band {band}' + (f'  (one column: page top {one})' if one != page else ''))
    gaps = [(t, page, band) for t, page, band in rows if page and band and page - band[1] > 2]   # canvas between the band and the page
    say(f'{name}: captures with a gap between the band and the page: {len(gaps)}' + (f' (first at {gaps[0][0]:.1f} ms: band bottom {gaps[0][2][1]}, page top {gaps[0][1]})' if gaps else ''))
    return rows, distinct

# ------------------------------------------------------------------ cases
def case_entry_exit(g, x):
    before = g.grab(); g.save(before, 'entry-0-before')
    frames = series(g, 700, lambda: command(ANNOTATE))
    rows, d = report('entry', g, frames, x); g.save(frames[-1][1], 'entry-9-after')
    tops = [p for _, p, _ in d if p]
    if len(tops) >= 2:
        steps = [b - a for a, b in zip(tops, tops[1:])]
        say(f'entry: page top {tops[0]} -> {tops[-1]} in {len(tops) - 1} steps, largest step {max(steps, key=abs)} px')
    rest = rows[0][1] if rows and rows[0][1] else None
    bare = [(t, p) for t, p, b in rows if p and rest and p > rest and not b]
    say(f'entry: captures with the page down and no band: {len(bare)}' + (f' (first at {bare[0][0]:.1f} ms, page top {bare[0][1]})' if bare else ''))
    time.sleep(1.0)
    frames = series(g, 700, lambda: command(ANNOTATE))
    rows, d = report('exit', g, frames, x); g.save(frames[-1][1], 'exit-9-after')
    over = [(t, p, b) for t, p, b in rows if b and p and b[1] >= p]
    tops = [p for _, p, _ in d if p]
    if len(tops) >= 2:
        steps = [b - a for a, b in zip(tops, tops[1:])]
        say(f'exit: page top {tops[0]} -> {tops[-1]} in {len(tops) - 1} steps, largest step {max(steps, key=abs)} px; band rows at or under the page top in {len(over)} captures')
    for i, (t, buf) in enumerate(frames[:40:4]): g.save(buf, f'exit-{i + 1}')

def band_over_page(g, buf, xs):
    """Rows of the band's colours (bluish) with page-light rows above them in the same column: a band over the page."""
    hits = []
    for x in xs:
        light = False
        for y in range(0, g.h):
            r, gg, b = g.px(buf, x, y)
            if (r + gg + b) / 3 > 200: light = True
            elif light and b > r + 25 and (r + gg + b) / 3 < 150: hits.append((x, y)); break
    return hits

def case_fullscreen(g, x):
    command(ANNOTATE); time.sleep(1.2)
    on = g.grab(); g.save(on, 'fullscreen-0-mode-on'); say(f'fullscreen: mode on, column {g.column(on, x)}')
    command(FULLSCREEN); time.sleep(1.5)
    g2 = Grabber(); full = g2.grab(); g2.save(full, 'fullscreen-1-f11')
    xs = [g2.w // 3, g2.w // 2, 2 * g2.w // 3]
    top = [(xx, g2.column(full, xx)) for xx in xs]
    bluish = [(xx, [y for y in range(0, 120) if (lambda p: p[2] > p[0] + 25)(g2.px(full, xx, y))]) for xx in xs]
    say(f'fullscreen: window {g2.w}x{g2.h}; columns {top}')
    say('fullscreen: band-coloured rows in the top 120 px per column: ' + ', '.join(f'x={xx}: {len(r)} rows {(min(r), max(r)) if r else ""}' for xx, r in bluish))
    say('ITEM 6 ' + ('CONFIRMED: the band is still drawn over the fullscreen page' if any(r for _, r in bluish) else 'NOT REPRODUCED: no band over the fullscreen page'))
    command(FULLSCREEN); time.sleep(1.5); command(ANNOTATE); time.sleep(1.0)

def case_tabswitch(g, x):
    keys(0x11, 0x09); time.sleep(2.0); keys(0x11, 0x09); time.sleep(1.5)   # tab 2 loaded once, back to tab 1
    command(ANNOTATE); time.sleep(1.2)
    on = g.grab(); say(f'tabswitch: mode on in tab 1, column {g.column(on, x)}')
    frames = series(g, 800, lambda: keys(0x11, 0x09))
    rows, d = report('tabswitch', g, frames, x)
    for i, (t, buf) in enumerate(frames[:24:3]): g.save(buf, f'tabswitch-{i}')
    tops = [p for _, p, _ in d if p]
    say(f'tabswitch: page tops in order {tops}')
    keys(0x11, 0x09); time.sleep(1.0)

def case_focus(g, x):
    command(ANNOTATE); time.sleep(1.5)   # the wave has started (220 ms) and grown (400 ms)
    a = g.grab(); time.sleep(0.1); b = g.grab()
    band = g.column(a, x)[1]
    say(f'focus: band rows {band}; the live wave changes between two captures 100 ms apart: {a != b}')
    frames = series(g, 900, lambda: command(FOCUS))
    # the band's picture during the motion: the top 40 rows hashed per capture
    def top_hash(buf): return hash(buf[: g.w * 40 * 4])
    hashes = [(t, top_hash(buf)) for t, buf in frames]
    changes = sum(1 for (_, h1), (_, h2) in zip(hashes, hashes[1:]) if h1 != h2)
    say(f'focus: {len(frames)} captures over the motion, the top 40 rows changed {changes} times')
    for i, (t, buf) in enumerate(frames[:30:3]): g.save(buf, f'focus-{i}')
    time.sleep(1.0); command(FOCUS); time.sleep(1.5); command(ANNOTATE); time.sleep(1.0)

# Windows' « animations in windows » (SPI_GETCLIENTAREAANIMATION): off, Browser takes its reduced-motion path. Read first and
# written in the report (VPS-HOWTO, 15 Dec 2026); --reduced switches it off for this run only.
SPI_GET, SPI_SET = 0x1042, 0x1043
def client_animation() -> bool:
    on = W.BOOL(0); u32.SystemParametersInfoW(SPI_GET, 0, ctypes.byref(on), 0); return bool(on.value)
def set_client_animation(on: bool):
    u32.SystemParametersInfoW(SPI_SET, 0, ctypes.c_void_p(1 if on else 0), 0x2)   # SPIF_SENDCHANGE (not written to the profile)

def main():
    before = client_animation()
    say(f"Windows animations in windows: {'ON' if before else 'OFF'} at the start -> this run: {'REDUCED MOTION (switched off by --reduced)' if args.reduced else ('full motion' if before else 'REDUCED MOTION (the machine has them off)')}")
    if args.reduced and before: set_client_animation(False)
    try: run()
    finally:
        if args.reduced and before: set_client_animation(True)
        say(f"Windows animations in windows at the end: {'ON' if client_animation() else 'OFF'}")
        (BASE / 'report.txt').write_text('\n'.join(out_lines) + '\n', encoding='utf-8')

def run():
    setup(); launch()
    try:
        end = time.time() + 40
        while time.time() < end and not main_hwnd(): time.sleep(0.2)
        h = main_hwnd(); assert h, 'no browser window'
        time.sleep(6.0); u32.SetForegroundWindow(h); time.sleep(0.5)
        g = Grabber(); x = 2 * g.w // 3
        say(f'window client {g.w}x{g.h}, dpi {u32.GetDpiForWindow(h)}')
        for c in args.cases.split(','):
            if k32.WaitForSingleObject(proc.hProcess, 0) == 0: say(f'BROWSER CRASHED or closed before the case {c}: stopped'); break
            u32.SetForegroundWindow(h); time.sleep(0.3)
            {'entry': lambda: case_entry_exit(g, x), 'exit': lambda: None, 'fullscreen': lambda: case_fullscreen(g, x),
             'tabswitch': lambda: case_tabswitch(g, x), 'focus': lambda: case_focus(g, x)}[c]()
            if k32.WaitForSingleObject(proc.hProcess, 0) == 0: say(f'BROWSER CRASHED during the case {c}'); g.save(g.grab(), f'crash-after-{c}'); break
    finally:
        quit_browser()
        problems = G.check_log(APP / 'prototype.log', None, expect_agent=False)
        say(f'agent guard: {"clean" if not problems else problems}')
        log = (APP / 'prototype.log').read_text(encoding='utf-8', errors='replace') if (APP / 'prototype.log').exists() else ''
        say('AGENTS ready line: ' + ('PRESENT (failure)' if any(l.startswith('AGENTS') and ' ready ' in l for l in log.splitlines()) else 'none'))
        if (APP / 'prototype.log').exists(): shutil.copy2(APP / 'prototype.log', BASE / 'browser.log')   # the whole log, always (a crash needs it)
        if proc: say(f'browser exit code {W.DWORD(0).value if not k32.GetExitCodeProcess(proc.hProcess, ctypes.byref(_code)) else _code.value}')
        (BASE / 'annotate.log').write_text('\n'.join(l for l in log.splitlines() if 'ANNOTATE' in l or 'FOCUS' in l or 'FULLSCREEN' in l), encoding='utf-8')
        (BASE / 'report.txt').write_text('\n'.join(out_lines) + '\n', encoding='utf-8')
        shutil.rmtree(APP, ignore_errors=True); shutil.rmtree(WORK, ignore_errors=True)


if __name__ == '__main__':
    main()
