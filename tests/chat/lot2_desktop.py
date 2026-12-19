#!/usr/bin/env python3
"""The test browser on a Windows desktop of its own — the lot 2 journeys (O8 first launch, O10 permission keyboard) run
in the REAL browser without a window on the user's screen (design/annotation-plan-2026-11-24.md §3.2).

A second desktop of the session (CreateDesktop) is never displayed: its windows are real (the browser, its bubble, its
panel, the WebView2 pages all run and draw, 60 images a second), but nothing reaches the screen, the mouse, the keyboard
or the foreground of the user's own desktop — the browser cannot even take the foreground there. Everything is driven
from inside:
  - the pages (the site, the chat) through DevTools, on a loopback port of this copy only;
  - the browser's own windows through messages posted from a thread that lives on that desktop (its shortcuts, the
    band's buttons), and through UI Automation run by a helper process started on that desktop;
  - keys through messages posted to the window that really holds the keyboard there (the focus chain is the product's).
No SendInput, no screen capture. With `real_window=True` the same code runs on the user's desktop (night round only).

Guards, as tests/chat/chat_qa.py: a COPY of the build under build/, a brand-new profile, BROWSER_ANNOTATIONS_TEST=1,
agent configurations redirected under build/, the fake agent only, and the « user's » folders (USERPROFILE, APPDATA,
LOCALAPPDATA, PATH) of the browser redirected to an empty home under build/ — a real Claude / Codex CLI of this computer
cannot be seen, run or signed in. Every process is in a job object closed with the runner (KILL_ON_JOB_CLOSE).
"""
from __future__ import annotations
import ctypes
import ctypes.wintypes as W
import json
import os
import pathlib
import queue
import re
import shutil
import subprocess
import sys
import threading
import time

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(ROOT / 'tests' / 'agent-guard'))
import agent_guard as G         # noqa: E402  (the fake agent or none: never this computer's own Claude Code / Codex)
import chat_qa as C            # noqa: E402  (DevTools helpers, log, tutorial guard)
from chat_qa import Q          # noqa: E402
import chat_qa_comment as CC   # noqa: E402
import chat_qa_comment_v2 as V   # noqa: E402
import chat_qa_comment_v5b as V5  # noqa: E402

u32 = ctypes.WinDLL('user32', use_last_error=True)
k32 = ctypes.WinDLL('kernel32', use_last_error=True)
u32.CreateDesktopW.restype = W.HANDLE
u32.CreateDesktopW.argtypes = [W.LPCWSTR, W.LPCWSTR, ctypes.c_void_p, W.DWORD, W.DWORD, ctypes.c_void_p]
u32.SetThreadDesktop.argtypes = [W.HANDLE]
u32.CloseDesktop.argtypes = [W.HANDLE]
u32.PostMessageW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM]
k32.CreateJobObjectW.restype = W.HANDLE
k32.OpenProcess.restype = W.HANDLE
k32.TerminateJobObject.argtypes = [W.HANDLE, W.UINT]
k32.AssignProcessToJobObject.argtypes = [W.HANDLE, W.HANDLE]
k32.WaitForSingleObject.argtypes = [W.HANDLE, W.DWORD]
k32.CloseHandle.argtypes = [W.HANDLE]
k32.ResumeThread.argtypes = [W.HANDLE]
k32.GetExitCodeProcess.argtypes = [W.HANDLE, ctypes.POINTER(W.DWORD)]
WM_KEYDOWN, WM_KEYUP, WM_CLOSE, WM_APP = 0x0100, 0x0101, 0x0010, 0x8000
BANNER_CHAT, BANNER_COMMENT = 3, 4   # src/annotation-banner.h, BannerHit
PANEL = C.PANEL


class STARTUPINFO(ctypes.Structure):
    _fields_ = [('cb', W.DWORD), ('lpReserved', W.LPWSTR), ('lpDesktop', W.LPWSTR), ('lpTitle', W.LPWSTR), ('dwX', W.DWORD), ('dwY', W.DWORD),
                ('dwXSize', W.DWORD), ('dwYSize', W.DWORD), ('dwXCountChars', W.DWORD), ('dwYCountChars', W.DWORD), ('dwFillAttribute', W.DWORD),
                ('dwFlags', W.DWORD), ('wShowWindow', W.WORD), ('cbReserved2', W.WORD), ('lpReserved2', ctypes.c_void_p),
                ('hStdInput', W.HANDLE), ('hStdOutput', W.HANDLE), ('hStdError', W.HANDLE)]


