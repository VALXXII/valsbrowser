"""« Réessayer » from the saved address (QA 16/12 Téléchargements 1): real browser, real engine, local server only.

    python tests/downloads/retry_e2e.py --app <built app dir> --out <dir under the repo's build/> [--desktop hidden|visible]

One fresh window and profile per case, downloads from a local fixture server, each cancelled while it runs, then « Réessayer » (UI Automation):
  1. an attachment: Réessayer invoked twice at once starts ONE new download from the address, in the same folder under the
     same name, on the same row (one row in the list, completed);
  2. a PDF the server shows inline (the original came from a link with the download attribute): the retry still saves it
     (the hidden view's link with the download attribute), never shows it;
  3. an expired link (the server now answers a sign-in page): no file saved, the row says « Refusé par le site »;
  4. a slow site: right after the click the row is in progress with only ×, saved meanwhile as « Coupé à la fermeture »;
     × brings « Annulé » back and the late answer starts nothing; the site sees only its origin as Referer;
  5. the window closed while the site has not answered: « Coupé à la fermeture », no file;
  6. no temporary file left, no agent found or started (guard), nothing left running.

Isolation as tests/downloads/held_download_e2e.py (whose helpers it uses): a throwaway copy of the app with its own profile,
a sealed environment with the agent guard (BROWSER_ANNOTATIONS_TEST=1, no agent reachable, AgentQuietWatch), a never-displayed
desktop by default, every process in a job object and stopped through it only, downloads in <out>/downloads only.
"""
from __future__ import annotations
import argparse, http.server, importlib.util, json, shutil, sys, threading, time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / 'tests' / 'hygiene')); import hygiene  # noqa: E402,F401
_spec = importlib.util.spec_from_file_location('held_download_e2e', HERE / 'held_download_e2e.py')
hd = importlib.util.module_from_spec(_spec); _spec.loader.exec_module(hd)
dn, k32, u32 = hd.dn, hd.k32, hd.u32

SIZE = 8 << 20
CHUNK = b'\x5a' * (64 << 10)
SLOW = {'value': True}          # the first answer of each address runs slowly (cancelled while it runs)
EXPIRED = {'value': False}      # /expiring.zip answers a sign-in page once set
HOLD = {'value': False}         # /hold.zip waits 15 s before answering once set (a slow site)
HITS = {}
REFERERS = {}                   # path -> the Referer of each request


