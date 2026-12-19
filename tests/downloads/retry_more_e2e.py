"""« Réessayer » (QA 16/12 Téléchargements 1, review of #206): the cases retry_e2e.py does not cover. Real browser, real
engine, local server only.

    python tests/downloads/retry_more_e2e.py --app <built app dir> --out <dir under the repo's build/> [--desktop hidden|visible]

  1. a private window: a cancelled download, Réessayer: the file is saved again; the profile's list file gets no line and
     the log no line (a private window writes neither);
  2. « Réessayer ailleurs… »: the download folder refuses the file (« Dossier protégé »), the save dialog opens on that
     folder, the file saved where the dialog said, on the same row;
  3. with --desktop visible (screen lock held by the caller): the reason's tooltip of a « Disque plein » row (French), shown
     by keyboard focus, captured to <out>/tooltip-disque-plein.png;
  4. no agent found or started (guard), nothing left running.

Isolation as tests/downloads/held_download_e2e.py (whose helpers it uses): a throwaway copy of the app and its profile per
case, a sealed environment with the agent guard (BROWSER_ANNOTATIONS_TEST=1, no agent reachable, AgentQuietWatch), every
process in a job object and stopped through it only, files only under <out>. The protected folder is a folder of <out>
with a deny entry for Everyone on creating files and folders (it can still be listed, as a real protected folder), removed at the end.
"""
import argparse, http.server, importlib.util, json, shutil, subprocess, sys, threading, time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / 'tests' / 'hygiene')); import hygiene  # noqa: E402,F401
_spec = importlib.util.spec_from_file_location('held_download_e2e', HERE / 'held_download_e2e.py')
hd = importlib.util.module_from_spec(_spec); _spec.loader.exec_module(hd)
dn, k32, u32 = hd.dn, hd.k32, hd.u32

SIZE = 4 << 20
CHUNK = b'\x5a' * (64 << 10)
SLOW = {'value': True}
HITS = {}

FOCUS = r'''param([int]$Hwnd, [string]$Match, [string]$Out)
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
$r = 'missing'
try {
  $root = [System.Windows.Automation.AutomationElement]::FromHandle([IntPtr]$Hwnd)
  $cond = New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::AutomationIdProperty, 'DownloadItem')
  foreach ($e in $root.FindAll([System.Windows.Automation.TreeScope]::Descendants, $cond)) {
    if ($e.Current.Name -like "*$Match*") { $e.SetFocus(); $r = 'focused:' + $e.Current.Name; break }
  }
} catch { $r = 'error: ' + $_.Exception.Message }
[System.IO.File]::WriteAllText($Out, $r)
'''