class PROCESS_INFORMATION(ctypes.Structure):
    _fields_ = [('hProcess', W.HANDLE), ('hThread', W.HANDLE), ('dwProcessId', W.DWORD), ('dwThreadId', W.DWORD)]


class _BASIC(ctypes.Structure):
    _fields_ = [('a', ctypes.c_int64), ('b', ctypes.c_int64), ('LimitFlags', W.DWORD), ('c', ctypes.c_size_t), ('d', ctypes.c_size_t),
                ('e', W.DWORD), ('f', ctypes.c_size_t), ('g', W.DWORD), ('h', W.DWORD)]


class _EXT(ctypes.Structure):
    _fields_ = [('Basic', _BASIC), ('Io', ctypes.c_uint64 * 6), ('i', ctypes.c_size_t), ('j', ctypes.c_size_t), ('k', ctypes.c_size_t), ('l', ctypes.c_size_t)]


class GUITHREADINFO(ctypes.Structure):
    _fields_ = [('cbSize', W.DWORD), ('flags', W.DWORD), ('hwndActive', W.HWND), ('hwndFocus', W.HWND), ('hwndCapture', W.HWND),
                ('hwndMenuOwner', W.HWND), ('hwndMoveSize', W.HWND), ('hwndCaret', W.HWND), ('rcCaret', W.RECT)]


def reset_tree(dst, src):
    """`dst` made a fresh copy of `src` without removing `dst` itself (a running server has it as its working folder)."""
    dst.mkdir(parents=True, exist_ok=True)
    for child in dst.iterdir():
        if child.is_dir():
            shutil.rmtree(child, ignore_errors=True)
        else:
            try:
                child.unlink()
            except OSError:
                pass
    shutil.copytree(src, dst, dirs_exist_ok=True)


def new_job():
    job = k32.CreateJobObjectW(None, None)
    info = _EXT(); info.Basic.LimitFlags = 0x2000   # KILL_ON_JOB_CLOSE
    k32.SetInformationJobObject(W.HANDLE(job), 9, ctypes.byref(info), ctypes.sizeof(info))
    return job


def class_of(h):
    n = ctypes.create_unicode_buffer(128); u32.GetClassNameW(h, n, 128); return n.value


