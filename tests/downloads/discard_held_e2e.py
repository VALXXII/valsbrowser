"""« Supprimer » on a held download while another program holds its file. Real browser, real engine, local server only.

    python tests/downloads/discard_held_e2e.py --app <built app dir> --out <dir under build/> [--only free,let,...] [--repeat 1]
           [--base-exe <a program>] [--desktop hidden|visible]

The test is that other program: it opens the file without allowing its removal, just before the click. Cases:
  - free: nobody holds it: gone;
  - let: let go at least 1 s after Browser's first try (2.5 s or more after the click): gone soon after;
  - end: held 20 s, longer than Browser tries (15 s): the file stays, whole, the log says so, with why, and so does a notice
    (its name and its reason), once, with « Réessayer »;
  - again: « Réessayer » while it is still held: the notice leaves and comes back only once those tries have failed too; let
    go, « Réessayer » again: the file goes, no notice;
  - two: two files held at the same time: a notice for each; « Réessayer » on one removes that one only;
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
CASES = ('free', 'let', 'end', 'again', 'two', 'replaced', 'closed')
TRIES_S = 15   # src/discard-file.h LimitMs


def hold(path):
    """The file open for reading, its removal not allowed."""
    k32.CreateFileW.restype = W.HANDLE; k32.CreateFileW.argtypes = [W.LPCWSTR, W.DWORD, W.DWORD, ctypes.c_void_p, W.DWORD, W.DWORD, W.HANDLE]
    h = k32.CreateFileW(str(path), 0x80000000, 3, None, 3, 0, None)
    if h in (None, W.HANDLE(-1).value):
        raise OSError(f'the file could not be held: {ctypes.get_last_error()}')
    return h


# Every element of a notice as « id|name|help », and with -Press the one whose id ends so is pressed.
NOTICE = r'''param([int]$Hwnd, [string]$Press = '', [string]$Out)
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
$r = ''
try {
  $root = [System.Windows.Automation.AutomationElement]::FromHandle([IntPtr]$Hwnd)
  foreach ($e in $root.FindAll([System.Windows.Automation.TreeScope]::Subtree, [System.Windows.Automation.Condition]::TrueCondition)) {
    $r += $e.Current.AutomationId + '|' + $e.Current.Name + '|' + $e.Current.HelpText + "`n"; $p = $null
    if ($Press -and $e.Current.AutomationId.EndsWith($Press) -and $e.TryGetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern, [ref]$p)) { $p.Invoke(); $r += "pressed`n"; break }   # the notice closes: none of its other elements can be read any more
  }
} catch { $r += 'error: ' + $_.Exception.Message }
[System.IO.File]::WriteAllText($Out, $r)
'''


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
    uia = work / 'uia.ps1'; uia.write_text(hd.UIA, encoding='utf-8'); script = work / 'notice.ps1'; script.write_text(NOTICE, encoding='utf-8')
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), hd.Fixture); srv.handle_error = lambda *x: None; base = f'http://127.0.0.1:{srv.server_port}'
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    desk = hd.Desk(a.desktop == 'hidden'); report, bad = {}, []

    def notices(b):
        """The notices on screen: their windows, bottom first or not."""
        return desk.run(lambda: [h for h in hd.windows_of(b.pid, 'LisiereContextToast') if u32.IsWindowVisible(h)]) or []

    def read(h, press=''):
        o = work / f'notice-{time.monotonic_ns()}.txt'
        pi = desk.start(None, f'powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "{script}" -Hwnd {h} -Out "{o}"' + (f' -Press {press}' if press else ''), str(work), flags=0x08000000)
        k32.WaitForSingleObject(pi.hProcess, 60000); k32.CloseHandle(pi.hProcess); k32.CloseHandle(pi.hThread)
        return o.read_text(encoding='utf-8-sig') if o.exists() else 'no output'

    def says(text, name):   # (the system's language: the sealed profile follows it)
        return name in text and (('Impossible de supprimer' in text and 'Un autre programme l’utilise. Fermez-le, puis réessayez.' in text and 'Action|Réessayer' in text)
                                 or ('can’t be deleted' in text and 'Another program is using it. Close that program, then try again.' in text and 'Action|Try again' in text))

    def one(case, n):
        tag = f'{case}-{n}'; name = f'discard-{tag}.exe'; other, h2 = f'discard-{tag}-second.exe', None; body = Path(a.base_exe).read_bytes() + os.urandom(64) if a.base_exe else hd.fresh_exe(work, f'discard_{case}_{n}')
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
                time.sleep(max(0, 20 - (time.monotonic() - clicked))); r['file_whole'] = whole(body)
                shown = notices(b); text = read(shown[0]) if shown else ''; seen['notice'] = text; r['one_notice'] = len(shown) == 1; r['notice_says_which_and_why'] = says(text, name)
                r['said_once'] = b.log().count('DOWNLOAD notice: ') == 1
            if case == 'again':
                r['notice'] = bool(dn.wait(lambda: notices(b), TRIES_S + 6, .05)); first = notices(b)
                r['pressed'] = bool(first) and 'pressed' in read(first[0], 'Action'); r['notice_leaves'] = bool(dn.wait(lambda: not notices(b), 3, .05)); t = time.monotonic()
                r['notice_comes_back'] = bool(dn.wait(lambda: notices(b), TRIES_S + 6, .05)); seen['back_after_ms'] = round((time.monotonic() - t) * 1000)
                r['only_once_it_failed_again'] = seen['back_after_ms'] > (TRIES_S - 4) * 1000 and b.log().count('could not be removed, it stays') == 2; r['still_whole'] = whole(body)
                k32.CloseHandle(h); h = None; second = notices(b); r['pressed_again'] = bool(second) and 'pressed' in read(second[0], 'Action')
                r['file_gone'] = bool(dn.wait(lambda: not target.exists(), 5, .05)); time.sleep(3); r['no_notice_left'] = not notices(b)
            if case == 'two':
                # the page asks again from itself: a second download without a click is asked about by the engine (another subject)
                op.call('Page.navigate', {'url': base + '/page'}); time.sleep(1.5); hd.FILES[other] = (body[:-1] + b'2', other); dn.ev(op, f"location.href='{base}/{other}'")
                r['second_held'] = bool(dn.wait(lambda: b.log().count('DOWNLOAD held by the engine') == 2, 40)); h2 = hold(dl / other)
                r['second_clicked'] = b.uia(uia, 'DownloadDiscard').startswith('invoked'); r['two_notices'] = bool(dn.wait(lambda: len(notices(b)) == 2, 2 * TRIES_S + 10, .05))
                texts = {w: read(w) for w in notices(b)}; seen['notices'] = list(texts.values()); r['each_says_which_and_why'] = sorted(k for t in texts.values() for k in (name, other) if says(t, k)) == sorted((name, other))
                mine = [w for w, t in texts.items() if other in t]; k32.CloseHandle(h2); h2 = None
                r['pressed'] = bool(mine) and 'pressed' in read(mine[0], 'Action'); r['that_one_gone'] = bool(dn.wait(lambda: not (dl / other).exists(), 5, .05)); time.sleep(1)
                r['the_other_whole'] = whole(body); left = [read(w) for w in notices(b)]; r['its_notice_stays'] = len(left) == 1 and says(left[0], name)
            if case == 'replaced':
                time.sleep(2.5); k32.CloseHandle(h); h = None; os.replace(spare, target)
                r['tries_over'] = bool(dn.wait(ended, 10, .05)); time.sleep(4); r['new_file_whole'] = whole(new); r['no_notice'] = not notices(b)
            if case == 'closed':
                time.sleep(2); t = time.monotonic()
                for w in desk.run(lambda: hd.windows_of(b.pid, 'LisiereBrowser')) or []:
                    u32.PostMessageW(w, hd.WM_CLOSE, 0, 0)
                r['window_gone_in_time'] = bool(dn.wait(lambda: not desk.run(lambda: [w for w in hd.windows_of(b.pid, 'LisiereBrowser') if u32.IsWindowVisible(w)]), 10, .02)); seen['window_gone_ms'] = round((time.monotonic() - t) * 1000)
                r['ended_before_the_tries_would'] = k32.WaitForSingleObject(b.pi.hProcess, 10000) == 0; seen['process_ended_ms'] = round((time.monotonic() - t) * 1000)
                r['file_whole'] = whole(body); seen['engine_ended'] = bool(dn.wait(lambda: not b.job.active(), 25)); k32.CloseHandle(h); h = None; time.sleep(1); seen['once_let_go'] = 'whole' if whole(body) else 'gone'
            time.sleep(1)
            if case in ('free', 'let'):
                r['no_notice'] = not notices(b)
            watch.close(); seen['row_seen'] = watch.rows; r['row_never_back'] = not any(there for _, there in watch.rows)
            if case != 'closed':
                seen['block_ms'] = watch.block_ms; r['window_answers'] = watch.block_ms < 1000
        finally:
            for x in (h, h2):
                if x:
                    k32.CloseHandle(x)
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
