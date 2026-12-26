"""Mode Focus in a window opened BEHIND another one: its hidden column (or bar) must come at the edge as soon as the window
is really in front, however it got there. Real window, real pointer.

    python tests/focus/opened_behind_e2e.py --app <built app dir> --out <dir> [--only page,frame,...] [--size 1044x700] [--screen 1024x768]

A SCREEN test: it moves the real pointer and needs the session's desktop for itself (the server's `screen` queue, never the
owner's computer). One browser per case, started while a small window of this test keeps the front:

  - page, frame:  a click in its page, on its top strip;
  - alttab:       the real Alt+Tab keys;  switch: what the task switcher asks (SwitchToThisWindow);
  - taskbar:      what a click on its taskbar button asks (SetForegroundWindow, from the application in front);
  - restore:      minimised while behind, then restored;
  - second:       a second window of the browser, opened behind too;
  - top:          tabs on top: Mode Focus's bar at the top edge;
  - split:        no Mode Focus, two pages side by side: the frame a page shows at its top (it follows the pointer the same way);
  - normal:       control: the browser takes the front, goes behind, comes back.

In each: behind, the pointer resting on the edge brings nothing and the window's thread does not wake up; in front, the edge
brings the column; behind again, nothing comes and the thread rests again.
--screen: everything the test points at stays in the first 1024x768 pixels of a larger screen, as on GitHub's.
When Windows refuses to give or to keep the front, the case says NOT PLAYED with the reason: it is never red for that.

Isolation: tests/downloads/held_download_e2e.py's (throwaway copy of the app, sealed home, agent guard, one KILL_ON_JOB_CLOSE
job per browser, a page on 127.0.0.1).
"""
from __future__ import annotations
import argparse, ctypes, ctypes.wintypes as W, http.server, importlib.util, json, shutil, struct, subprocess, sys, threading, time
from pathlib import Path

u32 = ctypes.WinDLL('user32', use_last_error=True)
HOLDER = 'FocusTestHolder'
SCREEN = next((tuple(int(x) for x in sys.argv[i + 1].split('x')) for i, a in enumerate(sys.argv[:-1]) if a == '--screen'), None)


def usable():
    """Right and bottom of what the test may use of the screen, the taskbar left out."""
    work = W.RECT(); u32.SystemParametersInfoW(0x30, 0, ctypes.byref(work), 0)
    return (min(work.right, SCREEN[0]), min(work.bottom, SCREEN[1] - 48)) if SCREEN else (work.right, work.bottom)


def holder():
    """The other application: a small window always on top, bottom right. Its commands come on its standard input."""
    k32 = ctypes.WinDLL('kernel32'); k32.GetModuleHandleW.restype = W.HMODULE
    proc_t = ctypes.WINFUNCTYPE(ctypes.c_ssize_t, W.HWND, W.UINT, W.WPARAM, W.LPARAM)
    u32.DefWindowProcW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM]; u32.DefWindowProcW.restype = ctypes.c_ssize_t
    u32.CreateWindowExW.argtypes = [W.DWORD, W.LPCWSTR, W.LPCWSTR, W.DWORD] + [ctypes.c_int] * 4 + [W.HWND, W.HMENU, W.HINSTANCE, ctypes.c_void_p]
    u32.CreateWindowExW.restype = W.HWND

    class WC(ctypes.Structure):
        _fields_ = [('style', W.UINT), ('proc', proc_t), ('a', ctypes.c_int), ('b', ctypes.c_int), ('inst', W.HINSTANCE), ('icon', W.HICON),
                    ('cursor', W.HANDLE), ('brush', W.HBRUSH), ('menu', W.LPCWSTR), ('name', W.LPCWSTR)]
    proc = proc_t(lambda h, m, w, l: u32.DefWindowProcW(h, m, w, l)); inst = k32.GetModuleHandleW(None)
    wc = WC(proc=proc, inst=inst, brush=6, name=HOLDER); u32.RegisterClassW(ctypes.byref(wc))
    right, bottom = usable()
    h = u32.CreateWindowExW(8, HOLDER, 'Focus test: another application', 0x10C80000, right - 270, bottom - 170, 260, 160, None, None, inst, None)

    def commands():
        for line in sys.stdin:
            name, _, target = line.strip().partition(' '); t = W.HWND(int(target or 0))
            if name == 'lock':          # while it is in front, no other application may take the front by itself (a click still does)
                print(u32.LockSetForegroundWindow(1), flush=True)
            elif name == 'unlock':
                print(u32.LockSetForegroundWindow(2), flush=True)
            elif name == 'taskbar':
                u32.LockSetForegroundWindow(2); print(u32.SetForegroundWindow(t), flush=True)
            elif name == 'switch':
                u32.LockSetForegroundWindow(2); u32.SwitchToThisWindow(t, True); print(1, flush=True)
            elif name == 'restore':     # the window's own thread restores itself (ShowWindowAsync), as the taskbar asks it
                u32.LockSetForegroundWindow(2); u32.AllowSetForegroundWindow(0xFFFFFFFF); u32.ShowWindowAsync(t, 9); print(u32.SetForegroundWindow(t), flush=True)
        u32.PostMessageW(W.HWND(h), 0x12, 0, 0)
    threading.Thread(target=commands, daemon=True).start(); print(h, flush=True)
    m = W.MSG()
    while u32.GetMessageW(ctypes.byref(m), None, 0, 0) > 0:
        u32.TranslateMessage(ctypes.byref(m)); u32.DispatchMessageW(ctypes.byref(m))


