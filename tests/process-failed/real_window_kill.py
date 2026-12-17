"""Real window: WebView2 processes of a test browser killed while the annotation mode and the chat panel are on (crash of
14 Dec 2026 on the test server). ONLY on the test server (« Serveur OVH - PC Windows »), the screen lock held. Never on the
owner's PC.

    python -X utf8 -I tests/process-failed/real_window_kill.py <build-dir> <label> [--cases gpu,chat,both,both-reverse] [--repeat N]
    [--layout panel|comment]
    -> build/rw-pf-<label>-<layout>/report.txt (+ <case>-<n>.log: the browser's whole log of each run)

Each case: a fresh copy of <build-dir> under build/rw-pf-<label>/app (its own profile there), one local file page, the
layout « Panneau », annotation-onboarded=1, no agent at all (BROWSER_ANNOTATIONS_TEST=1 + tests/agent-guard
secure_env(agent=False): every agent refused), the home sealed. The mode is switched on by the browser's own command
(Ctrl+Maj+A's 3060, posted), the panel's page created, then processes of THIS browser's own WebView2 tree are ended by their
process id (TerminateProcess; never by name — the tree is found from this browser's process id):
  gpu           the GPU process (every view hears GPU_PROCESS_EXITED; the engine restarts it): the chat must stay open
  chat          the renderer(s) that appeared with the panel (the panel's page): the chat closes, the browser goes on
  both          the panel's renderer(s), then 100 ms later the page's (the crashed run's order): the tab's crash page, the
                mode off, the chat closed, the browser goes on
  both-reverse  the page's renderer, then the panel's
After each: is browser.exe still running, does its window answer (WM_NULL, 5 s), is there a Windows « Application Error »
window of it, and the log's ANNOTATE / CHAT / TAB / CRASH / WEBVIEW2 lines.
"""
from __future__ import annotations
import argparse, ctypes, ctypes.wintypes as W, json, os, pathlib, shutil, subprocess, sys, time

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tests' / 'agent-guard'))
import agent_guard as G   # noqa: E402

ap = argparse.ArgumentParser()
ap.add_argument('app'); ap.add_argument('label')
ap.add_argument('--cases', default='gpu,chat,both,both-reverse')
ap.add_argument('--repeat', type=int, default=1)
ap.add_argument('--layout', choices=('panel', 'comment'), default='panel', help='« Panneau » (the panel opens with the mode) or « Commentaire » (the page of the bubble is made at the start of the mode)')
args = ap.parse_args()
SRC = pathlib.Path(args.app).resolve()
BASE = ROOT / 'build' / f'rw-pf-{args.label}-{args.layout}'
APP, WORK, SITE = BASE / 'app', BASE / 'work', BASE / 'site'
u32 = ctypes.WinDLL('user32', use_last_error=True); k32 = ctypes.WinDLL('kernel32', use_last_error=True)
u32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
u32.PostMessageW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM]; u32.SetForegroundWindow.argtypes = [W.HWND]
u32.SendMessageTimeoutW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM, W.UINT, W.UINT, ctypes.POINTER(ctypes.c_size_t)]
k32.WaitForSingleObject.argtypes = [W.HANDLE, W.DWORD]; k32.OpenProcess.restype = W.HANDLE; k32.TerminateProcess.argtypes = [W.HANDLE, W.UINT]
k32.CloseHandle.argtypes = [W.HANDLE]; k32.GetExitCodeProcess.argtypes = [W.HANDLE, ctypes.POINTER(W.DWORD)]
SHORTCUT, ANNOTATE = 0x8000 + 1, 3060
out_lines: list[str] = []
T0 = time.perf_counter()
def say(s): line = f'{time.perf_counter() - T0:8.3f}  {s}'; out_lines.append(line); print(line, flush=True)


