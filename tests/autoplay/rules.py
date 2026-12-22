#!/usr/bin/env python3
"""« No sound by surprise » and « our sound script costs nothing », in the REAL browser beside headless Edge:
  links       a page opened by a link from a page the person clicked (same site, other site, same tab, new tab): as Edge;
  engagement  Media Engagement (sound allowed on sites often listened to): the engine's own page, then the same score planted
              in both profiles for a local https site: is it used, and with the same effect as in Edge;
  script      the time a silent video takes to start, with src/audio-script.h and with it switched off before it runs.

  python tests/autoplay/rules.py --build build/app [--policy P]      Local pages, no agent, nothing on the screen."""
from __future__ import annotations
import argparse
import importlib.util
import json
import pathlib
import re
import ssl
import statistics
import subprocess
import sys
import time

HERE = pathlib.Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location('autoplay_run', HERE / 'run.py'); A = importlib.util.module_from_spec(spec); spec.loader.exec_module(A)
R, G = A.R, A.G
OPENSSL = r'C:\Program Files\Git\usr\bin\openssl.exe'
bad = []


def check(ok, what):
    print(('PASS ' if ok else 'FAIL ') + what, flush=True)
    if not ok:
        bad.append(what)


class Run:
    """One launch of the browser or of Edge on `url`; `extra` = more engine arguments."""

    def __init__(self, a, kind, url, name, extra='', keep=None):
        self.kind, self.cdp, self.guard = kind, R.free_port(), None
        if kind == 'edge':
            self.b = keep or A.Edge(name + '-edge'); real = subprocess.Popen
            A.subprocess.Popen = lambda c, **k: real([*c[:-1], *extra.split(), c[-1]], **k)
            try:
                self.b.start(self.cdp, url)
            finally:
                A.subprocess.Popen = real
            return
        self.b = keep or A.Browser(a.build.resolve(), name)
        if not keep:
            self.b.policy = a.policy; self.b.fresh(); self.b.write_settings(adblock=False)
        base = type(self.b).env
        def env(cdp):
            e = base(self.b, cdp); e['WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS'] += ' ' + extra; return e
        self.b.env = env if extra else (lambda cdp: base(self.b, cdp))
        self.b.write_session(url); self.b.start(self.cdp); self.guard = G.watch(self.b.pid, self.b.env(self.cdp), log=self.b.log, work=self.b.home)

    def page(self, url):
        return A.ws_for(self.cdp, url)

    def end(self, close=True):
        if self.guard:
            self.guard.stop()
        if self.kind == 'edge':
            ws = R.WS(json.loads(R.urllib.request.urlopen(f'http://127.0.0.1:{self.cdp}/json/version', timeout=5).read())['webSocketDebuggerUrl'])
            try:
                ws.call('Browser.close')   # its profile written
            except (EOFError, OSError):
                pass
            time.sleep(1.5); self.b.close()
        else:
            self.b.close() if close else self.b.quit()
        if self.guard:
            self.guard.check()


def links(a, port):
    url = f'http://127.0.0.1:{port}/links.html'; got = {}
    for kind in ('edge', 'browser'):
        r = Run(a, kind, url, 'links')
        try:
            for ident in ('same', 'other', 'same_tab', 'other_tab'):   # the new tabs last: they stay open and hide the first one
                ws = r.page(url); A.wait(ws, 'document.readyState==="complete"'); time.sleep(1.5); A.click(ws, 30, 40 * ('same', 'other', 'same_tab', 'other_tab').index(ident) + 10)
                host = 'localhost' if ident.startswith('other') else '127.0.0.1'; to = f'http://{host}:{port}/target.html?{ident}'
                t = r.page(to); A.wait(t, 'document.readyState==="complete"'); time.sleep(3); got[kind, ident] = A.ev(t, 'state()')
                if not ident.endswith('tab'):
                    t.call('Page.navigate', {'url': url})
                t.close(); ws.close()
        finally:
            r.end()
    for ident in ('same', 'same_tab', 'other', 'other_tab'):
        e, b = got['edge', ident], got['browser', ident]
        check(e == b and b['muted'], f'link, {ident}: silent {"starts" if b["muted"] else "still"}, sound {"starts" if b["sound"] else "still"} (Edge: {"starts" if e["sound"] else "still"})')
        if ident.startswith('other'):
            check(not b['sound'], f'link, {ident}: no sound on another site')


