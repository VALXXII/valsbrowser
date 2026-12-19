"""O10 — the permission card answered from the keyboard, after the security change of 0.3.690 (SEC-23, commit c9e91cf):
the card is never focused on « Autoriser » and takes no key to allow in its first 600 ms. In the chat panel AND in the
comment bubble (design/annotation-plan-2026-11-24.md §3.2, row O10).

Headless, no window (tests/chat-panel/lot2_page.py): real key events, real time. No check writes the card's clock: the
600 ms are waited for, and every « too early » press is proved early by the page's own clock.

  python -I tests/chat-panel/permission_keys_o10.py [--edge <msedge.exe>] [--out build/chat-qa/lot2-o10]

One journey per line of the plan, each in the panel and in the bubble:
  focus      the card holds the keyboard, never « Autoriser »; also when two requests arrive together
  delai      Entrée, Espace and a click in the first 600 ms answer nothing; Entrée after them allows (once)
  maintenue  a key held down never answers: held through the delay, and held from the previous card
  tab        Tab walks the card in order (detail, « à la place », switch, Refuser, Autoriser), Maj+Tab back
  boutons    Entrée on « Refuser » refuses; on « Autoriser » allows only once armed; the switch asks « toujours »
  a-la-place words + Entrée refuse with the words; empty + Entrée is « Autoriser », armed like it
  deux       two cards in a row: the second starts its own 600 ms when IT appears, its switch is off again
  arrivee    a second request arriving behind the card keeps what the user was doing in it (words, switch, keyboard)
  annulee    a card withdrawn by the agent: the next one starts its own 600 ms
  echap      panel: Échap refuses the card it is pressed on — a held Échap refuses nothing else, stops nothing, closes
             nothing. Bubble: Échap closes the bubble and answers nothing (the request waits, design/chat-panel.md §19)
  saisie     (panel) a card that arrives while the user types: no key typed for the message answers it; the draft stays
Exit code 0 when every check passes.
"""
import json, os, sys, time

sys.stdout.reconfigure(encoding="utf-8")
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import lot2_page as L   # noqa: E402

args = sys.argv[1:]
opt = lambda n, d=None: args[args.index(n) + 1] if n in args else d
OUT = os.path.abspath(opt("--out", os.path.join(L.ROOT, "build", "chat-qa", "lot2-o10")))
ARM = 600   # panel.js PERM_ARM_MS

OPTS = [{"optionId": "allow", "name": "Autoriser", "kind": "allow_once"}, {"optionId": "always", "name": "Toujours autoriser", "kind": "allow_always"},
        {"optionId": "reject", "name": "Refuser", "kind": "reject_once"}]
DIFF = {"path": "checkout.css", "added": 6, "removed": 2, "lines": [{"op": "-", "text": "width: 240px;"}, {"op": "+", "text": "margin-left: auto;"}]}
RUNNING = [{"type": "state", "running": True, "conversation": {"id": "c1", "title": "Bouton de paiement", "running": True}},
           {"type": "thread.reset", "conversationId": "c1", "items": [
               {"type": "message.user", "id": "u1", "text": "Aligne-le à droite", "at": "2026-11-24T10:00:00+01:00", "elements": []},
               {"type": "turn.start", "turnId": "t1", "model": "Sonnet 5.5", "effort": "Élevé", "agentId": "claude-code"},
               {"type": "message.agentChunk", "turnId": "t1", "messageId": "m1", "text": "Je regarde la règle du bouton."}]}]


def perm(i, diff=True):
    m = {"type": "permission.request", "requestId": f"p{i}", "turnId": "t1", "title": f"Claude veut modifier fichier{i}.css", "kind": "edit", "options": OPTS}
    if diff: m["diff"] = DIFF
    return m


P = L.Page(edge=opt("--edge"), out=OUT)
measures = {}


