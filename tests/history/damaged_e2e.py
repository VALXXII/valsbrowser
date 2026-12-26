"""A damaged history file, and one another program holds (ticket 255): real browser, real engine, local server only.

    python tests/history/damaged_e2e.py --app <built app dir> --out <dir under the repo's build/> [--only damaged,held] [--desktop hidden|visible]

  1. damaged: 40 pages, a line broken in the middle, the end cut. The start repairs it by itself: a healthy file, the readable
     pages all there, one exact copy beside it; the page opened is recorded; after a restart it is still there, the next one
     too, and no copy more. « Effacer les données » (the real ClearLocalTraces through --workspace-test's « qa
     clear-downloads all »): not one page left in any file of the profile named after the history, the copy gone, also after the exit;
  2. held: another program holds the healthy file from before the start. After 30 s the message « Historique non enregistré »,
     whole inside a window of 1044 x 768; the file as it was, no copy. Freed, « Réessayer »: the page is recorded with the old
     ones, the message goes. Held again until the close: the page opened waits beside, joined at the next start;
  3. no agent found or started (guard), no update check, nothing left running.

Isolation as tests/downloads/kept_orphan_e2e.py: a throwaway copy of the app and its profile, a sealed environment with the
agent guard (proven before each launch), every process in a job object and stopped through it only, files only under <out>.
"""
import argparse, ctypes, ctypes.wintypes as W, http.server, importlib.util, json, shutil, sys, threading, time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / 'tests' / 'hygiene')); import hygiene  # noqa: E402,F401
_spec = importlib.util.spec_from_file_location('held_download_e2e', ROOT / 'tests' / 'downloads' / 'held_download_e2e.py')
hd = importlib.util.module_from_spec(_spec); _spec.loader.exec_module(hd)
dn, k32, u32 = hd.dn, hd.k32, hd.u32
QA_COPYDATA = 0x464F5250   # « PROF »: the window protocol's « qa ... » commands, --workspace-test only
HEAD = b'browser-history 1\n'
TOAST = 'HistoryNotSavedToast'
NOT_DUE = f'browser-update-state 1\nnext-check {int(time.time()) + 20 * 3600}\n'