def setup():
    for _ in range(40):   # the previous run's files may still be held for a moment
        shutil.rmtree(APP, ignore_errors=True); shutil.rmtree(WORK, ignore_errors=True)
        if not APP.exists() and not WORK.exists(): break
        time.sleep(0.5)
    shutil.copytree(SRC, APP); WORK.mkdir(parents=True); SITE.mkdir(parents=True, exist_ok=True)
    (SITE / 'one.html').write_text('<!doctype html><title>one</title><body style="margin:0;background:#fff;font:16px sans-serif">'
                                   '<div style="padding:40px"><button id="buy">Acheter</button></div></body>', encoding='utf-8')
    (APP / 'session').write_text('browser-session-2\n0\n1\n' + f'"{(SITE / "one.html").as_uri()}"\n' + '0\n', encoding='utf-8', newline='\n')
    (APP / 'settings').write_text('browser-settings 1\nannotation-onboarded=1\nfocus-mode=0\n', encoding='utf-8', newline='\n')
    cfg = APP / 'annotations-chat'; cfg.mkdir(parents=True, exist_ok=True)   # « Panneau »: the panel opens with the mode; « Commentaire »: the warm bubble's page
    (cfg / 'projects.json').write_text('{"v": 1, "layout": "' + args.layout + '", "sites": {}}', encoding='utf-8')
    for p in ('prototype.log', 'sessions'):
        q = APP / p
        shutil.rmtree(q, ignore_errors=True) if q.is_dir() else (q.unlink() if q.exists() else None)


class PI(ctypes.Structure): _fields_ = [('hProcess', W.HANDLE), ('hThread', W.HANDLE), ('dwProcessId', W.DWORD), ('dwThreadId', W.DWORD)]
class SI(ctypes.Structure):
    _fields_ = [('cb', W.DWORD), ('lpReserved', W.LPWSTR), ('lpDesktop', W.LPWSTR), ('lpTitle', W.LPWSTR), ('dwX', W.DWORD), ('dwY', W.DWORD),
                ('dwXSize', W.DWORD), ('dwYSize', W.DWORD), ('dwXCountChars', W.DWORD), ('dwYCountChars', W.DWORD), ('dwFillAttribute', W.DWORD),
                ('dwFlags', W.DWORD), ('wShowWindow', W.WORD), ('cbReserved2', W.WORD), ('lpReserved2', ctypes.c_void_p),
                ('hStdInput', W.HANDLE), ('hStdOutput', W.HANDLE), ('hStdError', W.HANDLE)]
proc = None
def launch():
    global proc
    env = dict(os.environ)
    for k in list(env):
        if k.upper().startswith(('BROWSER_CHAT_', 'BROWSER_ANNOTATIONS_', 'WEBVIEW2_')): env.pop(k)
    env['BROWSER_ANNOTATIONS_TEST'] = '1'; env['BROWSER_ANNOTATIONS_CONNECT_ROOT'] = str(WORK / 'agents')
    home = WORK / 'home'
    for sub in ('AppData/Roaming', 'AppData/Local'): (home / sub).mkdir(parents=True, exist_ok=True)
    env['USERPROFILE'] = str(home); env['APPDATA'] = str(home / 'AppData' / 'Roaming'); env['LOCALAPPDATA'] = str(home / 'AppData' / 'Local')
    env['PATH'] = r'C:\Windows\System32;C:\Windows;C:\Windows\System32\WindowsPowerShell\v1.0'
    env = G.secure_env(env, work=WORK, exe=APP / 'browser.exe', agent=False)
    block = ''.join(f'{k}={v}\0' for k, v in env.items()) + '\0'
    si = SI(); si.cb = ctypes.sizeof(si); si.dwFlags = 1; si.wShowWindow = 3   # maximized
    pi = PI()
    assert k32.CreateProcessW(str(APP / 'browser.exe'), None, None, None, False, 0x00000400, ctypes.create_unicode_buffer(block), str(APP), ctypes.byref(si), ctypes.byref(pi)), ctypes.get_last_error()
    proc = pi; say(f'browser started (pid {pi.dwProcessId})')
    G.watch(pi.dwProcessId, env, log=APP / 'prototype.log', work=WORK, expect_agent=False)


