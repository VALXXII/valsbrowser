#!/usr/bin/env python3
"""What starts by itself on a page, in the REAL browser on a hidden desktop (tests/restore-first-load/run.py): the videos
without sound do, the sound never does without an action of the person, as in Chrome and Edge.

  python tests/autoplay/run.py --build build/app                                  # the build as it is: must pass
  python tests/autoplay/run.py --build build/app --policy user-gesture-required   # same build and page, only the policy changes
  python tests/autoplay/run.py --edge                                             # the reference: this computer's Edge

--policy gives the engine another --autoplay-policy (the browser keeps an argument it is given): the on / off proof.
--setting writes autoplay=<value> in the profile's settings first. --no-check prints the table without a verdict.
Fixtures: site/ (make_media.py makes the two .webm). Local pages only, no agent, own profile, no window on the screen."""
from __future__ import annotations
import argparse
import hashlib
import http.server
import json
import pathlib
import re
import subprocess
import sys
import threading
import time
import types

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path[:0] = [str(ROOT / 'tests' / 'restore-first-load'), str(ROOT / 'tests' / 'agent-guard')]
import agent_guard as G   # noqa: E402
import run as R           # noqa: E402  (the browser on its hidden desktop, the DevTools client)

R.WORK = ROOT / 'build' / 'autoplay'
EDGE = pathlib.Path(r'C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe')
SITE = HERE / 'site'
TYPES = {'.html': 'text/html; charset=utf-8', '.webm': 'video/webm', '.gif': 'image/gif', '.webp': 'image/webp', '.avif': 'image/avif'}


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def do_GET(self):
        f = SITE / self.path.split('?')[0].lstrip('/')
        if f.parent != SITE or not f.is_file():
            self.send_response(404); self.send_header('Content-Length', '0'); self.end_headers(); return
        data = f.read_bytes(); m = re.match(r'bytes=(\d+)-(\d*)', self.headers.get('Range', ''))
        a, b = (int(m[1]), min(int(m[2] or len(data) - 1), len(data) - 1)) if m else (0, len(data) - 1)
        self.send_response(206 if m else 200); self.send_header('Content-Type', TYPES[f.suffix]); self.send_header('Accept-Ranges', 'bytes')
        if m:
            self.send_header('Content-Range', f'bytes {a}-{b}/{len(data)}')
        self.send_header('Content-Length', str(b - a + 1)); self.send_header('Cache-Control', 'no-store'); self.end_headers()
        try:
            self.wfile.write(data[a:b + 1])
        except OSError:
            pass

    def log_message(self, *a):
        pass


def serve():
    httpd = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler); httpd.daemon_threads = True
    httpd.handle_error = lambda *a: None   # a player that closes its connection early
    threading.Thread(target=httpd.serve_forever, daemon=True).start()
    return httpd.server_address[1]


class Browser(R.Browser):
    policy = None

    def start(self, cdp_port, args=()):
        """As the shared harness, with arguments after browser.exe (its command line is made by R.subprocess.list2cmdline)."""
        R.subprocess = types.SimpleNamespace(list2cmdline=lambda c: subprocess.list2cmdline([*c, *args]))
        try:
            return super().start(cdp_port)
        finally:
            R.subprocess = subprocess

    def env(self, cdp_port):
        e = super().env(cdp_port)
        if self.policy:
            e['WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS'] += f' --autoplay-policy={self.policy}'
        return G.secure_env(e, work=self.home, exe=self.app / 'browser.exe', agent=False)