def engagement(a, port):
    work = R.WORK / 'tls'; work.mkdir(parents=True, exist_ok=True)
    subprocess.run([OPENSSL, 'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-keyout', str(work / 'k.pem'), '-out', str(work / 'c.pem'), '-days', '2', '-subj', '/CN=localhost'], capture_output=True, check=True)
    httpd = A.http.server.ThreadingHTTPServer(('127.0.0.1', 0), A.Handler); httpd.daemon_threads = True; httpd.handle_error = lambda *x: None
    c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); c.load_cert_chain(work / 'c.pem', work / 'k.pem'); httpd.socket = c.wrap_socket(httpd.socket, server_side=True)
    A.threading.Thread(target=httpd.serve_forever, daemon=True).start(); origin = f'https://localhost:{httpd.server_address[1]}'; url = origin + '/target.html?mei'
    out = {}
    for kind in ('edge', 'browser'):
        r = Run(a, kind, url, 'engagement', '--ignore-certificate-errors'); keep = r.b
        ws = r.page(url); time.sleep(3); before = A.ev(ws, 'state()')
        ws.call('Page.navigate', {'url': 'chrome://media-engagement'}); time.sleep(3)
        try:
            text = A.ev(ws, 'location.href+" | "+(document.body?document.body.innerText:"")') or ''
        except Exception as e:
            text = f'not readable: {e}'
        print(f'{kind}: media-engagement page: ' + re.sub(r'\s+', ' ', text)[:900], flush=True); ws.close(); r.end(close=False)
        folder = keep.home if kind == 'edge' else keep.app
        prefs = [p for p in folder.rglob('Preferences') if p.parent.name == 'Default']; planted = False
        for p in prefs:
            j = json.loads(p.read_text(encoding='utf-8')); ex = j.setdefault('profile', {}).setdefault('content_settings', {}).setdefault('exceptions', {})
            ex['media_engagement'] = {origin + ',*': {'expiration': '0', 'last_modified': '13400000000000000', 'model': 0, 'setting': {'hasHighScore': True, 'lastMediaPlaybackTime': 13400000000000000.0, 'mediaPlaybacks': 40, 'visits': 40}}}
            p.write_text(json.dumps(j), encoding='utf-8'); planted = True
        r = Run(a, kind, url, 'engagement', '--ignore-certificate-errors', keep=keep); ws = r.page(url); time.sleep(4); after = A.ev(ws, 'state()'); ws.close(); r.end()
        out[kind] = before, after; print(f'{kind}: sound on a site never listened to {before["sound"]}, with a high score planted ({planted}) {after["sound"]}', flush=True)
    check(not out['browser'][0]['sound'], 'engagement: no sound by itself on a site never listened to')
    check(out['edge'][1]['sound'] == out['browser'][1]['sound'], 'engagement: a site often listened to behaves as in Edge')


def script(a, port):
    """The sound script (src/audio-script.h) cannot be taken out of our browser: with / without is measured in Edge, the script
    of the source put in every other round; then our browser itself, where it is always there."""
    body = ''.join(re.findall(r'R"JS\((.*?)\)JS"', (A.ROOT / 'src' / 'audio-script.h').read_text(encoding='utf-8').split('ScriptBody()')[1].split('inline std::wstring Script(')[0], re.S)).replace('__GAINS__', '{}')
    url = f'http://127.0.0.1:{port}/target.html?script'; times = {'with': [], 'without': [], 'browser': []}
    for kind in ('edge', 'browser'):
        r = Run(a, kind, url, 'script')
        try:
            ws = r.page(url); ws.call('Page.enable'); time.sleep(3)
            for n in range(20 if kind == 'edge' else 8):
                name = 'browser' if kind == 'browser' else ('with', 'without')[n % 2]
                ident = ws.call('Page.addScriptToEvaluateOnNewDocument', {'source': body})['result']['identifier'] if name == 'with' else None
                ws.call('Page.navigate', {'url': url + str(n)}); A.wait(ws, 'document.readyState==="complete"&&location.href.endsWith("script%d")&&state().muted' % n, 15)
                if A.ev(ws, 'HTMLMediaElement.prototype.play.toString().includes("[native code]")') != (name == 'without'):
                    check(False, f'script: its {"absence" if name == "without" else "presence"} could not be set (round {n})'); return
                times[name].append(A.ev(ws, 'new Promise(f=>{const v=document.createElement("video"),t=performance.now();v.muted=true;v.playsInline=true;v.src="/sound.webm?"+t;v.addEventListener("playing",()=>f(performance.now()-t));document.body.append(v);v.play().catch(e=>f(-1));setTimeout(()=>f(-1),8000)})'))
                if ident:
                    ws.call('Page.removeScriptToEvaluateOnNewDocument', {'identifier': ident})
        finally:
            r.end()
    m = {k: statistics.median(v) for k, v in times.items()}
    print('script: silent start in ms: ' + ', '.join(f'{k} {[round(x) for x in v]}' for k, v in times.items()), flush=True)
    check(min(sum(times.values(), [])) >= 0, 'script: every silent start happened, with it, without it and in our browser')
    check(m['with'] - m['without'] <= 50, f'script: no delay (Edge, medians: {m["with"]:.0f} ms with it, {m["without"]:.0f} ms without; our browser {m["browser"]:.0f} ms)')


def main():
    p = argparse.ArgumentParser(); p.add_argument('--build', type=pathlib.Path, required=True); p.add_argument('--policy'); p.add_argument('--only', choices=['links', 'engagement', 'script']); a = p.parse_args(); port = A.serve()
    for name, fn in (('links', links), ('engagement', engagement), ('script', script)):
        if a.only in (None, name):
            try:
                fn(a, port)
            except Exception as e:
                check(False, f'{name} stopped: {type(e).__name__}: {e}')
    print(f'{"FAIL" if bad else "OK"}: {len(bad)} failure(s)')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
