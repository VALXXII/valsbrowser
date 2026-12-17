"""A WebView2 process fails while the annotation mode and the chat are on (crash of 14 Dec 2026 on the test server). Screen-free.

    python -I tests/process-failed/run.py      -> build/process-failed/report.txt (+ process-failed.log)

tests/process-failed/process_failed_host_test.cpp: src/main.cpp itself (its window, the annotation mode started by its own
command, the chat panel and bubble, the tab's crash page) with a stand-in WebView2 engine that raises ProcessFailed of every
kind on the chat's view and on the page's view, alone and in a row, on a Windows desktop of its own that is never displayed
(nothing reaches the screen, the mouse, the keyboard or the foreground). No network, no profile (everything under
build/process-failed), no agent: the environment comes from tests/agent-guard (agent=False: every agent refused; the
browser's test switch on, the « user's » folders redirected under build/), its log is checked for any « AGENTS … ready »
line. Run in a job object (KILL_ON_JOB_CLOSE): only what this run started is stopped.

Tools: tools/w64devkit, deps/webview2, deps/thorvg-1.1.3, build/lottie-backend of this checkout (or W64DEVKIT_BIN /
THORVG_INCLUDE / THORVG_LIB).
"""
from __future__ import annotations
import ctypes, ctypes.wintypes as W, os, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / 'build' / 'process-failed'
GXX = Path(os.environ.get('W64DEVKIT_BIN') or ROOT / 'tools' / 'w64devkit' / 'bin') / 'g++.exe'
TVG_INCLUDE = Path(os.environ.get('THORVG_INCLUDE') or ROOT / 'deps' / 'thorvg-1.1.3' / 'inc')

k32 = ctypes.WinDLL('kernel32', use_last_error=True)
ntdll = ctypes.WinDLL('ntdll')
k32.CreateJobObjectW.restype = W.HANDLE
k32.CreateJobObjectW.argtypes = [ctypes.c_void_p, W.LPCWSTR]
k32.SetInformationJobObject.argtypes = [W.HANDLE, ctypes.c_int, ctypes.c_void_p, W.DWORD]
k32.AssignProcessToJobObject.argtypes = [W.HANDLE, W.HANDLE]
k32.CloseHandle.argtypes = [W.HANDLE]
ntdll.NtResumeProcess.argtypes = [W.HANDLE]


class IoCounters(ctypes.Structure):
    _fields_ = [(n, ctypes.c_ulonglong) for n in ('r', 'w', 'o', 'rb', 'wb', 'ob')]


class BasicLimit(ctypes.Structure):
    _fields_ = [('PerProcessUserTimeLimit', ctypes.c_longlong), ('PerJobUserTimeLimit', ctypes.c_longlong),
                ('LimitFlags', W.DWORD), ('MinimumWorkingSetSize', ctypes.c_size_t), ('MaximumWorkingSetSize', ctypes.c_size_t),
                ('ActiveProcessLimit', W.DWORD), ('Affinity', ctypes.c_size_t), ('PriorityClass', W.DWORD), ('SchedulingClass', W.DWORD)]


class ExtendedLimit(ctypes.Structure):
    _fields_ = [('BasicLimitInformation', BasicLimit), ('IoInfo', IoCounters), ('ProcessMemoryLimit', ctypes.c_size_t),
                ('JobMemoryLimit', ctypes.c_size_t), ('PeakProcessMemoryUsed', ctypes.c_size_t), ('PeakJobMemoryUsed', ctypes.c_size_t)]


def guarded_env() -> dict:
    """The repository's agent guard (tests/agent-guard): no agent at all, the user's folders redirected under build/."""
    sys.path.insert(0, str(ROOT / 'tests' / 'agent-guard'))
    import agent_guard as G   # noqa: E402
    env = G.secure_env(dict(os.environ), work=OUT / 'guard', agent=False)
    env['BROWSER_CHAT_FAKE_AGENT'] = str(OUT / 'no-agent-here.exe')   # named but missing: every agent refused (checked by the host too)
    return env


