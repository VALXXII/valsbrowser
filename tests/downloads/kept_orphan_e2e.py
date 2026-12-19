"""Copies kept aside without a row (QA 16/12 Téléchargements N1, review 1c): the start brings their row back, once. Real
browser, real engine, local server only.

    python tests/downloads/kept_orphan_e2e.py --app <built app dir> --out <dir under the repo's build/> [--desktop hidden|visible]

  1. two windows: a copy in <app>/kept-downloads/aside with its note, no row naming it; two window processes of the same
     profile start together (the second started right after the first): each may build the row, the list file ends with
     exactly one row for that copy (« Gardé à part · retiré », at the place its note gives, no address);
  2. unreadable list: the list file is in a format this build does not read, holding another window's kept-aside row for a
     second copy. The start touches nothing (the copy stays, no row made); « Effacer les données » (all, the real
     ClearLocalTraces through --workspace-test's « qa clear-downloads ») writes a readable list; the copy is still there;
     after a restart its row is back;
  3. no agent found or started (guard), nothing left running.

Isolation as tests/downloads/kept_aside_e2e.py: a throwaway copy of the app and its profile, a sealed environment with the
agent guard (proven before each launch), every process in a job object and stopped through it only, files only under <out>.
"""
import argparse, http.server, importlib.util, json, shutil, sys, threading, time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / 'tests' / 'hygiene')); import hygiene  # noqa: E402,F401
_spec = importlib.util.spec_from_file_location('retry_more_e2e', HERE / 'retry_more_e2e.py')
rm = importlib.util.module_from_spec(_spec); _spec.loader.exec_module(rm)
hd, dn, k32, u32 = rm.hd, rm.dn, rm.k32, rm.u32

QA_COPYDATA = 0x464F5250   # « PROF »: the window protocol's « qa ... » commands, --workspace-test only
TWO, UNREAD = 'devis-toiture.pdf', 'plan-maison.pdf'
KEPT_LOG = 'a copy without a row got its row back: '


