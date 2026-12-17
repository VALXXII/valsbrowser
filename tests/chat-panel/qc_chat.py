"""Quality pass of 16 Dec 2026, zone Chat (C:/…/controle-qualite-2026-12-16.md « Zone : Chat », points 1 to 21) — the
panel's part, headless, no window.

  python -I tests/chat-panel/qc_chat.py [--assets <folder with chat-panel/>] [--edge <msedge.exe>] [--out <dir>] [--only 1,8]

The panel (assets/chat-panel) in the WebView2 runtime's Chromium (EdgeCore), headless, driven over DevTools with a
throw-away profile in a kill-on-close job object; the fake host (dev-host.js) plays the host's messages. No network, no
agent, no browser profile. `--assets` replays the same checks on older panel files: each bug's check fails there.
Exit code 0 when every check passes.
"""
import json, os, sys, time, urllib.parse

sys.stdout.reconfigure(encoding="utf-8")
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import _headless as H

args = sys.argv[1:]
opt = lambda n, d=None: args[args.index(n) + 1] if n in args else d
ASSETS = os.path.abspath(opt("--assets", os.path.join(H.ROOT, "assets")))
OUT = os.path.abspath(opt("--out", os.path.join(H.ROOT, "build", "chat-qa", "qc-chat")))
ONLY = set((opt("--only") or "").split(",")) - {""}
os.makedirs(OUT, exist_ok=True)

failures, count, table = [], [0], {}
def check(ok, item, name, detail=""):
    count[0] += 1
    table.setdefault(item, []).append(bool(ok))
    print(("ok   " if ok else "FAIL ") + f"[{item}] " + name + (" — " + json.dumps(detail, ensure_ascii=False)[:900] if not ok and detail != "" else ""))
    if not ok: failures.append(f"[{item}] {name}")
def wanted(item): return not ONLY or str(item) in ONLY

srv, BASE = H.serve(ASSETS)
br = None
try:
    edge = H.find_edge(opt("--edge"))
    check(bool(edge and os.path.exists(edge)), "-", "runtime: headless Chromium (EdgeCore) found", edge or "none")
    if not edge: raise SystemExit(1)
    br = H.Browser(edge)
    cdp = br.cdp
    print("     panel files:", ASSETS)

    def load(scen, w=380, h=698, reduced=False, settle=.3, **q):
        cdp.call("Emulation.setDeviceMetricsOverride", width=w, height=h, deviceScaleFactor=1, mobile=False)
        cdp.call("Emulation.setEmulatedMedia", features=[{"name": "prefers-reduced-motion", "value": "reduce" if reduced else "no-preference"}])
        cdp.events.clear()
        qs = "&".join(f"{k}={urllib.parse.quote(str(v))}" for k, v in q.items())
        cdp.call("Page.navigate", url=f"{BASE}/chat-panel/dev.html?scenario={urllib.parse.quote(scen)}" + ("&" + qs if qs else ""))
        ok = cdp.js("new Promise(r=>{const t0=performance.now();const f=()=>{if(window.__scenarioDone)r(true);else if(performance.now()-t0>20000)r(false);else setTimeout(f,20)};f()})")
        cdp.js(f"document.fonts.ready.then(()=>new Promise(r=>setTimeout(r,{int(settle * 1000)})))")
        errs = [e["params"] for e in cdp.events if e["method"] == "Runtime.exceptionThrown"]
        if not ok or errs: check(False, "-", f"scenario {scen} replays without error", errs[:1] or "timeout")
    send = lambda m: cdp.js("window.devHost.send(" + json.dumps(m, ensure_ascii=False) + ")")
    posted = lambda: cdp.js("window.__posted.map(m=>m.type)")
    sleep = time.sleep
    def type_in(text):
        cdp.js("(()=>{const c=document.querySelector('.cin');c.focus();document.execCommand('insertText',false," + json.dumps(text) + ")})()")
        sleep(.05)
    strip_text = lambda: cdp.js("(()=>{const s=document.querySelector('.dock .strip');return s?s.textContent:''})()")
    send_ready = lambda: cdp.js("document.querySelector('.send').classList.contains('ready')")

    # ------------------------------------------------------------ 1. a refused image or folder never locks the input
    if wanted(1):
        load("6.7a-vide")
        send({"type": "error", "id": "e1", "scope": "composer", "title": "Image refusée", "message": "Image trop lourde : 9 Mo au plus. Choisissez une image plus légère."}); sleep(.1)
        shown = strip_text()
        check("9 Mo" in shown, 1, "the refusal shows above the input", shown)
        check(not cdp.js("document.querySelector('.composer').classList.contains('disabled')"), 1, "the refusal does not grey the input")
        type_in("Rapproche le prix du bouton")
        check(send_ready(), 1, "a word typed after the refusal: Envoyer lights up (canSend ignores the refusal)")
        check(strip_text() == "", 1, "a word typed after the refusal: the refusal goes", strip_text())
        # a folder refused, then a good folder chosen: the refusal goes; a refused image, then an image added: it goes too
        send({"type": "error", "id": "e2", "scope": "composer", "title": "Dossier inutilisable", "message": "Ce dossier ne peut pas servir de dossier de projet."}); sleep(.1)
        send({"type": "error", "id": "e3", "scope": "composer", "title": "Image refusée", "message": "10 images au plus."}); sleep(.1)
        check(cdp.js("document.querySelectorAll('.dock .strip').length") == 1 and "10 images" in strip_text(), 1, "two refusals in a row: only the last one shows", strip_text())
        send({"type": "state", "folder": {"path": "C:\\projets\\boutique-2", "display": "C:\\projets\\boutique-2", "name": "boutique-2"}}); sleep(.1)
        check(strip_text() == "", 1, "a folder chosen: the refusal goes", strip_text())
        send({"type": "error", "id": "e4", "scope": "composer", "title": "Image refusée", "message": "Image trop lourde."}); sleep(.1)
        send({"type": "attachment.added", "attachment": {"id": "at_1", "name": "capture.png", "thumb": "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNkYAAAAAYAAjCB0C8AAAAASUVORK5CYII="}}); sleep(.1)
        check(strip_text() == "", 1, "an image added: the refusal goes", strip_text())
        # an agent that is not connected still blocks sending (the real danger strips are unchanged)
        send({"type": "state", "agents": [{"id": "claude", "name": "Claude Code", "icon": "claude", "status": "notConnected", "authMethods": [{"id": "claude-ai-login", "label": "Claude"}]}], "agentId": "claude"}); sleep(.1)
        check(not send_ready(), 1, "an agent not connected still keeps Envoyer off")

finally:
    try: srv.shutdown()
    except Exception: pass
    if br: br.close()

print("\n     by point:", json.dumps({k: f"{sum(v)}/{len(v)}" for k, v in table.items()}, ensure_ascii=False))
print(f"\n{count[0] - len(failures)} / {count[0]} checks")
sys.exit(1 if failures else 0)