def run_in_job(cmd: list[str], timeout: int) -> tuple[int, str]:
    """Started suspended, put in a job that kills it with the job, then resumed."""
    job = k32.CreateJobObjectW(None, None)
    info = ExtendedLimit(); info.BasicLimitInformation.LimitFlags = 0x2000   # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
    if not job or not k32.SetInformationJobObject(job, 9, ctypes.byref(info), ctypes.sizeof(info)):
        raise OSError('job object unavailable')
    try:
        proc = subprocess.Popen(cmd, cwd=ROOT, env=guarded_env(), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, creationflags=0x4)
        handle = W.HANDLE(int(proc._handle))
        if not k32.AssignProcessToJobObject(job, handle):
            proc.kill(); raise OSError('AssignProcessToJobObject failed')
        ntdll.NtResumeProcess(handle)
        try:
            out, _ = proc.communicate(timeout=timeout)
        except subprocess.TimeoutExpired:
            proc.kill(); out, _ = proc.communicate(); return 124, out.decode('utf-8', 'replace') + '\nTIMEOUT'
        return proc.returncode, out.decode('utf-8', 'replace')
    finally:
        k32.CloseHandle(job)


def host_command(exe: Path) -> list[str]:
    """src/main.cpp stamped like a dev build (the annotation mode compiled in), as tests/annotation-banner/run.py builds its host."""
    sys.path.insert(0, str(ROOT / 'tools' / 'release'))
    import build as B      # noqa: E402
    import version as V    # noqa: E402
    gen = OUT / 'host-gen'
    B.write_build_info(gen, V.identity(1, 'f' * 40, 'dev'), 'VALXXII/browser-releases')
    # The Windows 8+ manifest (layered CHILD windows: the band is one; without it CreateWindowEx refuses it).
    res = OUT / 'harness-res.o'
    subprocess.run([str(GXX.parent / 'windres.exe'), 'tests/annotations-ui/harness.rc', '-O', 'coff', '-o', str(res)], cwd=ROOT, check=True)
    thorvg = os.environ.get('THORVG_LIB') or str(B.THORVG)
    command = [GXX, '-std=c++17', '-O1', *B.WARNINGS, '-static', '-municode', '-Isrc', f'-I{gen}', '-DBROWSER_HAS_BUILD_INFO',
               '-DTVG_STATIC', f'-I{TVG_INCLUDE}', f'-I{B.SDK / "include"}', 'tests/process-failed/process_failed_host_test.cpp',
               'src/native-lottie.cpp', 'src/update-core.cpp', 'src/update-package.cpp', 'src/update-toast.cpp', 'src/annotations.cpp',
               'src/agent-connect.cpp', *B.CHAT_SOURCES, res, thorvg, '-o', exe, *B.BROWSER_LIBS, *B.CHAT_LIBS]
    return [str(c) for c in command]


def main() -> int:
    sys.path.insert(0, str(ROOT / 'tests' / 'update-integration'))
    sys.path.insert(0, str(ROOT / 'tests' / 'hygiene'))
    sys.path.insert(0, str(ROOT / 'tests' / 'agent-guard'))
    import compile_plan as P
    import hygiene
    import agent_guard as G
    plan, prebuilt = P.requested(sys.argv), P.prebuilt(sys.argv)
    OUT.mkdir(parents=True, exist_ok=True)
    host = OUT / 'process_failed_host_test.exe'
    host_cmd = host_command(host)
    if plan:
        return P.write(plan, [('process_failed_host_test (src/main.cpp)', host_cmd, ROOT)])
    if not prebuilt:
        print('== compile process_failed_host_test', flush=True)
        if subprocess.run(host_cmd, cwd=ROOT).returncode:
            print('FAILED: compile process_failed_host_test'); return 1
    where = OUT / 'run'; where.mkdir(parents=True, exist_ok=True)
    code, text = run_in_job([str(host), str(ROOT), str(where)], 600)
    print(text)
    (where / 'report.txt').write_text(text, encoding='utf-8')
    log = where / 'process-failed.log'
    try:
        G.check_agents_quiet(log)
    except G.AgentGuardError as e:
        print(f'FAILED: {e}'); code = code or 1
    if log.is_file() and any(l.startswith('AGENTS') and ' ready ' in l for l in log.read_text(encoding='utf-8', errors='replace').splitlines()):
        print(f'FAILED: an « AGENTS … ready » line in {log}'); code = code or 1
    hygiene.tidy(where, failed=bool(code))   # the report and the log stay; the rest only as evidence of a failure
    print('PASS: process failed (chat panel, bubble, page, both in a row)' if not code else f'FAILED ({code}): process_failed_host_test')
    return code


if __name__ == '__main__':
    sys.exit(main())
