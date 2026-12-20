#!/usr/bin/env python3
"""Échap on the « Ton agent » screen opened from the comment bubble, in the REAL browser (fix-ton-agent-escape).

The bug (0.3.1923): new profile, no Claude Code nor Codex on the computer, Ctrl+Maj+A, « Mode Commentaire », a click on a
title: the bubble shows the « Ton agent » block. The model button, then « Installer »: the « Ton agent » screen opens in
front and holds the keyboard. Échap closed the BUBBLE behind it (« CHAT bubble closed ») and left the screen open: the
browser's key loop (src/main.cpp Key) did not count that screen among the annotation windows that keep their keys
(AnnotationSurfaceFocus, src/annotation-mode.h), so Échap became « leave the mode », which closes an open bubble first.

What this proves, on a brand-new profile with no agent (nothing can be installed or launched; the agent guard watches):
  1. Tab stays in the screen (the bubble stays open, the screen too).
  2. A browser shortcut pressed on the screen (Ctrl+Maj+A) is kept by it, as the tutorial's window keeps it: the mode
     stays on, the bubble stays open.
  3. Échap closes the screen (« TON AGENT closed (later) »), the bubble stays open behind it.
  4. A second Échap closes the bubble.
  5. The screen opened again: Maj+Tab (its « × »), then Entrée close it the same way; the bubble stays open.
     (Never Entrée on an agent's tile: its « Installer » is the consent to run the official installer.)

    python tests/chat/ton_agent_escape.py [--real-window] [--reduced]
        --real-window  the user's desktop and REAL key presses (keybd_event to the window in front; server only)
        --reduced      Windows' « animations in windows » off for this run only (session value, put back and read back)
    CHAT_QA_BUILD=<folder under build/>   the build to copy (default lot2-app)
    -> build/chat-qa/tonesc/report.json (+ tonesc.log, the browser's log)
"""
from __future__ import annotations
import ctypes
import ctypes.wintypes as W
import pathlib
import re
import sys
import time
import traceback

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import lot2_desktop as D   # noqa: E402
from lot2_desktop import C   # noqa: E402

REAL = '--real-window' in sys.argv
REDUCED = '--reduced' in sys.argv
B = D.Browser('tonesc', page_port=5223, cdp_port=9397, real_window=REAL)
R = D.Report(B.out)
EL = 'h1.hero-title'
SCREEN = 'BrowserAnnotationOnboarding'   # the « Ton agent » screen's window class (src/annotation-onboarding.h)
VK_TAB, VK_RETURN, VK_SHIFT, VK_CONTROL, VK_ESCAPE = 0x09, 0x0D, 0x10, 0x11, 0x1B
u32 = ctypes.WinDLL('user32', use_last_error=True)
u32.SetForegroundWindow.argtypes = [W.HWND]; u32.GetForegroundWindow.restype = W.HWND
u32.GetWindowThreadProcessId.argtypes = [W.HWND, ctypes.c_void_p]; u32.GetClassNameW.argtypes = [W.HWND, W.LPWSTR, ctypes.c_int]
SPI_GET, SPI_SET = 0x1042, 0x1043


def client_animation() -> bool:
    on = W.BOOL(0); u32.SystemParametersInfoW(SPI_GET, 0, ctypes.byref(on), 0); return bool(on.value)


def set_client_animation(on: bool):
    u32.SystemParametersInfoW(SPI_SET, 0, ctypes.c_void_p(1 if on else 0), 0x2)   # SPIF_SENDCHANGE only: never written to the profile