DIALOG = r'''param([int]$Hwnd, [string]$Path, [string]$Name, [string]$Out)
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
$A = [System.Windows.Automation.AutomationElement]; $r = @()
try {
  $root = $A::FromHandle([IntPtr]$Hwnd); $edit = $null
  foreach ($e in $root.FindAll([System.Windows.Automation.TreeScope]::Descendants, [System.Windows.Automation.Condition]::TrueCondition)) {
    $c = $e.Current; $type = $c.ControlType.ProgrammaticName -replace 'ControlType\.', ''
    $r += 'el:' + $c.AutomationId + '|' + $type + '|' + $c.Name
    if ($type -eq 'Edit') {
      $parent = [System.Windows.Automation.TreeWalker]::ControlViewWalker.GetParent($e)
      if ($c.AutomationId -eq '1001' -or ($parent -and $parent.Current.AutomationId -eq 'FileNameControlHost')) { if (-not $edit) { $edit = $e } }
    }
  }
  $p = $null
  if ($edit -and $edit.TryGetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern, [ref]$p)) { $r += 'value-before:' + $p.Current.Value; $p.SetValue($Path); $r += 'typed (UIA)' }
  else {   # the common Save dialog's name box, the Win32 way: its ComboBoxEx32 (control 1148) holds the Edit
    Add-Type -Namespace QaDlg -Name W -MemberDefinition @'
[DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindowExW(IntPtr parent, IntPtr after, string cls, string title);
[DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr dlg, int id);
[DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr SendMessageW(IntPtr h, int msg, IntPtr w, string l);
[DllImport("user32.dll")] public static extern IntPtr SendMessageW(IntPtr h, int msg, IntPtr w, IntPtr l);
[DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, int msg, IntPtr w, IntPtr l);
[DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetWindowTextW(IntPtr h, System.Text.StringBuilder b, int n);
'@
    $W = [QaDlg.W]; $h = [IntPtr]$Hwnd
    Add-Type -Namespace QaDlg3 -Name E -MemberDefinition @'
public delegate bool Proc(IntPtr h, IntPtr l);
[DllImport("user32.dll")] public static extern bool EnumChildWindows(IntPtr parent, Proc cb, IntPtr l);
[DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetClassNameW(IntPtr h, System.Text.StringBuilder b, int n);
[DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr SendMessageW(IntPtr h, int msg, IntPtr w, System.Text.StringBuilder l);
public static System.Collections.Generic.List<IntPtr> Edits(IntPtr parent) { var found = new System.Collections.Generic.List<IntPtr>();
  EnumChildWindows(parent, (h, l) => { var c = new System.Text.StringBuilder(64); GetClassNameW(h, c, 64); if (c.ToString() == "Edit") found.Add(h); return true; }, IntPtr.Zero); return found; }
public static string Text(IntPtr h) { var b = new System.Text.StringBuilder(1024); SendMessageW(h, 0x000D, (IntPtr)1024, b); return b.ToString(); }
'@
    $ed = [IntPtr]::Zero
    foreach ($e in [QaDlg3.E]::Edits($h)) { $t = [QaDlg3.E]::Text($e); $r += 'edit:' + $t; if ($ed -eq [IntPtr]::Zero -and ($t -eq $Name -or $t -eq [IO.Path]::GetFileNameWithoutExtension($Name))) { $ed = $e } }   # the name box holds the proposed name (extension hidden)
    if ($ed -ne [IntPtr]::Zero) {   # typed as keys (WM_CHAR): the dialog follows the box's own change notifications
      [void]$W::SendMessageW($ed, 0x00B1, [IntPtr]::Zero, [IntPtr](-1)); [void]$W::SendMessageW($ed, 0x0102, [IntPtr]8, [IntPtr]::Zero)   # select all, Backspace
      foreach ($ch in $Path.ToCharArray()) { [void]$W::SendMessageW($ed, 0x0102, [IntPtr][int]$ch, [IntPtr]::Zero) }
      $r += 'typed (Win32): ' + [QaDlg3.E]::Text($ed) } else { $r += 'no name field' }
  }
  Start-Sleep -Milliseconds 300
  Add-Type -Namespace QaDlg2 -Name W -MemberDefinition '[DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr dlg, int id); [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, int msg, IntPtr w, IntPtr l);'
  $ok = [QaDlg2.W]::GetDlgItem([IntPtr]$Hwnd, 1)
  if ($ok -ne [IntPtr]::Zero) { [void][QaDlg2.W]::PostMessageW($ok, 0x00F5, [IntPtr]::Zero, [IntPtr]::Zero); $r += 'saved (BM_CLICK)' } else { $r += 'no save button' }
} catch { $r += 'error: ' + $_.Exception.Message }
[System.IO.File]::WriteAllText($Out, ($r -join "`n"))
'''

DUMP = r'''param([int]$Hwnd, [string]$Out)
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
$r = @()
try { $root = [System.Windows.Automation.AutomationElement]::FromHandle([IntPtr]$Hwnd); $r += 'root:' + $root.Current.Name
  foreach ($e in $root.FindAll([System.Windows.Automation.TreeScope]::Descendants, [System.Windows.Automation.Condition]::TrueCondition)) { if ($e.Current.Name) { $r += $e.Current.AutomationId + '|' + $e.Current.Name } } } catch { $r += 'error: ' + $_.Exception.Message }
[System.IO.File]::WriteAllText($Out, ($r -join "`n"))
'''

SHOT = r'''param([string]$Out)
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
$img = New-Object System.Drawing.Bitmap($b.Width, $b.Height)
$g = [System.Drawing.Graphics]::FromImage($img); $g.CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
$img.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png); $g.Dispose(); $img.Dispose()
'''