class Card:
    """The permission card of one layout (panel: `.perm`, bubble: `.bperm`)."""

    def __init__(self, bubble):
        self.bubble = bubble; self.sel = ".bperm" if bubble else ".perm"; self.where = "bubble" if bubble else "panel"

    def open(self, *requests, together=False):
        """A fresh page with a turn running, then the requests: one host message each, `together` = in the same task (an
        agent asking for several tools at once). Returns the shown card's clock (performance.now() at its appearance)."""
        assert P.load(bubble=self.bubble), "page not loaded"
        P.host(*RUNNING)
        P.js("window.__keys=[];window.addEventListener('keydown',e=>window.__keys.push({k:e.key,r:e.repeat,t:performance.now(),on:(e.target.className||e.target.tagName)+''}),true);"
             "window.__clicks=[];window.addEventListener('click',e=>window.__clicks.push({t:performance.now(),on:(e.target.className||e.target.tagName)+''}),true)")
        P.forget_posted()
        if together: P.js("(function(){" + "".join(f"window.devHost.send({json.dumps(r)});" for r in requests) + "})()")
        else: P.host(*requests, settle=0)
        P.js("new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(r)))")   # the card's own focus is asked in a frame
        return self.shown_at()

    def shown_at(self):
        return P.js(f"(document.querySelector('{self.sel}')||{{}}).__shownAt")

    def title(self):
        return P.js("(document.getElementById('perm-t')||{}).textContent")

    def count(self):
        # the cards really there: an answered card leaves a picture of the dock that fades for 120 ms (panel.js
        # dockHandOver, « Cards #2 / #3 »), inert and out of the screen reader — it is not a card
        return P.js(f"Array.from(document.querySelectorAll('{self.sel}')).filter(n=>!n.closest('[inert]')).length")

    def focus_on_card(self):
        return P.js(f"document.activeElement===document.querySelector('{self.sel}')")

    def focus_on_allow(self):
        return P.js(f"document.activeElement===document.querySelector('{self.sel} .btn.primary')")

    def answers(self):
        return [(m.get("requestId"), m.get("optionId"), m.get("message")) for m in P.posted("permission.respond")]

    def keys_before(self, limit, key=None):
        """The keydowns the page really got before `limit` (its own clock)."""
        return [k for k in (P.js("window.__keys") or []) if k["t"] < limit and (key is None or k["k"] == key)]

    def tab_to(self, label, limit=8):
        for _ in range(limit):
            if label in P.active(): return True
            P.key("Tab", pause=0.03)
        return label in P.active()


