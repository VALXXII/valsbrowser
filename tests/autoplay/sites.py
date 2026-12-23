#!/usr/bin/env python3
"""By hand only (public sites change): their home page's videos in the browser and in Edge, started or not, and when.
  python tests/autoplay/sites.py --build build/app [--policy P ...] https://...      No click, no form, no account."""
import argparse, base64, importlib.util, pathlib, sys, time, urllib.parse
HERE = pathlib.Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location('autoplay_run', HERE / 'run.py'); A = importlib.util.module_from_spec(spec); spec.loader.exec_module(A)
JS = ('(()=>{const v=[...document.querySelectorAll("video")],p=v.filter(x=>!x.paused&&x.currentTime>0);return{at:Math.round(performance.now()),videos:v.length,'
      'playing:p.length,muted:p.filter(x=>x.muted||x.volume===0).length,sound:p.filter(x=>!x.muted&&x.volume>0).length,w:innerWidth,h:innerHeight}})()')


def look(b, name, url, seconds, shots=None):
    cdp = A.R.free_port(); guard = None
    try:
        if name == 'edge':
            b.start(cdp, 'about:blank'); ws = A.ws_for(cdp, 'about:blank')
        else:
            b.write_session('about:blank'); b.start(cdp); guard = A.G.watch(b.pid, b.env(cdp), log=b.log, work=b.home); ws = A.ws_for(cdp, 'about:blank'); time.sleep(3)
        ws.s.settimeout(40); ws.call('Page.navigate', {'url': url}); first = None; last = {}; end = time.time() + seconds
        while time.time() < end:
            try:
                last = A.ev(ws, JS)
            except Exception:
                time.sleep(0.3); continue
            if last['playing'] and first is None:
                first = last['at']
            time.sleep(0.2)
        if shots:
            shots.mkdir(parents=True, exist_ok=True); png = ws.call('Page.captureScreenshot', {'format': 'png'})['result']['data']
            (shots / f'{urllib.parse.urlsplit(url).hostname}-{name}.png').write_bytes(base64.b64decode(png))
        return first, last
    finally:
        if guard:
            guard.stop()
        b.quit() if name != 'edge' else b.close()


p = argparse.ArgumentParser(); p.add_argument('--build', type=pathlib.Path); p.add_argument('--policy', action='append', default=[]); p.add_argument('--seconds', type=int, default=12); p.add_argument('--shots', type=pathlib.Path); p.add_argument('urls', nargs='+'); a = p.parse_args()
apps = {}
for q in a.policy or [None]:
    b = apps[q or 'build'] = A.Browser(a.build.resolve(), 'site-' + (q or 'build')); b.policy = q; b.fresh(); b.write_settings(adblock=False)
try:
    for url in a.urls:
        for name in ['edge', *apps]:
            try:
                first, s = look(A.Edge('site-edge') if name == 'edge' else apps[name], name, url, a.seconds, a.shots)
                print(f"{url:34}{name:36}videos {s.get('videos')} playing {s.get('playing')} (with sound {s.get('sound')}) first at {first} ms, view {s.get('w')}x{s.get('h')}", flush=True)
            except Exception as e:
                print(f'{url:34}{name:36}not measured: {type(e).__name__}: {e}', flush=True)
finally:
    for b in apps.values():
        b.close()
sys.exit(0)
