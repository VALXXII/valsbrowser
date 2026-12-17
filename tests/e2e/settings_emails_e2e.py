"""Real-window check (test server, screen lock: it brings a real browser window to the front and types Ctrl+Z) of
Réglages › Confidentialité › « Adresses e‑mail » (QC Réglages 3, src/settings-panel.h, src/forms-integration.h). The
windowless twin is tests/settings_qc_test.cpp.

Disposable install root under build/e2e-settings-emails/<scenario>/lad/browser (as tests/e2e/release_notes_e2e.py), the
agent guard's environment (test switch on, no agent of this computer), a seeded e-mail list of 4 addresses next to the
profile's settings. Nothing outside the fixture is written; every process dies with the script (job object).

  fr / en   Réglages › Confidentialité: « Adresses e‑mail · 4 »; the sub-view lists them most recently used first, each
            read « adresse, 1 sur 4, Suppr pour retirer »; ✕ (posted click) removes at once (the file has 3), the toast
            offers « Annuler »: after 1 s and after 9 s it puts the address back (4, same order); after 11 s the toast is
            gone and the removal stays; Ctrl+Z in the drawer undoes; two removals 60 ms apart (the first still folding)
            leave 2; closing the window during the delay keeps the removal. The log never names an address.
  reduced   the same first removal with « Réduire les animations » on.

Usage: python tests/e2e/settings_emails_e2e.py <build dir>
"""
import ctypes, ctypes.wintypes as wt, base64, hashlib, json, os, shutil, struct, subprocess, sys, time, zlib
sys.stdout.reconfigure(encoding='utf-8')

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, 'tests', 'agent-guard'))
import agent_guard as G   # noqa: E402  (no agent of this computer: tests/agent-guard)
SRC = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'build', 'settings-emails-e2e'))
BASE = os.path.join(ROOT, 'build', 'e2e-settings-emails')
SHOTS = os.path.join(BASE, 'captures')
k32, u32, g32 = ctypes.windll.kernel32, ctypes.windll.user32, ctypes.windll.gdi32
u32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP, WM_CLOSE, SHORTCUT = 0x0200, 0x0201, 0x0202, 0x0010, 0x8000 + 1
EMAILS = [('val@atelier-lumen.fr', 40), ('valentin.m@example.com', 30), ('contact@atelier-lumen.fr', 20), ('v.martin@studio-nord.fr', 10)]
failures = 0


def check(ok, what):
    global failures
    print(('ok   ' if ok else 'FAIL ') + what, flush=True)
    if not ok:
        failures += 1


def windows(pid, cls):
    found = []
    @ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
    def each(hwnd, _):
        c = ctypes.create_unicode_buffer(64); u32.GetClassNameW(hwnd, c, 64)
        p = wt.DWORD(); u32.GetWindowThreadProcessId(hwnd, ctypes.byref(p))
        if c.value == cls and p.value == pid and u32.IsWindowVisible(hwnd):
            found.append(hwnd)
        return True
    u32.EnumWindows(each, 0)
    return found


def wait_window(pid, cls, present=True, wait=8.0):
    end = time.time() + wait
    while time.time() < end:
        w = windows(pid, cls)
        if bool(w) == present:
            return w[0] if w else 0
        time.sleep(0.1)
    w = windows(pid, cls)
    return (w[0] if w else 0) if present else (0 if not w else -1)


class BIH(ctypes.Structure):
    _fields_ = [('biSize', wt.DWORD), ('biWidth', wt.LONG), ('biHeight', wt.LONG), ('biPlanes', wt.WORD), ('biBitCount', wt.WORD),
                ('biCompression', wt.DWORD), ('biSizeImage', wt.DWORD), ('biXPelsPerMeter', wt.LONG), ('biYPelsPerMeter', wt.LONG),
                ('biClrUsed', wt.DWORD), ('biClrImportant', wt.DWORD)]


