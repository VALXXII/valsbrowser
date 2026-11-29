"""A dev build started by an UNGUARDED launcher asks this computer's agents nothing (src/real-agents.h).

    python -I tests/agent-guard/unguarded_dev_launch.py --app <dev or preview build folder> [--work <folder>]

Why: about 50 test scripts start the built browser without the agent guard (no BROWSER_ANNOTATIONS_TEST). Until the rule of
26 Nov 2026 such a start rebuilt the user's real environment and asked the real Claude Code / Codex their version
(« AGENTS claude: ready <version> »). Since then a build that is not the public release looks for no agent at all unless
BROWSER_CHAT_REAL_AGENT=1 (tools/dev/launch-with-real-agents.ps1).

What it does: one short case of tests/downloads/download_navigation_e2e.py (a navigation that turns into a download: its
fixture, its CDP helpers, its Browser class's methods), with the browser started the UNGUARDED way — subprocess.Popen,
the process environment as it is, no test switch: what that harness did until #161 (it goes through agent_guard since)
and what the launchers still listed PENDING in tests/agent-guard/run_tests.py do. On a Windows desktop of its own that is
never shown: an inner Python process is started on that desktop (CreateProcessW, STARTUPINFO.lpDesktop) and the browser
it starts inherits it. Nothing reaches the screen, the mouse, the keyboard or the foreground.

Safety, checked before anything starts (refused otherwise):
  - the build is not the public release (its version.json channel) and carries the rule (its browser.exe holds the log
    text « real agents off in this build »): an older or a release build, started unguarded, WOULD ask the real CLIs;
  - neither BROWSER_CHAT_REAL_AGENT nor BROWSER_ANNOTATIONS_TEST nor BROWSER_CHAT_FAKE_AGENT reaches the launcher (the
    point is the default); API keys and agent credentials are removed (agent_guard.scrub);
  - everything runs in a KILL_ON_JOB_CLOSE job object; a watch looks at every process started below the launcher
    (agent_guard.classify: claude / codex / node…) and at the browser's log every 0.2 s, and closes the job at the
    first agent process or « AGENTS <agent>: ready / needsSignIn / <version> » line.
PASS: the case ran (the download started), the log holds the rule's line, zero « AGENTS … ready » or version line, no
agent process was seen. Report: <work>/result.json.
"""
from __future__ import annotations

import argparse
import ctypes
import ctypes.wintypes as W
import importlib.util
import json
import os
import pathlib
import re
import shutil
import sys
import threading
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
LAUNCHER = ROOT / 'tests' / 'downloads' / 'download_navigation_e2e.py'
RULE_TEXT = b'real agents off in this build'
SWITCHES = ('BROWSER_CHAT_REAL_AGENT', 'BROWSER_ANNOTATIONS_TEST', 'BROWSER_CHAT_FAKE_AGENT', 'BROWSER_CHAT_FAKE_AGENT_LAUNCH_ONLY')
# An agent detected (a state other than « not installed » / « unknown », or a version) or launched: never in this run.
AGENT_LINE = re.compile(r'AGENTS (claude|codex): (ready|needsSignIn|signingIn|installing|error)\b|AGENTS (claude|codex): \w+ \d+\.\d+|CHAT agent launch')

ap = argparse.ArgumentParser()
ap.add_argument('--app', required=True, help='a build folder (tools/release/build.py --out …), not the release channel')
ap.add_argument('--work', default=str(ROOT / 'build' / 'unguarded-dev-launch'))
ap.add_argument('--inner', action='store_true', help=argparse.SUPPRESS)
args = ap.parse_args()
APP, WORK = pathlib.Path(args.app).resolve(), pathlib.Path(args.work).resolve()
OUT = WORK / 'out'
COPY = OUT / 'app-auto'


