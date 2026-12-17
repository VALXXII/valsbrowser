"""Closing the window with a PAUSED download (QA 16/12 Téléchargements 2): real browser, real engine, local server only.

    python tests/downloads/paused_close_e2e.py --app <built app dir> --out <dir> [--desktop hidden|visible]

One tab, « Ne plus demander » on (confirm-close-tabs=0): before the fix the window closed without a word and the paused
download was lost. Expected:
  - the close question appears (BrowserModalDialog of this process) and says the download will be canceled;
  - « Fermer et annuler le téléchargement » closes the window;
  - observed, not judged (the review asked what the row becomes): the `downloads` file after the exit and after the next
    start (state letter and reason of the row, or no row), and what is left of the file in the download folder.

Isolation as tests/downloads/held_download_e2e.py (whose helpers it uses): a throwaway copy of the app with its own profile,
a sealed environment with the agent guard (BROWSER_ANNOTATIONS_TEST=1, no agent reachable, AgentQuietWatch), a never-displayed
desktop by default, every process in a job object and stopped through it only, downloads in <out>/.../downloads only.
"""
from __future__ import annotations
import argparse, ctypes, http.server, importlib.util, json, re, shutil, sys, threading, time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / 'tests' / 'hygiene')); import hygiene  # noqa: E402
_spec = importlib.util.spec_from_file_location('held_download_e2e', HERE / 'held_download_e2e.py')
hd = importlib.util.module_from_spec(_spec); _spec.loader.exec_module(hd)
dn, k32, u32 = hd.dn, hd.k32, hd.u32

NAME = 'paused-close.bin'
SIZE = 64 << 20
CHUNK = b'\0' * (64 << 10)

UIA_DUMP = r'''param([int]$Hwnd, [string]$Out)
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
$lines = @()
try {
  $root = [System.Windows.Automation.AutomationElement]::FromHandle([IntPtr]$Hwnd)
  $lines += ('root|' + $root.Current.AutomationId + '|' + $root.Current.Name)
  foreach ($e in $root.FindAll([System.Windows.Automation.TreeScope]::Descendants, [System.Windows.Automation.Condition]::TrueCondition)) {
    $lines += ($e.Current.AutomationId + '|' + $e.Current.Name + '|' + $e.Current.HelpText)
  }
} catch { $lines += ('error: ' + $_.Exception.Message) }
[System.IO.File]::WriteAllLines($Out, $lines)
'''


