"""O8 — the first launch of a new user, the chat PAGE's side: what the panel and the comment bubble show and send for
the four states a brand-new profile goes through (design/annotation-plan-2026-11-24.md §3.2, row O8). The real browser
plays the same four journeys in tests/chat/first_launch_o8.py; this one is the page alone, in both layouts, in seconds.

Headless, no window (tests/chat-panel/lot2_page.py). Every host message is the one src/chat-host*.h sends in that state
(ApplyDetection, PrepareProgress, OnStarted): statuses, the catalog's own sentences, lists empty until the agent speaks.

  python -I tests/chat-panel/first_launch_o8.py [--edge <msedge.exe>] [--out build/chat-qa/lot2-o8-page]

  absent        both agents « notInstalled »: the strip and its action, nothing sendable, the words kept, the model
                button and its menu, « Installer » asks the host once for the « Ton agent » screen
  non-connecte  « notConnected » as the detection says it (no sign-in method known yet), then with the agent's methods:
                « Se connecter » asks the host for the right agent and method; ready again: the strip leaves
  node          « ready, prepared at the first message »: the message leaves once; then « preparing » with each of the
                host's sentences and measures: a bar only when there is a measure, never a step back in the page
  liste         no list of models: the button and the menu name a model, never the tool; a draft survives the arrival of
                the lists; the button, the menu and the mode follow the lists without a click
Exit code 0 when every check passes.
"""
import json, os, sys, time

sys.stdout.reconfigure(encoding="utf-8")
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import lot2_page as L   # noqa: E402

args = sys.argv[1:]
opt = lambda n, d=None: args[args.index(n) + 1] if n in args else d
OUT = os.path.abspath(opt("--out", os.path.join(L.ROOT, "build", "chat-qa", "lot2-o8-page")))
P = L.Page(edge=opt("--edge"), out=OUT)
measures = {}
TOOLS = ("Claude Code", "Codex")

# the two agents as src/chat-host.h lists them (ids "claude", "codex"), in each state of a first launch
def agent(aid, status, detail, **more):
    a = {"id": aid, "name": "Claude Code" if aid == "claude" else "Codex", "icon": aid, "status": status, "detail": detail, "models": []}
    a.update(more); return a
MODELS = [{"id": "default", "label": "Sonnet 5.5", "isDefault": True}, {"id": "opus", "label": "Opus 5.5"}, {"id": "haiku", "label": "Haiku 5.5"}]
EFFORTS = [{"id": "low", "label": "Low"}, {"id": "medium", "label": "Medium"}, {"id": "high", "label": "High"}]
MODES = [{"id": "acceptEdits", "label": "Accept edits", "kind": "edits"}, {"id": "auto", "label": "Auto", "kind": "auto"},
         {"id": "default", "label": "Demander", "description": "Propose chaque modification.", "kind": "ask"}, {"id": "plan", "label": "Planifier", "kind": "plan"}]
SITE = {"origin": "http://127.0.0.1:5173", "label": "127.0.0.1:5173", "local": True}
FOLDER = {"path": "C:\\Users\\vous\\projets\\boutique", "display": "C:\\Users\\…\\projets\\boutique", "name": "boutique"}
LAY = {"type": "layout", "mode": "bubble", "maxWidth": 320, "maxHeight": 520, "side": "right", "element": "h1.hero-title"}
def fresh(claude, codex=None, **more):
    """`state` of a profile that knows nothing yet: no model, no effort, no mode until an agent has spoken."""
    s = {"type": "state", "site": SITE, "folder": FOLDER, "folderSuggestion": None, "askFolder": False, "suggestions": [], "disabledReason": None,
         "agents": [claude, codex or agent("codex", "notInstalled", "Pas installé")], "agentId": "claude", "model": None,
         "efforts": [], "effort": None, "modes": [], "mode": None, "running": False, "conversation": None, "pendingAnnotations": 0, "capabilities": {"image": True, "steering": False, "commands": False}}
    s.update(more); return s