# ================================================================ inner: the launcher's own code, on the hidden desktop
def inner() -> int:
    spec = importlib.util.spec_from_file_location('download_navigation_e2e', LAUNCHER)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)   # its definitions only: main() is not run
    result = {'case': 'direct_attachment'}
    job = mod.kill_on_close_job()
    srv = mod.http.server.ThreadingHTTPServer(('127.0.0.1', 0), mod.Fixture)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    base = f'http://127.0.0.1:{srv.server_port}'
    downloads = OUT / 'downloads'
    downloads.mkdir(parents=True, exist_ok=True)
    COPY.mkdir(parents=True)
    for f in ('browser.exe', 'WebView2Loader.dll', 'version.json'):   # the launcher's own fresh(): payload only
        if (APP / f).exists():
            shutil.copy2(APP / f, COPY / f)
    shutil.copytree(APP / 'assets', COPY / 'assets')
    import subprocess, urllib.request

    class Unguarded(mod.Browser):
        """The harness's browser, started as its unguarded version was (main before #161): its own session and settings
        files, Popen with os.environ as it is plus the DevTools port — no guarded_env, no test switch, no watch of its."""
        def __init__(self, app, base, downloads, ask, job):
            self.app, self.port = app, mod.free_port()
            self.exe = app / 'browser.exe'
            self.http = urllib.request.build_opener(urllib.request.ProxyHandler({}))
            (app / 'session').write_text(f'browser-session-2\n0\n1\n"{base}/page"\n0\n', encoding='utf-8', newline='\n')
            (app / 'settings').write_text('browser-settings 1\nrestore-tabs=1\nconfirm-close-tabs=0\n'
                                          f'download-folder={downloads}\nask-where-to-save={1 if ask else 0}\n', encoding='utf-8', newline='\n')
            env = dict(os.environ, WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS=f'--remote-debugging-port={self.port} --remote-debugging-address=127.0.0.1')
            self.proc = subprocess.Popen([str(self.exe)], cwd=app, env=env, creationflags=0x4)   # suspended: in the job first
            handle = W.HANDLE(int(self.proc._handle))
            if not mod.k32.AssignProcessToJobObject(job, handle):
                self.proc.kill(); raise OSError('AssignProcessToJobObject failed')
            mod.ntdll.NtResumeProcess(handle)
            self.sockets = []

    b = None
    try:
        assert not any(k.upper() in SWITCHES for k in os.environ), 'a switch reached the inner launcher: refused'
        b = Unguarded(COPY, base, downloads, False, job)
        result['browser_pid'] = b.proc.pid
        op = b.connect(lambda t: t.get('url', '') == base + '/page' and t.get('title') == 'OPENER', 40)
        result['page_loaded'] = bool(op)
        if op:
            before = len(b.log())
            mod.ev(op, "location.href='/files/download?name=direct.bin'")
            result['download_started'] = bool(mod.wait(lambda: 'DOWNLOAD started direct.bin' in b.log()[before:], 12))
            time.sleep(8)   # the agents' first detection has long finished by then
    except Exception as e:   # the outer process reports it
        result['error'] = repr(e)[:300]
    finally:
        if b:
            b.close()
        mod.stop_by_path(COPY)
        mod.k32.CloseHandle(job)   # its KILL_ON_JOB_CLOSE job: anything left of the copy ends here
        srv.shutdown()
    (WORK / 'inner.json').write_text(json.dumps(result, indent=1), encoding='utf-8')
    return 0


# ================================================================ outer: checks, hidden desktop, job, watch, verdict
k32 = ctypes.WinDLL('kernel32', use_last_error=True)
u32 = ctypes.WinDLL('user32', use_last_error=True)
k32.CreateJobObjectW.restype = W.HANDLE
k32.CreateJobObjectW.argtypes = [ctypes.c_void_p, W.LPCWSTR]
k32.SetInformationJobObject.argtypes = [W.HANDLE, ctypes.c_int, ctypes.c_void_p, W.DWORD]
k32.AssignProcessToJobObject.argtypes = [W.HANDLE, W.HANDLE]
k32.CloseHandle.argtypes = [W.HANDLE]
k32.ResumeThread.argtypes = [W.HANDLE]
k32.WaitForSingleObject.argtypes = [W.HANDLE, W.DWORD]
u32.CreateDesktopW.restype = W.HANDLE
u32.CloseDesktop.argtypes = [W.HANDLE]