def windows_of(pid: int, cls: str | None = None) -> list:
    found = []
    @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def cb(h, _):
        c = ctypes.create_unicode_buffer(64); u32.GetClassNameW(h, c, 64); p = W.DWORD(); u32.GetWindowThreadProcessId(h, ctypes.byref(p))
        if p.value == pid and u32.IsWindowVisible(h) and (cls is None or c.value == cls): found.append((h, c.value))
        return True
    u32.EnumWindows(cb, 0); return found
def main_hwnd():
    w = windows_of(proc.dwProcessId, 'LisiereBrowser'); return w[0][0] if w else None
def alive() -> bool: return k32.WaitForSingleObject(proc.hProcess, 0) != 0
def answers() -> bool:
    h = main_hwnd(); r = ctypes.c_size_t(0)
    return bool(h) and bool(u32.SendMessageTimeoutW(h, 0, 0, 0, 0x2, 5000, ctypes.byref(r)))   # WM_NULL, SMTO_ABORTIFHUNG
def error_dialog() -> bool:
    """A Windows « Application Error » box of this process (class #32770 owned by it, or by WerFault)."""
    return any(c == '#32770' for _, c in windows_of(proc.dwProcessId))


def tree() -> list[dict]:
    """This browser's WebView2 processes (read only): pid, parent, type (renderer / gpu-process / utility / ...)."""
    ps = ("Get-CimInstance Win32_Process -Filter \"Name='msedgewebview2.exe'\" | Select-Object ProcessId,ParentProcessId,CommandLine,CreationDate"
          " | ConvertTo-Json -Compress")
    raw = subprocess.run(['powershell.exe', '-NoProfile', '-Command', ps], capture_output=True, text=True).stdout.strip()
    items = json.loads(raw) if raw else []
    items = items if isinstance(items, list) else [items]
    mine, frontier = [], {proc.dwProcessId}
    while frontier:
        nxt = set()
        for it in items:
            if it['ParentProcessId'] in frontier and all(m['pid'] != it['ProcessId'] for m in mine):
                cl = it.get('CommandLine') or ''; t = 'browser'
                if '--type=' in cl: t = cl.split('--type=', 1)[1].split(' ', 1)[0].strip('"')
                mine.append({'pid': it['ProcessId'], 'parent': it['ParentProcessId'], 'type': t, 'created': it.get('CreationDate', '')}); nxt.add(it['ProcessId'])
        frontier = nxt
    return mine
def kill(pid: int, what: str):
    h = k32.OpenProcess(0x0001, False, pid)   # PROCESS_TERMINATE, this pid only
    ok = bool(h) and bool(k32.TerminateProcess(h, 1))
    if h: k32.CloseHandle(h)
    say(f'  ended {what} (pid {pid}): {"yes" if ok else "NO"}')


engine_pids: list[int] = []   # this run's WebView2 processes (by pid), ended after the browser if they stay
def quit_browser():
    try: quit_window()
    finally:
        end = time.time() + 10
        for pid in engine_pids:
            h = k32.OpenProcess(0x00100000 | 0x0001, False, pid)   # SYNCHRONIZE | PROCESS_TERMINATE, this pid only
            if not h: continue
            if k32.WaitForSingleObject(h, max(0, int((end - time.time()) * 1000))) != 0:
                k32.TerminateProcess(h, 1); say(f'  a WebView2 process of this run was still there (pid {pid}): ended')
            k32.CloseHandle(h)
        engine_pids.clear()
def quit_window():
    if not proc or not alive(): return
    h = main_hwnd()
    if h: u32.PostMessageW(h, 0x10, 0, 0)
    if k32.WaitForSingleObject(proc.hProcess, 20000) != 0:
        subprocess.run(['taskkill', '/T', '/F', '/PID', str(proc.dwProcessId)], capture_output=True); say('browser killed by its pid (did not close in 20 s)')
    else: say('browser closed')


def log_text() -> str:
    p = APP / 'prototype.log'
    return p.read_text(encoding='utf-8', errors='replace') if p.exists() else ''


