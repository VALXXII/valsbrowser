"""« Conserver »: how long the kept file is away from its folder, and what Browser does meanwhile. Real browser, real engine,
local server only.

    python tests/downloads/kept_file_gap_e2e.py --app <built app dir> --out <dir under build/> [--repeat 10] [--reduced]
           [--seconds 12] [--base-exe <a program>] [--desktop hidden|visible] [--case kept|ordinary|stuck|again]
           [--signed-exe <a signed, well-known program>]

Cases, each with the longest time Browser's main window did not answer (`block_ms`), and the longest found inside Windows'
own search for the program's icon (`icon_block_ms`, SHGetFileInfoW in the main thread's calls), before the closing:
  - kept (default): « Conserver » on a held program, below;
  - ordinary: --signed-exe, served unchanged: the engine lets it through by itself or the case says it was held (nothing
    is switched off to get it through);
  - stuck: the same program's row (kept with « Conserver » if it was held) shown again after a restart while the file is
    held as an antivirus holds one it has never seen (whoever opens it waits: a batch oplock not answered). Its file and
    its row are given another name in between: Windows remembers an icon by the file's path, and would not open it again.
    Main (24 December 2026): no page 60 s after the start, its main thread in SHGetFileInfoW for the row's icon.
    The page loads, the window answers all along, and closing it does not wait;
  - again: « Conserver », then closed at once and started again as soon as the window has gone: how long the first process
    lives on after its window, and whether the second one comes up with its page meanwhile. The fresh program is held up
    by the real antivirus in some runs only (`icon_stuck_at_close`).

After « Conserver » the engine removes its file and Browser puts it back from its own copy (src/main.cpp WatchKept, a look
every 0.1 s). Seen on main on 23 December 2026: once in 10 runs the file came back after 8.4 s only. Per run: the file away
less than 0.5 s, then whole and alone in the folder once Browser has closed. What was seen is written whole in
<out>/report.json. Isolation: tests/downloads/held_download_e2e.py, whose helpers it uses (a throwaway copy of the app and
its profile, sealed home, agent guard, one job object). The downloaded program is never run.
"""
from __future__ import annotations
import argparse, ctypes, ctypes.wintypes as W, http.server, importlib.util, json, os, shutil, sys, threading, time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / 'tests' / 'hygiene')); import hygiene  # noqa: E402
_spec = importlib.util.spec_from_file_location('held_download_e2e', HERE / 'held_download_e2e.py')
hd = importlib.util.module_from_spec(_spec); _spec.loader.exec_module(hd)
dn, k32, u32 = hd.dn, hd.k32, hd.u32


def read_shared(path):
    """Its bytes, read without standing in the way of a deletion or a rename; or why it cannot be read."""
    h = k32.CreateFileW(str(path), 0x80000000, 7, None, 3, 0, None)
    if h in (None, W.HANDLE(-1).value):
        return f'error {ctypes.get_last_error()}'
    try:
        size = ctypes.c_longlong(); k32.GetFileSizeEx(h, ctypes.byref(size)); buf = ctypes.create_string_buffer(max(1, size.value)); got = W.DWORD()
        return buf.raw[:got.value] if k32.ReadFile(h, buf, size.value, ctypes.byref(got), None) else f'error {ctypes.get_last_error()}'
    finally:
        k32.CloseHandle(h)


class Overlapped(ctypes.Structure):
    _fields_ = [('internal', ctypes.c_void_p), ('high', ctypes.c_void_p), ('offset', ctypes.c_uint64), ('event', W.HANDLE)]


