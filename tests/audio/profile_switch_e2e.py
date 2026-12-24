#!/usr/bin/env python3
"""The sound button after a profile switch, with a REAL page that plays: the real browser and engine, on a Windows desktop
of its own (never displayed). Profile A plays, the window shows profile B, then A again (item 430, seen on 23 Dec 2026: the
sound goes on, the button is missing until the video is paused and played).

  long    A plays, B is on screen for more than a minute, A again: is the button there at once, and 40 s later?
          What the engine and the page said meanwhile is counted: a sound that simply goes on says nothing.
  play    the video paused, then played: the button is there (the way out people found)
  short   B for a moment only, then A
  paused  the video paused while its profile is hidden: the button is still there, for the site's volume
  click   the button is really at its place: a click there opens the sound panel

Two pages of a server of this script (127.0.0.1): « film », a <video> on a sound of ten minutes; « live », a <video> with
moving pictures and a sound, both made by the page. Both are very quiet. When the engine does not say that they play (a
computer without a sound device), the browser starts again with --disable-audio-output (the engine's own silent device);
when it still does not, the script stops with code 3: nothing can be said about the button there.

The state of the button is read in the browser's log (« AUDIO toolbar button shown / hidden », written each time it
changes) and by the click. The switch is the browser's own (--workspace-test « switch » calls SwitchWorkspace, as the
profile menu does). Same harness as tests/restore-first-load/on_demand.py: its desktop, its job object, its redirected user
folders, the agent guard.
  python -I tests/audio/profile_switch_e2e.py --build build/grp      # the build without the repair: « long » fails
  python -I tests/audio/profile_switch_e2e.py --build build/sound430
Exit code 0 = every check passed, 1 = a check failed, 3 = no sound can be played here. About 8 minutes. Screen-free.
"""
from __future__ import annotations
import argparse
import ctypes
import ctypes.wintypes as W
import http.server
import importlib.util
import json
import pathlib
import re
import shutil
import struct
import sys
import threading
import time

HERE = pathlib.Path(__file__).resolve().parent
_spec = importlib.util.spec_from_file_location('restore_on_demand', HERE.parent / 'restore-first-load' / 'on_demand.py')
O = importlib.util.module_from_spec(_spec); sys.modules[_spec.name] = O; _spec.loader.exec_module(O)
R, G, check, wait = O.R, O.G, O.check, O.wait
A, B = 'default', 'ptravail01'
PROFILES = f'browser-profiles 1\nlast={A}\np={A}|house|0|0|1|Personnel\np={B}|briefcase|150|140|0|Travail\n'
SHOWN, HIDDEN = 'AUDIO toolbar button shown', 'AUDIO toolbar button hidden'
SILENT_DEVICE = ' --disable-audio-output'
OWN_DEVICE = "the computer's own"
R.u32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))   # the click is counted in the window's own pixels
AWAY, BACK = 75, 40   # seconds: longer than the browser's one-minute look at quiet entries; the 40 s of the report


def tone(seconds=600, rate=8000):
    """A quiet 400 Hz tone (about -33 dB), 8 bits, one channel."""
    period = bytes(128 + round(3 * s) for s in (0, .31, .59, .81, .95, 1, .95, .81, .59, .31, 0, -.31, -.59, -.81, -.95, -1, -.95, -.81, -.59, -.31))
    data = period * (seconds * rate // len(period))
    return b'RIFF' + struct.pack('<I', 36 + len(data)) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 1, 1, rate, rate, 1, 8) + b'data' + struct.pack('<I', len(data)) + data