NEW = {"type": "thread.reset", "conversationId": "new", "items": []}

DOM = """(()=>{const q=s=>document.querySelector(s),t=n=>n?(n.innerText||n.textContent||'').replace(/\\s+/g,' ').trim():'';
  const strip=q('.strip'),bar=strip&&strip.querySelector('[role=progressbar]'),send=q('button.send'),m=q('button.m'),mode=q('.tb.mode'),cin=q('#composer-input');
  return {strip:strip?t(strip.querySelector('.tx')):'',action:strip&&strip.querySelector('.btn-s')?t(strip.querySelector('.btn-s')):'',danger:!!(strip&&strip.classList.contains('danger')),
    role:strip?strip.getAttribute('role'):'',bar:!!bar,progress:bar?Number(bar.getAttribute('aria-valuenow')):null,
    send:send?(send.classList.contains('stop')?'stop':send.getAttribute('aria-disabled')==='true'?'off':'on'):'none',
    model:m&&m.offsetParent?t(m.querySelector('.mn')):'',effort:m&&m.offsetParent&&m.querySelector('.e')&&!m.querySelector('.e').hidden?t(m.querySelector('.e')):'',
    mode:mode&&!mode.hidden?(mode.getAttribute('aria-label')||''):'',input:t(cin),editable:cin?cin.getAttribute('contenteditable'):''}})()"""
MENU = """(()=>{const m=document.querySelector('.menu.models');if(!m)return null;
  return {heads:Array.from(m.querySelectorAll('.mm-hn')).map(n=>n.textContent),acts:Array.from(m.querySelectorAll('.mm-act')).map(n=>n.textContent),
    rows:Array.from(m.querySelectorAll('.mi .lb')).map(n=>n.textContent),off:Array.from(m.querySelectorAll('.mi[aria-disabled=true] .lb')).map(n=>n.textContent)}})()"""
dom = lambda: P.js(DOM)
def menu(keyboard=False):
    """Opens the model menu: a click on its button, or Ctrl+/ (the composer is dimmed, out of the mouse's reach, under a danger strip)."""
    if keyboard:
        for kind in ("rawKeyDown", "keyUp"): P.cdp.call("Input.dispatchKeyEvent", type=kind, key="/", code="Slash", windowsVirtualKeyCode=191, modifiers=2)
    else: P.click("button.m")
    time.sleep(.25); r = P.js(MENU); return r
def close_menu():
    P.key("Escape"); time.sleep(.15)
def of(kind): return P.posted(kind)
def surface():   # bubble: the size the page last asked its window for
    s = P.js("window.__sizes") or []; return s[-1] if s else None


