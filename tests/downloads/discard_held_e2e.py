"""« Supprimer » on a held download while another program holds its file. Real browser, real engine, local server only.

    python tests/downloads/discard_held_e2e.py --app <built app dir> --out <dir under build/> [--only free,let,...] [--repeat 1]
           [--base-exe <a program>] [--desktop hidden|visible]

The test is that other program: it opens the file without allowing its removal, just before the click. Cases:
  - free: nobody holds it: gone;
  - let: let go at least 1 s after Browser's first try (2.5 s or more after the click): gone soon after;
  - end: held 20 s, longer than Browser tries (15 s): the file stays, whole, and the log says so, with why;
  - replaced: let go and replaced at once by another file of the same name and length: that one stays, whole;
  - closed: Browser closed while it tries: its window does not wait for them, the file stays, whole.
In every case the row is on screen before the click and gone after it (its « Supprimer » button), it never comes into the
list's file (looked at all along: a held file is not written there), and the
window answers all along. What the engine itself does with the file is seen in the folder's events (report.json).
Without the repair (one try, 1.5 s after the click), « let » leaves the file and « end » logs one failure without why.
Isolation: tests/downloads/held_download_e2e.py, whose helpers it uses (a throwaway copy of the app and its profile, sealed
home, agent guard, one job object). The downloaded program is never run.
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
CASES = ('free', 'let', 'end', 'replaced', 'closed')
TRIES_S = 15   # src/discard-file.h LimitMs


def hold(path):
    """The file open for reading, its removal not allowed."""
    k32.CreateFileW.restype = W.HANDLE; k32.CreateFileW.argtypes = [W.LPCWSTR, W.DWORD, W.DWORD, ctypes.c_void_p, W.DWORD, W.DWORD, W.HANDLE]
    h = k32.CreateFileW(str(path), 0x80000000, 3, None, 3, 0, None)
    if h in (None, W.HANDLE(-1).value):
        raise OSError(f'the file could not be held: {ctypes.get_last_error()}')
    return h


class Watch:
    """Every 50 ms: is the row in the list's file, and how long the window takes to answer."""

    def __init__(self, b, name, desk):
        self.b, self.name, self.stop, self.rows, self.block_ms = b, name, False, [], 0
        self.t0 = time.monotonic(); self.hwnd = (desk.run(lambda: hd.windows_of(b.pid, 'LisiereBrowser')) or [None])[0]
        u32.SendMessageTimeoutW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM, W.UINT, W.UINT, ctypes.c_void_p]
        self.threads = [threading.Thread(target=f, daemon=True) for f in (self.list, self.ping)]; [t.start() for t in self.threads]

    def list(self):
        while not self.stop:
            try:
                there = self.name in self.b.model()
            except OSError:   # being replaced
                time.sleep(.01); continue
            if not self.rows or self.rows[-1][1] != there:
                self.rows.append((round((time.monotonic() - self.t0) * 1000), there))
            time.sleep(.05)

    def ping(self):
        while not self.stop and self.hwnd:
            t = time.monotonic(); got = ctypes.c_size_t(); u32.SendMessageTimeoutW(self.hwnd, 0, 0, 0, 0, 10000, ctypes.byref(got))
            self.block_ms = max(self.block_ms, round((time.monotonic() - t) * 1000)); time.sleep(.05)

    def close(self):
        self.stop = True; [t.join(11) for t in self.threads]