SEEN = "const v=document.querySelector('video');window.seen=[];for(const k of ['play','playing','pause','waiting','stalled','ended','error'])v.addEventListener(k,()=>seen.push(k));"
FILM = '<video src="/film.wav" autoplay loop controls></video><script>' + SEEN + '</script>'
LIVE = '<canvas width="160" height="90" hidden></canvas><video autoplay controls></video><script>' + SEEN + '''
const c=document.querySelector('canvas'),g=c.getContext('2d');let n=0;setInterval(()=>{g.fillStyle='hsl('+(n+=7)%360+',60%,50%)';g.fillRect(0,0,160,90)},200);
const x=new AudioContext(),o=x.createOscillator(),q=x.createGain(),d=x.createMediaStreamDestination();q.gain.value=.02;o.connect(q);q.connect(d);o.start();
v.srcObject=new MediaStream([...c.captureStream(5).getVideoTracks(),...d.stream.getAudioTracks()]);v.play();</script>'''


class Site:
    def __init__(self):
        sound = tone()

        class H(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                path = self.path.split('?')[0]; kind = 'text/html; charset=utf-8'
                pages = {'/film': FILM, '/live': LIVE, '/quiet': '<h1>quiet</h1>'}
                body = sound if path == '/film.wav' else f'<!doctype html><meta charset="utf-8"><title>{path[1:]}</title><body>{pages[path]}</body>'.encode() if path in pages else b''
                if path == '/film.wav':
                    kind = 'audio/wav'
                code = 200 if body else 404; first, last = 0, len(body) - 1; asked = re.fullmatch(r'bytes=(\d+)-(\d*)', self.headers.get('Range', ''))
                if body and asked and int(asked[1]) <= last:
                    code, first, last = 206, int(asked[1]), min(last, int(asked[2] or last))
                try:
                    self.send_response(code); self.send_header('Content-Type', kind); self.send_header('Accept-Ranges', 'bytes'); self.send_header('Content-Length', str(last - first + 1))
                    if code == 206:
                        self.send_header('Content-Range', f'bytes {first}-{last}/{len(body)}')
                    self.end_headers(); self.wfile.write(body[first:last + 1])
                except OSError:   # the player asks for a part, then leaves it
                    pass

            def log_message(self, *a):
                pass
        self.httpd = http.server.ThreadingHTTPServer(('127.0.0.1', 0), H); self.httpd.daemon_threads = True
        threading.Thread(target=self.httpd.serve_forever, daemon=True).start()
        self.base = f'http://127.0.0.1:{self.httpd.server_address[1]}'


class COPYDATA(ctypes.Structure):
    _fields_ = [('dwData', ctypes.c_size_t), ('cbData', W.DWORD), ('lpData', ctypes.c_void_p)]


class Browser(O.Browser):
    def seed_profiles(self, page, quiet):
        """Two profiles that share this window: A on screen with the page that plays, B behind it with a silent one."""
        far = self.app / 'profiles' / B
        for d in (self.app / 'sessions', self.app / 'windows', far):
            shutil.rmtree(d, ignore_errors=True)
        for d in (self.app / 'sessions', self.app / 'windows', far / 'sessions'):
            d.mkdir(parents=True)
        put = lambda f, text: f.write_text(text, encoding='utf-8', newline='\n')
        put(self.app / 'profiles.txt', PROFILES)
        put(self.app / 'windows' / '00000000deadbeef', f'browser-window-set 1\nslot={A}|wqaA|active\nslot={B}|wqaB|cached\n')
        put(self.app / 'sessions' / 'wqaA', O.session([page], 0)); put(far / 'sessions' / 'wqaB', O.session([quiet], 0))
        if 'autoplay=allowed' not in (self.app / 'settings').read_text(encoding='utf-8'):
            with open(self.app / 'settings', 'a', encoding='utf-8', newline='\n') as f:
                f.write('autoplay=allowed\n')
        shutil.copy2(self.app / 'settings', far / 'settings')

    def size(self):
        return self.log.stat().st_size if self.log.exists() else 0

    def since(self, at):
        return self.log.read_bytes()[at:].decode('utf-8', 'replace') if self.log.exists() else ''

    def shown(self, at):
        """The button now, from the last line about it since this start."""
        text = self.since(at); return text.rfind(SHOWN) > text.rfind(HIDDEN)

    def switch(self, profile):
        """The browser's own switch; it answers when the other profile is on screen."""
        text = ctypes.create_unicode_buffer(f'qa switch {profile}'); h = self.main_window(); answer = ctypes.c_size_t(0)
        data = COPYDATA(0x464F5250, ctypes.sizeof(text), ctypes.addressof(text))
        ok = self.desk(lambda: R.u32.SendMessageTimeoutW(h, 0x004A, 0, ctypes.addressof(data), 2, 20000, ctypes.byref(answer)))
        return bool(ok) and answer.value == 1

    def click_sound(self):
        """The place of the button in the toolbar (src/chrome.h: 103 to 127 DIP from the right edge, 48 to 72 from the top)."""
        h = self.main_window()

        def go():
            c = W.RECT(); R.u32.GetClientRect(h, ctypes.byref(c)); s = R.u32.GetDpiForWindow(h) / 96; at = (round(60 * s) << 16) | round(c.right - 115 * s)
            for message, keys in ((0x0200, 0), (0x0201, 1), (0x0202, 0)):
                R.u32.PostMessageW(h, message, keys, at)
        self.desk(go)


def ask(cdp, page, js):
    """One question to profile A's page. Its engine started first: the DevTools port is its own."""
    target = next((t for t in R.page_targets(cdp) if t['url'].startswith(page)), None)
    if not target:
        return None
    ws = R.WS(target['webSocketDebuggerUrl'])
    try:
        return ws.call('Runtime.evaluate', {'expression': js, 'returnByValue': True, 'awaitPromise': True}).get('result', {}).get('result', {}).get('value')
    finally:
        ws.close()


def plays(b, page, quiet):
    """Starts on the page that plays; (DevTools port, where this start's log begins), or None: the engine hears nothing."""
    for args in dict.fromkeys((b.engine_args, SILENT_DEVICE)):
        b.engine_args = args; b.seed_profiles(page, quiet); at, cdp = b.size(), R.free_port(); b.start(cdp, args=('--workspace-test',))
        if wait(lambda: f'NAVIGATION OK {page}' in b.since(at), 60) and wait(lambda: 'AUDIO audible 127.0.0.1' in b.since(at), 25):
            return cdp, at
        page_says = ask(cdp, page, 'JSON.stringify([seen, v.paused, v.currentTime, v.error && v.error.message])')
        print(f'     the engine does not say that the page plays (sound device: {args.strip() or OWN_DEVICE}); the page: {page_says}', flush=True)
        b.quit()
    return None


def journey(b, site, kind):
    page, quiet = f'{site.base}/{kind}', f'{site.base}/quiet'; begun = plays(b, page, quiet)
    if not begun:
        return False
    cdp, start = begun; now = lambda: ask(cdp, page, 'v.currentTime') or 0; there = lambda: b.shown(start); engine = lambda text: re.findall(r'AUDIO (?:audible|silent) \S+', text)
    print(f'     {kind}: sound device: {b.engine_args.strip() or OWN_DEVICE}', flush=True)
    check(wait(there, 5), f'{kind}: the page plays, the engine says so: the button is there'); time.sleep(4)

    def go(profile, what):
        at = b.size(); ok = b.switch(profile); check(ok, f'{kind}: {what}'); return at

    # long
    at = go(B, 'profile B on screen'); check(wait(lambda: not there(), 1), f'{kind}, long: B is silent: no button there, within a second')
    check(wait(lambda: f'NAVIGATION OK {quiet}' in b.since(at), 60), f'{kind}, long: … its page is loaded')
    before, heard = now(), ask(cdp, page, 'seen.length'); time.sleep(AWAY)
    gone = not there(); check(gone, f'{kind}, long: … no button there {AWAY} s later'); went = now() - before
    check(went > AWAY * .8, f'{kind}, long: … the hidden page played all along ({went:.0f} s of sound in {AWAY} s)')
    at = go(A, 'back in profile A'); t0 = time.perf_counter(); back = wait(there, 1)
    check(back, f'{kind}, long: back in A: the button is there' + (f' ({(time.perf_counter() - t0) * 1000:.0f} ms after the switch, the look itself included)' if back else ' within a second'))
    time.sleep(BACK); late = there(); went2 = now() - before
    check(late, f'{kind}, long: … and {BACK} s later'); check(went2 > (AWAY + BACK) * .8, f'{kind}, long: … the page still plays ({went2:.0f} s of sound since)')
    said, events = engine(b.since(at)), (ask(cdp, page, 'JSON.stringify(seen.slice(%d))' % (heard or 0)))
    check(not said and events == '[]', f'{kind}, long: nothing was said about this sound meanwhile, by the engine since the return ({said}) nor by the page since the switch ({events})')
    # play
    ask(cdp, page, 'v.pause()'); check(wait(lambda: 'AUDIO silent' in b.since(at), 20), f'{kind}, play: paused, the engine says so'); time.sleep(1)
    ask(cdp, page, 'v.play()'); check(wait(lambda: 'AUDIO audible' in b.since(at), 20) and wait(there, 3), f'{kind}, play: played again: the button is there'); time.sleep(3)
    # short
    go(B, 'B for a moment'); time.sleep(1); none = not there(); go(A, 'and back'); check(none and wait(there, 1), f'{kind}, short: none in B, there in A ({"none" if none else "still there"} in B)'); time.sleep(3)
    # paused
    at = go(B, 'B again'); time.sleep(1); ask(cdp, page, 'v.pause()'); check(wait(lambda: 'AUDIO silent' in b.since(at), 20) and not there(), f'{kind}, paused: paused in the hidden profile, nothing shows in B'); time.sleep(3)
    go(A, 'back to the paused video'); check(wait(there, 1), f'{kind}, paused: the button is there, for the site\'s volume')
    ask(cdp, page, 'v.play()'); time.sleep(4)
    # click
    if there():
        at = b.size(); b.click_sound(); check(wait(lambda: 'AUDIO panel opened rows=1' in b.since(at), 5), f'{kind}, click: a click at the button\'s place opens the sound panel')
    else:
        check(False, f'{kind}, click: no button to click')
    check(b.quit(), f'{kind}: closed'); errors = [l for l in b.since(start).splitlines() if l.startswith('WEBVIEW2 ERROR')]; check(not errors, f'{kind}: the engine never stopped ({errors[:2]})')
    return True


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--build', required=True, help='a dev build folder (tools/release/build.py --out)')
    p.add_argument('--page', choices=('film', 'live'), action='append', help='one page only (default: both)')
    a = p.parse_args(); folder = (O.ROOT / a.build).resolve(); assert (folder / 'browser.exe').is_file(), f'no browser.exe in {folder}'
    print(f'     sound devices of this computer: {ctypes.WinDLL("winmm").waveOutGetNumDevs()}', flush=True)
    R.WORK.mkdir(parents=True, exist_ok=True); site = Site(); b = Browser(folder, f'sound-{folder.name}'); played = True
    try:
        b.fresh(); b.write_settings(False)
        for kind in a.page or ('film', 'live'):
            played = journey(b, site, kind) and played
        G.check_log(b.log, None, expect_agent=False); G.check_agents_quiet(b.log); check(True, 'agent guard: no agent of this computer')
    finally:
        b.close(); site.httpd.shutdown()
    if not played:
        print('STOP the engine never said that a page plays: nothing is proven here', flush=True); return 3
    print(f'{"FAIL" if O.failures else "PASS"} sound button after a profile switch, {folder.name}: {O.failures} failure(s)', flush=True)
    return 1 if O.failures else 0


if __name__ == '__main__':
    sys.exit(main())