def main() -> int:
    ap = argparse.ArgumentParser(); ap.add_argument('--app', required=True); ap.add_argument('--out', required=True)
    ap.add_argument('--desktop', choices=('hidden', 'visible'), default='hidden')
    a = ap.parse_args()
    src, out = Path(a.app).resolve(), Path(a.out).resolve()
    shutil.rmtree(out, ignore_errors=True); out.mkdir(parents=True)
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), rm.Fixture); srv.daemon_threads = True; base = f'http://127.0.0.1:{srv.server_port}'
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    desk = hd.Desk(a.desktop == 'hidden')
    res = {'checks': {}, 'failures': []}
    agent_lines = []

    def check(name, ok, **seen):
        res['checks'][name] = {'ok': bool(ok), **seen}
        if not ok:
            res['failures'].append(name)
        print(('ok   ' if ok else 'FAIL ') + name + ' ' + json.dumps(seen, ensure_ascii=False, default=str)[:2500], flush=True)

    def fresh(name):
        app = out / name / 'app'; app.mkdir(parents=True)
        for f in ('browser.exe', 'WebView2Loader.dll', 'version.json'):
            if (src / f).exists():
                shutil.copy2(src / f, app / f)
        shutil.copytree(src / 'assets', app / 'assets')
        for sub in ('Desktop', 'Documents', 'Downloads'):
            (app / 'home' / sub).mkdir(parents=True, exist_ok=True)
        folder = out / name / 'Telechargements'; folder.mkdir()
        aside = app / 'kept-downloads' / 'aside'; aside.mkdir(parents=True)
        return app, folder, aside

    def orphan(aside, folder, name, number):
        copy = aside / f'4244-{number}-{name}'; copy.write_bytes(b'%PDF-1.4 kept aside ' + bytes(range(256)) * 16)
        (aside / f'4244-{number}-{name}.path').write_bytes(str(folder / name).encode('utf-8'))
        return copy

    def launch(app, folder):
        guard = dn.guarded_env(hd.sealed_env(app, '', dn.free_port(), None), app)   # SAFETY proven before each launch
        if guard.get('BROWSER_ANNOTATIONS_TEST') != '1':
            raise SystemExit('agent guard missing: nothing started')
        return hd.Browser(app, base, folder, desk, browser_args='--workspace-test')

    def loaded(b):
        op = b.connect(lambda t: t.get('url', '') == base + '/page', 60)
        if not op or not dn.wait(lambda: 'NAVIGATION OK ' + base + '/page' in b.log(), 30):
            raise RuntimeError('the fixture page did not load')
        return op

    def on_disk(app):
        try:
            return [l.split('\t') for l in (app / 'downloads').read_text(encoding='utf-8').splitlines()[1:] if l]
        except OSError:
            return []

    def qa(b, text):
        class CDS(hd.ctypes.Structure):
            _fields_ = [('dwData', hd.ctypes.c_size_t), ('cbData', hd.W.DWORD), ('lpData', hd.ctypes.c_void_p)]

        def send():
            h = next(iter(hd.windows_of(b.pid, 'LisiereBrowser')), None)
            if not h:
                return 0
            buf = hd.ctypes.create_unicode_buffer(text); cds = CDS(QA_COPYDATA, hd.ctypes.sizeof(buf), hd.ctypes.cast(buf, hd.ctypes.c_void_p))
            r = hd.ctypes.c_size_t(); u32.SendMessageTimeoutW(h, 0x4A, 0, hd.ctypes.byref(cds), 2, 8000, hd.ctypes.byref(r)); return r.value
        return desk.run(send)

    def agents(b):
        agent_lines.extend(l for l in b.log().splitlines() if dn.AGENT_ACTIVE.search(l))

    # ---- 1. two windows starting together, one orphan copy: one row
    app, folder, aside = fresh('two-windows')
    copy = orphan(aside, folder, TWO, 21)
    (app / 'downloads').write_text('browser-downloads 2\n', encoding='utf-8', newline='\n')
    b = launch(app, folder); second = None
    try:
        second = b.open_window()   # right after the first: both start together
        loaded(b)
        dn.wait(lambda: sum(KEPT_LOG + TWO in l for l in b.log().splitlines()) >= 1, 20)
        time.sleep(4)   # both windows past their start and their first saves
        rows_live = [r for r in on_disk(app) if r[7:8] == [str(copy)]]
        b.close_window(second); time.sleep(1)
        rows = [r for r in on_disk(app) if r[7:8] == [str(copy)]]
        adopted = sum(KEPT_LOG + TWO in l for l in b.log().splitlines())
        check('two_windows_starting_together_make_one_row', len(rows_live) == 1 and len(rows) == 1 and rows[0][:1] == ['F'] and rows[0][3:6] == [str(folder / TWO), '', '@download_kept_removed#KEEP_REMOVED']
              and copy.exists() and adopted >= 1, rows=rows, while_open=len(rows_live), adopted_by=adopted)
    except Exception as e:   # noqa: BLE001 - reported as a failure
        check('two_windows_harness', False, error=repr(e))
    finally:
        agents(b); b.close()
        if second:
            k32.CloseHandle(second.hProcess); k32.CloseHandle(second.hThread)

    # ---- 2. an unreadable list holding another window's kept-aside row: erase all, then the row comes back at the next start
    app, folder, aside = fresh('unreadable-list')
    copy = orphan(aside, folder, UNREAD, 22)
    now = int(time.time() * 1000)
    row = ['F', '4096', str(now - 60000), str(folder / UNREAD), 'https://exemple.test/plan-maison.pdf', '@download_kept_removed#KEEP_REMOVED', '', str(copy)]
    (app / 'downloads').write_text('browser-downloads 9\n' + '\t'.join(row) + '\n', encoding='utf-8', newline='\n')   # a format this build does not read
    b = launch(app, folder)
    try:
        loaded(b); time.sleep(2)
        untouched = (app / 'downloads').read_text(encoding='utf-8').startswith('browser-downloads 9\n') and copy.exists() and not any(KEPT_LOG + UNREAD in l for l in b.log().splitlines())
        answered = qa(b, 'qa clear-downloads all'); time.sleep(1.5)
        after_erase = on_disk(app); readable = (app / 'downloads').read_text(encoding='utf-8').startswith('browser-downloads 2\n')
        check('unreadable_list_start_touches_nothing_erase_keeps_the_copy', untouched and answered == 1 and readable and copy.exists(),
              untouched=untouched, answered=answered, readable=readable, rows=after_erase)
        agents(b); b.close()
        b = launch(app, folder)
        loaded(b); time.sleep(2)
        back = [r for r in on_disk(app) if r[7:8] == [str(copy)]]
        check('after_the_erase_the_next_start_brings_its_row_back', len(back) == 1 and back[0][3:4] == [str(folder / UNREAD)] and back[0][4:5] == ['']
              and back[0][5:6] == ['@download_kept_removed#KEEP_REMOVED'] and copy.exists() and any(KEPT_LOG + UNREAD in l for l in b.log().splitlines()), rows=back)
    except Exception as e:   # noqa: BLE001 - reported as a failure
        check('unreadable_list_harness', False, error=repr(e))
    finally:
        agents(b); b.close()
        srv.shutdown()

    check('no_agent_found_or_started', not agent_lines, lines=agent_lines[:5])
    (out / 'result.json').write_text(json.dumps(res, indent=1, ensure_ascii=False), encoding='utf-8')
    n, bad = len(res['checks']), len(res['failures'])
    print(f'{n - bad}/{n} checks passed' + (f'; failed: {", ".join(res["failures"])}' if bad else ''))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