class Browser:
    """One test browser (a copy of the build, its own data, its own ports) on its own desktop."""

    def __init__(self, name, page_port, cdp_port, real_window=False, build=None):
        self.name, self.real_window = name, real_window
        build = build or os.environ.get('CHAT_QA_BUILD') or 'lot2-app'
        self.src = ROOT / 'build' / build
        self.tools = ROOT / 'build' / (build + '-test')
        self.app = ROOT / 'build' / (name + '-app')
        self.work = ROOT / 'build' / (name + '-work')
        self.out = ROOT / 'build' / 'chat-qa' / name
        self.site = self.work / 'site'
        self.home = self.work / 'home'             # the « new user's » computer: USERPROFILE of the test browser
        self.page_port, self.cdp_port = page_port, cdp_port
        self.base = f'http://127.0.0.1:{page_port}/'
        self.url = self.base + 'landing.html'
        self.pid = 0; self.hproc = None; self.job = None; self.session_job = new_job(); self.server = None
        self.guard = None   # the agent guard's watch of the browser this launch started (tests/agent-guard, layer 3)
        # The test's fake CLIs (tests/acp/fake_cli.cpp copied as claude.exe / codex.exe into self.home) and the compiled
        # fake-cli.exe they are copies of: proven by the guard before the launch (agent_guard.prove_fake_clis), the only
        # claude.exe / codex.exe its watch lets run. A copy that is not declared here is stopped like a real CLI.
        self.fake_clis = []; self.fake_cli_source = None
        self.hdesk = None; self.desk_name = None; self._q = None
        # the helpers of tests/chat read these module values at call time (as tests/chat/chat_qa_uia_offscreen.py does)
        C.SRC, C.TOOLS, C.APP, C.WORK, C.SITE, C.AGENTS, C.LOG = self.src, self.tools, self.app, self.work, self.site, self.work / 'agent-configs', self.app / 'prototype.log'
        C.QA = self.out; C.PORT_PAGE = page_port; C.URL = self.base
        Q.SRC, Q.APP, Q.QA, Q.PORT, Q.URL = self.src, self.app, self.out, cdp_port, self.base
        for p in (self.app, self.work, self.out):
            assert p.resolve().is_relative_to(ROOT / 'build'), f'unsafe folder {p}'
        self.out.mkdir(parents=True, exist_ok=True)
        if not real_window:
            self.desk_name = f'lot2-{name}-{os.getpid()}'
            self.hdesk = u32.CreateDesktopW(self.desk_name, None, None, 0, 0x10000000, None)   # GENERIC_ALL
            if not self.hdesk:
                raise ctypes.WinError(ctypes.get_last_error())
        self._q = queue.Queue()
        threading.Thread(target=self._desk_thread, daemon=True).start()

    # ------------------------------------------------------------ the desktop
    def _desk_thread(self):
        if self.hdesk and not u32.SetThreadDesktop(self.hdesk):
            print('SetThreadDesktop failed', ctypes.get_last_error(), flush=True)
        while True:
            fn, out = self._q.get()
            try:
                out.put((True, fn()))
            except BaseException as e:   # a helper may raise SystemExit (Q.front)
                out.put((False, e))

    def desk(self, fn, timeout=90):
        """Runs `fn` on the thread that lives on the browser's desktop (window enumeration, posted messages)."""
        out = queue.Queue(); self._q.put((fn, out))
        ok, v = out.get(timeout=timeout)
        if not ok:
            raise v
        return v

    def spawn(self, cmd, cwd, env, extra_flags=0, stdout=None):
        """CreateProcess on the browser's desktop, suspended, put in the launch's job, then resumed."""
        si = STARTUPINFO(); si.cb = ctypes.sizeof(si)
        if self.desk_name:
            si.lpDesktop = 'WinSta0\\' + self.desk_name
        inherit = False
        if stdout is not None:
            si.dwFlags |= 0x100; si.hStdOutput = stdout; si.hStdError = stdout; inherit = True   # STARTF_USESTDHANDLES
        pi = PROCESS_INFORMATION()
        block = ''.join(f'{k}={v}\0' for k, v in sorted(env.items(), key=lambda kv: kv[0].upper())) + '\0'
        line = ctypes.create_unicode_buffer(subprocess.list2cmdline([str(c) for c in cmd]))
        if not k32.CreateProcessW(None, line, None, None, inherit, 0x00000400 | 0x00000004 | extra_flags, ctypes.create_unicode_buffer(block), str(cwd), ctypes.byref(si), ctypes.byref(pi)):
            raise ctypes.WinError(ctypes.get_last_error())
        k32.AssignProcessToJobObject(self.job or self.session_job, pi.hProcess)
        k32.ResumeThread(pi.hThread); k32.CloseHandle(pi.hThread)
        return pi.dwProcessId, pi.hProcess

    # ------------------------------------------------------------ launch / quit
    def base_env(self):
        env = dict(os.environ)
        for k in list(env):
            if k.upper().startswith(('BROWSER_CHAT_', 'BROWSER_ANNOTATIONS_')):
                env.pop(k)
        env['WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS'] = (f'--remote-debugging-port={self.cdp_port} --remote-allow-origins=http://127.0.0.1:{self.cdp_port} '
                                                        '--disable-features=CalculateNativeWinOcclusion --disable-backgrounding-occluded-windows')
        env['BROWSER_ANNOTATIONS_CONNECT_ROOT'] = str(self.work / 'agent-configs')
        env['BROWSER_ANNOTATIONS_TEST'] = '1'
        env['BROWSER_CHAT_PANEL_IDLE_MS'] = '60000'; env['BROWSER_CHAT_AGENT_IDLE_MS'] = '600000'
        # the new user's computer: no Claude / Codex CLI of this machine can be found (src/agent-runtime.cpp, CliCandidates)
        env['USERPROFILE'] = str(self.home)
        env['APPDATA'] = str(self.home / 'AppData' / 'Roaming')
        env['LOCALAPPDATA'] = str(self.home / 'AppData' / 'Local')
        windir = os.environ.get('SystemRoot', r'C:\Windows')
        env['PATH'] = f'{windir}\\System32;{windir}'
        return env

    def launch(self, env=None, fresh=True, prepare=None):
        """Starts the browser on the landing page. fresh: a brand-new profile (the copy is made again from the build);
        else the profile of the previous launch is kept (a second launch of the same user). `prepare()` runs once the
        copy and the empty home exist, before the browser starts: what this journey's user already has on the computer."""
        assert not self.pid, 'already running'
        # The agent guard first (tests/agent-guard/agent_guard.py, layer 2): the environment is checked BEFORE anything is
        # copied or started — the fake agent named is this build's own (or none: the browser then refuses every agent), the
        # test switch on, keys and agent credentials stripped, the « user's » folders and PATH under this work folder, the
        # browser.exe a copy under build/. AgentGuardError otherwise, and nothing has started.
        full = self.base_env(); full.update(env or {})
        named = bool(full.get('BROWSER_CHAT_FAKE_AGENT'))
        full = G.secure_env(full, work=self.work, exe=self.app / 'browser.exe', fake=self.tools / G.FAKE_NAME if named else None, agent=named)
        G.check_marker(self.work)   # a previous launch of this suite was stopped by the guard: stop here
        if fresh:
            self.fake_clis = []   # the home is made again: nothing of the previous launch is declared any more
            shutil.rmtree(self.app, ignore_errors=True)
            shutil.copytree(self.src, self.app)
            shutil.rmtree(self.home, ignore_errors=True)
            reset_tree(self.site, ROOT / 'sandbox' / 'chat' / 'site')   # the page server of this suite keeps serving that folder
            shutil.rmtree(self.work / 'agent-configs', ignore_errors=True)
        else:
            shutil.rmtree(self.app / 'sessions', ignore_errors=True)
        for sub in ('AppData/Roaming/Claude', 'AppData/Local', 'home/.codex'):
            (self.work / 'agent-configs' / sub).mkdir(parents=True, exist_ok=True)
        for sub in ('AppData/Roaming', 'AppData/Local'):
            (self.home / sub).mkdir(parents=True, exist_ok=True)
        (self.app / 'session').write_text('browser-session-2\n0\n1\n' + json.dumps(self.url) + '\n0\n', encoding='utf-8', newline='\n')
        C.mark_tutorial_seen(self.app); C._tutorial_said = False   # #125: only tests/onboarding/ tests the tutorial
        if prepare:
            prepare()
        if self.server is None:
            self.server = subprocess.Popen([sys.executable, str(ROOT / 'sandbox' / 'chat' / 'serve.py'), '--root', str(self.site), '--port', str(self.page_port)],
                                           cwd=str(self.site), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=0x08000000)
            h = k32.OpenProcess(0x0101, False, self.server.pid)
            if h:
                k32.AssignProcessToJobObject(self.session_job, h); k32.CloseHandle(h)
        assert full.get('BROWSER_ANNOTATIONS_TEST') == '1' and pathlib.Path(full['BROWSER_ANNOTATIONS_CONNECT_ROOT']).resolve().is_relative_to(ROOT / 'build'), 'unsafe environment'
        assert pathlib.Path(full['USERPROFILE']).resolve().is_relative_to(ROOT / 'build'), 'the test browser must not see the real user folders'
        # the fake CLIs installed by prepare() (or kept from the previous launch), proven BEFORE anything starts
        proofs = G.prove_fake_clis(self.fake_clis, source=self.fake_cli_source, work=self.work)
        self.job = new_job()
        self.pid, self.hproc = self.spawn([self.app / 'browser.exe'], self.app, full)
        (self.app / 'qa.pid').write_text(str(self.pid))
        # layer 3: watched until it ends — an agent that is not the fake one (a process under it, a launch line in its log)
        # ends THIS browser's process tree (by process id) and stops the run
        self.guard = G.watch(self.pid, full, log=self.app / 'prototype.log', work=self.work, fake_clis=proofs)
        # Ready = the browser itself says the landing page is loaded (« NAVIGATION OK ») and its log has gone quiet (the
        # content blocker of a new profile is installed). The page is the browser's own restore of the session: it is
        # WAITED for, never asked again. A Page.navigate sent here after 10 s (first version of this harness) replaced the
        # restore's navigation while a new profile's UI was still busy (9 to 11 s, the content blocker's files being
        # copied) and made the « NAVIGATION FAILED … WebErrorStatus=9 » it was meant to work around (found by
        # VALXXII/fix-restore-first-load). A restore that does not load in 90 s is a failed launch, said as such.
        ok = False; started = time.time(); self.load_seconds = None

        log_from = len(C.log_text()) if not fresh else 0   # a second launch writes after the first one's lines

        def loaded():
            try:
                return ('NAVIGATION OK ' + self.url) in C.log_text()[log_from:] and C.ws_for(self.base) is not None
            except Exception:
                return False
        while time.time() - started < 90 and self.alive():
            if loaded():
                ok = True; self.load_seconds = round(time.time() - started, 1); break
            time.sleep(0.3)
        size = -1; quiet = time.time()
        while ok and time.time() - quiet < 1.5 and time.time() - started < 100:   # the log quiet for 1.5 s
            n = len(C.log_text())
            if n != size:
                size, quiet = n, time.time()
            time.sleep(0.25)
        return bool(ok and loaded())

    def alive(self):
        if not self.hproc:
            return False
        code = W.DWORD(); k32.GetExitCodeProcess(self.hproc, ctypes.byref(code)); return code.value == 259

    def quit(self):
        """Closes the browser as the user does (its window's close), then makes sure nothing of this launch is left."""
        if not self.pid:
            return True
        clean = False
        try:
            h = self.main_window()
            if h:
                self.desk(lambda: u32.PostMessageW(h, WM_CLOSE, 0, 0))
            clean = k32.WaitForSingleObject(self.hproc, 20000) == 0
        except Exception:
            pass
        k32.TerminateJobObject(self.job, 1); time.sleep(0.4)
        k32.CloseHandle(self.job); k32.CloseHandle(self.hproc)
        self.pid, self.hproc, self.job = 0, None, None
        guard, self.guard = self.guard, None
        if guard:   # the guard's verdict on this launch: AgentGuardError if it caught an agent that is not the fake one
            guard.stop()
            try:   # every process the watch saw under this browser (proof of what ran: the fake CLI, the fake agent, no node.exe)
                with open(self.out / 'guard-seen.jsonl', 'a', encoding='utf-8') as f:
                    f.write(json.dumps({'browserPid': guard.pid, 'at': time.strftime('%Y-%m-%d %H:%M:%S'),
                                        'processes': sorted({(n, i or '') for n, i in guard.seen.values()})}, ensure_ascii=False) + '\n')
            except OSError:
                pass
            guard.check()
        return clean

    def close(self):
        """End of the suite: the browser, the page server, the desktop."""
        try:
            self.quit()
        finally:
            k32.TerminateJobObject(self.session_job, 1); k32.CloseHandle(self.session_job); self.server = None
            time.sleep(0.5)
            if self.hdesk:
                for _ in range(20):   # the desktop closes once its last process is gone
                    if u32.CloseDesktop(self.hdesk):
                        break
                    time.sleep(0.25)
                self.hdesk = None

    # ------------------------------------------------------------ windows (on the browser's desktop)
    def windows(self):
        """[(hwnd, class, title, visible, rect)] of the browser process, top-level and children of its main window."""
        pid = self.pid

        def read():
            out = []

            @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
            def cb(h, _):
                q = W.DWORD(); u32.GetWindowThreadProcessId(h, ctypes.byref(q))
                if q.value == pid:
                    t = ctypes.create_unicode_buffer(128); u32.GetWindowTextW(h, t, 128)
                    r = W.RECT(); u32.GetWindowRect(h, ctypes.byref(r))
                    out.append((h, class_of(h), t.value, bool(u32.IsWindowVisible(h)), (r.left, r.top, r.right, r.bottom)))
                return True
            u32.EnumWindows(cb, 0)
            for m in [h for h, c, *_ in out if c == 'LisiereBrowser']:
                u32.EnumChildWindows(m, cb, 0)
            return out
        return self.desk(read)

    def window(self, cls, title=None, visible=True):
        return next((h for h, c, t, v, _ in self.windows() if c == cls and (title is None or t == title) and (v or not visible)), None)

    def main_window(self):
        return self.window('LisiereBrowser')

    def on_user_desktop(self):
        """Windows of the test browser that the USER's desktop can see (must be none on a desktop of its own)."""
        pid = self.pid; out = []

        @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
        def cb(h, _):
            q = W.DWORD(); u32.GetWindowThreadProcessId(h, ctypes.byref(q))
            if q.value == pid:
                out.append(class_of(h))
            return True
        u32.EnumWindows(cb, 0)   # this thread lives on the user's desktop
        return out

    def post_key(self, vk, ctrl=False, shift=False, target=None):
        """A browser shortcut, posted to the main window (as tests/annotations/sandbox_qa.py: no real input)."""
        h = target or self.main_window()
        self.desk(lambda: Q.post_key(vk, target=h, ctrl=ctrl, shift=shift))

    def shortcut(self, letter):
        self.post_key(ord(letter.upper()), ctrl=True, shift=True)

    def command(self, name):
        """One of the browser's own commands, as its keyboard shortcut posts it to the main window (src/main.cpp:
        `Shortcut` = WM_APP + 1, wParam = the command). No key state to share with the window: it cannot be missed."""
        text = (ROOT / 'src' / 'main.cpp').read_text(encoding='utf-8', errors='replace')
        m = re.search(r'\b' + re.escape(name) + r'=(\d+)', text)
        assert m, f'command {name} not found in src/main.cpp'
        h = self.main_window()
        if not h:
            return False
        self.desk(lambda: u32.PostMessageW(h, WM_APP + 1, int(m.group(1)), 0)); return True

    def banner(self, item):
        """The band's « Chat en panneau » (3) / « Mode Commentaire » (4): its own posted activation."""
        h = self.window('BrowserAnnotationLayer', 'Mode Annotation')
        if not h:
            return False
        self.desk(lambda: u32.PostMessageW(h, WM_APP + 1, item, 0)); return True

    def focus_window(self):
        """The window that holds the keyboard on the browser's desktop (the product's own focus chain): (hwnd, class)."""
        main = self.main_window()

        def read():
            tid = u32.GetWindowThreadProcessId(main, None)
            g = GUITHREADINFO(); g.cbSize = ctypes.sizeof(g)
            if not u32.GetGUIThreadInfo(tid, ctypes.byref(g)):
                return (None, '')
            h = g.hwndFocus or g.hwndActive
            return (h, class_of(h) if h else '')
        return self.desk(read)

    def key_to_focus(self, vk, repeat=False, down=True, up=True, scan=0):
        """A key for whatever holds the keyboard: WM_KEYDOWN / WM_KEYUP posted to that window (repeat: bit 30 of the
        key message, « the key was already down », which is what makes `event.repeat` in a page)."""
        h, cls = self.focus_window()
        if not h:
            return ''
        lp_down = 1 | (scan << 16) | (0x40000000 if repeat else 0)
        lp_up = 1 | (scan << 16) | 0xC0000000

        def send():
            if down:
                u32.PostMessageW(h, WM_KEYDOWN, vk, lp_down)
            if up:
                u32.PostMessageW(h, WM_KEYUP, vk, lp_up)
        self.desk(send)
        return cls

    def uia(self, *args, timeout=60):
        """tests/annotations/uia.ps1 for this browser, run on its desktop (UI Automation does not cross desktops)."""
        out = self.work / 'uia-out.txt'
        try:
            out.unlink()
        except OSError:
            pass
        script = ROOT / 'tests' / 'annotations' / 'uia.ps1'
        quoted = ' '.join("'" + a.replace("'", "''") + "'" if not a.startswith('-') else a for a in args)
        command = f"& '{script}' -ProcessId {self.pid} {quoted} | Out-File -Encoding utf8 -FilePath '{out}'"
        saved, self_job = self.job, None
        pid, h = self.spawn(['powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-Command', command], ROOT, dict(os.environ), extra_flags=0x08000000)
        k32.WaitForSingleObject(h, int(timeout * 1000)); k32.CloseHandle(h)
        try:
            return out.read_text(encoding='utf-8-sig', errors='replace').strip()
        except OSError:
            return ''

    def invoke(self, automation_id):
        r = self.uia('-Id', automation_id, '-Invoke')
        return r.startswith('INVOKED') or r.startswith('EXPANDED')

    # ------------------------------------------------------------ geometry (physical pixels of the browser's desktop)
    def bubble_region(self):
        """The bubble's visible surface (its window's region), None when there is no bubble on screen."""
        def read():
            b = V.bubble_hwnd()
            if not b or not u32.IsWindowVisible(b[0][0]):
                return None
            for _ in range(10):
                r = V5.region_box(b[0][0])
                if r:
                    return r
                time.sleep(0.05)
            return None
        return self.desk(read)

    def page_area(self):
        return self.desk(CC.page_widget)

    def element_box(self, selector):
        return self.desk(lambda: CC.element_screen(selector))

    # ------------------------------------------------------------ the mode
    def mode_on(self):
        """Ctrl+Maj+A, as the browser's own command (AnnotateCommand)."""
        m = mark(); self.command('AnnotateCommand')
        return bool(C.wait_log(r'ANNOTATE mode on', 10, m))

    def layout(self, item):
        m = mark()
        if not self.banner(item):
            return False
        ok = bool(C.wait_log(r'CHAT layout: ' + ('Panneau' if item == BANNER_CHAT else 'Commentaire'), 8, m)); time.sleep(1.2)
        return ok