class Fixture(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def do_GET(self):
        name = self.path.strip('/')
        body = f'<!doctype html><title>Fixture {name}</title><p>{name}</p>'.encode() if name.startswith('page') else b''
        self.send_response(200 if body else 404); self.send_header('Content-Type', 'text/html; charset=utf-8'); self.send_header('Content-Length', str(len(body)))
        self.end_headers(); self.wfile.write(body)

    def log_message(self, *a):
        pass


def pages_of(data: bytes):
    """The addresses of a healthy file; None: not healthy."""
    if not data.startswith(HEAD) or not data.endswith(b'\n') or b'\0' in data:
        return None
    rows = [r.split(b'\t') for r in data[len(HEAD):].split(b'\n')[:-1]]
    return [r[2].decode() for r in rows] if all(len(r) == 4 and r[0].isdigit() and r[1].isdigit() for r in rows) else None


def main() -> int:
    ap = argparse.ArgumentParser(); ap.add_argument('--app', required=True); ap.add_argument('--out', required=True)
    ap.add_argument('--only', default=''); ap.add_argument('--desktop', choices=('hidden', 'visible'), default='hidden')
    a = ap.parse_args(); only = {n for n in a.only.split(',') if n}
    src, out = Path(a.app).resolve(), Path(a.out).resolve()
    shutil.rmtree(out, ignore_errors=True); out.mkdir(parents=True)
    uia = out / 'uia.ps1'; uia.write_text(hd.UIA, encoding='utf-8')
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Fixture); srv.daemon_threads = True; base = f'http://127.0.0.1:{srv.server_port}'
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    u32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    desk = hd.Desk(a.desktop == 'hidden'); res = {'checks': {}, 'failures': []}; agent_lines = []

    def check(name, ok, **seen):
        res['checks'][name] = {'ok': bool(ok), **seen}
        if not ok:
            res['failures'].append(name)
        print(('ok   ' if ok else 'FAIL ') + name + ' ' + json.dumps(seen, ensure_ascii=False, default=str)[:1500], flush=True)

    def fresh(name):
        app = out / name / 'app'; app.mkdir(parents=True)
        for f in ('browser.exe', 'WebView2Loader.dll', 'version.json'):
            if (src / f).exists():
                shutil.copy2(src / f, app / f)
        shutil.copytree(src / 'assets', app / 'assets')
        folder = out / name / 'Telechargements'; folder.mkdir()
        state = app / 'home' / 'AppData' / 'Local' / 'browser' / 'updates' / 'state'; state.parent.mkdir(parents=True)
        state.write_text(NOT_DUE, encoding='utf-8', newline='\n')   # the update check is not due: no request leaves the computer
        return app, folder

    def launch(app, folder, page):
        guard = dn.guarded_env(hd.sealed_env(app, '', dn.free_port(), None), app)   # SAFETY proven before each launch
        if guard.get('BROWSER_ANNOTATIONS_TEST') != '1':
            raise SystemExit('agent guard missing: nothing started')
        log = app / 'prototype.log'; mark = len(log.read_bytes()) if log.exists() else 0
        b = hd.Browser(app, base, folder, desk, browser_args='--workspace-test')
        op = b.connect(lambda t: t.get('url', '') == base + '/page', 60)
        if not op:
            raise RuntimeError('the fixture page did not load')
        go(b, op, page); b.op, b.mark = op, mark; return b

    def go(b, op, page):
        dn.ev(op, f"location.href='{base}/{page}'")
        if not dn.wait(lambda: f'NAVIGATION OK {base}/{page}' in b.log(), 30):
            raise RuntimeError(page + ' did not load')
        time.sleep(1)

    def done(b):
        agent_lines.extend(l for l in b.log().splitlines() if dn.AGENT_ACTIVE.search(l)); b.close()

    def windows(b, cls):
        return desk.run(lambda: [h for h in hd.windows_of(b.pid, cls) if u32.IsWindowVisible(h)]) or []

    def rect(h):
        r = W.RECT(); u32.GetWindowRect(h, ctypes.byref(r)); return r.left, r.top, r.right, r.bottom

    def qa(b, text):
        class CDS(ctypes.Structure):
            _fields_ = [('dwData', ctypes.c_size_t), ('cbData', W.DWORD), ('lpData', ctypes.c_void_p)]

        def send():
            h = next(iter(hd.windows_of(b.pid, 'LisiereBrowser')), None)
            if not h:
                return 0
            buf = ctypes.create_unicode_buffer(text); cds = CDS(QA_COPYDATA, ctypes.sizeof(buf), ctypes.cast(buf, ctypes.c_void_p))
            r = ctypes.c_size_t(); u32.SendMessageTimeoutW(h, 0x4A, 0, ctypes.byref(cds), 2, 8000, ctypes.byref(r)); return r.value
        return desk.run(send)

    def ask(h, automation_id, probe):
        o = out / f'uia-{time.monotonic_ns()}.txt'
        pi = desk.start(None, f'powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "{uia}" -Hwnd {h} -Id {automation_id} -Out "{o}"' + (' -Probe' if probe else ''), str(out), flags=0x08000000)
        k32.WaitForSingleObject(pi.hProcess, 60000); k32.CloseHandle(pi.hProcess); k32.CloseHandle(pi.hThread)
        return o.read_text(encoding='utf-8-sig').strip() if o.exists() else 'no output'

    def beside(app):
        return sorted(p for p in app.iterdir() if p.name.startswith('history'))

    now = int(time.time() * 1000)
    good = HEAD + b''.join(b'%d\t%d\thttps://saved.example/p%d\tPage %d\n' % (1 + i % 7, now - 86400000 + i * 1000, i, i) for i in range(40))
    old = lambda app: len([p for p in pages_of((app / 'history').read_bytes()) or [] if 'saved.example' in p])
    new = lambda app, page: f'{base}/{page}' in (pages_of((app / 'history').read_bytes()) or [])

    # ---- 1. damaged: repaired by itself, recorded again, erased with its copy
    if not only or 'damaged' in only:
        app, folder = fresh('damaged'); b = None
        broken = good.replace(b'\thttps://saved.example/p20\t', b'\t\xff\xfe\0\0')[:-15]   # p20 unreadable, p39 cut
        (app / 'history').write_bytes(broken)
        try:
            b = launch(app, folder, 'page-one')
            copies = [p for p in beside(app) if '.damaged-' in p.name]
            check('damaged_repaired_by_itself', old(app) == 38, readable=old(app), said=[l[-90:] for l in b.log().splitlines() if 'HISTORY' in l][:4])
            check('damaged_one_exact_copy', len(copies) == 1 and copies[0].read_bytes() == broken, copies=[p.name for p in copies])
            check('damaged_new_page_recorded', new(app, 'page-one'))
            done(b); b = None; b = launch(app, folder, 'page-two')
            again = [p for p in beside(app) if '.damaged-' in p.name]
            check('damaged_after_a_restart', old(app) == 38 and new(app, 'page-one') and new(app, 'page-two') and again == copies, old=old(app), files=[p.name for p in beside(app)])
            answered = qa(b, 'qa clear-downloads all'); time.sleep(1.5)
            left = {p.name: p.read_bytes().count(b'example/p') + p.read_bytes().count(b'/page-') for p in beside(app)}
            check('damaged_erased_with_its_copy', answered == 1 and not any(left.values()) and not any('.damaged-' in n for n in left), answered=answered, left=left)
            done(b); b = None
            left = {p.name: p.read_bytes().count(b'example/p') for p in beside(app)}
            check('damaged_nothing_back_after_the_exit', not any(left.values()) and not any('.damaged-' in n for n in left), left=left)
        except Exception as e:   # noqa: BLE001 - reported as a failure
            check('damaged_harness', False, error=repr(e))
        finally:
            if b:
                done(b)

    # ---- 2. held by another program
    def hold(app):
        h = k32.CreateFileW(str(app / 'history'), 0x80000000, 0, None, 3, 0, None)   # GENERIC_READ, nothing shared
        if h in (None, 0, W.HANDLE(-1).value):
            raise OSError('the test could not hold the file')
        return h

    if not only or 'held' in only:
        app, folder = fresh('held'); (app / 'history').write_bytes(good); b = None; held = None
        k32.CreateFileW.restype = W.HANDLE; k32.CreateFileW.argtypes = [W.LPCWSTR, W.DWORD, W.DWORD, ctypes.c_void_p, W.DWORD, W.DWORD, W.HANDLE]
        try:
            held = hold(app); b = launch(app, folder, 'page-one'); main_window = windows(b, 'LisiereBrowser')[0]
            desk.run(lambda: u32.SetWindowPos(W.HWND(main_window), None, 0, 0, 1044, 768, 0x14))
            toast = lambda: next((h for h in windows(b, 'LisiereContextToast') if ask(h, TOAST, True) == 'found'), None)
            t0 = time.monotonic(); dn.wait(lambda: windows(b, 'LisiereContextToast'), 45, .5); seen = toast()
            m, t = rect(main_window), rect(seen) if seen else None
            check('held_message_whole_in_a_small_window', seen and m[2] - m[0] == 1044 and m[0] <= t[0] and m[1] <= t[1] and t[2] <= m[2] and t[3] <= m[3], after_s=round(time.monotonic() - t0), window=m, toast=t)
            k32.CloseHandle(held); held = None
            check('held_file_untouched', (app / 'history').read_bytes() == good and len(beside(app)) == 1, files=[p.name for p in beside(app)])
            pressed = ask(seen, TOAST + 'Action', False) if seen else 'no message'; saved = dn.wait(lambda: new(app, 'page-one'), 5, .1)
            gone = dn.wait(lambda: not windows(b, 'LisiereContextToast'), 5, .1)
            check('held_then_try_again', pressed.startswith('invoked') and saved and old(app) == 40 and gone, pressed=pressed, old=old(app))
            held = hold(app); go(b, b.op, 'page-two'); done(b); b = None
            k32.CloseHandle(held); held = None
            files = [p.name for p in beside(app)]
            check('held_at_the_close_waits_beside', 'history.waiting' in files and not new(app, 'page-two'), files=files)
            b = launch(app, folder, 'page-three')
            check('held_joined_at_the_next_start', old(app) == 40 and all(new(app, p) for p in ('page-one', 'page-two', 'page-three')) and len(beside(app)) == 1, old=old(app), files=[p.name for p in beside(app)])
        except Exception as e:   # noqa: BLE001 - reported as a failure
            check('held_harness', False, error=repr(e))
        finally:
            if held:
                k32.CloseHandle(held)
            if b:
                done(b)

    srv.shutdown()
    states = [p.read_text(encoding='utf-8') for p in out.glob('*/app/home/AppData/Local/browser/updates/state')]
    check('no_update_check_made', states and all(t == NOT_DUE for t in states))
    check('no_agent_found_or_started', not agent_lines, lines=agent_lines[:5])
    (out / 'result.json').write_text(json.dumps(res, indent=1, ensure_ascii=False), encoding='utf-8')
    n, bad = len(res['checks']), len(res['failures'])
    print(f'{n - bad}/{n} checks passed' + (f'; failed: {", ".join(res["failures"])}' if bad else ''))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
