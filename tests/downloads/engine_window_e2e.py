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
import argparse, ctypes, ctypes.wintypes as W, http.server, importlib.util, json, os, shutil, struct, sys, threading, time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / 'tests' / 'hygiene')); import hygiene  # noqa: E402


def load(name):
    spec = importlib.util.spec_from_file_location(name, HERE / f'{name}.py'); m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m); return m


hd, wp = load('held_download_e2e'), load('engine_window_probe')
dn, u32, k32 = hd.dn, hd.u32, hd.k32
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
    'zip-sized-window': (['zip'], "void window.open('{0}','','width=420,height=320')", ''),
    'zip-ask-where': (['zip'], "void window.open('{0}')", 'ask'),   # « Demander où enregistrer », answered after 2.5 s
    'zip-ask-refused': (['zip'], "void window.open('{0}')", 'refuse'),   # « Annuler » in that dialog: the tab leaves too
    'zip-sound-goes-on': (['zip'], "void window.open('{0}')", 'sound'),
    # real clicks and keys (visible desktop): the tab closes at once; the person's own choice during the wait wins
    'zip-real-ctrl-click': (['zip'], '', 'real-ctrl'), 'zip-real-middle-click': (['zip'], '', 'real-middle'), 'zip-real-click': (['zip'], '', 'real-plain'),
    'exe-back-to-page': (['exe'], "void window.open('{0}')", 'back'), 'exe-other-tab': (['exe'], "void window.open('{0}')", 'other'),
    'exe-page-closed': (['exe'], "void window.open('{0}')", 'closed'), 'zip-browser-closed': (['zip'], "void window.open('{0}')", 'quit'),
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


def key(vk, up=False):
    i = INPUT(1, KEYBDINPUT(vk, 0, 2 if up else 0, 0, 0, 0)); u32.SendInput(1, ctypes.byref(i), ctypes.sizeof(INPUT))


def ctrl_key(vk):
    key(0x11); key(vk); key(vk, True); key(0x11, True)


def real_click(x, y, down=2, up=4):
    u32.SetCursorPos(x, y); time.sleep(.15); u32.mouse_event(down, 0, 0, 0, 0); time.sleep(.03); u32.mouse_event(up, 0, 0, 0, 0)


def pixel(x, y):
    g = ctypes.WinDLL('gdi32'); u32.GetDC.restype = ctypes.c_void_p; g.GetPixel.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int]; u32.ReleaseDC.argtypes = [ctypes.c_void_p] * 2
    dc = u32.GetDC(None); c = g.GetPixel(dc, x, y); u32.ReleaseDC(None, dc); return c & 0xffffff


