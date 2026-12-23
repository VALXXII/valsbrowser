"""When does the engine open its own « Téléchargements » window although the download was answered Handled? (#248)

    python tests/downloads/engine_window_probe.py --out <dir> [--only name,...] [--repeat 5] [--list]

Engine facts only: the WebView2 host of download_engine_probe.py (none of the browser's code) with its window SHOWN (that
window hangs from a visible page): needs the screen. Local server, one fresh temporary profile per run, files made here and
never run. The host reads ICoreWebView2_9::IsDefaultDownloadDialogOpen every 20 ms. Two controls must see the window
(opened on purpose; Handled never answered), or the run proves nothing: exit 2. Otherwise exit 0: this is a measure, its
table (window opened n times out of N, per case) is in <out>/table.json.
"""
from __future__ import annotations
import argparse, ctypes, ctypes.wintypes as W, http.server, importlib.util, io, json, os, shutil, subprocess, sys, threading, time, zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[0] / 'hygiene')); import hygiene  # noqa: E402
_spec = importlib.util.spec_from_file_location('download_engine_probe', HERE / 'download_engine_probe.py')
pr = importlib.util.module_from_spec(_spec); _spec.loader.exec_module(pr)
SLOW = {}   # name -> bytes: sent over about 12 s (acted on while it runs)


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
    ap.add_argument('--repeat', type=int, default=5); ap.add_argument('--list', action='store_true'); a = ap.parse_args()
    if a.list:
        print('\n'.join(CASES)); return 0
    only = {x for x in a.only.split(',') if x}; unknown = only - set(CASES)
    if unknown:
        print('unknown case(s): ' + ', '.join(sorted(unknown))); return 2
    out = Path(a.out).resolve(); shutil.rmtree(out, ignore_errors=True); out.mkdir(parents=True); work = out / 'work'; work.mkdir()
    host = pr.build_host(out)
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Fixture); base = f'http://127.0.0.1:{srv.server_port}'
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    made = [0]

    def new_file(kind):
        made[0] += 1; n = f'w{made[0]}'
        if kind == 'slow':
            SLOW[n + '.bin'] = os.urandom(600000); return n + '.bin'
        data = {'exe': lambda: pr.fresh_exe(work, n), 'msi': fake_msi, 'zip': small_zip, 'bin': lambda: os.urandom(150000)}[kind]()
        pr.FILES[f'{n}.{kind}'] = (data, f'{n}.{kind}'); return f'{n}.{kind}'

    def run(udf, dl, kind, args):
        dl.mkdir(parents=True, exist_ok=True); udf.mkdir(parents=True, exist_ok=True)
        args = [x.replace('<dl>', str(dl)) for x in args]
        cmd = [str(host), '--url', f'{base}/page', '--file', f'{base}/{new_file(kind)}', '--file2', f'{base}/{new_file("exe")}', '--udf', str(udf),
               '--dir', str(dl), '--show', 'on', '--hold-ms', '4000', '--seconds', '45'] + args   # the case's own values come last and win
        env = {k: v for k, v in os.environ.items() if not k.upper().startswith(('WEBVIEW2_', 'BROWSER_'))}
        job = pr.Job(); proc = subprocess.Popen(cmd, cwd=str(host.parent), env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, creationflags=0x4 | 0x08000000)
        job.add(proc); ctypes.WinDLL('ntdll').NtResumeProcess(W.HANDLE(int(proc._handle)))   # in the job before it runs
        try:
            text = proc.communicate(timeout=90)[0].decode('utf-8', errors='replace')
        except subprocess.TimeoutExpired:
            text = '(host timed out)'
        finally:
            job.drain(10)
        return text

    table = {}
    try:
        for name, (kind, args, old) in CASES.items():
            if only and name not in only and not name.startswith('control-'):
                continue
            row = table[name] = {'runs': 0, 'opened': 0, 'download_starting': 0, 'incomplete': 0, 'first_open': []}
            for n in range(1 if name.startswith('control-') else a.repeat):
                case = out / f'{name}-{n + 1}'
                for _ in range(old):
                    run(case / 'profile', case / 'old', 'exe', ['--then', 'cancel', '--hold-ms', '1500'])
                text = run(case / 'profile', case / 'dl', kind, args); (out / f'facts-{name}-{n + 1}.txt').write_text(text, encoding='utf-8')
                row['runs'] += 1; row['download_starting'] += 'FACT DownloadStarting' in text; row['incomplete'] += 'FACT ENGINE WINDOW total' not in text
                if 'ENGINE WINDOW OPEN' in text:
                    row['opened'] += 1; lines = text.splitlines(); at = next(i for i, l in enumerate(lines) if 'ENGINE WINDOW OPEN' in l)
                    row['first_open'].append([l for l in lines[max(0, at - 3):at + 1]])   # what happened just before
            print(f'{name}: opened {row["opened"]}/{row["runs"]}, DownloadStarting {row["download_starting"]}/{row["runs"]}, incomplete {row["incomplete"]}', flush=True)
    finally:
        srv.shutdown(); (out / 'table.json').write_text(json.dumps(table, indent=1, ensure_ascii=False), encoding='utf-8')
    hygiene.tidy(out, failed=False)   # the host, profiles and downloads go; the facts and the table stay
    blind = [n for n in ('control-opened', 'control-not-handled') if not table.get(n, {}).get('opened')]
    if blind:
        print('NOTHING PROVEN: the watch did not see the window in ' + ', '.join(blind)); return 2
    return 0


if __name__ == '__main__':
    sys.exit(main())
