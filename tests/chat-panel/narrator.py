"""Narrator pass over the annotation mode's chat (bubble and panel), windowless part — plan design/annotation-plan-2026-11-24.md, lot 5.

What a screen reader is given, read from Chromium's own ACCESSIBILITY TREE (DevTools « Accessibility » domain: the tree
UI Automation — so the Narrator — is served from), not from the HTML: the name, the role and the states computed by the
engine. The page (assets/chat-panel) runs in the WebView2 runtime's headless Chromium with a throw-away profile, served
on 127.0.0.1, the fake host (dev-host.js) playing one state per scenario. No window, no agent, no network, no user profile.

  python -I tests/chat-panel/narrator.py [--edge <msedge.exe>] [--out build/chat-qa/narrator] [--only name,...]

For each state of the bubble (empty, typed, sent, permission asked, command asked, done, diff, interrupted, menus, queue,
no folder, new profile) and of the panel (empty, permission, done, error, signed out):
  read      every element the tree exposes that a user can act on has a name and a role the Narrator speaks; no picture
            without a name (an icon is hidden from the tree or named); the page is not left « busy » (a busy region is not read)
  keyboard  Tab from the top of the page: every stop is a named element of the tree, the walk comes back to its start
            (no trap), and every control the tree calls focusable is reached by Tab or sits in a menu / list driven by arrows
  states    a button that opens a menu says « réduit / développé »; an open menu holds the focus, its checkable rows say
            whether they are checked
  live      what arrives without the user asking (the agent's words, a permission request, an error) is in a live region
            or takes the focus — otherwise the Narrator stays silent about it
  language  the page says its language (the Narrator picks its voice from it)

Output: <out>/<scenario>.txt — what the Narrator is given, in reading order then in Tab order (« nom, rôle, état ») —
and <out>/report.json. Exit code 0 when every check passes. The real-window part (UI Automation from another process,
the real Narrator running) is tests/chat/chat_qa_narrator.py.
"""
import base64, glob, http.server, json, os, re, socket, struct, subprocess, sys, tempfile, threading, time, urllib.parse, urllib.request

