"""When does the engine open its own « Téléchargements » window although the download was answered Handled? (#248)

    python tests/downloads/engine_window_probe.py --out <dir> [--only name,...] [--repeat 5] [--list] [--build-only | --built <dir>]

Engine facts only: the WebView2 host of download_engine_probe.py (none of the browser's code) with its window SHOWN (that
window hangs from a visible page): needs the screen. Local server, one fresh temporary profile per run, files made here and
never run. The host reads ICoreWebView2_9::IsDefaultDownloadDialogOpen every 20 ms, and every
15 ms this script lists the engine's visible windows, and compares pictures of the page (they can differ). Two controls must see the window
(opened on purpose; Handled never answered), or the run proves nothing: exit 2. Otherwise exit 0: this is a measure, its
table (window opened n times out of N, per case) is in <out>/table.json.
"""
from __future__ import annotations
import argparse, ctypes, ctypes.wintypes as W, http.server, importlib.util, io, json, os, re, shutil, struct, subprocess, sys, threading, time, zipfile, zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[0] / 'hygiene')); import hygiene  # noqa: E402
_spec = importlib.util.spec_from_file_location('download_engine_probe', HERE / 'download_engine_probe.py')
pr = importlib.util.module_from_spec(_spec); _spec.loader.exec_module(pr)
k32, u32 = ctypes.WinDLL('kernel32'), ctypes.WinDLL('user32')
SLOW = {}   # name -> bytes: sent over about 12 s (acted on while it runs)


def job_pids(job):
    buf = (ctypes.c_size_t * 514)()   # JOBOBJECT_BASIC_PROCESS_ID_LIST: two DWORDs, then the ids
    k32.QueryInformationJobObject(job.h, 3, buf, ctypes.sizeof(buf), None)
    return set(buf[1:1 + (buf[0] >> 32)])


class EngineWindows:
    """The visible top-level windows (200 x 60 px or more; with one file it measures 362 x 127) of the job's processes but its own program: the engine's window."""
    def __init__(self, job, own_pid, desk=None):
        self.job, self.own, self.desk, self.seen, self.stop = job, own_pid, desk, {}, False
        self.t = threading.Thread(target=self.run, daemon=True); self.t.start()

    def run(self):
        if self.desk:
            u32.SetThreadDesktop(self.desk)
        t0 = time.monotonic(); pids, at = set(), 0

        @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
        def each(hwnd, _):
            p = W.DWORD(); u32.GetWindowThreadProcessId(hwnd, ctypes.byref(p))
            if p.value in pids and u32.IsWindowVisible(hwnd):
                r = W.RECT(); u32.GetWindowRect(hwnd, ctypes.byref(r)); known = self.seen.get(hwnd)
                if known and known['rect'] == [r.left, r.top, r.right, r.bottom]:
                    return True
                if r.right - r.left >= 200 and r.bottom - r.top >= 60:
                    c, t = ctypes.create_unicode_buffer(80), ctypes.create_unicode_buffer(200)
                    u32.GetClassNameW(hwnd, c, 80); u32.GetWindowTextW(hwnd, t, 200)
                    on = bool(u32.MonitorFromRect(ctypes.byref(r), 0)) or bool(known and known['on_screen'])   # at any moment, on any monitor
                    self.seen[hwnd] = {'ms': known['ms'] if known else round((time.monotonic() - t0) * 1000), 'class': c.value, 'title': t.value, 'rect': [r.left, r.top, r.right, r.bottom], 'on_screen': on}
            return True
        while not self.stop:
            if time.monotonic() - at > .5 and self.job.h:
                pids = job_pids(self.job) - {self.own}; at = time.monotonic()
            u32.EnumWindows(each, 0); time.sleep(.015)

    def close(self):
        self.stop = True; self.t.join(5); return list(self.seen.values())


