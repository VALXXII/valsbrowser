"""The engine's own « Téléchargements » window never opens over Browser, whatever the download (#248): real browser, real
engine, local server only.

    python tests/downloads/engine_window_e2e.py --app <built app dir> --out <dir> [--only name,...] [--repeat 3] [--reduced]
           [--desktop visible|hidden]

One throwaway copy of the app per run (own profile, sealed home, agent guard: tests/downloads/held_download_e2e.py, whose
helpers it uses). Every 15 ms, the visible top-level windows of the ENGINE's processes of this test's job object are listed;
one of 200 x 200 px or more is the engine's window (its title, class and rectangle are recorded). Per case: that window never
appears (from before the click to 4 s after the end), our own downloads list opens, the file arrives under its name with its
bytes; a held file shows « Supprimer » / « Conserver » and both work. --desktop visible (default) needs the screen: whether
the engine opens that window on a desktop never displayed is not known. That the listing sees the window is proven by the
run of the version without the fix (or a case with --expect-window: it must appear at least once, else exit 1).
"""
from __future__ import annotations
import argparse, ctypes, ctypes.wintypes as W, http.server, importlib.util, json, os, shutil, sys, threading, time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / 'tests' / 'hygiene')); import hygiene  # noqa: E402


def load(name):
    spec = importlib.util.spec_from_file_location(name, HERE / f'{name}.py'); m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m); return m


hd, wp = load('held_download_e2e'), load('engine_window_probe')
dn, k32, u32 = hd.dn, hd.k32, hd.u32
FILES = {}   # address -> (bytes, file name)
PAGE = '''<!doctype html><title>OPENER</title><p>engine window fixture</p>'''