def journeys(bubble):
    w = "bubble" if bubble else "panel"; ck = P.check

    def open_with(*messages):
        assert P.load(bubble=bubble, own=True), "page not loaded"
        if bubble: P.host(LAY)
        P.host(*messages, NEW); time.sleep(.25); P.forget_posted()

    # ================================================================ absent
    open_with(fresh(agent("claude", "notInstalled", "Pas installé")))
    d = dom(); measures[f"{w}-absent"] = d
    ck(d["strip"] == "Claude Code n'est pas installé sur cet ordinateur." and d["action"] == "Installer" and not d["danger"], f"{w} · absent: the strip says the agent is not installed, with « Installer »", d)
    ck(d["send"] == "off", f"{w} · absent: the send button is off", d)
    ck(d["model"] and d["model"] not in TOOLS, f"{w} · absent: the model button names a model, never the tool (R13)", d)
    ck(d["mode"] == "", f"{w} · absent: no mode button while no agent ever said its modes (nothing invented)", d)
    P.click("#composer-input"); P.type("Mets le titre en bleu"); P.key("Enter")
    d2 = dom()
    ck(not of("send") and not of("annotate"), f"{w} · absent: Entrée sends nothing to an agent that is not there", P.posted_types())
    ck("Mets le titre en bleu" in d2["input"], f"{w} · absent: the words typed stay in the input", d2["input"])
    m = menu(); measures[f"{w}-absent-menu"] = m
    ck(m and m["heads"] == ["Claude Code · pas installé", "Codex · pas installé"] and m["acts"] == ["Installer", "Installer"], f"{w} · absent: the model menu lists both providers with their state and action (#129: never empty)", m)
    close_menu(); P.forget_posted()
    P.click(".strip .btn-s")
    # « Ton agent » (#145): « Installer » opens its screen (where the user's click is the consent); the page asks for nothing else
    ck(len(of("agents.setup.open")) == 1 and not of("agent.prepare"), f"{w} · absent: « Installer » asks the host once for the « Ton agent » screen, never a preparation", P.posted_types())
    # the host looked again and the CLI is still missing: the same state again — nothing changes in the page
    P.host(fresh(agent("claude", "notInstalled", "Pas installé")))
    d3 = dom()
    ck(d3["strip"] == d["strip"] and d3["send"] == "off" and "Mets le titre en bleu" in d3["input"], f"{w} · absent: the same state again changes nothing (strip, send off, words kept)", d3)
    if bubble:
        s = surface()
        ck(s and s["height"] <= 520 and s["width"] <= 320, f"{w} · absent: the surface asked for stays within what the host offers (320 × 520)", s)
    ck(not P.errors(), f"{w} · absent: no page error", str(P.errors())[:300])

    # ================================================================ non-connecte
    open_with(fresh(agent("claude", "notConnected", "Pas connecté")))
    d = dom(); measures[f"{w}-non-connecte"] = d
    ck("Claude Code" in d["strip"] and "connecté" in d["strip"] and d["action"] == "Se connecter" and d["danger"] and d["role"] == "alert", f"{w} · non connecté: the strip says it, with « Se connecter » (an alert)", d)
    ck(d["send"] == "off", f"{w} · non connecté: the send button is off", d)
    P.click(".strip .btn-s")
    c = of("agent.connect")
    ck(len(c) == 1 and c[0].get("agentId") == "claude" and "methodId" not in c[0], f"{w} · non connecté: « Se connecter » asks the host once for Claude Code; no method is known yet, none is invented", c)
    # the session start said « sign-in needed » with the agent's methods (OnStarted, AuthRequired): the host's own strip
    P.forget_posted()
    P.host(fresh(agent("claude", "notConnected", "Pas connecté", authMethods=[{"id": "claude-ai-login", "label": "Claude"}, {"id": "api-key", "label": "Clé API"}])),
           {"type": "strip", "id": "auth", "tone": "danger", "text": "Claude Code n'est pas connecté.", "action": {"id": "connect", "label": "Se connecter"}})
    d = dom()
    ck(d["strip"] == "Claude Code n'est pas connecté." and d["action"] == "Se connecter" and d["send"] == "off", f"{w} · non connecté: the host's strip after a start that needs a sign-in", d)
    m = menu(keyboard=True)
    ck(m and m["heads"][0] == "Claude Code · non connecté" and m["acts"][0] == "Connecter", f"{w} · non connecté: the model menu (Ctrl+/) says « non connecté » with « Connecter »", m)
    P.js("(()=>{const b=document.querySelector('.menu.models .mm-act');if(b)b.click()})()"); time.sleep(.15)
    c = of("agent.connect")
    ck(len(c) == 1 and c[0].get("agentId") == "claude" and c[0].get("methodId") == "claude-ai-login", f"{w} · non connecté: « Connecter » in the menu asks for the agent's first method", c)
    P.host({"type": "strip", "id": "auth", "clear": True}, fresh(agent("claude", "starting", "Démarrage…")))
    d = dom()
    ck(not d["strip"] and d["send"] == "on" if bubble else not d["strip"], f"{w} · non connecté: while the agent starts after the sign-in, the strip is gone", d)
    P.host(fresh(agent("claude", "ready", "Installé", models=MODELS), model="default", efforts=EFFORTS, effort="medium", modes=MODES, mode="default"))
    d = dom()
    ck(not d["strip"] and d["model"] == "Sonnet 5.5" and d["effort"] == "Moyen" and "Demander" in d["mode"], f"{w} · non connecté: signed in and started — no strip, the model, the effort and the mode are there", d)
    ck(not P.errors(), f"{w} · non connecté: no page error", str(P.errors())[:300])

    # ================================================================ node
    open_with(fresh(agent("claude", "ready", "Préparé au premier message")))
    d = dom(); measures[f"{w}-node"] = d
    ck(not d["strip"] and d["editable"] == "true", f"{w} · node: CLI found, nothing downloaded yet — no strip, the user can write", d)
    P.click("#composer-input"); P.type("Bonjour, mets le titre en bleu"); P.key("Enter")
    s = of("send")
    ck(len(s) == 1 and s[0].get("text") == "Bonjour, mets le titre en bleu", f"{w} · node: the first message leaves once", s)
    # the host: the turn starts, the session start answers « needs_prepare », PrepareAgent / PrepareProgress
    P.host({"type": "message.user", "id": "u1", "text": "Bonjour, mets le titre en bleu", "at": "2026-11-24T10:00:00+01:00", "elements": []},
           fresh(agent("claude", "starting", "Démarrage…"), running=True, conversation={"id": "c1", "title": "Bonjour", "running": True}),
           {"type": "turn.start", "turnId": "t1", "agentId": "claude", "model": "", "effort": ""})
    steps = [("Préparation de Claude…", None), ("Téléchargement de Node.js…", None), ("Téléchargement de Node.js : 1 %", 0.01), ("Téléchargement de Node.js : 37 %", 0.37),
             ("Téléchargement de Node.js : 99 %", 0.99), ("Installation de Node.js…", None), ("Installation de l’adaptateur Claude…", None),
             ("Installation de l’adaptateur Claude : 40 %", 0.4), ("Installation de l’adaptateur Claude : 100 %", 1.0), ("Démarrage de Claude…", None)]
    shown = []
    for text, p in steps:
        a = agent("claude", "preparing", text);
        if p is not None: a["progress"] = p
        P.host(fresh(a, running=True, conversation={"id": "c1", "title": "Bonjour", "running": True}), settle=0.06)
        x = dom(); shown.append((x["strip"], x["bar"], x["progress"]))
        if bubble:
            sz = surface()
            if not (sz and sz["height"] <= 520): ck(False, f"{w} · node: the surface stays within the height offered during « {text} »", sz)
    measures[f"{w}-node-steps"] = shown
    ck([s[0] for s in shown] == [t for t, _ in steps], f"{w} · node: the strip says each of the host's sentences, in order", shown)
    ck(all(s[1] == (p is not None) for s, (_, p) in zip(shown, steps)), f"{w} · node: a bar only when there is a measure — never an empty grey bar", shown)
    ck(all(s[2] == round(p * 100) for s, (_, p) in zip(shown, steps) if p is not None), f"{w} · node: the bar's value is the host's measure", shown)
    d = dom()
    ck(d["send"] == "stop", f"{w} · node: while it prepares for the message, the button is « Arrêter »", d)
    P.forget_posted(); P.click("button.send")
    ck(len(of("stop")) == 1, f"{w} · node: « Arrêter » during the download asks the host to stop, once", P.posted_types())
    P.host(fresh(agent("claude", "ready", "Installé", models=MODELS), model="default", efforts=EFFORTS, effort="medium", modes=MODES, mode="default", running=True, conversation={"id": "c1", "title": "Bonjour", "running": True}),
           {"type": "turn.start", "turnId": "t1", "agentId": "claude", "model": "Sonnet 5.5", "effort": "Medium"},
           {"type": "message.agentChunk", "turnId": "t1", "messageId": "m1", "text": "C'est fait."},
           {"type": "turn.end", "turnId": "t1", "stopReason": "end_turn", "durationMs": 61000},
           fresh(agent("claude", "ready", "Installé", models=MODELS), model="default", efforts=EFFORTS, effort="medium", modes=MODES, mode="default", conversation={"id": "c1", "title": "Bonjour"}), settle=0.3)
    d = dom(); measures[f"{w}-node-ready"] = d
    ck(not d["strip"] and d["model"] == "Sonnet 5.5" and d["effort"] == "Moyen", f"{w} · node: prepared and started — the strip is gone, the button shows the agent's model and effort", d)
    ck("C'est fait." in (P.js("document.body.innerText") or "") and P.js("document.querySelectorAll('.um,.bu,[data-id=u1]').length") >= 1, f"{w} · node: the first message and its answer are in the thread")
    ck(not P.errors(), f"{w} · node: no page error", str(P.errors())[:300])

    # ================================================================ liste
    open_with(fresh(agent("claude", "starting", "Démarrage…")))
    d = dom(); measures[f"{w}-liste"] = d
    ck(d["model"] and d["model"] not in TOOLS, f"{w} · liste: no list yet — the button names a model, never the tool (R13)", d)
    m = menu()
    ck(m and m["heads"][0] == "Claude Code" and len(m["rows"]) >= 1 and m["rows"][0] == d["model"] and m["rows"][0] not in TOOLS, f"{w} · liste: the menu has a row naming that same model under Claude Code (#129)", m)
    close_menu()
    P.click("#composer-input"); P.type("Un brouillon")
    P.host(fresh(agent("claude", "ready", "Installé", models=MODELS), model="default", efforts=EFFORTS, effort="medium", modes=MODES, mode="default"), settle=0.2)
    d2 = dom(); measures[f"{w}-liste-after"] = d2
    ck(d2["model"] == "Sonnet 5.5" and d2["effort"] == "Moyen", f"{w} · liste: the lists arrive — the button shows the agent's model and effort, without a click", d2)
    ck("Demander" in d2["mode"], f"{w} · liste: the mode button appears with the agent's modes, on « Demander »", d2)
    ck("Un brouillon" in d2["input"] and P.active() == "Message à l'agent", f"{w} · liste: the draft and the keyboard are still in the input", f"{d2['input']!r} / {P.active()}")
    m = menu()
    ck(m and m["rows"][:3] == ["Sonnet 5.5", "Opus 5.5", "Haiku 5.5"], f"{w} · liste: the menu now lists the agent's models", m)
    close_menu()
    # the lists arriving while the menu is open
    P.host(fresh(agent("claude", "starting", "Démarrage…")), settle=0.1)
    menu()
    P.host(fresh(agent("claude", "ready", "Installé", models=MODELS), model="default", efforts=EFFORTS, effort="medium", modes=MODES, mode="default"), settle=0.25)
    live = P.js(MENU)
    measures[f"{w}-liste-menu-open"] = live
    P.forget_posted()
    if live and live["rows"]:
        P.js("(()=>{const r=document.querySelector('.menu.models .mi');if(r)r.click()})()"); time.sleep(.15)
    wrong = [x for x in P.posted() if x.get("type") in ("setAgent", "setModel") and x.get("agentId", x.get("id")) not in ("claude", "default", "opus", "haiku")]
    ck(not wrong and not P.errors(), f"{w} · liste: the lists arriving while the menu is open break nothing (no wrong agent or model asked, no error)", {"menu": live, "posted": P.posted_types(), "errors": P.errors()})
    close_menu()
    ck(not P.errors(), f"{w} · liste: no page error", str(P.errors())[:300])


try:
    if P.start():
        for bubble in (False, True):
            try:
                journeys(bubble)
            except Exception:
                import traceback
                P.check(False, ("bubble" if bubble else "panel") + " · journey ran to its end", traceback.format_exc()[-700:])
finally:
    P.save("report", {"measures": measures})
    P.stop()

print(f"\n{P.count - len(P.failures)} / {P.count} checks passed" + (" — FAILED: " + "; ".join(P.failures) if P.failures else ""))
sys.exit(1 if P.failures else 0)
