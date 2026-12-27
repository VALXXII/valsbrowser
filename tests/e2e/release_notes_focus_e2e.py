"""Where the keyboard goes when the « Nouveautés » card closes: real browser, real engine, real mouse and keys, local page only.

    python tests/e2e/release_notes_focus_e2e.py --app <built app dir> --out <dir> [--only name,...] [--repeat 3]

TAKES THE SCREEN, the mouse and the keyboard: only on the test server, in its screen slot. One throwaway copy of the app per
launch (own profile, sealed home, agent guard, job object: tests/downloads/held_download_e2e.py, whose launcher it uses). The
automatic card is asked for with --release-notes-preview: the same call as after an update (activate = false, src/elements-integration.h
ShowReleaseNotes), without the read state. In every case the person first clicks in a field of the page and types; that these
keys arrive is what makes the case worth reading (else: « not judged », counted as a failure).

  page-x         the card is there, never touched; a click on its X; keys typed at once -> they must be in the page's field.
  page-escape    a click on the card (its title), Échap, keys; then the same field again with « À propos » › « Nouveautés » closed
                 with X, then with Échap (about-x, about-escape: same launch).
  other-window   another program's window (this script's) has the keyboard; the card is closed by a tool (UIA Invoke on X, as a
                 screen reader does): that window stays in front and gets every key.
  other-after    the same, the card having had the keyboard before the person went to the other window.

Said for each step, never judged: the class of the window that has the keyboard before and after, and document.hasFocus().
"""
from __future__ import annotations
import argparse, ctypes, ctypes.wintypes as W, http.server, importlib.util, json, shutil, sys, threading, time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / 'tests' / 'hygiene')); import hygiene  # noqa: E402


def load(name):
    spec = importlib.util.spec_from_file_location(name, ROOT / 'tests' / 'downloads' / f'{name}.py'); m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m); return m


hd = load('held_download_e2e')
ew = load('engine_window_e2e')   # its real mouse and keys, and the page's rectangle
dn, u32, k32 = hd.dn, hd.u32, hd.k32
SHORTCUT, ABOUT = 0x8001, ord('A')   # WM_APP+1 « Shortcut », command « À propos »
CASES = ('page-x', 'page-escape', 'other-window', 'other-after')
PAGE = ('<!doctype html><title>OPENER</title><style>body{margin:0;background:#dde}input{position:fixed;left:20px;top:120px;width:320px;height:40px;font:20px sans-serif}'
        '</style><input id=i autocomplete=off>').encode()


