"""Chat compact B — the quality check's small corrections (Val's go, 15 Dec 2026), headless, no window.

  python -I tests/chat-panel/compact_b_lecture.py [--assets <folder with chat-panel/>] [--ref <commit> | --ref none] [--edge <msedge.exe>]

1 · A name cut in the middle (the thread, and each list: modified, read, failed, pages, tools) is read WHOLE by a screen reader
    — the accessibility tree of the real Chromium (DevTools « Accessibility ») gives the row's full words once, never the cut
    text, never both; after a recut (narrower panel, wider again) and after the row changes state. Commands and searches are
    cut by CSS (their whole text is in the page): checked too. Nothing visible changes: the same text boxes with and without
    the screen-reader layer (removing it repaints, so its antialiasing may differ by a few pixels: pixels are not compared
    there), and the same pixels and text boxes as the panel files of `--ref` (default 7788d320, the jumps head before this
    change; `--ref none` after a deliberate change of compact B's look) for 16 states of compact B.
3 · The four French texts now in the catalog (src/i18n-catalog.inc, sent by PanelStrings() in src/chat-host.h):
    « Réfléchit… », « A réfléchi 6 s » (the duration too), « ligne 42 », the undo conflict (whole sentences, one / several
    files) — in English with an English `hello.strings` built from the catalog, French unchanged.
4 · English « Couldn't search for “margin” » (chat_cb_failed_search).

The panel (assets/chat-panel) in the WebView2 runtime's Chromium (EdgeCore), headless, over DevTools, throw-away profile in a
kill-on-close job object; the fake host (dev-host.js). `--assets` replays the checks on older panel files (with this
dev-host.js). No network, no agent, no browser profile, no registry. Exit code 0 when every check passes.
"""
import base64, json, os, re, shutil, subprocess, sys, tempfile, time, urllib.parse

sys.stdout.reconfigure(encoding="utf-8")
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import _headless as H

args = sys.argv[1:]
opt = lambda n, d=None: args[args.index(n) + 1] if n in args else d
ASSETS = os.path.abspath(opt("--assets", os.path.join(H.ROOT, "assets")))
REF = opt("--ref", "7788d320")
REF = None if REF == "none" else REF
OUT = os.path.abspath(opt("--out", os.path.join(H.ROOT, "build", "chat-qa", "compact-b-lecture")))
os.makedirs(OUT, exist_ok=True)

failures, count = [], [0]
def check(ok, name, detail=""):
    count[0] += 1
    print(("ok   " if ok else "FAIL ") + name + (" — " + json.dumps(detail, ensure_ascii=False)[:1200] if not ok and detail != "" else ""))
    if not ok: failures.append(name)
norm = lambda s: re.sub(r"\s+", " ", s or "").strip()

# ------------------------------------------------------------------ the catalog: what PanelStrings() sends, in both languages
def catalog():
    src = open(os.path.join(H.ROOT, "src", "i18n-catalog.inc"), encoding="utf-8").read()
    host = open(os.path.join(H.ROOT, "src", "chat-host.h"), encoding="utf-8").read()
    body = host[host.index("SJ::Value PanelStrings()"):]
    body = body[:body.index("return o;")]
    ids = re.findall(r'\{"(chat_cb_[a-z_]+)", I::(chat_cb_[a-z_]+)\}', body)
    unq = lambda s: s.replace('\\"', '"').replace("\\\\", "\\")
    cat = {m[1]: (unq(m[2]), unq(m[3])) for m in re.finditer(r'^I18N\((\w+), L"((?:[^"\\]|\\.)*)", L"((?:[^"\\]|\\.)*)"\)', src, re.M)}
    return ids, cat
ids, cat = catalog()
NEW = ["chat_cb_thinking", "chat_cb_thought", "chat_cb_dur_s", "chat_cb_dur_min", "chat_cb_dur_min_s", "chat_cb_line", "chat_cb_conflict_one", "chat_cb_conflict_other"]
check(all(a == b for a, b in ids) and all(a in cat for a, _ in ids), "PanelStrings(): every id it sends is in the catalog, under its own name", [a for a, b in ids if a != b or a not in cat])
check(all(n in [a for a, _ in ids] for n in NEW), "PanelStrings(): the thought, its duration, « ligne », the conflict's two sentences are sent", [n for n in NEW if n not in [a for a, _ in ids]])
check(cat.get("chat_cb_failed_search", ("", ""))[1] == "Couldn't search for “{0}”", "catalog: English « Couldn't search for “{0}” »", cat.get("chat_cb_failed_search"))
EN = {a: cat[a][1] for a, _ in ids if a in cat}

# ------------------------------------------------------------------ the reference panel files (--ref): that commit's chat-panel, this dev-host.js
ref_dir, ref_missing = None, []
if REF:
    ref_dir = tempfile.mkdtemp(prefix="chat-cb-ref-")
    os.makedirs(os.path.join(ref_dir, "chat-panel"))
    for f in os.listdir(os.path.join(ASSETS, "chat-panel")):
        dst = os.path.join(ref_dir, "chat-panel", f)
        if f == "dev-host.js": shutil.copy(os.path.join(ASSETS, "chat-panel", f), dst); continue
        r = subprocess.run(["git", "-C", H.ROOT, "show", f"{REF}:assets/chat-panel/{f}"], capture_output=True)
        if r.returncode == 0: open(dst, "wb").write(r.stdout)
        else: ref_missing.append(f); shutil.copy(os.path.join(ASSETS, "chat-panel", f), dst)
    shutil.copytree(os.path.join(ASSETS, "fonts"), os.path.join(ref_dir, "fonts"))
    check(not {"panel.js", "panel.css"} & set(ref_missing), f"reference: {REF}'s panel.js and panel.css read from git (never silently today's)", ref_missing)

