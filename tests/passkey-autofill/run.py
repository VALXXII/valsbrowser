"""Passkeys: Browser does not offer a passkey under a user-name field (no window shown, no real site, no Windows dialog).

    python -I tests/passkey-autofill/run.py

Why: picking the passkey the engine suggests under the field (WebAuthn « conditional mediation ») ends, on Google
among others, in Windows' « Un problème s'est produit lors de la connexion avec votre clé d'accès » (upstream:
WebView2Feedback #5740 and a Windows Hello PRF defect). The browser's document script (src/passkey-autofill.h) makes
every page and frame see an engine without passkey autofill, so sites show their own passkey button (modal request).

What it does: serves tests/passkey-autofill/site from a local server only (a localhost page, a same-site frame and a
127.0.0.1 frame: another site, its own renderer), then runs passkey_autofill_host.exe twice, each with a fresh
temporary profile, inside a job object with KILL_ON_JOB_CLOSE. The host's window is never shown (off every monitor,
never activated). Before the page loads, the host turns on DevTools' virtual authenticator: the engine then never uses
the Windows passkey API for it, so nothing can open a Windows Security dialog.
  1. --script none: the engine as is. It must announce passkey autofill (else this test could not see the bug), and
     the modal create / get must work with the virtual authenticator (else the test bench is broken);
  2. --script browser: the browser's script, added like main.cpp does. In the page and in both frames:
     isConditionalMediationAvailable() resolves false; getClientCapabilities() says conditionalGet / conditionalCreate
     false and every other capability as in 1; a conditional get stays pending, then rejects with its signal's reason
     when aborted (and at once when the signal was already aborted); the replaced functions keep the native names,
     lengths, flags and are not constructors; no new global. Untouched (same result as in 1): the modal create and get
     (they reach the virtual authenticator: the credential created in the page comes back), mediation 'required' and
     'silent', a password request, a call on something that is not navigator.credentials, a signal that is not one.
Also checks that main.cpp adds this script to every tab (static read of the source).

Tools: tools/w64devkit and deps/webview2 of this checkout, or W64DEVKIT_BIN / WEBVIEW2_INCLUDE / WEBVIEW2_LOADER
(another checkout's copies; never junctions).
"""
from __future__ import annotations
import ctypes, ctypes.wintypes as W, functools, http.server, json, os, shutil, subprocess, sys, tempfile, threading, time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
OUT = ROOT / 'build' / 'passkey-autofill'
TOOLS = Path(os.environ.get('W64DEVKIT_BIN') or ROOT / 'tools' / 'w64devkit' / 'bin')
WV2_INCLUDE = Path(os.environ.get('WEBVIEW2_INCLUDE') or ROOT / 'deps' / 'webview2' / 'build' / 'native' / 'include')
WV2_LOADER = Path(os.environ.get('WEBVIEW2_LOADER') or WV2_INCLUDE.parent / 'x64' / 'WebView2Loader.dll')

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


def kill_on_close_job():
    job = k32.CreateJobObjectW(None, None)
    if not job:
        raise OSError('CreateJobObject failed')
    info = ExtendedLimit(); info.BasicLimitInformation.LimitFlags = 0x2000   # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
    if not k32.SetInformationJobObject(job, 9, ctypes.byref(info), ctypes.sizeof(info)):
        raise OSError('SetInformationJobObject failed')
    return job


