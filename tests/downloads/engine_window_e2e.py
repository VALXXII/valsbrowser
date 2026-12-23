"""The engine's own « Téléchargements » window never opens over Browser, whatever the download (#248): real browser, real
engine, local server only.

    python tests/downloads/engine_window_e2e.py --app <built app dir> --built <dir> --out <dir> [--only name,...] [--repeat 3] [--reduced]
           [--desktop visible|hidden]

One throwaway copy of the app per run (own profile, sealed home, agent guard: tests/downloads/held_download_e2e.py, whose
helpers it uses). Every 15 ms, the visible top-level windows of the ENGINE's processes of this test's job object are listed;
one of 200 x 60 px or more is the engine's window (its title, class and rectangle are recorded). Per case: that window never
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
dn, u32 = hd.dn, hd.u32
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


# name: (file kinds, page script; {0} {1} are the files' addresses, what is done with a held file)
CASES = {
    'bin': (['bin'], "location.href='{0}'", ''), 'zip': (['zip'], "location.href='{0}'", ''),
    'blob': ([], "(()=>{{const a=document.createElement('a');a.href=URL.createObjectURL(new Blob(['blob body']));a.download='blob.txt';a.click()}})()", ''),
    'exe-held': (['exe'], "location.href='{0}'", 'leave'), 'msi': (['msi'], "location.href='{0}'", 'leave'),
    'exe-new-tab': (['exe'], "void window.open('{0}')", 'leave'),
    # a tab opened only for the file (closed at once by the browser), and other ways its page is hidden or gone during the check
    'zip-new-tab': (['zip'], "void window.open('{0}')", ''),
    # an empty tab sent to the file afterwards: it stays open, the engine's window waits on the page behind it (looked at again)
    'zip-blank-then-file': (['zip'], "(()=>{{const w=window.open('');setTimeout(()=>{{w.location.href='{0}'}},700);setTimeout(()=>w.close(),5000)}})()", ''),
    'exe-blank-link': (['exe'], "(()=>{{const a=document.createElement('a');a.href='{0}';a.target='_blank';document.body.append(a);a.click()}})()", 'leave'),
    'exe-new-tab-keep': (['exe'], "void window.open('{0}')", 'keep'), 'exe-new-tab-discard': (['exe'], "void window.open('{0}')", 'discard'),
    'exe-tab-in-background': (['exe'], "location.href='{0}';setTimeout(()=>window.open('/page'),800)", 'hold'),
    'exe-tab-closed': (['exe'], "(()=>{{const w=window.open('/page');setTimeout(()=>{{w.location.href='{0}';setTimeout(()=>w.close(),900)}},1500)}})()", 'hold'),
    # the page stays in front (Ctrl + click); real keys typed in it once the new tab is gone (visible desktop); a tab opened by an opened tab; a private window
    'zip-ctrl-click': (['zip'], '', 'ctrl'), 'zip-typing': (['zip'], '', 'typing'), 'zip-nested': (['zip'], '', 'nested'),
    'zip-private': (['zip'], "void window.open('{0}')", 'private'),
    'exe-iframe': (['exe'], "(()=>{{const f=document.createElement('iframe');f.src='{0}';document.body.append(f)}})()", 'leave'),
    'two-in-one-click': (['exe', 'zip'], "(()=>{{for(const u of ['{0}','{1}']){{const a=document.createElement('a');a.href=u;a.download='';document.body.append(a);a.click()}}}})()", 'leave'),
    'same-twice': (['exe', 'same'], "location.href='{0}'", 'again'),
    'held-then-second': (['exe', 'exe'], "location.href='{0}'", 'second'),
    'exe-keep': (['exe'], "location.href='{0}'", 'keep'), 'exe-discard': (['exe'], "location.href='{0}'", 'discard'),
    'removed-by-antivirus': (['exe'], "location.href='{0}'", 'vanish'),
}


class KEYBDINPUT(ctypes.Structure):
    _fields_ = [('vk', W.WORD), ('scan', W.WORD), ('flags', W.DWORD), ('time', W.DWORD), ('extra', ctypes.c_size_t), ('pad', ctypes.c_uint64)]


class INPUT(ctypes.Structure):
    _fields_ = [('type', W.DWORD), ('ki', KEYBDINPUT)]


def page_rect(b):
    """The page's own window on the screen (its largest visible Chrome_RenderWidgetHostHWND)."""
    best = [0, None]

    @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def child(h, _):
        c = ctypes.create_unicode_buffer(64); u32.GetClassNameW(h, c, 64)
        if c.value == 'Chrome_RenderWidgetHostHWND' and u32.IsWindowVisible(h):
            r = W.RECT(); u32.GetWindowRect(h, ctypes.byref(r)); size = (r.right - r.left) * (r.bottom - r.top)
            if size > best[0]:
                best[:] = [size, r]
        return True

    @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def top(h, _):
        p = W.DWORD(); u32.GetWindowThreadProcessId(h, ctypes.byref(p))
        if p.value == b.pid:
            u32.EnumChildWindows(h, child, 0)
        return True
    u32.EnumWindows(top, 0); return best[1]