def press(vk, ctrl=False, shift=False):
    """A key for the window that holds the keyboard. Real window: a real key press (keybd_event, to whatever is in front);
    hidden desktop: WM_KEYDOWN / WM_KEYUP posted to the focus window, the modifiers set in its thread's key state."""
    if REAL:
        def front_pid():
            pid = W.DWORD(0); u32.GetWindowThreadProcessId(u32.GetForegroundWindow(), ctypes.byref(pid)); return pid.value
        if front_pid() != B.pid:   # the screen gone, Windows may give the foreground back to another program: the browser's window again
            bring_front(B.main_window()); time.sleep(0.3)
        if front_pid() != B.pid:   # never a real key to another program's window
            R.step(f'real key {vk:#x}: the window in front is the test browser\'s', False, front_class()); return
        mods = ([VK_CONTROL] if ctrl else []) + ([VK_SHIFT] if shift else [])
        for v in mods + [vk]:
            u32.keybd_event(v, 0, 0, 0); time.sleep(0.03)
        for v in reversed(mods + [vk]):
            u32.keybd_event(v, 0, 2, 0); time.sleep(0.03)
        return
    h, _ = B.focus_window()
    B.post_key(vk, ctrl=ctrl, shift=shift, target=h or B.main_window())


def front_class():
    buf = ctypes.create_unicode_buffer(128); u32.GetClassNameW(u32.GetForegroundWindow(), buf, 128); return buf.value


def bring_front(h):
    """Real window: the test starts from a background job, so the browser cannot take the foreground by itself (the
    server's terminal stays in front). An Alt tap (a real input of this process) lets SetForegroundWindow pass."""
    VK_MENU = 0x12
    for _ in range(3):
        u32.keybd_event(VK_MENU, 0, 0, 0); u32.keybd_event(VK_MENU, 0, 2, 0)
        u32.SetForegroundWindow(h); time.sleep(0.4)
        if u32.GetForegroundWindow() == h:
            return True
    return False


def bubble_open():
    return bool(B.bubble_region())


def screen_open():
    return bool(B.window(SCREEN))


def open_screen(label):
    """The model button, then « Installer » of the menu: the « Ton agent » screen in front (« TON AGENT opened by the chat »)."""
    m = D.mark(); C.click_panel('button.m'); time.sleep(0.6)
    C.click_panel('.menu:not(.menu-ghost) .mm-act')
    ok = bool(C.wait_log(r'TON AGENT opened by the chat', 8, m)); time.sleep(1.0)
    focus = B.focus_window()[1]
    R.measures.setdefault('focusWithScreen', []).append(focus)
    R.step(f'{label}: « Installer » of the model menu opens the « Ton agent » screen, which holds the keyboard', ok and focus == SCREEN,
           {'focus': focus, 'log': [l for l in D.log_since(m).splitlines() if 'TON AGENT' in l][-3:]})
    if REAL:
        scr = B.window(SCREEN)
        if scr and u32.GetForegroundWindow() != scr:
            bring_front(scr); time.sleep(0.3)
        R.step(f'{label}: the screen is the window in front (real key presses go to it)', front_class() == SCREEN and B.focus_window()[1] == SCREEN,
               {'front': front_class(), 'focus': B.focus_window()[1]})
    return ok and focus == SCREEN