class Fixture(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def body(self, ctype, data, disposition=None):
        self.send_response(200); self.send_header('Content-Type', ctype); self.send_header('Content-Length', str(len(data)))
        if disposition:
            self.send_header('Content-Disposition', disposition)
        self.send_header('Cache-Control', 'no-store'); self.end_headers(); self.wfile.write(data)

    def stream(self, ctype, disposition=None):
        self.send_response(200); self.send_header('Content-Type', ctype); self.send_header('Content-Length', str(SIZE))
        if disposition:
            self.send_header('Content-Disposition', disposition)
        self.send_header('Cache-Control', 'no-store'); self.end_headers()
        slow = SLOW['value']
        try:
            for _ in range(SIZE // len(CHUNK)):
                self.wfile.write(CHUNK); self.wfile.flush()
                if slow:
                    time.sleep(.1)
        except OSError:
            pass

    def do_GET(self):
        path = self.path.split('?')[0]
        HITS[path] = HITS.get(path, 0) + 1
        REFERERS.setdefault(path, []).append(self.headers.get('Referer'))
        if path == '/page':
            return self.body('text/html; charset=utf-8', b'<!doctype html><title>OPENER</title><a id="pdf" href="/invoice.pdf" download>invoice</a>')
        if path == '/report.bin':
            return self.stream('application/octet-stream', 'attachment; filename="report.bin"')
        if path == '/invoice.pdf':   # shown inline by the server: only the download attribute saves it
            return self.stream('application/pdf')
        if path in ('/hold.zip', '/hold2.zip'):
            if HOLD['value']:
                time.sleep(15)
            return self.stream('application/zip', f'attachment; filename="{path[1:]}"')
        if path == '/expiring.zip':
            if EXPIRED['value']:
                return self.body('text/html; charset=utf-8', b'<!doctype html><title>Sign in</title><form>sign in</form>')
            return self.stream('application/zip', 'attachment; filename="expiring.zip"')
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
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Fixture); srv.daemon_threads = True; base = f'http://127.0.0.1:{srv.server_port}'
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    desk = hd.Desk(a.desktop == 'hidden')
    res = {'checks': {}, 'failures': [], 'observed': {}}

    def check(name, ok, **seen):
        res['checks'][name] = {'ok': bool(ok), **seen}
        if not ok:
            res['failures'].append(name)
        print(('ok   ' if ok else 'FAIL ') + name + ' ' + json.dumps(seen, ensure_ascii=False, default=str)[:2000], flush=True)

    def rows(model, name):
        return [l.split('\t') for l in model.splitlines() if l.split('\t')[3:4] and l.split('\t')[3].endswith('\\' + name)]

    downloads = out / 'downloads'; downloads.mkdir()
    agent_lines = []

    def uia_on(hwnd, automation_id):
        o = work / f'uia-{time.monotonic_ns()}.txt'
        cmd = f'powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "{uia}" -Hwnd {hwnd} -Id {automation_id} -Out "{o}"'
        pi = desk.start(None, cmd, str(work), flags=0x08000000)
        k32.WaitForSingleObject(pi.hProcess, 120000); k32.CloseHandle(pi.hProcess); k32.CloseHandle(pi.hThread)
        try:
            return o.read_text(encoding='utf-8-sig').strip()
        except OSError:
            return 'no output'

    def session(scenario):
        """One browser and one fresh profile per scenario, one after the other: the engine asks before a tab's second
        automatic download (its « several files » question), and an earlier session's engine can still be closing."""
        app = out / ('app-' + scenario.__name__); app.mkdir()
        for f in ('browser.exe', 'WebView2Loader.dll', 'version.json'):
            if (src / f).exists():
                shutil.copy2(src / f, app / f)
        shutil.copytree(src / 'assets', app / 'assets')
        b = hd.Browser(app, base, downloads, desk)
        try:
            op = b.connect(lambda t: t.get('url', '') == base + '/page', 60)
            if not op or not dn.wait(lambda: 'NAVIGATION OK ' + base + '/page' in b.log(), 30):
                raise RuntimeError('the fixture page did not load')
            time.sleep(1)
            scenario(b, op)
            agent_lines.extend(l for l in b.log().splitlines() if dn.AGENT_ACTIVE.search(l))
        finally:
            if not getattr(b, 'closed_by_test', False):
                b.close()

    def cancelled(b, op, start_js, name):
        """A download started by the page, cancelled while it runs (the slow first answer)."""
        SLOW['value'] = True; HOLD['value'] = False; mark = len(b.log())
        dn.ev(op, start_js)
        started = dn.wait(lambda: f'DOWNLOAD started {name}' in b.log()[mark:], 20)
        time.sleep(1.5)
        cancel = b.uia(uia, 'DownloadCancel')
        stopped = dn.wait(lambda: f'DOWNLOAD state=4 {name}' in b.log()[mark:], 15)
        return bool(started), cancel, bool(stopped)

    def attachment(b, op):   # 1. an attachment, Réessayer twice at once
        started, cancel, stopped = cancelled(b, op, f"location.href='{base}/report.bin'", 'report.bin')
        SLOW['value'] = False; mark = len(b.log())
        retry = b.uia(uia, 'DownloadRetry', times=2)
        done = dn.wait(lambda: 'DOWNLOAD state=2 report.bin' in b.log()[mark:], 40)
        time.sleep(2)
        seg = b.log()[mark:]
        listed = rows(b.model(), 'report.bin')
        file = downloads / 'report.bin'
        check('retry_restarts_from_the_address', started and stopped and bool(done) and file.exists() and file.stat().st_size == SIZE,
              cancel=cancel, retry=retry, size=file.stat().st_size if file.exists() else None,
              log=[l for l in seg.splitlines() if l.startswith('DOWNLOAD')][-10:])
        refs = REFERERS.get('/report.bin', [])
        check('referer_is_the_origin_only', len(refs) >= 2 and refs[-1] == base + '/' and 'browser-retry' not in str(refs),
              referers=refs)   # review of #206, point 4: never our page's path nor the process number
        check('two_clicks_one_download_same_row', seg.count('DOWNLOAD retry from its address: report.bin') == 1 and len(listed) == 1
              and listed[0][0] == 'C' and not (downloads / 'report (1).bin').exists(),
              retries=seg.count('DOWNLOAD retry from its address'), rows=[r[:2] for r in listed], files=sorted(p.name for p in downloads.iterdir()))

    def inline_pdf(b, op):   # 2. a PDF the server shows inline: saved, never shown
        started, cancel, stopped = cancelled(b, op, "document.getElementById('pdf').click()", 'invoice.pdf')
        SLOW['value'] = False; mark = len(b.log())
        retry = b.uia(uia, 'DownloadRetry')
        done = dn.wait(lambda: 'DOWNLOAD state=2 invoice.pdf' in b.log()[mark:], 40)
        time.sleep(1)
        pdf = downloads / 'invoice.pdf'
        check('inline_pdf_saved_by_the_retry', started and stopped and bool(done) and pdf.exists() and pdf.stat().st_size == SIZE,
              cancel=cancel, retry=retry, log=[l for l in b.log()[mark:].splitlines() if l.startswith('DOWNLOAD')][-10:])

    def expired(b, op):   # 3. an expired link: a sign-in page instead of the file
        started, cancel, stopped = cancelled(b, op, f"location.href='{base}/expiring.zip'", 'expiring.zip')
        EXPIRED['value'] = True; mark = len(b.log())
        retry = b.uia(uia, 'DownloadRetry')
        failed = dn.wait(lambda: 'retry refused' in b.log()[mark:] or 'retry failed' in b.log()[mark:], 40)
        time.sleep(2)
        listed = rows(b.model(), 'expiring.zip')
        check('expired_link_says_refused_saves_nothing', started and stopped and bool(failed) and len(listed) == 1 and listed[0][0] == 'F'
              and listed[0][5].startswith('@download_error_server') and not (downloads / 'expiring.zip').exists(),
              started=started, cancel=cancel, stopped=stopped, retry=retry, rows=[r[:1] + r[5:6] for r in listed], files=sorted(p.name for p in downloads.iterdir()),
              log=[l for l in b.log()[mark:].splitlines() if l.startswith('DOWNLOAD')][-10:])

    def slow_site(b, op):   # 4. a slow site: the row is in progress at once, × brings « Annulé » back, nothing comes later
        started, cancel, stopped = cancelled(b, op, f"location.href='{base}/hold.zip'", 'hold.zip')
        HOLD['value'] = True; SLOW['value'] = False; mark = len(b.log())
        retry = b.uia(uia, 'DownloadRetry')
        time.sleep(1.5)
        saved = rows(b.model(), 'hold.zip')
        only_cancel = b.uia(uia, 'DownloadRetry', probe=True) == 'missing' and b.uia(uia, 'DownloadPause', probe=True) == 'missing'
        x = b.uia(uia, 'DownloadCancel')
        back = dn.wait(lambda: 'DOWNLOAD retry cancelled: hold.zip' in b.log()[mark:], 10)
        time.sleep(1)
        listed = rows(b.model(), 'hold.zip')
        check('retry_in_progress_at_once_with_only_cancel', bool(started and stopped) and only_cancel and x.startswith('invoked:') and bool(back),
              retry=retry, only_cancel=only_cancel, cancel=x)
        check('waiting_row_saved_as_stopped_on_close', len(saved) == 1 and saved[0][0] == 'F' and saved[0][5].startswith('@download_error_stopped_on_close'),
              saved=[r[:1] + r[5:6] for r in saved])
        time.sleep(16)   # the site answers after all: nothing starts
        seg = b.log()[mark:]
        check('cancel_while_waiting_back_to_cancelled', len(listed) == 1 and listed[0][0] == 'X' and 'DOWNLOAD started hold.zip' not in seg
              and 'DOWNLOAD retry: a late answer refused' in seg and not (downloads / 'hold.zip').exists()
              and not (b.app / 'home' / 'Downloads' / 'hold.zip').exists(),   # nor saved by the engine on its own
              rows=[r[:1] + r[5:6] for r in rows(b.model(), 'hold.zip')], log=[l for l in seg.splitlines() if l.startswith('DOWNLOAD')][-8:])

    def close_while_waiting(b, op):   # 5. the window closed while the site has not answered: « Coupé à la fermeture »
        started, cancel, stopped = cancelled(b, op, f"location.href='{base}/hold2.zip'", 'hold2.zip')
        HOLD['value'] = True; SLOW['value'] = False; mark = len(b.log())
        retry = b.uia(uia, 'DownloadRetry'); time.sleep(1.5)
        for h in desk.run(lambda: hd.windows_of(b.pid, 'LisiereBrowser')) or []:
            u32.PostMessageW(h, hd.WM_CLOSE, 0, 0)
        modal = dn.wait(lambda: next(iter(desk.run(lambda: [h for h in hd.windows_of(b.pid, 'BrowserModalDialog') if u32.IsWindowVisible(h)]) or []), None), 10)
        confirm = uia_on(modal, 'DialogCloseWindow') if modal else 'no dialog'
        exited = k32.WaitForSingleObject(b.pi.hProcess, 30000) == 0
        seg = b.log()[mark:]
        b.finish(); b.closed_by_test = True
        listed = rows(b.model(), 'hold2.zip')
        time.sleep(16)
        check('close_while_waiting_leaves_stopped_on_close', bool(started and stopped) and exited and len(listed) == 1 and listed[0][0] == 'F'
              and listed[0][5].startswith('@download_error_stopped_on_close') and not (downloads / 'hold2.zip').exists(),
              retry=retry, confirm=confirm, exited=exited, rows=[r[:1] + r[5:6] for r in listed], log=[l for l in seg.splitlines() if l.startswith('DOWNLOAD')][-8:])

    try:
        for scenario in (attachment, inline_pdf, expired, slow_site, close_while_waiting):
            session(scenario)
    finally:
        srv.shutdown()
    left = sorted(p.name for p in downloads.iterdir() if p.suffix.lower() in ('.tmp', '.crdownload', '.partial'))
    check('nothing_left_behind_after_close', not left, left=left, files=sorted(p.name for p in downloads.iterdir()))
    check('no_agent_found_or_started', not agent_lines, lines=agent_lines[:5])
    res['observed']['server_hits'] = HITS
    (out / 'result.json').write_text(json.dumps(res, indent=1, ensure_ascii=False), encoding='utf-8')
    n, bad = len(res['checks']), len(res['failures'])
    print(f'{n - bad}/{n} checks passed' + (f'; failed: {", ".join(res["failures"])}' if bad else ''))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