srv, BASE = H.serve(ASSETS)
rsrv, RBASE = H.serve(ref_dir) if ref_dir else (None, None)
br = None
try:
    edge = H.find_edge(opt("--edge"))
    check(bool(edge and os.path.exists(edge)), "runtime: headless Chromium (EdgeCore) found", edge or "none")
    if not edge: raise SystemExit(1)
    br = H.Browser(edge)
    cdp = br.cdp
    for d in ("DOM", "Accessibility"): cdp.call(d + ".enable")
    print("     panel files:", ASSETS)

    def load(scen, w=380, h=698, en=False, reduced=False, base=None, settle=.35):
        cdp.call("Emulation.setDeviceMetricsOverride", width=w, height=h, deviceScaleFactor=1, mobile=False)
        cdp.call("Emulation.setEmulatedMedia", features=[{"name": "prefers-reduced-motion", "value": "reduce" if reduced else "no-preference"}])
        sid = cdp.call("Page.addScriptToEvaluateOnNewDocument", source="window.__hello=" + json.dumps({"locale": "en", "strings": EN}, ensure_ascii=False) + ";")["identifier"] if en else None
        cdp.events.clear()
        cdp.call("Page.navigate", url=f"{base or BASE}/chat-panel/dev.html?scenario={urllib.parse.quote(scen)}")
        ok = cdp.js("new Promise(r=>{const t0=performance.now();const f=()=>{if(window.__scenarioDone)r(true);else if(performance.now()-t0>30000)r(false);else setTimeout(f,20)};f()})")
        if sid: cdp.call("Page.removeScriptToEvaluateOnNewDocument", identifier=sid)
        cdp.js(f"document.fonts.ready.then(()=>new Promise(r=>setTimeout(r,{int(settle * 1000)})))")
        errs = [e for e in cdp.events if e["method"] == "Runtime.exceptionThrown" or (e["method"] == "Log.entryAdded" and e["params"]["entry"]["level"] == "error")]
        if not ok or errs: check(False, f"{scen}: played without error", [e["params"] for e in errs])
        return ok
    def width(w, h=698):   # the panel narrower / wider: its ResizeObservers cut the names again
        cdp.call("Emulation.setDeviceMetricsOverride", width=w, height=h, deviceScaleFactor=1, mobile=False)
        cdp.js("window.dispatchEvent(new Event('resize'))"); time.sleep(.35)
    def chip(key): cdp.js(f"document.querySelector('.cb-chip[data-cb={key}]').click()"); time.sleep(.4)

    # ---- what a screen reader gets for each row: the real accessibility tree (its text, in order; a button: its name)
    EXPECT = r"""(el)=>{const c=el.cloneNode(true);c.querySelectorAll('.cb-sr').forEach(n=>n.remove());
      c.querySelectorAll('.cb-nm').forEach(n=>{n.removeAttribute('aria-hidden');n.textContent=n.dataset.full});
      c.querySelectorAll('[aria-hidden=true]').forEach(n=>n.remove());
      return {expect:c.textContent,fulls:Array.from(el.querySelectorAll('.cb-nm.cb-cut')).map(n=>n.dataset.full),cuts:Array.from(el.querySelectorAll('.cb-nm.cb-cut')).map(n=>n.textContent),
        ends:Array.from(el.querySelectorAll('.cb-cutend')).filter(n=>n.scrollWidth-n.clientWidth>0.5).map(n=>n.textContent),label:el.getAttribute('aria-label')}}"""
    def spoken(selector):
        arr = cdp.call("Runtime.evaluate", expression=f"Array.from(document.querySelectorAll({json.dumps(selector)}))")["result"]["objectId"]
        props = [p for p in cdp.call("Runtime.getProperties", objectId=arr, ownProperties=True)["result"] if p["name"].isdigit()]
        props.sort(key=lambda p: int(p["name"]))
        nodes = cdp.call("Accessibility.getFullAXTree")["nodes"]
        by_id = {n["nodeId"]: n for n in nodes}
        by_dom = {n.get("backendDOMNodeId"): n for n in nodes if n.get("backendDOMNodeId") is not None}
        def text(n):
            if n.get("ignored"): return "".join(text(by_id[c]) for c in n.get("childIds", []) if c in by_id) if not any(r.get("name") in ("ariaHiddenElement", "ariaHiddenSubtree") for r in n.get("ignoredReasons", [])) else ""
            if (n.get("role") or {}).get("value") == "StaticText": return (n.get("name") or {}).get("value", "")
            return "".join(text(by_id[c]) for c in n.get("childIds", []) if c in by_id)
        out = []
        for p in props:
            oid = p["value"]["objectId"]
            bid = cdp.call("DOM.describeNode", objectId=oid)["node"]["backendNodeId"]
            info = cdp.call("Runtime.callFunctionOn", objectId=oid, functionDeclaration=EXPECT, arguments=[{"objectId": oid}], returnByValue=True)["result"]["value"]
            n = by_dom.get(bid)
            info.update(role=(n.get("role") or {}).get("value") if n else None, name=(n.get("name") or {}).get("value", "") if n else "", said=text(n) if n else "")
            out.append(info)
        return out
    def heard(r):   # what is announced for this row: a button its name, anything else its text
        return r["name"] if r["role"] in ("button", "link") else r["said"]
    def whole(rows, what, need=1, ends=False):
        """Every row with a name cut in the middle (or a text cut by CSS, ends=True) is heard whole: its words with the full
        name, once, never the cut text."""
        cut = [r for r in rows if r["fulls"] or (ends and r["ends"])]
        bad = []
        for r in cut:
            said = norm(heard(r))
            if r["role"] in ("button", "link") and r["label"]:   # named by its own label (the modified files: the path)
                ok = all(f in said for f in r["fulls"])
            else:
                ok = said == norm(r["expect"]) and all(said.count(f) == 1 for f in r["fulls"])
            ok = ok and not any(c in said for c in r["cuts"])
            if not ok: bad.append({"heard": said, "expected": norm(r["expect"]), "cut": r["cuts"], "role": r["role"]})
        check(len(cut) >= need and not bad, what, {"rows cut": len(cut), "wrong": bad})

    # ================================================================== 1 · the thread
    THREAD = ".cb-thread > .cb-row:not(.cb-ghost):not([hidden])"
    load("cb-cas-7-fil", h=500)
    whole(spoken(THREAD), "thread: a name cut in the middle is heard whole (« A modifié CheckoutShipping…css  +14 −11 »), once, never the cut text")
    width(300, 500)
    whole(spoken(THREAD), "thread, after a recut (panel 300 px): still heard whole, once (« Modifie AddressAutocomplete…tsx… » too)", need=2)
    width(380, 500)
    whole(spoken(THREAD), "thread, wider again (380 px, cut again): still heard whole, once")
    width(300, 500)
    cdp.js("devHost.send({type:'toolCallUpdate',id:'e1',status:'completed',diff:{path:'src/address/AddressAutocompleteSuggestions.tsx',added:62,removed:0,lines:[]}})"); time.sleep(.5)
    rs = spoken(THREAD)
    check(any(norm(heard(r)) == "A modifié AddressAutocompleteSuggestions.tsx +62" for r in rs) and any(r["fulls"] == ["AddressAutocompleteSuggestions.tsx"] for r in rs),
          "thread, the row changes state (running → done, its +62 arrives): heard « A modifié AddressAutocompleteSuggestions.tsx +62 »", [norm(heard(r)) for r in rs])
    whole(rs, "thread, after the state change: every cut row heard whole, once", need=2)
    width(380, 500)
    # the bubble still gives the whole words on hover (unchanged)
    check(cdp.js("(()=>{const n=Array.from(document.querySelectorAll('.cb-thread .cb-row')).find(r=>r.querySelector('.cb-cut'));return !!n&&n._full.indexOf(n.querySelector('.cb-cut').dataset.full)>=0})()"), "thread: the hover bubble keeps the whole words")

    # ================================================================== 1 · the lists
    LIST = ".cb-list [role=listitem], .cb-list button.cb-file"
    load("cb-cas-7-liste", h=700)
    whole(spoken(LIST), "modified files: a cut name's row is named by its whole path (never the cut text)", need=1)
    load("cb-noms-longs", h=700)
    whole(spoken(LIST), "read files (380 px, the folders cut by CSS): heard whole, once", need=2, ends=True)
    width(300, 700)   # the panel's narrowest (compact_b.py's « narrower panel »)
    whole(spoken(LIST), "read files, after a recut (300 px, a name cut in the middle): heard whole, its folder after it, once", need=1)
    chip("mcp")
    whole(spoken(LIST), "external tools (300 px): a cut tool name heard whole, its server after it, once", need=1)
    width(380, 700)
    whole(spoken(LIST), "external tools, after a recut (380 px): heard whole, once", need=1, ends=True)
    chip("find")
    whole(spoken(LIST), "searches (cut at the end by CSS): the whole text searched is heard", need=1, ends=True)
    load("cb-cas-13-modif", h=700); width(200, 700)
    whole(spoken(LIST), "modified files with a failed change (200 px): the failed row heard whole with « échec », once", need=2)
    load("cb-cas-12-pages", h=700); width(300, 700)
    whole(spoken(LIST), "web pages (300 px): a path cut in the middle is heard whole (domain + whole path), once", need=1)
    width(260, 700)
    whole(spoken(LIST), "web pages, after a recut (260 px): heard whole, once", need=2)
    load("cb-cas-14", h=700); chip("web"); width(200, 700)
    whole(spoken(LIST), "a web page that failed (200 px): heard whole with « échec », once", need=1)
    load("cb-cas-14", h=700); chip("mcp"); width(200, 700)
    whole(spoken(LIST), "a tool that failed (200 px): heard whole with « échec », once", need=1)
    load("cb-cas-14", h=700); width(200, 700)
    whole(spoken(LIST), "commands (200 px, cut at the end by CSS): the whole command is heard", need=1, ends=True)

    # ================================================================== 1 · nothing visible changes
    # the « Travaille… N s » timer ticks between two pictures: hidden in both (it is the line's last word: nothing moves)
    FREEZE = ("(()=>{document.getAnimations().forEach(a=>{try{a.finish()}catch(e){try{a.pause();a.currentTime=0}catch(f){}}});"   # ended; a spinner at its start
              "document.querySelectorAll('.turn .working .t').forEach(n=>{n.style.visibility='hidden'})})()")   # CSSOM: the page's CSP refuses a <style>
    BOXES = r"""(()=>{const out=[];const tw=document.createTreeWalker(document.getElementById('app')||document.body,NodeFilter.SHOW_TEXT);let n;
      while((n=tw.nextNode())){if(!n.textContent.trim()||(n.parentElement&&n.parentElement.closest('.working .t')))continue;const r=document.createRange();r.selectNodeContents(n);
        const rs=Array.from(r.getClientRects()).map(b=>[Math.round(b.left*100)/100,Math.round(b.top*100)/100,Math.round(b.width*100)/100,Math.round(b.height*100)/100]);
        if(rs.length)out.push([n.textContent,rs])}return out})()"""
    STRIP = "document.querySelectorAll('.cb-sr').forEach(n=>n.remove())"
    def picture():
        cdp.js(FREEZE); time.sleep(.1)
        return cdp.call("Page.captureScreenshot", format="png")["data"], cdp.js(BOXES)
    STATES = [("cb-en-cours", 380, 698, None), ("cb-replie", 380, 698, None), ("cb-deplie", 380, 698, None), ("cb-cas-7-fil", 380, 500, None), ("cb-cas-7-fil", 340, 500, None),
              ("cb-cas-7-liste", 380, 700, None), ("cb-noms-longs", 380, 700, None), ("cb-noms-longs", 300, 700, "mcp"), ("cb-noms-longs", 380, 700, "find"), ("cb-cas-12-pages", 300, 700, None), ("cb-cas-10-pages", 200, 700, "mcp"),
              ("cb-cas-13-modif", 200, 700, None), ("cb-cas-13-lecture", 220, 700, None), ("cb-cas-14", 200, 700, None), ("cb-cas-8-un", 380, 700, None), ("cb-cas-9-conflit", 380, 700, None),
              ("cb-deplie", 380, 700, "view"), ("cb-cas-10-deplacement", 380, 700, "view")]
    same, diff, refsame, refdiff = 0, [], 0, []
    for scen, w, hh, open_key in STATES:
        tag = f"{scen} @{w}"
        load(scen, w=w, h=hh, reduced=True)
        if open_key == "view": cdp.js("document.querySelector('.cb-view').click()"); time.sleep(.8)
        elif open_key: chip(open_key)
        if w != 380: width(w, hh)
        a_png, a_box = picture()
        cdp.js(STRIP); time.sleep(.1)
        b_png, b_box = picture()
        if a_box == b_box: same += 1
        else:
            diff.append({"state": tag, "boxes": [x for x in zip(a_box, b_box) if x[0] != x[1]][:3] or (len(a_box), len(b_box))})
            open(os.path.join(OUT, re.sub(r"\W+", "-", tag) + "-with.png"), "wb").write(base64.b64decode(a_png))
            open(os.path.join(OUT, re.sub(r"\W+", "-", tag) + "-without.png"), "wb").write(base64.b64decode(b_png))
        if REF and open_key != "view":   # the changes view: its « no preview » line has Designer's new text (15 Dec 2026)
            load(scen, w=w, h=hh, reduced=True, base=RBASE)
            if open_key == "view": cdp.js("document.querySelector('.cb-view').click()"); time.sleep(.8)
            elif open_key: chip(open_key)
            if w != 380: width(w, hh)
            r_png, r_box = picture()
            if r_png == a_png and r_box == a_box: refsame += 1
            else:
                refdiff.append({"state": tag, "pixels": r_png == a_png, "boxes": [x for x in zip(r_box, a_box) if x[0] != x[1]][:3] or (len(r_box), len(a_box))})
                open(os.path.join(OUT, re.sub(r"\W+", "-", tag) + "-ref.png"), "wb").write(base64.b64decode(r_png))
                open(os.path.join(OUT, re.sub(r"\W+", "-", tag) + "-now.png"), "wb").write(base64.b64decode(a_png))
    check(not diff, f"nothing moves: the same text boxes with and without the screen-reader layer ({same} states of compact B)", diff)
    if REF: check(not refdiff, f"nothing visible: the same pixels and text boxes as {REF}'s panel files ({refsame} / {len([x for x in STATES if x[3] != 'view'])} states; the changes view's no-preview line changed on purpose)", refdiff)

    # ================================================================== 3 · 4 · the catalog's words, English and French
    rows = lambda: [norm(t) for t in cdp.js(f"Array.from(document.querySelectorAll({json.dumps(THREAD)})).map(n=>n.querySelector('.cb-tx').textContent)")]
    def thoughts(en):
        load("cb-en-cours", en=en)
        cdp.js("devHost.send({type:'thought',turnId:'t1',id:'thq',text:'…'})"); time.sleep(.3)
        a = rows()[-1]
        cdp.js("devHost.send({type:'thought',turnId:'t1',id:'thq',done:true,durationMs:6000})"); time.sleep(.3)
        b = rows()[-1]
        cdp.js("devHost.send({type:'thought',turnId:'t1',id:'thr',done:true,durationMs:72000})"); time.sleep(.3)
        c = rows()[-1]
        cdp.js("devHost.send({type:'thought',turnId:'t1',id:'ths',done:true,durationMs:60000})"); time.sleep(.3)
        return [a, b, c, rows()[-1]]
    t_en, t_fr = thoughts(True), thoughts(False)
    check(t_en == ["Thinking…", "Thought for 6s", "Thought for 1m 12s", "Thought for 1m"], "English: « Thinking… », « Thought for 6s », « Thought for 1m 12s », « Thought for 1m »", t_en)
    check(t_fr == ["Réfléchit…", "A réfléchi 6 s", "A réfléchi 1 min 12 s", "A réfléchi 1 min"], "French unchanged: « Réfléchit… », « A réfléchi 6 s », « A réfléchi 1 min 12 s », « A réfléchi 1 min »", t_fr)
    def place(en):
        load("cb-cas-8-un", h=700, en=en)
        return cdp.js("(document.querySelector('.cb-prev .cb-ph')||{}).textContent")
    p_en, p_fr = place(True), place(False)
    check(p_en == "line 42 · .pay {", "English: the preview's place « line 42 · .pay { »", p_en)
    check(p_fr == "ligne 42 · .pay {", "French unchanged: « ligne 42 · .pay { »", p_fr)
    def conflict(en):
        load("cb-cas-9-conflit", h=700, en=en)
        two = cdp.js("(document.querySelector('.cb-conflict')||{}).textContent")
        cdp.js("devHost.send({type:'turn.undone',turnId:'t1',ok:false,conflicts:['src/components/Field.tsx']})"); time.sleep(.3)
        return [two, cdp.js("(document.querySelector('.cb-conflict')||{}).textContent"), cdp.js("document.querySelectorAll('.cb-conflict').length")]
    c_en, c_fr = conflict(True), conflict(False)
    check(c_en == ["Nothing was undone: Form.module.css, Field.tsx have changed since. No files were overwritten.", "Nothing was undone: Field.tsx has changed since. No file was overwritten.", 1],
          "English: the undo conflict in whole sentences — several files « have changed », one file « has changed »", c_en)
    check(c_fr == ["Rien n'a été annulé : Form.module.css, Field.tsx ont changé depuis. Aucun fichier n'a été écrasé.", "Rien n'a été annulé : Field.tsx a changé depuis. Aucun fichier n'a été écrasé.", 1],
          "French unchanged: « … ont changé depuis » / « … a changé depuis »", c_fr)
    def search(en):
        load("cb-cas-14-direct", h=500, en=en)
        cdp.js("document.querySelector('.cb-earlier')&&document.querySelector('.cb-earlier').click()"); time.sleep(.4)   # the older rows unfolded
        return [r for r in rows() if "(max-width" in r]
    s_en, s_fr = search(True), search(False)
    check(s_en == ["Couldn't search for “(max-width”"], "English: « Couldn't search for “(max-width” »", s_en)
    check(s_fr == ["N'a pas pu chercher « (max-width »"], "French unchanged: « N'a pas pu chercher « (max-width » »", s_fr)

    # ================================================================== the rest of compact B's own words (Val's go, 15 Dec 2026)
    # steps, « Travaille… » and its timer, the turn's duration, announcements, the preview's name, the turn's end, plan, copy:
    # English with the catalogue's hello.strings, French exactly as before (the pixels: the --ref comparison above)
    SAID = ("(()=>{window.__said=[];const l=document.querySelector('.sr-only[role=status]');"
            "new MutationObserver(()=>{const t=l.textContent.trim();if(t)window.__said.push(t)}).observe(l,{childList:true,characterData:true,subtree:true});return 1})()")
    said = lambda: cdp.js("(window.__said||[]).join(' | ')")
    def words(en):
        out = {}
        load("cb-en-cours", en=en)
        out["rows"] = rows()
        out["working"] = norm(cdp.js("document.querySelector('.turn .working').textContent"))
        cdp.js(SAID)
        cdp.js("devHost.send({type:'plan',turnId:'t1',id:'pl',entries:[{content:'A',status:'completed'},{content:'B',status:'in_progress'},{content:'C',status:'pending'}]})"); time.sleep(.3)
        out["plan"] = cdp.js("(()=>{const p=document.querySelector('.plan');return p?[p.getAttribute('aria-label'),[...p.querySelectorAll('.sr-only')].map(n=>n.textContent)]:null})()")
        cdp.js("devHost.send({type:'plan',turnId:'t1',id:'pl',proposed:true,entries:[{content:'A',status:'pending'},{content:'B',status:'pending'}]})"); time.sleep(.6)
        out["planProposed"] = cdp.js("(()=>{const p=document.querySelector('.plan');return p?[p.getAttribute('aria-label'),[...p.querySelectorAll('button')].map(b=>b.textContent)]:null})()")
        cdp.js("devHost.send({type:'toolCall',turnId:'t1',id:'zf',title:'Search grid',kind:'search',status:'in_progress',args:{}})"); time.sleep(.2)
        out["searchRun"] = rows()[-1]
        cdp.js("devHost.send({type:'toolCallUpdate',id:'zf',status:'failed'})"); time.sleep(.2)
        cdp.js("devHost.send({type:'toolCall',turnId:'t1',id:'zx',title:'npm run build -- --mode production --verbose --watch=false',kind:'execute',status:'completed'})"); time.sleep(.3)
        out["runAny"] = rows()[-1]
        cdp.js("devHost.send({type:'turn.end',turnId:'t1',stopReason:'end_turn',durationMs:72000,changes:[{path:'src/a.css',status:'modified',added:1,removed:0},{path:'src/b.css',status:'modified',added:1,removed:0}]})"); time.sleep(.8)
        out["meta"] = cdp.js("document.querySelector('.turn .meta').textContent")
        out["said"] = said()
        cdp.js(SAID)
        cdp.js("devHost.send({type:'toolCall',turnId:'t1',id:'zr',title:'Read config.json',kind:'read',status:'in_progress',locations:[{path:'src/config.json'}]})"); time.sleep(.2)
        cdp.js("devHost.send({type:'toolCallUpdate',id:'zr',status:'failed',reason:'<b>Permission denied</b> while opening the file.'})"); time.sleep(.6)
        cdp.js("devHost.send({type:'toolCall',turnId:'t1',id:'zl',title:'Read big.json',kind:'read',status:'in_progress',locations:[{path:'src/big.json'}]})"); time.sleep(.2)
        cdp.js("devHost.send({type:'toolCallUpdate',id:'zl',status:'failed',reason:'x'.repeat(300)})"); time.sleep(.6)
        out["saidReason"] = said()
        # A · the visible line under a failed step: « Échec · {raison} », else « Échec · raison inconnue »; never on a stopped or
        # refused step; the whole cleaned reason on hover when the line is cut; the step's own words (its name) unchanged
        load("cb-en-cours", en=en)
        cdp.js("devHost.send({type:'toolCall',turnId:'t1',id:'zf',title:'Search grid',kind:'search',status:'in_progress',args:{}})"); time.sleep(.2)
        cdp.js("devHost.send({type:'toolCallUpdate',id:'zf',status:'failed'})"); time.sleep(.2)
        cdp.js("devHost.send({type:'toolCall',turnId:'t1',id:'zr',title:'Read config.json',kind:'read',status:'in_progress',locations:[{path:'src/config.json'}]})"); time.sleep(.2)
        cdp.js("devHost.send({type:'toolCallUpdate',id:'zr',status:'failed',reason:'Permission denied while opening the file.',reasonKind:'access'})"); time.sleep(.2)
        cdp.js("devHost.send({type:'toolCall',turnId:'t1',id:'zl',title:'Read big.json',kind:'read',status:'in_progress',locations:[{path:'src/big.json'}]})"); time.sleep(.2)
        cdp.js("devHost.send({type:'toolCallUpdate',id:'zl',status:'failed',reason:'x'.repeat(300)})"); time.sleep(.2)
        cdp.js("devHost.send({type:'toolCall',turnId:'t1',id:'zw',title:'Read win.ini',kind:'read',status:'in_progress',locations:[{path:'src/win.ini'}]})"); time.sleep(.2)
        cdp.js("devHost.send({type:'toolCallUpdate',id:'zw',status:'failed',reason:'Access is denied.',reasonKind:'accessWindows'})"); time.sleep(.2)
        cdp.js("devHost.send({type:'toolCall',turnId:'t1',id:'zk',title:'npm test',kind:'execute',status:'in_progress',args:{command:'npm test'}})"); time.sleep(.2)
        cdp.js("devHost.send({type:'toolCallUpdate',id:'zk',status:'failed',reasonKind:'exit',reasonCode:1})"); time.sleep(.2)
        cdp.js("document.querySelector('.cb-earlier')&&document.querySelector('.cb-earlier').getAttribute('aria-expanded')!=='true'&&document.querySelector('.cb-earlier').click()"); time.sleep(.3)
        cdp.js("devHost.send({type:'toolCall',turnId:'t1',id:'zs',title:'npm run build',kind:'execute',status:'in_progress',args:{command:'npm run build'}})"); time.sleep(.2)
        cdp.js("devHost.send({type:'toolCallUpdate',id:'zs',status:'failed',stopped:true,reason:'Killed'})"); time.sleep(.2)
        cdp.js("devHost.send({type:'toolCall',turnId:'t1',id:'zq',title:'Edit a.css',kind:'edit',status:'pending',locations:[{path:'src/a.css'}]})"); time.sleep(.2)
        cdp.js("devHost.send({type:'toolCallUpdate',id:'zq',status:'failed',refused:true,reason:'Denied'})"); time.sleep(.5)
        out["why"] = cdp.js("""Array.from(document.querySelectorAll('.cb-thread > .cb-row:not(.cb-ghost)')).filter(r=>r.querySelector('.cb-why')||/cb-(stop|refused)/.test(r.className)).map(r=>{
          const w=r.querySelector('.cb-why');return [r.className.match(/cb-(fail|stop|refused)/)[1],r.querySelector('.cb-tx').textContent,w?w.textContent:null,w?w._cbTip():null]})""")
        load("cb-cas-8-un", h=700, en=en)
        out["preview"] = cdp.js("(document.querySelector('.cb-prev')||{getAttribute:()=>null}).getAttribute('aria-label')")
        load("cb-cas-14-direct", h=700, en=en)   # the lists are made at the turn's end: the reason comes before it
        cdp.js("devHost.send({type:'toolCallUpdate',id:'w0',status:'failed',reason:'Request timed out after 30 s',reasonKind:'timeout'})"); time.sleep(.3)
        cdp.js("devHost.send({type:'toolCallUpdate',id:'x1',status:'completed'});devHost.send({type:'turn.end',turnId:'t1',stopReason:'end_turn',durationMs:9000,changes:[]})"); time.sleep(.8)
        STATES = """[...document.querySelectorAll('.cb-list .cb-failed')].map(r=>{const st=r.querySelector('.cb-fstate'),n=r.querySelector('.cb-fn,.cb-nm');
          return [st.textContent,st.scrollWidth<=st.clientWidth+0.5,r._cbTip?r._cbTip():null,n?n.scrollWidth>n.clientWidth+0.5||!!r.querySelector('.cb-cut'):null,Math.round(st.getBoundingClientRect().right)]})"""
        cdp.js("document.querySelector('.cb-chip[data-cb=web]').click()"); time.sleep(.4)
        out["listTip"] = cdp.js(STATES)
        width(300, 700)
        out["list300"] = cdp.js(STATES)
        cdp.js("document.querySelector('.cb-chip[data-cb=mcp]').click()"); time.sleep(.4)
        out["list300mcp"] = cdp.js(STATES)
        width(380, 700)
        load("cb-replie", h=700, en=en)
        cdp.js(SAID); cdp.js("devHost.send({type:'turn.undone',turnId:'t1',ok:true})"); time.sleep(.6)
        out["undone"] = said()
        load("cb-replie", h=700, en=en)
        cdp.js("devHost.send({type:'turn.undone',turnId:'t1',ok:false,message:" + json.dumps("This restore point no longer exists." if en else "Ce point de reprise n'existe plus.") + "})"); time.sleep(.4)
        out["undoReason"] = cdp.js("(document.querySelector('.cb-conflict')||{}).textContent")
        load("cb-replie", h=700, en=en)
        cdp.js("devHost.send({type:'turn.undone',turnId:'t1',ok:false})"); time.sleep(.4)
        out["undoFallback"] = cdp.js("(document.querySelector('.cb-conflict')||{}).textContent")
        load("cb-cas-6-arrete", h=700, en=en)
        out["stopped"] = cdp.js("(document.querySelector('.turn .note')||{}).textContent")
        load("cb-deplie", h=700, en=en)
        cdp.js("document.querySelector('.cb-view').click()"); time.sleep(.5)
        out["copy"] = cdp.js("[...new Set([...document.querySelectorAll('#changes .card4-hd .btn-s span')].map(n=>n.textContent))]")
        out["view"] = cdp.js(VIEW)
        # a diff with a long run of unchanged lines, cut short by the host: the fold and « … aperçu tronqué »
        ctx = ",".join("{op:' ',text:'l%d'}" % i for i in range(10))
        cdp.js(SAID); cdp.js("devHost.send({type:'changes.diff',turnId:'t1',diffs:[{path:'src/styles/tokens.css',added:1,removed:0,truncated:true,lines:[" + ctx + ",{op:'+',text:'x'}," + ctx + "]}]})"); time.sleep(.5)
        out["fold"] = cdp.js("(()=>{const b=document.querySelector('#changes .unfold');const t=[...document.querySelectorAll('#changes .ul.hunk .tx')].map(n=>n.textContent).filter(x=>x.startsWith('…'));return b?[b.textContent,b.getAttribute('aria-label'),t]:null})()")
        cdp.js("document.querySelector('#changes .unfold').click()"); time.sleep(.6)
        out["foldSaid"] = said()
        # agreement (Chief, 15 Dec 2026): 0 and 1 singular in French, plural from 2; English « 1 line added », « 2 lines added »
        AGREE = ("[...document.querySelectorAll('#changes .chg-sub .num')].map(n=>n.getAttribute('aria-label'))"
                 ".concat([...document.querySelectorAll('#changes .chg-fh .num')].map(n=>n.getAttribute('aria-label')))")
        cdp.js("devHost.send({type:'changes.diff',turnId:'t1',files:[{path:'src/a.css',status:'modified',added:1,removed:1},{path:'src/b.css',status:'modified',added:0,removed:0}],diffs:[]})"); time.sleep(.4)
        out["agree1"] = cdp.js(AGREE)
        cdp.js("devHost.send({type:'changes.diff',turnId:'t1',files:[{path:'src/a.css',status:'modified',added:2,removed:2},{path:'src/b.css',status:'modified',added:0,removed:0}],diffs:[]})"); time.sleep(.4)
        out["agree2"] = cdp.js(AGREE)
        cdp.js("devHost.send({type:'changes.diff',turnId:'t1',files:[{path:'img/logo.png',status:'created',added:0,removed:0},{path:'.env',status:'modified',added:1,removed:0},{path:'src/a.css',status:'modified',added:1,removed:0}],diffs:[]})"); time.sleep(.4)
        out["noPreview"] = cdp.js("[...document.querySelectorAll('#changes .chg-empty')].map(n=>(n.querySelector('[role=status]')||n).textContent)")
        load("cb-replie", h=700, en=en)
        cdp.js("window.__noChangesDiff=true;document.querySelector('.cb-chip.cb-mod').click()"); time.sleep(.4)
        cdp.js("document.querySelector('.cb-view').click()"); time.sleep(.6)
        out["openBtn"] = cdp.js("[...document.querySelectorAll('#changes .chg-open')].length")   # none while loading
        wait0 = cdp.js("[...new Set([...document.querySelectorAll('#changes .chg-empty')].map(n=>(n.querySelector('[role=status]')||n).textContent))]")
        time.sleep(8.2)
        out["loading"] = [wait0, cdp.js("[...new Set([...document.querySelectorAll('#changes .chg-empty')].map(n=>(n.querySelector('[role=status]')||n).textContent))]")]
        load("cb-cas-10-deplacement", h=700, en=en)
        cdp.js("document.querySelector('.cb-view').click()"); time.sleep(.8)
        out["deleted"] = cdp.js("[...document.querySelectorAll('#changes .chg-file')].filter(f=>f.querySelector('.tag')&&/supprim|deleted/.test(f.querySelector('.tag').textContent)).map(f=>{const e=f.querySelector('.chg-empty');return e?[e.textContent,!!e.querySelector('button')]:null})")
        load("cb-deplie", h=700, en=en)
        cdp.js("document.querySelector('.cb-view').click()"); time.sleep(.8)
        cdp.js("window.__posted.length=0;document.querySelector('#changes .chg-open').click()"); time.sleep(.2)
        out["open"] = [cdp.js("(()=>{const b=document.querySelector('#changes .chg-open');return [b.textContent,b.getAttribute('aria-label'),b.className,(b.querySelector('path').getAttribute('d')||'').slice(0,7)]})()"),
                       cdp.js("window.__posted.filter(m=>m.type==='file.open').map(m=>[m.path,m.turnId])")]
        load("cb-cas-7-liste", h=700, en=en)
        cdp.js("document.querySelector('.cb-view').click()"); time.sleep(.8)
        width(300, 700)
        out["paths"] = cdp.js("""[...document.querySelectorAll('#changes .chg-fh .p')].map(p=>{const d=p.querySelector('.pd'),n=p.querySelector('.pn');
          const b=p.closest('button');return [n.dataset.full,n.textContent,n.classList.contains('cb-cut'),d?d.scrollWidth>d.clientWidth+0.5:false,d?Math.round(d.getBoundingClientRect().width*10)/10:0,
            b&&b._cbTip?b._cbTip():'',p.scrollWidth<=p.clientWidth+1]})""")
        width(380, 700)
        load("cb-cas-10-deplacement", h=700, en=en)
        cdp.js("document.querySelector('.cb-view').click()"); time.sleep(.8)
        out["tags"] = cdp.js("[...new Set([...document.querySelectorAll('#changes .tag')].map(n=>n.textContent))]")
        load("cb-replie", h=700, en=en)
        cdp.js(SAID); cdp.js("document.querySelector('.cb-chip.cb-mod').click()"); time.sleep(.4); cdp.js("document.querySelector('.cb-view').click()"); time.sleep(.8)
        out["viewSaid"] = said()
        return out
    VIEW = r"""(()=>{const v=document.getElementById('changes');const q=(s)=>v.querySelector(s);return {
      aria:v.getAttribute('aria-label'),h2:(q('h2')||{}).textContent,sub:(q('.chg-sub')||{}).textContent,
      subAria:[...v.querySelectorAll('.chg-sub .num')].map(n=>n.getAttribute('aria-label')),back:q('.chg-back').getAttribute('aria-label'),
      undo:[...v.querySelectorAll('.chg-hd .btn-s')].map(b=>b.textContent),nav:(q('.chg-nav')||{getAttribute:()=>null}).getAttribute('aria-label'),
      go:[...v.querySelectorAll('.chg-nav .file')].map(b=>b.getAttribute('aria-label'))[0],fh:[...v.querySelectorAll('.chg-fh .num')].map(n=>n.getAttribute('aria-label')).slice(0,2),
      diff:[...v.querySelectorAll('.udiff')].map(n=>n.getAttribute('aria-label'))[0],sr:[...new Set([...v.querySelectorAll('.udiff .sr-only')].map(n=>n.textContent))].sort(),
      empty:[...new Set([...v.querySelectorAll('.chg-empty')].map(n=>(n.querySelector('[role=status]')||n).textContent))],copy:[...v.querySelectorAll('.card4-hd .btn-s')].map(b=>b.getAttribute('aria-label'))[0]}})()"""
    w_en, w_fr = words(True), words(False)
    check(w_en["rows"] == ["8 earlier steps", "Les espacements sont écrits en dur. Je les remplace par les variables du thème.", "Edited tokens.css +6", "Edited Form.module.css +14 −11", "Edited Field.tsx +5 −4", "Editing Checkout.tsx…"]
          and re.match(r"^Working… \d+s$", w_en["working"]) is not None,
          "English: the thread's steps (« Edited … », « Editing …… ») and « Working… Ns »", [w_en["rows"], w_en["working"]])
    check(w_fr["rows"] == ["8 étapes plus tôt", "Les espacements sont écrits en dur. Je les remplace par les variables du thème.", "A modifié tokens.css +6", "A modifié Form.module.css +14 −11", "A modifié Field.tsx +5 −4", "Modifie Checkout.tsx…"]
          and re.match(r"^Travaille… \d+ s$", w_fr["working"]) is not None, "French unchanged: the thread's steps and « Travaille… N s »", [w_fr["rows"], w_fr["working"]])
    check(w_en["searchRun"] == "Searching the project…" and w_en["runAny"] == "Ran a command" and w_fr["searchRun"] == "Cherche dans le projet…" and w_fr["runAny"] == "A lancé une commande",
          "a search with no text and a command with no line: « Searching the project… », « Ran a command » (French unchanged)", [w_en["searchRun"], w_en["runAny"], w_fr["searchRun"], w_fr["runAny"]])
    check(w_en["plan"] == ["Plan · 1 of 3", [" (done)", " (in progress)", ""]] and w_en["planProposed"] == ["Proposed plan · 2 steps", ["Run plan", "Edit"]]
          and w_fr["plan"] == ["Plan · 1 sur 3", [" (fait)", " (en cours)", ""]] and w_fr["planProposed"] == ["Plan proposé · 2 étapes", ["Lancer le plan", "Modifier"]],
          "the plan block: « Plan · 1 of 3 », « (done) », « Proposed plan · 2 steps », « Run plan », « Edit » (French unchanged)", [w_en["plan"], w_en["planProposed"], w_fr["plan"], w_fr["planProposed"]])
    check(w_en["meta"] == "Sonnet 5.5 · Élevé · 1m 12s" and w_fr["meta"] == "Sonnet 5.5 · Élevé · 1 min 12 s", "the turn's duration: « 1m 12s » (French « 1 min 12 s »)", [w_en["meta"], w_fr["meta"]])
    check("Proposed plan, 2 steps." in w_en["said"] and "Step failed: Search grid" in w_en["said"] and "Done. 2 files changed." in w_en["said"]
          and "Plan proposé, 2 étapes." in w_fr["said"] and "Étape en échec : Search grid" in w_fr["said"] and "Terminé. 2 fichiers modifiés." in w_fr["said"],
          "screen-reader announcements: the plan, a failed step, the end of the turn (French unchanged)", [w_en["said"], w_fr["said"]])
    check(w_en["undone"] == "Changes undone." and w_fr["undone"] == "Modifications annulées.", "announcement after « Tout annuler »: « Changes undone. » (French unchanged)", [w_en["undone"], w_fr["undone"]])
    check(w_en["preview"] == "Preview of the change in src/styles/Button.module.css" and w_fr["preview"] == "Aperçu du changement dans src/styles/Button.module.css",
          "the one-file preview's name: « Preview of the change in … » (French unchanged)", [w_en["preview"], w_fr["preview"]])
    check(w_en["stopped"] and w_en["stopped"].startswith("Stopped.") and w_fr["stopped"] and w_fr["stopped"].startswith("Arrêté."), "a stopped turn's note starts « Stopped. » (French « Arrêté. »)", [w_en["stopped"], w_fr["stopped"]])
    check(w_en["copy"] == ["Copy"] and w_fr["copy"] == ["Copier"], "« Copy » (French « Copier »)", [w_en["copy"], w_fr["copy"]])
    # the changes view (« Voir les changements »), Val's go 15 Dec 2026
    VIEW_FR = {"aria": "Changements", "h2": "Changements", "sub": "7 fichiers · +48 −31", "subAria": ["48 lignes ajoutées", "31 lignes retirées"], "back": "Retour au fil",
               "undo": ["Tout annuler"], "nav": "Fichiers modifiés", "go": "Aller à src/styles/tokens.css", "fh": ["6 ajoutées", "0 retirée"],
               "diff": "Différences dans src/pages/Checkout.tsx", "sr": ["ajouté : ", "retiré : "], "empty": ["Aperçu indisponible pour l'instant. Patientez ou affichez le fichier dans son dossier."], "copy": "Copier le diff de src/pages/Checkout.tsx"}
    VIEW_EN = {"aria": "Changes", "h2": "Changes", "sub": "7 files · +48 −31", "subAria": ["48 lines added", "31 lines removed"], "back": "Back to thread",
               "undo": ["Undo all"], "nav": "Files changed", "go": "Go to src/styles/tokens.css", "fh": ["6 added", "0 removed"],
               "diff": "Changes in src/pages/Checkout.tsx", "sr": ["added: ", "removed: "], "empty": ["Preview unavailable for now. Wait, or show the file in its folder."], "copy": "Copy diff for src/pages/Checkout.tsx"}
    check(w_en["view"] == VIEW_EN, "the changes view in English: title, « 7 files », « Back to thread », « Undo all », « Files changed », « Go to … », the +/− names, « Changes in … », « added: », « No preview for this file. », « Copy diff for … »",
          {k: [w_en["view"].get(k), v] for k, v in VIEW_EN.items() if w_en["view"].get(k) != v})
    check(w_fr["view"] == VIEW_FR, "the changes view in French: every text exactly as before", {k: [w_fr["view"].get(k), v] for k, v in VIEW_FR.items() if w_fr["view"].get(k) != v})
    check(w_en["fold"] == ["7 unchanged lines", "Show 7 unchanged lines", ["… preview truncated"]] and "7 lines shown." in w_en["foldSaid"]
          and w_fr["fold"] == ["7 lignes inchangées", "Afficher 7 lignes inchangées", ["… aperçu tronqué"]] and "7 lignes affichées." in w_fr["foldSaid"],
          "the changes view's fold: « 7 unchanged lines », « Show 7 unchanged lines », « 7 lines shown. », « … preview truncated » (French unchanged)", [w_en["fold"], w_en["foldSaid"], w_fr["fold"], w_fr["foldSaid"]])
    check(w_fr["agree1"] == ["1 ligne ajoutée", "1 ligne retirée", "1 ajoutée", "1 retirée", "0 ajoutée", "0 retirée"]
          and w_fr["agree2"] == ["2 lignes ajoutées", "2 lignes retirées", "2 ajoutées", "2 retirées", "0 ajoutée", "0 retirée"]
          and w_en["agree1"] == ["1 line added", "1 line removed", "1 added", "1 removed", "0 added", "0 removed"]
          and w_en["agree2"] == ["2 lines added", "2 lines removed", "2 added", "2 removed", "0 added", "0 removed"],
          "the changes view's counts agree: « 1 ligne ajoutée », « 2 lignes ajoutées », « 0 / 1 ajoutée », « 2 ajoutées » (English « 1 line added », « 2 lines added »)",
          {"fr": [w_fr["agree1"], w_fr["agree2"]], "en": [w_en["agree1"], w_en["agree2"]]})
    # Designer's error texts (Val's rule: an error says why and what to do), 15 Dec 2026
    check("Step failed: Search grid. The agent gave no reason. To run it again, resend your message." in w_en["said"]
          and "Étape en échec : Search grid. L'agent n'a pas donné de raison. Pour relancer, renvoyez votre message." in w_fr["said"],
          "a failed step with no reason: « … The agent gave no reason. To run it again, resend your message. » (French « … L'agent n'a pas donné de raison. Pour relancer, renvoyez votre message. »)", [w_en["said"], w_fr["said"]])
    long_en = [x for x in w_en["saidReason"].split(" | ") if "big.json" in x]
    check("Step failed: Read config.json. permission denied while opening the file. To run it again, resend your message." in w_en["saidReason"]
          and "Étape en échec : Read config.json. permission denied while opening the file. Pour relancer, renvoyez votre message." in w_fr["saidReason"]
          and "<b>" not in w_en["saidReason"] and long_en and len(long_en[0]) < 220 and "…. To run it again, resend your message." in long_en[0],
          "a failed step with a reason the host gives (cleaned host-side; none sent today): inside the sentence, never markup, cut at 120 characters", [w_en["saidReason"], w_fr["saidReason"]])
    check(w_en["undoReason"] == "Couldn't undo the changes: this restore point no longer exists. Check the affected files." and w_fr["undoReason"] == "Impossible d'annuler les changements : ce point de reprise n'existe plus. Vérifiez les fichiers concernés."
          and w_en["undoFallback"] == "Couldn't undo the changes. Check the affected files." and w_fr["undoFallback"] == "Impossible d'annuler les changements. Vérifiez les fichiers concernés.",
          "undo refused: « … : {raison}. Vérifiez les fichiers concernés. », else « … Vérifiez les fichiers concernés. » (English « … Check the affected files. »)", [w_en["undoReason"], w_en["undoFallback"], w_fr["undoReason"], w_fr["undoFallback"]])
    check(w_fr["noPreview"] == ["Pas d'aperçu pour les fichiers PNG. Affichez ce fichier dans son dossier.", "Pas d'aperçu pour les fichiers ENV. Affichez ce fichier dans son dossier.", "Aperçu indisponible pour l'instant. Patientez ou affichez le fichier dans son dossier."]
          and w_en["noPreview"] == ["No preview for PNG files. Show this file in its folder.", "No preview for ENV files. Show this file in its folder.", "Preview unavailable for now. Wait, or show the file in its folder."],
          "no preview: « Pas d'aperçu pour les fichiers PNG. Affichez ce fichier dans son dossier. » for a type with no text to show, else « Aperçu indisponible pour l'instant. Patientez ou affichez le fichier dans son dossier. » (English « No preview for PNG files. … », « Preview not available yet. … »)", [w_fr["noPreview"], w_en["noPreview"]])
    check(w_fr["loading"] == [["Aperçu en cours de chargement…"], ["Aperçu indisponible pour l'instant. Patientez ou affichez le fichier dans son dossier."]] and w_en["loading"] == [["Loading preview…"], ["Preview unavailable for now. Wait, or show the file in its folder."]],
          "the host's detail awaited: « Aperçu en cours de chargement… », and when it never comes, « Aperçu indisponible pour l'instant. … » after 8 s (never loading forever)", [w_fr["loading"], w_en["loading"]])
    check(w_fr["open"][0] == ["Afficher dans le dossier", "Afficher dans le dossier : src/styles/tokens.css", "btn-s chg-open", "M248.23"] and w_en["open"][0] == ["Show in folder", "Show in folder: src/styles/tokens.css", "btn-s chg-open", "M248.23"]
          and w_fr["open"][1] == [["src/styles/tokens.css", "t1"]] and w_fr["openBtn"] == 0,
          "a file with no preview: « Afficher dans le dossier » with an open folder (the chat's small button) asks the host to show that file of that turn (file.open with its turnId); none while loading",
          [w_fr["open"], w_en["open"], w_fr["openBtn"]])
    check(w_fr["deleted"] and all(x == ["Fichier supprimé", False] for x in w_fr["deleted"]) and w_en["deleted"] and all(x == ["File deleted", False] for x in w_en["deleted"]),
          "a deleted file with no preview: « Fichier supprimé » (« File deleted »), no button", [w_fr["deleted"], w_en["deleted"]])
    long = [x for x in w_fr["paths"] if x[0] == "src/checkout/CheckoutShippingAddressFormValidation.module.css"]
    long = [x for x in w_fr["paths"] if x[0] == "CheckoutShippingAddressFormValidation.module.css"]
    bp = [x for x in w_fr["paths"] if x[0] == "breakpoints.css"]
    check(long and long[0][2] and "…" in long[0][1] and long[0][1].endswith(".module.css") and long[0][4] <= 8 and long[0][5] == "src/checkout/CheckoutShippingAddressFormValidation.module.css"
          and bp and not bp[0][2] and bp[0][1] == "breakpoints.css" and bp[0][3] and bp[0][5] == "src/styles/breakpoints.css" and all(x[6] for x in w_fr["paths"]),
          "changes view, panel 300 px: the folder is cut first (« src/sty… » + « breakpoints.css » whole); a name wider than the row is cut in its middle, its extension kept (cbFit), its folder down to « … »; the whole path on hover; nothing overflows",
          w_fr["paths"])
    def whyOf(rows, k, words):
        return [r for r in rows if r[0] == k and r[1].startswith(words)]
    fr_why, en_why = w_fr["why"], w_en["why"]
    cfg_fr, cfg_en = whyOf(fr_why, "fail", "N'a pas pu lire config.json"), whyOf(en_why, "fail", "Couldn't read config.json")
    big_en = whyOf(en_why, "fail", "Couldn't read big.json")
    srch_fr, srch_en = [r for r in fr_why if r[0] == "fail" and "(échec)" in r[1]], [r for r in en_why if r[0] == "fail" and "(failed)" in r[1]]
    exit_fr, exit_en = whyOf(fr_why, "fail", "Échec de npm test"), whyOf(en_why, "fail", "npm test failed")
    win_fr, win_en = whyOf(fr_why, "fail", "N'a pas pu lire win.ini"), whyOf(en_why, "fail", "Couldn't read win.ini")
    check(cfg_fr and cfg_fr[0][2:] == ["Accès refusé", "Permission denied while opening the file"] and cfg_en and cfg_en[0][2:] == ["Access denied", "Permission denied while opening the file"]
          and win_fr and win_fr[0][2:] == ["Accès refusé par Windows", "Access is denied"] and win_en and win_en[0][2:] == ["Access denied by Windows", "Access is denied"]
          and exit_fr and exit_fr[0][2:] == ["La commande s'est arrêtée (code 1)", ""] and exit_en and exit_en[0][2:] == ["The command stopped (code 1)", ""]
          and srch_fr and srch_fr[0][2:] == ["Raison non transmise", ""] and srch_en and srch_en[0][2:] == ["No reason given", ""],
          "A · Designer: the short reason alone under the step — « Accès refusé par Windows » only in Windows' words, « Accès refusé » for another system (its message on hover), « La commande s'est arrêtée (code 1) » (a kind alone: no hover), « Raison non transmise »; the step's words unchanged",
          {"fr": fr_why, "en": en_why})
    check(big_en and big_en[0][2].startswith("xxx") and big_en[0][3] and big_en[0][3].startswith("xxx") and big_en[0][3].endswith("…") and len(big_en[0][3]) <= 121,
          "A · a message we cannot recognise shows as it is (cleaned), one line cut with « … », the whole cleaned message on hover", big_en)
    check(all(r[2] is None for r in fr_why if r[0] in ("stop", "refused")) and any(r[0] == "stop" for r in fr_why) and any(r[0] == "refused" for r in fr_why),
          "A · a stopped step is not a failure and a refused one keeps its own words: no « Échec · … » line on them", fr_why)
    lf, le = w_fr["listTip"], w_en["listTip"]
    check(lf and lf[0][0] == "délai dépassé" and lf[0][2].endswith("Request timed out after 30 s") and le and le[0][0] == "timed out"
          and w_fr["list300mcp"] and w_fr["list300mcp"][0][0] == "échec" and "chec" not in (w_fr["list300mcp"][0][2] or ""),
          "A · lists: the state column says the short reason (« × délai dépassé »), « × échec » when it is unknown; the hover the whole message (no « Échec · »)", [lf, le, w_fr["list300mcp"]])
    l3 = w_fr["list300"]
    check(l3 and all(x[1] for x in l3 + w_fr["list300mcp"]) and len(set(x[4] for x in l3 + w_fr["list300mcp"])) == 1,
          "A · lists at 300 px: the state is never cut (the address or the name is cut first), the states end on the same line", [l3, w_fr["list300mcp"]])
    check(sorted(w_en["tags"]) == ["deleted", "new"] and sorted(w_fr["tags"]) == ["nouveau", "supprimé"], "the changes view's tags « new » / « deleted » (French « nouveau » / « supprimé »)", [w_en["tags"], w_fr["tags"]])
    check("Changes: 7 files. Press Escape to go back." in w_en["viewSaid"] and "Changements : 7 fichiers. Échap pour revenir au fil." in w_fr["viewSaid"],
          "said when the changes view opens: « Changes: 7 files. Press Escape to go back. » (French unchanged)", [w_en["viewSaid"], w_fr["viewSaid"]])
finally:
    for s in (srv, rsrv):
        try: s and s.shutdown()
        except Exception: pass
    if br: br.close()
    if ref_dir: shutil.rmtree(ref_dir, ignore_errors=True)

print(f"\n{count[0] - len(failures)} / {count[0]} checks")
sys.exit(1 if failures else 0)
