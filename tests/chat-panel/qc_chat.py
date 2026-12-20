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

# the words: every id the host sends for this pass (PanelStrings, after its « quality pass of 16 Dec » line) is in the catalog,
# and the panel's French fallback (CB_FR) says exactly the catalog's French
import re
_unq = lambda s: s.replace('\\"', '"').replace("\\\\", "\\")
_cat = {m[1]: (_unq(m[2]), _unq(m[3])) for m in re.finditer(r'^I18N\((\w+), L"((?:[^"\\]|\\.)*)", L"((?:[^"\\]|\\.)*)"\)', open(os.path.join(H.ROOT, "src", "i18n-catalog.inc"), encoding="utf-8").read(), re.M)}
_host = open(os.path.join(H.ROOT, "src", "chat-host.h"), encoding="utf-8").read()
_qc = _host[_host.index("// quality pass of 16 Dec, zone Chat"):] if "// quality pass of 16 Dec, zone Chat" in _host else ""; _qc = _qc[:_qc.index("return o;")] if "return o;" in _qc else _qc   # missing (an older tree): the words check fails, the rest still runs
QC_IDS = re.findall(r'\{"(\w+)", I::(\w+)\}', _qc)
_js = open(os.path.join(ASSETS, "chat-panel", "panel.js"), encoding="utf-8").read()
_fr = {m[1]: _unq(m[2]) for m in re.finditer(r'^\s+(\w+): "((?:[^"\\]|\\.)*)",', _js[_js.index("// quality pass of 16 Dec, zone Chat (the catalog"):], re.M)} if "// quality pass of 16 Dec, zone Chat (the catalog" in _js else {}
check(QC_IDS and all(a == b and a in _cat for a, b in QC_IDS), "-", "words: every id sent for this pass is in the catalog, under its own name", [a for a, b in QC_IDS if a != b or a not in _cat])
check(all(_fr.get(a) == _cat[a][0] for a, _ in QC_IDS if a in _cat), "-", "words: the panel's French fallback is the catalog's French", [a for a, _ in QC_IDS if a in _cat and _fr.get(a) != _cat[a][0]])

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

    # ------------------------------------------------------------ 2. a pasted image over 9 Mo is refused on screen, not only said
    if wanted(2):
        load("6.7a-vide")
        cdp.js("""(()=>{const c=document.querySelector('.cin');c.focus();const dt=new DataTransfer();
          dt.items.add(new File([new Uint8Array(9*1024*1024+1)],'grande.png',{type:'image/png'}));
          c.dispatchEvent(new ClipboardEvent('paste',{clipboardData:dt,bubbles:true,cancelable:true}))})()"""); sleep(.15)
        shown = strip_text()
        check("9 Mo" in shown and "trop lourde" in shown, 2, "a pasted image over 9 Mo: the refusal shows above the input (not only in the hidden live region)", shown)
        check("attachImage" not in posted(), 2, "…and nothing is sent to the host")
        type_in("x")
        check(strip_text() == "", 2, "…and it goes at the next word typed (point 1)", strip_text())

    # ------------------------------------------------------------ 6. « Tout annuler » that fails says why and what to do
    if wanted(6):
        LOCKED = "Rien n'a été annulé : Checkout.tsx est ouvert dans un autre programme ou protégé contre l'écriture. Fermez-le, puis réessayez."
        load("cb-replie")
        send({"type": "turn.undone", "turnId": "t1", "ok": False, "why": "locked", "file": "Checkout.tsx", "message": LOCKED}); sleep(.1)
        note = cdp.js("(()=>{const n=document.querySelector('.cb-conflict');return n?[n.textContent,n.getAttribute('role')]:null})()")
        check(note and note[0] == LOCKED and note[1] == "alert", 6, "a locked file: the host's whole sentence (cause + what to do), never « Impossible d'annuler … Vérifiez les fichiers concernés »", note)
        load("cb-replie")
        send({"type": "turn.undone", "turnId": "t1", "ok": False, "why": "conflict", "conflicts": ["src/components/Field.tsx"], "message": "Ces fichiers ont changé depuis : rien n'a été annulé."}); sleep(.1)
        note = cdp.js("(()=>{const n=document.querySelector('.cb-conflict');return n?n.textContent:''})()")
        check("Field.tsx" in note, 6, "a real conflict still names its files (the existing sentence)", note)

    # ------------------------------------------------------------ 11. small words
    if wanted(11):
        load("6.7a-vide")
        send({"type": "thread.reset", "conversationId": "c1", "items": [{"type": "message.user", "id": "u1", "text": "Bonjour", "elements": []}]})
        send({"type": "state", "agents": [{"id": "claude-code", "name": "Claude Code", "icon": "claude", "status": "error", "detail": "Version trop ancienne", "update": True}], "agentId": "claude-code"}); sleep(.15)
        btn = cdp.js("(()=>{const b=document.querySelector('.dock .strip .btn-s');return b?b.textContent:''})()")
        check(btn == "Mettre à jour", 11, "« Version trop ancienne »: the strip's button says « Mettre à jour » (the screen it opens says it)", btn)
        send({"type": "state", "agents": [{"id": "claude-code", "name": "Claude Code", "icon": "claude", "status": "error", "detail": "Préparation échouée : téléchargement abîmé."}], "agentId": "claude-code"}); sleep(.15)
        btn = cdp.js("(()=>{const b=document.querySelector('.dock .strip .btn-s');return b?b.textContent:''})()")
        check(btn == "Réessayer", 11, "any other agent error keeps « Réessayer »", btn)
    # ------------------------------------------------------------ 15. « Copier la réponse » says it; a refused copy is said
    if wanted(15):
        load("cb-replie")
        cdp.js("window.__said=[];new MutationObserver(()=>{for(const n of document.querySelectorAll('.sr-only'))if(n.textContent)window.__said.push(n.textContent)}).observe(document.body,{subtree:true,childList:true,characterData:true})")
        has = cdp.js("!!document.querySelector('[aria-label=\"Copier la réponse\"]')")
        check(has, 15, "the turn has its « Copier la réponse » button")
        if has:
            N = " "
            FAILED = "Copie impossible" + N + ": une autre application utilise le presse-papiers. Réessayez."
            CP = "document.querySelector('.icon-btn.cp-btn')"
            STATE = """(()=>{const b=document.querySelector('.icon-btn.cp-btn'),s=b.querySelectorAll('svg'),t=document.getElementById('cb-tip');
              return {label:b.getAttribute('aria-label'),done:b.classList.contains('done'),op:[...s].map(x=>getComputedStyle(x).opacity),dim:getComputedStyle(b.querySelector('.cp-ic')).opacity,size:[...s].map(x=>x.getBoundingClientRect().width),
                tr:getComputedStyle(s[0]).transitionDuration,tip:t&&!t.hidden?t.textContent:'',red:[...s].some(x=>getComputedStyle(x).color!==getComputedStyle(s[0]).color)}})()"""
            cdp.js("window.__copyOk=true;window.__said=[];" + CP + ".click()"); sleep(.3)
            s = cdp.js(STATE); said = cdp.js("window.__said")
            check(s["done"] and s["label"] == "Copié" and s["op"] == ["0", "1"] and s["dim"] == "0.6" and s["size"][0] == s["size"][1] and s["tr"] == "0.12s" and any("Copié" in x for x in said), 15,
                  "« Copier la réponse » copied: the icon becomes a check (same size, same colour) by a 120 ms cross-fade, its name « Copié », « Copié. » said", [s, said])
            sleep(1.4); s = cdp.js(STATE)
            check(not s["done"] and s["label"] == "Copier la réponse" and s["op"] == ["1", "0"], 15, "…back to the copy icon after 1.5 s", s)
            cdp.js("document.querySelectorAll('.sr-only').forEach(n=>{n.textContent=''});window.__copyOk=false;window.__said=[];" + CP + ".click()"); sleep(.3)
            s = cdp.js(STATE); said = cdp.js("window.__said")
            check(not s["done"] and s["op"] == ["1", "0"] and not s["red"] and s["tip"] == FAILED and s["label"] == "Copier la réponse", 15,
                  "refused: the icon stays, nothing turns red, its bubble shows by itself: « Copie impossible : une autre application utilise le presse-papiers. Réessayez. »", s)
            check(sum(FAILED in x for x in said) == 1 and not any("Copié" in x for x in said), 15, "…the screen reader hears the same sentence, once (never « Copié »)", said)
            sleep(2.5); s1 = cdp.js(STATE)["tip"]; sleep(1.5); s2 = cdp.js(STATE)["tip"]
            check(s1 == FAILED and s2 == "", 15, "…the bubble stays 4 s, then goes (pointer and focus elsewhere)", [s1, s2])
            r = cdp.js("(()=>{const r=" + CP + ".getBoundingClientRect();return [r.left+r.width/2,r.top+r.height/2]})()")
            cdp.js("window.__copyOk=false;" + CP + ".click()"); sleep(.1)
            cdp.call("Input.dispatchMouseEvent", type="mouseMoved", x=r[0], y=r[1]); sleep(4.4)
            s1 = cdp.js(STATE)["tip"]
            cdp.call("Input.dispatchMouseEvent", type="mouseMoved", x=5, y=5); sleep(.2)
            s2 = cdp.js(STATE)["tip"]
            check(s1 == FAILED and s2 == "", 15, "…longer while the pointer stays on the button; it goes when the pointer leaves", [s1, s2])
            cdp.js("window.__copyOk=null")
            load("cb-replie", reduced=True)
            check(cdp.js("getComputedStyle(document.querySelector('.icon-btn.cp-btn svg')).transitionDuration") == "0s", 15, "reduced motion: no cross-fade")
        load("markdown")
        cdp.js("window.__said=[];new MutationObserver(()=>{for(const n of document.querySelectorAll('.sr-only'))if(n.textContent)window.__said.push(n.textContent)}).observe(document.body,{subtree:true,childList:true,characterData:true})")
        # item 325 (Designer, 17 Dec 2026): a « Copier » with its word — « Copié » and the check for 1.5 s, the same bubble as
        # the icon-only one when refused, the width never moves, a second click starts again cleanly
        code_btn = cdp.js("!!document.querySelector('[aria-label=\"Copier le code\"]')")
        check(code_btn, 15, "the code block has its « Copier le code » button")
        if code_btn:
            N = "\u00a0"   # the catalogue's no-break space before « : »
            FAILED = "Copie impossible" + N + ": une autre application utilise le presse-papiers. Réessayez."
            WB = "document.querySelector('[data-cp=\"code\"]')"
            cdp.js("(b=>{b.dataset.cp='code';b.scrollIntoView({block:'center'})})(document.querySelector('[aria-label=\"Copier le code\"]'))"); sleep(.2)   # room above it for its bubble
            WSTATE = """(()=>{const b=""" + WB + """,s=b.querySelectorAll('.cp-ic svg'),t=document.getElementById('cb-tip'),r=b.getBoundingClientRect(),tr=t&&!t.hidden?t.getBoundingClientRect():null;
              return {label:b.getAttribute('aria-label'),word:b.querySelector('.cp-w').textContent,done:b.classList.contains('done'),w:r.width,h:r.height,
                op:[...s].map(x=>getComputedStyle(x).opacity),tr:getComputedStyle(s[0]).transitionDuration,tip:t&&!t.hidden?t.textContent:'',above:tr?tr.bottom<=r.top:null,
                red:[getComputedStyle(b).color,getComputedStyle(b.querySelector('.cp-w')).color,getComputedStyle(s[0]).color]}})()"""
            w0 = cdp.js(WSTATE)
            check(w0["word"] == "Copier" and w0["label"] == "Copier le code" and w0["op"] == ["1", "0"], 15, "« Copier le code » at rest: the word « Copier », the copy icon, its name says what it copies", w0)
            cdp.js("document.querySelectorAll('.sr-only').forEach(n=>{n.textContent=''});window.__copyOk=true;window.__said=[];" + WB + ".click()"); sleep(.3)
            w1 = cdp.js(WSTATE); said = cdp.js("window.__said")
            check(w1["done"] and w1["word"] == "Copié" and w1["label"] == "Copié" and w1["op"] == ["0", "1"] and w1["tr"] == "0.12s" and w1["tip"] == "", 15,
                  "copied: the word becomes « Copié », the icon the check (120 ms cross-fade), its name « Copié », no bubble", w1)
            check(w1["w"] == w0["w"] and w1["h"] == w0["h"], 15, "…the button keeps its width (it fits the longer of the two words)", [w0["w"], w1["w"]])
            check(sum("Copié" in x for x in said) == 1, 15, "…« Copié. » said once", said)
            sleep(.6); cdp.js("window.__copyOk=true;" + WB + ".click()"); sleep(1.1)
            w2 = cdp.js(WSTATE)
            check(w2["done"] and w2["word"] == "Copié", 15, "a second click restarts: 1.1 s after it (2 s after the first) it still reads « Copié »", w2)
            sleep(.7); w3 = cdp.js(WSTATE)
            check(not w3["done"] and w3["word"] == "Copier" and w3["label"] == "Copier le code" and w3["op"] == ["1", "0"] and w3["w"] == w0["w"], 15,
                  "…then back to « Copier » and the copy icon, its name « Copier le code », the same width", w3)
            cdp.js("document.querySelectorAll('.sr-only').forEach(n=>{n.textContent=''});window.__copyOk=false;window.__said=[];" + WB + ".click()"); sleep(.3)
            w4 = cdp.js(WSTATE); said = cdp.js("window.__said")
            check(not w4["done"] and w4["word"] == "Copier" and w4["op"] == ["1", "0"] and w4["red"] == w0["red"] and w4["tip"] == FAILED and w4["above"] is True and w4["w"] == w0["w"], 15,
                  "refused: the word and the icon stay, nothing turns red, the icon-only one's bubble shows above the button", w4)
            check(sum(FAILED in x for x in said) == 1 and not any("Copié" in x for x in said), 15, "…the screen reader hears the same sentence, once (never « Copié »)", said)
            cdp.js("window.__copyOk=true;" + WB + ".click()"); sleep(.3)
            w5 = cdp.js(WSTATE)
            check(w5["done"] and w5["word"] == "Copié" and w5["tip"] == "", 15, "a click again after a refusal: copied, the bubble gone", w5)
            sleep(1.5); w6 = cdp.js(WSTATE)
            check(not w6["done"] and w6["word"] == "Copier" and w6["tip"] == "", 15, "…and back, with no bubble left over", w6)
            # a button removed while its « Copié » shows: no timer acts on it, nothing is thrown, the next copy works
            cdp.js("window.__errs=[];window.addEventListener('error',e=>window.__errs.push(String(e.message)));window.__copyOk=true;window.__gone=" + WB + ";window.__gone.click()"); sleep(.1)
            cdp.js("window.__gone.remove()"); sleep(1.7)
            g = cdp.js("({errs:window.__errs,word:window.__gone.querySelector('.cp-w').textContent,tip:(t=>t&&!t.hidden?t.textContent:'')(document.getElementById('cb-tip'))})")
            check(g["errs"] == [] and g["tip"] == "", 15, "a « Copier » removed while it shows « Copié »: no error, no bubble left", g)

    # ------------------------------------------------------------ 18. « Connexion… » can be cancelled from the strip
    if wanted(18):
        load("6.7a-vide")
        send({"type": "thread.reset", "conversationId": "c1", "items": [{"type": "message.user", "id": "u1", "text": "Bonjour", "elements": []}]})
        send({"type": "state", "agents": [{"id": "claude", "name": "Claude Code", "icon": "claude", "status": "preparing", "detail": "Connexion…", "signingIn": True}], "agentId": "claude"}); sleep(.15)
        btn = cdp.js("(()=>{const b=document.querySelector('.dock .strip .btn-s');return b?b.textContent:''})()")
        check(btn == "Annuler", 18, "« Connexion… » in a conversation: the strip has « Annuler »", btn)
        if btn:
            cdp.js("document.querySelector('.dock .strip .btn-s').click()")
            last = cdp.js("window.__posted.filter(m=>m.type==='agents.setup.act').map(m=>m.agentId+':'+m.action)")
            check(last == ["claude:cancel"], 18, "…which asks the host what the block's « Annuler » asks (agents.setup.act cancel)", last)
        send({"type": "state", "agents": [{"id": "claude", "name": "Claude Code", "icon": "claude", "status": "preparing", "detail": "Préparation de Claude… 42 %", "progress": .42}], "agentId": "claude"}); sleep(.15)
        check(cdp.js("!document.querySelector('.dock .strip .btn-s')"), 18, "a download in progress keeps its strip without a button")

    # ------------------------------------------------------------ 10. a waiting message cut by « … » can be read whole
    if wanted(10):
        LONG = "Ensuite, rapproche le prix du bouton de paiement, mets le total en gras et vérifie que tout tient sur une ligne à 375 px de large."
        load("6.10-travaille")
        send({"type": "queue", "items": [{"id": "q1", "text": LONG}, {"id": "q2", "text": "Court"}]}); sleep(.15)
        cut = cdp.js("(()=>{const t=document.querySelectorAll('.queue .tx');return [t[0].scrollWidth>t[0].clientWidth, t[1].scrollWidth>t[1].clientWidth]})()")
        check(cut == [True, False], 10, "the long waiting message is cut by « … » in a 380 px panel, the short one is not", cut)
        def tip_after(js):
            cdp.js(js); sleep(.75)
            return cdp.js("(()=>{const t=document.getElementById('cb-tip');return t&&!t.hidden?t.textContent:''})()")
        hov = tip_after("document.querySelectorAll('.queue .tx')[0].dispatchEvent(new PointerEvent('pointerenter',{pointerType:'mouse'}))")
        check(hov == LONG, 10, "hover on the cut text: the chat's bubble shows the whole message", hov)
        cdp.js("document.querySelectorAll('.queue .tx')[0].dispatchEvent(new PointerEvent('pointerleave',{pointerType:'mouse'}))")
        # a key first (the last input is the keyboard: focus() is then :focus-visible, as a Tab is)
        cdp.call("Input.dispatchKeyEvent", type="keyDown", key="Shift", code="ShiftLeft", windowsVirtualKeyCode=16)
        cdp.call("Input.dispatchKeyEvent", type="keyUp", key="Shift", code="ShiftLeft", windowsVirtualKeyCode=16)
        foc = tip_after("document.querySelectorAll('.queue .btn-s')[0].focus()")
        check(foc == LONG, 10, "keyboard focus on « Envoyer maintenant »: the same bubble at once (what will leave)", [foc, cdp.js("document.querySelectorAll('.queue .btn-s')[0].matches(':focus-visible')")])
        cdp.js("document.activeElement.blur()")
        short = tip_after("document.querySelectorAll('.queue .tx')[1].dispatchEvent(new PointerEvent('pointerenter',{pointerType:'mouse'}))")
        check(short == "", 10, "a message that is not cut: no bubble", short)
        send({"type": "queue", "items": []}); sleep(.1)
        check(cdp.js("document.getElementById('cb-tip').hidden"), 10, "the row gone: its bubble goes with it")

    # ------------------------------------------------------------ 21. the thread stays glued to its end; an end or an error is « Nouveau message »
    if wanted(21):
        pill = lambda: cdp.js("(()=>{const p=document.querySelector('.newsteps');return p&&!p.hidden?p.textContent:''})()")
        load("6.6-nouvelles-etapes")
        before = pill()
        send({"type": "turn.end", "turnId": "t2", "stopReason": "end_turn", "durationMs": 9000, "changes": []}); sleep(.15)
        check("nouvelles" in before and pill() == "Nouveau message", 21, "scrolled up, the answer's end arrives: the pill says « Nouveau message », not « 3 nouvelles étapes »", [before, pill()])
        load("6.6-nouvelles-etapes")
        send({"type": "error", "id": "e21", "scope": "thread", "turnId": "t2", "title": "Claude s'est arrêté en route", "message": "La connexion avec Claude Code a été perdue."}); sleep(.15)
        check(pill() == "Nouveau message", 21, "scrolled up, an error arrives: « Nouveau message »", pill())
        load("6.6-nouvelles-etapes")
        # the pill clicked: text arrives while the smooth scroll is half-way (the first scroll event that is not at the end)
        cdp.js("""(()=>{window.__mid=0;const s=document.querySelector('.scroller');
          s.addEventListener('scroll',()=>{if(window.__mid||s.scrollTop<=0||s.scrollHeight-s.scrollTop-s.clientHeight<24)return;window.__mid=1;
            window.devHost.send({type:'message.agentChunk',turnId:'t2',messageId:'m21',text:Array.from({length:40},(_, k)=>'Ligne '+k+' de la réponse qui arrive pendant le défilement.').join('\\n\\n')})});
          document.querySelector('.newsteps').click()})()"""); sleep(1.2)
        end = cdp.js("(()=>{const s=document.querySelector('.scroller');return {mid:window.__mid,gap:Math.round(s.scrollHeight-s.scrollTop-s.clientHeight),pill:!document.querySelector('.newsteps').hidden}})()")
        check(end["mid"] == 1, 21, "the pill's scroll glides (a half-way scroll event was seen; else this runtime cannot prove the next check)", end)
        check(end["gap"] < 24 and not end["pill"], 21, "text arriving during the glide: the thread ends at its new end and the pill does not come back", end)
        cdp.js("(()=>{const s=document.querySelector('.scroller');s.scrollTop=0;s.dispatchEvent(new Event('scroll'))})()"); sleep(.1)
        send({"type": "message.agentChunk", "turnId": "t2", "messageId": "m21", "text": " Encore."}); sleep(.2)
        check(cdp.js("document.querySelector('.scroller').scrollTop") < 24, 21, "scrolled up again afterwards: the thread stays where the person put it")

    # ------------------------------------------------------------ 20. the permission card in a narrow panel
    if wanted(20):
        P_OPTS = ("options:[{optionId:'allow',name:'Autoriser',kind:'allow_once'},{optionId:'always',name:'Toujours autoriser',kind:'allow_always'},"
                  "{optionId:'reject',name:'Refuser',kind:'reject_once'}]")
        geo_js = ("(()=>{const c=document.querySelector('.perm');if(!c)return null;const R=c.getBoundingClientRect();const b=(s)=>{const n=c.querySelector(s);if(!n)return null;const r=n.getBoundingClientRect();"
                  "return [Math.round(r.left-R.left),Math.round(r.top-R.top),Math.round(r.right-R.left),Math.round(r.bottom-R.top)]};"
                  "return {w:Math.round(R.width),sw:b('.always'),refuse:b('.btn:not(.primary)'),allow:b('.btn.primary'),"
                  "order:[...c.querySelectorAll('.perm-ft button')].map(x=>x.classList.contains('always')?'sw':x.firstChild.textContent)}})()")
        seen = {}
        for panel in (320, 345, 349, 352, 380):   # the panel follows the window: min(380, max(320, window − 320)) — 345 / 352 = windows of 665 / 672 px
            load("6.10-travaille", w=panel)
            send({"type": "toolCall", "turnId": "t1", "id": "e1", "title": "Edit style.css", "kind": "edit", "status": "pending", "locations": [{"path": "C:\\site\\style.css"}]}); sleep(.15)
            cdp.js("window.devHost.send({type:'permission.request',requestId:'p1',turnId:'t1',toolCallId:'e1',title:'Claude veut modifier style.css',kind:'edit'," + P_OPTS + "})"); sleep(.3)
            g = cdp.js(geo_js); seen[panel] = g
            if not g: check(False, 20, f"panel {panel} px: the card shows"); continue
            two = g["refuse"][1] > g["sw"][1] + 10
            together = g["refuse"][1] == g["allow"][1] and 0 < g["allow"][0] - g["refuse"][2] <= 9
            inside = g["sw"][0] >= 0 and g["allow"][2] <= g["w"] - 11 and g["refuse"][0] >= 0
            check(inside and together and g["order"] == ["sw", "Refuser", "Autoriser"], 20, f"panel {panel} px: « Autoriser » stays in the card, « Refuser » and « Autoriser » together, order switch → Refuser → Autoriser", g)
            if panel in (320, 345): check(two and g["allow"][2] == g["w"] - 12, 20, f"panel {panel} px: the buttons go under the switch, on the right", g)
            if panel in (352, 380): check(not two and g["allow"][2] == g["w"] - 12, 20, f"panel {panel} px: one line, as before", g)
        print("     QC 20 geometry by panel width:", json.dumps(seen))

    # ------------------------------------------------------------ 8. menus and the history leave in 120 ms (Designer's board)
    if wanted(8):
        def esc():
            cdp.call("Input.dispatchKeyEvent", type="rawKeyDown", key="Escape", code="Escape", windowsVirtualKeyCode=27)
            cdp.call("Input.dispatchKeyEvent", type="keyUp", key="Escape", code="Escape", windowsVirtualKeyCode=27)
        load("6.7a-vide")
        cdp.js("document.querySelector('.tb.mode').click()"); sleep(.3)
        modes = cdp.js("""(()=>{const m=document.querySelector('.menu.modes');if(!m)return null;const R=m.getBoundingClientRect();
          return [...m.querySelectorAll('.mi .ds')].map(d=>{const r=d.getBoundingClientRect();return [Math.round((R.right-r.right)*10)/10,getComputedStyle(d).whiteSpace,Math.round(r.height)]})})()""")
        check(modes and all(x[0] >= 15.5 and x[1] == "normal" for x in modes), 8, "menu Mode: descriptions wrap and keep 16 px on the right (menu 6 + row 10) — already so on this branch", modes)
        esc()
        out = cdp.js("""(()=>{const live=document.querySelector('.menu:not(.menu-out)'),g=document.querySelector('.menu.menu-out'),b=document.querySelector('.tb.mode');
          if(!g)return {live:!!live,ghost:false};const cs=getComputedStyle(g);
          return {live:!!live,ghost:true,hidden:g.getAttribute('aria-hidden'),inert:g.inert,role:g.getAttribute('role'),pe:cs.pointerEvents,anim:[cs.animationName,cs.animationDuration,cs.animationTimingFunction],
                  expanded:b.getAttribute('aria-expanded'),focus:document.activeElement===b}})()""")
        check(out["ghost"] and not out["live"] and out["hidden"] == "true" and out["inert"] and out["role"] is None and out["pe"] == "none", 8,
              "Échap on the Mode menu: at once no live menu; the copy that leaves is aria-hidden, inert, lets the pointer through", out)
        check(out.get("anim") == ["menu-out", "0.12s", "ease-out"] and out.get("expanded") == "false" and out.get("focus"), 8,
              "…it fades out in 120 ms CSS ease-out (menu-out); aria-expanded false and the focus back on its button at once", out)
        sleep(.25)
        check(cdp.js("!document.querySelector('.menu')"), 8, "…and is gone after its 120 ms")
        cdp.js("document.querySelector('.tb.mode').click()"); sleep(.3); esc(); sleep(.03)
        cdp.js("document.querySelector('.tb.mode').click()"); sleep(.02)
        again = cdp.js("[document.querySelectorAll('.menu').length, document.querySelectorAll('.menu.menu-out').length, document.querySelector('.tb.mode').getAttribute('aria-expanded')]")
        check(again == [1, 0, "true"], 8, "opened again while it leaves: the leaving copy goes at once, one menu", again)
        load("6.7a-vide", reduced=True)
        cdp.js("document.querySelector('.tb.mode').click()"); sleep(.2); esc()
        check(cdp.js("!document.querySelector('.menu')"), 8, "reduced motion: the menu is removed at once")
        # the history
        load("6.7b-historique")
        esc()
        hist = cdp.js("""(()=>{const e=document.getElementById('history'),b=document.querySelector('[aria-label=Historique]'),cs=getComputedStyle(e);
          return {hidden:e.hidden,out:e.classList.contains('h-out'),inert:e.inert,pe:cs.pointerEvents,anim:[cs.animationName,cs.animationDuration,cs.animationTimingFunction],
                  expanded:b.getAttribute('aria-expanded'),focus:document.activeElement===b}})()""")
        check(not hist["hidden"] and hist["out"] and hist["inert"] and hist["pe"] == "none" and hist["anim"] == ["h-out", "0.12s", "ease-out"] and hist["expanded"] == "false" and hist["focus"], 8,
              "Échap on the history: it leaves in 120 ms CSS ease-out (inert, pointer through), aria-expanded false and the focus on « Historique » at once", hist)
        sleep(.25)
        check(cdp.js("document.getElementById('history').hidden"), 8, "…hidden at the end")
        cdp.js("document.querySelector('[aria-label=Historique]').click()"); sleep(.3); esc(); sleep(.06)
        mid = cdp.js("parseFloat(getComputedStyle(document.getElementById('history')).opacity)")
        cdp.js("document.querySelector('[aria-label=Historique]').click()"); sleep(.02)
        start = cdp.js("parseFloat(getComputedStyle(document.getElementById('history')).opacity)")
        sleep(.3)
        endv = cdp.js("[document.getElementById('history').hidden, document.getElementById('history').classList.contains('h-out'), parseFloat(getComputedStyle(document.getElementById('history')).opacity)]")
        check(0 < mid < 1 and start >= mid - .15 and endv == [False, False, 1], 8, "opened again while it leaves: the entrance starts from the opacity it had (not from 0), and ends whole", [mid, start, endv])
        load("6.7b-historique", reduced=True); esc()
        check(cdp.js("document.getElementById('history').hidden"), 8, "reduced motion: the history is hidden at once")
        # the permission card's exit (commit 3a620a02) is kept: the answered card fades in its own layer
        load("6.10-travaille")
        send({"type": "toolCall", "turnId": "t1", "id": "e1", "title": "Edit style.css", "kind": "edit", "status": "pending", "locations": [{"path": "C:\\site\\style.css"}]}); sleep(.15)
        cdp.js("window.devHost.send({type:'permission.request',requestId:'p1',turnId:'t1',toolCallId:'e1',title:'Claude veut modifier style.css',kind:'edit',options:[{optionId:'allow',name:'Autoriser',kind:'allow_once'},{optionId:'reject',name:'Refuser',kind:'reject_once'}]})"); sleep(.3)
        cdp.js("document.querySelector('.perm').__shownAt=-1e6;document.querySelector('.perm .btn.primary').click()"); sleep(.03)
        check(cdp.js("document.querySelector('.dock-ghosts').children.length") >= 1, 8, "the answered permission card leaves in its own layer (the existing hand-over, kept)")

    # ------------------------------------------------------------ 12. « + » or another conversation while the agent works asks first
    if wanted(12):
        N = " "
        def key(k, code, vk, shift=False):
            cdp.call("Input.dispatchKeyEvent", type="rawKeyDown", key=k, code=code, windowsVirtualKeyCode=vk, modifiers=8 if shift else 0)
            cdp.call("Input.dispatchKeyEvent", type="keyUp", key=k, code=code, windowsVirtualKeyCode=vk, modifiers=8 if shift else 0)
        PLUS = "document.querySelector('.hd-btn[aria-label=\"Nouveau chat\"]')"
        ASK = """(()=>{const a=document.querySelector('.ask:not(.ask-out)');if(!a)return null;const at=document.querySelector('.ask-on'),b=at?at.getBoundingClientRect():null,r=a.getBoundingClientRect(),cs=getComputedStyle(a),
          ap=document.getElementById('app').getBoundingClientRect(),L=id=>{const e=document.getElementById(a.getAttribute(id));return e?e.textContent:null};
          return {role:a.getAttribute('role'),modal:a.getAttribute('aria-modal'),title:L('aria-labelledby'),body:L('aria-describedby'),gap:b?Math.round(r.top-b.bottom):null,left:Math.round(r.left-ap.left),right:Math.round(ap.right-r.right),
            bg:cs.backgroundColor,border:cs.borderTopColor,radius:cs.borderRadius,pad:cs.padding,shadow:cs.boxShadow,anim:[cs.animationName,cs.animationDuration,cs.animationTimingFunction],
            focus:document.activeElement?document.activeElement.textContent:'',btns:[...a.querySelectorAll('.btn')].map(x=>{const c=getComputedStyle(x);return [x.textContent,c.backgroundColor,c.fontWeight,x.offsetHeight,c.borderRadius,c.paddingLeft]}),
            pressed:at?[at.className,getComputedStyle(at).backgroundColor]:null}})()"""
        load("6.10-travaille")
        for i, f in enumerate(["src/tokens.css", "src/Form.module.css", "src/Field.tsx"]):
            send({"type": "toolCall", "turnId": "t1", "id": f"e{i}", "title": "Edit " + f, "kind": "edit", "status": "completed", "locations": [{"path": f}]})
        send({"type": "toolCall", "turnId": "t1", "id": "e3", "title": "Edit src/Field.tsx", "kind": "edit", "status": "completed", "locations": [{"path": "src/Field.tsx"}]})
        send({"type": "toolCall", "turnId": "t1", "id": "e4", "title": "Edit src/Checkout.tsx", "kind": "edit", "status": "in_progress", "locations": [{"path": "src/Checkout.tsx"}]})
        send({"type": "toolCall", "turnId": "t1", "id": "e5", "title": "Edit src/Cart.tsx", "kind": "edit", "status": "failed", "locations": [{"path": "src/Cart.tsx"}]})
        send({"type": "queue", "items": [{"id": "q1", "text": "Et fais pareil pour le panier"}, {"id": "q2", "text": "Puis le total"}]}); sleep(.15)
        cdp.js("window.__posted.length=0")
        cdp.js(PLUS + ".click()"); sleep(.3)
        a = cdp.js(ASK)
        BODY = "Ouvrir un nouveau chat arrête son travail. Cette conversation reste dans l’historique, avec les 3" + N + "fichiers déjà modifiés. Les 2" + N + "suites en file ne seront pas envoyées."
        check(a and "newChat" not in posted(), 12, "« + » while the agent works: a question, nothing posted yet", [a, posted()])
        if a:
            check(a["role"] == "alertdialog" and a["modal"] == "true" and a["title"] == "Claude Code travaille encore" and a["body"] == BODY, 12,
                  "…an alertdialog named by its title, described by its body: 3 files done (a running or failed change is none, a file twice is one), 2 follow-ups lost", a)
            check(a["gap"] == 4 and a["left"] == 8 and a["right"] == 8, 12, "…4 under « + », the panel's width less 8 a side", a)
            check(a["bg"] == "rgb(36, 36, 36)" and a["border"] == "rgba(255, 255, 255, 0.1)" and a["radius"] == "12px" and a["pad"] == "12px" and "16px 48px" in a["shadow"], 12, "…the menus' surface (#242424, 1 px #FFFFFF1A, radius 12, 12 inside, shadow 0 16 48)", a)
            check(a["anim"] == ["menu-in", "0.15s", "cubic-bezier(0.23, 1, 0.32, 1)"], 12, "…enters like the menus: 150 ms cubic-bezier(0.23, 1, 0.32, 1), scale .97 and 4 px", a["anim"])
            check(a["btns"] == [["Continuer ici", "rgb(62, 103, 255)", "500", 28, "6px", "8px"], ["Arrêter et ouvrir", "rgba(255, 255, 255, 0.08)", "400", 28, "6px", "8px"]] and a["focus"] == "Continuer ici", 12,
                  "…« Continuer ici » in the accent (500) with the focus, « Arrêter et ouvrir » neutral #FFFFFF14 (400); 28 high, radius 6, 8 a side", a["btns"])
            check(a["pressed"] and "hd-btn" in a["pressed"][0] and a["pressed"][1] == "rgba(255, 255, 255, 0.06)", 12, "…« + » stays pressed (#FFFFFF0F)", a["pressed"])
            gap = cdp.js("(()=>{const t=document.querySelector('.ask .ask-tx'),f=document.querySelector('.ask .ask-ft'),b=document.querySelector('.ask .ask-b'),tt=document.querySelector('.ask .ask-t');return [Math.round(f.getBoundingClientRect().top-t.getBoundingClientRect().bottom),Math.round(b.getBoundingClientRect().top-tt.getBoundingClientRect().bottom),getComputedStyle(tt).fontWeight,getComputedStyle(b).color]})()")
            check(gap == [10, 4, "500", "rgba(255, 255, 255, 0.8)"], 12, "…10 between text and buttons, 4 between title and body; title 500, body white 80 %", gap)
            key("Tab", "Tab", 9); f1 = cdp.js("document.activeElement.textContent")
            key("Tab", "Tab", 9); f2 = cdp.js("document.activeElement.textContent")
            key("Tab", "Tab", 9, True); f3 = cdp.js("document.activeElement.textContent")
            check([f1, f2, f3] == ["Arrêter et ouvrir", "Continuer ici", "Arrêter et ouvrir"], 12, "…Tab stays in the question", [f1, f2, f3])
            key("Escape", "Escape", 27); sleep(.03)
            out = cdp.js("(()=>{const g=document.querySelector('.ask.ask-out');if(!g)return null;const cs=getComputedStyle(g);return [cs.animationName,cs.animationDuration,cs.animationTimingFunction,g.inert,g.getAttribute('role'),document.activeElement===" + PLUS + ",!!document.querySelector('.ask:not(.ask-out)'),document.querySelector('.ask-on')===null]})()")
            check(out == ["fade-out", "0.12s", "ease-out", True, None, True, False, True], 12, "Échap = « Continuer ici »: it fades out in 120 ms ease-out (inert), the focus back on « + », not pressed any more", out)
            sleep(.25)
            check(cdp.js("!document.querySelector('.ask')") and "newChat" not in posted(), 12, "…gone after its 120 ms; nothing posted (the agent keeps working)", posted())
            cdp.js(PLUS + ".click()"); sleep(.2)
            cdp.js("(()=>{const l=document.querySelector('.log');l.dispatchEvent(new PointerEvent('pointerdown',{bubbles:true}))})()"); sleep(.25)
            check(cdp.js("!document.querySelector('.ask')") and "newChat" not in posted(), 12, "a click outside = « Continuer ici »")
            cdp.js(PLUS + ".click()"); sleep(.2)
            cdp.js("document.querySelector('.ask .btn.neutral').click()"); sleep(.05)
            check(posted().count("newChat") == 1, 12, "« Arrêter et ouvrir »: only now `newChat` goes", posted())
        # the profile's accent (the host's `agents.setup.accent`), never a fixed blue
        load("6.10-travaille")
        send({"type": "agents.setup", "show": False, "title": "t", "body": "b", "note": "n", "accent": "#0099A0", "rows": []}); sleep(.1)
        cdp.js(PLUS + ".click()"); sleep(.3)
        a = cdp.js(ASK)
        check(a and a["btns"][0][1] == "rgb(0, 153, 160)", 12, "« Continuer ici » wears the profile's accent (#0099A0 here)", a and a["btns"])
        check(a and a["body"] == "Ouvrir un nouveau chat arrête son travail. Cette conversation reste dans l’historique.", 12, "no file changed, no queue: « Cette conversation reste dans l’historique. » alone", a and a["body"])
        send({"type": "queue", "items": [{"id": "q1", "text": "Et fais pareil pour le panier"}]}); sleep(.1)
        cdp.js("document.querySelector('.ask .btn.primary').click()"); sleep(.2)
        send({"type": "toolCall", "turnId": "t1", "id": "e0", "title": "Edit src/tokens.css", "kind": "edit", "status": "completed", "locations": [{"path": "src/tokens.css"}]}); sleep(.05)
        cdp.js(PLUS + ".click()"); sleep(.3)
        a = cdp.js(ASK)
        check(a and a["body"].endswith("avec le fichier déjà modifié. La suite en file ne sera pas envoyée."), 12, "one file, one follow-up: the singular words", a and a["body"])
        # the history: another conversation asks, under its row; the one open and no turn open at once
        # Designer (17 Dec 2026): the agent finishes while the question is shown — it closes with its exit, nothing starts,
        # « L’agent a terminé. » politely, the focus back on the button that opened it
        for opener, what in ((PLUS, "newChat"), ("document.querySelector('.hrow[data-hid=c2]')", "history.select")):
            if what == "newChat": load("6.10-travaille")
            else: load("6.7b-historique"); send({"type": "state", "running": True})
            cdp.js("window.__said=[];new MutationObserver(()=>{for(const n of document.querySelectorAll('.sr-only'))if(n.textContent)window.__said.push(n.textContent)}).observe(document.body,{subtree:true,childList:true,characterData:true})")
            cdp.js("window.__posted.length=0;" + opener + ".click()"); sleep(.3)
            shown = cdp.js("!!document.querySelector('.ask:not(.ask-out)')")
            send({"type": "state", "running": False}); sleep(.05)
            out = cdp.js("(()=>{const a=document.querySelector('.ask');return a?[a.classList.contains('ask-out'),getComputedStyle(a).animationName,a.inert]:null})()")
            sleep(.3)
            fin = cdp.js("(()=>{const o=" + opener + ";return {gone:!document.querySelector('.ask'),focus:document.activeElement===o,pressed:o.classList.contains('ask-on'),said:window.__said,posted:window.__posted.map(m=>m.type)}})()")
            check(shown and out and out[0] and out[1] == "fade-out" and out[2] and fin["gone"] and fin["focus"] and not fin["pressed"] and what not in fin["posted"]
                  and any(s.endswith("L’agent a terminé.") or "L’agent a terminé." in s for s in fin["said"]), 12,
                  "the agent finishes while « … travaille encore » is shown (" + what + "): it leaves by its exit, nothing starts, « L’agent a terminé. » said, focus back on its button", [shown, out, fin])
        load("6.7b-historique")
        send({"type": "state", "running": True})   # the scenario's conversation says « En cours »; the turn itself runs
        send({"type": "queue", "items": [{"id": "q1", "text": "Et fais pareil pour le panier"}, {"id": "q2", "text": "Puis le total"}]}); sleep(.1)
        cdp.js("window.__posted.length=0")
        cdp.js("document.querySelector('.hrow[data-hid=c2]').click()"); sleep(.3)
        a = cdp.js(ASK)
        check(a and a["body"] == "Ouvrir «" + N + "Bouton de paiement" + N + "» arrête son travail. Cette conversation reste dans l’historique. Les 2" + N + "suites en file ne seront pas envoyées." and "history.select" not in posted(), 12,
              "another conversation of the history: « Ouvrir « Bouton de paiement » arrête son travail… », nothing posted", [a and a["body"], posted()])
        check(a and a["gap"] == 4 and a["left"] == 8 and a["pressed"] and "hrow" in a["pressed"][0] and a["pressed"][1] == "rgba(255, 255, 255, 0.08)", 12, "…4 under its row, which stays pressed (#FFFFFF14)", a)
        send({"type": "history", "items": [
            {"id": "c1", "title": "Titre de la page", "subtitle": "Modifie Footer.tsx…", "siteLabel": "127.0.0.1:5173", "thisSite": True, "agentIcon": "claude", "updatedAt": "2026-12-17T10:00:00Z", "running": True, "current": True},
            {"id": "c2", "title": "Bouton de paiement", "subtitle": "1 fichier modifié", "siteLabel": "127.0.0.1:5173", "thisSite": True, "agentIcon": "claude", "updatedAt": "2026-12-17T09:58:00Z"}]}); sleep(.1)
        kept = cdp.js("(()=>{const a=document.querySelector('.ask:not(.ask-out)'),r=document.querySelector('.hrow[data-hid=c2]');return !!a&&r.classList.contains('ask-on')&&Math.round(a.getBoundingClientRect().top-r.getBoundingClientRect().bottom)})()")
        check(kept == 4, 12, "the list redrawn while it is open (« En cours » moves on): the question stays, on its new row", kept)
        cdp.js("document.querySelector('.ask .btn.neutral').click()"); sleep(.2)
        sel = cdp.js("window.__posted.filter(m=>m.type==='history.select').map(m=>m.id)")
        check(sel == ["c2"] and cdp.js("document.getElementById('history').classList.contains('h-out')||document.getElementById('history').hidden"), 12, "« Arrêter et ouvrir »: `history.select` c2 goes, the history closes", sel)
        load("6.7b-historique")
        send({"type": "state", "running": True})
        cdp.js("window.__posted.length=0")
        cdp.js("document.querySelector('.h-new').click()"); sleep(.3)
        a = cdp.js(ASK)
        check(a and a["body"].startswith("Ouvrir un nouveau chat") and a["gap"] == 4 and "newChat" not in posted(), 12, "the history's « Nouveau » asks too, under it", a)
        key("Escape", "Escape", 27); sleep(.05)
        check(cdp.js("document.activeElement===document.querySelector('.h-new')&&!document.getElementById('history').hidden&&!document.getElementById('history').classList.contains('h-out')"), 12, "…Échap closes the question only: the history stays, the focus on « Nouveau »")
        cdp.js("window.__posted.length=0")
        cdp.js("document.querySelector('.hrow[data-hid=c1]').click()"); sleep(.2)
        check(not cdp.js("!!document.querySelector('.ask:not(.ask-out)')") and cdp.js("window.__posted.filter(m=>m.type==='history.select').length") == 0 and cdp.js("document.getElementById('history').classList.contains('h-out')||document.getElementById('history').hidden"), 12,
              "the conversation already open, the agent working: no question, no `history.select` (the host stopped the turn to reopen it), the history closes")
        load("6.11-fait")
        cdp.js("window.__posted.length=0")
        cdp.js(PLUS + ".click()"); sleep(.2)
        check(not cdp.js("!!document.querySelector('.ask')") and posted().count("newChat") == 1, 12, "no turn running: « + » opens a new chat at once, as before", posted())
        load("6.10-travaille", reduced=True)
        cdp.js(PLUS + ".click()"); sleep(.2)
        a = cdp.js(ASK)
        check(a and a["anim"][:2] == ["fade", "0.15s"], 12, "reduced motion: a fade only", a and a["anim"])

    # ------------------------------------------------------------ 13. « Modifier » keeps the images, the elements and the text
    if wanted(13):
        N = " "
        PNG = "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNkYAAAAAYAAjCB0C8AAAAASUVORK5CYII="
        EL1 = {"id": "el-form", "label": "form.checkout", "kind": "block", "selector": "form.checkout"}
        EL2 = {"id": "el-badge", "label": "span.badge", "kind": "text", "selector": "span.badge"}
        ASK13 = "Passe ce formulaire en une colonne sous 640 px et harmonise les espacements avec le reste du site"
        def thread13(text=ASK13):
            send({"type": "thread.reset", "conversationId": "c1", "items": [
                {"type": "message.user", "id": "ut1", "text": text, "elements": [EL1, EL2], "attachments": [{"id": "at_1", "name": "capture.png", "thumb": PNG}]},
                {"type": "turn.start", "turnId": "t1", "model": "Sonnet 5.5", "effort": "Élevé"},
                {"type": "message.agentChunk", "turnId": "t1", "messageId": "m1", "text": "Les espacements sont écrits en dur. Je les remplace par les variables du thème."},
                {"type": "turn.end", "turnId": "t1", "stopReason": "end_turn", "durationMs": 38000}]}); sleep(.2)
        ED = """(()=>{const e=document.querySelector('.editor');if(!e)return null;const g=e.querySelector('.ed-go'),c=e.querySelector('.btn.ghost'),s=e.querySelector('.ed-sw'),f=e.querySelector('.ed-fail:not([hidden])');
          const st=x=>x?[x.textContent,getComputedStyle(x).backgroundColor,getComputedStyle(x).fontWeight,getComputedStyle(x).opacity,x.disabled]:null;
          return {text:e.querySelector('textarea').value,thumbs:e.querySelectorAll('.ed-parts .thumb').length,chips:[...e.querySelectorAll('.ed-parts .chip')].map(x=>x.dataset.label),
            sw:s?[s.textContent,s.getAttribute('aria-checked'),getComputedStyle(s.querySelector('.sw')).backgroundColor,s.getAttribute('role')]:null,go:st(g),cancel:st(c),
            fail:f?[f.textContent.replace(f.querySelector('.sr-only')?f.querySelector('.sr-only').textContent:'',''),f.getAttribute('role'),getComputedStyle(f).color,f.querySelector('b')?f.querySelector('b').textContent:null]:null,
            wait:e.classList.contains('wait'),focus:document.activeElement?document.activeElement.textContent:''}})()"""
        edit_posts = lambda: cdp.js("window.__posted.filter(m=>m.type==='message.edit').map(m=>({text:m.text,elements:m.elements,attachments:m.attachments,restore:m.restore}))")
        # the pencil is not shown while the agent works
        load("6.10-travaille")
        vis = cdp.js("getComputedStyle(document.querySelector('.um .um-tools')).visibility")
        send({"type": "state", "running": False}); sleep(.3)
        vis2 = cdp.js("getComputedStyle(document.querySelector('.um .um-tools')).visibility")
        check(vis == "hidden" and vis2 == "visible", 13, "the pencil is not shown while the agent works (the host refuses an edit then), back when it ends", [vis, vis2])
        load("6.11-fait")
        thread13()
        cdp.js("window.__editFiles=['src/styles/tokens.css','src/Form.module.css','src/components/Field.tsx'];window.__posted.length=0")
        cdp.js("document.querySelector('.um .um-tools .icon-btn').click()"); sleep(.05)
        grew = cdp.js("(()=>{const e=document.querySelector('.editor');return e?e.getAnimations().filter(a=>a.effect&&a.effect.getTiming().duration===160).length:0})()")
        sleep(.3)
        e = cdp.js(ED)
        check(e and e["text"] == ASK13 and e["thumbs"] == 1 and e["chips"] == ["form.checkout", "span.badge"], 13, "the editor keeps the message's image and elements (they were hidden and dropped)", e)
        SW = "Renvoyer fait aussi revenir 3" + N + "fichiers comme avant ce message. Les changements faits après seront perdus, sans retour possible."
        check(e and e["sw"] == [SW, "true", "rgb(62, 103, 255)", "switch"] and "message.editOpen" in posted(), 13,
              "at its opening the host says what would go back: the switch line, on by default, ending « sans retour possible »", e and e["sw"])
        check(e and e["go"][:3] == ["Revenir et renvoyer", "rgba(255, 255, 255, 0.08)", "400"] and e["cancel"][:3] == ["Annuler", "rgba(0, 0, 0, 0)", "500"], 13,
              "…the button says what it does: « Revenir et renvoyer », neutral (it loses changes); « Annuler » ghost", e and [e["go"], e["cancel"]])
        check(grew >= 1, 13, "…the editor grows for the switch line in 160 ms", grew)
        tip = cdp.js("(()=>{const b=document.querySelector('.ed-sw b');b.dispatchEvent(new PointerEvent('pointerenter',{pointerType:'mouse'}));return new Promise(r=>setTimeout(()=>{const t=document.getElementById('cb-tip');r(t&&!t.hidden?t.textContent:'')},750))})()")
        check(tip == "src/styles/tokens.css\nsrc/Form.module.css\nsrc/components/Field.tsx", 13, "…the files' names in the tooltip of « 3 fichiers »", tip)
        xs = cdp.js("(()=>{const t=document.querySelector('.ed-parts .thumb .x'),c=document.querySelector('.ed-parts .chip .chip-x');return [t.getAttribute('aria-label'),getComputedStyle(t).opacity,c.getAttribute('aria-label'),getComputedStyle(c).opacity]})()")
        check(xs == ["Retirer l’image", "1", "Retirer form.checkout", "0"], 13, "an image's × always shown, an element's only on hover and focus (as in the input)", xs)
        cdp.js("document.querySelector('.ed-sw').click()"); sleep(.2)
        e = cdp.js(ED)
        check(e and e["sw"][1] == "false" and e["go"][:3] == ["Renvoyer", "rgb(62, 103, 255)", "500"], 13, "switch off: « Renvoyer », in the accent", e and [e["sw"], e["go"]])
        cdp.js("document.querySelector('.ed-sw').click()"); sleep(.2)
        cdp.js("[...document.querySelectorAll('.ed-parts .chip')].find(c=>c.dataset.label==='span.badge').querySelector('.chip-x').click()"); sleep(.4)
        e = cdp.js(ED)
        check(e and e["chips"] == ["form.checkout"], 13, "an element removed leaves the row (fade, then the row closes)", e and e["chips"])
        cdp.js("window.__posted.length=0;document.querySelector('.ed-go').click()"); sleep(.3)
        e = cdp.js(ED)
        check(edit_posts() == [{"text": ASK13, "elements": ["el-form"], "attachments": ["at_1"], "restore": True}], 13, "« Revenir et renvoyer » sends the text, the elements and the image kept, and the switch", edit_posts())
        check(e and e["wait"] and e["go"][3] == "0.32" and e["go"][4] and e["cancel"][3] == "0.32", 13, "…the editor stays open, its buttons in place at 32 % and inactive, until the answer", e)
        cdp.js("document.querySelector('.editor textarea').dispatchEvent(new KeyboardEvent('keydown',{key:'Escape',bubbles:true}))"); sleep(.05)
        check(cdp.js("!!document.querySelector('.editor')"), 13, "…Échap does not close it while it waits")
        # the restore fails: the editor keeps it all and says why
        send({"type": "turn.undone", "turnId": "t1", "ok": False, "why": "locked", "file": "Checkout.tsx", "message": "Rien n'a été annulé…", "detail": "ERROR_SHARING_VIOLATION (32) · src/checkout/Checkout.tsx"}); sleep(.3)
        e = cdp.js(ED)
        FAIL = "Rien n’est revenu" + N + ": Checkout.tsx est ouvert dans un autre programme ou protégé contre l’écriture. Fermez-le, puis réessayez. Votre message n’est pas parti."
        check(e and e["text"] == ASK13 and e["thumbs"] == 1 and e["chips"] == ["form.checkout"] and not e["wait"], 13, "a failed restore: the editor stays open with its text, image and element", e)
        check(e and e["fail"] == [FAIL, "alert", "rgb(255, 123, 110)", "Checkout.tsx"], 13, "…a red line (alert) says why and what to do, the file in 500", e and e["fail"])
        check(e and e["go"][:2] == ["Réessayer", "rgb(62, 103, 255)"] and e["focus"] == "Réessayer", 13, "…« Réessayer » in the accent takes the focus", e and [e["go"], e["focus"]])
        check(cdp.js("!document.querySelector('.cb-conflict')"), 13, "…said in the editor only (not as « Tout annuler »'s note on the turn)")
        cdp.call("Input.dispatchKeyEvent", type="keyDown", key="Shift", code="ShiftLeft", windowsVirtualKeyCode=16)
        cdp.call("Input.dispatchKeyEvent", type="keyUp", key="Shift", code="ShiftLeft", windowsVirtualKeyCode=16)
        dtip = cdp.js("(()=>{document.querySelector('.ed-fail').focus();const t=document.getElementById('cb-tip');return t&&!t.hidden?t.textContent:''})()")
        check(dtip == "ERROR_SHARING_VIOLATION (32) · src/checkout/Checkout.tsx", 13, "…its raw cause in the chat's tooltip (keyboard focus)", dtip)
        cdp.js("window.__posted.length=0;document.querySelector('.ed-go').click()"); sleep(.1)
        check(edit_posts() == [{"text": ASK13, "elements": ["el-form"], "attachments": ["at_1"], "restore": True}], 13, "« Réessayer » does the same again", edit_posts())
        send({"type": "turn.undone", "turnId": "t1", "ok": False, "why": "conflict", "conflicts": ["src/checkout/Checkout.tsx"], "message": "x"}); sleep(.3)
        e = cdp.js(ED)
        check(e and e["fail"] and e["fail"][0] == "Ces fichiers ont changé depuis" + N + ": Checkout.tsx. Rien n’est revenu. Coupez l’interrupteur pour renvoyer sans revenir." and e["sw"][1] == "false" and e["go"][:2] == ["Renvoyer", "rgb(62, 103, 255)"], 13,
              "the files changed since: no « Réessayer » — the switch off, « Renvoyer » in the accent", e)
        # « Annuler » keeps a draft; the pencil opens it as it was
        cdp.js("(()=>{const t=document.querySelector('.editor textarea');t.value='Une colonne sous 640 px';t.dispatchEvent(new Event('input'))})()")
        cdp.js("document.querySelector('.editor .btn.ghost').click()"); sleep(.1)
        closed = cdp.js("!document.querySelector('.editor') && document.querySelector('.um .bubble').textContent")
        cdp.js("document.querySelector('.um .um-tools .icon-btn').click()"); sleep(.3)
        e = cdp.js(ED)
        check(closed and e and e["text"] == "Une colonne sous 640 px" and e["chips"] == ["form.checkout"] and e["thumbs"] == 1, 13, "« Annuler » sends nothing and keeps what was written as a draft: the pencil opens it as it was", [closed, e])
        # the host's own refusal (`edit.failed`)
        cdp.js("document.querySelector('.ed-go').click()"); sleep(.05)
        send({"type": "edit.failed", "messageId": "ut1", "why": "busy", "message": "L’agent travaille encore" + N + ": attendez la fin de sa réponse, puis réessayez. Votre message n’est pas parti."}); sleep(.3)
        e = cdp.js(ED)
        check(e and e["fail"] and e["fail"][0].startswith("L’agent travaille encore") and e["go"][0] == "Réessayer" and e["text"] == "Une colonne sous 640 px", 13, "a refusal by the host (`edit.failed`) is said the same way, nothing lost", e)
        # it left: the thread redrawn by its resend; the draft goes with it
        cdp.js("document.querySelector('.ed-go').click()"); sleep(.05)
        thread13("Une colonne sous 640 px")
        cdp.js("document.querySelector('.um .um-tools .icon-btn').click()"); sleep(.3)
        e = cdp.js(ED)
        check(e and e["text"] == "Une colonne sous 640 px" and e["chips"] == ["form.checkout", "span.badge"], 13, "sent: the editor closes with the thread redrawn, the old draft is gone", e)
        load("6.11-fait", reduced=True)
        thread13()
        cdp.js("document.querySelector('.um .um-tools .icon-btn').click()"); sleep(.05)
        grew = cdp.js("(()=>{const e=document.querySelector('.editor');return e?e.getAnimations().filter(a=>a.effect&&a.effect.getKeyframes&&a.effect.getKeyframes().some(k=>'height' in k)).length:-1})()")
        check(grew == 0, 13, "reduced motion: no height glide", grew)

        # coordinator 17 Dec (Designer: confirmed): a message with an image and no text — « Renvoyer » sends it, as the input
        # sends an image alone; with neither text nor image nor element it is disabled
        load("6.11-fait")
        send({"type": "thread.reset", "conversationId": "c1", "items": [
            {"type": "message.user", "id": "ut1", "text": "", "elements": [], "attachments": [{"id": "at_1", "name": "capture.png", "thumb": PNG}]},
            {"type": "turn.start", "turnId": "t1", "model": "Sonnet 5.5", "effort": "Élevé"},
            {"type": "message.agentChunk", "turnId": "t1", "messageId": "m1", "text": "C’est la page de paiement."},
            {"type": "turn.end", "turnId": "t1", "stopReason": "end_turn", "durationMs": 9000}]}); sleep(.2)
        cdp.js("window.__editFiles=[];window.__posted.length=0;document.querySelector('.um .um-tools .icon-btn').click()"); sleep(.3)
        e = cdp.js(ED)
        cdp.js("document.querySelector('.ed-go').click()"); sleep(.1)
        check(e and e["go"][4] is False and e["go"][3] == "1" and edit_posts() == [{"text": "", "elements": [], "attachments": ["at_1"], "restore": False}], 13,
              "an image and no text: « Renvoyer » is enabled and sends the image alone", [e, edit_posts()])
        load("6.11-fait")
        send({"type": "thread.reset", "conversationId": "c1", "items": [
            {"type": "message.user", "id": "ut1", "text": "", "elements": [], "attachments": [{"id": "at_1", "name": "capture.png", "thumb": PNG}]},
            {"type": "turn.start", "turnId": "t1", "model": "Sonnet 5.5", "effort": "Élevé"},
            {"type": "turn.end", "turnId": "t1", "stopReason": "end_turn", "durationMs": 9000}]}); sleep(.2)
        cdp.js("window.__posted.length=0;document.querySelector('.um .um-tools .icon-btn').click()"); sleep(.3)
        cdp.js("document.querySelector('.editor .ed-parts .x').click()"); sleep(.5)
        e = cdp.js(ED)
        cdp.js("(()=>{const t=document.querySelector('.editor textarea');t.focus();t.dispatchEvent(new KeyboardEvent('keydown',{key:'Enter',bubbles:true}))})()"); cdp.js("document.querySelector('.ed-go').click()"); sleep(.1)
        check(e and e["thumbs"] == 0 and e["go"][4] is True and e["go"][3] == "0.32" and edit_posts() == [], 13, "the image removed, no text: « Renvoyer » disabled (white 32 %), Entrée and a click send nothing", [e, edit_posts()])
        cdp.js("(()=>{const t=document.querySelector('.editor textarea');t.value='Et le panier ?';t.dispatchEvent(new Event('input'))})()"); sleep(.05)
        check(cdp.js("document.querySelector('.ed-go').disabled") is False, 13, "…a text written enables it again")
    # ------------------------------------------------------------ 14. « Revenir » asks first, then says what went back
    if wanted(14):
        N = " "
        EL1 = {"id": "el-form", "label": "form.checkout", "kind": "block", "selector": "form.checkout"}
        ch = lambda *ps: [{"path": x, "status": "modified", "added": 3, "removed": 1} for x in ps]
        def thread14():
            send({"type": "thread.reset", "conversationId": "c1", "items": [
                {"type": "message.user", "id": "ut1", "text": "Passe ce formulaire en une colonne sur mobile", "elements": [EL1]},
                {"type": "turn.start", "turnId": "t1", "model": "Sonnet 5.5", "effort": "Élevé"},
                {"type": "message.agentChunk", "turnId": "t1", "messageId": "m1", "text": "Les espacements sont écrits en dur."},
                {"type": "turn.end", "turnId": "t1", "stopReason": "end_turn", "durationMs": 38000, "changes": ch("src/styles/tokens.css", "src/Form.module.css", "src/components/Field.tsx"), "checkpointId": "cp1", "undoable": True},
                {"type": "message.user", "id": "ut2", "text": "Et aligne le bouton Payer à droite", "elements": []},
                {"type": "turn.start", "turnId": "t2", "model": "Sonnet 5.5", "effort": "Élevé"},
                {"type": "message.agentChunk", "turnId": "t2", "messageId": "m2", "text": "C'est fait."},
                {"type": "turn.end", "turnId": "t2", "stopReason": "end_turn", "durationMs": 12000, "changes": ch("src/checkout/Checkout.tsx", "src/Cart.tsx", "src/Form.module.css"), "checkpointId": "cp2", "undoable": True}]}); sleep(.3)
        RW = "document.querySelector('.um[data-id=ut1] .rewind')"
        ASK = """(()=>{const a=document.querySelector('.rw-ask:not([inert])');if(!a)return null;const L=id=>{const e=document.getElementById(a.getAttribute(id));return e?e.textContent:null};
          const f=a.querySelector('.ed-fail');return {role:a.getAttribute('role'),title:L('aria-labelledby'),body:L('aria-describedby'),after:a.previousElementSibling&&a.previousElementSibling.dataset.id,
            bold:[...a.querySelectorAll('.rw-b b')].map(x=>x.textContent),btns:[...a.querySelectorAll('.row .btn')].map(x=>[x.textContent,getComputedStyle(x).backgroundColor,getComputedStyle(x).fontWeight]),
            focus:document.activeElement?document.activeElement.textContent:'',wait:a.classList.contains('wait'),
            fail:f?[f.textContent.replace(f.querySelector('.sr-only')?f.querySelector('.sr-only').textContent:'',''),f.getAttribute('role')]:null,
            box:[getComputedStyle(a).backgroundColor,getComputedStyle(a).borderRadius,getComputedStyle(a).padding]}})()"""
        restores = lambda: cdp.js("window.__posted.filter(m=>m.type==='checkpoint.restore').map(m=>m.checkpointId)")
        load("6.11-fait")
        thread14()
        r = cdp.js("(()=>{const b=" + RW + ";if(!b)return null;const cs=getComputedStyle(b);return {first:b===b.parentNode.firstElementChild,row:b.parentNode.className,next:b.nextElementSibling&&b.nextElementSibling.dataset.label,inBubble:!!b.closest('.bubble'),h:b.offsetHeight,radius:cs.borderRadius,font:[cs.fontSize,cs.fontWeight],op:cs.opacity,text:b.textContent,label:b.getAttribute('aria-label')}})()")
        check(r and r["first"] and r["row"] == "um-attach" and r["next"] == "form.checkout" and not r["inBubble"] and r["h"] == 20 and r["radius"] == "4px" and r["font"] == ["12px", "500"] and r["op"] == "0", 14,
              "« Revenir » left the bubble: under it, left of the elements, 20 high, radius 4, 12/16 500, shown on hover / focus only", r)
        send({"type": "state", "running": True}); sleep(.3)
        check(cdp.js("getComputedStyle(" + RW + ").visibility") == "hidden", 14, "…not while the agent works")
        send({"type": "state", "running": False}); sleep(.3)
        cdp.js("window.__posted.length=0;" + RW + ".click()"); sleep(.3)
        a = cdp.js(ASK)
        cdp.js("document.querySelector('.rw-ask .rw-go').click()"); sleep(.05)
        check(restores() == [], 14, "« Revenir » does nothing in its first 600 ms (a click that came with the question)")
        BODY = ("5" + N + "fichiers reviendront comme avant" + N + ": tokens.css, Form.module.css, Field.tsx et 2" + N + "autres. Les changements des 2" + N + "tours suivants seront perdus, sans retour possible.")
        check(a and restores() == [] and a["role"] == "alertdialog" and a["title"] == "Revenir avant ce message" + N + "?" and a["body"] == BODY and a["after"] == "ut1", 14,
              "its click asks first, in the thread under the message: 5 files (3 named, « et 2 autres »), 2 turns lost « sans retour possible »; nothing restored yet", a)
        check(a and a["bold"] == ["tokens.css", "Form.module.css", "Field.tsx"] and a["box"] == ["rgb(31, 31, 31)", "16px", "12px"], 14, "…the names in 500; the input's surface (#1F1F1F, radius 16, 12 inside)", a)
        check(a and a["btns"] == [["Annuler", "rgb(62, 103, 255)", "500"], ["Revenir", "rgba(255, 255, 255, 0.08)", "400"]] and a["focus"] == "Annuler", 14, "…« Annuler » in the accent with the focus, « Revenir » neutral", a and [a["btns"], a["focus"]])
        tip = cdp.js("(()=>{const b=document.querySelector('.rw-more');b.dispatchEvent(new PointerEvent('pointerenter',{pointerType:'mouse'}));return new Promise(r=>setTimeout(()=>{const t=document.getElementById('cb-tip');r(t&&!t.hidden?t.textContent:'')},750))})()")
        check(tip == "src/styles/tokens.css\nsrc/Form.module.css\nsrc/components/Field.tsx\nsrc/checkout/Checkout.tsx\nsrc/Cart.tsx", 14, "…the whole list in the tooltip of « et 2 autres »", tip)
        # C5: a first Échap with the bubble of « et 2 autres » up hides that bubble only; the next one is « Annuler »
        cdp.js("document.querySelector('.rw-more').dispatchEvent(new KeyboardEvent('keydown',{key:'Escape',bubbles:true}))"); sleep(.05)
        e1 = cdp.js("[(t=>!!t&&!t.hidden)(document.getElementById('cb-tip')), !!document.querySelector('.rw-ask:not([inert])')]")
        check(e1 == [False, True], 14, "a first Échap while the bubble of « et 2 autres » shows hides that bubble only; the question stays", e1)
        cdp.js("document.querySelector('.rw-ask').dispatchEvent(new KeyboardEvent('keydown',{key:'Escape',bubbles:true}))"); sleep(.03)
        esc_ = cdp.js("[!!document.querySelector('.rw-ask:not([inert])'), document.activeElement===" + RW + ", " + RW + ".getAttribute('aria-expanded')]")
        sleep(.3)
        check(esc_ == [False, True, None] and cdp.js("!document.querySelector('.rw-ask')") and restores() == [], 14, "Échap = « Annuler »: it leaves (fade, the thread closes up), the focus back on « Revenir », nothing restored", esc_)
        cdp.js(RW + ".click()"); sleep(.3)
        cdp.js("document.querySelector('.rw-ask').__shownAt=-1e6;document.querySelector('.rw-ask .rw-go').click()"); sleep(.05)
        a = cdp.js(ASK)
        check(restores() == ["cp1"] and a and a["wait"], 14, "« Revenir » after 600 ms: `checkpoint.restore` goes; the question waits", [restores(), a])
        send({"type": "turn.undone", "turnId": "t1", "ok": False, "why": "locked", "file": "Checkout.tsx", "message": "x", "detail": "ERROR_SHARING_VIOLATION (32) · src/checkout/Checkout.tsx"}); sleep(.3)
        a = cdp.js(ASK)
        FAIL = "Rien n’est revenu" + N + ": Checkout.tsx est ouvert dans un autre programme ou protégé contre l’écriture. Fermez-le, puis réessayez."
        check(a and a["fail"] == [FAIL, "alert"] and a["btns"][1][:2] == ["Réessayer", "rgb(62, 103, 255)"] and a["btns"][0][1] == "rgba(0, 0, 0, 0)" and a["focus"] == "Réessayer" and not a["wait"], 14,
              "failed: the question stays with a red line (why, what to do), « Réessayer » in the accent with the focus, « Annuler » ghost", a)
        check(cdp.js("!document.querySelector('.cb-conflict')"), 14, "…said in the question only")
        cdp.js("window.__posted.length=0;document.querySelector('.rw-ask .rw-go').click()"); sleep(.05)
        check(restores() == ["cp1"], 14, "« Réessayer » does the same again", restores())
        send({"type": "turn.undone", "turnId": "t1", "ok": True}); send({"type": "turn.undone", "turnId": "t2", "ok": True}); sleep(.4)
        done = cdp.js("(()=>{const l=document.querySelector('.um[data-id=ut1] .rw-done');return {ask:!!document.querySelector('.rw-ask'),line:l?[l.textContent,l.getAttribute('role'),getComputedStyle(l).color]:null,rw:!!" + RW + ",chips:[...document.querySelectorAll('.cb-chip.undone .cb-lb')].map(x=>x.textContent)}})()")
        check(done == {"ask": False, "line": ["5" + N + "fichiers revenus comme avant ce message", "status", "rgba(255, 255, 255, 0.5)"], "rw": False, "chips": ["Revenu en arrière", "Revenu en arrière"]}, 14,
              "done: the question leaves, « 5 fichiers revenus comme avant ce message » (a status), the lost turns say « Revenu en arrière », « Revenir » leaves this message", done)
        # a conflict: no « Réessayer »
        load("6.11-fait")
        thread14()
        cdp.js(RW + ".click()"); sleep(.3)
        cdp.js("document.querySelector('.rw-ask').__shownAt=-1e6;document.querySelector('.rw-ask .rw-go').click()"); sleep(.05)
        send({"type": "turn.undone", "turnId": "t1", "ok": False, "why": "conflict", "conflicts": ["src/checkout/Checkout.tsx"], "message": "x"}); sleep(.3)
        a = cdp.js(ASK)
        check(a and a["fail"] and a["fail"][0] == "Ces fichiers ont changé depuis" + N + ": Checkout.tsx. Rien n’est revenu." and [x[0] for x in a["btns"]] == ["Annuler"] and a["focus"] == "Annuler", 14,
              "the files changed since: no « Réessayer », « Annuler » keeps the focus", a)
        # the second message: one turn after it
        cdp.js("document.querySelector('.rw-ask').dispatchEvent(new KeyboardEvent('keydown',{key:'Escape',bubbles:true}))"); sleep(.3)
        cdp.js("document.querySelector('.um[data-id=ut2] .rewind').click()"); sleep(.3)
        a = cdp.js(ASK)
        check(a and a["body"] == "3" + N + "fichiers reviendront comme avant" + N + ": src/checkout/Checkout.tsx, src/Cart.tsx, src/Form.module.css. Les changements du tour suivant seront perdus, sans retour possible.".replace("src/checkout/", "").replace("src/", ""), 14,
              "one turn after the message: « Les changements du tour suivant… »", a and a["body"])

    # ------------------------------------------------------------ 17. the history says the 200 conversations kept, all sites together
    if wanted(17):
        N = " "; NBH = "‑"
        ROWS = [{"id": "c1", "title": "Formulaire en une colonne", "subtitle": "3 fichiers modifiés", "siteLabel": "boutique", "thisSite": True, "agentIcon": "claude", "updatedAt": "2026-12-17T10:00:00Z", "current": True},
                {"id": "c2", "title": "Bouton de paiement", "subtitle": "1 fichier modifié", "siteLabel": "boutique", "thisSite": True, "agentIcon": "claude", "updatedAt": "2026-12-17T09:58:00Z"}]
        LIM = """(()=>{const l=document.querySelector('.hlimit');if(!l)return null;const cs=getComputedStyle(l),b=l.querySelector('.hl-open'),i=document.querySelector('.history input');
          return {text:l.querySelector('p')?l.querySelector('p').textContent:l.textContent,color:cs.color,pad:cs.padding,font:[cs.fontSize,cs.lineHeight],last:l===l.parentNode.lastElementChild,
            bold:l.querySelector('b')?l.querySelector('b').textContent:null,btn:b?[b.textContent,b.offsetHeight,getComputedStyle(b).backgroundColor,getComputedStyle(b).fontSize,getComputedStyle(b).fontWeight,getComputedStyle(b).borderRadius]:null,
            gap:b?Math.round(b.getBoundingClientRect().top-l.querySelector('p').getBoundingClientRect().bottom):null,desc:i.getAttribute('aria-describedby')}})()"""
        load("6.7b-historique")
        send({"type": "history", "items": ROWS, "total": 120, "max": 200}); sleep(.15)
        l = cdp.js(LIM)
        check(l and l["text"] == "Browser garde vos 200 dernières conversations, tous sites confondus. Au-delà, les plus anciennes sont effacées." and l["last"] and l["color"] == "rgba(255, 255, 255, 0.5)" and l["pad"] == "12px 8px 4px" and l["font"] == ["12px", "16px"] and l["desc"] is None, 17,
              "always: a quiet line at the end of the list (12/16, white 50 %, 12 8 4)", l)
        OLD = {"id": "c9", "title": "Menu de navigation", "siteLabel": "localhost:4173", "updatedAt": "2026-09-12T10:00:00Z", "thisSite": False}
        send({"type": "history", "items": ROWS, "total": 196, "max": 200, "oldest": OLD}); sleep(.15)
        l = cdp.js(LIM)
        NEAR = ("196 conversations sur 200, tous sites confondus. La prochaine effacée sera «" + N + "Menu de navigation" + N + "» (localhost:4173, 12 sept.). Pour la garder, ouvrez" + NBH + "la et envoyez" + NBH + "lui un message" + N + ": elle redevient récente.")
        check(l and l["text"] == NEAR and l["bold"] == "196 conversations sur 200" and l["color"] == "rgb(255, 255, 255)", 17, "from 190: the count (500), the next one deleted with its site and date, how to keep it (non-breaking hyphens)", l)
        check(l and l["btn"] == ["Ouvrir «" + N + "Menu de navigation" + N + "»", 24, "rgb(41, 41, 41)", "13px", "500", "6px"] and l["gap"] == 8 and l["desc"] == "hlimit", 17,
              "…its button « Ouvrir « … » » (24 high, #292929, 13 500), 8 under the text; the line also describes the search field", l)
        cdp.js("window.__posted.length=0;document.querySelector('.hl-open').click()"); sleep(.1)
        check(cdp.js("window.__posted.filter(m=>m.type==='history.openOldest').map(m=>m.id)") == ["c9"], 17, "…of another site: `history.openOldest` (its site in a new tab, the conversation in its chat)")
        load("6.7b-historique")
        LONG = "Une conversation au titre vraiment très long qui ne tient jamais sur une ligne du panneau"
        send({"type": "state", "running": True})
        send({"type": "history", "items": ROWS, "total": 199, "max": 200, "oldest": dict(OLD, title=LONG, thisSite=True, id="c2")}); sleep(.15)
        fit = cdp.js("(()=>{const b=document.querySelector('.hl-open'),t=b.querySelector('.hl-t'),l=document.querySelector('.hlimit');return [b.getBoundingClientRect().right<=l.getBoundingClientRect().right+0.5,t.scrollWidth>t.clientWidth,getComputedStyle(t).textOverflow,b.offsetHeight]})()")
        tip = cdp.js("(()=>{const b=document.querySelector('.hl-open');b.dispatchEvent(new PointerEvent('pointerenter',{pointerType:'mouse'}));return new Promise(r=>setTimeout(()=>{const t=document.getElementById('cb-tip');r(t&&!t.hidden?t.textContent:'')},750))})()")
        check(fit == [True, True, "ellipsis", 24] and tip == LONG, 17, "a long title: the button stays in the panel, the title cut by « … » on one line, whole in the tooltip", [fit, tip])
        cdp.js("window.__posted.length=0;document.querySelector('.hl-open').click()"); sleep(.3)
        check(cdp.js("!!document.querySelector('.ask:not(.ask-out)')") and cdp.js("window.__posted.filter(m=>m.type==='history.select').length") == 0, 17, "…of this site while the agent works: it asks first, as a row (point 12)")
        cdp.js("document.querySelector('.ask .btn.neutral').click()"); sleep(.1)
        check(cdp.js("window.__posted.filter(m=>m.type==='history.select').map(m=>m.id)") == ["c2"], 17, "…« Arrêter et ouvrir » opens it")
        load("6.7b-historique")
        send({"type": "history", "items": ROWS, "total": 196, "max": 200, "oldest": OLD}); sleep(.1)
        cdp.js("(()=>{const i=document.querySelector('.history input');i.value='Bouton';i.dispatchEvent(new Event('input'))})()"); sleep(.1)
        check(cdp.js("!document.querySelector('.hlimit') && !document.querySelector('.history input').hasAttribute('aria-describedby')"), 17, "hidden during a search")
        send({"type": "history", "items": [], "total": 0, "max": 200}); sleep(.1)
        cdp.js("(()=>{const i=document.querySelector('.history input');i.value='';i.dispatchEvent(new Event('input'))})()"); sleep(.1)
        check(cdp.js("!document.querySelector('.hlimit')"), 17, "hidden when the history is empty")

    # ------------------------------------------------------------ ann. (Designer 17 Dec 2026) a finished-annotation row whose element is not on the page shown
    if wanted("ann"):
        N = " "
        A1, A2, A3 = "ann_p4ya2kq7wm3zt6hc5nr2vd4bx", "ann_t2m6ra4qx7wz3kc5ne2hu6dy4f", "ann_l7c3yb5pe2qx4mt6ra2vn5wz3k"
        GONE = "Cet élément n’est plus sur la page."
        PAGE = "localhost:5173/boutique/commande/etape-2-livraison-et-paiement-securise"
        ROW = """(i=>{const r=document.querySelectorAll('.cb-list .cb-ann')[i];if(!r)return null;const c=getComputedStyle(r);return {off:r.classList.contains('cb-annoff'),dis:r.getAttribute('aria-disabled'),label:r.getAttribute('aria-label'),cursor:c.cursor,bg:c.backgroundColor}})"""
        TIP = "(()=>{const t=document.getElementById('cb-tip');return t&&!t.hidden?t.textContent:''})()"
        def mouse(sel_i):
            r = cdp.js("(()=>{const r=document.querySelectorAll('.cb-list .cb-ann')[" + str(sel_i) + "].getBoundingClientRect();return [r.left+r.width/2,r.top+r.height/2]})()")
            cdp.call("Input.dispatchMouseEvent", type="mouseMoved", x=r[0], y=r[1])
        load("cb-cas-15", h=700)
        cdp.js("window.__posted.length=0;document.querySelector('.cb-chip[data-cb=ann]').click()"); sleep(.4)
        asked = cdp.js("window.__posted.filter(m=>m.type==='annotation.where').map(m=>m.ids)")
        check(asked == [[A1, A2, A3]], "ann", "the list opens: the panel asks where each element is (`annotation.where`)", asked)
        send({"type": "annotation.where", "items": [{"id": A1, "at": "gone"}, {"id": A2, "at": "other", "page": PAGE}, {"id": A3, "at": "here"}]}); sleep(.1)
        r1, r2, r3 = (cdp.js(ROW + "(" + str(i) + ")") for i in range(3))
        check(r1 and r1["off"] and r1["dis"] == "true" and r1["cursor"] == "default" and r1["label"] == "Aligne le bouton à droite, " + GONE, "ann",
              "gone from the page: not clickable (normal cursor, aria-disabled), its name followed by « Cet élément n’est plus sur la page. »", r1)
        check(r2 and r2["off"] and r2["label"] == "Titre sur une seule ligne, Cet élément est sur une autre page" + N + ": " + PAGE, "ann", "on another page: its name followed by the page, whole", r2)
        check(r3 and not r3["off"] and r3["dis"] is None, "ann", "on the page: clickable as before", r3)
        cdp.js("window.__posted.length=0;document.querySelectorAll('.cb-list .cb-ann')[0].click()"); sleep(.1)
        check(cdp.js("window.__posted.filter(m=>m.type==='annotation.show').length") == 0, "ann", "…a click on it shows nothing (no `annotation.show`)")
        mouse(0); sleep(.8)
        t1 = cdp.js(TIP); bg = cdp.js(ROW + "(0)")["bg"]
        check(t1 == GONE and bg == "rgba(0, 0, 0, 0)", "ann", "…on hover: no fill, its C5 bubble « Cet élément n’est plus sur la page. »", [t1, bg])
        mouse(1); sleep(.8)
        t2 = cdp.js(TIP); fits = cdp.js("(()=>{const t=document.getElementById('cb-tip'),a=document.getElementById('app').getBoundingClientRect(),r=t.getBoundingClientRect();return r.left>=a.left+7.5&&r.right<=a.right-7.5&&r.height<=40})()")
        check(t2.startswith("Cet élément est sur une autre page" + N + ": localho") and "…" in t2 and t2.endswith("securise") and fits, "ann",
              "another page: « Cet élément est sur une autre page : {site/path} », the page cut in the middle with « … » to stay on one line in the panel", [t2, fits])
        cdp.call("Input.dispatchMouseEvent", type="mouseMoved", x=5, y=5); sleep(.1)
        # the element left between the check and the click: the host answers for that row; it switches and says why at once
        cdp.js("window.__posted.length=0;document.querySelectorAll('.cb-list .cb-ann')[2].click()"); sleep(.1)
        shown = cdp.js("window.__posted.filter(m=>m.type==='annotation.show').map(m=>m.id)")
        send({"type": "annotation.where", "items": [{"id": A3, "at": "gone"}]}); sleep(.1)
        r3 = cdp.js(ROW + "(2)"); t3 = cdp.js(TIP)
        check(shown == [A3] and r3["off"] and r3["label"].endswith(", " + GONE) and t3 == GONE, "ann", "the element left meanwhile: the click asks, the row switches and its bubble says why", [shown, r3, t3])
        # the page changed (navigation, reload): the host answers again — the element is back
        send({"type": "annotation.where", "items": [{"id": A1, "at": "here"}, {"id": A2, "at": "here"}, {"id": A3, "at": "here"}]}); sleep(.1)
        r1, r3 = cdp.js(ROW + "(0)"), cdp.js(ROW + "(2)")
        check(not r1["off"] and r1["dis"] is None and r1["label"] is None and not r3["off"] and r3["label"] and not r3["label"].endswith(GONE), "ann",
              "the element back on the page: the rows are clickable again, their names as before", [r1, r3])
        cdp.js("window.__posted.length=0;document.querySelectorAll('.cb-list .cb-ann')[0].click()"); sleep(.1)
        check(cdp.js("window.__posted.filter(m=>m.type==='annotation.show').map(m=>m.id)") == [A1], "ann", "…and a click shows it again")
        send({"type": "annotation.where", "items": [{"id": A1, "at": "elsewhere"}, {"id": 7}, "x"]}); sleep(.05)
        check(not cdp.js(ROW + "(0)")["off"], "ann", "an answer the panel cannot read changes nothing")
        # the review of 18 Dec: the list closed, the host is told (it stops asking the store and the page at each page load)
        cdp.js("window.__posted.length=0;document.querySelector('.cb-chip[data-cb=ann]').click()"); sleep(.4)
        closed = cdp.js("window.__posted.filter(m=>m.type==='annotation.where').map(m=>m.ids)")
        check(closed == [[]] and not cdp.js("!!document.querySelector('.cb-list .cb-ann')"), "ann", "the list closed: `annotation.where` with no ids (the host forgets them)", closed)

    # ------------------------------------------------------------ mode. the owner, 17 Dec 2026: « Accept edits » and « Auto » in French when Browser is
    if wanted("mode"):
        ROWS_JS = "[...document.querySelectorAll('.menu.modes .mi')].map(b=>b.innerText.split('\\n').map(s=>s.trim()).filter(Boolean))"
        # the review of 18 Dec: the whole menu in the browser's language — the catalog's words, as the host sends them (PanelStrings)
        def rows_of(lang):
            k = 0 if lang == "fr" else 1
            return [[_cat[f"chat_mode_{m}"][k], _cat[f"chat_mode_{m}_desc"][k].replace("{0}", "Claude")] for m in ("edits", "auto", "ask", "plan")]
        FR, EN = rows_of("fr"), rows_of("en")
        words = lambda rows: {w.lower() for r in rows for t in r for w in re.findall(r"[^\W\d_]+", t)}
        only_fr, only_en = words(FR) - words(EN), words(EN) - words(FR)   # « plan », « Claude »: both languages
        chosen = {}
        for lang in ("fr", "en"):
            load("6.7a-vide")
            if lang == "en":
                send({"type": "hello", "locale": "en", "platform": "windows", "strings": {a: _cat[a][1] for a, _ in QC_IDS if a in _cat}})
            cdp.js("document.querySelector('.tb.mode').click()"); sleep(.3)
            rows = cdp.js(ROWS_JS)
            seen = words(rows or [])
            if lang == "fr":
                check(rows == FR, "mode", "French: « Modifier seul », « Automatique », « Demander », « Planifier » and their descriptions, the catalog's words", rows)
                check(rows and not (seen & only_en), "mode", "French menu: no English word", sorted(seen & only_en))
            else:
                check(rows == EN, "mode", "English: « Accept edits », « Auto », « Ask », « Plan » and their descriptions, the catalog's words", rows)
                check(rows and not (seen & only_fr) and not re.search(r"[àâçéèêëîïôûùüœ«»]", json.dumps(rows, ensure_ascii=False)), "mode", "English menu: no French word, no French letter", sorted(seen & only_fr))
            cdp.js("window.__posted.length=0;[...document.querySelectorAll('.menu.modes .mi')][0].click()"); sleep(.2)
            chosen[lang] = cdp.js("window.__posted.filter(m=>m.type==='setMode').map(m=>m.id)")
        check(chosen["fr"] == chosen["en"] == ["acceptEdits"], "mode", "the mode sent is the same in both languages (its id, never the label)", chosen)
        FIT = """(()=>{const b=document.querySelector('.tb.mode'),l=b.querySelector('.lbl'),f=b.closest('.foot'),F=f.getBoundingClientRect(),kids=[...f.children].filter(x=>!x.hidden&&x.offsetWidth);
          const R=kids.map(x=>x.getBoundingClientRect());let overlap=false;for(let i=1;i<R.length;i++)if(R[i].left<R[i-1].right-.5)overlap=true;
          const n=document.querySelector('.model .mn'),lg=document.querySelector('.model .m svg');
          return {label:l?l.textContent:null,cut:l?l.scrollWidth>l.clientWidth+.5:null,inside:R.every(r=>r.left>=F.left-.5&&r.right<=F.right+.5),overlap,aria:b.getAttribute('aria-label'),
                  name:{shown:!!(n&&n.offsetWidth),w:n?n.clientWidth:0,cut:n?n.scrollWidth>n.clientWidth+.5:false},logo:!!(lg&&lg.getBoundingClientRect().width),
                  modelAria:(document.querySelector('.model .m')||{getAttribute:()=>''}).getAttribute('aria-label')}})()"""
        for w in (320, 380):
            for kind, mid, word in (("edits", "acceptEdits", "Modifier seul"), ("auto", "auto", "Automatique")):
                load("6.7a-vide", w=w)
                send({"type": "state", "mode": mid}); sleep(.15)
                f = cdp.js(FIT)
                check(f and f["label"] == word and not f["cut"] and f["inside"] and not f["overlap"] and f["aria"] == "Mode : " + word, "mode",
                      f"panel {w} px: the field button reads « {word} », whole, inside the bar, nothing overlaps", f)
                # the review of 18 Dec: the model's name whole, or cut with a readable start and « … », or gone (the logo alone,
                # the name still in the button's accessible name) — never one cut letter
                nm = (f or {}).get("name") or {}
                check(f and f["logo"] and (not nm.get("shown") or not nm.get("cut") or nm.get("w", 0) >= 28) and "Sonnet" in (f.get("modelAria") or ""), "mode",
                      f"panel {w} px, « {word} »: the model's name whole, « … » after a readable start, or the logo alone — never a cut letter", nm)

    # ------------------------------------------------------------ review. the coordinator's review of 17 Dec (QC 13 / 14)
    # 1. a partial restore undid the turns: no « Réessayer » (it could only fail); 2. the failure may come for another turn
    # of what it took back: shown in the question once; 3. a failed or cancelled « Revenir » leaves no turn marked « Revenu en
    # arrière » for a later « Tout annuler »; 4. the edit's restore with no snapshot left (`edit.failed` restoreGone)
    if wanted("review"):
        N = "\u00a0"
        PARTIAL = "Les autres fichiers sont revenus, sauf Cart.tsx" + N + ": Windows a refusé de le remplacer. Fermez-le s'il est ouvert, puis demandez à l'agent de le remettre comme avant."
        GONE = "Ce point de reprise n’existe plus. Coupez l’interrupteur pour renvoyer sans revenir."
        LOCKED = "Rien n’est revenu" + N + ": Checkout.tsx est ouvert dans un autre programme ou protégé contre l’écriture. Fermez-le, puis réessayez."
        ch = lambda *ps: [{"path": x, "status": "modified", "added": 3, "removed": 1} for x in ps]
        def thread_r():
            send({"type": "thread.reset", "conversationId": "c1", "items": [
                {"type": "message.user", "id": "ut1", "text": "Passe ce formulaire en une colonne sur mobile", "elements": []},
                {"type": "turn.start", "turnId": "t1", "model": "Sonnet 5.5", "effort": "Élevé"},
                {"type": "message.agentChunk", "turnId": "t1", "messageId": "m1", "text": "Les espacements sont écrits en dur."},
                {"type": "turn.end", "turnId": "t1", "stopReason": "end_turn", "durationMs": 38000, "changes": ch("src/styles/tokens.css", "src/Form.module.css"), "checkpointId": "cp1", "undoable": True},
                {"type": "message.user", "id": "ut2", "text": "Et aligne le bouton Payer à droite", "elements": []},
                {"type": "turn.start", "turnId": "t2", "model": "Sonnet 5.5", "effort": "Élevé"},
                {"type": "message.agentChunk", "turnId": "t2", "messageId": "m2", "text": "C'est fait."},
                {"type": "turn.end", "turnId": "t2", "stopReason": "end_turn", "durationMs": 12000, "changes": ch("src/checkout/Checkout.tsx", "src/Cart.tsx"), "checkpointId": "cp2", "undoable": True}]}); sleep(.3)
            cdp.js("window.__said=[];new MutationObserver(()=>{for(const n of document.querySelectorAll('.sr-only'))if(n.textContent)window.__said.push(n.textContent)}).observe(document.body,{subtree:true,childList:true,characterData:true})")
        RW = "document.querySelector('.um[data-id=ut1] .rewind')"
        QA = """(()=>{const a=document.querySelector('.rw-ask:not([inert])');if(!a)return null;const f=a.querySelector('.ed-fail');
          return {wait:a.classList.contains('wait'),fail:f?f.textContent.replace(f.querySelector('.sr-only')?f.querySelector('.sr-only').textContent:'',''):null,
            btns:[...a.querySelectorAll('.row .btn')].map(x=>x.textContent),focus:document.activeElement?document.activeElement.textContent:''}})()"""
        restores = lambda: cdp.js("window.__posted.filter(m=>m.type==='checkpoint.restore').map(m=>[m.checkpointId,m.turnId])")
        load("6.11-fait"); thread_r()
        cdp.js("window.__posted.length=0;" + RW + ".click()"); sleep(.3)
        cdp.js("document.querySelector('.rw-ask').__shownAt=-1e6;document.querySelector('.rw-ask .rw-go').click()"); sleep(.05)
        check(restores() == [["cp1", "t1"]], "review", "« Revenir » sends its turn with the checkpoint (the host answers it even for a checkpoint it no longer maps)", restores())
        # 2. the failure comes for t2 (a turn of what it takes back), not for t1
        send({"type": "turn.undone", "turnId": "t2", "ok": False, "why": "locked", "file": "Checkout.tsx", "message": "x"}); sleep(.3)
        a = cdp.js(QA)
        check(a and not a["wait"] and a["fail"] == LOCKED and a["btns"] == ["Annuler", "Réessayer"], "review", "2. a failure answered for another turn of the « Revenir » reaches its question (it never waits for ever)", a)
        check(cdp.js("!document.querySelector('.cb-conflict')") and not any("Rien n'a été annulé" in x for x in cdp.js("window.__said")), "review", "…shown in the question only, not also on that turn", cdp.js("window.__said"))
        # 1. « Réessayer », then a partial restore: the turns are undone, no « Réessayer » any more
        cdp.js("window.__posted.length=0;document.querySelector('.rw-ask .rw-go').click()"); sleep(.05)
        send({"type": "turn.undone", "turnId": "t2", "ok": False, "why": "partial", "file": "Cart.tsx", "message": PARTIAL}); sleep(.3)
        a = cdp.js(QA)
        check(a and a["fail"] == PARTIAL and a["btns"] == ["Annuler"] and a["focus"] == "Annuler", "review", "1. a partial restore in « Revenir »: its sentence (ask the agent), no « Réessayer », « Annuler » keeps the focus", a)
        # 3. the question cancelled, then « Tout annuler » of t2 answers ok: its own result, never « Revenu en arrière »
        cdp.js("document.querySelectorAll('.sr-only').forEach(n=>{n.textContent=''});window.__said=[];document.querySelector('.rw-ask .rw-cancel').click()"); sleep(.4)
        send({"type": "turn.undone", "turnId": "t2", "ok": True}); sleep(.4)
        r3 = cdp.js("({labels:[...document.querySelectorAll('.cb-chip.undone .cb-lb')].map(x=>x.textContent),said:window.__said,line:!!document.querySelector('.rw-done')})")
        check(r3["labels"] and "Revenu en arrière" not in r3["labels"] and not r3["line"] and any("Modifications annulées" in x for x in r3["said"]), "review",
              "3. « Tout annuler » after a failed « Revenir »: its own result, said (never « Revenu en arrière » in silence)", r3)
        # same after a « Revenir » simply cancelled (Annuler before any answer)
        load("6.11-fait"); thread_r()
        cdp.js(RW + ".click()"); sleep(.3)
        cdp.js("document.querySelector('.rw-ask .rw-cancel').click()"); sleep(.4)
        cdp.js("document.querySelectorAll('.sr-only').forEach(n=>{n.textContent=''});window.__said=[]")
        send({"type": "turn.undone", "turnId": "t2", "ok": True}); sleep(.4)
        r3b = cdp.js("({labels:[...document.querySelectorAll('.cb-chip.undone .cb-lb')].map(x=>x.textContent),said:window.__said})")
        check(r3b["labels"] and "Revenu en arrière" not in r3b["labels"] and any("Modifications annulées" in x for x in r3b["said"]), "review", "…and after a « Revenir » cancelled", r3b)
        # the editor: 1. partial = the switch off, « Renvoyer » (no retry); 4. no snapshot left = the same, with the « gone » sentence
        ED = """(()=>{const e=document.querySelector('.editor');if(!e)return null;const g=e.querySelector('.ed-go'),s=e.querySelector('.ed-sw'),f=e.querySelector('.ed-fail:not([hidden])');
          return {go:g.textContent,sw:s?s.getAttribute('aria-checked'):null,fail:f?f.textContent.replace(f.querySelector('.sr-only')?f.querySelector('.sr-only').textContent:'',''):null,wait:e.classList.contains('wait')}})()"""
        edit_posts = lambda: cdp.js("window.__posted.filter(m=>m.type==='message.edit').map(m=>m.restore)")
        for case, answer, want in (("partial", {"type": "turn.undone", "turnId": "t1", "ok": False, "why": "partial", "file": "Cart.tsx", "message": PARTIAL}, PARTIAL + " Votre message n’est pas parti."),
                                   ("restoreGone", {"type": "edit.failed", "messageId": "ut1", "why": "restoreGone", "message": GONE}, GONE)):
            load("6.11-fait"); thread_r()
            cdp.js("window.__editFiles=['src/styles/tokens.css','src/Form.module.css'];document.querySelector('.um[data-id=ut1] .um-tools .icon-btn').click()"); sleep(.4)
            cdp.js("window.__posted.length=0;document.querySelector('.ed-go').click()"); sleep(.2)
            sent = edit_posts()
            send(answer); sleep(.4)
            e = cdp.js(ED)
            check(sent == [True] and e and not e["wait"] and e["fail"] == want and e["sw"] == "false" and e["go"] == "Renvoyer", "review",
                  ("1. a partial restore in the editor" if case == "partial" else "4. no snapshot left for the edit's restore") + ": its sentence, the switch off, « Renvoyer » (no « Réessayer »)", [sent, e])
            cdp.js("window.__posted.length=0;document.querySelector('.ed-go').click()"); sleep(.2)
            check(edit_posts() == [False], "review", "…« Renvoyer » resends without going back", edit_posts())
        # the review of 18 Dec: « Revenir » and « Modifier » say each cause with its own next step — a damaged copy: never
        # « Réessayer » (the same copy would be read again); another chat on the copies, the agent working, Browser's copies:
        # « Réessayer » (trying again can work)
        for why, key, retry in (("damaged", "damaged", False), ("storeBusy", "store_busy", True), ("busy", "busy", True), ("store", "store", True)):
            load("6.11-fait"); thread_r()
            cdp.js(RW + ".click()"); sleep(.3)
            cdp.js("document.querySelector('.rw-ask').__shownAt=-1e6;document.querySelector('.rw-ask .rw-go').click()"); sleep(.05)
            send({"type": "turn.undone", "turnId": "t1", "ok": False, "why": why, "message": "Rien n'a été annulé" + N + ": x"}); sleep(.3)
            a = cdp.js(QA)
            check(a and not a["wait"] and a["fail"] == _cat.get("chat_rw_fail_" + key, ("(missing from the catalog)",))[0] and a["btns"] == (["Annuler", "Réessayer"] if retry else ["Annuler"]), "review",
                  f"« Revenir » refused ({why}): its own sentence, « Réessayer » only when trying again can work", a)
            load("6.11-fait"); thread_r()
            cdp.js("window.__editFiles=['src/styles/tokens.css','src/Form.module.css'];document.querySelector('.um[data-id=ut1] .um-tools .icon-btn').click()"); sleep(.4)
            cdp.js("document.querySelector('.ed-go').click()"); sleep(.2)
            send({"type": "turn.undone", "turnId": "t1", "ok": False, "why": why, "message": "Rien n'a été annulé" + N + ": x"}); sleep(.4)
            e = cdp.js(ED)
            check(e and not e["wait"] and e["fail"] == _cat.get("chat_edit_fail_" + key, ("(missing from the catalog)",))[0] and ([e["go"], e["sw"]] == (["Réessayer", "true"] if retry else ["Renvoyer", "false"])), "review",
                  f"« Modifier » with its restore refused ({why}): its own sentence, " + ("« Réessayer »" if retry else "the switch off, « Renvoyer »"), e)
        # a site that is not local: its own sentence (the host's), « Réessayer » once the tab shows the local project
        NL = _cat.get("chat_edit_fail_not_local", ("Le chat ne fonctionne que sur vos sites locaux.",))[0]
        load("6.11-fait"); thread_r()
        cdp.js("window.__editFiles=[];document.querySelector('.um[data-id=ut1] .um-tools .icon-btn').click()"); sleep(.4)
        cdp.js("document.querySelector('.ed-go').click()"); sleep(.2)
        send({"type": "edit.failed", "messageId": "ut1", "why": "notLocal", "message": NL}); sleep(.4)
        e = cdp.js(ED)
        check(e and e["fail"] == NL and e["go"] == "Réessayer", "review", "« Modifier » on a site that is not local: its own sentence, « Réessayer »", e)

    # ------------------------------------------------------------ 5 / 9. a failed install says why; « Installer moi-même » says what it copied
    if wanted(5) or wanted(9):
        A, N = "’", " "
        NET = "Pas d" + A + "accès à Internet (ou proxy bloquant). Vérifiez votre réseau, puis réessayez."
        RAW = "Invoke-RestMethod: The remote name could not be resolved: 'claude.ai'"
        def ta_msg(claude):
            base = {"type": "agents.setup", "show": True, "title": "Choisissez votre agent", "body": "Le chat utilise Claude Code ou Codex, installés sur cet ordinateur.",
                    "note": "Claude Code demande un compte Claude payant (Pro, Max, Team ou Enterprise).", "accent": "#0099A0", "hint": "Connectez un agent pour envoyer",
                    "rows": [dict({"id": "claude", "name": "Claude Code"}, **claude), {"id": "codex", "name": "Codex", "icon": "wifi", "ink": "grey", "status": "Pas connecté", "action": {"id": "signIn", "label": "Se connecter", "strong": True}}]}
            return base
        INSTALLING = {"icon": "download", "ink": "accent", "animate": True, "status": "Installation…"}
        FAILED = {"icon": "error", "ink": "danger", "status": "Échec de l'installation", "manual": "Installer moi-même ↗", "action": {"id": "retry", "label": "Réessayer", "strong": False}, "reason": NET, "detail": RAW}
        row_js = """(()=>{const r=document.querySelector('[data-row=%s]');if(!r)return null;const g=(s)=>r.querySelector(s);const cs=(n)=>n?getComputedStyle(n):null;
          const why=g('.tas-why'),acts=g('.tas-acts');return {fail:r.classList.contains('fail'),align:cs(r).alignItems,why:why?why.textContent:'',whyFont:why?[cs(why).fontSize,cs(why).lineHeight,cs(why).color]:null,
          tab:why?why.tabIndex:null,acts:acts?[...acts.children].map(b=>[b.className,b.textContent]):[],gap:acts?cs(acts).columnGap:null,pad:acts?cs(acts).paddingTop:null,
          right:!!r.querySelector(':scope > .tas-btn'),strongBg:g('.tas-acts .tas-btn.strong')?cs(g('.tas-acts .tas-btn.strong')).backgroundColor:null}})()"""
    if wanted(5):
        load("ta-raison")
        c = cdp.js(row_js % "claude"); x = cdp.js(row_js % "codex")
        check(c and c["fail"] and c["align"] in ("flex-start", "flow-start") and c["why"] == NET and c["whyFont"] == ["13px", "17px", "rgb(140, 140, 140)"] and not c["right"], 5,
              "a failed install: the reason under the state (the note's 13/17 #8C8C8C), the row aligned at the top, no button on the right", c)
        check(c and c["acts"] == [["tas-btn", "Réessayer"], ["tas-link", "Installer moi-même ↗"]] and c["gap"] == "12px" and c["pad"] == "6px", 5,
              "…then its actions on their own line (padding-top 6): « Réessayer » (neutral), the link 12 apart", c)
        check(x and x["fail"] and x["why"].startswith("Connexion au compte non terminée en 15 minutes") and x["acts"] == [["tas-btn", "Réessayer"]] and x["tab"] == -1, 5,
              "a failed sign-in: its reason and « Réessayer » alone; no raw cause, so not a stop of the keyboard", x)
        cdp.js("document.querySelector('[data-row=claude] .tas-why').dispatchEvent(new PointerEvent('pointerenter',{pointerType:'mouse'}))"); sleep(.3)
        early = cdp.js("(()=>{const t=document.getElementById('cb-tip');return !t||t.hidden})()"); sleep(.45)
        tip = cdp.js("(()=>{const t=document.getElementById('cb-tip');return t&&!t.hidden?t.textContent:''})()")
        check(early and tip == RAW and c["tab"] == 0, 5, "hover on the reason: after 600 ms the C5 tooltip shows the raw cause (none before); the reason is a stop of the keyboard", [early, tip, c["tab"]])
        cdp.js("document.querySelector('[data-row=claude] .tas-why').dispatchEvent(new PointerEvent('pointerleave',{pointerType:'mouse'}))")
        desc = cdp.js("(()=>{const w=document.querySelector('[data-row=claude] .tas-why');const d=document.getElementById(w.getAttribute('aria-describedby')||'-');return d?d.textContent:''})()")
        check(desc == RAW, 5, "…and describes the reason for a screen reader (aria-describedby)", desc)
        cdp.js("document.querySelector('[data-row=claude] .tas-acts .tas-btn').click();document.querySelector('[data-row=claude] .tas-link').click()")
        got = cdp.js("window.__posted.filter(m=>m.type.startsWith('agents.setup.')).map(m=>m.type+':'+m.agentId+':'+(m.action||''))")
        check(got == ["agents.setup.act:claude:retry", "agents.setup.manual:claude:"], 5, "« Réessayer » and « Installer moi-même ↗ » ask the host what they asked before", got)
        load("ta-raison-regle")
        p = cdp.js(row_js % "claude")
        check(p and p["acts"] == [["tas-btn strong", "Installer moi-même ↗"], ["tas-btn", "Réessayer"]] and p["gap"] == "8px" and p["strongBg"] == "rgb(0, 153, 160)", 5,
              "PowerShell blocked by a rule: « Installer moi-même ↗ » first as the strong button (the profile's accent), « Réessayer » neutral 8 apart", p)
        # the block enters when the row fails, leaves when « Réessayer » starts again (150 ms, height and opacity)
        load("ta-installation")
        send(ta_msg(FAILED)); sleep(.02)
        a_in = cdp.js("(()=>{const f=document.querySelector('[data-row=claude] .tas-fail');return f?f.getAnimations().map(a=>[a.effect.getTiming().duration,a.effect.getTiming().easing,Object.keys(a.effect.getKeyframes()[0]).filter(k=>['height','opacity'].includes(k)).sort().join()]):null})()")
        check(a_in == [[150, "cubic-bezier(0.23, 1, 0.32, 1)", "height,opacity"]], 5, "Installation… → Échec: the reason and the actions grow in (height and opacity, 150 ms, (0.23, 1, 0.32, 1))", a_in)
        sleep(.3)
        send(ta_msg(INSTALLING)); sleep(.02)
        a_out = cdp.js("(()=>{const f=document.querySelector('[data-row=claude] .tas-fail.gone');return f?[f.inert,f.getAnimations().length]:null})()")
        sleep(.3)
        check(a_out and a_out[0] and a_out[1] == 1 and cdp.js("!document.querySelector('[data-row=claude] .tas-fail')"), 5, "« Réessayer » → Installation…: they shrink out the same way, then go", a_out)
        load("ta-installation", reduced=True)
        send(ta_msg(FAILED)); sleep(.02)
        check(cdp.js("document.querySelector('[data-row=claude] .tas-fail').getAnimations().length") == 0, 5, "reduced motion: at once")
    if wanted(9):
        cp_js = """(()=>{const l=document.querySelector('[data-row=claude] .tas-copy');if(!l)return null;const i=l.querySelector('.tas-cp-i'),cs=getComputedStyle(l);
          return {text:l.textContent,ok:l.dataset.ok,color:getComputedStyle(i).color,icon:[getComputedStyle(i).width,getComputedStyle(i).marginTop],font:[cs.fontSize,cs.lineHeight,cs.color,cs.paddingTop,cs.columnGap],
                  h:Math.round(l.getBoundingClientRect().height),after:l.previousElementSibling&&l.previousElementSibling.className}})()"""
        load("ta-copie")
        g = cdp.js(cp_js)
        check(g and g["text"] == "Commande copiée" + N + ": collez-la dans PowerShell." and g["color"] == "rgb(47, 209, 217)" and g["icon"] == ["14px", "1.5px"]
              and g["font"] == ["13px", "17px", "rgb(140, 140, 140)", "6px", "4px"] and g["after"] == "tas-acts", 9,
              "copied: under the actions, ✓ #2FD1D9 14 px and « Commande copiée : collez-la dans PowerShell. » (13/17 #8C8C8C, padding-top 6, gap 4)", g)
        check(g and g["h"] == 23, 9, "…one line: 6 + 17 = 23 px in a 380 px panel", g)
        load("ta-copie-refusee")
        g = cdp.js(cp_js)
        check(g and g["text"].startswith("Copie impossible. Copiez la commande depuis la page officielle avec Ctrl+C.") and g["color"] == "rgb(255, 123, 110)" and g["h"] == 40, 9,
              "refused: ✕ #FF7B6E and « Copie impossible. Copiez la commande depuis la page officielle avec Ctrl+C. », two lines (6 + 34 = 40 px)", g)
        cdp.js("document.querySelector('[data-row=claude] .tas-cp-t').dispatchEvent(new PointerEvent('pointerenter',{pointerType:'mouse'}))"); sleep(.75)
        tip = cdp.js("(()=>{const t=document.getElementById('cb-tip');return t&&!t.hidden?t.textContent:''})()")
        check(tip == "Clipboard refused: Access is denied. (5)", 9, "hover on the refused line: Windows' raw words in the C5 tooltip", tip)
        load("ta-raison")
        send(ta_msg(dict(FAILED, copy={"ok": True, "text": "Commande copiée" + N + ": collez-la dans PowerShell."}))); sleep(.02)
        a = cdp.js("(()=>{const l=document.querySelector('[data-row=claude] .tas-copy');return l?l.getAnimations().map(x=>x.effect.getTiming().duration):null})()")
        check(a == [150], 9, "the line comes with its height (150 ms), the rest of the row stays", a)
        sleep(.3)
        send(ta_msg(dict(FAILED, copy={"ok": False, "text": "Copie impossible. Copiez la commande depuis la page officielle avec Ctrl+C."}))); sleep(.02)
        a = cdp.js("(()=>{const l=document.querySelector('[data-row=claude] .tas-copy');return l?[l.dataset.ok,l.getAnimations().map(x=>[x.effect.getTiming().duration,Object.keys(x.effect.getKeyframes()[0]).includes('opacity')])]:null})()")
        check(a == ["false", [[150, True]]], 9, "a new click: the line changes in place, its words fading in (150 ms), no new opening", a)

    check(_cat["agents_action_retry"][1] == _cat["chat_action_retry"][1] == "Try again", 11, "English: one word for « Réessayer » in the chat and Réglages › Agents (« Try again »)", [_cat["agents_action_retry"], _cat["chat_action_retry"]])
    check(not any(re.search(r"\bin in\b", en) for _, en in _cat.values()), 11, "English: no « signing in in »", [k for k, v in _cat.items() if re.search(r"\bin in\b", v[1])])   # a word, not « again in a moment »

finally:
    try: srv.shutdown()
    except Exception: pass
    if br: br.close()

print("\n     by point:", json.dumps({k: f"{sum(v)}/{len(v)}" for k, v in table.items()}, ensure_ascii=False))
print(f"\n{count[0] - len(failures)} / {count[0]} checks")
sys.exit(1 if failures else 0)
