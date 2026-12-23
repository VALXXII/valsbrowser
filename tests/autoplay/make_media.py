#!/usr/bin/env python3
"""Makes site/silent.webm (no audio track) and site/sound.webm (a quiet tone) with this computer's headless Edge."""
import base64, http.server, pathlib, sys, threading
HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import importlib.util as U   # noqa: E402
spec = U.spec_from_file_location("autoplay_run", HERE / "run.py"); A = U.module_from_spec(spec); spec.loader.exec_module(A)

A.SITE = HERE; port = A.serve(); cdp = A.R.free_port(); e = A.Edge('make-media')
A.R.WORK.mkdir(parents=True, exist_ok=True)
try:
    url = f'http://127.0.0.1:{port}/make_media.html'; e.start(cdp, url); ws = A.ws_for(cdp, url); ws.s.settimeout(60)
    A.wait(ws, 'typeof make==="function"')
    for name, sound in (('silent', 'false'), ('sound', 'true')):
        r = ws.call('Runtime.evaluate', {'expression': f'make({sound})', 'awaitPromise': True, 'returnByValue': True, 'userGesture': True})
        if 'value' not in r['result']['result']:
            sys.exit(f'{name}.webm not made: {r}')
        data = base64.b64decode(r['result']['result']['value']); (HERE / 'site' / f'{name}.webm').write_bytes(data); print(name, len(data))
finally:
    e.close()