class Fixture(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def do_GET(self):
        path = self.path.split('?')[0][1:]
        data, name = (PAGE.encode(), None) if path == 'page' else FILES.get(path, (None, None))
        self.send_response(200 if data is not None else 404); data = data or b''
        self.send_header('Content-Type', 'application/octet-stream' if name else 'text/html; charset=utf-8')
        if name:
            self.send_header('Content-Disposition', f'attachment; filename="{name}"')
        self.send_header('Content-Length', str(len(data))); self.send_header('Cache-Control', 'no-store'); self.end_headers(); self.wfile.write(data)

    def log_message(self, *a):
        pass


def job_pids(job):
    buf = (ctypes.c_size_t * 514)()   # JOBOBJECT_BASIC_PROCESS_ID_LIST: two DWORDs, then the ids
    k32.QueryInformationJobObject(job.h, 3, buf, ctypes.sizeof(buf), None)
    return set(buf[1:1 + (buf[0] >> 32)])


class EngineWindows:
    def __init__(self, b):
        self.b, self.seen, self.stop = b, {}, False
        self.t = threading.Thread(target=self.run, daemon=True); self.t.start()

    def run(self):
        if self.b.desk.h:
            u32.SetThreadDesktop(self.b.desk.h)
        t0 = time.monotonic(); pids, at = set(), 0

        @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
        def each(hwnd, _):
            p = W.DWORD(); u32.GetWindowThreadProcessId(hwnd, ctypes.byref(p))
            if p.value in pids and hwnd not in self.seen and u32.IsWindowVisible(hwnd):
                r = W.RECT(); u32.GetWindowRect(hwnd, ctypes.byref(r))
                if r.right - r.left >= 200 and r.bottom - r.top >= 200:
                    c, t = ctypes.create_unicode_buffer(80), ctypes.create_unicode_buffer(200)
                    u32.GetClassNameW(hwnd, c, 80); u32.GetWindowTextW(hwnd, t, 200)
                    self.seen[hwnd] = {'ms': round((time.monotonic() - t0) * 1000), 'class': c.value, 'title': t.value, 'rect': [r.left, r.top, r.right, r.bottom]}
            return True
        while not self.stop:
            if time.monotonic() - at > .5 and self.b.job.h:
                pids = job_pids(self.b.job) - {self.b.pid}; at = time.monotonic()
            u32.EnumWindows(each, 0); time.sleep(.015)

    def close(self):
        self.stop = True; self.t.join(5); return list(self.seen.values())


# name: (file kinds, page script; {0} {1} are the files' addresses, what is done with a held file)
CASES = {
    'bin': (['bin'], "location.href='{0}'", ''), 'zip': (['zip'], "location.href='{0}'", ''),
    'blob': ([], "(()=>{{const a=document.createElement('a');a.href=URL.createObjectURL(new Blob(['blob body']));a.download='blob.txt';a.click()}})()", ''),
    'exe-held': (['exe'], "location.href='{0}'", 'leave'), 'msi': (['msi'], "location.href='{0}'", 'leave'),
    'exe-new-tab': (['exe'], "void window.open('{0}')", 'leave'),
    'exe-iframe': (['exe'], "(()=>{{const f=document.createElement('iframe');f.src='{0}';document.body.append(f)}})()", 'leave'),
    'two-in-one-click': (['exe', 'zip'], "(()=>{{for(const u of ['{0}','{1}']){{const a=document.createElement('a');a.href=u;a.download='';document.body.append(a);a.click()}}}})()", 'leave'),
    'same-twice': (['exe', 'same'], "location.href='{0}'", 'again'),
    'held-then-second': (['exe', 'exe'], "location.href='{0}'", 'second'),
    'exe-keep': (['exe'], "location.href='{0}'", 'keep'), 'exe-discard': (['exe'], "location.href='{0}'", 'discard'),
    'removed-by-antivirus': (['exe'], "location.href='{0}'", 'vanish'),
}


def main() -> int:
    ap = argparse.ArgumentParser(); ap.add_argument('--app', required=True); ap.add_argument('--out', required=True); ap.add_argument('--only', default='')
    ap.add_argument('--repeat', type=int, default=3); ap.add_argument('--reduced', action='store_true', help='Browser\'s « Réduire les animations » on')
    ap.add_argument('--desktop', choices=('hidden', 'visible'), default='visible'); ap.add_argument('--expect-window', action='store_true'); a = ap.parse_args()
    only = {x for x in a.only.split(',') if x}
    if only - set(CASES):
        print('unknown case(s): ' + ', '.join(sorted(only - set(CASES)))); return 2
    src, out = Path(a.app).resolve(), Path(a.out).resolve(); shutil.rmtree(out, ignore_errors=True); out.mkdir(parents=True); work = out / 'work'; work.mkdir()
    uia = work / 'uia.ps1'; uia.write_text(hd.UIA, encoding='utf-8')
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Fixture); base = f'http://127.0.0.1:{srv.server_port}'
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    desk = hd.Desk(a.desktop == 'hidden'); report, failures, windows = {}, [], 0

    def one(name, n):
        kinds, script, after = CASES[name]; tag = f'{name}-{n}'; made = []
        for i, kind in enumerate(kinds):
            if kind == 'same':
                made.append(made[0]); continue
            file = f'{tag}-{i}.{kind}'
            FILES[file] = ({'exe': lambda: hd.fresh_exe(work, f'{tag}_{i}'.replace('-', '_')), 'msi': wp.fake_msi, 'zip': wp.small_zip, 'bin': lambda: os.urandom(150000)}[kind](), file)
            made.append(file)
        app = out / tag / 'app'; app.mkdir(parents=True); dl = out / tag / 'downloads'; dl.mkdir()
        for f in ('browser.exe', 'WebView2Loader.dll', 'version.json'):
            if (src / f).exists():
                shutil.copy2(src / f, app / f)
        shutil.copytree(src / 'assets', app / 'assets')
        b = hd.Browser(app, base, dl, desk, extra_settings='reduce-motion=1\n' if a.reduced else ''); watch = None; seen = {}
        try:
            op = b.connect(lambda t: t.get('url', '') == base + '/page', 60)
            if not op or not dn.wait(lambda: 'NAVIGATION OK ' + base + '/page' in b.log(), 30):
                raise RuntimeError('the fixture page did not load')
            time.sleep(1); watch = EngineWindows(b); mark = len(b.log()); log = lambda: b.log()[mark:]
            whole = lambda f, at=None: (dl / (at or f)).is_file() and (dl / (at or f)).read_bytes() == FILES[f][0]
            held = lambda k=1: dn.wait(lambda: log().count('DOWNLOAD held by the engine') >= k, 40)
            dn.ev(op, script.format(*[f'{base}/{f}' for f in made]))
            seen['started'] = bool(dn.wait(lambda: 'DOWNLOAD started' in log(), 15))
            seen['our_list'] = bool(dn.wait(lambda: desk.run(lambda: any(u32.IsWindowVisible(h) for h in hd.windows_of(b.pid, 'LisiereDownloads'))), 5))
            if after:
                seen['held'] = bool(held())
            first = made[0] if made else None
            if after in ('again', 'second'):
                dn.ev(op, f"location.href='{base}/{made[1]}'"); seen['second_held'] = bool(held(2))
            if after in ('leave', 'again', 'second'):
                seen['card'] = b.uia(uia, 'DownloadKeep', True) == 'found' and b.uia(uia, 'DownloadDiscard', True) == 'found'
            if after == 'keep':
                seen['kept'] = b.uia(uia, 'DownloadKeep').startswith('invoked') and bool(dn.wait(lambda: 'the engine is let go' in log(), 30)); time.sleep(6)
            if after == 'discard':
                seen['discarded'] = b.uia(uia, 'DownloadDiscard').startswith('invoked') and bool(dn.wait(lambda: not (dl / first).exists(), 15))
            if after == 'vanish':
                (dl / first).unlink(); seen['row_says_removed'] = bool(dn.wait(lambda: "DOWNLOAD removed during the engine's" in log(), 15))
            time.sleep(4)
            if after == 'again':
                stem, ext = first.rsplit('.', 1); seen['files'] = whole(first) and whole(first, f'{stem} (1).{ext}')
            elif after in ('discard', 'vanish'):
                seen['files'] = not (dl / first).exists()
            elif name == 'blob':
                seen['files'] = (dl / 'blob.txt').is_file() and (dl / 'blob.txt').read_bytes() == b'blob body'
            else:
                seen['files'] = all(whole(f) for f in made)
            if after == 'keep':
                seen['one_file_only'] = [p.name for p in dl.iterdir()] == [first]
            seen['handled_ok'] = 'put_Handled failed' not in log()
            lines = [l for l in log().splitlines() if l.startswith(('DOWNLOAD', 'POPUP'))]
        finally:
            engine = watch.close() if watch else []; b.close()
        return seen, engine, lines

    try:
        for name in CASES:
            if only and name not in only:
                continue
            for n in range(1, a.repeat + 1):
                try:
                    seen, engine, lines = one(name, n)
                except Exception as e:   # noqa: BLE001  one case's failure is reported, the others still run
                    seen, engine, lines = {'error': repr(e)}, [], []
                windows += bool(engine); bad = [k for k, v in seen.items() if not v or k == 'error'] + (['engine_window'] if engine and not a.expect_window else [])
                report[f'{name}-{n}'] = {'ok': not bad, 'failed': bad, 'engine_window': engine, **seen, 'log': lines}
                failures += [f'{name}-{n}: {", ".join(bad)}'] if bad else []
                print(('ok   ' if not bad else 'FAIL ') + f'{name}-{n} engine_window={json.dumps(engine, ensure_ascii=False)} {json.dumps(seen, ensure_ascii=False)}', flush=True)
    finally:
        srv.shutdown(); (out / 'report.json').write_text(json.dumps(report, indent=1, ensure_ascii=False), encoding='utf-8')
    if a.expect_window and not windows:
        failures.append('the engine window never appeared: the listing is not proven to see it')
    print(f'engine window seen in {windows} of {len(report)} runs; {len(failures)} failure(s)', flush=True)
    hygiene.tidy(out, failed=bool(failures))
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