def shoot(name, hwnd):
    """Our drawer's pixels (PrintWindow, PW_RENDERFULLCONTENT) to captures/<name>.png."""
    r = wt.RECT(); u32.GetWindowRect(hwnd, ctypes.byref(r)); w, h = r.right - r.left, r.bottom - r.top
    if w <= 0 or h <= 0:
        return
    screen = u32.GetDC(None); dc = g32.CreateCompatibleDC(screen); bmp = g32.CreateCompatibleBitmap(screen, w, h); old = g32.SelectObject(dc, bmp)
    ok = bool(u32.PrintWindow(wt.HWND(hwnd), dc, 2)); px = ctypes.create_string_buffer(w * h * 4)
    g32.GetDIBits(dc, bmp, 0, h, px, ctypes.byref(BIH(ctypes.sizeof(BIH), w, -h, 1, 32, 0, 0, 0, 0, 0, 0)), 0)
    g32.SelectObject(dc, old); g32.DeleteObject(bmp); g32.DeleteDC(dc); u32.ReleaseDC(None, screen)
    if not ok:
        print(f'     capture {name}: unavailable', flush=True); return
    raw = bytearray()
    for y in range(h):
        raw.append(0); row = px.raw[y * w * 4:(y + 1) * w * 4]
        for x in range(0, len(row), 4):
            raw += bytes((row[x + 2], row[x + 1], row[x]))
    chunk = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    with open(os.path.join(SHOTS, name + '.png'), 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(bytes(raw), 6)) + chunk(b'IEND', b''))


PS_HEAD = r'''
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
$A = [System.Windows.Automation.AutomationElement]; $S = [System.Windows.Automation.TreeScope]
$win = $A::FromHandle([IntPtr]{hwnd})
'''
PS_LIST = PS_HEAD + r'''
foreach ($e in $win.FindAll($S::Descendants, [System.Windows.Automation.Condition]::TrueCondition)) {{
  $r = $e.Current.BoundingRectangle
  'node=' + $e.Current.Name + '|' + $e.Current.HelpText + '|' + $e.Current.ControlType.ProgrammaticName + '|' + [int]$r.Left + ',' + [int]$r.Top + ',' + [int]$r.Right + ',' + [int]$r.Bottom
}}
'''
PS_INVOKE = PS_HEAD + r'''
$e = $win.FindFirst($S::Descendants, (New-Object System.Windows.Automation.PropertyCondition($A::NameProperty, '{name}')))
if (-not $e) {{ 'error=no {name}'; exit }}
$e.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke(); 'invoked=' + $e.Current.Name
'''
# The same, the toast found first then pressed at a set moment (PowerShell takes seconds to start: « after 9 s » is 9 s).
PS_INVOKE_AT = PS_HEAD + r'''
$e = $win.FindFirst($S::Descendants, (New-Object System.Windows.Automation.PropertyCondition($A::NameProperty, '{name}')))
if (-not $e) {{ 'error=no {name}'; exit }}
$p = $e.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern)
while ([DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds() -lt {at}) {{ Start-Sleep -Milliseconds 20 }}
$late = [DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds() - {at}; $p.Invoke(); 'invoked=' + $e.Current.Name; 'late=' + $late
'''


def ps(script):
    r = subprocess.run(['powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-Command', script], capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=120)
    out = {'nodes': []}
    for line in r.stdout.splitlines():
        if line.startswith('node='):
            n = line[5:].split('|'); out['nodes'].append(n)
        elif '=' in line:
            k, v = line.split('=', 1); out[k.strip()] = v.strip()
    return out


def version():
    return json.load(open(os.path.join(SRC, 'version.json'), encoding='utf-8'))['version']