class HeldFile:
    """Whoever opens the file waits until let(): a batch oplock whose break is not answered. Reading its attributes, or
    giving it another name, does not wait."""

    def __init__(self, path):
        k32.CreateFileW.restype = k32.CreateEventW.restype = W.HANDLE
        k32.CreateFileW.argtypes = [W.LPCWSTR, W.DWORD, W.DWORD, ctypes.c_void_p, W.DWORD, W.DWORD, W.HANDLE]; k32.CreateEventW.argtypes = [ctypes.c_void_p, W.BOOL, W.BOOL, W.LPCWSTR]
        k32.DeviceIoControl.argtypes = [W.HANDLE, W.DWORD, ctypes.c_void_p, W.DWORD, ctypes.c_void_p, W.DWORD, ctypes.c_void_p, ctypes.c_void_p]
        self.o = Overlapped(); self.o.event = k32.CreateEventW(None, True, False, None); got = W.DWORD()
        self.h = k32.CreateFileW(str(path), 0x80000000, 7, None, 3, 0x40000000, None)
        if self.h in (None, W.HANDLE(-1).value) or k32.DeviceIoControl(self.h, 0x90008, None, 0, None, 0, ctypes.byref(got), ctypes.byref(self.o)) or ctypes.get_last_error() != 997:
            raise OSError(f'the file could not be held: {ctypes.get_last_error()}')

    def waited_for(self, seconds=0):
        return k32.WaitForSingleObject(self.o.event, int(seconds * 1000)) == 0

    def let(self):
        if self.h:
            k32.CloseHandle(self.h); self.h = None


class Address64(ctypes.Structure):
    _fields_ = [('offset', ctypes.c_uint64), ('segment', W.WORD), ('mode', ctypes.c_int)]


class StackFrame64(ctypes.Structure):
    _fields_ = [('pc', Address64), ('ret', Address64), ('frame', Address64), ('stack', Address64), ('bstore', Address64), ('table', ctypes.c_void_p),
                ('params', ctypes.c_uint64 * 4), ('far', W.BOOL), ('virtual', W.BOOL), ('reserved', ctypes.c_uint64 * 3), ('kdhelp', ctypes.c_uint64 * 16)]


class SymbolInfo(ctypes.Structure):
    _fields_ = [('size', W.ULONG), ('type', W.ULONG), ('reserved', ctypes.c_uint64 * 2), ('index', W.ULONG), ('bytes', W.ULONG), ('base', ctypes.c_uint64),
                ('flags', W.ULONG), ('value', ctypes.c_uint64), ('address', ctypes.c_uint64), ('register', W.ULONG), ('scope', W.ULONG), ('tag', W.ULONG),
                ('name_len', W.ULONG), ('max_name', W.ULONG), ('name', ctypes.c_char * 256)]


class MainThread:
    """The calls a process's main thread is in: stopped for an instant, its stack read, let go. Names from the modules'
    exports only (no symbol server, nothing downloaded); Browser's own code is written « browser.exe+offset »."""

    def __init__(self, pi):
        self.process, self.thread, self.dbg = pi.hProcess, pi.hThread, ctypes.WinDLL('dbghelp', use_last_error=True)
        d = self.dbg; d.SymInitializeW.argtypes = [W.HANDLE, W.LPCWSTR, W.BOOL]; d.SymSetOptions(0x2 | 0x4)   # undecorated names, loaded when needed
        d.SymRefreshModuleList.argtypes = [W.HANDLE]; d.SymGetModuleBase64.argtypes = [W.HANDLE, ctypes.c_uint64]; d.SymGetModuleBase64.restype = ctypes.c_uint64
        d.SymFromAddr.argtypes = [W.HANDLE, ctypes.c_uint64, ctypes.c_void_p, ctypes.c_void_p]
        d.StackWalk64.argtypes = [W.DWORD, W.HANDLE, W.HANDLE] + [ctypes.c_void_p] * 6
        k32.SuspendThread.argtypes = k32.ResumeThread.argtypes = [W.HANDLE]; k32.GetThreadContext.argtypes = [W.HANDLE, ctypes.c_void_p]
        self.psapi = ctypes.WinDLL('psapi'); self.psapi.GetModuleBaseNameW.argtypes = [W.HANDLE, ctypes.c_void_p, W.LPWSTR, W.DWORD]
        if not d.SymInitializeW(self.process, None, True):
            raise OSError(f'SymInitialize {ctypes.get_last_error()}')

    def name(self, at):
        base = self.dbg.SymGetModuleBase64(self.process, at)
        if not base:
            return hex(at)
        module = ctypes.create_unicode_buffer(260); self.psapi.GetModuleBaseNameW(self.process, base, module, 260)
        s = SymbolInfo(); s.size, s.max_name = SymbolInfo.name.offset + 8 & ~7, 255; off = ctypes.c_uint64()   # sizeof(SYMBOL_INFO) is 88
        if module.value.lower() != 'browser.exe' and self.dbg.SymFromAddr(self.process, at, ctypes.byref(off), ctypes.byref(s)):
            return f'{module.value}!{s.name.decode("ascii", "replace")}+{off.value:x}'
        return f'{module.value}+{at - base:x}'

    def refresh(self):
        self.dbg.SymRefreshModuleList(self.process)   # slow: never while a block is being read

    def calls(self, most=48):
        raw = ctypes.create_string_buffer(1232 + 16); ctx = ctypes.addressof(raw) + 15 & ~15   # CONTEXT, on 16 bytes
        ctypes.c_uint32.from_address(ctx + 0x30).value = 0x10000B
        if k32.SuspendThread(self.thread) == 0xFFFFFFFF:
            return [f'not stopped: {ctypes.get_last_error()}']
        found = []
        try:
            if not k32.GetThreadContext(self.thread, ctx):
                return [f'no context: {ctypes.get_last_error()}']
            f = StackFrame64(); reg = lambda o: ctypes.c_uint64.from_address(ctx + o).value
            for part, offset in ((f.pc, 0xF8), (f.frame, 0xA0), (f.stack, 0x98)):
                part.offset, part.mode = reg(offset), 3
            fn = lambda n: ctypes.cast(getattr(self.dbg, n), ctypes.c_void_p)
            while len(found) < most and self.dbg.StackWalk64(0x8664, self.process, self.thread, ctypes.byref(f), ctx, None, fn('SymFunctionTableAccess64'), fn('SymGetModuleBase64'), None) and f.pc.offset:
                found.append(f.pc.offset)
        finally:
            k32.ResumeThread(self.thread)
        return [self.name(a) for a in found]