if '--holder' in sys.argv:
    u32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4)); holder(); sys.exit(0)

ROOT = Path(__file__).resolve().parents[2]


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path); mod = importlib.util.module_from_spec(spec); spec.loader.exec_module(mod); return mod


hv = load('hover_drag_e2e', ROOT / 'tests' / 'downloads' / 'hover_drag_e2e.py')   # its real pointer and keys
hd, dn, hygiene = hv.hd, hv.dn, hv.hygiene
u32.GetForegroundWindow.restype = W.HWND
u32.WindowFromPoint.argtypes = [W.POINT]; u32.WindowFromPoint.restype = W.HWND
u32.GetAncestor.argtypes = [W.HWND, W.UINT]; u32.GetAncestor.restype = W.HWND
u32.SetWindowPos.argtypes = [W.HWND, W.HWND] + [ctypes.c_int] * 4 + [W.UINT]
u32.ShowWindowAsync.argtypes = [W.HWND, ctypes.c_int]
CAME = {'side': 'FOCUS edge zone', 'top': 'FOCUS bar shown'}   # its log
AWAKE = 45   # wake-ups in 1.5 s: the watch of the edge alone makes about 50 (one every 30 ms)


class NotPlayed(Exception):
    pass


class SplitDesk(hd.Desk):
    """The browser started on two pages side by side."""
    def start(self, exe, cmdline, cwd, *a, **k):
        f = Path(cwd) / 'session'; page = f.read_text(encoding='utf-8').splitlines()[3]
        f.write_text(f'browser-session-2\n0\n2\n{page}\n{page}\n1\n0 2 0 1 1 1\n', encoding='utf-8', newline='\n')
        return super().start(exe, cmdline, cwd, *a, **k)


def split_frame(h):
    """The split view's frame on screen in this window."""
    c = None
    while c := u32.FindWindowExW(W.HWND(h), W.HWND(c), 'BrowserSplitFrame', None):
        if u32.IsWindowVisible(W.HWND(c)):
            return True
    return False


def switches(tid):
    """How many times a thread was given the processor since it started (NtQuerySystemInformation, read only)."""
    nt = ctypes.WinDLL('ntdll'); size = 1 << 20; got = W.ULONG()
    while True:
        buf = ctypes.create_string_buffer(size)
        if nt.NtQuerySystemInformation(5, buf, size, ctypes.byref(got)) & 0xFFFFFFFF != 0xC0000004:
            break
        size *= 2
    at = 0
    while True:
        step, threads = struct.unpack_from('<II', buf, at)
        for n in range(threads):   # SYSTEM_PROCESS_INFORMATION is 256 bytes, then its threads, 80 bytes each
            t = at + 256 + 80 * n
            if struct.unpack_from('<Q', buf, t + 48)[0] == tid:
                return struct.unpack_from('<I', buf, t + 64)[0]
        if not step:
            return None
        at += step


def wakeups(h):
    """The window's thread woken in 1.5 s, once at rest: a browser that has just started works for some seconds more."""
    tid = u32.GetWindowThreadProcessId(W.HWND(h), None); each = []
    while len(each) < 16 and (not each or each[-1] >= AWAKE):
        a = switches(tid); time.sleep(1.5); each.append(switches(tid) - a)
    if len(each) > 1:
        print(f'     woken every 1.5 s: {each}', flush=True)
    return each[-1]


