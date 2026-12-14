"""The « Mode Annotation » banner's rectangle in the three tab layouts (bug 2026-12-14, compact column). Screen-free.

    python -I tests/annotation-banner/run.py               # at the desktop's DPI, then at 96 (DPI-unaware)
    -> build/annotation-banner/{dpi-native,dpi-96}/report.txt (+ the schematic captures *.png when a check fails)

1. tests/annotation_banner_zone_test.cpp: the band's left end cut under the column over the page (src/annotation-banner.h
   BannerCutPx) on the same device pixel as the page windows' hole, at 100 / 125 / 150 / 175 %: pure geometry.
2. tests/annotation-banner/banner_layout_host_test.cpp: src/main.cpp itself (Layout, the side column, its fold, the
   narrow window's column over the page, Mode Focus) with the banner window the mode shows, on a Windows desktop of its
   own that is never displayed (nothing reaches the screen, the mouse, the keyboard or the foreground). A stand-in
   WebView2 controller; no network, no profile, no agent (BROWSER_ANNOTATIONS_TEST=1; the mode's page script, chat and
   agents are never started). Run in a job object (KILL_ON_JOB_CLOSE): only what this run started is stopped.

Tools: tools/w64devkit, deps/webview2, deps/thorvg-1.1.3, build/lottie-backend of this checkout (or W64DEVKIT_BIN /
THORVG_INCLUDE / THORVG_LIB).
"""
from __future__ import annotations
import ctypes, ctypes.wintypes as W, os, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / 'build' / 'annotation-banner'
GXX = Path(os.environ.get('W64DEVKIT_BIN') or ROOT / 'tools' / 'w64devkit' / 'bin') / 'g++.exe'
TVG_INCLUDE = Path(os.environ.get('THORVG_INCLUDE') or ROOT / 'deps' / 'thorvg-1.1.3' / 'inc')
STRICT = ['-std=c++17', '-static', '-Wall', '-Wextra', '-Werror', '-Wno-missing-field-initializers', '-Wno-misleading-indentation',
          '-Wno-unknown-pragmas', '-Wno-cast-function-type']
PURE_LIBS = ['-ld2d1', '-ldwrite', '-lwindowscodecs', '-lole32', '-luuid', '-lgdi32', '-luser32', '-ldwmapi', '-lcomctl32',
             '-loleaut32', '-lshell32', '-lshlwapi']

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


def run_in_job(cmd: list[str], timeout: int) -> tuple[int, str]:
    """Started suspended, put in a job that kills it with the job, then resumed."""
    job = k32.CreateJobObjectW(None, None)
    info = ExtendedLimit(); info.BasicLimitInformation.LimitFlags = 0x2000   # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
    if not job or not k32.SetInformationJobObject(job, 9, ctypes.byref(info), ctypes.sizeof(info)):
        raise OSError('job object unavailable')
    env = dict(os.environ); env['BROWSER_ANNOTATIONS_TEST'] = '1'
    env['BROWSER_CHAT_FAKE_AGENT'] = str(OUT / 'no-agent-here.exe')   # named but missing: every agent refused
    try:
        proc = subprocess.Popen(cmd, cwd=ROOT, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, creationflags=0x4)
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
    """src/main.cpp stamped like a dev build (the annotation mode compiled in), as tests/update-toast/run.py builds its host."""
    sys.path.insert(0, str(ROOT / 'tools' / 'release'))
    import build as B      # noqa: E402
    import version as V    # noqa: E402
    gen = OUT / 'host-gen'
    B.write_build_info(gen, V.identity(1, 'f' * 40, 'dev'), 'VALXXII/browser-releases')
    # The Windows 8+ manifest (layered CHILD windows: the banner is one; without it CreateWindowEx refuses it).
    res = OUT / 'harness-res.o'
    subprocess.run([str(GXX.parent / 'windres.exe'), 'tests/annotations-ui/harness.rc', '-O', 'coff', '-o', str(res)], cwd=ROOT, check=True)
    thorvg = os.environ.get('THORVG_LIB') or str(B.THORVG)
    command = [GXX, '-std=c++17', '-O1', *B.WARNINGS, '-static', '-municode', '-Isrc', f'-I{gen}', '-DBROWSER_HAS_BUILD_INFO',
               '-DTVG_STATIC', f'-I{TVG_INCLUDE}', f'-I{B.SDK / "include"}', 'tests/annotation-banner/banner_layout_host_test.cpp',
               'src/native-lottie.cpp', 'src/update-core.cpp', 'src/update-package.cpp', 'src/update-toast.cpp', 'src/annotations.cpp',
               'src/agent-connect.cpp', *B.CHAT_SOURCES, res, thorvg, '-o', exe, *B.BROWSER_LIBS, *B.CHAT_LIBS]
    return [str(c) for c in command]


def main() -> int:
    sys.path.insert(0, str(ROOT / 'tests' / 'update-integration'))
    sys.path.insert(0, str(ROOT / 'tests' / 'hygiene'))
    import compile_plan as P
    import hygiene
    plan, prebuilt = P.requested(sys.argv), P.prebuilt(sys.argv)
    OUT.mkdir(parents=True, exist_ok=True)
    pure, host = OUT / 'annotation_banner_zone_test.exe', OUT / 'banner_layout_host_test.exe'
    pure_cmd = [str(GXX), *STRICT, '-Isrc', 'tests/annotation_banner_zone_test.cpp', '-o', str(pure), *PURE_LIBS]
    host_cmd = host_command(host)
    if plan:
        return P.write(plan, [('annotation_banner_zone_test', pure_cmd, ROOT), ('banner_layout_host_test (src/main.cpp)', host_cmd, ROOT)])
    if not prebuilt:
        for name, cmd in (('annotation_banner_zone_test', pure_cmd), ('banner_layout_host_test', host_cmd)):
            print(f'== compile {name}', flush=True)
            if subprocess.run(cmd, cwd=ROOT).returncode:
                print(f'FAILED: compile {name}'); return 1
    code, text = run_in_job([str(pure)], 120)
    print(text)
    if code:
        print(f'FAILED ({code}): annotation_banner_zone_test'); return code
    worst = 0
    for label, extra in (('dpi-native', []), ('dpi-96', ['--dpi-unaware'])):
        where = OUT / label; where.mkdir(parents=True, exist_ok=True)
        code, text = run_in_job([str(host), str(ROOT), str(where), *extra], 300)
        print(f'== {label}\n{text}')
        (where / 'report.txt').write_text(text, encoding='utf-8')
        log = where / 'banner-layout.log'
        if log.is_file() and any(l.startswith('AGENTS') and ' ready ' in l for l in log.read_text(encoding='utf-8', errors='replace').splitlines()):
            print(f'FAILED: {label}: an « AGENTS … ready » line in {log}'); code = code or 1
        hygiene.tidy(where, failed=bool(code))   # the reports stay; captures and data only as evidence of a failure
        worst = worst or code
    print('PASS: annotation banner (zone + host)' if not worst else f'FAILED ({worst}): banner_layout_host_test')
    return worst


if __name__ == '__main__':
    sys.exit(main())