class IoCounters(ctypes.Structure):
    _fields_ = [(n, ctypes.c_ulonglong) for n in ('r', 'w', 'o', 'rb', 'wb', 'ob')]


class BasicLimit(ctypes.Structure):
    _fields_ = [('PerProcessUserTimeLimit', ctypes.c_longlong), ('PerJobUserTimeLimit', ctypes.c_longlong),
                ('LimitFlags', W.DWORD), ('MinimumWorkingSetSize', ctypes.c_size_t), ('MaximumWorkingSetSize', ctypes.c_size_t),
                ('ActiveProcessLimit', W.DWORD), ('Affinity', ctypes.c_size_t), ('PriorityClass', W.DWORD), ('SchedulingClass', W.DWORD)]


class ExtendedLimit(ctypes.Structure):
    _fields_ = [('BasicLimitInformation', BasicLimit), ('IoInfo', IoCounters), ('ProcessMemoryLimit', ctypes.c_size_t),
                ('JobMemoryLimit', ctypes.c_size_t), ('PeakProcessMemoryUsed', ctypes.c_size_t), ('PeakJobMemoryUsed', ctypes.c_size_t)]


class SI(ctypes.Structure):
    _fields_ = [('cb', W.DWORD), ('lpReserved', W.LPWSTR), ('lpDesktop', W.LPWSTR), ('lpTitle', W.LPWSTR), ('dwX', W.DWORD), ('dwY', W.DWORD),
                ('dwXSize', W.DWORD), ('dwYSize', W.DWORD), ('dwXCountChars', W.DWORD), ('dwYCountChars', W.DWORD), ('dwFillAttribute', W.DWORD),
                ('dwFlags', W.DWORD), ('wShowWindow', W.WORD), ('cbReserved2', W.WORD), ('lpReserved2', ctypes.c_void_p),
                ('hStdInput', W.HANDLE), ('hStdOutput', W.HANDLE), ('hStdError', W.HANDLE)]


class PI(ctypes.Structure):
    _fields_ = [('hProcess', W.HANDLE), ('hThread', W.HANDLE), ('dwProcessId', W.DWORD), ('dwThreadId', W.DWORD)]


def refuse(why: str) -> int:
    print('REFUSED: ' + why, flush=True)
    return 2