class Quiet(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def end_headers(self):
        self.send_header('Cache-Control', 'no-store')
        super().end_headers()


def build() -> Path:
    OUT.mkdir(parents=True, exist_ok=True)
    exe = OUT / 'passkey_autofill_host.exe'
    cmd = [str(TOOLS / 'g++.exe'), '-std=c++17', '-O1', '-Wall', '-Wextra', '-Werror', '-Wno-missing-field-initializers', '-Wno-unknown-pragmas', '-static',
           '-municode', '-Isrc', f'-I{WV2_INCLUDE}', 'tests/passkey-autofill/passkey_autofill_host.cpp', '-o', str(exe), '-lole32', '-luuid', '-luser32']
    if subprocess.run(cmd, cwd=ROOT).returncode:
        sys.exit('FAILED: compile passkey_autofill_host')
    shutil.copy2(WV2_LOADER, OUT / 'WebView2Loader.dll')
    return exe


def run_host(exe: Path, url: str, script: str) -> dict:
    profile = Path(tempfile.mkdtemp(prefix='passkey-autofill-'))
    job = kill_on_close_job()
    try:
        proc = subprocess.Popen([str(exe), '--url', url, '--udf', str(profile), '--script', script, '--seconds', '60'], cwd=OUT,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, creationflags=0x4)   # CREATE_SUSPENDED: in the job first
        handle = W.HANDLE(int(proc._handle))
        if not k32.AssignProcessToJobObject(job, handle):
            proc.kill(); raise OSError('AssignProcessToJobObject failed')
        ntdll.NtResumeProcess(handle)
        try:
            out, _ = proc.communicate(timeout=150)
        except subprocess.TimeoutExpired:
            proc.kill(); out, _ = proc.communicate()
    finally:
        k32.CloseHandle(job)   # KILL_ON_JOB_CLOSE: the engine's processes end here too
        for _ in range(20):
            shutil.rmtree(profile, ignore_errors=True)
            if not profile.exists():
                break
            time.sleep(0.5)
    text = out.decode('utf-8', 'replace')
    results = {}
    for line in text.splitlines():
        if line.startswith('RESULTS '):
            raw = json.loads(line[8:])
            results = json.loads(raw) if isinstance(raw, str) else raw
    (OUT / f'results-{script}.json').write_text(json.dumps(results, indent=1, ensure_ascii=False), encoding='utf-8')
    if not results.get('done') or any(line.startswith(('ENGINE FAILED', 'LOAD FAILED', 'WebView2Loader', 'VIRTUAL FAILED', 'SCRIPT FAILED'))
                                      for line in text.splitlines()):
        print(text)
    return results


def summary(name: str, r: dict) -> str:
    if not r:
        return f'    {name}: no result'
    caps = r.get('caps')
    caps = caps if caps == 'absent' else (caps.get('v') if caps.get('ok') else caps.get('e'))
    if isinstance(caps, dict):
        caps = {k: caps[k] for k in ('conditionalGet', 'conditionalCreate') if k in caps}
    line = f'    {name}: isConditionalMediationAvailable {r.get("isCMA")}, capabilities {caps}, conditional {r.get("conditional")}'
    if 'modal' in r:
        line += f', modal get {r["modal"]}'
    return line


def check_frame(name: str, ref: dict, got: dict, failures: list, created_id) -> None:
    def bad(what):
        failures.append(f'{name}: {what}')
    if not got or got.get('error') or got.get('pkc') != 'function':
        bad(f'no result ({got.get("error") if got else "nothing"})'); return
    if got.get('isCMA') != {'ok': True, 'v': False}:
        bad(f'isConditionalMediationAvailable() gave {got.get("isCMA")}, not false')
    if ref.get('caps') == 'absent':
        if got.get('caps') != 'absent':
            bad('getClientCapabilities appeared')
    else:
        rc, gc = ref['caps'], got.get('caps') or {}
        if not gc.get('ok'):
            bad(f'getClientCapabilities() failed: {gc.get("e")}')
        else:
            rv, gv = dict(rc.get('v') or {}), dict(gc['v'])
            if gv.get('conditionalGet') is not False or gv.get('conditionalCreate') is not False:
                bad(f'getClientCapabilities() says conditionalGet {gv.get("conditionalGet")}, conditionalCreate {gv.get("conditionalCreate")}')
            for k in ('conditionalGet', 'conditionalCreate'):
                rv.pop(k, None); gv.pop(k, None)
            if rv != gv:
                bad(f'other capabilities changed: {rv} -> {gv}')
    if got.get('shapes') != ref.get('shapes'):
        bad(f'function shapes changed: {ref.get("shapes")} -> {got.get("shapes")}')
    c = got.get('conditional') or {}
    if c.get('before') != 'pending' or c.get('after') != 'rejected' or c.get('sameReason') is not True:
        bad(f'conditional get: {c} (want pending, then rejected with the signal\'s reason)')
    if got.get('preAborted') != 'rejected with the reason':
        bad(f'conditional get with an aborted signal: {got.get("preAborted")}')
    for key in ('illegal', 'badSignal'):
        rk, gk = (ref.get(key) or {}).get('e', '').split(':')[0], (got.get(key) or {}).get('e', '').split(':')[0]
        if (got.get(key) or {}).get('ok') or rk != gk:
            bad(f'{key}: {ref.get(key)} -> {got.get(key)}')
    if 'modal' in ref:
        m = got.get('modal') or {}
        if not m.get('ok') or not created_id or m.get('v') != created_id:
            bad(f'modal get did not reach the virtual authenticator: {m} (created {created_id})')
        for key in ('required', 'silent', 'password'):
            if got.get(key) != ref.get(key):
                bad(f'{key}: {ref.get(key)} -> {got.get(key)}')
    added = sorted(set(got.get('globals') or []) - set(ref.get('globals') or []))
    if added:
        bad(f'new globals: {added}')


def main() -> int:
    failures = []
    main_cpp = (ROOT / 'src' / 'main.cpp').read_text(encoding='utf-8')
    if 'AddScriptToExecuteOnDocumentCreated(NativeChrome::Passkey::NoAutofillScript' not in main_cpp:
        failures.append('main.cpp does not add NativeChrome::Passkey::NoAutofillScript to the tabs')
    exe = build()
    server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), functools.partial(Quiet, directory=str(HERE / 'site')))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    url = f'http://localhost:{server.server_address[1]}/top.html'
    try:
        ref = run_host(exe, url, 'none')
        print('  --script none (the engine as is):')
        for k in ('top', 'sameFrame', 'crossFrame'):
            print(summary(k, ref.get(k)))
        top = ref.get('top') or {}
        if not ref.get('done') or not top:
            failures.append(f'the reference run gave no result: the environment cannot run this test ({ref.get("error")})')
        else:
            if top.get('isCMA') != {'ok': True, 'v': True}:
                failures.append(f'without the script the engine does not offer passkey autofill ({top.get("isCMA")}): this test cannot see the bug')
            if not (top.get('create') or {}).get('ok') or (top.get('modal') or {}).get('v') != top['create'].get('v'):
                failures.append(f'the virtual authenticator does not work here (create {top.get("create")}, get {top.get("modal")}): the test bench is broken')
        got = run_host(exe, url, 'browser')
        print('  --script browser (src/passkey-autofill.h):')
        for k in ('top', 'sameFrame', 'crossFrame'):
            print(summary(k, got.get(k)))
        if not got.get('done'):
            failures.append(f'the run with the script gave no result ({got.get("error")})')
        else:
            created = ((got.get('top') or {}).get('create') or {})
            if not created.get('ok'):
                failures.append(f'top: create failed with the script: {created}')
            for k in ('top', 'sameFrame', 'crossFrame'):
                check_frame(k, ref.get(k) or {}, got.get(k) or {}, failures, created.get('v'))
    finally:
        server.shutdown()
    for f in failures:
        print('FAILED: ' + f)
    print('passkey autofill: ' + ('FAILED' if failures else 'OK (no passkey offered under the field, page and frames; modal requests untouched)'))
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