def journeys(bubble):
    c = Card(bubble); w = c.where; ck = P.check

    # ---------------------------------------------------------------- focus
    t = c.open(perm(1))
    ck(c.count() == 1 and c.focus_on_card() and not c.focus_on_allow(), f"{w} · focus: the card holds the keyboard, never « Autoriser »", P.active())
    c.open(perm(1), perm(2), together=True)
    ck(c.count() == 1 and c.title() == "Claude veut modifier fichier1.css" and P.js("(document.querySelector('.perm-of')||{}).textContent") == "1 sur 2",
       f"{w} · focus: two requests arriving together show the first one, « 1 sur 2 »", str([c.count(), c.title()]))
    ck(c.focus_on_card() and not c.focus_on_allow(), f"{w} · focus: two requests arriving together — the card still holds the keyboard", P.active())
    ck(not P.errors(), f"{w} · focus: no page error", str(P.errors())[:300])

    # ---------------------------------------------------------------- delai: nothing allows in the first 600 ms
    t = c.open(perm(1))
    P.wait_until(t + 120); P.key("Enter")
    P.wait_until(t + 230); P.key(" ")
    P.wait_until(t + 330); P.click(c.sel + " .btn.primary")
    P.wait_until(t + 450); P.key("Enter")
    early = c.keys_before(t + ARM); early_click = [x for x in (P.js("window.__clicks") or []) if x["t"] < t + ARM]
    measures[f"{w}-delai"] = {"shownAt": t, "keys": early, "clicks": early_click}
    ck(len([k for k in early if k["k"] == "Enter"]) == 2 and any(k["k"] == " " for k in early) and len(early_click) >= 1,
       f"{w} · délai: the test's two Entrée, its Espace and its click all landed inside the first 600 ms (the page's clock)", json.dumps(measures[f"{w}-delai"])[:500])
    ck(c.answers() == [] and c.count() == 1, f"{w} · délai: Entrée, Espace and a click on « Autoriser » in the first 600 ms answer nothing", str(c.answers()))
    ck(c.focus_on_allow() or c.focus_on_card(), f"{w} · délai: the card is still there, the keyboard still in it", P.active())
    P.js(f"document.querySelector('{c.sel}').focus()")
    P.wait_until(t + ARM + 60); P.key(" ")
    ck(c.answers() == [], f"{w} · délai: Espace on the card never allows, armed or not", str(c.answers()))
    P.key("Enter")
    ck(c.answers() == [("p1", "allow", None)] and c.count() == 0, f"{w} · délai: after 600 ms one Entrée allows — once (the switch is off)", str(c.answers()))

    # ---------------------------------------------------------------- maintenue: a held key never answers
    t = c.open(perm(1))
    P.wait_until(t + 100); P.hold("Enter", repeats=28, every=0.033, release=False)   # down at +100, repeating until about +1100
    held = [k for k in (P.js("window.__keys") or []) if k["k"] == "Enter"]
    ck(len(held) >= 20 and not held[0]["r"] and all(k["r"] for k in held[1:]) and held[-1]["t"] > t + ARM + 200,
       f"{w} · maintenue: the test's Entrée went down once then repeated past the 600 ms", json.dumps([held[0], held[-1]])[:300] if held else "none")
    ck(c.answers() == [] and c.count() == 1, f"{w} · maintenue: Entrée held down from before the card is armed never allows, even past 600 ms", str(c.answers()))
    P.key("Enter", down=False)
    P.key("Enter")
    ck(c.answers() == [("p1", "allow", None)], f"{w} · maintenue: released, then pressed again: it allows", str(c.answers()))
    # held Espace on the card, and a held Entrée / Espace on « Autoriser » itself
    t = c.open(perm(1)); P.wait_until(t + ARM + 60)
    P.hold(" ", repeats=10)
    ck(c.answers() == [], f"{w} · maintenue: Espace held on the card answers nothing", str(c.answers()))
    ck(c.tab_to("Autoriser"), f"{w} · maintenue: Tab reaches « Autoriser »", P.active())
    P.key("Enter", repeat=True, up=False); P.key("Enter", repeat=True, up=False); P.key("Enter", down=False)
    ck(c.answers() == [], f"{w} · maintenue: on « Autoriser », an auto-repeated Entrée (a key already down when the focus came) answers nothing", str(c.answers()))

    # ---------------------------------------------------------------- tab: the card's order
    c.open(perm(1))
    seq = []
    for _ in range(5):
        P.key("Tab", pause=0.03); seq.append(P.active())
    detail = "Claude veut modifier fichier1.css" if bubble else "Aperçu du changement dans checkout.css"
    want = [detail, "Dire à l'agent quoi faire à la place", "toujours autoriser" if bubble else "Toujours autoriser", "Refuser", "Autoriser"]
    ck(len(seq) == 5 and all(want[i].lower() in seq[i].lower() for i in range(5)), f"{w} · tab: from the card, Tab goes detail → « à la place » → switch → Refuser → Autoriser", " | ".join(seq))
    back = []
    for _ in range(4):
        P.key("Tab", mods=L.SHIFT, pause=0.03); back.append(P.active())
    ck(all(want[3 - i].lower() in back[i].lower() for i in range(4)), f"{w} · tab: Maj+Tab walks back the same way", " | ".join(back))
    ck(c.answers() == [] and not P.posted("setMode"), f"{w} · tab: walking the card answers nothing and changes no mode (Maj+Tab is the composer's mode key)", str(P.posted_types()))

    # ---------------------------------------------------------------- boutons
    t = c.open(perm(1))
    ck(c.tab_to("Refuser"), f"{w} · boutons: Tab reaches « Refuser »", P.active())
    P.key("Enter")
    ck(c.answers() == [("p1", "reject", None)], f"{w} · boutons: Entrée on « Refuser » refuses at once (a refusal needs no delay)", str(c.answers()))
    t = c.open(perm(1))
    c.tab_to("Autoriser"); early_ok = P.now() < t + ARM - 80
    P.key("Enter")
    ck(early_ok and c.answers() == [] and c.count() == 1, f"{w} · boutons: Entrée on « Autoriser » reached by Tab inside the 600 ms answers nothing", str([early_ok, c.answers()]))
    P.wait_until(t + ARM + 60); P.key("Enter")
    ck(c.answers() == [("p1", "allow", None)], f"{w} · boutons: the same Entrée after 600 ms allows once", str(c.answers()))
    t = c.open(perm(1))
    ck(c.tab_to("oujours autoriser"), f"{w} · boutons: Tab reaches the « toujours » switch", P.active())
    P.key(" ")
    on = P.js(f"document.querySelector('{c.sel} .always').getAttribute('aria-checked')")
    P.wait_until(t + ARM + 60); c.tab_to("Autoriser"); P.key(" ")
    ck(on == "true" and c.answers() == [("p1", "always", None)], f"{w} · boutons: Espace turns the switch on, then Espace on « Autoriser » sends « toujours »", str([on, c.answers()]))

    # ---------------------------------------------------------------- a-la-place
    t = c.open(perm(1))
    c.tab_to("Dire à l'agent quoi faire à la place"); P.key("Enter")
    ck(P.now() < t + ARM and c.answers() == [], f"{w} · à la place: empty field, Entrée inside the 600 ms answers nothing", str(c.answers()))
    P.type("Garde 240 px"); P.key("Enter")
    ck(c.answers() == [("p1", "reject", "Garde 240 px")], f"{w} · à la place: words + Entrée refuse with the words (no delay for a refusal)", str(c.answers()))
    t = c.open(perm(1))
    c.tab_to("Dire à l'agent quoi faire à la place"); P.wait_until(t + ARM + 60); P.hold("Enter", repeats=4, first=False)
    ck(c.answers() == [], f"{w} · à la place: empty field, an auto-repeated Entrée answers nothing", str(c.answers()))
    P.key("Enter")
    ck(c.answers() == [("p1", "allow", None)], f"{w} · à la place: empty field, a fresh Entrée after 600 ms is « Autoriser »", str(c.answers()))

    # ---------------------------------------------------------------- deux: two cards in a row
    t1 = c.open(perm(1), perm(2))
    ck(c.tab_to("oujours autoriser"), f"{w} · deux: the first card's switch is reached", P.active())
    P.key(" "); P.js(f"document.querySelector('{c.sel}').focus()")
    P.wait_until(t1 + ARM + 60)
    P.key("Enter", pause=0)            # answers the first card…
    P.key("Enter", pause=0.02)         # …and the same finger again, at once
    t2 = c.shown_at()
    first_two = [k for k in (P.js("window.__keys") or []) if k["k"] == "Enter"]
    measures[f"{w}-deux"] = {"card1": t1, "card2": t2, "enter": first_two}
    ck(c.title() == "Claude veut modifier fichier2.css" and c.count() == 1 and not P.js("Array.from(document.querySelectorAll('.perm-of')).some(n=>!n.closest('[inert]'))"),
       f"{w} · deux: the first answered, the second card takes its place (no « 1 sur 2 » left)", str(c.title()))
    ck(t2 is not None and t2 >= first_two[0]["t"] - 1, f"{w} · deux: the second card's 600 ms start when IT appears, not when its request arrived behind the first", json.dumps(measures[f"{w}-deux"])[:400])
    ck(c.answers() == [("p1", "always", None)], f"{w} · deux: the second Entrée, pressed right after the first, answers nothing", str(c.answers()))
    ck(c.focus_on_card() and not c.focus_on_allow(), f"{w} · deux: the second card holds the keyboard, never its « Autoriser »", P.active())
    ck(P.js(f"document.querySelector('{c.sel} .always').getAttribute('aria-checked')") == "false", f"{w} · deux: the second card's « toujours » switch is off again")
    P.hold("Enter", repeats=22, every=0.033, release=False)   # held from here, past the second card's 600 ms
    ck(c.answers() == [("p1", "always", None)], f"{w} · deux: Entrée held on the second card past its 600 ms answers nothing", str(c.answers()))
    P.key("Enter", down=False); P.wait_until(t2 + ARM + 60); P.key("Enter")
    ck(c.answers() == [("p1", "always", None), ("p2", "allow", None)] and c.count() == 0, f"{w} · deux: a fresh Entrée after the second card's 600 ms allows it — once, not « toujours »", str(c.answers()))
    # the first Entrée still held when the second card comes
    t1 = c.open(perm(1), perm(2)); P.js(f"document.querySelector('{c.sel}').focus()"); P.wait_until(t1 + ARM + 60)
    P.hold("Enter", repeats=26, every=0.033, release=False)
    ck(c.answers() == [("p1", "allow", None)] and c.title() == "Claude veut modifier fichier2.css", f"{w} · deux: Entrée kept down on the first card answers the first only", str(c.answers()))
    P.key("Enter", down=False)

    # ---------------------------------------------------------------- arrivee: a second request comes while the user answers the first
    c.open(perm(1))
    c.tab_to("oujours autoriser"); P.key(" ")
    c.tab_to("Dire à l'agent quoi faire à la place", limit=10) or (P.key("Tab", mods=L.SHIFT), c.tab_to("Dire à l'agent quoi faire à la place", limit=10))
    P.js(f"document.querySelector('{c.sel} .instead').focus()"); P.type("Garde la largeur")
    P.host(perm(2), settle=0.15)
    kept = P.js(f"(()=>{{const k=document.querySelector('{c.sel}');return [k.querySelector('.instead').value,k.querySelector('.always').getAttribute('aria-checked'),document.activeElement===k.querySelector('.instead'),(document.querySelector('.perm-of')||{{}}).textContent||'']}})()")
    measures[f"{w}-arrivee"] = kept
    ck(kept[3] == "1 sur 2", f"{w} · arrivée: a second request comes behind the card — the card says « 1 sur 2 »", str(kept))
    ck(kept[0] == "Garde la largeur", f"{w} · arrivée: the words being typed in « à la place » are still there", str(kept))
    ck(kept[1] == "true", f"{w} · arrivée: the « toujours » switch the user turned on is still on", str(kept))
    ck(kept[2], f"{w} · arrivée: the keyboard is still in the field the user was typing in", P.active())

    # ---------------------------------------------------------------- annulee: the agent withdraws the shown card
    t1 = c.open(perm(1), perm(2)); P.wait_until(t1 + ARM + 60)
    P.host({"type": "permission.cancel", "requestId": "p1"}, settle=0)
    P.key("Enter", pause=0.02)
    t2 = c.shown_at()
    ck(c.title() == "Claude veut modifier fichier2.css" and t2 is not None and t2 > t1 + ARM, f"{w} · annulée: the withdrawn card gives its place to the next one, with its own clock", str([c.title(), t1, t2]))
    ck(c.answers() == [], f"{w} · annulée: Entrée pressed as the card changed answers nothing", str(c.answers()))
    ck(c.focus_on_card() or P.active() != "body", f"{w} · annulée: the keyboard is not lost (the next card or the chat holds it)", P.active())

    # ---------------------------------------------------------------- echap
    if not bubble:
        c.open(perm(1)); P.key("Escape")
        ck(c.answers() == [("p1", "reject", None)], f"{w} · échap: Échap refuses the card", str(c.answers()))
        ck(P.active() == "Message à l'agent", f"{w} · échap: after the answer the keyboard is back in the input", P.active())
        c.open(perm(1), perm(2)); P.hold("Escape", repeats=10, every=0.033)
        time.sleep(0.2)
        types = P.posted_types()
        ck(c.answers() == [("p1", "reject", None)], f"{w} · échap: Échap held down refuses the card it was pressed on, not the next one (never seen)", str(c.answers()))
        ck("stop" not in types and "close" not in types, f"{w} · échap: Échap held down on a card does not go on to stop the agent, nor to close the chat", str(types))
        c.open(perm(1)); P.hold("Escape", repeats=10, every=0.033); time.sleep(0.2)
        types = P.posted_types()
        ck(c.answers() == [("p1", "reject", None)] and "stop" not in types and "close" not in types,
           f"{w} · échap: one card, Échap held down — refused, and nothing more (no stop, no close)", str(types))
    else:
        c.open(perm(1)); P.key("Escape"); time.sleep(0.15)
        ck(c.answers() == [] and "close" in P.posted_types(), f"{w} · échap: Échap closes the bubble and answers nothing (the request waits)", str(P.posted_types()))
        c.open(perm(1), perm(2)); P.hold("Escape", repeats=10, every=0.033); time.sleep(0.2)
        types = P.posted_types()
        ck(c.answers() == [] and "stop" not in types, f"{w} · échap: Échap held down answers nothing and stops nothing", str(types))
        ck(types.count("close") == 1, f"{w} · échap: Échap held down asks the host to close the bubble once", str(types))

    # ---------------------------------------------------------------- saisie (panel: the input stays during a turn)
    if not bubble:
        assert P.load(bubble=False); P.host(*RUNNING)
        P.click("#composer-input"); P.type("Et aussi le titre")
        P.js("window.__keys=[];window.addEventListener('keydown',e=>window.__keys.push({k:e.key,r:e.repeat,t:performance.now()}),true)"); P.forget_posted()
        P.host(perm(1), settle=0); P.js("new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(r)))")
        t = c.shown_at()
        P.key("Enter"); P.key(" ")   # the keys meant for the message
        ck(P.now() < t + ARM and c.answers() == [] and not P.posted("send"), f"{w} · saisie: a card arrives while the user types — the Entrée meant for the message answers nothing", str(P.posted_types()))
        ck(not c.focus_on_allow(), f"{w} · saisie: « Autoriser » did not take the keyboard", P.active())
        measures["panel-saisie-focus"] = P.active()
        P.wait_until(t + ARM + 60); P.key("Enter")
        ck(c.answers() == [], f"{w} · saisie: even after 600 ms, Entrée answers nothing while the card was never given the keyboard", str(c.answers()))
        P.click(c.sel + " .btn:not(.primary)")
        ck(c.answers() == [("p1", "reject", None)], f"{w} · saisie: a click on « Refuser » answers", str(c.answers()))
        draft = P.js("document.getElementById('composer-input').innerText")
        ck("Et aussi le titre" in (draft or "") and P.active() == "Message à l'agent", f"{w} · saisie: the words typed before the card are still in the input, the keyboard back in it", f"{draft!r} / {P.active()}")
    ck(not P.errors(), f"{w} · no page error in the whole journey", str(P.errors())[:300])


try:
    if P.start():
        for bubble in (False, True):
            try:
                journeys(bubble)
            except Exception as e:   # a journey that cannot go on is a failure, the other layout still runs
                import traceback
                P.check(False, ("bubble" if bubble else "panel") + " · journey ran to its end", traceback.format_exc()[-700:])
finally:
    P.save("report", {"measures": measures})
    P.stop()

print(f"\n{P.count - len(P.failures)} / {P.count} checks passed" + (" — FAILED: " + "; ".join(P.failures) if P.failures else ""))
sys.exit(1 if P.failures else 0)