class KeptWatch:
    """From « Conserver » until after the exit: the download folder's own events (a name removed, added: how long the kept
    file was away is counted from them), and every 0.1 s each name with its size, the names in our own kept-downloads folder
    and the file our list's row points at (the one a click on the row opens: DL::Action::Open runs the row's path). The file
    is never opened meanwhile: a reader could change what is measured. To tell why a file is late to come back, these are
    timed beside it: Browser's main window answering a message, a small file written and read in the same folder tree, and
    each step of the look itself; whatever took more than 0.2 s is written with its time. While the window does not answer,
    for 0.08 s, or the file is away for more than 0.3 s, the calls Browser's main thread is in are read (MainThread)."""
    SLOW = .2

    def __init__(self, b, folder, name, body, desk, scratch):
        k32.CreateFileW.restype = W.HANDLE; k32.CreateFileW.argtypes = [W.LPCWSTR, W.DWORD, W.DWORD, ctypes.c_void_p, W.DWORD, W.DWORD, W.HANDLE]
        k32.ReadFile.argtypes = [W.HANDLE, ctypes.c_void_p, W.DWORD, ctypes.POINTER(W.DWORD), ctypes.c_void_p]
        k32.GetFileSizeEx.argtypes = [W.HANDLE, ctypes.c_void_p]; k32.CloseHandle.argtypes = [W.HANDLE]; k32.GetFileAttributesW.argtypes = [W.LPCWSTR]
        u32.SendMessageTimeoutW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM, W.UINT, W.UINT, ctypes.c_void_p]
        self.b, self.folder, self.name, self.body, self.desk, self.scratch = b, folder, name, body, desk, scratch
        self.states, self.slow, self.counts, self.stop = [], [], {'looks': 0, 'pings': 0, 'disk': 0}, False
        self.windows = desk.run(lambda: hd.windows_of(b.pid, 'LisiereBrowser')) or []
        self.names = hd.FolderWatch(folder); self.t0 = self.names.t0   # one clock for everything
        self.asked, self.stacks, self.answers, self.closing = None, [], [], None
        self.threads = [threading.Thread(target=f, daemon=True) for f in (self.run, self.ping, self.disk, self.sample)]
        for t in self.threads:
            t.start()

    def ms(self):
        return round((time.monotonic() - self.t0) * 1000)

    def timed(self, what, fn):
        """fn's result; written down when it took long, also when it never came back before the end."""
        entry = {'what': what, 'from_ms': self.ms(), 'took_ms': None}; self.slow.append(entry); t = time.monotonic()
        try:
            return fn()
        finally:
            took = time.monotonic() - t; entry['took_ms'] = round(took * 1000)
            if took < self.SLOW:
                self.slow.remove(entry)

    def look(self):
        data = self.timed('look: the list file', lambda: read_shared(self.b.app / 'downloads')); data = b'' if isinstance(data, str) else data
        row = next((l for l in data.decode('utf-8', 'replace').splitlines() if Path(self.name).stem in l), '').split('\t'); points = Path(row[3]) if len(row) > 3 else None
        there = lambda f: 'there' if k32.GetFileAttributesW(str(f)) != 0xFFFFFFFF else f'error {ctypes.get_last_error()}'
        log = self.timed('look: the log', self.b.log); ours = self.b.app / 'kept-downloads'
        return {'folder': self.timed('look: the folder', lambda: {e.name: e.stat().st_size for e in sorted(os.scandir(self.folder), key=lambda e: e.name)}),
                'a_click_on_the_row_opens': f'{points.name if points.parent == self.folder else points}: {self.timed("look: the file named by the row", lambda: there(points))}' if points else 'no row',
                'browser_says': next((l for l in reversed(log.splitlines()) if l.startswith(('DOWNLOAD keep', 'DOWNLOAD kept', 'DOWNLOAD held'))), ''),
                'our_copy': sorted(x.name for x in ours.iterdir()) if ours.exists() else []}

    def run(self):
        while not self.stop:
            try:
                now = self.look()
            except OSError as e:   # a name gone between the listing and its size: the next look says what follows
                now = {'look_failed': repr(e)}
            self.counts['looks'] += 1
            if not self.states or self.states[-1][1] != now:
                self.states.append((self.ms(), now))
            time.sleep(.1)

    def ping(self):
        if self.desk.h:
            u32.SetThreadDesktop(self.desk.h)
        while not self.stop and self.windows and u32.IsWindow(self.windows[0]):
            self.asked = t = time.monotonic()
            self.timed("Browser's main window answers", lambda: u32.SendMessageTimeoutW(self.windows[0], 0, 0, 0, 0, 30000, None)); self.asked = None; self.counts['pings'] += 1
            self.answers.append((round((t - self.t0) * 1000), round((time.monotonic() - t) * 1000))); time.sleep(.02)

    def disk(self):
        f = self.scratch / f'{self.name}.disk'

        def once():
            f.write_bytes(b'x' * 4096); f.read_bytes(); f.unlink()
        while not self.stop:
            try:
                self.timed('a small file written, read, deleted', once)
            except OSError as e:
                self.slow.append({'what': f'a small file: {e!r}', 'from_ms': self.ms(), 'took_ms': None})
            self.counts['disk'] += 1; time.sleep(.1)

    def away_since(self):
        """When the kept file's name went, while it has not come back."""
        last = next((l for l in reversed(list(self.names.events)) if l.split(' ', 2)[2:] == [self.name]), '')
        return self.t0 + int(last.split('ms', 1)[0]) / 1000 if ' removed ' in last or ' renamed-from ' in last else None

    def sample(self):
        try:
            main_thread = MainThread(self.b.pi)
        except OSError as e:
            self.stacks.append({'ms': self.ms(), 'error': repr(e)}); return
        fresh = time.monotonic()
        while not self.stop and k32.WaitForSingleObject(self.b.pi.hProcess, 0) == 0x102:
            now, asked, away = time.monotonic(), self.asked, self.away_since()
            why = [w for w, t, limit in (('the window does not answer', asked, .08), ('the file is away', away, .3)) if t and now - t > limit]
            if why and len(self.stacks) < 200:
                at = self.ms(); self.stacks.append({'ms': at, 'why': ' and '.join(why), 'calls': main_thread.calls()}); time.sleep(.1)
            elif not why and now - fresh > 1:
                main_thread.refresh(); fresh = now
            time.sleep(.02)

    def blocks(self):
        """The longest time the window did not answer before the closing, and the longest in which the icon was being asked for."""
        before = [(at, took) for at, took in self.answers if self.closing is None or at + took <= self.closing or at < self.closing - 1000]
        icon = [s['ms'] for s in self.stacks if any('SHGetFileInfoW' in c for c in s.get('calls', []))]
        return {'block_ms': max((took for _, took in before), default=None), 'icon_block_ms': max((took for at, took in before if any(at <= ms <= at + took for ms in icon)), default=0)}

    def close(self):
        """Called once the browser has exited: only then is the file opened and compared."""
        self.stop = True
        for t in self.threads:
            t.join(5)
        names, away, since = self.names.close(), 0, None
        for line in names:   # « 1781ms removed name »
            at, action, name = line.split(' ', 2)
            if name == self.name and action in ('removed', 'renamed-from') and since is None:
                since = int(at[:-2])
            elif name == self.name and action in ('added', 'renamed-to') and since is not None:
                away = max(away, int(at[:-2]) - since); since = None
        if since is not None:
            away = max(away, self.ms() - since)   # never came back
        got = {e.name: read_shared(e.path) for e in os.scandir(self.folder)}
        return {'away_ms': away, **self.blocks(), **self.counts, 'slow': self.slow, 'main_thread': self.stacks, 'names': names, 'changes': [{'ms': at, **state} for at, state in self.states],
                'after_exit': {'folder': {n: g if isinstance(g, str) else 'whole' if g == self.body else f'other content, {len(g)} bytes' for n, g in got.items()}, 'our_copy': self.look()['our_copy']}}