class PagePixels:
    """The page's rectangle on the screen, picture after picture (a still page: a picture that differs is something over it)."""
    def __init__(self, shot):
        self.shot, self.frames, self.stop, self.kept = shot, [], False, {}
        self.t0 = time.monotonic(); self.t = threading.Thread(target=self.run, daemon=True); self.t.start()

    def run(self):
        g = ctypes.WinDLL('gdi32'); u, V = ctypes.WinDLL('user32'), ctypes.c_void_p
        u.GetDC.restype = g.CreateCompatibleDC.restype = g.CreateDIBSection.restype = u.FindWindowW.restype = V
        u.FindWindowExW.restype = V; u.FindWindowExW.argtypes = [V, V, W.LPCWSTR, W.LPCWSTR]; u.GetClientRect.argtypes = u.ClientToScreen.argtypes = [V, V]
        g.CreateCompatibleDC.argtypes = [V]; g.CreateDIBSection.argtypes = [V, V, W.UINT, V, V, W.DWORD]; g.SelectObject.argtypes = [V, V]
        g.BitBlt.argtypes = [V] + [ctypes.c_int] * 4 + [V, ctypes.c_int, ctypes.c_int, W.DWORD]
        h = None
        while not self.stop and not h:
            h = u.FindWindowW('DownloadEngineProbe', 'download probe'); time.sleep(.01)
        if not h:
            return
        p = W.POINT(); u.ClientToScreen(h, ctypes.byref(p)); w, hh = 800, 600
        head = struct.pack('<IiiHHIIiiII', 40, w, -hh, 1, 32, 0, 0, 0, 0, 0, 0); bits = V(); screen = u.GetDC(None); dc = g.CreateCompatibleDC(screen)
        g.SelectObject(dc, g.CreateDIBSection(screen, head, 0, ctypes.byref(bits), None, 0)); self.size = (w, hh)
        while not self.stop:
            p.x = p.y = 0; u.ClientToScreen(h, ctypes.byref(p)); g.BitBlt(dc, 0, 0, w, hh, screen, p.x, p.y, 0x00CC0020); g.GdiFlush()
            raw = ctypes.string_at(bits, w * hh * 4); c = zlib.crc32(raw); self.frames.append((round((time.monotonic() - self.t0) * 1000), c))
            if c not in self.kept and len(self.kept) < 40:
                self.kept[c] = raw
            time.sleep(.004)

    def close(self, text):
        """Pictures that differ from the page as it was 250 ms before the download started."""
        self.stop = True; self.t.join(5); at = re.search(r'\[(\d+)\] FACT DownloadStarting', text)
        if not at or not self.frames:
            return ''
        start = int(at.group(1)); before = [c for t, c in self.frames if t <= start - 250]; after = [(t, c) for t, c in self.frames if t > start - 250]
        if not before or not after:
            return ''
        odd = [(t, c) for t, c in after if c != before[-1]]; gap = max((b[0] - a[0] for a, b in zip(after, after[1:])), default=0)
        if odd and odd[0][1] in self.kept:
            try:
                from PIL import Image
                Image.frombuffer('RGB', self.size, self.kept[odd[0][1]], 'raw', 'BGRX', 0, 1).save(self.shot)
            except ImportError:
                pass
        return f'\nFACT PIXELS {len(after)} pictures, longest gap {gap} ms, {len(odd)} DIFFERENT' + (f', first at {odd[0][0]} ms' if odd else '')


def build(d: Path) -> None:
    """The host and one harmless unsigned .exe (compiled once: a compile takes its own queue on a shared machine)."""
    pr.build_host(d); (d / 'base.exe').write_bytes(pr.fresh_exe(d, 'base_exe'))


def unknown_exe(d: Path) -> bytes:
    return (d / 'base.exe').read_bytes() + os.urandom(64)   # its own hash each time: no reputation anywhere, never run


def fake_msi() -> bytes:
    return bytes.fromhex('d0cf11e0a1b11ae1') + os.urandom(60000)   # the OLE signature only: not installable