def journey():
    ok = B.launch({}, fresh=True)   # no CLI in the new user's home, no fake agent: nothing to launch
    R.step('the browser starts on a brand-new profile', ok)
    if not ok:
        return
    if not REAL:
        R.step('nothing of the test browser is on the user\'s desktop', not B.on_user_desktop(), B.on_user_desktop())
    R.step('the mode turns on (Ctrl+Maj+A)', B.mode_on()); time.sleep(1.2)
    if B.window('BrowserAnnotationLayer', 'Connecter un agent'):
        B.invoke('AnnotationConnectLater') or B.invoke('AnnotationConnectClose'); time.sleep(0.8)
    R.step('« Mode Commentaire » from the band', B.layout(D.BANNER_COMMENT))
    m = D.mark(); C.click_page(EL)
    R.step('a click on the title opens a bubble', bool(C.wait_log(r'CHAT bubble opened on', 5, m)) and bubble_open())
    time.sleep(2.0)   # the detection of the agents comes back
    log = D.log_since(0)
    R.step('both agents are missing (nothing can be installed or launched by this test)',
           re.search(r'agent claude: notInstalled', log) and re.search(r'agent codex: notInstalled', log), [l for l in log.splitlines() if 'CHAT agent ' in l])
    if not open_screen('1st opening'):
        return

    # 1. Tab: the screen moves its own focus; nothing else happens
    m = D.mark(); press(VK_TAB); time.sleep(0.6)
    R.step('Tab stays in the screen: screen and bubble still open, the keyboard still in the screen',
           screen_open() and bubble_open() and B.focus_window()[1] == SCREEN and 'CHAT bubble closed' not in D.log_since(m), D.log_since(m)[-300:])

    # 2. a browser shortcut on the screen is kept by it (as the tutorial's window keeps it): the mode stays on
    m = D.mark(); press(ord('A'), ctrl=True, shift=True); time.sleep(1.0)
    after = D.log_since(m)
    R.step('Ctrl+Maj+A on the screen is kept by it, as by the other annotation windows: the mode stays on, bubble and screen too',
           'ANNOTATE mode off' not in after and 'CHAT bubble closed' not in after and screen_open() and bubble_open(), after[-300:])

    # 3. Échap: the screen goes (« plus tard »), the bubble stays
    m = D.mark(); press(VK_ESCAPE)
    closed = bool(C.wait_log(r'TON AGENT closed \(later\)', 5, m)); time.sleep(0.8)
    after = D.log_since(m)
    R.step('Échap closes the « Ton agent » screen (« plus tard »)', closed and not screen_open(), after[-300:])
    R.step('… and the bubble behind it stays open', 'CHAT bubble closed' not in after and bubble_open(), after[-300:])

    # 4. a second Échap: the bubble goes
    m = D.mark(); press(VK_ESCAPE)
    gone = bool(C.wait_log(r'CHAT bubble closed', 5, m)); time.sleep(0.6)
    R.step('a second Échap closes the bubble', gone and not bubble_open(), D.log_since(m)[-300:])

    # 5. the screen again: Maj+Tab (its « × »), then Entrée
    m = D.mark(); C.click_page(EL)
    if not (C.wait_log(r'CHAT bubble opened on', 5, m) and bubble_open()):
        R.step('the bubble opens again on the title', False, D.log_since(m)[-300:]); return
    time.sleep(1.5)
    if not open_screen('2nd opening'):
        return
    m = D.mark(); press(VK_TAB, shift=True); time.sleep(0.5)
    R.step('Maj+Tab stays in the screen (to its « × »)', screen_open() and bubble_open() and B.focus_window()[1] == SCREEN, D.log_since(m)[-300:])
    press(VK_RETURN)
    closed = bool(C.wait_log(r'TON AGENT closed \(later\)', 5, m)); time.sleep(0.8)
    after = D.log_since(m)
    R.step('Entrée on its « × » closes the screen, the bubble stays open', closed and not screen_open() and 'CHAT bubble closed' not in after and bubble_open(), after[-300:])
    log = D.log_since(0)
    R.step('nothing was installed nor launched (no install, no agent session)', not (B.app / 'agents').exists() and 'session starting' not in log and 'prepare claude' not in log)
    R.step('the browser closes cleanly', B.quit())


def main():
    before = C.fingerprints()
    animation = client_animation(); R.measures['clientAreaAnimationAtStart'] = animation
    try:
        if REDUCED:
            set_client_animation(False)
            R.step('« animations in windows » off for this run', client_animation() is False)
        print('--- tonesc', flush=True)
        try:
            journey()
        except BaseException:
            traceback.print_exc()
            R.step('the journey ran to its end', False, traceback.format_exc()[-900:])
        finally:
            try:
                (B.out / 'tonesc.log').write_text(C.log_text(), encoding='utf-8')
            except Exception:
                pass
            B.quit()
    finally:
        B.close()
        if REDUCED:
            set_client_animation(animation)
            R.step('« animations in windows » put back as found (read back)', client_animation() == animation, client_animation())
        R.step('real Claude / Codex configuration files unchanged', before == C.fingerprints())
        left = D.leftovers(B)
        R.step('nothing of this suite is left running (by executable path)', not left, left)
        R.save({'realWindow': REAL, 'reduced': REDUCED, 'clientAreaAnimationAtEnd': client_animation()})
    failed = R.failed
    print(f"{len(R.steps) - len(failed)} / {len(R.steps)} steps passed")
    return 1 if failed else 0


if __name__ == '__main__':
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding='utf-8')
        except Exception:
            pass
    sys.exit(main())