def main() -> int:
    ap = argparse.ArgumentParser(); ap.add_argument('--app', required=True); ap.add_argument('--out', required=True); ap.add_argument('--only', default='')
    ap.add_argument('--repeat', type=int, default=1); ap.add_argument('--base-exe', default='', help='a small program: each run downloads it with 64 random bytes added (default: one compiled per run)')
    ap.add_argument('--desktop', choices=('hidden', 'visible'), default='hidden'); a = ap.parse_args()
    only = [c for c in a.only.split(',') if c] or list(CASES)
    if set(only) - set(CASES):
        ap.error('unknown case(s): ' + ', '.join(sorted(set(only) - set(CASES))))
    src, out = Path(a.app).resolve(), Path(a.out).resolve(); shutil.rmtree(out, ignore_errors=True); out.mkdir(parents=True); work = out / 'work'; work.mkdir()
    uia = work / 'uia.ps1'; uia.write_text(hd.UIA, encoding='utf-8')
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), hd.Fixture); srv.handle_error = lambda *x: None; base = f'http://127.0.0.1:{srv.server_port}'
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    desk = hd.Desk(a.desktop == 'hidden'); report, bad = {}, []

    def one(case, n):
        tag = f'{case}-{n}'; name = f'discard-{tag}.exe'; body = Path(a.base_exe).read_bytes() + os.urandom(64) if a.base_exe else hd.fresh_exe(work, f'discard_{case}_{n}')
        hd.FILES[name] = (body, name); app = out / tag / 'app'; app.mkdir(parents=True); dl = out / tag / 'downloads'; dl.mkdir(); target = dl / name
        for f in ('browser.exe', 'WebView2Loader.dll', 'version.json'):
            if (src / f).exists():
                shutil.copy2(src / f, app / f)
        shutil.copytree(src / 'assets', app / 'assets')
        b = hd.Browser(app, base, dl, desk); r, seen, h, watch, folder = {}, {}, None, None, None; new = os.urandom(len(body))
        whole = lambda what: target.is_file() and target.read_bytes() == what
        ended = lambda: 'DOWNLOAD discarded file: ' in b.log()
        try:
            op = b.connect(lambda t: t.get('url', '') == base + '/page', 60)
            if not op or not dn.wait(lambda: f'NAVIGATION OK {base}/page' in b.log(), 30):
                raise RuntimeError('the fixture page did not load')
            time.sleep(1); dn.ev(op, f"location.href='{base}/{name}'")
            r['held'] = bool(dn.wait(lambda: 'DOWNLOAD held by the engine' in b.log(), 40)) and whole(body)
            if not r['held']:
                raise RuntimeError('the engine did not hold the program: nothing to test')
            # a held file is in the list on screen only, not in the list's file (DL::Persistent): its « Supprimer » says the row is there
            r['row_there_before'] = bool(dn.wait(lambda: b.uia(uia, 'DownloadDiscard', probe=True) == 'found', 10)); folder = hd.FolderWatch(dl); spare = work / f'{tag}.new'; spare.write_bytes(new)
            if case != 'free':
                h = hold(target)
            seen['click'] = b.uia(uia, 'DownloadDiscard'); r['clicked'] = seen['click'].startswith('invoked')
            r['discarded'] = bool(dn.wait(lambda: 'held file discarded by the user' in b.log(), 5, .02)); clicked = time.monotonic()   # from here on
            watch = Watch(b, name, desk); seen['row_on_screen_after'] = b.uia(uia, 'DownloadDiscard', probe=True); r['row_gone'] = seen['row_on_screen_after'] == 'missing'
            since = lambda: round((time.monotonic() - clicked) * 1000)
            if case == 'free':
                r['file_gone'] = bool(dn.wait(lambda: not target.exists(), 10, .05)); seen['gone_after_ms'] = since()
            if case == 'let':
                time.sleep(2.5); r['still_there_while_held'] = whole(body); k32.CloseHandle(h); h = None; let = time.monotonic()
                r['file_gone'] = bool(dn.wait(lambda: not target.exists(), 10, .02)); seen['gone_ms_after_let_go'] = round((time.monotonic() - let) * 1000)
            if case == 'end':
                r['given_up_said'] = bool(dn.wait(ended, TRIES_S + 5, .05)); seen['given_up_after_ms'] = since()
                r['why_in_the_log'] = 'could not be removed, it stays in its folder' in b.log() and 'last refusal=32' in b.log()
                time.sleep(max(0, 20 - (time.monotonic() - clicked))); r['file_whole'] = whole(body); k32.CloseHandle(h); h = None; time.sleep(2)
                seen['once_let_go'] = 'whole' if whole(body) else 'gone'   # said, not judged: the engine may remove it by itself
            if case == 'replaced':
                time.sleep(2.5); k32.CloseHandle(h); h = None; os.replace(spare, target)
                r['tries_over'] = bool(dn.wait(ended, 10, .05)); time.sleep(4); r['new_file_whole'] = whole(new)
            if case == 'closed':
                time.sleep(2); t = time.monotonic()
                for w in desk.run(lambda: hd.windows_of(b.pid, 'LisiereBrowser')) or []:
                    u32.PostMessageW(w, hd.WM_CLOSE, 0, 0)
                r['window_gone_in_time'] = bool(dn.wait(lambda: not desk.run(lambda: [w for w in hd.windows_of(b.pid, 'LisiereBrowser') if u32.IsWindowVisible(w)]), 10, .02)); seen['window_gone_ms'] = round((time.monotonic() - t) * 1000)
                r['ended_before_the_tries_would'] = k32.WaitForSingleObject(b.pi.hProcess, 10000) == 0; seen['process_ended_ms'] = round((time.monotonic() - t) * 1000)
                r['file_whole'] = whole(body); seen['engine_ended'] = bool(dn.wait(lambda: not b.job.active(), 25)); k32.CloseHandle(h); h = None; time.sleep(1); seen['once_let_go'] = 'whole' if whole(body) else 'gone'
            time.sleep(1); watch.close(); seen['row_seen'] = watch.rows; r['row_never_back'] = not any(there for _, there in watch.rows)
            if case != 'closed':
                seen['block_ms'] = watch.block_ms; r['window_answers'] = watch.block_ms < 1000
        finally:
            if h:
                k32.CloseHandle(h)
            if watch:
                watch.close()
            seen['folder_events'] = folder.close() if folder else []; b.close()
        r['nothing_else_in_the_folder'] = [p.name for p in dl.iterdir() if p.name != name] == []; r['row_not_saved'] = name not in b.model()
        return {'ok': all(r.values()), **r, **seen, 'log': [l for l in b.log().splitlines() if l.startswith('DOWNLOAD')]}

    try:
        for case in only:
            for n in range(1, a.repeat + 1):
                try:
                    x = one(case, n)
                except Exception as e:   # noqa: BLE001  one case's failure is reported, the others still run
                    x = {'ok': False, 'error': repr(e)}
                report[f'{case}-{n}'] = x; bad += [] if x['ok'] else [f'{case}-{n}']
                print(('ok   ' if x['ok'] else 'FAIL ') + f'{case}-{n} ' + json.dumps({k: v for k, v in x.items() if k not in ('ok', 'folder_events')}, ensure_ascii=False), flush=True)
    finally:
        srv.shutdown(); (out / 'report.json').write_text(json.dumps(report, indent=1, ensure_ascii=False), encoding='utf-8')
    print(f'{len(report) - len(bad)} of {len(report)} runs good' + (': FAILED ' + ', '.join(bad) if bad else ''), flush=True)
    hygiene.tidy(out, failed=bool(bad)); return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