def store_bytes(entries):
    """src/form-memory.h Store::Write: header, <used>\\t<uses>\\t<b64 UTF-8>, then end\\t<count>\\t<sha256 of the above>."""
    body = 'browser-form-entries 1\n' + ''.join(f'{used}\t1\t{base64.b64encode(v.encode()).decode()}\n' for v, used in entries)
    return (body + f'end\t{len(entries)}\t{hashlib.sha256(body.encode()).hexdigest()}\n').encode()


def stored(data):
    path = os.path.join(data, 'form-entries')
    if not os.path.exists(path):
        return []
    lines = open(path, 'rb').read().decode().splitlines()[1:-1]
    rows = [(base64.b64decode(l.split('\t')[2]).decode(), int(l.split('\t')[0])) for l in lines]
    return [v for v, _ in sorted(rows, key=lambda r: -r[1])]


def start(fix, root):
    env = dict(os.environ, LOCALAPPDATA=os.path.join(fix, 'lad'), BROWSER_NO_ONBOARDING='1')
    exe = os.path.join(root, 'versions', version(), 'browser.exe')
    env = G.secure_env(env, work=fix, exe=exe, agent=False)   # the test switch on, no agent of this computer
    p = subprocess.Popen([exe], cwd=os.path.dirname(exe), env=env)
    G.watch(p.pid, env, log=os.path.join(root, 'data', 'browser.log'), work=fix)
    return p, wait_window(p.pid, 'LisiereBrowser', wait=30)


def stop(p, hwnd):
    if hwnd:
        u32.PostMessageW(hwnd, WM_CLOSE, 0, 0)
    try: p.wait(25)
    except subprocess.TimeoutExpired: p.kill()


def fixture(name, language, reduced):
    """A first start writes the profile's files; then the 4 e-mails go next to its settings (and the options)."""
    fix = os.path.join(BASE, name)
    if os.path.isdir(fix):
        shutil.rmtree(fix)   # our own disposable fixture only
    root = os.path.join(fix, 'lad', 'browser'); v = version()
    shutil.copytree(SRC, os.path.join(root, 'versions', v)); os.makedirs(os.path.join(root, 'updates')); os.makedirs(os.path.join(root, 'data'))
    open(os.path.join(root, 'current'), 'w', newline='\n').write(v + '\n')
    if language == 'en':
        open(os.path.join(root, 'data', 'ui-language'), 'w', newline='\n').write('browser-ui-language 1\nlanguage=en\n')
    p, hwnd = start(fix, root); time.sleep(3); stop(p, hwnd)
    # The profile's folder: the one holding its engine folder « profile » (or its session / settings files).
    found = [d for d, dirs, files in os.walk(os.path.join(root, 'data')) if 'profile' in dirs or 'session' in files or 'settings' in files]
    data = max(found, key=len) if found else None
    if not data:
        for d, dirs, files in list(os.walk(os.path.join(root, 'data')))[:12]:
            print('     data:', os.path.relpath(d, root), dirs[:6], files[:8], flush=True)
    if data:
        open(os.path.join(data, 'form-entries'), 'wb').write(store_bytes(EMAILS))
        path = os.path.join(data, 'settings')
        s = open(path, encoding='utf-8').read() if os.path.exists(path) else 'browser-settings 1\n'
        if reduced:
            s = s.replace('reduce-motion=0', 'reduce-motion=1') if 'reduce-motion=' in s else s + 'reduce-motion=1\n'
        open(path, 'w', encoding='utf-8', newline='\n').write(s)
        print('     profile folder:', os.path.relpath(data, root), flush=True)
    return fix, root, data


def drawer_nodes(d):
    return ps(PS_LIST.format(hwnd=int(d)))['nodes']


def open_emails(p, hwnd, privacy, emails):
    u32.PostMessageW(hwnd, SHORTCUT, ord('S'), 0)
    d = wait_window(p.pid, 'LisiereSettingsDrawer'); time.sleep(0.8)
    if not d:
        return 0, None
    ps(PS_INVOKE.format(hwnd=int(d), name=privacy)); time.sleep(0.8)
    row = next((n for n in drawer_nodes(d) if n[0] == emails), None)
    ps(PS_INVOKE.format(hwnd=int(d), name=emails)); time.sleep(0.8)
    return d, row