class Case:
    def __init__(self, src, out, name, base, size):
        self.name, self.out, self.base, self.size = name, out / name, base, size; self.layout = name if name in ('top', 'split') else 'side'; self.b = None
        app = self.out / 'app'; app.mkdir(parents=True); (self.out / 'downloads').mkdir()
        for f in ('browser.exe', 'WebView2Loader.dll', 'version.json'):
            if (src / f).exists():
                shutil.copy2(src / f, app / f)
        shutil.copytree(src / 'assets', app / 'assets'); self.app = app
        self.other = subprocess.Popen([sys.executable, str(Path(__file__).resolve()), '--holder', *(['--screen', '%dx%d' % SCREEN] if SCREEN else [])], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        self.hold = int(self.other.stdout.readline())

    def ask(self, what):
        self.other.stdin.write(what + '\n'); self.other.stdin.flush(); return self.other.stdout.readline().strip()

    def other_in_front(self):
        l, t, r, b = hv.rect(self.hold)
        for _ in range(4):
            hv.move((l + r) // 2, (t + b) // 2 + 20); time.sleep(.1)
            if u32.GetAncestor(u32.WindowFromPoint(W.POINT(*hv.pointer())), 2) == self.hold:
                hv.click(); time.sleep(.25)
            if u32.GetForegroundWindow() == self.hold:
                return
        raise NotPlayed('the other window could not take the front')

    def start(self, behind=True):
        self.other_in_front()
        if behind:
            self.ask('lock')
        else:
            self.ask('unlock')
        self.b = hd.Browser(self.app, self.base, self.out / 'downloads', (SplitDesk if self.layout == 'split' else hd.Desk)(False),
                            extra_settings=f'tabs-position={"side" if self.layout == "side" else "top"}\nfocus-mode={int(self.layout != "split")}\nannotation-onboarded=1\nannotation-connect-prompt=0\n')
        if not self.b.connect(lambda t: t.get('url', '') == self.base + '/page', 60) or not dn.wait(lambda: 'NAVIGATION OK ' + self.base + '/page' in self.b.log(), 30):
            raise RuntimeError('the page did not load')
        self.h = dn.wait(lambda: next(iter(hd.windows_of(self.b.pid, 'LisiereBrowser')), None), 20); self.place(self.h, 10)
        if behind:
            self.still_behind('at its start')

    def place(self, h, x):
        """Below the other window, above the rest, never activated."""
        u32.SetWindowPos(h, None, x, 10, *self.size, 0x4 | 0x10); u32.SetWindowPos(h, W.HWND(0), 0, 0, 0, 0, 0x13); time.sleep(1.0)

    def still_behind(self, when):
        if u32.GetForegroundWindow() != self.hold:
            raise NotPlayed(f'the other window did not keep the front {when}')

    def in_front(self, h):
        if not dn.wait(lambda: u32.GetForegroundWindow() == h, 2, .02):
            raise NotPlayed('Windows did not give the front to the browser')

    def middle(self, h):
        l, t, r, b = hv.rect(h); return (l + min(r, usable()[0])) // 2, t + 260

    def aim(self, h, at):
        hv.move(*at); time.sleep(.15)
        if u32.GetAncestor(u32.WindowFromPoint(W.POINT(*at)), 2) != h:
            raise NotPlayed('another window lies over the browser where the test clicks')

    def comes(self, h):
        """From the page to the edge, resting there: milliseconds until the column (the bar) comes, None when it does not."""
        hv.move(*self.middle(h)); time.sleep(.8); mark = len(self.b.log()); l, t, r, b = hv.rect(h)
        k = u32.GetDpiForWindow(W.HWND(h)) / 96
        hv.glide({'side': (l + 3, (t + b) // 2), 'top': ((l + min(r, usable()[0])) // 2, t + 3), 'split': (l + round(200 * k), t + round(97 * k))}[self.layout], 150); t0 = time.perf_counter()
        ok = dn.wait(lambda: split_frame(h) if self.layout == 'split' else CAME[self.layout] in self.b.log()[mark:], 1.5, .02)
        return round((time.perf_counter() - t0) * 1000) if ok else None

    def close(self):
        if self.b:
            self.b.close()
        self.other.stdin.close()
        try:
            self.other.wait(5)
        except subprocess.TimeoutExpired:
            self.other.kill()   # ours, by its handle


def run(c):
    """What was seen, and what is wrong with it."""
    seen = {}; bad = []; name = c.name; c.start(behind=name != 'normal'); h = c.h
    if name == 'normal':
        c.aim(h, c.middle(h)); hv.click(); c.in_front(h); c.other_in_front(); c.ask('lock')
    if name == 'second':
        pid = c.b.open_window().dwProcessId
        h = dn.wait(lambda: next((w for w in hd.windows_of(pid, 'LisiereBrowser') if u32.IsWindowVisible(W.HWND(w))), None), 20)
        if not h:
            raise RuntimeError('the second window did not open')
        c.place(h, 30); time.sleep(3)
    c.still_behind('before the first measure'); seen['behind_ms'] = c.comes(h); seen['behind_wakeups'] = wakeups(h); c.still_behind('while it was behind')
    if name == 'restore':
        u32.ShowWindowAsync(W.HWND(h), 7); time.sleep(.8); c.still_behind('once the browser was minimised'); seen['minimised_wakeups'] = wakeups(h)
        c.ask(f'restore {h}'); time.sleep(.6)
    elif name in ('taskbar', 'switch'):
        c.ask(f'{name} {h}')
    elif name == 'alttab':
        for steps in range(1, 7):   # as many Tab as there are windows used since; each wrong one: back to the other window, one more
            c.ask('unlock'); hv.key(0x12, True)
            for _ in range(steps):
                time.sleep(.15); hv.key(0x09)
            time.sleep(.3); hv.key(0x12, False); time.sleep(.5)
            if u32.GetForegroundWindow() == h:
                break
            c.other_in_front()
    else:
        l, t, r, _ = hv.rect(h); at = ((l + min(r, usable()[0])) // 2, t + 12) if name == 'frame' else c.middle(h); c.aim(h, at); hv.click()
    c.in_front(h); seen['front_ms'] = c.comes(h)
    if seen['front_ms'] is None:   # what a person tries: another click
        c.aim(h, c.middle(h)); hv.click(); seen['after_another_click_ms'] = c.comes(h)
    if u32.GetForegroundWindow() != h:
        raise NotPlayed('the browser did not keep the front')
    c.other_in_front(); time.sleep(1.0); seen['behind_again_ms'] = c.comes(h); seen['behind_again_wakeups'] = wakeups(h); c.still_behind('the second time')
    if seen['front_ms'] is None:
        bad.append('in front, it does not come at the edge')
    if seen['behind_ms'] is not None or seen['behind_again_ms'] is not None:
        bad.append('it comes while the window is behind')
    if max(seen['behind_wakeups'], seen['behind_again_wakeups'], seen.get('minimised_wakeups', 0)) >= AWAKE:
        bad.append('the window keeps waking up behind')
    return seen, bad


def main() -> int:
    ap = argparse.ArgumentParser(); ap.add_argument('--app', required=True); ap.add_argument('--out', required=True); ap.add_argument('--only', default=''); ap.add_argument('--size', default='1044x700'); ap.add_argument('--screen', default='')
    a = ap.parse_args(); src, out = Path(a.app).resolve(), Path(a.out).resolve(); shutil.rmtree(out, ignore_errors=True); out.mkdir(parents=True)
    u32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4)); before = hv.pointer()
    cases = [n for n in ('page', 'frame', 'alttab', 'switch', 'taskbar', 'restore', 'second', 'top', 'split', 'normal') if not a.only or n in a.only.split(',')]
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), hv.Fixture); threading.Thread(target=srv.serve_forever, daemon=True).start()
    res = {'screen': (u32.GetSystemMetrics(0), u32.GetSystemMetrics(1)), 'size': a.size, 'kept_in': SCREEN, 'cases': {}}; failures = []
    try:
        for name in cases:
            c = None
            try:
                c = Case(src, out, name, f'http://127.0.0.1:{srv.server_port}', tuple(int(x) for x in a.size.split('x'))); seen, bad = run(c); said = 'FAIL' if bad else 'ok'
            except NotPlayed as e:
                seen, bad, said = {}, [str(e)], 'NOT PLAYED'
            except Exception as e:   # noqa: BLE001  (the other cases still run)
                seen, bad, said = {}, [f'{type(e).__name__}: {e}'], 'FAIL'
            finally:
                hv.key(0x12, False); hv.button(False)
                if c:
                    if c.b:
                        (out / f'{name}.log').write_text(c.b.log(), encoding='utf-8')
                    c.close()
            if said == 'FAIL':
                failures.append(name)
            res['cases'][name] = {'result': said, 'why': bad, **seen}; print(f'{said:<10} {name}: {json.dumps(seen)} {"; ".join(bad)}', flush=True)
    finally:
        hv.move(*before); srv.shutdown(); (out / 'report.json').write_text(json.dumps(res, indent=1, ensure_ascii=False), encoding='utf-8')
        hygiene.tidy(out, failed=bool(failures))
    played = sum(r['result'] != 'NOT PLAYED' for r in res['cases'].values())
    print(f'{len(failures)} failure(s), {played} of {len(cases)} case(s) played'); return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