def run_case(case: str, n: int) -> str:
    setup(); launch(); verdict = 'not run'
    try:
        end = time.time() + 40
        while time.time() < end and not main_hwnd(): time.sleep(0.2)
        h = main_hwnd(); assert h, 'no browser window'
        time.sleep(5.0); u32.SetForegroundWindow(h); time.sleep(0.3)
        before = {p['pid'] for p in tree() if p['type'] == 'renderer'}
        u32.PostMessageW(h, SHORTCUT, ANNOTATE, 0)
        end = time.time() + 15
        while time.time() < end and 'panel ready' not in log_text(): time.sleep(0.2)
        say(f'{case} #{n}: the mode on, the panel ' + ('ready' if 'panel ready' in log_text() else 'NOT ready in 15 s'))
        time.sleep(0.5)
        procs = tree(); renderers = [p for p in procs if p['type'] == 'renderer']; engine_pids[:] = [p['pid'] for p in procs]
        chat = [p for p in renderers if p['pid'] not in before]; page = [p for p in renderers if p['pid'] in before]
        say(f'  WebView2 tree: {", ".join(p["type"] + ":" + str(p["pid"]) for p in procs)}; the panel\'s renderer(s) {[p["pid"] for p in chat]}, the page\'s {[p["pid"] for p in page]}')
        if case == 'gpu':
            for p in procs:
                if p['type'] == 'gpu-process': kill(p['pid'], 'the GPU process')
        elif case == 'chat':
            for p in chat: kill(p['pid'], "the panel's renderer")
        elif case == 'both':
            for p in chat: kill(p['pid'], "the panel's renderer")
            time.sleep(0.1)
            for p in page: kill(p['pid'], "the page's renderer")
        elif case == 'both-reverse':
            for p in page: kill(p['pid'], "the page's renderer")
            time.sleep(0.1)
            for p in chat: kill(p['pid'], "the panel's renderer")
        time.sleep(6.0)
        engine_pids.extend(p['pid'] for p in tree() if p['pid'] not in engine_pids)   # the ones the engine started again
        a, ans, box = alive(), (alive() and answers()), (alive() and error_dialog())
        code = W.DWORD(0); k32.GetExitCodeProcess(proc.hProcess, ctypes.byref(code))
        verdict = 'BROWSER GONE (exit code 0x%08X)' % code.value if not a else ('ERROR DIALOG (crashed)' if box else ('HUNG (no answer in 5 s)' if not ans else 'alive and answering'))
        say(f'  after 6 s: {verdict}')
        lines = [l for l in log_text().splitlines() if any(k in l for k in ('CHAT panel', 'panel renderer', 'panel closed', 'ANNOTATE mode', 'CRASH PAGE', 'TAB PROCESS', 'WEBVIEW2', 'CHAT panel page lost'))]
        for l in lines[-14:]: say('    | ' + l[-170:])
    finally:
        quit_browser()
        problems = G.check_log(APP / 'prototype.log', None, expect_agent=False)
        say(f'  agent guard: {"clean" if not problems else problems}')
        if any(l.startswith('AGENTS') and ' ready ' in l for l in log_text().splitlines()): say('  AGENTS ready line: PRESENT (failure)')
        if (APP / 'prototype.log').exists(): shutil.copy2(APP / 'prototype.log', BASE / f'{case}-{n}.log')
    return verdict


def main():
    BASE.mkdir(parents=True, exist_ok=True)
    on = W.BOOL(0); u32.SystemParametersInfoW(0x1042, 0, ctypes.byref(on), 0)
    say(f"Windows animations in windows: {'ON (full motion)' if on.value else 'OFF (reduced motion)'}; layout {args.layout}; build {SRC}")
    results = []
    try:
        for c in args.cases.split(','):
            for n in range(1, args.repeat + 1):
                results.append((c, n, run_case(c, n)))
    finally:
        say('SUMMARY ' + '; '.join(f'{c} #{n}: {v}' for c, n, v in results))
        (BASE / 'report.txt').write_text('\n'.join(out_lines) + '\n', encoding='utf-8')
        shutil.rmtree(APP, ignore_errors=True); shutil.rmtree(WORK, ignore_errors=True)


if __name__ == '__main__':
    main()