def rows(d, word):
    return [n for n in drawer_nodes(d) if n[1].startswith(word + ',')]


def click_remove(d, remove_name, index=0, then=None, gap=0.06):
    """Clicks row `index`'s ✕; `then`: row `then`'s ✕ `gap` s later (both found first: reading the tree takes seconds).
    The first row folds where it was, so the next one is still at its own place when clicked mid-fold."""
    xs = [n for n in drawer_nodes(d) if n[0] == remove_name]
    wanted = [index] + ([then] if then is not None else [])
    if len(xs) <= max(wanted):
        return False
    w = wt.RECT(); u32.GetWindowRect(d, ctypes.byref(w))
    for k, i in enumerate(wanted):
        l, t, r, b = map(int, xs[i][3].split(',')); x, y = (l + r) // 2 - w.left, (t + b) // 2 - w.top
        lp = (y << 16) | (x & 0xFFFF)
        if k:
            time.sleep(gap)
        u32.PostMessageW(d, WM_MOUSEMOVE, 0, lp); u32.PostMessageW(d, WM_LBUTTONDOWN, 1, lp); u32.PostMessageW(d, WM_LBUTTONUP, 0, lp)
    return True


def toast_undo(p, undo, at):
    """Presses the toast's button at `at` (time.time() seconds); False if it is gone by then."""
    t = windows(p.pid, 'LisiereContextToast')
    r = ps(PS_INVOKE_AT.format(hwnd=int(t[0]), name=undo, at=int(at * 1000))) if t else {}
    print(f'     toast pressed {int(r["late"]) if r.get("late", "").lstrip("-").isdigit() else "?"} ms after the set moment' if 'invoked' in r else f'     toast: {r.get("error", "no window")}', flush=True)
    return 'invoked' in r


def ctrl_z(d):
    u32.SetForegroundWindow(d); time.sleep(0.3)
    for vk, up in ((0x11, 0), (0x5A, 0), (0x5A, 2), (0x11, 2)):
        u32.keybd_event(vk, 0, up, 0); time.sleep(0.05)


def scenario(name, language='fr', reduced=False):
    print(f'-- {name}', flush=True)
    fr = language == 'fr'
    W = dict(privacy='Confidentialité' if fr else 'Privacy', emails='Adresses e\u2011mail' if fr else 'Email addresses', remove='Retirer' if fr else 'Remove',
             undo='Annuler' if fr else 'Undo', word='adresse' if fr else 'address')
    fix, root, data = fixture(name, language, reduced)
    check(data is not None, f'{name}: the profile folder found, 4 e-mails seeded')
    if not data:
        return
    order = [v for v, _ in EMAILS]
    p, hwnd = start(fix, root); time.sleep(2)
    d, row = open_emails(p, hwnd, W['privacy'], W['emails'])
    check(row is not None and row[0] == W['emails'], f'{name}: Confidentialité lists « {W["emails"]} »')
    listed = rows(d, W['word']) if d else []
    check([n[0] for n in listed] == order, f'{name}: four addresses, most recently used first ({[n[0] for n in listed]})')
    check(bool(listed) and listed[0][1] == (f'adresse, 1 sur 4, Suppr pour retirer' if fr else 'address, 1 of 4, press Delete to remove'), f'{name}: read « {listed[0][1] if listed else "?"} »')
    shoot(f'{name}-list-96', d)
    for wait in ([1.0, 9.0] if not reduced else [1.0]):
        click_remove(d, W['remove'], 0); clicked = time.time(); time.sleep(0.4)
        check(stored(data) == order[1:], f'{name}: ✕ removes at once (the file has 3)')
        shoot(f'{name}-removed-{int(wait)}s-96', d)
        check(toast_undo(p, W['undo'], clicked + wait), f'{name}: « {W["undo"]} » after {wait:.0f} s')
        time.sleep(0.6)
        check(stored(data) == order, f'{name}: after {wait:.0f} s the address is back, same order')
        check([n[0] for n in rows(d, W['word'])] == order, f'{name}: the list shows it again')
    if not reduced:
        click_remove(d, W['remove'], 0); time.sleep(11.5)
        check(not windows(p.pid, 'LisiereContextToast') and stored(data) == order[1:], f'{name}: 10 s later the toast is gone and the removal stays')
        click_remove(d, W['remove'], 0); time.sleep(0.4); ctrl_z(d); time.sleep(0.8)
        check(stored(data) == order[1:], f'{name}: Ctrl+Z in the drawer puts it back')
        click_remove(d, W['remove'], 0, then=1, gap=0.06); time.sleep(1.0)
        check(len(stored(data)) == 1 and len(rows(d, W['word'])) == 1, f'{name}: two removals 60 ms apart (the first still folding): 1 left')
        shoot(f'{name}-interrupted-96', d)
        click_remove(d, W['remove'], 0); time.sleep(0.3)
    stop(p, hwnd)
    if not reduced:
        check(stored(data) == [], f'{name}: closing the window during the delay keeps the removal')
    log = ''.join(open(os.path.join(dp, f), encoding='utf-8', errors='replace').read() for dp, _, fs in os.walk(root) for f in fs if f.endswith('.log'))
    check(not any(v in log for v in order), f'{name}: no address in any log')
    check(not G.agents_active(log), f'{name}: no agent started (fake agent only)')