class Edge:
    """The reference: headless Edge, its own policy, a profile of its own. Its page is 1172 x 730, as in our window."""

    def __init__(self, name):
        self.home = R.WORK / name; self.p = None

    def start(self, port, url):
        self.job = R.new_job()
        self.p = subprocess.Popen([str(EDGE), '--headless=new', f'--remote-debugging-port={port}', f'--remote-allow-origins=http://127.0.0.1:{port}',
                                   f'--user-data-dir={self.home}', '--no-first-run', '--window-size=1196,822', url], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        R.k32.AssignProcessToJobObject(self.job, int(self.p._handle))

    def close(self):
        R.k32.TerminateJobObject(self.job, 1); R.k32.CloseHandle(self.job)


def ws_for(port, url, seconds=60):
    end = time.time() + seconds
    while time.time() < end:
        for t in R.page_targets(port):
            if t.get('url', '').startswith(url):
                return R.WS(t['webSocketDebuggerUrl'])
        time.sleep(0.2)
    raise RuntimeError(f'the page {url} did not open in {seconds} s: read prototype.log in the test copy')


def ev(ws, js):
    r = ws.call('Runtime.evaluate', {'expression': js, 'returnByValue': True, 'awaitPromise': True})['result']
    if 'exceptionDetails' in r:
        raise RuntimeError(json.dumps(r['exceptionDetails'])[:400])
    return r['result'].get('value')


def wait(ws, js, seconds=30):
    end = time.time() + seconds
    while time.time() < end:
        if ev(ws, js):
            return True
        time.sleep(0.25)
    return False


def images(ws):
    """Each animated picture photographed eight times: more than one picture seen = it moves."""
    out = {}
    for i in ('gif', 'webp', 'avif', 'canvas'):
        c = ev(ws, f'(()=>{{const r=document.getElementById("{i}").getBoundingClientRect();return{{x:r.x+scrollX,y:r.y+scrollY,width:32,height:32,scale:1}}}})()')
        seen = set()
        for _ in range(8):
            seen.add(hashlib.md5(ws.call('Page.captureScreenshot', {'format': 'png', 'clip': c})['result']['data'].encode()).hexdigest()); time.sleep(0.13)
        out[i] = len(seen) > 1
    return out


def cases(ws):
    """{case: started} — see EXPECTED."""
    wait(ws, 'document.readyState==="complete"&&performance.now()>5000&&!!(window.R&&R.after_unmute)')
    s = ev(ws, 'state()'); m = s['m']; got = {k: m[k]['playing'] for k in m}
    got['unmuted_later'] = s['before_unmute']; got['sound_after_script_unmute'] = not s['after_unmute']['paused'] and not s['after_unmute']['muted']
    for f, v in s['frames'].items():
        got[f + '_muted'], got[f + '_sound'] = v['muted'], v['sound']
    got['audio_context'] = s['audioContext'] == 'running'
    got.update(images(ws)); below = got.pop('below'), got.pop('lazy')
    got['below_before_scroll'] = below[0] or below[1]
    ev(ws, 'document.getElementById("below").scrollIntoView()'); time.sleep(2)
    m = ev(ws, 'state()')['m']; got['below_in_view'] = m['below']['playing']; got['lazy_in_view'] = m['lazy']['playing']
    ev(ws, 'scrollTo(0,0)'); active = ev(ws, 'navigator.userActivation.hasBeenActive')
    click(ws, 600, 40)
    got['sound_after_click'] = ev(ws, 'document.getElementById("sound_attr").play().then(()=>true,()=>false)')
    return got, s['started'], active


def click(ws, x, y):
    for t in ('mousePressed', 'mouseReleased'):
        ws.call('Input.dispatchMouseEvent', {'type': t, 'x': x, 'y': y, 'button': 'left', 'clickCount': 1})


SILENT = ['background', 'muted_attr', 'muted_no_playsinline', 'muted_preload_none', 'muted_preload_metadata', 'unmuted_later', 'script_muted',
          'frame_muted', 'frame_plain_muted', 'gif', 'webp', 'avif', 'canvas', 'below_in_view', 'lazy_in_view', 'sound_after_click']
SOUND = ['sound_attr', 'audio_attr', 'script_sound', 'new_audio', 'sound_after_script_unmute', 'frame_sound', 'frame_plain_sound', 'audio_context']
EXPECTED = {**{k: True for k in SILENT}, **{k: False for k in SOUND}}


def one(name, a, port, policy):
    url = f'http://127.0.0.1:{port}/cases.html'; cdp = R.free_port(); switch = ''
    if name == 'edge':
        b = Edge(name)
    else:
        b = Browser(a.build.resolve(), name); b.policy = policy; b.fresh(); b.write_settings(adblock=a.adblock)
        if a.setting:
            with open(b.app / 'settings', 'a', encoding='utf-8', newline='\n') as f:
                f.write(f'autoplay={a.setting}\n')
        b.write_session(url)
    guard = None
    try:
        if name == 'edge':
            b.start(cdp, url)
        else:
            b.start(cdp); guard = G.watch(b.pid, b.env(cdp), log=b.log, work=b.home)
        ws = ws_for(cdp, url); got, started, active = cases(ws); ws.close()
        if name != 'edge':
            seen = b.app.rglob('engine-args'); switch = ' '.join(re.findall(r'--autoplay-policy=\S+', ' '.join(p.read_text(encoding='utf-8', errors='replace') for p in seen)))
    finally:
        if guard:
            guard.stop()
        b.close()
    if guard:
        guard.check()
    return {'name': name, 'switch': switch, 'got': got, 'started_ms': started, 'active_before_click': active}


def main():
    p = argparse.ArgumentParser(); p.add_argument('--build', type=pathlib.Path); p.add_argument('--edge', action='store_true')
    p.add_argument('--policy', action='append', default=[]); p.add_argument('--setting'); p.add_argument('--adblock', action='store_true'); p.add_argument('--no-check', action='store_true')
    a = p.parse_args(); port = serve(); runs = []
    todo = ([('edge', None)] if a.edge else []) + ([(q, q) for q in a.policy] or [('build', None)] if a.build else [])
    for name, policy in todo:
        try:
            runs.append(one(name, a, port, policy))
        except Exception as e:
            runs.append({'name': name, 'switch': f'FAILED {type(e).__name__}: {e}', 'got': {}, 'started_ms': {}, 'active_before_click': None})
    for r in runs:
        print(f"RUN {r['name']}: engine {r['switch'] or 'own policy'}; person active before the click: {r['active_before_click']}; first image ms {json.dumps(r['started_ms'])}")
    bad = 0
    for k in sorted({k for r in runs for k in r['got']}, key=lambda k: (EXPECTED.get(k) is None, not EXPECTED.get(k), k)):
        want = EXPECTED.get(k); print(f'{k:28}' + ' '.join(f"{'starts' if r['got'].get(k) else 'still':8}" for r in runs) + (' expected ' + ('starts' if want else 'still') if want is not None else ' (information)'))
    for r in runs:
        wrong = [k for k, v in EXPECTED.items() if r['got'].get(k) is not v]; bad += bool(wrong)
        print(f"{'PASS' if not wrong else 'FAIL'} {r['name']}" + (': ' + ', '.join(wrong) if wrong else ''))
    return 0 if a.no_check or not bad else 1


if __name__ == '__main__':
    sys.exit(main())