class Fixture(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def do_GET(self):
        found = self.path.split('?')[0] == '/page'; body = PAGE if found else b''
        self.send_response(200 if found else 404); self.send_header('Content-Type', 'text/html; charset=utf-8')
        self.send_header('Content-Length', str(len(body))); self.end_headers(); self.wfile.write(body)

    def log_message(self, *a):
        pass


class GuiThread(ctypes.Structure):
    _fields_ = [('cbSize', W.DWORD), ('flags', W.DWORD), ('hwndActive', W.HWND), ('hwndFocus', W.HWND), ('hwndCapture', W.HWND), ('hwndMenuOwner', W.HWND),
                ('hwndMoveSize', W.HWND), ('hwndCaret', W.HWND), ('rcCaret', W.RECT)]


def class_of(hwnd):
    c = ctypes.create_unicode_buffer(64); u32.GetClassNameW(W.HWND(hwnd), c, 64); return c.value if hwnd else 'none'


def keyboard():
    """The window that has the keyboard, wherever it is."""
    g = GuiThread(cbSize=ctypes.sizeof(GuiThread)); return class_of(g.hwndFocus) if u32.GetGUIThreadInfo(0, ctypes.byref(g)) else 'unknown'


class OtherWindow(threading.Thread):
    """Another program's window: a text field of this script, always on top, over the browser's top left corner."""

    def __init__(self, x, y):
        super().__init__(daemon=True); self.at, self.hwnd, self.ready = (x, y), 0, threading.Event()

    def run(self):
        u32.CreateWindowExW.restype = W.HWND
        self.hwnd = u32.CreateWindowExW(0x8, 'EDIT', '', 0x90800000, self.at[0], self.at[1], 260, 40, None, None, None, None)   # WS_EX_TOPMOST; popup, visible, border
        self.tid = k32.GetCurrentThreadId(); self.ready.set(); m = W.MSG()
        while self.hwnd and u32.GetMessageW(ctypes.byref(m), None, 0, 0) > 0:
            u32.TranslateMessage(ctypes.byref(m)); u32.DispatchMessageW(ctypes.byref(m))
        if self.hwnd:
            u32.DestroyWindow(self.hwnd)

    def text(self):
        t = ctypes.create_unicode_buffer(256); u32.GetWindowTextW(W.HWND(self.hwnd), t, 256); return t.value

    def close(self):
        u32.PostThreadMessageW(self.tid, 0x12, 0, 0); self.join(5)


def keys(letter, n=3):
    for _ in range(n):
        ew.key(ord(letter)); time.sleep(.03); ew.key(ord(letter), True); time.sleep(.03)
    time.sleep(.4); return letter.lower() * n


def rect(hwnd):
    r = W.RECT(); u32.GetWindowRect(W.HWND(hwnd), ctypes.byref(r)); return r


def click_card(card, x, y):
    """A real click in the card, in its DIP (src/modal.h: X is 24 x 24 at 307.6 / 11.8, the title at its left)."""
    r, s = rect(card), (u32.GetDpiForWindow(W.HWND(card)) or 96) / 96; ew.real_click(int(r.left + x * s), int(r.top + y * s)); time.sleep(.3)


def main() -> int:
    ap = argparse.ArgumentParser(); ap.add_argument('--app', required=True); ap.add_argument('--out', required=True); ap.add_argument('--only', default=''); ap.add_argument('--repeat', type=int, default=3)
    a = ap.parse_args(); only = [x for x in a.only.split(',') if x] or list(CASES)
    if set(only) - set(CASES):
        print('unknown case(s): ' + ', '.join(sorted(set(only) - set(CASES)))); return 2
    u32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    src, out = Path(a.app).resolve(), Path(a.out).resolve(); shutil.rmtree(out, ignore_errors=True); out.mkdir(parents=True)
    uia = out / 'uia.ps1'; uia.write_text(hd.UIA, encoding='utf-8')
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Fixture); base = f'http://127.0.0.1:{srv.server_port}'
    srv.handle_error = lambda *a: None   # a connection the engine drops is no news
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    desk, report, failures = hd.Desk(False), {}, []

    def judge(name, ok, **seen):
        report[name] = {'ok': bool(ok), **seen}; failures.extend([] if ok else [name])
        print(('ok   ' if ok else 'FAIL ') + f'{name} {json.dumps(seen, ensure_ascii=False)}', flush=True)

    def one(case, n):
        app = out / f'{case}-{n}' / 'app'; app.mkdir(parents=True); dl = app.parent / 'downloads'; dl.mkdir()
        for f in ('browser.exe', 'WebView2Loader.dll', 'version.json'):
            if (src / f).exists():
                shutil.copy2(src / f, app / f)
        shutil.copytree(src / 'assets', app / 'assets')
        b = hd.Browser(app, base, dl, desk, browser_args='--release-notes-preview'); other = None
        cards = lambda: [h for h in hd.windows_of(b.pid, 'BrowserModalDialog') if u32.IsWindowVisible(W.HWND(h))]

        def press(hwnd, automation_id):
            answer = out / f'uia-{case}-{n}.txt'; answer.unlink(missing_ok=True)
            pi = desk.start(None, f'powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "{uia}" -Hwnd {hwnd} -Id {automation_id} -Out "{answer}"', str(out), flags=0x08000000)
            k32.WaitForSingleObject(pi.hProcess, 60000); k32.CloseHandle(pi.hProcess); k32.CloseHandle(pi.hThread)
            return answer.read_text(encoding='utf-8-sig').strip() if answer.exists() else 'no output'

        try:
            op = b.connect(lambda t: t.get('url', '') == base + '/page', 60)
            if not op or not dn.wait(lambda: 'NAVIGATION OK ' + base + '/page' in b.log(), 30):
                raise RuntimeError('the fixture page did not load')
            card = (dn.wait(cards, 20) or [0])[0]
            if not card:
                raise RuntimeError('the card did not come: does this build carry release notes?')
            time.sleep(1); page = ew.page_rect(b); value = lambda: dn.ev(op, "document.getElementById('i').value")

            def in_the_page(name, close):
                """A click in the field, keys, the card closed by `close`, keys again: all of them must be in the field."""
                dn.ev(op, "document.getElementById('i').value=''"); s = (u32.GetDpiForWindow(W.HWND(card)) or 96) / 96
                ew.real_click(int(page.left + 120 * s), int(page.top + 140 * s)); time.sleep(.3); first = keys('A'); before = value()
                if before != first:
                    judge(f'{name}-{n}', False, not_judged=f'the keys do not reach the page even before: {before!r}', keyboard=keyboard()); return
                was = keyboard(); close(); gone = bool(dn.wait(lambda: not cards(), 5)); now = keyboard(); focus = dn.ev(op, 'document.hasFocus()')
                want = first + keys('B'); got = value()
                judge(f'{name}-{n}', gone and got == want, card_closed=gone, typed=want, in_the_field=got, keyboard_before=was, keyboard_after=now, page_has_focus=focus)

            def from_about(how):
                def close():
                    u32.PostMessageW(W.HWND(hd.windows_of(b.pid, 'LisiereBrowser')[0]), SHORTCUT, ABOUT, 0); about = (dn.wait(cards, 8) or [0])[0]
                    time.sleep(.5); shown = b.log().count('RELEASE NOTES shown full'); press(about, 'AboutWhatsNew')
                    if not dn.wait(lambda: b.log().count('RELEASE NOTES shown full') > shown, 10):
                        raise RuntimeError('« Nouveautés » did not open from « À propos »')
                    time.sleep(.6); how((cards() or [0])[0])
                return close

            def escape(_=None):
                ew.key(0x1B); ew.key(0x1B, True); time.sleep(.3)

            click_x = lambda h: click_card(h, 319.6, 23.8)
            if case == 'page-x':
                in_the_page('page-x', lambda: click_x(card))
            elif case == 'page-escape':
                in_the_page('page-escape', lambda: (click_card(card, 200, 26), escape()))
                in_the_page('about-x', from_about(click_x)); in_the_page('about-escape', from_about(escape))
            else:
                other = OtherWindow(page.left + 20, page.top + 20); other.start(); other.ready.wait(5)
                had = 'not asked'
                if case == 'other-after':
                    click_card(card, 200, 26); had = keyboard() == 'BrowserModalDialog'
                ew.real_click(page.left + 60, page.top + 40); time.sleep(.3); first = keys('A'); before = other.text()
                front = u32.GetForegroundWindow(); pressed = press(card, 'DialogClose'); gone = bool(dn.wait(lambda: not cards(), 5)); time.sleep(.3)
                stays = u32.GetForegroundWindow() == front == other.hwnd; want = first + keys('B'); got = other.text()
                judge(f'{case}-{n}', before == first and had is not False and gone and stays and got == want, card_had_the_keyboard=had, closed_by=pressed, card_closed=gone,
                      other_window_in_front=stays, typed=want, in_the_other_window=got, keyboard_after=keyboard())
        finally:
            if other:
                other.close()
            b.close()

    try:
        for n in range(1, a.repeat + 1):
            for case in only:
                try:
                    one(case, n)
                except Exception as e:   # noqa: BLE001  one launch's failure is reported, the others still run
                    judge(f'{case}-{n}', False, error=repr(e))
    finally:
        srv.shutdown(); (out / 'report.json').write_text(json.dumps(report, indent=1, ensure_ascii=False), encoding='utf-8')
    print(f'{len(report)} case(s), {len(failures)} failure(s): {", ".join(failures) or "none"}', flush=True)
    hygiene.tidy(out, failed=bool(failures))
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