def outer() -> int:
    sys.path.insert(0, str(ROOT / 'tests' / 'agent-guard'))
    import agent_guard as G
    # ---- safety before anything starts
    info = json.loads((APP / 'version.json').read_text(encoding='utf-8')) if (APP / 'version.json').is_file() else {}
    if info.get('channel') == 'release' or not info:
        return refuse(f'{APP} is a release build (or has no version.json): started unguarded it WOULD ask the real CLIs')
    exe = APP / 'browser.exe'
    if not exe.is_file() or RULE_TEXT not in exe.read_bytes():
        return refuse(f'{exe} does not carry the rule (no « real agents off in this build »): an older build would ask the real CLIs')
    env, stripped = G.scrub(dict(os.environ), keep_locations=True)
    for name in SWITCHES:
        env.pop(name, None)
    assert not any(k.upper() in SWITCHES for k in env), 'switches left: refused'
    shutil.rmtree(WORK, ignore_errors=True)
    OUT.mkdir(parents=True)
    log = COPY / 'prototype.log'
    print(f'build: {APP} (channel {info.get("channel")}, version {info.get("version")}); {len(stripped)} secret variable(s) removed', flush=True)
    # ---- the hidden desktop, the job, the inner launcher
    desk_name = f'unguarded-dev-{os.getpid()}'
    hdesk = u32.CreateDesktopW(desk_name, None, None, 0, 0x10000000, None)
    if not hdesk:
        return refuse('CreateDesktopW failed')
    job = k32.CreateJobObjectW(None, None)
    lim = ExtendedLimit(); lim.BasicLimitInformation.LimitFlags = 0x2000   # KILL_ON_JOB_CLOSE
    k32.SetInformationJobObject(job, 9, ctypes.byref(lim), ctypes.sizeof(lim))
    si = SI(); si.cb = ctypes.sizeof(si); si.lpDesktop = 'WinSta0\\' + desk_name
    pi = PI()
    cmd = f'"{sys.executable}" -I "{pathlib.Path(__file__).resolve()}" --inner --app "{APP}" --work "{WORK}"'
    block = ctypes.create_unicode_buffer(''.join(f'{k}={v}\0' for k, v in env.items()) + '\0')
    flags = 0x4 | 0x400 | 0x08000000   # CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT | CREATE_NO_WINDOW
    if not k32.CreateProcessW(None, ctypes.create_unicode_buffer(cmd), None, None, False, flags, block, str(ROOT), ctypes.byref(si), ctypes.byref(pi)):
        return refuse(f'CreateProcessW failed: {ctypes.get_last_error()}')
    k32.AssignProcessToJobObject(job, pi.hProcess)
    k32.ResumeThread(pi.hThread)
    print(f'launcher started on the hidden desktop (pid {pi.dwProcessId})', flush=True)
    # ---- the watch
    caught, seen_lines, at = [], [], 0
    end = time.monotonic() + 180
    while time.monotonic() < end and k32.WaitForSingleObject(pi.hProcess, 0) == 0x102:
        for pid, name, image in G.descendants(pi.dwProcessId):
            why = G.classify(name, image, None)
            if why:
                caught.append(why)
        try:
            data = log.read_bytes()
        except OSError:
            data = b''
        cut = data.rfind(b'\n') + 1
        for line in data[at:cut].decode('utf-8', 'replace').splitlines():
            if 'AGENTS' in line or 'CHAT agent' in line:
                seen_lines.append(line.strip())
            if AGENT_LINE.search(line):
                caught.append('log: ' + line.strip()[:300])
        at = max(at, cut)
        if caught:
            k32.CloseHandle(job); job = None   # KILL_ON_JOB_CLOSE: the launcher, the browser and anything it started
            break
        time.sleep(0.2)
    timed_out = k32.WaitForSingleObject(pi.hProcess, 0) == 0x102 and not caught
    if job:
        k32.CloseHandle(job)
    k32.WaitForSingleObject(pi.hProcess, 10000)
    k32.CloseHandle(pi.hProcess); k32.CloseHandle(pi.hThread)
    u32.CloseDesktop(hdesk)
    # ---- the verdict, from the whole log
    try:
        text = log.read_bytes().decode('utf-8', 'replace')
    except OSError:
        text = ''
    agents_lines = [l.strip() for l in text.splitlines() if 'AGENTS' in l or 'CHAT agent' in l]
    ready_lines = [l for l in agents_lines if AGENT_LINE.search(l)]
    rule_line = any('AGENTS real agents off in this build (not the public release)' in l for l in agents_lines)
    inner_result = json.loads((WORK / 'inner.json').read_text(encoding='utf-8')) if (WORK / 'inner.json').is_file() else {}
    ok = (not caught and not ready_lines and rule_line and not timed_out and inner_result.get('download_started') is True)
    result = {'pass': ok, 'build': str(APP), 'channel': info.get('channel'), 'version': info.get('version'), 'inner': inner_result,
              'caught': caught, 'timed_out': timed_out, 'rule_line': rule_line, 'agents_ready_or_version_lines': ready_lines,
              'agents_log_lines': agents_lines}
    (WORK / 'result.json').write_text(json.dumps(result, indent=1, ensure_ascii=False), encoding='utf-8')
    print('AGENTS / CHAT agent lines of the browser log:')
    for l in agents_lines or ['(none)']:
        print('   ' + l)
    print(f'case: {inner_result}')
    print(f'{"PASS" if ok else "FAIL"} unguarded dev launch: {len(ready_lines)} « AGENTS … ready / version » line(s), '
          f'{len(caught)} agent process(es) or line(s) caught, rule line {"present" if rule_line else "MISSING"}', flush=True)
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(inner() if args.inner else outer())
