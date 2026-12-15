"""The 22 animation jumps of Fix's audit (15 Dec 2026) that belong to the chat panel — frame by frame, headless, no window.

  python -I tests/chat-panel/sauts_22.py [--assets <folder with chat-panel/>] [--edge <msedge.exe>] [--out <dir>] [--strips <dir>]

The panel (assets/chat-panel) in the WebView2 runtime's Chromium (EdgeCore), headless, driven over DevTools; the fake host
(dev-host.js) plays the real host's timing where it matters: its answer to `bubble.size` one image later and its region
set when it gets the size (`__hostLag` / `__answerLag`), the height it placed, a window that keeps its bottom for a bubble
above its element, `bubble.shown` when it shows the surface (`__revealLag`: its measure of the element). Each situation is
sampled on every image, after the page's own ResizeObservers (what is painted), at 100 % and 150 % where it matters, glued
to the end / scrolled up where it matters, and interrupted halfway where it can be. `--assets` replays the same checks on
older panel files (with this dev-host.js): each jump fails there.

Numbers: « b# » = Part 1 of the list (bubble), « c# » = Part 2 (permission card and first launch).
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
OUT = os.path.abspath(opt("--out", os.path.join(H.ROOT, "build", "chat-qa", "sauts-22")))
STRIPS = opt("--strips")
ONLY = opt("--only")
os.makedirs(OUT, exist_ok=True)

failures, count, table = [], [0], {}
def check(ok, item, name, detail=""):
    count[0] += 1
    table.setdefault(item, []).append(bool(ok))
    print(("ok   " if ok else "FAIL ") + f"[{item}] " + name + (" — " + json.dumps(detail, ensure_ascii=False)[:900] if not ok and detail != "" else ""))
    if not ok: failures.append(f"[{item}] {name}")

# the sampler: one sample per image, taken after the page's own ResizeObservers (created after them: last in the frame)
SAMPLER = r"""
(() => {
  const q = new URLSearchParams(location.search);
  window.__hostLag = +(q.get('lag') || 0); window.__answerLag = +(q.get('alag') || 0); window.__revealLag = +(q.get('reveal') || 0);
  if (q.get('oldhost')) window.__oldHost = true;
  if (q.get('grant')) window.__grant = JSON.parse(q.get('grant'));
  window.__sample = (act, ms, probe) => new Promise((res) => {
    const out = []; const t0 = performance.now(); let on = true, frame = 0;
    const dummy = document.createElement('div'); dummy.style.cssText = 'position:fixed;left:-20px;top:0;width:1px;height:1px;pointer-events:none';
    document.documentElement.appendChild(dummy);
    const ro = new ResizeObserver(() => { if (!on) return; frame++; try { out.push(Object.assign({ f: frame, t: Math.round(performance.now() - t0) }, probe())); } catch (e) { out.push({ f: frame, err: String(e) }); } });
    ro.observe(dummy);
    let tog = false;
    const tick = () => { if (!on) return; tog = !tog; dummy.style.width = tog ? '2px' : '1px'; if (performance.now() - t0 < ms) requestAnimationFrame(tick); else { on = false; ro.disconnect(); dummy.remove(); res(out); } };
    requestAnimationFrame(tick);
    Promise.resolve().then(act).catch((e) => out.push({ err: String(e) }));
  });
  window.__wait = (ms) => new Promise((r) => setTimeout(r, ms));
  window.__frames = (n) => new Promise((r) => { const f = () => (--n > 0 ? requestAnimationFrame(f) : r()); requestAnimationFrame(f); });
})();
"""

srv, BASE = H.serve(ASSETS)
br = None
try:
    edge = H.find_edge(opt("--edge"))
    check(bool(edge and os.path.exists(edge)), "-", "runtime: headless Chromium (EdgeCore) found", edge or "none")
    if not edge: raise SystemExit(1)
    br = H.Browser(edge)
    cdp = br.cdp
    cdp.call("Page.addScriptToEvaluateOnNewDocument", source=SAMPLER)
    print("     panel files:", ASSETS)

    def load(scen, w=1200, h=1400, dpr=1, reduced=False, settle=.4, **q):
        cdp.call("Emulation.setDeviceMetricsOverride", width=w, height=h, deviceScaleFactor=dpr, mobile=False)
        cdp.call("Emulation.setEmulatedMedia", features=[{"name": "prefers-reduced-motion", "value": "reduce" if reduced else "no-preference"}])
        cdp.events.clear()
        qs = "&".join(f"{k}={urllib.parse.quote(str(v))}" for k, v in q.items())
        cdp.call("Page.navigate", url=f"{BASE}/chat-panel/dev.html?scenario={urllib.parse.quote(scen)}" + ("&" + qs if qs else ""))
        ok = cdp.js("new Promise(r=>{const t0=performance.now();const f=()=>{if(window.__scenarioDone)r(true);else if(performance.now()-t0>20000)r(false);else setTimeout(f,20)};f()})")
        cdp.js(f"document.fonts.ready.then(()=>new Promise(r=>setTimeout(r,{int(settle * 1000)})))")
        errs = [e["params"] for e in cdp.events if e["method"] == "Runtime.exceptionThrown"]
        logs = cdp.js("(window.__posted||[]).filter(m=>m.type==='panel.log').map(m=>m.message)")
        if not ok or errs or logs: print("     (scenario", scen, "errors:", json.dumps([errs, logs], ensure_ascii=False)[:400], ")")
        return ok
    def sample(act, ms, probe):
        return cdp.js(f"window.__sample(async()=>{{{act}}}, {ms}, ()=>({probe}))")
    def page_errors():
        return [e["params"]["exceptionDetails"].get("exception", {}).get("description", "")[:200] for e in cdp.events if e["method"] == "Runtime.exceptionThrown"] + \
               cdp.js("(window.__posted||[]).filter(m=>m.type==='panel.log').map(m=>m.message)")
    def want(item): return not ONLY or item in ONLY.split(",")

    # the bubble's own probe: its drawn box in device px (painted: snapped), the last size it asked for, the host's region
    BPROBE = """(()=>{const a=document.getElementById('app'),r=a.getBoundingClientRect(),k=devicePixelRatio,sz=window.__posted.filter(m=>m.type==='bubble.size'),last=sz[sz.length-1]||{};
      const dock=document.querySelector('.dock'),d=dock&&dock.getBoundingClientRect(),log=document.querySelector('.log'),lastIt=log&&log.lastElementChild&&log.lastElementChild.getBoundingClientRect(),sc=document.querySelector('.scroller').getBoundingClientRect();
      const rg=window.__region&&window.__region.dev;
      return {h:Math.round(r.height*100)/100,ask:last.height,top:Math.round(r.top*k),bottom:Math.round(r.bottom*k),rgTop:rg?rg.top:null,rgBottom:rg?rg.bottom:null,
        dockBottom:d?Math.round(d.bottom*100)/100:null,appIn:Math.round((r.bottom-12)*100)/100,lastLine:lastIt?Math.round(Math.min(lastIt.bottom,sc.bottom)*100)/100:null,scBottom:Math.round(sc.bottom*100)/100,
        op:+getComputedStyle(a).opacity,tf:getComputedStyle(a).transform,vis:getComputedStyle(a).visibility,cls:a.className}})()"""

    # ================================================================== b3 · c1 · b4 — one height, one clock
    def lag_frames(label, item, scen, act, ms=700, prep=None, dprs=(1, 1.5), wheres=("end",), fixed_bottom=False, **q):
        bad = []
        for dpr in dprs:
            for where in wheres:
                load(scen, dpr=dpr, lag=1, alag=1, **q)
                if prep: cdp.js(prep); time.sleep(.5)
                if where == "up": cdp.js("(()=>{const s=document.querySelector('.scroller');s.scrollTop=0;s.dispatchEvent(new Event('scroll'))})()"); time.sleep(.2)
                fr = sample(act, ms, BPROBE)
                # the surface drawn at the height asked for (the content never laid out in another height)
                off = [[x["f"], x["h"], x["ask"]] for x in fr if x.get("ask") and abs(x["h"] - x["ask"]) > 1.01]
                # the thread's last line, glued to the end: never up then down again (one move at most per change)
                ll = [x.get("lastLine") for x in fr if x.get("lastLine") is not None]
                bounce = any(ll[i] < ll[i - 1] - 0.5 and any(ll[j] > ll[i] + 0.5 for j in range(i + 1, len(ll))) for i in range(1, len(ll)))
                # the foot of the dock always inside the surface
                cut = [[x["f"], x["dockBottom"], x["appIn"]] for x in fr if x.get("dockBottom") is not None and x["dockBottom"] > x["appIn"] + 0.6 and "b-out" not in x["cls"]]
                # a shrink: the host's region never smaller than the surface the page draws (its corners never cut square)
                shrinkcut = [[x["f"], x["bottom"], x["rgBottom"]] for i, x in enumerate(fr) if x.get("rgBottom") is not None and x["bottom"] > x["rgBottom"] + 1 and i and fr[i - 1].get("ask") and x["ask"] <= fr[i - 1]["ask"] and x["h"] >= fr[i - 1]["h"] - 0.5]
                grow = sum(1 for x in fr if x.get("rgBottom") is not None and x["bottom"] > x["rgBottom"] + 1)
                # a bubble above its element: its bottom edge stays where it is (± a device pixel of the host's rounding)
                bots = [x["bottom"] for x in fr if "b-out" not in x["cls"]]
                moved = fixed_bottom and bots and max(bots) - min(bots) > 1
                if off or bounce or cut or shrinkcut or moved: bad.append({"dpr": dpr, "where": where, "height≠asked": off[:4], "bounce": bounce, "foot cut": cut[:3], "shrink: region cut": shrinkcut[:3], "bottom moved": sorted(set(bots))[:6] if moved else None, "frames": len(fr)})
                print(f"     {label} @{dpr} {where}: {len(fr)} images, region one message behind a growth on {grow} image(s) (host side)")
        check(not bad and not page_errors(), item, f"{label}: the surface is drawn at the height it asks for in the same image as its content (100 % / 150 %); the thread never jumps up then down; the foot never cut", bad or page_errors())

    if want("b3"):
        lag_frames("typing three more lines, then deleting them", "b3", "c-1-saisie",
                   "const c=document.querySelector('.cin');c.focus();for(const w of ['\\n','un','\\n','deux','\\n','trois']){document.execCommand(w==='\\n'?'insertParagraph':'insertText',false,w);await __frames(2)}"
                   "await __wait(120);for(let i=0;i<14;i++){document.execCommand('delete');await __frames(1)}", ms=900)
        lag_frames("sending: the dock changes, the echo comes", "b3", "c-1-saisie",
                   "document.querySelector('.send').click();await __wait(40);devHost.send({type:'message.user',id:'u9',text:document.querySelector('.cin').textContent||'Fais en sorte que le bouton prenne toute la largeur du form',at:new Date().toISOString(),elements:[]});"
                   "devHost.send({type:'state',running:true,conversation:{id:'c1',title:'x',running:true}});devHost.send({type:'turn.start',turnId:'t9',model:'Sonnet 5.5',effort:'Élevé',at:new Date().toISOString()})", ms=700)
    PERM = "devHost.send({type:'permission.request',requestId:'p7',turnId:'t1',title:'Claude veut modifier checkout.css',kind:'edit',diff:{path:'checkout.css',added:6,removed:2,lines:[{op:'-',text:'width: 240px;'},{op:'+',text:'margin-left: auto;'}]},options:[{optionId:'allow',name:'Autoriser',kind:'allow_once'},{optionId:'reject',name:'Refuser',kind:'reject_once'}]})"
    if want("c1"):
        lag_frames("a request arrives in the bubble (its card)", "c1", "c-2-envoye", PERM, wheres=("end", "up"))
        lag_frames("the request answered (Autoriser), the card leaves", "c1", "c-2-envoye", "document.querySelector('.bperm .btn.primary').click()", prep=PERM + ";", wheres=("end", "up"))
        lag_frames("a request arrives in a bubble at its maximum height", "c1", "c-2-envoye-max", PERM, wheres=("end", "up"))
        UP = "document.querySelector('.menu') && document.dispatchEvent(new KeyboardEvent('keydown',{key:'Escape',bubbles:true}));devHost.send({type:'state',running:true});devHost.send({type:'turn.start',turnId:'t1',model:'Sonnet 5.5',effort:'Élevé',at:new Date().toISOString()});devHost.send({type:'message.agentChunk',turnId:'t1',messageId:'m1',text:'Je regarde le bouton.'})"
        lag_frames("a bubble above its element (its bottom stays): a request arrives", "c1", "c-menu-au-dessus", PERM, prep=UP, fixed_bottom=True)
        lag_frames("a bubble above its element (its bottom stays): the request answered", "c1", "c-menu-au-dessus", "await __wait(650);document.querySelector('.bperm .btn.primary').click()", prep=UP + ";" + PERM, ms=1100, fixed_bottom=True)
    if want("b4"):
        # turn end in the bubble: the follow-up lines collapse in 250 ms — the edge follows on every image
        lag_frames("turn end: the follow-up lines collapse", "b4", "c-suivi",
                   "devHost.send({type:'toolCallUpdate',id:'s2',status:'completed'});devHost.send({type:'message.agentChunk',turnId:'t1',messageId:'a3',text:'C\\'est fait.'});devHost.send({type:'turn.end',turnId:'t1',stopReason:'end_turn',durationMs:9000,changes:[]});devHost.send({type:'state',running:false})", ms=700)
        load("c-suivi", lag=1, alag=1)
        cls = sample("devHost.send({type:'toolCallUpdate',id:'s2',status:'completed'});devHost.send({type:'message.agentChunk',turnId:'t1',messageId:'a3',text:'C\\'est fait.'});devHost.send({type:'turn.end',turnId:'t1',stopReason:'end_turn',durationMs:9000,changes:[]});devHost.send({type:'state',running:false})",
                     600, "{c:Array.from(document.querySelectorAll('.turn .bt-text:not(.fl-closing)')).map(n=>n.className.replace(/bt-text|enter/g,'').trim()).join('|')}")
        changes = [(x["f"], x["t"], x["c"]) for i, x in enumerate(cls) if i and x["c"] != cls[i - 1]["c"]]
        late = [c for c in changes if c[1] > 200]
        check(not late, "b4", "turn end: the cards' corners take their place when the collapse starts, never after it", changes)

    # ================================================================== b17 — one rounding per edge (125 % / 150 %)
    if want("b17"):
        bad = []
        for dpr in (1.25, 1.5):
            load("c-1-saisie", dpr=dpr, grant=json.dumps({"top": 13, "left": 7}))
            for n in range(8):
                cdp.js("(()=>{const c=document.querySelector('.cin');c.focus();document.execCommand('insertParagraph');document.execCommand('insertText',false,'ligne')})()"); time.sleep(.15)
                r = cdp.js("(()=>{const a=document.getElementById('app').getBoundingClientRect(),k=devicePixelRatio,g=window.__region.dev;return {b:Math.round(a.bottom*k),r:Math.round(a.right*k),t:Math.round(a.top*k),l:Math.round(a.left*k),g,h:window.__surface.height}})()")
                if (r["b"], r["r"], r["t"], r["l"]) != (r["g"]["bottom"], r["g"]["right"], r["g"]["top"], r["g"]["left"]): bad.append([dpr, r])
        check(not bad, "b17", "125 % / 150 %, an odd inset (13 / 7): the surface's painted edges are the host region's edges, at every height (8 heights each)", bad[:4])

    # ================================================================== b1 — the close plays its exit
    if want("b1"):
        bad = []
        for how in ("host", "esc"):
            for interrupted in (False, True):
                load("c-3-termine")
                act = ("devHost.send({type:'bubble.hidden'})" if how == "host" else
                       "document.querySelector('.cin').focus();document.dispatchEvent(new KeyboardEvent('keydown',{key:'Escape',bubbles:true}));await __wait(16);devHost.send({type:'bubble.hidden'})")
                if interrupted:   # another element's bubble opens during the exit: its conversation only, never the old one
                    act += ";await __wait(50);devHost.send({type:'layout',mode:'bubble',maxWidth:305,maxHeight:520,side:'right',element:'h1.title',elementKey:'h1.title'});devHost.send({type:'thread.reset',conversationId:'new',items:[]})"
                fr = sample(act, 400, "{op:+getComputedStyle(document.getElementById('app')).opacity,vis:getComputedStyle(document.getElementById('app')).visibility,old:document.querySelectorAll('.log .um').length,inert:document.getElementById('app').inert,cls:document.getElementById('app').className}")
                shown = [x for x in fr if x["vis"] == "visible" and x["op"] > 0.02 and "b-out" in x["cls"]]
                ops = [round(x["op"], 2) for x in fr if "b-out" in x["cls"] or "b-gone" in x["cls"]]
                steps = [abs(ops[i] - ops[i - 1]) for i in range(1, len(ops))]
                one = bool(steps) and max(steps) > 0.6
                emptied = all(x["old"] > 0 for x in shown)   # the old conversation stays while it fades
                if interrupted:
                    after = [x for x in fr if "b-out" not in x["cls"] and "b-gone" not in x["cls"] and x["f"] > 2]
                    leak = [x for x in after if x["old"] > 0]
                else: leak = []
                inert = all(x["inert"] for x in fr if "b-out" in x["cls"])
                if len(shown) < 3 or one or not emptied or leak or not inert: bad.append({"how": how, "interrupted": interrupted, "fading images": len(shown), "opacity": ops[:12], "old after opening": leak[:2], "inert": inert})
        check(not bad, "b1", "closing (the host's bubble.hidden, or Échap then the host's answer): the surface fades over 120 ms with its conversation, inert at once; an opening during the exit shows only the new one", bad)

    # ================================================================== b2 · b8 — the entrance starts when the host shows the surface
    if want("b2") or want("b8"):
        bad2, bad8 = [], []
        OPEN = ("window.__shownAt=0;devHost.send({type:'bubble.hidden'});await __wait(300);window.__shownAt=0;"
                "devHost.send({type:'layout',mode:'bubble',maxWidth:305,maxHeight:520,side:'right',element:'h1.title',elementKey:'h1.title'});"
                "devHost.send({type:'state',running:false,conversation:{id:'c2',title:'Titre'}});"
                "devHost.send({type:'thread.reset',conversationId:'c2',items:[{type:'message.user',id:'u5',text:'Mets ce titre en gras',at:new Date().toISOString(),elements:[]}]})")
        PROBE = "{op:+getComputedStyle(document.getElementById('app')).opacity,tf:getComputedStyle(document.getElementById('app')).transform,shownAt:window.__shownAt,now:performance.now(),dx:getComputedStyle(document.getElementById('app')).getPropertyValue('--b-dx'),dy:getComputedStyle(document.getElementById('app')).getPropertyValue('--b-dy')}"
        for reveal in (0, 120):
            for dpr in (1, 1.5):
                load("c-3-termine", dpr=dpr, lag=1, alag=1, reveal=reveal)
                fr = sample(OPEN, 900, PROBE)
                first = next((x for x in fr if x["shownAt"] and x["now"] >= x["shownAt"]), None)
                tx = lambda x: abs(float(x["tf"].split(",")[4])) if x["tf"].startswith("matrix(") else 0.0
                if not first or first["op"] > 0.25 or tx(first) < 6: bad2.append({"reveal": reveal, "dpr": dpr, "first image shown": first and {"op": first["op"], "tf": first["tf"]}})
        if want("b2"): check(not bad2, "b2", "opening: at the first image the host shows, the bubble is at the start of its entrance (opacity ≤ 0.25, ≥ 6 of its 12 px to go) — the host showing it at once or 120 ms later (its measure), 100 % / 150 %", bad2)
        # b8: the side changes while the entrance plays (the host placed it again with its real height)
        for dpr in (1, 1.5):
            load("c-3-termine", dpr=dpr)
            fr = sample(OPEN.replace("thread.reset',conversationId:'c2'", "thread.reset',conversationId:'c2'") + ";await __wait(60);devHost.send({type:'layout',mode:'bubble',open:false,maxWidth:305,maxHeight:520,side:'below',element:'h1.title',elementKey:'h1.title',inset:{top:400,right:400,bottom:400,left:400}})", 900, PROBE)
            xs = [(float(x["tf"].split(",")[4]), float(x["tf"].split(",")[5].rstrip(")"))) if x["tf"].startswith("matrix(") else (0.0, 0.0) for x in fr if x["now"] >= (x["shownAt"] or 1e18)]
            flip = any(abs(y) > 0.5 for _, y in xs) and any(abs(x) > 0.5 for x, _ in xs)
            back = any(abs(xs[i][0]) > abs(xs[i - 1][0]) + 0.3 for i in range(1, len(xs)))
            if flip or back: bad8.append({"dpr": dpr, "path": [(round(a, 1), round(b, 1)) for a, b in xs[:14]]})
        if want("b8"): check(not bad8, "b8", "opening: a new side while the entrance plays does not turn the slide (it goes one way, from the side it started)", bad8)

    # ================================================================== b7 — bubble A, then a click on element B
    if want("b7"):
        # Designer: A's exit is not played; A goes while B comes, without waiting; nothing of A at B's place. Also a plain
        # close followed by B a moment later: A's exit is cut, B comes at once.
        bad = []
        B_OPEN = ("devHost.send({type:'layout',mode:'bubble',maxWidth:305,maxHeight:520,side:'right',element:'h1.title',elementKey:'h1.title'});"
                  "devHost.send({type:'state',running:false,conversation:{id:'c2',title:'Titre'}});"
                  "devHost.send({type:'thread.reset',conversationId:'c2',items:[{type:'message.user',id:'u5',text:'Mets ce titre en gras',at:new Date().toISOString(),elements:[]}]})")
        PROBE = ("{op:+getComputedStyle(document.getElementById('app')).opacity,cls:document.getElementById('app').className,rg:!!window.__region,shown:window.__shownAt||0,now:performance.now(),"
                 "afterB:!!window.__tB&&performance.now()>=window.__tB,a:Array.from(document.querySelectorAll('.log .um')).some(n=>!/Mets ce titre/.test(n.textContent)),b:Array.from(document.querySelectorAll('.log .um')).some(n=>/Mets ce titre/.test(n.textContent))}")
        for how in ("A open", "A closing"):
            for dpr in (1, 1.5):
                load("c-3-termine", dpr=dpr, lag=1, alag=1)
                pre = "devHost.send({type:'bubble.hidden'});await __wait(30);" if how == "A closing" else ""
                cdp.js("window.__tB=0;window.__shownAt=0")
                fr = sample(pre + "window.__tB=performance.now();" + B_OPEN, 600, PROBE)
                exit_ = [x for x in fr if "b-out" in x["cls"] and how == "A open"]
                a_at_b = [x for x in fr if x["afterB"] and x["rg"] and x["a"]]      # after B's opening: a region shown while A's conversation is drawn
                shown = next((x for x in fr if x["shown"] and x["now"] >= x["shown"]), None)
                wait = shown and (shown["now"] - cdp.js("window.__tB"))
                after = [x for x in fr if shown and x["now"] >= shown["now"]]
                b_ok = after and all(x["b"] and not x["a"] for x in after)
                if exit_ or a_at_b or not shown or wait > 110 or not b_ok: bad.append({"how": how, "dpr": dpr, "A's exit images": len(exit_), "A at B's place": len(a_at_b), "B shown after ms": wait and round(wait)})
        check(not bad, "b7", "bubble A → element B (A open, or A's exit just started): no exit of A, nothing of A where B shows, B shown with its own conversation within a few images (no 120 ms wait)", bad)

    # ================================================================== b14 — the conversation mark at a close (and A → B)
    # The page script (src/annotation-script.h, its raw string read here — nothing compiled; its shadow root opened in this
    # copy only, to look at it) on a fixture page. The host's two calls of before (« follow null », then « cmarks » — two tasks
    # of the page, an image may come between) against its one call now (chat-host-ui.h QueryMarksFollow: the marks, then the
    # follow). Every image: the element has a contour — its bubble's frame or its mark — never neither, never a dip.
    if want("b14"):
        src = open(os.path.join(H.ROOT, "src", "annotation-script.h"), encoding="utf-8").read()
        at = src.index('LR"JS(') + 6
        PJS = src[at:src.index(')JS";', at)].replace("@@FONT400@@", "").replace("@@FONT500@@", "").replace("@@FONTMONO@@", "").replace("attachShadow({ mode: 'closed' })", "attachShadow({ mode: 'open' })")
        PAGE = ("<!doctype html><html><body style='margin:0;background:#fff;font:16px sans-serif'><div style='padding:120px'><button id=btn style='width:160px;height:40px'>Payer</button>"
                "<button id=b2 style='margin-left:40px;width:120px;height:40px'>Annuler</button></div><p style='margin:300px 0 0 40px'>ailleurs</p></body></html>")
        MP = """(()=>{const host=Array.from(document.documentElement.children).concat(Array.from(document.body.children)).find(n=>n.shadowRoot);const R=host.shadowRoot;
          const vis=(n)=>{if(!n||!n.isConnected)return 0;let o=1;for(let p=n;p&&p!==R;p=p.parentNode||p.host){if(p.nodeType!==1)continue;const c=getComputedStyle(p);if(c.display==='none'||c.visibility==='hidden')return 0;o*=+c.opacity}return Math.round(o*100)/100};
          const at=(id)=>{const B=document.getElementById(id).getBoundingClientRect();const on=(n)=>{if(!n)return false;const r=n.getBoundingClientRect();return r.width>0&&Math.abs(r.left-B.left)<12&&Math.abs(r.top-B.top)<12};
            const bf=Array.from(R.querySelectorAll('.bf')).find(on),cf=Array.from(R.querySelectorAll('.mk .cf')).find(on);
            const bfb=bf&&getComputedStyle(bf).borderTopColor!=='rgba(0, 0, 0, 0)'?vis(bf):0;return {frame:bfb,mark:cf?vis(cf):0,icon:cf?vis(cf.querySelector('.ct')):0}};
          return {a:at('btn'),b:at('b2')}})()"""
        Hh = "window[Symbol.for('browser.annotation')]"
        MA = "[{id:'c1',selector:'#btn',state:'idle'}]"
        bad, before_gaps = [], []
        for case in ("close · pointer on it", "close · pointer elsewhere", "A → B"):
            for how in ("before", "now"):
                cdp.call("Emulation.setDeviceMetricsOverride", width=800, height=900, deviceScaleFactor=1, mobile=False)
                # a page without the panel's Content-Security-Policy (index.html refuses inline <style>: the page script's layer
                # would have no rules there — its frames unplaced since the group's layers, anim J3 / J6); a real site has none
                cdp.call("Page.navigate", url="about:blank"); time.sleep(.4)
                cdp.js("document.open();document.write(" + json.dumps(PAGE) + ");document.close();true")
                cdp.js("(" + PJS + ")({nonce:'n1',navStamp:1,accent:'62,103,255',reduced:false,styles:[],attrs:[]})")
                cdp.js(Hh + ".cmd('cmarks',[]);" + Hh + ".cmd('follow',{selector:'#btn',draw:{label:'button#btn'}});true"); time.sleep(.6)
                x, y = (200, 140) if "on it" in case else (60, 560)
                cdp.call("Input.dispatchMouseEvent", type="mouseMoved", x=10, y=10); cdp.call("Input.dispatchMouseEvent", type="mouseMoved", x=x, y=y); time.sleep(.4)
                follow = "{selector:'#b2',draw:{label:'button#b2'}}" if case == "A → B" else "null"
                if how == "before": act = Hh + ".cmd('follow'," + follow + ");await new Promise(r=>requestAnimationFrame(()=>setTimeout(r,0)));" + Hh + ".cmd('cmarks'," + MA + ")"
                else: act = Hh + ".cmd('cmarks'," + MA + ");" + Hh + ".cmd('follow'," + follow + ")"
                pre = cdp.js(MP)
                fr = sample(act, 400, MP)
                seq = [pre] + fr
                contour = [max(x["a"]["frame"], x["a"]["mark"]) for x in seq]
                gap = [i for i, c in enumerate(contour) if c < 0.99]
                end = seq[-1]["a"]
                nb = case == "A → B" and not (seq[-1]["b"]["frame"] >= 0.99 and seq[-1]["b"]["mark"] == 0)
                res = {"case": case, "how": how, "images without contour on A's element": gap[:6], "end": end}
                if how == "now" and (gap or end["mark"] < 0.99 or end["icon"] < 0.99 or end["frame"] > 0 or nb): bad.append(res)
                if how == "before": before_gaps.append((case, gap[:6]))
        print("     b14 · the two calls of before (an image between them): images without a contour on the element:", before_gaps)
        check(all(g for _, g in before_gaps), "b14", "the two calls of before: an image comes with neither the bubble's frame nor the mark on the element (the blink, reproduced)", before_gaps)
        check(not bad, "b14", "close (pointer on the element or elsewhere) and A → B: in one call (marks, then follow) the element goes from its bubble's frame to its mark in one image — a contour on every image, no blink, no dip; B gets its frame", bad)

    # ================================================================== side — the bubble changing side (Designer, 15 Dec 2026)
    # « La bulle ne passe jamais par-dessus son élément »: fade out in place (60 ms), then on the other side a 100 ms fade with a
    # 4 px slide from the element; at once with « Réduire les animations ». The fake host shows the bubble's window on the
    # screen (its box moved by `translate`) and plays the host's two ways: lot 4's 120 ms glide (before) or the handshake (now:
    # `bubble.side out` → the page's `bubble.sideOut` → placed → `bubble.side in`). Every image: the surface's rectangle (with
    # what the page draws: opacity, transform) against its element's, both directions, interrupted halfway, reduced motion.
    if want("side"):
        E = {"x": 300, "y": 520, "w": 240, "h": 40}
        SPROBE = """(()=>{const a=document.getElementById('app'),r=a.getBoundingClientRect(),o=+getComputedStyle(a).opacity,E=window.__E;
          const over=o>0.01&&r.left<E.x+E.w&&r.right>E.x&&r.top<E.y+E.h&&r.bottom>E.y;return {x:Math.round(r.left*10)/10,y:Math.round(r.top*10)/10,h:Math.round(r.height),o:Math.round(o*100)/100,over}})()"""
        def side_run(mode, dpr, steps, reduced=False):
            load("c-3-termine", dpr=dpr, reduced=reduced, w=1400, h=1400)
            cdp.js("window.__flatInsets=true;window.__E=" + json.dumps(E))
            H_ = cdp.js("document.getElementById('app').getBoundingClientRect().height")
            below = (E["x"] - 4, E["y"] + E["h"] + 12); above = (E["x"] - 4, E["y"] - 12 - H_)
            cdp.js(f"devHost.send(Object.assign({{type:'layout',mode:'bubble',open:false,maxWidth:305,maxHeight:520,side:'below',element:'button.btn-primary',inset:{{top:400,right:400,bottom:400,left:400}}}}));window.__bubbleAt({below[0]},{below[1]})"); time.sleep(.3)
            js = ""
            for kind, wait in steps:
                to = above if kind == "above" else below
                js += f"window.__sideChange('{kind}',{to[0]},{to[1]},'{mode}');" + (f"await __wait({wait});" if wait else "")
            fr = sample(js, 700, SPROBE)
            return fr, below, above
        def judge(fr, final):
            over = [x for x in fr if x["over"]]
            ops = [x["o"] for x in fr]
            # a fade that starts again from 0 (a drop of more than 0.6 in one image — a 60 ms fade from 0.9 goes 0.6, 0.32, 0.04)
            restart = [i for i in range(1, len(ops)) if ops[i - 1] - ops[i] > 0.6 and abs(fr[i]["y"] - fr[i - 1]["y"]) < 0.5]
            jump_up = [i for i in range(1, len(ops)) if ops[i] - ops[i - 1] > 0.6]
            moved_visible = [i for i in range(1, len(fr)) if abs(fr[i]["y"] - fr[i - 1]["y"]) > 6 and min(ops[i], ops[i - 1]) > 0.05]   # the window moved while seen
            end_ok = abs(fr[-1]["y"] - final[1]) < 0.6 and fr[-1]["o"] == 1
            return {"over": len(over), "restart": restart[:3], "jump up": jump_up[:3], "moved while seen": moved_visible[:3], "end": end_ok, "o": ops[:16], "y": [x["y"] for x in fr[:16]]}
        CASES = [("below → above", [("above", 0)], "above"), ("above → below", [("above", 400), ("below", 0)], "below"),
                 ("room back during the fade-out", [("above", 25), ("below", 0)], "below"), ("changed again during the fade-in", [("above", 160), ("below", 0)], "below"),
                 ("a fast scroll reversing twice", [("above", 20), ("below", 20), ("above", 0)], "above")]
        bad, before = [], []
        for dpr in (1, 1.5):
            for name, steps, end in CASES:
                for mode in ("glide", "swap"):
                    fr, below, above = side_run(mode, dpr, steps)
                    j = judge(fr, above if end == "above" else below)
                    if mode == "glide": before.append((name, dpr, j["over"]))
                    elif j["over"] or j["restart"] or j["jump up"] or j["moved while seen"] or not j["end"]: bad.append(dict(j, case=name, dpr=dpr))
        print("     side · lot 4's glide (before): images where the bubble covers its element:", before)
        check(all(n > 0 for _, _, n in before), "side", "before (lot 4's 120 ms glide of the window): the bubble covers its element on some images (reproduced)", before)
        check(not bad, "side", "now: no image where the bubble covers its element — both directions, room back during the fade-out, changed again during the fade-in, a fast scroll reversing twice; never moved while seen; fades go on from the opacity on screen; at its place at the end", bad[:3])
        # reduced motion: one step, no fade, no slide, same final place
        red = []
        for dpr in (1, 1.5):
            fr, below, above = side_run("reduced", dpr, [("above", 0)], reduced=True)
            ys = sorted(set(x["y"] for x in fr)); ops = set(x["o"] for x in fr)
            if any(x["over"] for x in fr) or ops != {1} or len(ys) > 2 or abs(fr[-1]["y"] - above[1]) > 0.6: red.append({"dpr": dpr, "y": ys[:6], "o": sorted(ops)})
        check(not red, "side", "« Réduire les animations »: one step to the same final place, no fade, no slide, never over its element", red)
        # the page's part: the fade-out ends at 0 before it says so; the fade-in slides 4 px away from the element (above: up)
        load("c-3-termine", w=1400, h=1400)
        cdp.js("window.__flatInsets=true;window.__E=" + json.dumps(E))
        cdp.js("devHost.send({type:'layout',mode:'bubble',open:false,maxWidth:305,maxHeight:520,side:'below',element:'button.btn-primary',inset:{top:400,right:400,bottom:400,left:400}})"); time.sleep(.2)
        pg = cdp.js("""(async()=>{const a=document.getElementById('app'),t0=performance.now(),L=[];window.__posted.length=0;
          devHost.send({type:'bubble.side',phase:'out',side:'below'});
          await new Promise(r=>{const f=()=>{L.push([Math.round(performance.now()-t0),+getComputedStyle(a).opacity]);if(window.__posted.some(m=>m.type==='bubble.sideOut'))r();else requestAnimationFrame(f)};f()});
          const atAck=+getComputedStyle(a).opacity,ackT=Math.round(performance.now()-t0);
          devHost.send({type:'layout',mode:'bubble',open:false,maxWidth:305,maxHeight:520,side:'above',element:'button.btn-primary',inset:{top:400,right:400,bottom:400,left:400}});
          devHost.send({type:'bubble.side',phase:'in',side:'above',moved:true});
          const tr=[];const t1=performance.now();await new Promise(r=>{const f=()=>{const m=new DOMMatrix(getComputedStyle(a).transform);tr.push([Math.round(performance.now()-t1),Math.round(m.m42*10)/10,Math.round(+getComputedStyle(a).opacity*100)/100]);if(performance.now()-t1>180)r();else requestAnimationFrame(f)};f()});
          return {out:L.slice(-3),atAck,ackT,inn:tr}})()""")
        first = pg["inn"][0] if pg["inn"] else [0, 0, 0]
        ok_pg = pg["atAck"] == 0 and 55 <= pg["ackT"] <= 140 and 3 <= first[1] <= 4.01 and pg["inn"][-1][1:] == [0, 1] and all(pg["inn"][i][1] <= pg["inn"][i - 1][1] + 0.01 for i in range(1, len(pg["inn"])))
        check(ok_pg, "side", "page: « out » fades to 0 in 60 ms and only then tells the host (`bubble.sideOut`); « in » above: from 4 px lower (toward its element) up to its place, 100 ms, with its fade", pg)

    # ================================================================== recut — a middle-cut name made again during a motion
    # (compact branch 878ae79a: the cut is made again when its row's width changes). A FLIP or a fade changes no layout width,
    # so it never asks for a cut by itself; a width change during one (the thread's scrollbar coming, the panel resized) makes
    # the cut again before that image — the row keeps its line and its place: on every image no clipped +/−, no jump.
    if want("recut"):
        bad = []
        for dpr in (1, 1.5):
            for narrow in (8, 40):
                load("cb-cas-7-fil", w=380, h=500, dpr=dpr)
                act = ("devHost.send({type:'toolCallUpdate',id:'e1',status:'completed'});devHost.send({type:'toolCall',turnId:'t1',id:'z9',title:'Read q.css',kind:'read',status:'completed',locations:[{path:'src/q.css'}]});"
                       f"await __frames(3);document.getElementById('app').style.width='calc(100% - {narrow}px)'")
                fr = sample(act, 600, """(()=>{const r=Array.from(document.querySelectorAll('.cb-thread > .cb-row:not(.cb-ghost)')).find(n=>n.querySelector('.cb-nm.cb-cut')||/CheckoutShipp/.test(n.textContent));
                  if(!r)return {none:true};const t=r.querySelector('.cb-tx');return {top:Math.round(r.getBoundingClientRect().top*10)/10,h:r.getBoundingClientRect().height,over:Math.round((t.scrollWidth-t.clientWidth)*10)/10,
                  moving:r.getAnimations().length>0}})()""")
                fr = [x for x in fr if not x.get("none")]
                over = [x["over"] for x in fr if x["over"] > 1]
                tops = [x["top"] for x in fr]; D = max(tops) - min(tops) if tops else 0
                steps = [abs(tops[i] - tops[i - 1]) for i in range(1, len(tops))]
                jump = D > 1.5 and max(steps) > D * 0.75 and not any(x["moving"] for x in fr)
                heights = set(x["h"] for x in fr)
                if over or jump or len(heights) > 1 or not fr: bad.append({"dpr": dpr, "narrower by": narrow, "clipped": over[:4], "tops": tops[:12], "heights": sorted(heights)})
        check(not bad, "recut", "a cut name made again while its row slides (a step arrives, then the panel 8 or 40 px narrower mid-motion): never clipped, one line, no jump — 100 % / 150 %", bad)

    # ================================================================== b18 — reduced motion both ways, live
    if want("b18"):
        load("c-3-termine")
        r = cdp.js("(async()=>{devHost.send({type:'hello',locale:'fr',platform:'windows',reducedMotion:true});const a=document.documentElement.classList.contains('reduce-motion');"
                   "devHost.send({type:'hello',locale:'fr',platform:'windows',reducedMotion:false});return [a,document.documentElement.classList.contains('reduce-motion')]})()")
        check(r == [True, False], "b18", "« Réduire les animations » sent again by the host: the page follows it on, then off", r)

    # ================================================================== b11 — « +N en attente » in place
    if want("b11"):
        load("c-file-attente-4")
        fr = sample("document.querySelector('.bq-more').click();await __wait(400);document.querySelector('.bq-more').click()", 800,
                    "{cv:(()=>{const c=document.querySelector('.bq-more .cv');if(!c)return null;if(!c.__id)c.__id=Math.random();return c.__id})(),rot:getComputedStyle(document.querySelector('.bq-more .cv')).transform,n:document.querySelectorAll('.bq-list .bq').length,"
                    "op:Array.from(document.querySelectorAll('.bq-list .bq')).map(n=>Math.round(+getComputedStyle(n).opacity*100)/100)}")
        ids = {x["cv"] for x in fr}
        rots = [x["rot"] for x in fr]
        mid = [r for r in rots if r not in (rots[0], "none", "matrix(1, 0, 0, 1, 0, 0)") and r != rots[0]]
        fades = any(any(0.05 < o < 0.95 for o in x["op"]) for x in fr)
        check(len(ids) == 1 and len(set(rots)) > 3 and fades and max(x["n"] for x in fr) == 4 and fr[-1]["n"] == 2, "b11", "« +2 en attente »: the same chevron turns (in-between angles seen), the older messages fade in above, the list closes back to 2",
              {"chevrons": len(ids), "angles": len(set(rots)), "fades": fades, "n": [x["n"] for x in fr][::6]})

    # ================================================================== b12 — sending: no shrink then grow
    if want("b12"):
        bad = []
        for dpr in (1, 1.5):
            load("c-1-saisie", dpr=dpr, lag=1, alag=1)
            cdp.js("(()=>{const c=document.querySelector('.cin');c.focus();for(const w of ['un','deux','trois']){document.execCommand('insertParagraph');document.execCommand('insertText',false,w)}})()"); time.sleep(.4)
            fr = sample("document.querySelector('.send').click();await __wait(70);devHost.send({type:'message.user',id:'u9',text:'x',at:new Date().toISOString(),elements:[]});"
                        "devHost.send({type:'state',running:true,conversation:{id:'c1',title:'x',running:true}});devHost.send({type:'turn.start',turnId:'t9',model:'Sonnet 5.5',effort:'Élevé',at:new Date().toISOString()})", 600, BPROBE)
            hs = [x["h"] for x in fr]
            dirs = [1 if hs[i] > hs[i - 1] + 0.5 else -1 if hs[i] < hs[i - 1] - 0.5 else 0 for i in range(1, len(hs))]
            d = [x for x in dirs if x]
            if any(d[i] != d[i - 1] for i in range(1, len(d))): bad.append({"dpr": dpr, "heights": sorted(set(hs), key=hs.index)})
        check(not bad, "b12", "sending three lines from the bubble, the echo 70 ms later: its height goes one way only (no shrink then grow)", bad)

    # ================================================================== c2 · c3 — the dock's hand-over (panel and bubble)
    DOCK = """(()=>{const v=[];for(const n of document.querySelectorAll('.dock .perm, .dock .bperm, .dock .composer, .dock-ghosts > *')){const c=getComputedStyle(n);if(c.visibility==='hidden'||!n.getClientRects().length)continue;
      v.push([(n.closest('.dock-ghosts')?'g:':'')+(n.classList.contains('composer')?'c':n.classList.contains('dock')?'d':'p'),Math.round(+c.opacity*100)/100,(n.querySelector('#perm-t')||n.querySelector('.t')||{}).textContent||''])}
      const card=document.querySelector('.dock .perm, .dock .bperm');let op=card?+getComputedStyle(card).opacity:0;if(card)for(let p=card.parentElement;p&&p!==document.body;p=p.parentElement)op*=+getComputedStyle(p).opacity;
      const words=card&&card.querySelector('.perm-hd,.bperm-rows');return {v,card:Math.round(op*100)/100,words:words?Math.round(+getComputedStyle(words).opacity*100)/100:null}})()"""
    def handover(label, item, scen, act, ms=500, prep=None, bubble=False, reduced=False, swap=False):
        bad = []
        for dpr in (1, 1.5):
            load(scen, dpr=dpr, reduced=reduced, **({"w": 380, "h": 698} if not bubble else {}))
            if prep: cdp.js(prep); time.sleep(.5)
            fr = sample(act, ms, DOCK)
            cover = [max([o for _, o, _ in x["v"]] + [0]) for x in fr]
            low = [i for i, c in enumerate(cover) if c < 0.45]
            gone = []
            for i in range(1, len(fr)):
                was = {(k, w): o for k, o, w in fr[i - 1]["v"]}
                now = {(k, w) for k, o, w in fr[i]["v"]}
                ghost = max([o for k, o, w in fr[i]["v"] if k.startswith("g:")] + [0])
                for (k, w), o in was.items():   # a node seen leaves: something of it still fades there (its ghost)
                    if o > 0.4 and not k.startswith("g:") and (k, w) not in now and ghost < 0.3: gone.append([i, k, w[:20], o])
            sw = [x["card"] for x in fr] if swap else []
            blink = swap and min(sw[1:] or [1]) < 0.9
            if low or gone or blink: bad.append({"dpr": dpr, "almost empty at images": low[:6], "cover": cover[:10], "popped out": gone[:3], "card opacity": sw[:10] if swap else None})
        check(not bad, item, label, bad)
    if want("c2"):
        handover("panel: a request arrives — the input fades out over the rising card, the dock never almost empty", "c2", "6.10-travaille", PERM.replace("t1", "t1"))
        handover("panel: « Autoriser » — the card fades out over the input coming back", "c2", "6.1-autorisation", "await __wait(700);document.querySelector('.perm .btn.primary').click()", ms=1100)
        handover("panel: Échap refuses — the same hand-over", "c2", "6.1-autorisation", "await __wait(700);document.querySelector('.perm').focus();document.querySelector('.perm').dispatchEvent(new KeyboardEvent('keydown',{key:'Escape',bubbles:true}))", ms=1100)
        handover("panel: the request is withdrawn (« Arrêter »)", "c2", "6.1-autorisation", "await __wait(100);devHost.send({type:'permission.cancel',requestId:'p1'})")
        handover("bubble: a request arrives, then « Autoriser »", "c2", "c-2-envoye", PERM + ";await __wait(800);document.querySelector('.bperm .btn.primary').click()", ms=1300, bubble=True)
        handover("bubble: reduced motion — a cross-fade, no movement", "c2", "c-2-envoye", PERM + ";await __wait(800);document.querySelector('.bperm .btn.primary').click()", ms=1300, bubble=True, reduced=True)
        handover("bubble: the request answered while it still rises (interrupted)", "c2", "c-2-envoye", PERM + ";await __wait(650);document.querySelector('.bperm .btn.primary').click()", ms=1100, bubble=True)
    if want("c3"):
        TWO = PERM.replace("p7", "p8").replace("checkout.css", "Header.tsx")
        handover("panel: two requests (« 1 sur 2 »), the first answered — the same card stays, its words change (no blink)", "c3", "6.1-autorisation", "await __wait(700);document.querySelector('.perm .btn.primary').click()", ms=1000, prep=TWO.replace("t1", "t1"), swap=True)
        handover("bubble: two requests, the first answered — the same card stays (no blink)", "c3", "c-2-envoye", "await __wait(700);document.querySelector('.bperm .btn.primary').click()", ms=1000, prep=PERM + ";" + TWO, bubble=True, swap=True)

    # ================================================================== c4 — « ↵ » opens its own room
    if want("c4"):
        # Designer (15 Dec 2026): the place of « ↵ » is kept — « Autoriser » keeps its width, « Refuser » never moves;
        # only the glyph fades (120 ms). Every image: the same x for « Refuser », the same width for « Autoriser ».
        bad = []
        for dpr in (1, 1.5):
            load("6.1-autorisation", w=380, h=698, dpr=dpr)
            cdp.js("new Promise(r=>setTimeout(r,700))")
            cdp.js("document.querySelector('.scroller').setAttribute('tabindex','-1')")
            ref = None
            for go in ("out", "in", "out-in"):
                act = {"out": "document.querySelector('.scroller').focus()", "in": "document.querySelector('.perm').focus()",
                       "out-in": "document.querySelector('.scroller').focus();await __wait(50);document.querySelector('.perm').focus()"}[go]
                cdp.js("document.querySelector('" + (".scroller" if go == "in" else ".perm") + "').focus()"); time.sleep(.3)
                fr = sample(act, 400, "{x:document.querySelector('.perm .perm-ft .btn:not(.primary)').getBoundingClientRect().left,w:document.querySelector('.perm .btn.primary').getBoundingClientRect().width,"
                                      "o:+getComputedStyle(document.querySelector('.perm .btn.primary .kbd')).opacity,on:document.querySelector('.perm').classList.contains('kbd-on')}")
                xs, ws, os_ = [x["x"] for x in fr], [x["w"] for x in fr], [x["o"] for x in fr]
                ref = ref or (xs[0], ws[0])
                moved = max(abs(v - ref[0]) for v in xs) > 0.01 or max(abs(v - ref[1]) for v in ws) > 0.01
                fades = any(0.05 < o < 0.95 for o in os_)
                end = os_[-1] == (0 if go == "out" else 1)
                if moved or not fades or not end: bad.append({"dpr": dpr, "go": go, "Refuser x": sorted(set(round(v, 2) for v in xs)), "Autoriser w": sorted(set(round(v, 2) for v in ws)), "↵ opacity": [round(o, 2) for o in os_[:12]]})
                time.sleep(.2)
        check(not bad, "c4", "panel: the keyboard leaves / comes back to the card (and halfway back) — « Refuser » and « Autoriser »'s width the same on every image; « ↵ » only fades (in-between opacities seen)", bad)

    # ================================================================== c5 — the panel stays at its end
    if want("c5"):
        # the dock gets taller without the thread changing (the input growing by three lines; a card whose turn line is
        # already there): glued to the end, its last lines stay above the dock
        bad = []
        for what, act in (("the input grows by three lines", "const c=document.querySelector('.cin');c.focus();for(const w of ['un','deux','trois']){document.execCommand('insertParagraph');document.execCommand('insertText',false,w)}"),
                          ("a request's card arrives", "await __wait(60);" + PERM)):
            load("6.10-travaille", w=380, h=330)
            cdp.js("(()=>{const s=document.querySelector('.scroller');s.scrollTop=s.scrollHeight;s.dispatchEvent(new Event('scroll'))})()"); time.sleep(.2)
            r = sample(act, 500, "{last:document.querySelector('.log').lastElementChild.getBoundingClientRect().bottom,sc:document.querySelector('.scroller').getBoundingClientRect().bottom}")
            if r[-1]["last"] > r[-1]["sc"] + 1: bad.append([what, r[-1]])
        check(not bad, "c5", "panel, glued to the end: the dock gets taller (the input by three lines; a request's card) — the thread's last lines stay above it", bad)

    # ================================================================== c6 — « Détails » opens with its chevron
    if want("c6"):
        # Designer: the height may animate if the text fades in WHILE the card grows and closing goes the same path back.
        # Every image: the arguments' opacity = how far their box has grown (± 0.1), both ways and turned around halfway.
        bad = []
        for dpr in (1, 1.5):
            for go in ("open", "close", "open-close", "close-open"):
                load("6.1c-outil-mcp", w=380, h=698, dpr=dpr)
                if cdp.js("document.querySelector('#perm-details').hidden"): cdp.js("document.querySelector('.perm-more').click()"); time.sleep(.5)
                full = cdp.js("document.querySelector('#perm-details').getBoundingClientRect().height")
                if go.startswith("open"): cdp.js("document.querySelector('.perm-more').click()"); time.sleep(.5)
                act = "document.querySelector('.perm-more').click()" + (";await __wait(70);document.querySelector('.perm-more').click()" if "-" in go else "")
                fr = sample(act, 450, "{h:document.querySelector('.perm').getBoundingClientRect().height,ph:(()=>{const p=document.querySelector('#perm-details');return p.hidden?0:p.getBoundingClientRect().height})(),op:(()=>{const p=document.querySelector('#perm-details');return p.hidden?0:+getComputedStyle(p).opacity})()}")
                hs = [x["h"] for x in fr]
                steps = [abs(hs[i] - hs[i - 1]) for i in range(1, len(hs))]
                D = max(hs) - min(hs)
                pairs = [(round(x["ph"] / full, 2), round(x["op"], 2)) for x in fr]
                apart = [p for p in pairs if abs(p[0] - p[1]) > 0.1]
                mid = sum(1 for p in pairs if 0.05 < p[1] < 0.95)
                if D < 2 or max(steps) > D * 0.75 or apart or (mid < 2 and "-" not in go): bad.append({"dpr": dpr, "go": go, "(grown, opacity)": pairs[:14], "apart": apart[:4]})
        check(not bad, "c6", "panel: « Détails » — the arguments fade in while the card grows (opacity = how far they have grown, every image) and close on the same path backwards, turned around halfway too", bad)

    # ================================================================== c7 — reduced motion: the card fades, the knob does not slide
    if want("c7"):
        load("6.1-autorisation", w=380, h=698, reduced=True)
        r = cdp.js("(()=>{const c=document.querySelector('.perm');const k=document.querySelector('.perm .sw i');return [getComputedStyle(c).animationName,getComputedStyle(k).transitionDuration]})()")
        check(r[0] == "fade" and r[1] == "0s", "c7", "reduced motion: the card fades in (no rise, no snap), the switch's knob does not slide", r)

    # ================================================================== c8 — after the answer, the thread (compact B, panel)
    if want("c8"):
        bad = []
        for where in ("end", "up"):
            for opt_ in ("reject", "allow"):
                load("cb-cas-5-attente", w=380, h=420)
                if where == "up": cdp.js("(()=>{const s=document.querySelector('.scroller');s.scrollTop=Math.max(0,s.scrollHeight-s.clientHeight-60);s.dispatchEvent(new Event('scroll'))})()"); time.sleep(.2)
                sel = ".perm .btn:not(.primary)" if opt_ == "reject" else ".perm .btn.primary"
                fr = sample(f"await __wait(650);document.querySelector('{sel}').click();await __wait(40);devHost.send({{type:'toolCallUpdate',id:'e1',status:'{'failed' if opt_ == 'reject' else 'in_progress'}'{',refused:true' if opt_ == 'reject' else ''}}})", 1100,
                            "{rows:Array.from(document.querySelectorAll('.cb-thread > .cb-row, .cb-ghosts > *, .turn > .working, .turn > .cb-wait')).filter(n=>n.getClientRects().length).map(n=>[(n.querySelector('.cb-tx')||n).textContent.slice(0,22),Math.round(n.getBoundingClientRect().top*10)/10,Math.round(+getComputedStyle(n).opacity*100)/100])}")
                # per row text: its place never jumps (a move with no frame in between: > ¾ of the way in one image) and it never pops
                track = {}
                for i, x in enumerate(fr):
                    for t, y, o in x["rows"]: track.setdefault(t, []).append((i, y, o))
                for t, s in track.items():
                    ys = [y for _, y, _ in s]; D = max(ys) - min(ys)
                    st = [abs(ys[i] - ys[i - 1]) for i in range(1, len(ys))]
                    if D > 3 and max(st) > D * 0.75: bad.append({"where": where, "answer": opt_, "row": t, "tops": [(i, y, o) for i, y, o in s if i and abs(y - ys[0]) > 0.4][:8], "n": len(s)})
                    os_ = [o for _, _, o in s]
                    if any(abs(os_[i] - os_[i - 1]) > 0.6 for i in range(1, len(os_))): bad.append({"where": where, "answer": opt_, "row": t, "flash": os_[:14]})
        check(not bad, "c8", "panel (compact B): « Refuser » / « Autoriser » — the waiting row gives way to the refused / running row without a jump or a flash, glued / scrolled up", bad[:4])

    # ================================================================== c9 — the progress bar glides
    if want("c9"):
        load("6.4-preparation", w=380, h=698)
        fr = sample("devHost.send({type:'state',agents:[{id:'claude-code',name:'Claude Code',icon:'claude',status:'preparing',detail:'Préparation de Claude Code… 70 %',progress:0.7,models:[]},{id:'codex',name:'Codex',icon:'codex',status:'ready',detail:'Installé',models:[]}]})", 400,
                    "{id:(()=>{const b=document.querySelector('.strip .progress > i');if(!b)return null;if(!b.__id)b.__id=Math.random();return b.__id})(),w:(()=>{const b=document.querySelector('.strip .progress > i');return b?b.getBoundingClientRect().width:null})()}")
        ws = [round(x["w"] or 0, 1) for x in fr]
        mids = [w for w in ws if min(ws) + 1 < w < max(ws) - 1]
        check(len({x["id"] for x in fr}) == 1 and len(mids) >= 3, "c9", "an agent being prepared: 42 % → 70 % — the same bar glides (in-between widths over several images); the strip is not drawn again", {"bars": len({x['id'] for x in fr}), "widths": ws[:14]})

    # ================================================================== c10 · c11 — « Ton agent »: the morph keeps playing, then ends with a fade
    if want("c10") or want("c11"):
        load("ta-installation", w=380, h=698)
        # the block the scenario sent last (kept by the fake host's scenario step): sent again as is, then with the other row changed
        probe = "{t:(()=>{const s=document.querySelector('.tas-anim');return s&&s.isConnected?s.getCurrentTime():null})(),id:(()=>{const s=document.querySelector('.tas-anim');if(!s)return null;if(!s.__id)s.__id=Math.random();return s.__id})()}"
        before = cdp.js(f"({probe})")
        cdp.js("new Promise(r=>setTimeout(r,500))")
        after0 = cdp.js(f"({probe})")
        ok_send = cdp.js("(()=>{const m=window.__taLastMsg;if(!m)return false;devHost.send(JSON.parse(JSON.stringify(m)));const n=JSON.parse(JSON.stringify(m));n.rows[1]=Object.assign({},n.rows[1],{status:n.rows[1].status+' '});devHost.send(n);return true})()")
        after = cdp.js(f"({probe})")
        if want("c10"):
            check(ok_send and before["id"] and after["id"] == before["id"] and after["t"] is not None and after["t"] >= after0["t"] - 0.01, "c10", "« Ton agent »: the host sends the block again (same state, then the other row changed) — the « Installation… » morph is the same node and its time goes on (never restarted)",
                  {"sent": ok_send, "before": before, "after 0.5 s": after0, "after the resends": after})
        if want("c11"):
            fr = sample("const m=JSON.parse(JSON.stringify(window.__taLastMsg));m.rows[0]=Object.assign({},m.rows[0],{icon:'check',animate:false,ink:'grey',status:'Prêt',action:null});devHost.send(m)", 400,
                        "{svgs:Array.from(document.querySelectorAll('[data-row] .tas-st svg')).slice(0,3).map(s=>[s.classList.contains('tas-anim')?'morph':'still',Math.round(+getComputedStyle(s).opacity*100)/100])}")
            seq = [x["svgs"] for x in fr]
            morph_ops = [next((o for k, o in s if k == "morph"), None) for s in seq]
            fades = any(o is not None and 0.05 < o < 0.95 for o in morph_ops)
            never_empty = all(any(o > 0.4 for _, o in s) for s in seq)
            check(fades and never_empty and morph_ops[-1] is None, "c11", "« Ton agent »: an install that ends — the morph fades out (150 ms) over the still icon, an icon always seen, the morph gone after", {"morph opacity": morph_ops[:12]})

    # ================================================================== frame strips (before / after) of the most visible ones
    # The gesture, then every animation and transition of the page frozen in the same task and stepped through its time:
    # 6 images from 0 to the end of the longest one (the old files show what one image of theirs looks like).
    if STRIPS:
        import base64
        from PIL import Image
        tag = opt("--strip-tag", "apres")
        os.makedirs(STRIPS, exist_ok=True)
        def strip(name, scen, act, clip, prep=None, w=380, h=698, **q):
            load(scen, w=w, h=h, **q)
            if prep: cdp.js(prep); time.sleep(.6)
            cdp.js("(async()=>{" + act + "})().then(()=>0)")
            n = cdp.js("(()=>{window.__an=document.getAnimations().filter(a=>a.animationName!=='spin'&&a.animationName!=='shimmer');window.__an.forEach(a=>a.pause());"
                       "return window.__an.reduce((m,a)=>Math.max(m,a.effect.getComputedTiming().endTime||0),0)})()") or 0
            ims = []
            for i in range(6):
                cdp.js(f"window.__an.forEach(a=>{{const e=a.effect.getComputedTiming().endTime||0;a.currentTime=Math.min(e,{n}*{i}/5)}})")
                time.sleep(.05)
                data = cdp.call("Page.captureScreenshot", format="png", clip=dict(clip, scale=1))["data"]
                path = os.path.join(OUT, f"strip-{name}-{i}.png"); open(path, "wb").write(base64.b64decode(data)); ims.append(Image.open(path).convert("RGB"))
            out = Image.new("RGB", (sum(i.width for i in ims) + 8 * 5, ims[0].height), (255, 0, 255))
            for k, im in enumerate(ims): out.paste(im, (k * (im.width + 8), 0))
            out.save(os.path.join(STRIPS, f"{name}-{tag}.png"))
            print(f"     strip {name}-{tag}.png: {len(ims)} images over {round(n)} ms")
        strip("b1-fermeture-bulle", "c-3-termine", "devHost.send({type:'bubble.hidden'})", {"x": 380, "y": 380, "width": 360, "height": 300}, w=1200, h=1400)
        strip("c2-carte-arrive-panneau", "6.10-travaille", PERM, {"x": 0, "y": 300, "width": 380, "height": 398})
        strip("c2-carte-part-panneau", "6.1-autorisation", "document.querySelector('.perm .btn.primary').click()", {"x": 0, "y": 300, "width": 380, "height": 398}, prep="0")
        strip("c3-deuxieme-demande", "6.1-autorisation", "document.querySelector('.perm .btn.primary').click()", {"x": 0, "y": 300, "width": 380, "height": 398}, prep=PERM.replace("p7", "p8").replace("checkout.css", "Header.tsx"))
        strip("c4-touche-entree-reservee", "6.1-autorisation", "document.querySelector('.scroller').setAttribute('tabindex','-1');document.querySelector('.scroller').focus()", {"x": 0, "y": 560, "width": 380, "height": 138}, prep="0")
        strip("c6-details-fermeture", "6.1c-outil-mcp", "document.querySelector('.perm-more').click()", {"x": 0, "y": 200, "width": 380, "height": 498})
        strip("b7-bulle-a-vers-b", "c-3-termine", "devHost.send({type:'layout',mode:'bubble',maxWidth:305,maxHeight:520,side:'right',element:'h1.title',elementKey:'h1.title'});devHost.send({type:'thread.reset',conversationId:'c2',items:[{type:'message.user',id:'u5',text:'Mets ce titre en gras',at:new Date().toISOString(),elements:[]}]});await new Promise(r=>setTimeout(r,60))", {"x": 380, "y": 380, "width": 360, "height": 300}, w=1200, h=1400)
        strip("c6-details", "6.1c-outil-mcp", "document.querySelector('.perm-more').click()", {"x": 0, "y": 200, "width": 380, "height": 498}, prep="document.querySelector('.perm-more').click()")
        strip("b11-en-attente", "c-file-attente-4", "document.querySelector('.bq-more').click()", {"x": 380, "y": 380, "width": 360, "height": 420}, w=1200, h=1400)

finally:
    try: srv.shutdown()
    except Exception: pass
    if br: br.close()

print("\n     by item:", json.dumps({k: f"{sum(v)}/{len(v)}" for k, v in table.items()}, ensure_ascii=False))
print(f"\n{count[0] - len(failures)} / {count[0]} checks")
sys.exit(1 if failures else 0)