def small_zip() -> bytes:
    b = io.BytesIO()
    with zipfile.ZipFile(b, 'w') as z:
        z.writestr('readme.txt', os.urandom(200).hex())
    return b.getvalue()


class Fixture(pr.Fixture):
    def do_GET(self):
        name = self.path.split('?')[0][1:]
        if name not in SLOW:
            return super().do_GET()
        data = SLOW[name]; self.send_response(200); self.send_header('Content-Type', 'application/octet-stream')
        self.send_header('Content-Disposition', f'attachment; filename="{name}"'); self.send_header('Content-Length', str(len(data))); self.end_headers()
        try:
            for i in range(0, len(data), len(data) // 120):
                self.wfile.write(data[i:i + len(data) // 120]); self.wfile.flush(); time.sleep(.1)
        except OSError:
            pass


NEVER = ['--second-view', 'popup', '--second-then', 'never']
# name: (file kind, host arguments, old cancelled lines in the profile first)
CASES = {
    'control-opened': ('bin', ['--then', 'open-dialog'], 0),
    'control-not-handled': ('bin', ['--handled-ms', '-1'], 0),
    'plain-bin': ('bin', [], 0), 'plain-zip': ('zip', [], 0),
    # 1. nothing clicked: the engine holds the file
    'held-exe': ('exe', ['--trigger', 'gesture'], 0), 'held-msi': ('msi', ['--trigger', 'gesture'], 0), 'held-exe-navigate': ('exe', [], 0),
    'held-then-second': ('exe', ['--trigger', 'gesture', '--then', 'second-download'], 0),
    'held-old-cancelled-lines': ('exe', ['--trigger', 'gesture'], 3),
    'held-at-start': ('exe', ['--trigger', 'gesture', '--trigger-ms', '0'], 3),
    # 2 and 3. Handled answered late by a busy interface thread
    'late-300': ('exe', ['--trigger', 'gesture', '--handled-ms', '300'], 0), 'late-3000': ('exe', ['--trigger', 'gesture', '--handled-ms', '3000'], 0),
    'late-12000': ('exe', ['--trigger', 'gesture', '--handled-ms', '12000'], 0),
    # a new tab opened only for the file (window.open), or a plain second view; what becomes of it while the file is checked
    'popup-keep': ('exe', ['--second-view', 'popup'], 0), 'popup-hide': ('exe', ['--second-view', 'popup', '--second-then', 'hide'], 0),
    'popup-hide-late': ('exe', ['--second-view', 'popup', '--second-then', 'hide', '--second-ms', '3500'], 0),
    'popup-never': ('exe', ['--second-view', 'popup', '--second-then', 'never'], 0),
    'popup-park': ('exe', ['--second-view', 'popup', '--second-then', 'park'], 0),
    'popup-late': ('zip', NEVER + ['--handled-ms', '2500'], 0),   # the answer comes late (« ask where to save »): before or after it?
    'popup-first-hidden': ('exe', ['--second-view', 'popup', '--second-then', 'first-hidden'], 0),
    'popup-pref': ('exe', ['--second-view', 'popup', '--second-then', 'hide', '--seed-pref', 'show_hub_popup_on_download_start'], 0),
    'not-handled-pref': ('bin', ['--handled-ms', '-1', '--seed-pref', 'show_hub_popup_on_download_start'], 0),
    # ways to refuse that window on the page that opened the tab (the second view never covers it: the page's pixels are compared)
    **{f'margin-{n}': ('zip', NEVER + ['--dialog-margin', m] + x, 0) for n, m, x in (('far', '30000,30000', []), ('left', '4000,0', []), ('below', '0,4000', []),
        ('negative', '-30000,-30000', []), ('bottom-left-far', '30000,30000', ['--dialog-corner', '2']), ('far-maximised', '30000,30000', ['--maximised', 'on']))},
    'close-on-open': ('zip', NEVER + ['--close-on-open', 'on'], 0), 'close-on-open-far': ('zip', NEVER + ['--close-on-open', 'on', '--dialog-margin', '30000,30000'], 0),
    'shield-close': ('zip', NEVER + ['--close-on-open', 'on', '--shield', 'on'], 0),
    'popup-hide-bin': ('bin', ['--second-view', 'popup', '--second-then', 'hide'], 0),
    'plain-second-keep': ('exe', ['--second-view', 'plain'], 0), 'plain-second-hide': ('exe', ['--second-view', 'plain', '--second-then', 'hide'], 0),
    'only-view-hide': ('exe', ['--trigger', 'gesture', '--second-then', 'hide'], 0),
    # 4. the engine's download cancelled by us
    'cancel-held': ('exe', ['--trigger', 'gesture', '--then', 'cancel'], 0),
    'keep-held': ('exe', ['--trigger', 'gesture', '--then', 'link-cancel-restore'], 0),
    'keep-zone': ('exe', ['--trigger', 'gesture', '--then', 'link-cancel-restore', '--hold-ms', '0', '--act-on', 'zone'], 0),
    'cancel-hidden-view': ('exe', ['--trigger', 'gesture', '--then', 'hide-cancel'], 0),
    'cancel-running': ('slow', ['--then', 'cancel', '--act-on', 'running'], 0),
    'pause-resume': ('slow', ['--then', 'pause-resume', '--act-on', 'running'], 0),
    # 5. a download folder given with a trailing backslash (a drive root)
    'folder-backslash': ('bin', ['--default-folder', '<dl>\\'], 0), 'folder-plain': ('bin', ['--default-folder', '<dl>'], 0),
}


def main() -> int:
    ap = argparse.ArgumentParser(); ap.add_argument('--out', required=True); ap.add_argument('--only', default='')
    ap.add_argument('--repeat', type=int, default=5); ap.add_argument('--list', action='store_true')
    ap.add_argument('--build-only', action='store_true', help='compile into --out and stop'); ap.add_argument('--built', default='', help='a folder made by --build-only'); a = ap.parse_args()
    if a.list:
        print('\n'.join(CASES)); return 0
    only = {x for x in a.only.split(',') if x}; unknown = only - set(CASES)
    if unknown:
        print('unknown case(s): ' + ', '.join(sorted(unknown))); return 2
    out = Path(a.out).resolve(); shutil.rmtree(out, ignore_errors=True); out.mkdir(parents=True); work = out / 'work'; work.mkdir()
    built = Path(a.built).resolve() if a.built else out / 'built'
    if not a.built:
        built.mkdir(); build(built)
    if a.build_only:
        print('built in ' + str(built)); return 0
    host = built / 'host' / 'download_engine_probe_host.exe'
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Fixture); base = f'http://127.0.0.1:{srv.server_port}'
    srv.handle_error = lambda *a: None   # a connection the engine drops is no news
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    made = [0]

    def new_file(kind):
        made[0] += 1; n = f'w{made[0]}'
        if kind == 'slow':
            SLOW[n + '.bin'] = os.urandom(600000); return n + '.bin'
        data = {'exe': lambda: unknown_exe(built), 'msi': fake_msi, 'zip': small_zip, 'bin': lambda: os.urandom(150000)}[kind]()
        pr.FILES[f'{n}.{kind}'] = (data, f'{n}.{kind}'); return f'{n}.{kind}'

    def run(udf, dl, kind, args, shot=None):
        dl.mkdir(parents=True, exist_ok=True); udf.mkdir(parents=True, exist_ok=True)
        args = [x.replace('<dl>', str(dl)) for x in args]
        if '--seed-pref' in args:   # an engine preference (« browser.<name> » off) in the new profile, before the engine's first start
            d = udf / 'EBWebView' / 'Default'; d.mkdir(parents=True, exist_ok=True)
            (d / 'Preferences').write_text(json.dumps({'browser': {args[args.index('--seed-pref') + 1]: False}}), encoding='utf-8')
        cmd = [str(host), '--url', f'{base}/page', '--file', f'{base}/{new_file(kind)}', '--file2', f'{base}/{new_file("exe")}', '--udf', str(udf),
               '--dir', str(dl), '--show', 'on', '--hold-ms', '4000', '--seconds', '45'] + args   # the case's own values come last and win
        env = {k: v for k, v in os.environ.items() if not k.upper().startswith(('WEBVIEW2_', 'BROWSER_'))}
        job = pr.Job(); proc = subprocess.Popen(cmd, cwd=str(host.parent), env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, creationflags=0x4 | 0x08000000)
        job.add(proc); watch = EngineWindows(job, proc.pid); pixels = PagePixels(shot) if shot else None; ctypes.WinDLL('ntdll').NtResumeProcess(W.HANDLE(int(proc._handle)))   # in the job before it runs
        try:
            text = proc.communicate(timeout=90)[0].decode('utf-8', errors='replace')
        except subprocess.TimeoutExpired:
            text = '(host timed out)'
        finally:
            seen = watch.close(); job.drain(10)
        return text + ''.join(f'\nFACT ENGINE WINDOW SEEN ON SCREEN {json.dumps(w, ensure_ascii=False)}' for w in seen) + (pixels.close(text) if pixels else '')

    table = {}
    try:
        for name, (kind, args, old) in CASES.items():
            if only and name not in only and not name.startswith('control-'):
                continue
            row = table[name] = {'runs': 0, 'opened': 0, 'seen_on_screen': 0, 'pixels_differ': 0, 'pixels': [], 'rects': [], 'download_starting': 0, 'incomplete': 0, 'first_open': []}
            for n in range(1 if name.startswith('control-') else a.repeat):
                case = out / f'{name}-{n + 1}'
                for _ in range(old):
                    run(case / 'profile', case / 'old', 'exe', ['--then', 'cancel', '--hold-ms', '1500'])
                text = run(case / 'profile', case / 'dl', kind, args, out / f'shot-{name}-{n + 1}.png'); (out / f'facts-{name}-{n + 1}.txt').write_text(text, encoding='utf-8')
                row['runs'] += 1; row['seen_on_screen'] += '"on_screen": true' in text; row['rects'] += re.findall(r'"rect": (\[.*?\])', text); px = re.search(r'PIXELS (.*)', text); row['pixels'].append(px.group(1) if px else 'none'); row['pixels_differ'] += bool(px) and ' 0 DIFFERENT' not in px.group(1); row['download_starting'] += 'FACT DownloadStarting' in text; row['incomplete'] += 'FACT ENGINE WINDOW total' not in text
                if 'ENGINE WINDOW OPEN' in text:
                    row['opened'] += 1; lines = text.splitlines(); at = next(i for i, l in enumerate(lines) if 'ENGINE WINDOW OPEN' in l)
                    row['first_open'].append([l for l in lines[max(0, at - 3):at + 1]])   # what happened just before
            print(f'{name}: opened {row["opened"]}/{row["runs"]}, seen on screen {row["seen_on_screen"]}, pixels differ {row["pixels_differ"]} ({row["pixels"][0]}), rects {sorted(set(row["rects"]))}, DownloadStarting {row["download_starting"]}/{row["runs"]}, incomplete {row["incomplete"]}', flush=True)
    finally:
        srv.shutdown(); (out / 'table.json').write_text(json.dumps(table, indent=1, ensure_ascii=False), encoding='utf-8')
    hygiene.tidy(out, failed=False)   # the host, profiles and downloads go; the facts and the table stay
    blind = [n for n in ('control-opened', 'control-not-handled') if not (table.get(n, {}).get('opened') and table[n]['seen_on_screen'])]
    if blind:
        print('NOTHING PROVEN: the watch did not see the window in ' + ', '.join(blind)); return 2
    return 0


if __name__ == '__main__':
    sys.exit(main())