class Fixture(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def do_GET(self):
        path = self.path.split('?')[0]
        HITS[path] = HITS.get(path, 0) + 1
        if path == '/page':
            data = b'<!doctype html><title>OPENER</title>'
            self.send_response(200); self.send_header('Content-Type', 'text/html; charset=utf-8'); self.send_header('Content-Length', str(len(data)))
            self.end_headers(); self.wfile.write(data); return
        if path in ('/private.bin', '/elsewhere.bin', '/small.bin'):
            size = 1024 if path == '/small.bin' else SIZE
            self.send_response(200); self.send_header('Content-Type', 'application/octet-stream'); self.send_header('Content-Length', str(size))
            self.send_header('Content-Disposition', f'attachment; filename="{path[1:]}"'); self.send_header('Cache-Control', 'no-store'); self.end_headers()
            slow = SLOW['value'] and size == SIZE
            try:
                for _ in range(max(1, size // len(CHUNK))):
                    self.wfile.write(CHUNK[:size]); self.wfile.flush()
                    if slow:
                        time.sleep(.1)
            except OSError:
                pass
            return
        self.send_response(404); self.send_header('Content-Length', '0'); self.end_headers()

    def log_message(self, *a):
        pass


class PrivateBrowser(hd.Browser):
    """hd.Browser, started with --private on the browser's own command line."""
    def __init__(self, app, base, downloads, desk):
        self.app, self.desk, self.port = app, desk, dn.free_port()
        self.http = dn.urllib.request.build_opener(dn.urllib.request.ProxyHandler({}))
        (app / 'settings').write_text('browser-settings 1\nrestore-tabs=1\nconfirm-close-tabs=0\n'
                                      f'download-folder={downloads}\nask-where-to-save=0\n', encoding='utf-8', newline='\n')
        self.job = hd.Job(); self.sockets = []
        self.env = dn.guarded_env(hd.sealed_env(app, '', self.port, None), app)   # SAFETY before the launch (sealed_env guards too)
        exe = str(app / 'browser.exe')
        self.pi = desk.start(exe, f'"{exe}" --private', str(app), dn.launch_guard(self.env), self.job, resume=False)
        self.pid = self.pi.dwProcessId
        self.guards = [dn.AgentQuietWatch(self.pid, log=app / 'prototype.log', work=app).start()]
        k32.ResumeThread(self.pi.hThread)


def main() -> int:
    ap = argparse.ArgumentParser(); ap.add_argument('--app', required=True); ap.add_argument('--out', required=True)
    ap.add_argument('--desktop', choices=('hidden', 'visible'), default='hidden')
    a = ap.parse_args()
    src, out = Path(a.app).resolve(), Path(a.out).resolve()
    shutil.rmtree(out, ignore_errors=True); out.mkdir(parents=True)
    work = out / 'work'; work.mkdir()
    uia = work / 'uia.ps1'; uia.write_text(hd.UIA, encoding='utf-8')
    scripts = {}
    for name, text in (('focus', FOCUS), ('dialog', DIALOG), ('dump', DUMP), ('shot', SHOT)):
        scripts[name] = work / f'{name}.ps1'; scripts[name].write_text(text, encoding='utf-8')
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Fixture); srv.daemon_threads = True; base = f'http://127.0.0.1:{srv.server_port}'
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    desk = hd.Desk(a.desktop == 'hidden')
    res = {'checks': {}, 'failures': [], 'observed': {}}
    agent_lines = []

    def check(name, ok, **seen):
        res['checks'][name] = {'ok': bool(ok), **seen}
        if not ok:
            res['failures'].append(name)
        print(('ok   ' if ok else 'FAIL ') + name + ' ' + json.dumps(seen, ensure_ascii=False, default=str)[:2000], flush=True)

    def ps(script, args, o=None):
        o = o or work / f'ps-{time.monotonic_ns()}.txt'
        cmd = f'powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "{script}" {args} -Out "{o}"'
        pi = desk.start(None, cmd, str(work), flags=0x08000000)
        k32.WaitForSingleObject(pi.hProcess, 120000); k32.CloseHandle(pi.hProcess); k32.CloseHandle(pi.hThread)
        try:
            return o.read_bytes().decode('utf-8-sig', 'replace').strip()   # a capture writes a PNG there
        except OSError:
            return 'no output'

    def fresh_app(name):
        app = out / ('app-' + name); app.mkdir()
        for f in ('browser.exe', 'WebView2Loader.dll', 'version.json'):
            if (src / f).exists():
                shutil.copy2(src / f, app / f)
        shutil.copytree(src / 'assets', app / 'assets')
        for sub in ('Desktop', 'Documents', 'Downloads'):   # the save dialog's usual places, in the sealed home
            (app / 'home' / sub).mkdir(parents=True, exist_ok=True)
        return app

    def lines_of(model, name):
        return [l.split('\t') for l in model.splitlines() if l.split('\t')[3:4] and l.split('\t')[3].endswith('\\' + name)]

    def finish(b):
        agent_lines.extend(l for l in b.log().splitlines() if dn.AGENT_ACTIVE.search(l))
        b.close()

    # ---- 1. a private window
    folder = out / 'downloads-private'; folder.mkdir()
    app = fresh_app('private'); b = PrivateBrowser(app, base, folder, desk)
    try:
        op = b.connect(lambda t: t.get('type', '') == 'page', 60)
        loaded = False
        for _ in range(3):   # the private window's first page may still be settling: ask again
            if op:
                dn.ev(op, f"location.href='{base}/page'")
            loaded = op and dn.wait(lambda: dn.ev(op, 'location.href') == base + '/page', 15)
            if loaded:
                break
        time.sleep(1)
        SLOW['value'] = True
        if loaded:
            dn.ev(op, f"location.href='{base}/private.bin'")
        shown = dn.wait(lambda: b.popover(), 20)
        time.sleep(1.5)
        cancel = b.uia(uia, 'DownloadCancel')
        offered = dn.wait(lambda: b.uia(uia, 'DownloadRetry', probe=True) == 'found', 15)
        SLOW['value'] = False
        retry = b.uia(uia, 'DownloadRetry')
        file = folder / 'private.bin'
        saved = dn.wait(lambda: file.exists() and file.stat().st_size == SIZE, 40)
        time.sleep(2)
        model = b.model(); log = b.log()
        check('private_retry_saves_the_file', bool(loaded and shown and offered and saved), loaded=bool(loaded), cancel=cancel, retry=retry,
              files=sorted(p.name for p in folder.iterdir()), hits=HITS.get('/private.bin'))
        check('private_retry_writes_no_list_and_no_log', 'private.bin' not in model and 'private.bin' not in log,
              list_file=(app / 'downloads').exists(), log_lines=len(log.splitlines()))
    finally:
        finish(b)

    # ---- 2. « Réessayer ailleurs… »: the folder refuses the file
    locked = out / 'protected'; locked.mkdir(); chosen = out / 'chosen'; chosen.mkdir()
    deny = subprocess.run(['icacls', str(locked), '/deny', '*S-1-1-0:(OI)(CI)(WD,AD)'], capture_output=True, text=True)
    app = fresh_app('elsewhere'); b = hd.Browser(app, base, locked, desk)
    try:
        op = b.connect(lambda t: t.get('url', '') == base + '/page', 60)
        if not op or not dn.wait(lambda: 'NAVIGATION OK ' + base + '/page' in b.log(), 30):
            raise RuntimeError('the fixture page did not load')
        time.sleep(1); mark = len(b.log())
        SLOW['value'] = False
        dn.ev(op, f"location.href='{base}/elsewhere.bin'")
        failed = dn.wait(lambda: b.uia(uia, 'DownloadRetryElsewhere', probe=True) == 'found', 30)
        before = lines_of(b.model(), 'elsewhere.bin')
        invoked = b.uia(uia, 'DownloadRetryElsewhere')
        dialog = dn.wait(lambda: next(iter(desk.run(lambda: [h for h in hd.windows_of(b.pid, '#32770') if u32.IsWindowVisible(h)]) or []), None), 15)
        target = chosen / 'elsewhere.bin'
        time.sleep(2.5)   # the dialog builds its name box after it shows
        answer = ps(scripts['dialog'], f'-Hwnd {dialog} -Path "{target}" -Name elsewhere.bin') if dialog else 'no dialog'
        time.sleep(2)
        still_open = bool(dialog) and bool(desk.run(lambda: u32.IsWindow(dialog) and u32.IsWindowVisible(dialog)))
        others = desk.run(lambda: [h for h in hd.windows_of(b.pid, '#32770') if u32.IsWindowVisible(h) and h != dialog]) or []
        other_says = [ps(scripts['dump'], f'-Hwnd {h}')[:600] for h in others[:2]]   # a message the dialog raised
        elements = [l[3:] for l in answer.splitlines() if l.startswith('el:')]
        names = [e.split('|', 2)[2] for e in elements if e.count('|') >= 2]
        # the breadcrumb (or the address) names the folder the dialog opened on
        on_folder = any(n.lower() == 'protected' or str(locked).lower() in n.lower() or n.lower().rstrip('\\').endswith('\\protected') for n in names)
        saved = dn.wait(lambda: target.exists() and target.stat().st_size == SIZE, 40)
        time.sleep(2)
        after = lines_of(b.model(), 'elsewhere.bin')
        seg = b.log()[mark:]
        check('protected_folder_offers_retry_elsewhere', bool(failed) and deny.returncode == 0 and len(before) == 1 and before[0][5].startswith('@download_error_access_denied'),
              deny=deny.returncode, row=[r[:1] + r[5:6] for r in before], retry_button=b.uia(uia, 'DownloadRetry', probe=True) if not failed else '')
        check('retry_elsewhere_dialog_opens_on_the_rows_folder', bool(dialog) and on_folder, invoked=invoked,
              dialog=bool(dialog), names=[n for n in names if 'protected' in n.lower() or ':\\' in n][:8],
              edits=[e for e in elements if '|Edit|' in e or '|ComboBox|' in e][:10])
        check('retry_elsewhere_saves_to_the_chosen_place_same_row', bool(saved) and len(after) == 1 and after[0][0] == 'C' and after[0][3] == str(target)
              and not any(lines_of(b.model(), n) for n in ('elsewhere (1).bin',)),
              answer=[l for l in answer.splitlines() if not l.startswith('el:')], dialog_still_open=still_open, other_dialogs=other_says, rows=[r[:1] + r[3:4] for r in after],
              log=[l for l in seg.splitlines() if l.startswith('DOWNLOAD')][-8:])
    finally:
        finish(b)
        subprocess.run(['icacls', str(locked), '/remove:d', '*S-1-1-0'], capture_output=True)

    # ---- 3. the reason's tooltip (« Disque plein », French), on screen only
    if a.desktop == 'visible':
        app = fresh_app('tooltip'); folder = out / 'downloads-tooltip'; folder.mkdir()
        now = int(time.time() * 1000)
        row = ['F', '2147483648', str(now - 60000), str(folder / 'sauvegarde-photos.zip'), 'https://exemple.test/sauvegarde-photos.zip',
               '@download_error_disk_full#FILE_NO_SPACE', 'application/zip']
        (app / 'downloads').write_text('browser-downloads 2\n' + '\t'.join(row) + '\n', encoding='utf-8', newline='\n')
        b = hd.Browser(app, base, folder, desk)
        try:
            op = b.connect(lambda t: t.get('url', '') == base + '/page', 60)
            if not op or not dn.wait(lambda: 'NAVIGATION OK ' + base + '/page' in b.log(), 30):
                raise RuntimeError('the fixture page did not load')
            time.sleep(1)
            dn.ev(op, f"location.href='{base}/small.bin'")
            pop = dn.wait(lambda: b.popover(), 20)
            time.sleep(2)
            focused = ps(scripts['focus'], f'-Hwnd {pop} -Match "sauvegarde-photos.zip"') if pop else 'no popover'
            time.sleep(1.2)
            shot = out / 'tooltip-disque-plein.png'
            ps(scripts['shot'], '', shot)   # the whole screen: the popover and its tooltip
            check('tooltip_disk_full_captured', focused.startswith('focused:') and 'Disque plein' in focused and 'disque C.' in focused and ':.' not in focused and shot.exists() and shot.stat().st_size > 10000,
                  focused=focused, shot=str(shot))
        finally:
            finish(b)

    srv.shutdown()
    check('no_agent_found_or_started', not agent_lines, lines=agent_lines[:5])
    res['observed']['server_hits'] = HITS
    (out / 'result.json').write_text(json.dumps(res, indent=1, ensure_ascii=False), encoding='utf-8')
    n, bad = len(res['checks']), len(res['failures'])
    print(f'{n - bad}/{n} checks passed' + (f'; failed: {", ".join(res["failures"])}' if bad else ''))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