def ctrl_click(op, address):
    dn.ev(op, "(()=>{document.body.innerHTML='<input id=i style=\"position:fixed;left:20px;top:200px;width:300px;height:40px\"><a id=a style=\"position:fixed;left:20px;top:20px;"
              "width:200px;height:60px;background:#ddd\">file</a>';document.getElementById('a').href='" + address + "'})()"); time.sleep(.3)
    for kind in ('mousePressed', 'mouseReleased'):
        op.call('Input.dispatchMouseEvent', {'type': kind, 'x': 60, 'y': 40, 'button': 'left', 'clickCount': 1, 'modifiers': 2})


def type_keys(seconds):
    """One real key every 25 ms, to whatever has the keyboard. How many were sent."""
    sent, end = 0, time.monotonic() + seconds
    while time.monotonic() < end:
        for flags in (0, 2):
            i = INPUT(1, KEYBDINPUT(0x41, 0, flags, 0, 0, 0)); u32.SendInput(1, ctypes.byref(i), ctypes.sizeof(INPUT))
        sent += 1; time.sleep(.025)
    return sent


def main() -> int:
    ap = argparse.ArgumentParser(); ap.add_argument('--app', required=True); ap.add_argument('--built', required=True, help='made by engine_window_probe.py --build-only'); ap.add_argument('--out', required=True); ap.add_argument('--only', default='')
    ap.add_argument('--repeat', type=int, default=3); ap.add_argument('--reduced', action='store_true', help='Browser\'s « Réduire les animations » on')
    ap.add_argument('--desktop', choices=('hidden', 'visible'), default='visible'); ap.add_argument('--expect-window', action='store_true'); a = ap.parse_args()
    only = {x for x in a.only.split(',') if x}
    if only - set(CASES):
        print('unknown case(s): ' + ', '.join(sorted(only - set(CASES)))); return 2
    src, out = Path(a.app).resolve(), Path(a.out).resolve(); shutil.rmtree(out, ignore_errors=True); out.mkdir(parents=True); work = out / 'work'; work.mkdir()
    built = Path(a.built).resolve(); uia = work / 'uia.ps1'; uia.write_text(hd.UIA, encoding='utf-8')
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Fixture); base = f'http://127.0.0.1:{srv.server_port}'
    srv.handle_error = lambda *a: None   # a connection the engine drops is no news
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    desk = hd.Desk(a.desktop == 'hidden'); report, failures, windows = {}, [], 0

    def one(name, n):
        kinds, script, after = CASES[name]; tag = f'{name}-{n}'; made = []
        for i, kind in enumerate(kinds):
            if kind == 'same':
                made.append(made[0]); continue
            file = f'{tag}-{i}.{kind}'
            FILES[file] = ({'exe': lambda: wp.unknown_exe(built), 'msi': wp.fake_msi, 'zip': wp.small_zip, 'bin': lambda: os.urandom(150000)}[kind](), file)
            made.append(file)
        app = out / tag / 'app'; app.mkdir(parents=True); dl = out / tag / 'downloads'; dl.mkdir()
        for f in ('browser.exe', 'WebView2Loader.dll', 'version.json'):
            if (src / f).exists():
                shutil.copy2(src / f, app / f)
        shutil.copytree(src / 'assets', app / 'assets')
        b = hd.Browser(app, base, dl, desk, extra_settings='reduce-motion=1\n' if a.reduced else '', browser_args='--private' if after == 'private' else ''); watch = None; seen = {}
        try:
            if after == 'private':   # no session there, and no line in the log
                op = b.connect(lambda t: t.get('type') == 'page', 60); time.sleep(2)
                for _ in range(3):
                    dn.ev(op, f"location.href='{base}/page'")
                    if dn.wait(lambda: dn.ev(op, 'location.href') == base + '/page', 15):
                        break
            else:
                op = b.connect(lambda t: t.get('url', '') == base + '/page', 60)
            if not op or not (dn.ev(op, 'location.href') == base + '/page' if after == 'private' else dn.wait(lambda: 'NAVIGATION OK ' + base + '/page' in b.log(), 30)):
                raise RuntimeError('the fixture page did not load')
            time.sleep(1); watch = wp.EngineWindows(b.job, b.pid, desk.h); mark = len(b.log()); log = lambda: b.log()[mark:]
            whole = lambda f, at=None: (dl / (at or f)).is_file() and (dl / (at or f)).read_bytes() == FILES[f][0]
            held = lambda k=1: dn.wait(lambda: log().count('DOWNLOAD held by the engine') >= k, 40)
            if after == 'nested':
                dn.ev(op, "void window.open('/page?2')"); op = b.connect(lambda t: t.get('url', '') == base + '/page?2', 20); time.sleep(1.5); script = "void window.open('{0}')"
            if after in ('ctrl', 'typing'):
                ctrl_click(op, f'{base}/{made[0]}') if after == 'ctrl' else None
                if after == 'typing':
                    dn.ev(op, "document.body.innerHTML='<input id=i style=\"position:fixed;left:20px;top:200px;width:300px;height:40px\">'"); time.sleep(.3); r = page_rect(b)
                    u32.SetCursorPos(r.left + 100, r.top + 220); u32.mouse_event(2, 0, 0, 0, 0); u32.mouse_event(4, 0, 0, 0, 0); time.sleep(.5)
                    dn.ev(op, f"void window.open('{base}/{made[0]}')"); dn.wait(lambda: 'tab opened only for the download: closed' in log(), 15); time.sleep(1.5)
                    keys = type_keys(2); time.sleep(.3)   # the new tab came and went: the field has the keyboard again
                    typed = len(dn.ev(op, "document.getElementById('i').value") or ''); seen['typed'] = f'{typed}/{keys}'; seen['every_key_in_the_field'] = typed == keys and typed > 30
            else:
                dn.ev(op, script.format(*[f'{base}/{f}' for f in made]))
            if after != 'private':
                seen['started'] = bool(dn.wait(lambda: 'DOWNLOAD started' in log(), 15))
            if after != 'typing':   # (typing closes our list)
                seen['our_list'] = bool(dn.wait(lambda: desk.run(lambda: any(u32.IsWindowVisible(h) for h in hd.windows_of(b.pid, 'LisiereDownloads'))), 5))
            if after in ('leave', 'hold', 'again', 'second', 'keep', 'discard', 'vanish'):
                seen['held'] = bool(held())
            first = made[0] if made else None
            if after in ('again', 'second'):
                # a fresh page first: a second download without a click asks « download multiple files? » (another subject)
                op.call('Page.navigate', {'url': base + '/page'}); time.sleep(1.5); dn.ev(op, f"location.href='{base}/{made[1]}'"); seen['second_held'] = bool(held(2))
            if after in ('leave', 'again', 'second'):
                seen['card'] = b.uia(uia, 'DownloadKeep', True) == 'found' and b.uia(uia, 'DownloadDiscard', True) == 'found'
            if after == 'keep':
                seen['kept'] = b.uia(uia, 'DownloadKeep').startswith('invoked') and bool(dn.wait(lambda: 'the engine is let go' in log(), 30)); time.sleep(6)
            if after == 'discard':
                seen['discarded'] = b.uia(uia, 'DownloadDiscard').startswith('invoked') and bool(dn.wait(lambda: not (dl / first).exists(), 15))
            if after == 'vanish':
                (dl / first).unlink(); seen['row_says_removed'] = bool(dn.wait(lambda: "DOWNLOAD removed during the engine's" in log(), 15))
            time.sleep(8 if name == 'zip-blank-then-file' else 4)
            if after == 'again':
                stem, ext = first.rsplit('.', 1); seen['files'] = whole(first) and whole(first, f'{stem} (1).{ext}')
            elif after in ('discard', 'vanish'):
                seen['files'] = not (dl / first).exists()
            elif name == 'blob':
                seen['files'] = (dl / 'blob.txt').is_file() and (dl / 'blob.txt').read_bytes() == b'blob body'
            elif name == 'two-in-one-click':
                seen['files'] = whole(first)   # the second one waits for « download multiple files? »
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
                engine, off = [w for w in engine if w['on_screen']], [w for w in engine if not w['on_screen']]; windows += bool(engine); bad = [k for k, v in seen.items() if not v or k == 'error'] + (['engine_window'] if engine and not a.expect_window else [])
                report[f'{name}-{n}'] = {'ok': not bad, 'failed': bad, 'engine_window': engine, 'engine_window_off_every_screen': off, **seen, 'log': lines}
                failures += [f'{name}-{n}: {", ".join(bad)}'] if bad else []
                print(('ok   ' if not bad else 'FAIL ') + f'{name}-{n} engine_window={json.dumps(engine, ensure_ascii=False)} {json.dumps(seen, ensure_ascii=False)}' + (f' off every screen: {[w["rect"] for w in off]}' if off else ''), flush=True)
    finally:
        srv.shutdown(); (out / 'report.json').write_text(json.dumps(report, indent=1, ensure_ascii=False), encoding='utf-8')
    if a.expect_window and not windows:
        failures.append('the engine window never appeared: the listing is not proven to see it')
    print(f'engine window seen in {windows} of {len(report)} runs; {len(failures)} failure(s)', flush=True)
    hygiene.tidy(out, failed=bool(failures))
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