def main() -> int:
    ap = argparse.ArgumentParser(); ap.add_argument('--app', required=True); ap.add_argument('--out', required=True); ap.add_argument('--repeat', type=int, default=10)
    ap.add_argument('--reduced', action='store_true', help="Browser's « Réduire les animations » on"); ap.add_argument('--seconds', type=float, default=12, help='watched after « Conserver »')
    ap.add_argument('--base-exe', default='', help='a small program: each run downloads it with 64 random bytes added (default: one compiled per run)')
    ap.add_argument('--case', choices=('kept', 'ordinary', 'stuck', 'again'), default='kept'); ap.add_argument('--signed-exe', default='')
    ap.add_argument('--desktop', choices=('hidden', 'visible'), default='hidden'); a = ap.parse_args()
    src, out = Path(a.app).resolve(), Path(a.out).resolve(); shutil.rmtree(out, ignore_errors=True); out.mkdir(parents=True); work = out / 'work'; work.mkdir()
    uia = work / 'uia.ps1'; uia.write_text(hd.UIA, encoding='utf-8')
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), hd.Fixture); srv.handle_error = lambda *x: None; base = f'http://127.0.0.1:{srv.server_port}'
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    desk = hd.Desk(a.desktop == 'hidden'); report, bad = {}, []
    hd.FILES['plain.bin'] = (os.urandom(150000), 'plain-control.bin')
    signed = a.case in ('ordinary', 'stuck')
    if signed and not Path(a.signed_exe).is_file():
        ap.error('--case ordinary and stuck need --signed-exe')
    settings = 'reduce-motion=1\n' if a.reduced else ''

    def ready(b):
        op = b.connect(lambda t: t.get('url', '') == base + '/page', 60)
        if not op or not dn.wait(lambda: f'NAVIGATION OK {base}/page' in b.log(), 30):
            raise RuntimeError('the fixture page did not load')
        time.sleep(1); return op

    def leave(b):
        """The window asked to close: how long its process then lives, in ms."""
        t = time.monotonic()
        for h in desk.run(lambda: hd.windows_of(b.pid, 'LisiereBrowser')) or []:
            u32.PostMessageW(h, hd.WM_CLOSE, 0, 0)
        k32.WaitForSingleObject(b.pi.hProcess, 30000); return round((time.monotonic() - t) * 1000)

    def one(n):
        name = Path(a.signed_exe).name if signed else f'kept-{n}.exe'; body = Path(a.signed_exe).read_bytes() if signed else Path(a.base_exe).read_bytes() + os.urandom(64) if a.base_exe else hd.fresh_exe(work, f'kept_{n}')
        hd.FILES[name] = (body, name); app = out / f'run-{n}' / 'app'; app.mkdir(parents=True); dl = out / f'run-{n}' / 'downloads'; dl.mkdir()
        for f in ('browser.exe', 'WebView2Loader.dll', 'version.json'):
            if (src / f).exists():
                shutil.copy2(src / f, app / f)
        shutil.copytree(src / 'assets', app / 'assets')
        b = hd.Browser(app, base, dl, desk, extra_settings=settings); watch, r, facts, exit_ms = None, {}, {}, None
        if signed:
            return known_program(b, name, body, app, dl)
        try:
            op = ready(b); dn.ev(op, f"location.href='{base}/{name}'")
            r['held'] = bool(dn.wait(lambda: 'DOWNLOAD held by the engine' in b.log(), 40)); watch = KeptWatch(b, dl, name, body, desk, work)
            r['kept'] = b.uia(uia, 'DownloadKeep').startswith('invoked') and bool(dn.wait(lambda: 'the engine is let go' in b.log(), 30))
            if a.case == 'again':
                time.sleep(.5); watch.closing = watch.ms(); r['second_comes_up'], facts = start_again(b)
            else:
                time.sleep(a.seconds); watch.closing = watch.ms(); exit_ms = leave(b)
        finally:
            b.close()
            seen = watch.close() if watch else {}
        end = seen['after_exit']
        if a.case == 'again':
            seen['icon_stuck_at_close'] = any(s['ms'] >= watch.closing - 300 and any('PrivateExtractIcons' in c for c in s.get('calls', [])) for s in seen['main_thread'])   # main; with the repair: first_process_ended_ms
        else:
            r['back_in_time'] = seen['away_ms'] < 500
        r['whole_after_exit'] = end == {'folder': {name: 'whole'}, 'our_copy': []}
        return {'ok': all(r.values()), **r, **facts, **seen, 'exit_ms': exit_ms, 'log': [l for l in b.log().splitlines() if l.startswith('DOWNLOAD')]}

    def start_again(b):
        """Closed, then started again as soon as the window has gone, as a person would."""
        t = time.monotonic(); ms = lambda: round((time.monotonic() - t) * 1000); windows = lambda pid: desk.run(lambda: hd.windows_of(pid, 'LisiereBrowser')) or []
        alive = lambda pi: k32.WaitForSingleObject(pi.hProcess, 0) == 0x102
        for h in windows(b.pid):
            u32.PostMessageW(h, hd.WM_CLOSE, 0, 0)
        dn.wait(lambda: not any(u32.IsWindowVisible(h) for h in windows(b.pid)), 30); r = {'window_gone_ms': ms(), 'first_alive_when_started_again': alive(b.pi)}
        loaded = b.log().count(f'NAVIGATION OK {base}/page'); second = b.open_window(); first_ms, page_ms = None, None
        while ms() < 40000 and (first_ms is None or page_ms is None):
            if first_ms is None and not alive(b.pi):
                first_ms = ms()
            if page_ms is None and windows(second.dwProcessId) and b.log().count(f'NAVIGATION OK {base}/page') != loaded:
                page_ms = ms()
            time.sleep(.02)
        r.update(first_process_ended_ms=first_ms, second_page_ms=page_ms); up = page_ms is not None and alive(second); time.sleep(3)
        b.close_window(second); k32.CloseHandle(second.hProcess); k32.CloseHandle(second.hThread); return up, r

    def panel_shown(b):
        return bool(desk.run(lambda: [h for h in hd.windows_of(b.pid, 'LisiereDownloads') if u32.IsWindowVisible(h)]))

    def known_program(b, name, body, app, dl):
        watch, r, exit_ms, seen, held = None, {}, None, {}, None
        try:
            op = ready(b); watch = KeptWatch(b, dl, name, body, desk, work) if a.case == 'ordinary' else None; dn.ev(op, f"location.href='{base}/{name}'")
            was_held = lambda: 'DOWNLOAD held by the engine' in b.log(); dn.wait(lambda: f'DOWNLOAD state=2 {name}' in b.log() or was_held(), 60)
            if a.case == 'ordinary':
                r['let_through'] = not was_held() and f'DOWNLOAD state=2 {name}' in b.log(); r['panel_shown'] = panel_shown(b)
            elif was_held():   # the row is what matters here
                r['kept'] = b.uia(uia, 'DownloadKeep').startswith('invoked') and bool(dn.wait(lambda: 'DOWNLOAD kept file given back' in b.log(), 30))
            time.sleep(a.seconds if watch else 1)
            if watch:
                watch.closing = watch.ms()
            exit_ms = leave(b)
        finally:
            b.close(); seen = watch.close() if watch else {}
        if a.case == 'stuck':
            never = 'never-shown-' + name; rows = (app / 'downloads').read_bytes(); assert name.encode() in rows, 'the row was not saved'
            (dl / name).rename(dl / never); (app / 'downloads').write_bytes(rows.replace(name.encode(), never.encode())); name = never
            shutil.rmtree(app / 'sessions')   # one window only: the test writes its session again, the one just closed would come back beside it
            held = HeldFile(dl / name); b = hd.Browser(app, base, dl, desk, extra_settings=settings); watch = None
            try:
                try:
                    op = ready(b); r['page_loads'] = True
                except RuntimeError:   # main: the start itself waits for the file
                    r['page_loads'] = False; r['someone_waits_for_the_file'] = held.waited_for(); seen = {'main_thread': [{'ms': 60000, 'why': 'no page 60 s after the start', 'calls': MainThread(b.pi).calls()}]}
                    return {'ok': False, **r, **seen, 'log': b.log().splitlines()[-25:]}
                watch = KeptWatch(b, dl, 'plain-control.bin', b'', desk, work)
                dn.ev(op, f"location.href='{base}/plain.bin'")   # any download shows the panel, and the program's row in it
                r['panel_shown'] = bool(dn.wait(lambda: panel_shown(b), 10)); r['someone_waits_for_the_file'] = held.waited_for(20); time.sleep(4); r['still_held'] = bool(held.h)
                watch.closing = watch.ms(); exit_ms = leave(b); r['closed_while_held'] = exit_ms < 5000   # main: only once the file is let go
            finally:
                if held:
                    held.let()
                b.close(); seen = watch.close() if watch else seen
            r['window_answers'] = seen['block_ms'] is not None and seen['block_ms'] < 1000; r['one_window'] = 'WINDOW launched' not in b.log()
            seen['rows'] = read_shared(app / 'downloads').decode('utf-8', 'replace').splitlines()
        else:
            r['whole_after_exit'] = seen['after_exit']['folder'] == {name: 'whole'}
        return {'ok': all(r.values()), **r, **seen, 'exit_ms': exit_ms, 'log': [l for l in b.log().splitlines() if l.startswith('DOWNLOAD')]}

    try:
        for n in range(1, a.repeat + 1):
            try:
                v = one(n)
            except Exception as e:   # noqa: BLE001  one run's failure is reported, the others still run
                v = {'ok': False, 'error': repr(e)}
            report[f'run-{n}'] = v; bad += [n] if not v['ok'] else []
            print(('ok   ' if v['ok'] else 'FAIL ') + f"run-{n} {a.case} away {v.get('away_ms')} ms, no answer {v.get('block_ms')} ms, of it for the icon {v.get('icon_block_ms')} ms, exit {v.get('exit_ms')} ms, " + json.dumps({k: v[k] for k in ('error', 'held', 'kept', 'let_through', 'window_gone_ms', 'first_alive_when_started_again', 'first_process_ended_ms', 'second_page_ms', 'second_comes_up', 'icon_stuck_at_close', 'someone_waits_for_the_file', 'closed_while_held', 'window_answers', 'whole_after_exit', 'slow', 'looks', 'pings', 'disk') if k in v}, ensure_ascii=False)
                  + (f", main thread read {len(v['main_thread'])} times" if v.get('main_thread') else ''), flush=True)
    finally:
        srv.shutdown(); (out / 'report.json').write_text(json.dumps(report, indent=1, ensure_ascii=False), encoding='utf-8')
    col = lambda k: [v.get(k) for v in report.values()]
    print(f"{a.case}, in ms: away {col('away_ms')}, no answer {col('block_ms')}, for the icon {col('icon_block_ms')}, exit {col('exit_ms')}; {len(bad)} failure(s) of {len(report)}", flush=True)
    hygiene.tidy(out, failed=bool(bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