def contain_children():
    class LIMIT(ctypes.Structure):
        _fields_ = [('PerProcessUserTimeLimit', ctypes.c_int64), ('PerJobUserTimeLimit', ctypes.c_int64), ('LimitFlags', wt.DWORD),
                    ('MinimumWorkingSetSize', ctypes.c_size_t), ('MaximumWorkingSetSize', ctypes.c_size_t), ('ActiveProcessLimit', wt.DWORD),
                    ('Affinity', ctypes.c_size_t), ('PriorityClass', wt.DWORD), ('SchedulingClass', wt.DWORD)]
    class EXTENDED(ctypes.Structure):
        _fields_ = [('Basic', LIMIT), ('Io', ctypes.c_uint64 * 6), ('ProcessMemoryLimit', ctypes.c_size_t), ('JobMemoryLimit', ctypes.c_size_t),
                    ('PeakProcessMemoryUsed', ctypes.c_size_t), ('PeakJobMemoryUsed', ctypes.c_size_t)]
    k32.CreateJobObjectW.restype = wt.HANDLE; k32.GetCurrentProcess.restype = wt.HANDLE
    job = k32.CreateJobObjectW(None, None); info = EXTENDED(); info.Basic.LimitFlags = 0x2000
    ok = job and k32.SetInformationJobObject(wt.HANDLE(job), 9, ctypes.byref(info), ctypes.sizeof(info)) and k32.AssignProcessToJobObject(wt.HANDLE(job), wt.HANDLE(k32.GetCurrentProcess()))
    print('job object: children die with this script' if ok else 'job object UNAVAILABLE', flush=True)
    return job


def main():
    if not os.path.isfile(os.path.join(SRC, 'browser.exe')):
        print('missing build', SRC); return 2
    job = contain_children(); os.makedirs(SHOTS, exist_ok=True)
    anim = wt.BOOL(); u32.SystemParametersInfoW(0x1042, 0, ctypes.byref(anim), 0)
    print(f'build {SRC} version {version()}; Windows animations {"on" if anim.value else "off"}; DPI 96 only on this desktop', flush=True)
    scenario('fr'); scenario('en', 'en'); scenario('reduced', 'fr', reduced=True)
    print(f'\n{failures} failure(s)')
    del job
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