class Fixture(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def do_GET(self):
        if self.path.startswith('/page'):
            body = b'<!doctype html><title>OPENER</title><p>Local download fixture</p>'
            self.send_response(200); self.send_header('Content-Type', 'text/html; charset=utf-8'); self.send_header('Content-Length', str(len(body)))
            self.send_header('Cache-Control', 'no-store'); self.end_headers(); self.wfile.write(body); return
        if self.path.startswith('/slow'):   # 64 MB at about 1 MB/s: still running when the test pauses it
            self.send_response(200); self.send_header('Content-Type', 'application/octet-stream')
            self.send_header('Content-Disposition', f'attachment; filename="{NAME}"'); self.send_header('Content-Length', str(SIZE))
            self.send_header('Cache-Control', 'no-store'); self.end_headers()
            try:
                for _ in range(SIZE // len(CHUNK)):
                    self.wfile.write(CHUNK); self.wfile.flush(); time.sleep(.06)
            except OSError:
                pass
            return
        self.send_response(404); self.send_header('Content-Length', '0'); self.end_headers()

    def log_message(self, *a):
        pass


def main() -> int:
    ap = argparse.ArgumentParser(); ap.add_argument('--app', required=True); ap.add_argument('--out', required=True)
    ap.add_argument('--desktop', choices=('hidden', 'visible'), default='hidden')
    a = ap.parse_args()
    src, out = Path(a.app).resolve(), Path(a.out).resolve()
    shutil.rmtree(out, ignore_errors=True); out.mkdir(parents=True)
    work = out / 'work'; work.mkdir()
    uia = work / 'uia.ps1'; uia.write_text(hd.UIA, encoding='utf-8')
    dump = work / 'uia-dump.ps1'; dump.write_text(UIA_DUMP, encoding='utf-8')
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Fixture); srv.daemon_threads = True; base = f'http://127.0.0.1:{srv.server_port}'
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    desk = hd.Desk(a.desktop == 'hidden')
    res = {'checks': {}, 'failures': [], 'observed': {}}

    def check(name, ok, **seen):
        res['checks'][name] = {'ok': bool(ok), **seen}
        if not ok:
            res['failures'].append(name)
        print(('ok   ' if ok else 'FAIL ') + name + ' ' + json.dumps(seen, ensure_ascii=False, default=str)[:2000], flush=True)

    def observe(name, **seen):
        res['observed'][name] = seen
        print('seen ' + name + ' ' + json.dumps(seen, ensure_ascii=False, default=str)[:2000], flush=True)

    def ps(script: Path, args: str, tag: str):
        o = work / f'{tag}.txt'
        cmd = f'powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "{script}" {args} -Out "{o}"'
        pi = desk.start(None, cmd, str(work), flags=0x08000000)   # CREATE_NO_WINDOW, on the test's desktop
        k32.WaitForSingleObject(pi.hProcess, 120000); k32.CloseHandle(pi.hProcess); k32.CloseHandle(pi.hThread)
        try:
            return o.read_text(encoding='utf-8-sig').strip()
        except OSError:
            return 'no output'

    def modal_of(pid):
        hs = desk.run(lambda: [h for h in hd.windows_of(pid, 'BrowserModalDialog') if u32.IsWindowVisible(h)]) or []
        return hs[0] if hs else None

    def row(model):
        line = next((l for l in model.splitlines() if NAME in l), '')
        f = line.split('\t')
        return {'present': bool(line), 'state': f[0] if line else '', 'reason': f[5] if len(f) > 5 else ''}

    app = out / 'app'; app.mkdir()
    for f in ('browser.exe', 'WebView2Loader.dll', 'version.json'):
        if (src / f).exists():
            shutil.copy2(src / f, app / f)
    shutil.copytree(src / 'assets', app / 'assets')
    downloads = out / 'downloads'; downloads.mkdir()
    agent_lines = []
    try:
        # ---- 1. a download paused, then the window closed (one tab, « Ne plus demander » on)
        b = hd.Browser(app, base, downloads, desk)
        try:
            op = b.connect(lambda t: t.get('url', '') == base + '/page', 60)
            if not op or not dn.wait(lambda: 'NAVIGATION OK ' + base + '/page' in b.log(), 30):
                raise RuntimeError('the fixture page did not load')
            time.sleep(1); mark = len(b.log())
            dn.ev(op, "location.href='/slow'")
            started = dn.wait(lambda: f'DOWNLOAD started {NAME}' in b.log()[mark:], 20)
            time.sleep(2)
            pause = b.uia(uia, 'DownloadPause')
            paused = dn.wait(lambda: f'DOWNLOAD state=1 {NAME}' in b.log()[mark:], 10)
            check('download_paused', bool(started) and bool(paused), started=bool(started), pause=pause, paused=bool(paused))
            time.sleep(1)
            for h in desk.run(lambda: hd.windows_of(b.pid, 'LisiereBrowser')) or []:
                u32.PostMessageW(h, hd.WM_CLOSE, 0, 0)
            modal = dn.wait(lambda: modal_of(b.pid), 10)
            names = ps(dump, f'-Hwnd {modal}', 'dialog') if modal else ''
            alive = k32.WaitForSingleObject(b.pi.hProcess, 0) == 0x102   # WAIT_TIMEOUT: still running, waiting for the answer
            said = re.search(r'en pause sera annulé|paused download will be canceled', names or '') is not None   # QA 16/12 T2: the drawn sentence
            # The file's info line is drawn, not exposed to UI Automation (its name: tests/elements_integration_test.cpp).
            check('close_asks_with_a_paused_download', bool(modal) and alive and said,
                  dialog=bool(modal), window_still_open=alive, says_canceled=said, uia=(names or '').splitlines()[:20])
            confirm = ps(uia, f'-Hwnd {modal} -Id DialogCloseWindow', 'confirm') if modal else 'no dialog'
            exited = k32.WaitForSingleObject(b.pi.hProcess, 30000) == 0
            check('confirm_closes_the_window', exited, confirm=confirm)
            seg = b.log()[mark:]
            agent_lines += [l for l in b.log().splitlines() if dn.AGENT_ACTIVE.search(l)]
            left = b.finish()
            after_exit = row(b.model())
            files = sorted(p.name for p in downloads.iterdir())
            observe('after_exit', row=after_exit, download_folder=files, processes_left_at_drain=left,
                    log=[l for l in seg.splitlines() if l.startswith(('DOWNLOAD', 'TABS'))][-12:])
            # QA 16/12 Téléchargements 2: the cancelled row stays, « Coupé à la fermeture », written at the close.
            check('kept_as_stopped_on_close', after_exit['present'] and after_exit['state'] == 'F' and after_exit['reason'].startswith('@download_error_stopped_on_close'),
                  row=after_exit)
        except Exception:
            b.close(); raise
        # ---- 2. the next start on the same profile: what the row becomes
        b = hd.Browser(app, base, downloads, desk)
        try:
            op = b.connect(lambda t: t.get('url', '') == base + '/page', 60)
            loaded = bool(op) and bool(dn.wait(lambda: 'NAVIGATION OK ' + base + '/page' in b.log(), 30))
            time.sleep(3)
            again = row(b.model())
            observe('next_start', loaded=loaded, row=again, download_folder=sorted(p.name for p in downloads.iterdir()),
                    log=[l for l in b.log().splitlines() if l.startswith('DOWNLOAD')][-12:])
            check('still_listed_after_restart', again['present'] and again['state'] == 'F', row=again)
            agent_lines += [l for l in b.log().splitlines() if dn.AGENT_ACTIVE.search(l)]
        finally:
            b.close()
        check('no_agent_found_or_started', not agent_lines, lines=agent_lines[:5])
    finally:
        srv.shutdown()
    (out / 'result.json').write_text(json.dumps(res, indent=1, ensure_ascii=False), encoding='utf-8')
    n, bad = len(res['checks']), len(res['failures'])
    print(f'{"FAIL" if bad else "PASS"} paused close e2e: {n - bad}/{n} checks' + (f' (failed: {", ".join(res["failures"])})' if bad else ''), flush=True)
    hygiene.tidy(out, failed=bool(bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