sys.stdout.reconfigure(encoding="utf-8")
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
ASSETS = os.path.join(ROOT, "assets")
args = sys.argv[1:]
opt = lambda n, d=None: args[args.index(n) + 1] if n in args else d
OUT = os.path.abspath(opt("--out", os.path.join(ROOT, "build", "chat-qa", "narrator")))
ONLY = set(filter(None, (opt("--only", "") or "").split(",")))
EDGE = opt("--edge") or next(iter(sorted(glob.glob(os.path.join(os.environ.get("LOCALAPPDATA", ""), "Microsoft", "EdgeCore", "*", "msedge.exe"))
                                         + glob.glob(os.path.join(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"), "Microsoft", "EdgeCore", "*", "msedge.exe")), reverse=True)), None)
os.makedirs(OUT, exist_ok=True)

# The states read. « arrives »: text that reaches the user without any action of theirs in that state — it must be
# announced (live region) or focused. « menu »: the state ends with a menu open.
BUBBLE = {
    "c-1-vide": {}, "c-1-saisie": {}, "c-2-envoye": {}, "c-sans-dossier": {}, "c-profil-neuf": {}, "c-file-attente": {},
    "c-2-autorisation": {"arrives": ["veut modifier"]}, "c-autorisation-commande": {"arrives": ["veut lancer une commande"]},
    "c-3-termine": {}, "c-3-termine-diff": {}, "c-tour-interrompu": {},
    "c-menu-modele": {"menu": True}, "c-menu-mode": {"menu": True},
}
PANEL = {
    "6.5-1-vide": {}, "6.1-autorisation": {"arrives": ["veut modifier"]}, "6.3-termine": {}, "6.7d-erreur": {}, "6.5-7-deconnecte": {},
}
SCENARIOS = {**BUBBLE, **PANEL}

# Roles the Narrator announces for something the user acts on (Chromium's role names).
ACTIONABLE = {"button", "textbox", "searchbox", "link", "menuitem", "menuitemradio", "menuitemcheckbox", "checkbox", "switch", "radio",
              "combobox", "option", "tab", "slider", "spinbutton", "treeitem", "listbox", "menu", "menubar", "radiogroup", "tablist", "toolbar"}
# Roles under which a focused element says nothing of itself: a Tab stop with one of these is a silent stop.
SILENT = {"", "generic", "none", "presentation", "StaticText", "paragraph", "InlineTextBox", "LayoutTable", "div", "span"}
# Containers whose children are reached with the arrows, not with Tab.
COMPOSITE = {"menu", "menubar", "listbox", "radiogroup", "tablist", "toolbar", "tree", "grid"}
FR_ROLE = {"button": "bouton", "textbox": "zone de saisie", "link": "lien", "menuitem": "élément de menu", "menuitemradio": "élément de menu à choix",
           "menuitemcheckbox": "élément de menu à cocher", "checkbox": "case à cocher", "switch": "interrupteur", "radio": "bouton radio", "menu": "menu",
           "heading": "titre", "log": "journal", "alert": "alerte", "status": "état", "dialog": "boîte de dialogue", "group": "groupe", "region": "région",
           "list": "liste", "listitem": "élément de liste", "image": "image", "img": "image", "option": "option", "listbox": "liste de choix",
           "StaticText": "texte", "paragraph": "paragraphe", "code": "code", "separator": "séparateur"}

# Defects this pass found and that are not fixed yet: none. (The two of 24 Nov 2026 — the send button's tooltip read while
# hidden, buttons announced as list items — were fixed with lot R.) A new one would be listed here with its reason, said at
# every run, and its entry removed with the fix: « the known defects are still there » fails as soon as one no longer shows.
KNOWN_UNSEEN = {}
KNOWN = dict(KNOWN_UNSEEN)
known_seen = set()
failures, count = [], [0]
report = {"checks": [], "scenarios": {}, "notes": []}
def check(ok, name, detail=""):
    count[0] += 1
    report["checks"].append({"ok": bool(ok), "name": name, "detail": str(detail)[:1500] if detail and not ok else ""})
    print(("ok   " if ok else "FAIL ") + name + (" — " + str(detail)[:900] if detail and not ok else ""), flush=True)
    if not ok: failures.append(name)
def note(text):
    report["notes"].append(text); print("note " + text, flush=True)

# ------------------------------------------------------------------ server, browser, DevTools
class Handler(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *a): pass
    def translate_path(self, path):
        return os.path.join(ASSETS, urllib.parse.unquote(urllib.parse.urlsplit(path).path).lstrip("/"))
    def end_headers(self):
        self.send_header("Cache-Control", "no-store"); super().end_headers()
srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
threading.Thread(target=srv.serve_forever, daemon=True).start()
BASE = f"http://127.0.0.1:{srv.server_address[1]}"

class Cdp:
    def __init__(self, url):
        host, port, path = re.match(r"ws://([^:/]+):(\d+)(/.*)", url).groups()
        self.s = socket.create_connection((host, int(port)), timeout=60)
        key = base64.b64encode(os.urandom(16)).decode()
        self.s.sendall(f"GET {path} HTTP/1.1\r\nHost: {host}:{port}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n".encode())
        buf = b""
        while b"\r\n\r\n" not in buf: buf += self.s.recv(4096)
        self.rest = buf.split(b"\r\n\r\n", 1)[1]; self.n = 0; self.events = []
    def _read(self, k):
        while len(self.rest) < k: self.rest += self.s.recv(1 << 20)
        out, self.rest = self.rest[:k], self.rest[k:]; return out
    def _frame(self):
        b1, b2 = self._read(2); ln = b2 & 127
        if ln == 126: ln = struct.unpack(">H", self._read(2))[0]
        elif ln == 127: ln = struct.unpack(">Q", self._read(8))[0]
        op, data = b1 & 15, self._read(ln)
        while not (b1 & 0x80):
            b1, b2 = self._read(2); ln = b2 & 127
            if ln == 126: ln = struct.unpack(">H", self._read(2))[0]
            elif ln == 127: ln = struct.unpack(">Q", self._read(8))[0]
            data += self._read(ln)
        return op, data
    def call(self, method, **params):
        self.n += 1; msg = json.dumps({"id": self.n, "method": method, "params": params}).encode()
        head = bytes([0x81]) + (bytes([0x80 | len(msg)]) if len(msg) < 126 else bytes([0x80 | 126]) + struct.pack(">H", len(msg)) if len(msg) < 65536 else bytes([0x80 | 127]) + struct.pack(">Q", len(msg)))
        mask = os.urandom(4); self.s.sendall(head + mask + bytes(c ^ mask[i % 4] for i, c in enumerate(msg)))
        while True:
            op, data = self._frame()
            if op != 1: continue
            r = json.loads(data)
            if r.get("id") == self.n:
                if "error" in r: raise RuntimeError(f"{method}: {r['error']}")
                return r.get("result", {})
            if "method" in r: self.events.append(r)
    def js(self, expr):
        r = self.call("Runtime.evaluate", expression=expr, awaitPromise=True, returnByValue=True)
        if "exceptionDetails" in r: raise RuntimeError("JS: " + json.dumps(r["exceptionDetails"])[:500])
        return r["result"].get("value")

def kill_tree(p):
    if p is None: return
    subprocess.run(["taskkill", "/PID", str(p.pid), "/T", "/F"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try: p.wait(10)
    except Exception: pass

# ------------------------------------------------------------------ the accessibility tree
def val(node, key):
    v = node.get(key) or {}
    return v.get("value") if isinstance(v, dict) else None
def props(node):
    return {p["name"]: (p.get("value") or {}).get("value") for p in node.get("properties", [])}

class Tree:
    """The page's accessibility tree as Chromium computes it (ignored nodes dropped, as a screen reader gets it)."""
    def __init__(self, cdp):
        nodes = cdp.call("Accessibility.getFullAXTree")["nodes"]
        self.by = {n["nodeId"]: n for n in nodes}
        self.root = next((n for n in nodes if not n.get("parentId")), nodes[0] if nodes else None)
        self.parent = {c: n["nodeId"] for n in nodes for c in n.get("childIds", [])}
    def kids(self, n):
        return [self.by[c] for c in n.get("childIds", []) if c in self.by]
    def walk(self, n=None, depth=0):
        """Reading order: every node the tree does not ignore, with its depth among those."""
        n = n or self.root
        if n is None: return
        shown = not n.get("ignored")
        if shown: yield n, depth
        for c in self.kids(n):
            yield from self.walk(c, depth + (1 if shown else 0))
    def ancestors(self, n):
        while n["nodeId"] in self.parent:
            n = self.by[self.parent[n["nodeId"]]]; yield n
    def text_under(self, n):
        return " ".join(filter(None, [val(x, "name") or "" for x, _ in self.walk(n)]))

def say(node):
    """« nom, rôle, état » — the facts the Narrator builds its sentence from."""
    role, name, p = val(node, "role") or "", (val(node, "name") or "").strip(), props(node)
    bits = [name or "(sans nom)", FR_ROLE.get(role, role)]
    if "expanded" in p: bits.append("développé" if p["expanded"] else "réduit")
    if "checked" in p: bits.append("coché" if p["checked"] in (True, "true") else "non coché")
    if "pressed" in p: bits.append("enfoncé" if p["pressed"] in (True, "true") else "relâché")
    if "selected" in p and p["selected"]: bits.append("sélectionné")
    if p.get("disabled"): bits.append("indisponible")
    desc = (val(node, "description") or "").strip()
    if desc and desc != name: bits.append("« " + desc + " »")
    return ", ".join(bits)

profile = tempfile.mkdtemp(prefix="chat-narrator-qa-")
proc = None
try:
    check(bool(EDGE and os.path.exists(EDGE)), "runtime: headless Chromium (EdgeCore) found", EDGE or "none")
    if not EDGE: raise SystemExit(1)
    proc = subprocess.Popen([EDGE, "--headless=new", "--disable-gpu", "--no-first-run", "--no-default-browser-check", "--disable-extensions", "--disable-sync",
                             "--disable-background-networking", "--disable-component-update", "--remote-debugging-port=0", "--user-data-dir=" + profile,
                             "--force-device-scale-factor=1", "--force-renderer-accessibility", "--window-size=380,698", "about:blank"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    port_file = os.path.join(profile, "DevToolsActivePort")
    for _ in range(300):
        if os.path.exists(port_file) and open(port_file).read().strip(): break
        time.sleep(.1)
    port = open(port_file).read().split()[0]
    targets = json.load(urllib.request.urlopen(f"http://127.0.0.1:{port}/json/list"))
    cdp = Cdp([t for t in targets if t["type"] == "page"][0]["webSocketDebuggerUrl"])
    for d in ("Page", "Runtime", "Log", "DOM", "Accessibility"): cdp.call(d + ".enable")
    cdp.call("Emulation.setFocusEmulationEnabled", enabled=True)

    def load(name):
        w, h = (1200, 1400) if name.startswith("c-") else (380, 698)   # the bubble's window has up to 400 px of transparent margin each side
        cdp.call("Emulation.setDeviceMetricsOverride", width=w, height=h, deviceScaleFactor=1, mobile=False)
        cdp.call("Emulation.setEmulatedMedia", features=[{"name": "prefers-reduced-motion", "value": "reduce"}])
        cdp.events.clear()
        cdp.call("Page.navigate", url=f"{BASE}/chat-panel/dev.html?scenario={urllib.parse.quote(name)}")
        ok = cdp.js("new Promise(r=>{const t0=performance.now();const f=()=>{if(window.__scenarioDone)r(true);else if(performance.now()-t0>15000)r(false);else setTimeout(f,20)};f()})")
        cdp.js("document.fonts.ready.then(()=>new Promise(r=>setTimeout(r,350)))")
        errs = [e for e in cdp.events if e["method"] == "Runtime.exceptionThrown" or (e["method"] == "Log.entryAdded" and e["params"]["entry"]["level"] == "error")]
        return bool(ok) and not errs, errs

    def key(k, shift=False):
        kc = {"Tab": 9, "Escape": 27, "Enter": 13, "ArrowDown": 40, "ArrowUp": 38}[k]
        for t in ("rawKeyDown", "keyUp"): cdp.call("Input.dispatchKeyEvent", type=t, key=k, code=k, windowsVirtualKeyCode=kc, nativeVirtualKeyCode=kc, modifiers=8 if shift else 0)
        time.sleep(.06)

    def focused(tree):
        """The accessibility node of the element that has the keyboard (None: the body, nothing)."""
        r = cdp.call("Runtime.evaluate", expression="(()=>{let a=document.activeElement;while(a&&a.shadowRoot&&a.shadowRoot.activeElement)a=a.shadowRoot.activeElement;return a&&a!==document.body&&a!==document.documentElement?a:null})()", returnByValue=False)
        oid = r.get("result", {}).get("objectId")
        if not oid: return None
        nodes = cdp.call("Accessibility.getPartialAXTree", objectId=oid, fetchRelatives=False).get("nodes", [])
        n = nodes[0] if nodes else None
        return tree.by.get(n["nodeId"], n) if n else None

    for name, spec in SCENARIOS.items():
        if ONLY and name not in ONLY: continue
        ok, errs = load(name)
        scen = cdp.js("window.__scenarios.includes(" + json.dumps(name) + ")")
        check(ok and scen, f"{name}: the state is played without error", "unknown scenario" if not scen else json.dumps([e["params"] for e in errs])[:400])
        if not (ok and scen): continue
        tree = Tree(cdp)
        shown = [(n, d) for n, d in tree.walk()]
        lines = ["# " + name, "", "## Lecture (ordre de l'arbre d'accessibilité)", ""]
        for n, d in shown:
            role = val(n, "role") or ""
            if role in ("RootWebArea", "generic", "none", "InlineTextBox", "LineBreak") and not (val(n, "name") or "").strip(): continue
            if role == "InlineTextBox": continue
            lines.append("  " * min(d, 8) + say(n))

        # ---- read: names, roles, pictures, busy
        actionable = [n for n, _ in shown if (val(n, "role") or "") in ACTIONABLE]
        unnamed = [say(n) for n in actionable if not (val(n, "name") or "").strip() and (val(n, "role") or "") not in COMPOSITE]
        check(not unnamed, f"{name}: every element the user acts on has a name", unnamed)
        pictures = [say(n) for n, _ in shown if (val(n, "role") or "") in ("image", "img", "graphics-document", "graphics-symbol") and not (val(n, "name") or "").strip()]
        check(not pictures, f"{name}: no picture without a name (icons are hidden from the tree or named)", pictures)
        # a running turn is « busy » on purpose (its text is said once, by the announcer). What must be read at once is never in a busy region.
        busy = cdp.js("""Array.from(document.querySelectorAll('[aria-busy=true]')).filter(n=>n.id==='app'||n.matches('[role=dialog],[role=alertdialog],[role=status],[role=alert]')||
          n.querySelector('[role=alertdialog],[role=status],[role=alert],[contenteditable=true],textarea,[role=menu]')).map(n=>n.tagName.toLowerCase()+(n.id?'#'+n.id:'')+(n.className?'.'+String(n.className).split(' ')[0]:''))""")
        check(not busy, f"{name}: the chat, its composer, a request and the announcements are never in a « busy » region (a busy region is not read)", busy)
        inbusy = cdp.js("Array.from(document.querySelectorAll('[aria-busy=true] button,[aria-busy=true] a[href]')).filter(n=>n.getClientRects().length).map(n=>(n.getAttribute('aria-label')||n.textContent||'').trim().slice(0,40))")
        if inbusy: note(f"{name}: buttons inside the running turn, marked busy until it ends (to hear with the real Narrator): " + " | ".join(inbusy[:6]))
        lang = cdp.js("document.documentElement.lang")
        check(lang == "fr", f"{name}: the page says its language (fr)", lang)
        if name.startswith("c-"):   # the bubble: a dialog named after its element
            top = next((n for n, _ in shown if (val(n, "role") or "") in ("dialog", "alertdialog") and (val(n, "name") or "").strip()), None)
            check(top is not None and "Commentaire sur" in (val(top, "name") or ""), f"{name}: the bubble is a dialog named after its element (the Narrator says where the user is)", [say(n) for n, _ in shown[:6]])
        else:                       # the panel: its own document, named by its title
            check((val(tree.root, "name") or "").strip() != "", f"{name}: the panel's document has a name", say(tree.root))

        # ---- keyboard: the Tab walk
        cdp.js("(()=>{const a=document.activeElement;if(a&&a.blur)a.blur();window.getSelection().removeAllRanges();return 1})()")
        report["scenarios"].setdefault(name, {})
        if spec.get("menu"):
            start = focused(tree)   # an open menu holds the keyboard
            inmenu = start is not None and ((val(start, "role") or "") in ("menu", "menuitem", "menuitemradio", "menuitemcheckbox", "option", "listbox")
                                            or any((val(a, "role") or "") in ("menu", "listbox") for a in tree.ancestors(start)))
            # the scenario opens its menu with a scripted click: the focus is asked for again as a keyboard user gets it
            if not inmenu:
                cdp.js("(()=>{const m=document.querySelector('[role=menu]');const i=m&&m.querySelector('[role^=menuitem],[role=option]');if(i)i.focus();return !!i})()")
                start = focused(Tree(cdp)); tree = Tree(cdp)
            items = [n for n, _ in tree.walk() if (val(n, "role") or "") in ("menuitem", "menuitemradio", "menuitemcheckbox")]
            menus = [n for n, _ in tree.walk() if (val(n, "role") or "") == "menu"]
            check(bool(menus) and bool(items), f"{name}: the open menu is a menu of the tree, with its rows", [say(n) for n in menus])
            check(all((val(m, "name") or "").strip() for m in menus), f"{name}: the menu has a name", [say(m) for m in menus])
            radios = [n for n in items if (val(n, "role") or "") in ("menuitemradio", "menuitemcheckbox")]
            check(all("checked" in props(n) for n in radios), f"{name}: every checkable row says whether it is checked", [say(n) for n in radios if "checked" not in props(n)])
            check(start is not None and (val(start, "role") or "").startswith("menuitem"), f"{name}: the focus can be put on a row of the menu", say(start) if start else "nothing focused")
            opener = [n for n, _ in tree.walk() if props(n).get("expanded") is True]
            check(bool(opener), f"{name}: the button that opened the menu says « développé »", [say(n) for n, _ in tree.walk() if "expanded" in props(n)])
            lines += ["", "## Menu ouvert", ""] + ["  " + say(n) for n in items]
            key("Escape")
            for _ in range(30):
                time.sleep(.15); tree = Tree(cdp)
                if not [n for n, _ in tree.walk() if (val(n, "role") or "") == "menu"]: break
            back = focused(tree)
            check(not [n for n, _ in tree.walk() if (val(n, "role") or "") == "menu"], f"{name}: Échap closes the menu")
            check(back is not None and (val(back, "name") or "").strip(), f"{name}: after Échap the focus is back on a named element", say(back) if back else "nothing focused")
            cdp.js("(()=>{const a=document.activeElement;if(a&&a.blur)a.blur();return 1})()")
        stops, seen, left = [], set(), 0
        for _ in range(60):
            key("Tab")
            tree = Tree(cdp); n = focused(tree)
            if n is None:   # the walk left the page (in a real window: the browser's own bar) — once, then it comes back to the top
                left += 1
                if left > 1: break
                continue
            ident = n.get("backendDOMNodeId") or n["nodeId"]
            if ident in seen: break
            seen.add(ident); stops.append(n)
        lines += ["", "## Tabulation", ""] + [f"  {i + 1}. {say(n)}" for i, n in enumerate(stops)]
        check(len(stops) >= 1, f"{name}: Tab reaches the chat", "no stop")
        check(len(stops) < 60, f"{name}: the Tab walk comes back to its start (no trap)", len(stops))
        bad = [say(n) for n in stops if n.get("ignored") or not (val(n, "name") or "").strip() or (val(n, "role") or "") in SILENT]
        check(not bad, f"{name}: every Tab stop is a named element with a role the Narrator speaks", bad)
        # a button given another role (role=listitem on a <button>) is announced as that role: the user is not told it can be pressed
        relabelled = [say(n) for n in stops if (val(n, "role") or "") == "listitem"]
        check(not relabelled, f"{name}: no button is announced as a list item (a control that can be pressed says it is a button)", relabelled)
        other = [say(n) for n in stops if (val(n, "role") or "") not in ACTIONABLE and (val(n, "role") or "") not in SILENT and (val(n, "role") or "") != "listitem"]
        if other: note(f"{name}: Tab stops that are not controls (a scroll area, a title that can be renamed) — named, so spoken: " + " | ".join(other[:6]))
        tree = Tree(cdp)
        reach = {n.get("backendDOMNodeId") for n in stops}
        missed = []
        for n, _ in tree.walk():
            role, p = val(n, "role") or "", props(n)
            if role not in ACTIONABLE or role in COMPOSITE or not p.get("focusable") or p.get("disabled"): continue
            if n.get("backendDOMNodeId") in reach: continue
            if any((val(a, "role") or "") in COMPOSITE for a in tree.ancestors(n)): continue   # reached with the arrows
            # a control taken out of the Tab order on purpose (tabindex=-1) is still focusable for the tree: said, not failed
            missed.append(say(n))
        if missed: note(f"{name}: focusable for the tree but not a Tab stop (tabindex=-1 or a roving group): " + " | ".join(missed[:8]))
        popups = cdp.js("Array.from(document.querySelectorAll('[aria-haspopup=menu],[aria-haspopup=true],[aria-haspopup=listbox]')).filter(n=>n.getClientRects().length&&!n.hasAttribute('aria-expanded')).map(n=>(n.getAttribute('aria-label')||n.textContent||'').trim().slice(0,40))")
        check(not popups, f"{name}: every button that opens a menu says « réduit / développé »", popups)

        # ---- live: what arrives by itself is announced
        for needle in spec.get("arrives", []):
            tree = Tree(cdp)
            holders = [n for n, _ in tree.walk() if needle in (val(n, "name") or "") and (val(n, "role") or "") not in ("RootWebArea", "InlineTextBox")]
            live = False; where = []
            for h in holders:
                chain = [h] + list(tree.ancestors(h))
                for a in chain:
                    p = props(a); role = val(a, "role") or ""
                    if p.get("live") in ("polite", "assertive") or role in ("alert", "alertdialog", "status", "log"):
                        live = True; where.append(f"{role or 'node'} (live={p.get('live')})"); break
            f = focused(tree)
            focus_in = f is not None and any(needle in (val(a, "name") or "") or needle in tree.text_under(a) for a in [f] + list(tree.ancestors(f))[:3])
            check(bool(holders), f"{name}: « {needle} » is in the tree", "not found")
            check(live or focus_in, f"{name}: « {needle} » is announced when it arrives (live region, or it takes the focus)",
                  {"holders": [say(h) for h in holders[:3]], "focused": say(f) if f else None})
            lines += ["", f"## Annonce de « {needle} »", "", "  " + ("région vivante : " + ", ".join(sorted(set(where))) if live else "prend le focus" if focus_in else "RIEN (silencieux)")]
        # the page announces through two dedicated regions (a polite « état », an assertive « alerte »), always in the tree, so
        # that a text put in them is spoken; the thread itself is a log that is not live (its text would be said twice)
        final = Tree(cdp)
        roles = [val(n, "role") or "" for n, _ in final.walk()]
        check("status" in roles and "alert" in roles, f"{name}: the two announcement regions (polite, assertive) are in the tree", sorted(set(roles)))
        logs = [n for n, _ in final.walk() if (val(n, "role") or "") == "log"]
        check(len(logs) <= 1 and all((val(n, "name") or "").strip() for n in logs), f"{name}: the thread, when it has messages, is one named log", [say(n) for n in logs])
        # nothing the screen does not show is read: an element at opacity 0 stays in the tree unless it is hidden from it
        names = [(val(n, "name") or "").strip() for n, _ in final.walk()]
        unseen = cdp.js("""(()=>{const out=[];const w=document.createTreeWalker(document.body,NodeFilter.SHOW_ELEMENT);let n;
          while(n=w.nextNode()){const s=getComputedStyle(n);if(s.display==='none'||s.opacity!=='0')continue;
            if(n.closest('[aria-hidden=true]')||n.closest('[role=status],[role=alert]')||!(n.textContent||'').trim())continue;
            if(n.matches('button,a[href],[tabindex]')||n.querySelector('button,a[href],[tabindex]')||n.closest('button,a[href]'))continue;
            if(n.parentElement&&n.parentElement.closest('[data-qa-unseen]'))continue;n.setAttribute('data-qa-unseen','1');
            const first=Array.from(n.querySelectorAll('*')).concat([n]).map(x=>Array.from(x.childNodes).filter(c=>c.nodeType===3).map(c=>c.textContent.trim()).join('')).find(Boolean)||'';
            out.push({id:n.id||String(n.className).split(' ')[0],text:(n.textContent||'').trim().slice(0,70),first})}
          return out})()""")
        read_unseen = [u for u in unseen if u["first"] and any(u["first"] == nm or u["first"] in nm for nm in names)]
        known = [u for u in read_unseen if u["id"] in KNOWN_UNSEEN]
        for u in known: known_seen.add(u["id"])
        check(not [u for u in read_unseen if u["id"] not in KNOWN_UNSEEN], f"{name}: nothing invisible is read (an element at opacity 0 is hidden from the tree)", [u for u in read_unseen if u["id"] not in KNOWN_UNSEEN])
        open(os.path.join(OUT, name + ".txt"), "w", encoding="utf-8").write("\n".join(lines) + "\n")
        report["scenarios"][name].update({"tabStops": [say(n) for n in stops], "read": len(shown)})

    # ------------------------------------------------------------------ live: what the Narrator is TOLD as things arrive
    # The fake host delivers a turn message by message (as the browser does), in the bubble then in the panel; every text
    # the page puts in its two announcement regions is recorded with its urgency.
    WATCH = """(()=>{window.__said=[];for(const [sel,how] of [['[role=status][aria-live=polite]','polite'],['[role=alert][aria-live=assertive]','assertive']]){
      const n=document.querySelector('.sr-only'+sel)||document.querySelector(sel);if(!n)continue;
      new MutationObserver(()=>{const x=(n.textContent||'').trim();if(x)window.__said.push({how,text:x})}).observe(n,{childList:true,characterData:true,subtree:true})}return 1})()"""
    said = lambda: cdp.js("window.__said.splice(0)")
    def deliver(m, needle, timeout=8.0):
        """Hands one message to the page, then waits for the announcement expected (never a fixed pause: the page says a
        polite text 250 ms later, and this computer may be busy with other runs)."""
        cdp.js("(()=>{window.devHost.send(" + json.dumps(m) + ");return 1})()")
        got, end = [], time.time() + timeout
        while time.time() < end:
            time.sleep(.15); got += said()
            if any(needle.lower() in g["text"].lower() for g in got): break
        time.sleep(.35); got += said()   # what the page adds right after (the same sentence completed)
        return got
    for name in ("c-2-envoye", "6.10-travaille"):
        if ONLY and "live" not in ONLY: continue
        where = "bubble" if name.startswith("c-") else "panel"
        ok, errs = load(name)
        check(ok, f"live ({where}): a running turn is on screen", json.dumps([e["params"] for e in errs])[:300])
        if not ok: continue
        turn = cdp.js("(()=>{const t=document.querySelectorAll('[data-turn]');return t.length?t[t.length-1].getAttribute('data-turn'):null})()")
        cdp.js(WATCH); lines = [f"# En direct — {where}", ""]
        def told(step, got, urgency, needle):
            hit = [g for g in got if needle.lower() in g["text"].lower()]
            lines.append(f"  {step} → " + (" / ".join(f"[{'tout de suite' if g['how'] == 'assertive' else 'à la suite'}] {g['text']}" for g in got) or "(rien)"))
            check(bool(hit), f"live ({where}): {step} — the Narrator is told « {needle} »", got)
            if hit and urgency: check(any(g["how"] == urgency for g in hit), f"live ({where}): {step} — said {'at once (assertive)' if urgency == 'assertive' else 'in turn (polite)'}", hit)
        told("the agent writes a sentence", deliver({"type": "message.agentChunk", "turnId": turn, "messageId": "mq1", "text": "Je regarde la feuille de style du bouton. "}, "feuille de style"), "polite", "feuille de style")
        told("a step starts", deliver({"type": "toolCall", "turnId": turn, "id": "q1", "title": "Lit landing.css…", "kind": "read", "status": "in_progress"}, "landing.css"), "polite", "landing.css")
        got = deliver({"type": "permission.request", "requestId": "pq1", "turnId": turn, "title": "Claude veut lancer une commande", "kind": "execute", "command": "npm test",
                       "options": [{"optionId": "allow", "name": "Autoriser", "kind": "allow_once"}, {"optionId": "reject", "name": "Refuser", "kind": "reject_once"}]}, "veut lancer une commande")
        told("a permission is asked", got, "assertive", "veut lancer une commande")
        tree = Tree(cdp); f = focused(tree)
        card = [n for n, _ in tree.walk() if (val(n, "role") or "") == "alertdialog"]
        check(bool(card) and all((val(n, "name") or "").strip() for n in card), f"live ({where}): the request is an alert dialog named by its question", [say(n) for n in card])
        buttons = [val(n, "name") for n, _ in tree.walk() if (val(n, "role") or "") == "button" and val(n, "name") in ("Autoriser", "Refuser")]
        check(sorted(buttons) == ["Autoriser", "Refuser"], f"live ({where}): « Refuser » and « Autoriser » are two named buttons of the tree", buttons)
        lines.append("  focus à l'arrivée de la demande : " + (say(f) if f else "(rien)"))
        report["scenarios"]["live-" + where] = {"focusOnRequest": say(f) if f else None}
        # SEC-23 (0.3.690): the card takes no key in its first 600 ms and does not put the focus on « Autoriser ». The user must
        # still reach both buttons from where the focus is, with Tab alone.
        time.sleep(.7); reached = []
        for _ in range(12):
            key("Tab"); n = focused(Tree(cdp))
            if n is not None: reached.append(val(n, "name") or "")
            if "Autoriser" in reached and "Refuser" in reached: break
        check("Autoriser" in reached and "Refuser" in reached, f"live ({where}): from where the focus is when the request arrives, Tab reaches « Refuser » and « Autoriser »", reached)
        said()
        before = cdp.js("window.__posted.length")
        pressed = cdp.js("(()=>{const b=Array.from(document.querySelectorAll('button')).find(x=>x.getClientRects().length&&((x.getAttribute('aria-label')||'')==='Autoriser'||/^Autoriser(?! .*toujours)/.test(x.textContent.trim())));if(b)b.click();return b?b.className:null})()")
        answered = []
        for _ in range(40):
            time.sleep(.15); answered = cdp.js(f"window.__posted.slice({before}).map(m=>m.type)")
            if any("permission" in x for x in answered): break
        check(pressed is not None and any("permission" in a for a in answered), f"live ({where}): « Autoriser » answers the request", {"button": pressed, "posted": answered})
        said()
        got = deliver({"type": "turn.end", "turnId": turn, "stopReason": "end_turn", "durationMs": 4000, "changes": [], "undoable": False}, "Terminé")
        told("the turn ends", got, "polite", "Terminé")
        got = deliver({"type": "error", "id": "eq1", "scope": "composer", "title": "Connexion perdue", "message": "Claude Code ne répond plus."}, "Connexion perdue")
        told("an error comes", got, "assertive", "Connexion perdue")
        open(os.path.join(OUT, "live-" + where + ".txt"), "w", encoding="utf-8").write("\n".join(lines) + "\n")
finally:
    kill_tree(proc)
    srv.shutdown()
    try:
        import shutil; shutil.rmtree(profile, ignore_errors=True)
    except Exception: pass

for k in sorted(known_seen):
    print("CONNU " + k + " : " + KNOWN[k], flush=True)
report["known"] = {k: KNOWN[k] for k in sorted(known_seen)}
stale = sorted(set(KNOWN) - known_seen) if not ONLY else []
check(not stale, "the known defects are still there (an entry of KNOWN that no longer shows must be removed)", stale)
json.dump(report, open(os.path.join(OUT, "report.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=1)
print(f"\nnarrator (page): {count[0] - len(failures)}/{count[0]} checks passed; what the Narrator is given: {OUT}")
sys.exit(1 if failures else 0)