def tone():
    n = 8000 * 60; return struct.pack('<4sI4s4sIHHIIHH4sI', b'RIFF', 36 + n, b'WAVE', b'fmt ', 16, 1, 1, 8000, 8000, 1, 8, b'data', n) + bytes(128 + (20 if i // 10 % 2 else -20) for i in range(n))


def answer_dialog(pid, button):
    """« Enregistrer » (1) or « Annuler » (2) in the system's save dialog of that process."""
    for h in hd.windows_of(pid, '#32770'):
        if u32.IsWindowVisible(h):
            u32.PostMessageW(h, 0x0111, button, 0); return True
    return False


GREEN = 0x55AA33   # the page's colour, as GetPixel gives it (blue, green, red)


def type_keys(seconds):
    """One real key every 25 ms, to whatever has the keyboard. How many were sent."""
    sent, end = 0, time.monotonic() + seconds
    while time.monotonic() < end:
        for flags in (0, 2):
            i = INPUT(1, KEYBDINPUT(0x41, 0, flags, 0, 0, 0)); u32.SendInput(1, ctypes.byref(i), ctypes.sizeof(INPUT))
        sent += 1; time.sleep(.025)
    return sent


# Started before the download, so that the answer takes no PowerShell start: the wait it must fall in lasts half a second.
CLOSER = r'''param([int]$Owner, [string]$Out)
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
Add-Type -Namespace W -Name U -MemberDefinition '[DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindowExW(IntPtr p, IntPtr a, string c, string n); [DllImport("user32.dll")] public static extern int GetWindowThreadProcessId(IntPtr h, out int p); [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);'
$id = New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::AutomationIdProperty, 'DialogCloseWindow')
[System.IO.File]::WriteAllText("$Out.ready", 'ready'); $end = (Get-Date).AddSeconds(60)
while ((Get-Date) -lt $end) {
  $h = [IntPtr]::Zero
  while (($h = [W.U]::FindWindowExW([IntPtr]::Zero, $h, 'BrowserModalDialog', [NullString]::Value)) -ne [IntPtr]::Zero) {
    $p = 0; [void][W.U]::GetWindowThreadProcessId($h, [ref]$p)
    if ($p -ne $Owner -or -not [W.U]::IsWindowVisible($h)) { continue }
    try {
      $e = [System.Windows.Automation.AutomationElement]::FromHandle($h).FindFirst([System.Windows.Automation.TreeScope]::Descendants, $id); $v = $null
      if ($e -and $e.TryGetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern, [ref]$v)) { $v.Invoke(); [System.IO.File]::WriteAllText($Out, 'pressed'); exit }
    } catch { }
  }
  Start-Sleep -Milliseconds 10
}
'''


def read_shared(path):
    """Its bytes, read without standing in the way of a deletion or a rename; or why it cannot be read."""
    h = k32.CreateFileW(str(path), 0x80000000, 7, None, 3, 0, None)
    if h in (None, W.HANDLE(-1).value):
        return f'error {ctypes.get_last_error()}'
    try:
        size = ctypes.c_longlong(); k32.GetFileSizeEx(h, ctypes.byref(size)); buf = ctypes.create_string_buffer(max(1, size.value)); got = W.DWORD()
        return buf.raw[:got.value] if k32.ReadFile(h, buf, size.value, ctypes.byref(got), None) else f'error {ctypes.get_last_error()}'
    finally:
        k32.CloseHandle(h)


class KeptWatch:
    """From « Conserver » until after the exit, every 0.1 s: each name in the download folder with its size and whether it
    opens whole, the names in our own kept-downloads folder, and the file our list's row points at (the one a click on the
    row opens: DL::Action::Open runs the row's path) with its state. Only the changes are written, with their time."""

    def __init__(self, b, folder, name, body):
        k32.CreateFileW.restype = W.HANDLE; k32.CreateFileW.argtypes = [W.LPCWSTR, W.DWORD, W.DWORD, ctypes.c_void_p, W.DWORD, W.DWORD, W.HANDLE]
        k32.ReadFile.argtypes = [W.HANDLE, ctypes.c_void_p, W.DWORD, ctypes.POINTER(W.DWORD), ctypes.c_void_p]
        k32.GetFileSizeEx.argtypes = [W.HANDLE, ctypes.c_void_p]; k32.CloseHandle.argtypes = [W.HANDLE]
        self.b, self.folder, self.name, self.body = b, folder, name, body
        self.t0, self.states, self.looks, self.stop = time.monotonic(), [], 0, False
        self.names = hd.FolderWatch(folder)   # each removal and return, even between two looks
        self.thread = threading.Thread(target=self.run, daemon=True); self.thread.start()

    def state_of(self, path):
        got = read_shared(path)
        return got if isinstance(got, str) else 'whole' if got == self.body else f'other content, {len(got)} bytes'

    def look(self):
        rows = read_shared(self.b.app / 'downloads'); rows = b'' if isinstance(rows, str) else rows   # Browser rewrites it: never locked
        row = next((l for l in rows.decode('utf-8', 'replace').splitlines() if Path(self.name).stem in l), '').split('\t'); points = Path(row[3]) if len(row) > 3 else None
        ours = self.b.app / 'kept-downloads'
        return {'folder': {e.name: f'{e.stat().st_size} bytes, {self.state_of(e.path)}' for e in sorted(os.scandir(self.folder), key=lambda e: e.name)},
                'a_click_on_the_row_opens': f'{points.name if points.parent == self.folder else points}: {self.state_of(points)}' if points else 'no row',
                'browser_says': next((l for l in reversed(self.b.log().splitlines()) if l.startswith(('DOWNLOAD keep', 'DOWNLOAD kept', 'DOWNLOAD held'))), ''),
                'our_copy': sorted(x.name for x in ours.iterdir()) if ours.exists() else []}

    def run(self):
        while not self.stop:
            try:
                now = self.look()
            except OSError as e:   # a name gone between the listing and its size: the next look says what follows
                now = {'look_failed': repr(e)}
            self.looks += 1
            if not self.states or self.states[-1][1] != now:
                self.states.append((round((time.monotonic() - self.t0) * 1000), now))
            time.sleep(.1)

    def close(self):
        self.stop = True; self.thread.join(5); last = self.look()
        away, since = 0, None   # how long the file was not whole at its path, from the moment Browser says it is kept
        for at, state in self.states + [(round((time.monotonic() - self.t0) * 1000), last)]:
            if since is not None:
                away += at - since; since = None
            if 'DOWNLOAD keep' in state.get('browser_says', '') or 'DOWNLOAD kept' in state.get('browser_says', ''):
                since = None if state['folder'].get(self.name, '').endswith(' whole') else at
        return {'away_ms': away, 'looks': self.looks, 'changes': [{'ms': at, **state} for at, state in self.states], 'names': self.names.close(), 'after_exit': last}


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
        b = hd.Browser(app, base, dl, desk, extra_settings=('reduce-motion=1\n' if a.reduced else '') + ('ask-where-to-save=1\n' if after in ('ask', 'refuse') else ''), browser_args='--private' if after == 'private' else ''); watch = kept = None; seen = {}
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
            real = after.startswith('real-') or after in ('back', 'other', 'closed')
            if real:   # a coloured page: a blank one is seen on the screen itself
                dn.ev(op, "document.body.innerHTML='<a id=a style=\"position:fixed;left:20px;top:20px;width:200px;height:60px;background:#ddd\">file</a>';document.body.style.background='#33AA55';"
                          f"document.getElementById('a').href='{base}/{made[0]}'" + (";document.getElementById('a').target='_blank'" if after == 'real-plain' else '')); time.sleep(.4)
                rect = page_rect(b); spot = (rect.left + 300, rect.top + 300); seen['page_colour_seen'] = pixel(*spot) == GREEN; real_click(*spot); time.sleep(.3)
            if after == 'other':
                dn.ev(op, "void window.open('/page?2')"); time.sleep(2.5); ctrl_key(0x31); time.sleep(.6)
            if after == 'quit':
                script_file, answer = work / 'closer.ps1', work / f'{tag}.answer'; script_file.write_text(CLOSER, encoding='utf-8-sig')
                pi = desk.start(None, f'powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "{script_file}" -Owner {b.pid} -Out "{answer}"', str(work), job=b.job, flags=0x08000000)
                k32.CloseHandle(pi.hProcess); k32.CloseHandle(pi.hThread); seen['ready_to_answer'] = bool(dn.wait(lambda: Path(f'{answer}.ready').exists(), 30))
            if after == 'sound':
                FILES['tone.wav'] = (tone(), 'tone.wav')
                dn.ev(op, "(async()=>{const v=document.createElement('video');window.v=v;window.bad=[];document.body.append(v);const r=await fetch('/tone.wav');v.src=URL.createObjectURL(new Blob([await r.arrayBuffer()],{type:'audio/wav'}));"
                          "await v.play();for(const e of ['pause','waiting','stalled','error'])v.addEventListener(e,()=>bad.push(e))})()"); time.sleep(1)
                sound0 = json.loads(dn.ev(op, 'JSON.stringify([v.currentTime,performance.now()/1000])'))
            if after.startswith('real-'):
                if after == 'real-ctrl':
                    key(0x11)
                real_click(rect.left + 60, rect.top + 50, *((0x20, 0x40) if after == 'real-middle' else (2, 4))); time.sleep(.25)
                if after == 'real-ctrl':
                    key(0x11, True)
            elif after in ('ctrl', 'typing'):
                ctrl_click(op, f'{base}/{made[0]}') if after == 'ctrl' else None
                if after == 'typing':
                    dn.ev(op, "document.body.innerHTML='<input id=i style=\"position:fixed;left:20px;top:200px;width:300px;height:40px\">'"); time.sleep(.3); r = page_rect(b)
                    u32.SetCursorPos(r.left + 100, r.top + 220); u32.mouse_event(2, 0, 0, 0, 0); u32.mouse_event(4, 0, 0, 0, 0); time.sleep(.5)
                    dn.ev(op, f"void window.open('{base}/{made[0]}')"); dn.wait(lambda: 'tab opened only for the download: closed' in log(), 15); time.sleep(1.5)
                    keys = type_keys(2); time.sleep(.3)   # the new tab came and went: the field has the keyboard again
                    typed = len(dn.ev(op, "document.getElementById('i').value") or ''); seen['typed'] = f'{typed}/{keys}'; seen['every_key_in_the_field'] = typed == keys and typed > 30
            else:
                dn.ev(op, script.format(*[f'{base}/{f}' for f in made]))
            if after in ('ask', 'refuse'):
                time.sleep(2.5); seen['answered'] = bool(dn.wait(lambda: desk.run(lambda: answer_dialog(b.pid, 1 if after == 'ask' else 2)), 15))
            if after != 'private':
                end = time.monotonic() + 15
                begun = 'DOWNLOAD cancelled from the save dialog' if after == 'refuse' else 'DOWNLOAD started'
                again = time.monotonic() + 1
                while begun not in log() and time.monotonic() < end:
                    time.sleep(.01)
                    if after in ('ask', 'refuse') and time.monotonic() > again:   # a dialog still opening ignores its button
                        desk.run(lambda: answer_dialog(b.pid, 1 if after == 'ask' else 2)); again = time.monotonic() + 1
                t0 = time.monotonic(); seen['started'] = begun in log()
                if after in ('back', 'closed'):
                    ctrl_key(0x31)
                if after == 'closed':
                    time.sleep(.05); ctrl_key(0x57)
                if after == 'other':
                    ctrl_key(0x32)
                if after == 'quit':
                    # the file still downloads: Browser asks « close the window? », answered at once (CLOSER)
                    for h in desk.run(lambda: hd.windows_of(b.pid, 'LisiereBrowser')) or []:
                        u32.PostMessageW(h, hd.WM_CLOSE, 0, 0)
                    seen['closed_in_time'] = k32.WaitForSingleObject(b.pi.hProcess, 15000) == 0; seen['seconds_to_close'] = round(time.monotonic() - t0, 1)
                    seen['question_answered'] = answer.exists()
                    seen['closed_while'] = 'the wait was over' if "engine's own window" in log() or 'tab opened only for the download: closed' in log() else 'the tab still waited'
                listed = lambda: bool(desk.run(lambda: any(u32.IsWindowVisible(h) for h in hd.windows_of(b.pid, 'LisiereDownloads'))))
                ours = False   # our list, looked for while the tab is waited for
                while 'opened only for the download: closed' not in log() and time.monotonic() - t0 < 6 and after != 'quit':
                    ours = ours or listed(); time.sleep(.01)
                seen['tab_closed_after_ms'] = round((time.monotonic() - t0) * 1000) if 'opened only for the download: closed' in log() else 'not'
                if name not in ('zip-ctrl-click', 'zip-browser-closed') and ('tab' in name or 'blank-link' in name or 'window' in name or after in ('ask', 'refuse', 'sound', 'back', 'other', 'closed', 'nested') or after.startswith('real-')) and name not in ('exe-tab-in-background', 'exe-tab-closed'):
                    seen['tab_gone'] = seen['tab_closed_after_ms'] != 'not'   # never an empty tab left
            if after in ('real-ctrl', 'real-middle'):   # no wait of ours there (its time is compared with the version without the fix)
                seen['no_wait_for_the_window'] = "the engine's own window" not in log()
            if after == 'closed' and 'not waited for' not in log():   # the page may close just after the window came: said, not failed
                seen['page_closed_after_the_window'] = "engine's own window: closed" in log()
            if after == 'sound':
                time.sleep(2); now = json.loads(dn.ev(op, 'JSON.stringify([v.currentTime,performance.now()/1000,v.paused,bad])')); drift = (now[0] - sound0[0]) - (now[1] - sound0[1])
                seen['sound'] = f'drift {drift * 1000:.0f} ms, events {now[3]}'; seen['sound_without_a_cut'] = abs(drift) < .12 and not now[2] and not now[3]
            if real:   # afterwards the page on screen is the one chosen, painted
                time.sleep(1.5)
                if after in ('back', 'real-ctrl', 'real-middle', 'real-plain'):
                    seen['page_painted'] = pixel(*spot) == GREEN; seen['page_visible'] = dn.ev(op, 'document.visibilityState') == 'visible'
                if after == 'other':
                    two = b.connect(lambda t: t.get('url', '') == base + '/page?2', 10); seen['chosen_tab_visible'] = dn.ev(two, 'document.visibilityState') == 'visible' and dn.ev(op, 'document.visibilityState') == 'hidden'
            if after not in ('typing', 'back', 'other', 'closed', 'quit', 'refuse'):   # (typing or changing tab closes our list)
                seen['our_list'] = (after != 'private' and ours) or bool(dn.wait(lambda: desk.run(lambda: any(u32.IsWindowVisible(h) for h in hd.windows_of(b.pid, 'LisiereDownloads'))), 5))
            if after in ('leave', 'hold', 'again', 'second', 'keep', 'discard', 'vanish', 'back', 'other', 'closed'):
                seen['held'] = bool(held())
            first = made[0] if made else None
            if after in ('again', 'second'):
                # a fresh page first: a second download without a click asks « download multiple files? » (another subject)
                op.call('Page.navigate', {'url': base + '/page'}); time.sleep(1.5); dn.ev(op, f"location.href='{base}/{made[1]}'"); seen['second_held'] = bool(held(2))
            if after in ('leave', 'again', 'second'):
                seen['card'] = b.uia(uia, 'DownloadKeep', True) == 'found' and b.uia(uia, 'DownloadDiscard', True) == 'found'
            if after == 'keep':
                kept = KeptWatch(b, dl, first, FILES[first][0])
                seen['kept'] = b.uia(uia, 'DownloadKeep').startswith('invoked') and bool(dn.wait(lambda: 'the engine is let go' in log(), 30)); time.sleep(6)
            if after == 'discard':
                seen['discarded'] = b.uia(uia, 'DownloadDiscard').startswith('invoked') and bool(dn.wait(lambda: not (dl / first).exists(), 15))
            if after == 'vanish':
                (dl / first).unlink(); seen['row_says_removed'] = bool(dn.wait(lambda: "DOWNLOAD removed during the engine's" in log(), 15))
            time.sleep(8 if name == 'zip-blank-then-file' else 4)
            if 'none within' in log():   # our limit reached: the window later than it, or never
                seen['at_the_limit'] = 'the window came later' if "engine's own window: closed" in log() else 'the window never came'
            if isinstance(seen.get('tab_closed_after_ms'), int) and seen['tab_closed_after_ms'] > 1000:
                seen['waited_more_than_1_s'] = True
            if after == 'again':
                stem, ext = first.rsplit('.', 1); seen['files'] = whole(first) and whole(first, f'{stem} (1).{ext}')
            elif after in ('discard', 'vanish', 'refuse'):
                seen['files'] = not (dl / first).exists()
            elif after == 'quit':   # a download stopped by the close the person confirmed: what is left is said, not judged
                seen['folder_after_the_close'] = sorted(p.name for p in dl.iterdir())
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
            if kept:
                seen['kept_file'] = kept.close(); end = seen['kept_file']['after_exit']
                seen['whole_after_exit'] = list(end['folder']) == [first] and end['folder'][first].endswith(' whole') and not end['our_copy']
                seen['away_ms'] = seen['kept_file']['away_ms']; seen['never_in_doubt'] = seen['away_ms'] < 500   # one look every 0.1 s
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
                engine, off = [w for w in engine if w['on_screen']], [w for w in engine if not w['on_screen']]; windows += bool(engine); seen = {k: v for k, v in seen.items() if v is not None}; bad = [k for k, v in seen.items() if (not v and v != 0) or v is False or k == 'error'] + (['engine_window'] if engine and not a.expect_window else [])
                report[f'{name}-{n}'] = {'ok': not bad, 'failed': bad, 'engine_window': engine, 'engine_window_off_every_screen': off, **seen, 'log': lines}
                failures += [f'{name}-{n}: {", ".join(bad)}'] if bad else []
                print(('ok   ' if not bad else 'FAIL ') + f'{name}-{n} engine_window={json.dumps(engine, ensure_ascii=False)} {json.dumps({k: v for k, v in seen.items() if k != "kept_file"}, ensure_ascii=False)}' + (f' off every screen: {[w["rect"] for w in off]}' if off else ''), flush=True)
    finally:
        srv.shutdown(); (out / 'report.json').write_text(json.dumps(report, indent=1, ensure_ascii=False), encoding='utf-8')
    if a.expect_window and not windows:
        failures.append('the engine window never appeared: the listing is not proven to see it')
    print(f"waited more than 1 s: {[n for n, v in report.items() if v.get('waited_more_than_1_s')]}; at the limit: { {n: v['at_the_limit'] for n, v in report.items() if v.get('at_the_limit')} }", flush=True)
    print(f'engine window seen in {windows} of {len(report)} runs; {len(failures)} failure(s)', flush=True)
    hygiene.tidy(out, failed=bool(failures))
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