def leftovers(browser):
    """Processes still running from THIS suite's own folders (its copy of the browser, its tools, its fake home): by
    executable path, never by name — other workers run the same fake agent from their own folders on this machine."""
    roots = [str(browser.app), str(browser.work), str(browser.tools), str(ROOT / 'build' / 'o8-tools')]
    ps = ("Get-CimInstance Win32_Process | Where-Object { $_.ExecutablePath } | ForEach-Object { $_.ProcessId.ToString() + '|' + $_.ExecutablePath }")
    out = subprocess.run(['powershell', '-NoProfile', '-Command', ps], capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=120).stdout
    left = []
    for line in out.splitlines():
        pid, _, path = line.partition('|')
        if any(path.lower().startswith(r.lower() + '\\') for r in roots):
            left.append(line.strip())
    return left


def mark():
    return len(C.log_text())


def log_since(m):
    return C.log_text()[m:]


def inside(a, b, slack=1):
    return bool(a and b) and a[0] >= b[0] - slack and a[1] >= b[1] - slack and a[2] <= b[2] + slack and a[3] <= b[3] + slack


class Report:
    def __init__(self, out):
        self.out = out; self.steps = []; self.measures = {}

    def step(self, name, ok, detail=''):
        ok = bool(ok)
        self.steps.append({'step': name, 'ok': ok, 'detail': str(detail)[:2000]})
        print(('PASS ' if ok else 'FAIL ') + name + (' — ' + str(detail)[:600] if detail and not ok else ''), flush=True)
        return ok

    @property
    def failed(self):
        return [s['step'] for s in self.steps if not s['ok']]

    def save(self, extra=None, name='report'):
        self.out.mkdir(parents=True, exist_ok=True)
        (self.out / f'{name}.json').write_text(json.dumps(dict({'steps': self.steps, 'measures': self.measures, 'failed': self.failed}, **(extra or {})),
                                                         indent=2, ensure_ascii=False, default=str), encoding='utf-8')


def panel_shot(browser, name):
    """The chat page as it is drawn (DevTools, no screen): build/chat-qa/<suite>/<name>.png."""
    import base64
    try:
        ws = C.ws_for(PANEL)
        data = ws.call('Page.captureScreenshot', {'format': 'png'})['data']
        (browser.out / f'{name}.png').write_bytes(base64.b64decode(data))
    except Exception as e:
        print('capture failed', name, e, flush=True)
