// Fake host for QA only (never shipped: the build copies index.html, panel.css, panel.js,
// markdown.js and icons.js, not this file nor dev.html). It stands in for chrome.webview and
// replays one scenario per Paper board: dev.html?scenario=6.1-autorisation, etc.
"use strict";
(function () {
  const listeners = [];
  const posted = (window.__posted = []);
  window.__scenarioDone = false;
  window.__scenario = {};
  let bubbleOn = false, curTurn = null, lastLay = {}, waitingAck = false;
  function send(m) {
    const msg = JSON.parse(JSON.stringify(Object.assign({ v: 1 }, m)));
    if (msg.type === "layout") {   // the fake host's « window »: sized from bubble.size while in bubble layout
      bubbleOn = msg.mode === "bubble";
      lastLay = Object.assign({}, lastLay, msg);
      if (bubbleOn && msg.open !== false) { waitingAck = true; window.__shownAt = 0; window.__region = null; }   // R18: shown at the page's acknowledgement
      if (!bubbleOn) { document.documentElement.style.width = ""; document.documentElement.style.height = ""; }
    }
    if (msg.type === "turn.start") curTurn = msg.turnId;
    if (msg.type === "agents.setup") window.__taLastMsg = msg;   // QA (sauts c10): the block as last sent
    if (msg.type === "thread.reset") { curTurn = null; for (const it of msg.items || []) if (it.type === "turn.start") curTurn = it.turnId; }
    for (const f of listeners) f({ data: msg });
  }
  window.chrome = window.chrome || {};
  window.chrome.webview = {
    postMessage(m) { posted.push(m); setTimeout(() => onPanel(m), 0); },
    addEventListener(t, f) { if (t === "message") listeners.push(f); },
    removeEventListener() {},
  };
  window.devHost = { send };

  // ------------------------------------------------------------------ fixtures
  const today = (hh, mm) => { const d = new Date(); d.setHours(hh, mm, 0, 0); return d.toISOString(); };
  const ago = (ms) => new Date(Date.now() - ms).toISOString();
  const EL = { id: "el-btn", label: "button.btn-primary", kind: "button", selector: "main form > button.btn-primary", source: "Checkout.tsx:42", hint: "Payer 48,00 €", text: "Payer 48,00 €" };
  const EL2 = { id: "el-badge", label: "span.badge", kind: "text", selector: "span.badge", hint: "Code promo" };
  const CLAUDE = { id: "claude-code", name: "Claude Code", icon: "claude", status: "ready", detail: "Installé",
    models: [{ id: "opus", label: "Opus 5.5" }, { id: "sonnet", label: "Sonnet 5.5", isDefault: true }, { id: "haiku", label: "Haiku 5.5" }] };
  const CODEX = { id: "codex", name: "Codex", icon: "codex", status: "ready", detail: "Installé",
    models: [{ id: "sol", label: "6.1 Sol" }, { id: "terra", label: "6.1 Terra" }, { id: "luna", label: "6.1 Luna" }] };
  const BASE = {
    site: { origin: "http://127.0.0.1:5173", label: "127.0.0.1:5173", local: true },
    folder: { path: "C:\\Users\\val\\projets\\boutique", display: "C:\\Users\\…\\projets\\boutique", name: "boutique" },
    folderSuggestion: null,
    agents: [CLAUDE, CODEX], agentId: "claude-code", model: "sonnet",
    efforts: [{ id: "low", label: "Faible" }, { id: "medium", label: "Moyen" }, { id: "high", label: "Élevé" }, { id: "xhigh", label: "X-Élevé" }, { id: "max", label: "Max" }],
    effort: "high",
    // B 1.9: as the host sends them (Paper 14RK-0 order); the adapter's « bypass » mode never reaches the panel
    modes: [{ id: "acceptEdits", label: "Accept edits", description: "Automatically accept all file edits", kind: "edits" },
            { id: "auto", label: "Auto", description: "Claude handles permission decisions", kind: "auto" },
            { id: "default", label: "Demander", description: "Propose chaque modification.", kind: "ask" },
            { id: "plan", label: "Planifier", description: "Propose un plan, ne touche à aucun fichier.", kind: "plan" }],
    mode: "default", conversation: null, running: false,
    suggestions: [{ id: "mobile", label: "Vérifier cette page sur mobile" }, { id: "contrast", label: "Trouver les textes trop peu contrastés" }],
    capabilities: { image: true, steering: true, commands: true }, disabledReason: null,
  };
  const st = (over) => Object.assign({ type: "state" }, JSON.parse(JSON.stringify(BASE)), over || {});
  const ASK = "Aligne-le à droite, et en pleine largeur sur mobile comparé à button.btn-primary dans le canvas";
  const DIFF = { path: "checkout.css", added: 6, removed: 2, lines: [{ op: "-", text: "width: 240px;" }, { op: "+", text: "margin-left: auto;" }, { op: "+", text: "width: 100%;  /* sous 640 px */" }] };
  const CHANGES = [{ path: "src/styles/checkout.css", status: "modified", added: 6, removed: 2, diff: { path: "src/styles/checkout.css", added: 6, removed: 2, lines: [{ op: "@", text: "@@ .btn-primary @@" }, { op: "-", text: "  width: 240px;" }, { op: "+", text: "  margin-left: auto;" }, { op: " ", text: "}" }, { op: "+", text: "@media (max-width: 640px) {" }, { op: "+", text: "  .btn-primary { width: 100%; }" }, { op: "+", text: "}" }] } }];
  // Three files for the « Voir les changements » view: long unchanged runs fold, line numbers come from @@ headers.
  const CSS_CTX = Array.from({ length: 14 }, (_, i) => ({ op: " ", text: ["  font-size: 16px;", "  line-height: 24px;", "  color: var(--ink);", "  padding: 12px 16px;", "  border-radius: 8px;", "  gap: 8px;", "  display: flex;"][i % 7] }));
  const FULL_DIFFS = [
    { path: "src/styles/checkout.css", added: 6, removed: 2, lines: [{ op: "@", text: "@@ -18,24 +18,28 @@ .checkout" }, { op: " ", text: ".checkout {" }].concat(CSS_CTX.slice(0, 9), [
      { op: " ", text: "}" }, { op: " ", text: ".btn-primary {" }, { op: "-", text: "  width: 240px;" }, { op: "-", text: "  margin-left: 0;" }, { op: "+", text: "  margin-left: auto;" },
      { op: " ", text: "  height: 44px;" }, { op: " ", text: "}" }], CSS_CTX.slice(0, 8), [
      { op: "+", text: "@media (max-width: 640px) {" }, { op: "+", text: "  .btn-primary { width: 100%; }" }, { op: "+", text: "}" }, { op: "+", text: "" }, { op: "+", text: "/* bouton pleine largeur sous 640 px */" }]) },
    { path: "src/pages/Checkout.tsx", added: 3, removed: 1, lines: [{ op: "@", text: "@@ -40,7 +40,9 @@ export function Checkout()" }, { op: " ", text: "  return (" }, { op: " ", text: "    <form className=\"checkout\">" },
      { op: "-", text: "      <button className=\"btn-primary\">Payer</button>" }, { op: "+", text: "      <button className=\"btn-primary\" type=\"submit\">" }, { op: "+", text: "        Payer {total}" }, { op: "+", text: "      </button>" },
      { op: " ", text: "    </form>" }, { op: " ", text: "  );" }, { op: " ", text: "}" }] },
    { path: "src/styles/pay-button.css", added: 4, removed: 0, lines: [{ op: "@", text: "@@ -0,0 +1,4 @@" }, { op: "+", text: ".pay-button {" }, { op: "+", text: "  font-weight: 500;" }, { op: "+", text: "  letter-spacing: -0.01em;" }, { op: "+", text: "}" }] },
  ];
  const CHANGES3 = [
    { path: "src/styles/checkout.css", status: "modified", added: 6, removed: 2, diff: FULL_DIFFS[0] },
    { path: "src/pages/Checkout.tsx", status: "modified", added: 3, removed: 1 },
    { path: "src/styles/pay-button.css", status: "created", added: 4, removed: 0 },
  ];
  const conv = (title, extra) => ({ conversation: Object.assign({ id: "c1", title }, extra || {}) });

  function thumbPng() {
    const c = document.createElement("canvas"); c.width = 80; c.height = 52;
    const g = c.getContext("2d"); g.fillStyle = "#F4F4F3"; g.fillRect(0, 0, 80, 52); g.fillStyle = "#1C1C1C"; g.fillRect(16, 20, 48, 12);
    return c.toDataURL("image/png");
  }
  function userMsg(id, text, at, els) { return { type: "message.user", id, text, at: at || today(15, 34), elements: els || [EL] }; }
  function doneTurn(id, opts) {
    const o = Object.assign({ text: "Le bouton a une largeur fixe de 240 px. Je le passe à droite sur grand écran et en pleine largeur sous 640 px.", end: "C'est fait. La page s'est rechargée ; l'annotation est marquée « terminée ».", model: "Sonnet 5.5", ms: 18000 }, opts || {});
    const items = [{ type: "turn.start", turnId: id, model: o.model, effort: "Élevé", agentId: "claude-code", at: today(15, 34) }];
    if (o.thought) items.push({ type: "thought", turnId: id, id: id + "-th", text: "Je regarde la règle CSS du bouton et le point de rupture mobile.", done: true, durationMs: o.thought });
    items.push({ type: "message.agentChunk", turnId: id, messageId: id + "-m1", text: o.text });
    items.push({ type: "toolCall", turnId: id, id: id + "-r1", title: "A lu Checkout.tsx", kind: "read", status: "completed", locations: [{ path: "src/pages/Checkout.tsx" }] });
    items.push({ type: "toolCall", turnId: id, id: id + "-r2", title: "A lu checkout.css", kind: "read", status: "completed", locations: [{ path: "src/styles/checkout.css" }] });
    if (!o.noEdit) items.push({ type: "toolCall", turnId: id, id: id + "-e1", title: "A modifié checkout.css", kind: "edit", status: "completed", locations: [{ path: "src/styles/checkout.css" }] });
    if (o.end) items.push({ type: "message.agentChunk", turnId: id, messageId: id + "-m2", text: o.end });
    items.push({ type: "turn.end", turnId: id, stopReason: "end_turn", durationMs: o.ms, changes: o.noEdit ? [] : o.changes || CHANGES, checkpointId: "cp-" + id, undoable: true });
    return items;
  }
  const typeIn = (text) => () => { const c = document.querySelector(".cin"); c.focus(); document.execCommand("insertText", false, text); };
  const click = (sel) => () => { const n = document.querySelector(sel); if (n) n.click(); };
  const wait = (ms) => () => new Promise((r) => setTimeout(r, ms));
  // drags the diff's resize handle by (dx, dy) screen px (R40)
  const dragGrip = (dx, dy) => () => new Promise((r) => {
    const g = document.querySelector(".b-grip"); if (!g) { r(); return; }
    const ev = (t, x, y) => g.dispatchEvent(new PointerEvent(t, { bubbles: true, pointerId: 7, button: 0, buttons: t === "pointerup" ? 0 : 1, screenX: x, screenY: y, pointerType: "mouse" }));
    ev("pointerdown", 500, 500);
    requestAnimationFrame(() => { ev("pointermove", 500 + dx / 2, 500 + dy / 2); requestAnimationFrame(() => { ev("pointermove", 500 + dx, 500 + dy); requestAnimationFrame(() => { ev("pointerup", 500 + dx, 500 + dy); r(); }); }); });
  });
  const blur = () => document.activeElement && document.activeElement.blur();

  // Comment-mode bubble (B 1.8, Paper row « Mode Commentaire »): the same thread drawn in a 305 px bubble.
  const LAY = (over) => Object.assign({ type: "layout", mode: "bubble", maxWidth: 305, maxHeight: 520, side: "right", element: "button.btn-primary" }, over || {});
  const CASK = "Fais en sorte que le bouton prenne toute la largeur du form";
  const CTEXT = "Le bouton a une largeur fixe de 240 px. Je le passe à droite sur grand écran et en pleine largeur sous 640 px.";
  const CEND = "C'est fait. La page s'est rechargée ; l'annotation est marquée « terminée ».";
  const C_DIFF = Object.assign({}, DIFF, { path: "src/styles/checkout.css" });
  const cUser = () => ({ type: "message.user", id: "u1", text: CASK, at: today(15, 34), elements: [] });
  const cStart = () => ({ type: "turn.start", turnId: "t1", model: "Sonnet 5.5", effort: "Élevé", agentId: "claude-code", at: ago(12000) });
  const cSteps = (running) => [
    { type: "toolCall", turnId: "t1", id: "r1", title: "A lu index.html", kind: "read", status: "completed", locations: [{ path: "index.html" }] },
    { type: "toolCall", turnId: "t1", id: "r2", title: "A lu Checkout.tsx", kind: "read", status: "completed", locations: [{ path: "src/pages/Checkout.tsx" }] },
    { type: "toolCall", turnId: "t1", id: "r3", title: "A pris en charge l'annotation « Bouton de paiement »", kind: "other", status: "completed", annotationTool: "claim", summary: { verb: "a pris en charge", object: "l'annotation « Bouton de paiement »" } },
    { type: "toolCall", turnId: "t1", id: "r4", title: running ? "Lit checkout.css…" : "A lu checkout.css", kind: "read", status: running ? "in_progress" : "completed", locations: [{ path: "src/styles/checkout.css" }] }];
  // R43: the agent's words after its steps — the latest text of a turn in progress is its answer so far (a card, as on 1B30-0)
  const cRunning = () => [cUser(), cStart()].concat(cSteps(true), [{ type: "message.agentChunk", turnId: "t1", messageId: "m1", text: CTEXT }]);
  const cRun = (lay) => [LAY(lay), st(Object.assign({ running: true }, conv("Bouton de paiement", { running: true }))), { type: "thread.reset", conversationId: "c1", items: cRunning() }];
  const cDoneItems = (changes) => [cUser(), cStart()].concat(cSteps(false), [
    { type: "toolCall", turnId: "t1", id: "e1", title: "A modifié checkout.css", kind: "edit", status: "completed", locations: [{ path: "src/styles/checkout.css" }] },
    { type: "toolCall", turnId: "t1", id: "x1", title: "A lancé npm run build", kind: "execute", status: "completed" },
    { type: "message.agentChunk", turnId: "t1", messageId: "m2", text: CEND },
    { type: "turn.end", turnId: "t1", stopReason: "end_turn", durationMs: 18000, changes: changes || [{ path: "src/styles/checkout.css", status: "modified", added: 6, removed: 2, diff: C_DIFF }], checkpointId: "cp-t1", undoable: true }]);
  const cDone = (lay, changes) => [LAY(lay), st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: cDoneItems(changes) }];
  const C_PERM = { type: "permission.request", requestId: "p1", turnId: "t1", title: "Claude veut modifier checkout.css", kind: "edit", diff: DIFF,
    options: [{ optionId: "allow", name: "Autoriser", kind: "allow_once" }, { optionId: "always", name: "Toujours autoriser", kind: "allow_always" }, { optionId: "reject", name: "Refuser", kind: "reject_once" }] };
  const cError = (lay) => [LAY(lay), st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [cUser(), cStart(),
    { type: "message.agentChunk", turnId: "t1", messageId: "m1", text: CTEXT }, { type: "turn.end", turnId: "t1", stopReason: "error", durationMs: 18000 },
    { type: "error", id: "e1", scope: "thread", turnId: "t1", title: "Les serveurs de Claude étaient surchargés", detail: "Erreur 529 · overloaded_error",
      message: "La réponse s'est arrêtée au bout de 18 s, avant toute modification : aucun fichier n'a été changé. « Réessayer » relance la même demande.", actions: [{ id: "retry", label: "Réessayer" }] }] }];
  const RAW_STEPS = () => [
    { type: "toolCall", turnId: "t1", id: "b1", title: "Read index.html", kind: "read", status: "completed", locations: [{ path: "C:\\site\\index.html" }] },
    { type: "toolCall", turnId: "t1", id: "b2", title: "A pris en charge l'annotation « Bouton de paiement »", kind: "other", status: "completed", annotationTool: "claim", summary: { verb: "a pris en charge", object: "l'annotation « Bouton de paiement »" } },
    { type: "toolCall", turnId: "t1", id: "b3", title: "`npm run build`", kind: "execute", status: "completed" },
    { type: "toolCall", turnId: "t1", id: "b4", title: "Edit styles\\landing.css", kind: "edit", status: "in_progress" }];
  const C_SCENARIOS = {
    "c-1-saisie": [LAY(), st(), { type: "thread.reset", conversationId: "new", items: [] }, typeIn(CASK), blur],
    "c-1-vide": [LAY(), st(), { type: "thread.reset", conversationId: "new", items: [] }],
    // fix 0.3.690: a new profile — no saved lists, the agent still being prepared: the button names the fallback model
    "c-profil-neuf": [LAY(), st({ agents: [{ id: "claude", name: "Claude Code", icon: "claude", status: "preparing", detail: "Préparation de Claude…", progress: 0 }], agentId: "claude", model: null, efforts: [], effort: null }), { type: "thread.reset", conversationId: "new", items: [] }],
    "profil-neuf": [st({ agents: [{ id: "claude", name: "Claude Code", icon: "claude", status: "ready" }], agentId: "claude", model: null, efforts: [], effort: null }), { type: "thread.reset", conversationId: "new", items: [] }],
    "c-2-envoye": cRun(),
    "c-2-envoye-max": cRun({ maxHeight: 200 }),   // sauts c1: a request arriving in a bubble at its maximum height
    "c-2.1-survol": cRun(),
    "c-2.1-arrete": [LAY(), st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: cRunning().concat([{ type: "turn.end", turnId: "t1", stopReason: "cancelled", durationMs: 9000 }]) }],
    "c-2-autorisation": cRun({ maxHeight: 303 }).concat([C_PERM, wait(60)]),   // Paper 1ANU-0 (card 26HS-0, 24 Nov 2026): « Auto. » drawn off
    "c-2-autorisation-diff": cRun({ maxHeight: 303 }).concat([C_PERM, wait(60), click(".bperm .always"), click(".bperm-file"), wait(60)]),
    "c-2.2b-erreur": cError(),
    "c-2.2b-erreur-details": cError().concat([click(".bt-more"), wait(30)]),
    "c-3-termine": cDone(),
    // cv5 R40: the diff opens at the bubble's size (279); the board 19IO-0 shows it 303 tall — the handle gives the 24 px
    "c-3-termine-diff": cDone({ maxHeight: 303 }).concat([click(".bt-bar-main"), wait(80), dragGrip(0, 24), wait(80)]),
    "c-3-historique": cDone(),
    // what the boards do not draw: taller room, several files, a command, the queue between elements, menus, no folder
    "c-autorisation-grande": cRun().concat([C_PERM, wait(60)]),
    "c-diff-plusieurs-fichiers": cDone({ maxHeight: 420 }, CHANGES3).concat([click(".bt-bar-main"), wait(80)]),
    "c-autorisation-commande": cRun().concat([{ type: "permission.request", requestId: "p2", turnId: "t1", title: "Claude veut lancer une commande", kind: "execute", command: "npm test -- --run checkout",
      options: [{ optionId: "allow", name: "Autoriser", kind: "allow_once" }, { optionId: "reject", name: "Refuser", kind: "reject_once" }] }, wait(60), click(".bperm-file"), wait(60)]),
    "c-file-attente": [LAY({ element: "h1.title" }), st(), { type: "thread.reset", conversationId: "new", items: [] },
      { type: "queue", items: [{ id: "q1", text: "Mets ce titre en gras", after: "button.btn-primary" }] }],
    "c-menu-modele": [LAY(), st(), { type: "thread.reset", conversationId: "new", items: [] }, wait(30), click(".model .m"), wait(60)],
    "c-menu-mode": cDone().concat([wait(30), click(".tb.mode"), wait(60)]),
    "c-menu-au-dessus": [LAY({ side: "above" }), st(), { type: "thread.reset", conversationId: "new", items: [] }, wait(30), click(".tb.mode"), wait(60)],
    // #129: no provider said its models yet (new profile, agent not started): the button shows « Opus 5.5 · Moyen »
    "c-menu-modele-inconnu": [LAY(), st({ agents: [Object.assign({}, CLAUDE, { models: [] }), Object.assign({}, CODEX, { models: [] })], model: null, efforts: [], effort: null }),
      { type: "thread.reset", conversationId: "new", items: [] }, wait(30), click(".model .m"), wait(60)],
    "c-fil-long": [LAY({ maxHeight: 360 }), st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: cDoneItems().concat([
      { type: "message.user", id: "u2", text: "Et garde 16 px de marge sur tablette.", at: today(15, 40), elements: [] },
      { type: "turn.start", turnId: "t2", model: "Sonnet 5.5", effort: "Élevé", agentId: "claude-code", at: today(15, 40) },
      { type: "message.agentChunk", turnId: "t2", messageId: "m3", text: "C'est ajouté : entre 640 et 1024 px, le bouton garde **16 px** de marge de chaque côté.\n\n- `checkout.css` : une règle de plus\n- rien d'autre n'a changé" },
      { type: "turn.end", turnId: "t2", stopReason: "end_turn", durationMs: 7000 }]) }],
    // #129 / #130: the bubble flipped above its element (growing up) at its maximum height, its thread scrolled: the model menu
    "c-menu-modele-fil-long": [LAY({ maxHeight: 360, side: "above" }), st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: cDoneItems().concat([
      { type: "message.user", id: "u2", text: "Et garde 16 px de marge sur tablette.", at: today(15, 40), elements: [] },
      { type: "turn.start", turnId: "t2", model: "Sonnet 5.5", effort: "Élevé", agentId: "claude-code", at: today(15, 40) },
      { type: "message.agentChunk", turnId: "t2", messageId: "m3", text: "C'est ajouté : entre 640 et 1024 px, le bouton garde **16 px** de marge de chaque côté.\n\n- `checkout.css` : une règle de plus\n- rien d'autre n'a changé" },
      { type: "turn.end", turnId: "t2", stopReason: "end_turn", durationMs: 7000 }]) }, wait(30), click(".model .m"), wait(80)],
    "c-sans-dossier": [LAY(), st({ folder: null }), { type: "thread.reset", conversationId: "new", items: [] }],
    // B 1.9 — R8: before the agent's first words; R7: the user's message with its element; R3: menus outside the
    // bubble, with a host that cannot give the room above (screen edge); R5: « + » with a folder found for sure or not
    // R9: the bubble closed and opened again during a request: thread.reset, then the host sends the waiting request again
    "c-autorisation-reouverte": cRun({ maxHeight: 303 }).concat([C_PERM, wait(60), LAY({ maxHeight: 303 }), st(Object.assign({ running: true }, conv("Bouton de paiement", { running: true }))),
      { type: "thread.reset", conversationId: "c1", items: cRunning() }, C_PERM, { type: "focus", target: "composer" }, wait(60), C_PERM, wait(30)]),
    // D4 (audit): the agent's raw titles (real Claude Code) — the page says them in French, file name alone
    "c-etapes-brutes": [LAY(), st(Object.assign({ running: true }, conv("Bouton de paiement", { running: true }))), { type: "thread.reset", conversationId: "c1", items: [cUser(), cStart(),
      { type: "message.agentChunk", turnId: "t1", messageId: "m1", text: CTEXT }].concat(RAW_STEPS()) }],
    // cv3: R20 (320 px), R13 (no model chosen yet: the agent's default), R17 (several agent messages, with and without a bar)
    "c-largeur-320": [LAY({ maxWidth: 320 }), st(), { type: "thread.reset", conversationId: "new", items: [] }],
    "c-modele-inconnu": [LAY({ maxWidth: 320 }), st({ model: null, agents: [CLAUDE, Object.assign({}, CODEX, { models: [] })] }), { type: "thread.reset", conversationId: "new", items: [] }],
    "c-messages-multiples": [LAY({ maxWidth: 320 }), st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [cUser(), cStart(),
      { type: "toolCall", turnId: "t1", id: "e1", title: "A modifié checkout.css", kind: "edit", status: "completed", locations: [{ path: "src/styles/checkout.css" }] },
      { type: "message.agentChunk", turnId: "t1", messageId: "m1", text: CTEXT },
      
      { type: "message.agentChunk", turnId: "t1", messageId: "m2", text: CEND },
      { type: "turn.end", turnId: "t1", stopReason: "end_turn", durationMs: 18000, changes: [{ path: "src/styles/checkout.css", status: "modified", added: 6, removed: 2, diff: C_DIFF }] }] }],
    // Paper 1AWI-0 as updated by the user (two agent messages, 1AZV-0), at Paper's 305 px — compared value by value
    "c-3-termine-v3": [LAY(), st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [cUser(), cStart()].concat(cSteps(false), [
      { type: "toolCall", turnId: "t1", id: "e1", title: "A modifié checkout.css", kind: "edit", status: "completed", locations: [{ path: "src/styles/checkout.css" }] },
      { type: "message.agentChunk", turnId: "t1", messageId: "m1", text: CTEXT },
      
      { type: "message.agentChunk", turnId: "t1", messageId: "m2", text: CEND },
      { type: "turn.end", turnId: "t1", stopReason: "end_turn", durationMs: 18000, changes: [{ path: "src/styles/checkout.css", status: "modified", added: 6, removed: 2, diff: C_DIFF }] }]) }],
    // cv4 R35: words and a chip in the panel, then two elements' bubbles, then back to A, then back to the panel
    "brouillons": [st(), { type: "thread.reset", conversationId: "new", items: [] },
      () => send({ type: "element.attached", element: Object.assign({}, EL, { id: "el-hero", label: "div.hero-visual", kind: "block" }) }), typeIn("Pour le panneau"),
      LAY({ element: "div.plans" }), st(), { type: "thread.reset", conversationId: "new", items: [] }, wait(20),
      () => { window.__drafts = { bubbleA: document.querySelector(".cin").textContent, chipsInBubble: document.querySelectorAll(".cin .chip").length }; },
      () => send({ type: "element.attached", element: Object.assign({}, EL, { id: "el-x", label: "div.x" }) }), typeIn("Texte pour A"),
      LAY({ element: "div.hero" }), { type: "thread.reset", conversationId: "new", items: [] }, wait(20),
      () => { window.__drafts.bubbleB = document.querySelector(".cin").textContent; },
      LAY({ element: "div.plans" }), { type: "thread.reset", conversationId: "new", items: [] }, wait(20),
      () => { window.__drafts.backToA = document.querySelector(".cin").textContent; },
      { type: "layout", mode: "panel" }, st(), { type: "thread.reset", conversationId: "new", items: [] }, wait(20),
      () => { window.__drafts.panel = document.querySelector(".cin").textContent.replace(/\s+/g, " ").trim(); }],
    "c-diff-redimension": cDone({ maxWidth: 320, maxHeight: 520 }).concat([click(".bt-bar-main"), wait(80)]),
    "c-menus-morph": [LAY({ maxWidth: 320 }), st(), { type: "thread.reset", conversationId: "new", items: [] }, wait(30), click(".model .m"), wait(260)],
    // R43: announcements before actions, then the answer — during the turn, then its end
    "c-suivi": [LAY({ maxWidth: 320 }), st(Object.assign({ running: true }, conv("Carte « S'ouvre à plat »", { running: true }))), { type: "thread.reset", conversationId: "c1", items: [cUser(), cStart(),
      { type: "message.agentChunk", turnId: "t1", messageId: "a1", text: "Je cherche cette phrase dans landing.html." },
      { type: "toolCall", turnId: "t1", id: "s1", title: "Read landing.html", kind: "read", status: "completed", locations: [{ path: "landing.html" }] },
      { type: "message.agentChunk", turnId: "t1", messageId: "a2", text: "Je raccourcis la phrase dans landing.html." },
      { type: "toolCall", turnId: "t1", id: "s2", title: "Edit landing.html", kind: "edit", status: "in_progress", locations: [{ path: "landing.html" }] }] }],
    "suivi": [st(Object.assign({ running: true }, conv("Carte", { running: true }))), { type: "thread.reset", conversationId: "c1", items: [cUser(), cStart(),
      { type: "message.agentChunk", turnId: "t1", messageId: "a1", text: "Je cherche cette phrase dans landing.html." },
      { type: "toolCall", turnId: "t1", id: "s1", title: "Read landing.html", kind: "read", status: "completed", locations: [{ path: "landing.html" }] },
      { type: "message.agentChunk", turnId: "t1", messageId: "a2", text: "J'ai raccourci le texte." },
      { type: "turn.end", turnId: "t1", stopReason: "end_turn", durationMs: 9000 }] }],
    // R42: a model change kept in the thread (replayed)
    "c-modele-change": [LAY({ maxWidth: 320 }), st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [cUser(), cStart(),
      { type: "message.agentChunk", turnId: "t1", messageId: "m1", text: CEND }, { type: "turn.end", turnId: "t1", stopReason: "end_turn", durationMs: 9000 },
      { type: "model.switch", agentId: "claude-code", model: "Opus 5.5", modelId: "opus", effort: "medium", effortId: "medium" }] }],
    // R47: a permission arriving in a short bubble (the host offered 200 px)
    "c-autorisation-courte": cRun({ maxHeight: 200 }).concat([C_PERM, wait(80)]),
    // review: F10 (a request with allow_once only), M11 (a turn replayed without its end, nothing running)
    "c-autorisation-sans-refus": cRun({ maxHeight: 303 }).concat([Object.assign({}, C_PERM, { requestId: "p9", options: [{ optionId: "allow", name: "Autoriser", kind: "allow_once" }] }), wait(60)]),
    "c-tour-interrompu": [LAY(), st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [cUser(), cStart(), { type: "message.agentChunk", turnId: "t1", messageId: "m1", text: CTEXT }] }],
    "c-messages-deux": [LAY({ maxWidth: 320 }), st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [cUser(), cStart(),
      { type: "message.agentChunk", turnId: "t1", messageId: "m1", text: CTEXT }, { type: "message.agentChunk", turnId: "t1", messageId: "m2", text: "Rien d'autre n'a changé." },
      { type: "turn.end", turnId: "t1", stopReason: "end_turn", durationMs: 9000 }] }],
    "c-2-sans-texte": [LAY(), st(Object.assign({ running: true }, conv("Bouton de paiement", { running: true }))), { type: "thread.reset", conversationId: "c1", items: [cUser(), cStart()].concat(cSteps(true)) }],
    "c-2-puce": [LAY(), st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [{ type: "message.user", id: "u1", text: CASK, at: today(15, 34), elements: [EL] }] }],
    "c-menu-refuse": [LAY(), st(), { type: "thread.reset", conversationId: "new", items: [] }, () => { window.__grant = { top: 40 }; }, wait(30), click(".model .m"), wait(120)],
    // the menus next to their boards (17US-0 with « Autres modèles », 17VU-0)
    "c-menu-modele-plus": [LAY(), st({ agents: [Object.assign({}, CLAUDE, { models: CLAUDE.models.concat([{ id: "opus41", label: "Opus 4.1" }]) }), CODEX] }), { type: "thread.reset", conversationId: "new", items: [] }, wait(30), click(".model .m"), wait(80)],
    "c-menu-effort": [LAY(), st(), { type: "thread.reset", conversationId: "new", items: [] }, wait(30), click(".model .m"), wait(40), click(".menu .mi[data-key=effort]"), wait(80)],
    "c-menu-autres": [LAY(), st({ agents: [Object.assign({}, CLAUDE, { models: CLAUDE.models.concat([{ id: "opus41", label: "Opus 4.1" }]) }), CODEX] }), { type: "thread.reset", conversationId: "new", items: [] }, wait(30), click(".model .m"), wait(40), click(".menu .mi[data-key=more]"), wait(80)],
    "c-menu-effort-gauche": [LAY(), st(), { type: "thread.reset", conversationId: "new", items: [] }, () => { window.__grant = { right: 0 }; }, wait(30), click(".model .m"), wait(40), click(".menu .mi[data-key=effort]"), wait(120)],
    "c-menu-plus": [LAY(), st(), { type: "thread.reset", conversationId: "new", items: [] }, wait(30), click(".tools .tb[aria-label=Joindre]"), wait(60)],
    "c-menu-plus-incertain": [LAY(), st({ askFolder: true }), { type: "thread.reset", conversationId: "new", items: [] }, wait(30), click(".tools .tb[aria-label=Joindre]"), wait(60)],
    // lot R: 4 waiting messages in the bubble (O5: they pushed the input out) — 2 shown, « +2 en attente » opens the list
    "c-file-attente-4": [LAY({ element: "h1.title" }), st(), { type: "thread.reset", conversationId: "new", items: [] },
      { type: "queue", more: "+{n} en attente", items: [{ id: "q1", text: "Premier message en attente", after: "button.btn-primary" }, { id: "q2", text: "Deuxième message en attente", after: "button.btn-primary" },
        { id: "q3", text: "Troisième message, long : aligne le bouton à droite sur grand écran, garde-le en pleine largeur sur mobile, et vérifie que le texte reste lisible sur les deux thèmes sans toucher au reste de la page." },
        { id: "q4", text: "Quatrième message", after: "button.btn-primary" }] }],
    "c-infobulle-envoyer": [LAY(), st(), { type: "thread.reset", conversationId: "new", items: [] }, typeIn(CASK), blur],
    "c-mode-auto": [LAY(), st({ mode: "acceptEdits" }), { type: "thread.reset", conversationId: "new", items: [] }],
    "c-plan": [LAY(), st(Object.assign({ mode: "plan" }, conv("Paiement sur mobile"))), { type: "thread.reset", conversationId: "c1", items: [cUser(), cStart(),
      { type: "plan", turnId: "t1", id: "plan1", proposed: true, entries: [{ content: "Empiler le formulaire et le récapitulatif sous 768 px", status: "pending" }, { content: "Bouton Payer en pleine largeur", status: "pending" }] },
      { type: "turn.end", turnId: "t1", stopReason: "end_turn", durationMs: 22000 }] }],
    "c-bascule-panneau": cDone().concat([{ type: "layout", mode: "panel" }, st(conv("Bouton de paiement")),
      { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", ASK)].concat(doneTurn("t1")) }]),
  };

  // ------------------------------------------------------------------ scenarios
  const SC = {
    "6.1-autorisation": [st(Object.assign({ running: true }, conv("Bouton de paiement", { running: true }))),
      { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", ASK),
        { type: "turn.start", turnId: "t1", model: "Sonnet 5.5", effort: "Élevé", at: ago(12000) },
        { type: "message.agentChunk", turnId: "t1", messageId: "m1", text: "Le bouton a une largeur fixe de 240 px. Je le passe à droite sur grand écran et en pleine largeur sous 640 px." },
        { type: "toolCall", turnId: "t1", id: "r1", title: "A lu Checkout.tsx", kind: "read", status: "completed" },
        { type: "toolCall", turnId: "t1", id: "r2", title: "A lu checkout.css", kind: "read", status: "completed" }] },
      { type: "permission.request", requestId: "p1", turnId: "t1", title: "Claude veut modifier checkout.css", kind: "edit", diff: DIFF,
        options: [{ optionId: "allow", name: "Autoriser", kind: "allow_once" }, { optionId: "always", name: "Toujours autoriser", kind: "allow_always" }, { optionId: "reject", name: "Refuser", kind: "reject_once" }] },
      wait(50), click(".always")],
    "6.1b-commande": [st(Object.assign({ running: true }, conv("Lancer les tests", { running: true }))),
      { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", "Vérifie que les tests passent encore.", null, []),
        { type: "turn.start", turnId: "t1", model: "Sonnet 5.5", effort: "Élevé" }] },
      { type: "permission.request", requestId: "p2", turnId: "t1", title: "Claude veut lancer une commande", kind: "execute", command: "npm test -- --run checkout",
        options: [{ optionId: "allow", name: "Autoriser", kind: "allow_once" }, { optionId: "reject", name: "Refuser", kind: "reject_once" }] }],
    "6.2-premiere-fois": [st({ folder: null, folderSuggestion: { path: "C:\\Users\\val\\projets\\boutique", display: "C:\\Users\\…\\projets\\boutique", name: "boutique", reason: "auto" } }),
      { type: "thread.reset", conversationId: "new", items: [] }],
    "6.3-termine": [st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", ASK)].concat(doneTurn("t1", { noEditLine: true })) }],
    "6.4-modele": [st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [] }, click(".model .m")],
    "6.4-effort": [st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [] }, click(".model .m"), wait(30), click(".menu .mi[data-key='effort']")],
    "6.4-mode": [st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [] }, click(".tb.mode")],
    "6.4-mode-auto": [st(Object.assign({ mode: "acceptEdits" }, conv("Bouton de paiement"))), { type: "thread.reset", conversationId: "c1", items: [] }],
    "6.4-autres-modeles": [st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [] }, click(".model .m"), wait(30), click(".menu .mi[data-key='more']")],
    "6.4-autres-modeles-long": [st(Object.assign({ agents: [Object.assign({}, CLAUDE, { models: CLAUDE.models.concat([{ id: "sonnet-4", label: "Sonnet 4.5" }, { id: "opus-4", label: "Opus 4.1" }]) }), CODEX] }, conv("Bouton de paiement"))),
      { type: "thread.reset", conversationId: "c1", items: [] }, click(".model .m"), wait(30), click(".menu .mi[data-key='more']")],
    "6.4-agent-pas-pret": [st(Object.assign({ agents: [CLAUDE, Object.assign({}, CODEX, { status: "notConnected", detail: "Pas connecté", authMethods: [{ id: "chatgpt", label: "ChatGPT" }], models: [] })] }, conv("Bouton de paiement"))),
      { type: "thread.reset", conversationId: "c1", items: [] }, click(".model .m"), wait(30), click(".menu .mi[data-key='more']")],
    "6.4-preparation": [st({ agents: [Object.assign({}, CLAUDE, { status: "preparing", detail: "Préparation de Claude Code… 42 %", progress: 0.42 }), CODEX] }), { type: "thread.reset", conversationId: "new", items: [] }],
    // V1.2 (Paper 17US-0 / 17VU-0): one group per connected provider; efforts as the adapters say them (English, « Default » first)
    "modeles-deux-fournisseurs": [st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [] }, click(".model .m")],
    "modeles-un-fournisseur": [st(Object.assign({ agents: [CLAUDE, Object.assign({}, CODEX, { status: "notConnected", detail: "Pas connecté", authMethods: [{ id: "chatgpt", label: "ChatGPT" }] })] }, conv("Bouton de paiement"))),
      { type: "thread.reset", conversationId: "c1", items: [] }, click(".model .m")],
    "modeles-aucun-fournisseur": [st({ agents: [Object.assign({}, CLAUDE, { status: "notConnected", detail: "Pas connecté", authMethods: [{ id: "claude-ai-login", label: "Claude" }], models: [] }),
      Object.assign({}, CODEX, { status: "notInstalled", detail: "Pas installé", models: [] })] }), { type: "thread.reset", conversationId: "new", items: [] }, click(".model .m")],
    "modeles-codex-inconnu": [st(Object.assign({ agents: [CLAUDE, Object.assign({}, CODEX, { models: [] })] }, conv("Bouton de paiement"))), { type: "thread.reset", conversationId: "c1", items: [] }, click(".model .m")],
    "effort-adaptateur": [st(Object.assign({ efforts: [{ id: "default", label: "Default" }, { id: "low", label: "Low" }, { id: "medium", label: "Medium" }, { id: "high", label: "High" }, { id: "xhigh", label: "Xhigh" }, { id: "max", label: "Max" }], effort: "medium" }, conv("Bouton de paiement"))),
      { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", "Plus grand"), { type: "turn.start", turnId: "t1", model: "Opus 5.5", effort: "Default", agentId: "claude-code" },
        { type: "turn.end", turnId: "t1", stopReason: "end_turn", durationMs: 4000 }, userMsg("u2", "Encore"), { type: "turn.start", turnId: "t2", model: "Opus 5.5", effort: "Medium", agentId: "claude-code" },
        { type: "turn.end", turnId: "t2", stopReason: "end_turn", durationMs: 4000 }] },
      click(".model .m"), wait(30), click(".menu .mi[data-key='effort']")],
    "jauge-survol": [st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", ASK)].concat(doneTurn("t1")) },
      { type: "usage", used: 86000, size: 270000 }],
    // B 1.7: the selection switch, on (pressed) and off
    "selection-active": [st(conv("Titre de la page")), { type: "thread.reset", conversationId: "c1", items: [] }, { type: "pick.state", active: true }],
    "selection-coupee": [st(conv("Titre de la page")), { type: "thread.reset", conversationId: "c1", items: [] }, { type: "pick.state", active: false }],
    "envoyer-infobulle": [st(conv("Titre de la page")), { type: "thread.reset", conversationId: "c1", items: [] },
      () => send({ type: "element.attached", element: EL }), typeIn("Aligne-le à droite")],
    "6.4-pas-installe": [st({ agents: [Object.assign({}, CLAUDE, { status: "notInstalled", detail: "Pas installé" }), CODEX] }), { type: "thread.reset", conversationId: "new", items: [] }],
    "6.5-1-vide": [st(), { type: "thread.reset", conversationId: "new", items: [] }, () => document.querySelector(".cin").setAttribute("data-placeholder", "Que faut-il changer sur la page ?")],
    "6.5-2-element-image": [st(), { type: "thread.reset", conversationId: "new", items: [] },
      () => send({ type: "attachment.added", attachment: { id: "img1", kind: "image", name: "bouton.png", thumb: thumbPng() } }),
      typeIn("Aligne-le à droite, et en pleine largeur sur mobile comparé à "), () => send({ type: "element.attached", element: EL }), typeIn("dans le canvas")],
    "6.5-3-lignes": [st(), { type: "thread.reset", conversationId: "new", items: [] },
      typeIn("Sur mobile, le bouton doit prendre toute la largeur.\nSur tablette, garde-le à droite mais avec 16 px de marge.\nLe texte doit rester sur une seule ligne.\nVérifie aussi l'état désactivé : il est trop pâle.\nEt aligne l'icône du cadenas avec le texte.")],
    "6.5-4-arobase": [st(), { type: "thread.reset", conversationId: "new", items: [] }, typeIn("Rapproche le prix de @butt"), wait(200)],
    "6.5-5-slash": [st(), { type: "thread.reset", conversationId: "new", items: [] },
      { type: "commands", items: [{ name: "expliquer", description: "Explique comment cet élément est construit" }, { name: "responsive", description: "Vérifie l'élément sur mobile, tablette et bureau" }] },
      typeIn("/")],
    "6.5-6-file": [st(Object.assign({ running: true }, conv("Bouton de paiement", { running: true }))),
      { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", ASK), { type: "turn.start", turnId: "t1", model: "Sonnet 5.5", effort: "Élevé", at: ago(12000) }] },
      { type: "queue", items: [{ id: "q1", text: "Et fais pareil pour le titre" }] }],
    // never signed in: the host sends no `notice`, the page words it itself
    "signe-jamais": [st({ agentId: "codex", agents: [CLAUDE, Object.assign({}, CODEX, { status: "notConnected", detail: "Pas connecté", models: [] })] }), { type: "thread.reset", conversationId: "new", items: [] }],
    "6.5-7-deconnecte": [st({ agents: [Object.assign({}, CLAUDE, { status: "notConnected", detail: "Pas connecté", notice: "Vous n'êtes plus connecté à Claude Code.", authMethods: [{ id: "claude-ai-login", label: "Claude" }] }), CODEX] }), { type: "thread.reset", conversationId: "new", items: [] }],
    "6.5-8-limite": [st(), { type: "thread.reset", conversationId: "new", items: [] },
      { type: "strip", id: "limit", tone: "neutral", text: "Limite Claude atteinte - Retour à 15:40", action: { id: "switch-codex", label: "Passer à Codex" } }],
    "6.5-9-site-non-local": [st({ site: { origin: "https://exemple.fr", label: "exemple.fr", local: false }, disabledReason: "Le chat ne marche que sur les sites locaux (localhost, 127.0.0.1, fichiers). Ouvrez la version locale de ce site." }),
      { type: "thread.reset", conversationId: "new", items: [] }],
    "6.6-fil": [st(Object.assign({ running: true }, conv("Bouton de paiement", { running: true }))),
      { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", ASK)].concat(doneTurn("t1", { thought: 6000, end: "", text: "Le bouton avait une largeur fixe. Il est maintenant à droite sur grand écran et en pleine largeur sous 640 px.\n\n```css checkout.css\n.btn-primary {\n  margin-left: auto;\n}\n@media (max-width: 640px) {\n  .btn-primary { width: 100%; }\n}\n```" })).concat([
        userMsg("u2", "Fais pareil pour le titre de la page.", today(15, 36), []),
        { type: "turn.start", turnId: "t2", model: "Opus 5.5", effort: "Élevé", at: ago(8000) },
        { type: "toolCall", turnId: "t2", id: "t2-e", title: "Modifie Header.tsx…", kind: "edit", status: "in_progress" }]) }],
    "6.6-nouvelles-etapes": [st(Object.assign({ running: true }, conv("Bouton de paiement", { running: true }))),
      { type: "thread.reset", conversationId: "c1", items: [userMsg("u0", "Le titre est trop gros sur mobile.", today(15, 20), [])].concat(doneTurn("t0", { thought: 3000 }), [userMsg("u1", ASK)], doneTurn("t1", { thought: 6000 }), [userMsg("u2", "Fais pareil pour le titre de la page.", today(15, 36), []),
        { type: "turn.start", turnId: "t2", model: "Opus 5.5", effort: "Élevé" }]) },
      () => RAF2(), () => { const s = document.querySelector(".scroller"); s.scrollTop = 0; s.dispatchEvent(new Event("scroll")); }, wait(50),
      { type: "toolCall", turnId: "t2", id: "t2-r", title: "A lu Header.tsx", kind: "read", status: "completed" },
      { type: "toolCall", turnId: "t2", id: "t2-e", title: "Modifie Header.tsx…", kind: "edit", status: "in_progress" }, wait(50)],
    "6.6-survol": [st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", ASK)].concat(doneTurn("t1", { thought: 6000 })) }],
    "6.6-changements": [st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", ASK)].concat(doneTurn("t1", { thought: 6000 })) },
      click(".cb-chip.cb-mod"), wait(260)],   // chat compact B: the « modifiés » chip opens its list
    "6.6-voir-changements": [st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", ASK)].concat(doneTurn("t1", { changes: CHANGES3 })) },
      click(".cb-chip.cb-mod"), wait(30), click(".cb-view"), wait(80)],
    "6.6-voir-changements-deplie": [st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", ASK)].concat(doneTurn("t1", { changes: CHANGES3 })) },
      click(".cb-chip.cb-mod"), wait(30), click(".cb-view"), wait(80), click(".changes .unfold"), wait(30)],
    "6.6-voir-changements-fichier": [st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", ASK)].concat(doneTurn("t1", { changes: CHANGES3 })) },
      click(".cb-chip.cb-mod"), wait(30), () => { const b = Array.from(document.querySelectorAll(".cb-list .cb-file")).find((x) => x.textContent.includes("pay-button")); b && b.click(); }, wait(120)],
    "etapes-annotations": [st(conv("Annotations en attente")), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", "Traite les annotations en attente sur ce site.", null, []),
        { type: "turn.start", turnId: "t1", model: "Sonnet 5.5", effort: "Élevé" },
        { type: "toolCall", turnId: "t1", id: "a1", title: "A lu 2 annotations", kind: "other", status: "completed", summary: { verb: "a lu", object: "2 annotations", count: 2, one: "annotation", many: "annotations" }, notesRead: ["ann_k3m7q2xw5tz4ha6pd2rn7vbe5c", "ann_f6t2ya4mq7wz3kc5ne2hr6ud4x"] },
        { type: "toolCall", turnId: "t1", id: "a2", title: "A lu landing.css", kind: "read", status: "completed", locations: [{ path: "src/styles/landing.css" }] },
        { type: "toolCall", turnId: "t1", id: "a3", title: "A marqué l'annotation « Bouton de paiement » comme terminée", kind: "other", status: "completed",
          summary: { verb: "a marqué", object: "l'annotation « Bouton de paiement »", after: "comme terminée", afterMany: "comme terminées" } },
        { type: "message.agentChunk", turnId: "t1", messageId: "m1", text: "C'est fait : le bouton est aligné et l'annotation est terminée." },
        { type: "toolCall", turnId: "t1", id: "b1", title: "A lu 1 annotation", kind: "other", status: "completed", summary: { verb: "a lu", object: "1 annotation", count: 1, one: "annotation", many: "annotations" }, notesRead: ["ann_f6t2ya4mq7wz3kc5ne2hr6ud4x"] },
        { type: "message.agentChunk", turnId: "t1", messageId: "m2", text: "Il en reste une, je la garde pour le prochain tour." },
        { type: "toolCall", turnId: "t1", id: "c1", title: "A marqué l'annotation « Titre » comme terminée", kind: "other", status: "completed",
          summary: { verb: "a marqué", object: "l'annotation « Titre »", after: "comme terminée", afterMany: "comme terminées" } },
        { type: "toolCall", turnId: "t1", id: "c2", title: "A marqué l'annotation « Badge » comme terminée", kind: "other", status: "completed",
          summary: { verb: "a marqué", object: "l'annotation « Badge »", after: "comme terminée", afterMany: "comme terminées" } },
        { type: "turn.end", turnId: "t1", stopReason: "end_turn", durationMs: 9000 }] }],
    "dossier-puce": [st(), { type: "thread.reset", conversationId: "new", items: [] }],
    "dossier-demande": [st({ askFolder: true, folder: null, folderSuggestion: { path: "C:\\Users\\val\\projets\\boutique", display: "C:\\Users\\…\\projets\\boutique", name: "boutique", reason: "auto" } }), { type: "thread.reset", conversationId: "new", items: [] }],
    "6.7a-vide": [st(), { type: "thread.reset", conversationId: "new", items: [] }],
    "autorisation-sans-refus": [st(Object.assign({ running: true }, conv("Bouton", { running: true }))), { type: "thread.reset", conversationId: "c1", items: [cUser(), cStart()] },
      Object.assign({}, C_PERM, { requestId: "p9", options: [{ optionId: "allow", name: "Autoriser", kind: "allow_once" }] }), wait(60)],
    "etapes-brutes": [st(Object.assign({ running: true }, conv("Bouton de paiement", { running: true }))), { type: "thread.reset", conversationId: "c1", items: [cUser(), cStart()].concat(RAW_STEPS()) }],
    "titre-renommer": [st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [] }],
    "6.7b-historique": [st(conv("Titre de la page", { running: true })), { type: "thread.reset", conversationId: "c1", items: [] },
      { type: "history", items: [
        { id: "c1", title: "Titre de la page", subtitle: "Modifie Header.tsx…", siteLabel: "127.0.0.1:5173", thisSite: true, agentIcon: "claude", updatedAt: ago(10000), running: true, current: true },
        { id: "c2", title: "Bouton de paiement", subtitle: "1 fichier modifié", siteLabel: "127.0.0.1:5173", thisSite: true, agentIcon: "claude", updatedAt: ago(2 * 60000) },
        { id: "c3", title: "Badge code promo", subtitle: "Questions seulement", siteLabel: "127.0.0.1:5173", thisSite: true, agentIcon: "codex", updatedAt: ago(26 * 3600000) },
        { id: "c4", title: "Menu de navigation", subtitle: "3 fichiers modifiés", siteLabel: "localhost:4173", thisSite: false, agentIcon: "claude", updatedAt: ago(4 * 24 * 3600000) }] },
      click(".hd-btn[aria-label=Historique]"), () => document.activeElement && document.activeElement.blur()],
    "6.7c-modifier": [st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", "Le bouton devrait être aligné à droite, et passer en pleine largeur sous 768 px.", null, [])].concat(doneTurn("t1")) },
      click(".um .um-tools .icon-btn")],
    "6.7c-modifier-confirmer": [st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", "Le bouton devrait être aligné à droite, et passer en pleine largeur sous 768 px.", null, [])].concat(doneTurn("t1")) },
      click(".um .um-tools .icon-btn"), wait(80)],
    "6.7d-erreur": [st(conv("Titre de la page")), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", "Fais pareil pour le titre de la page.", null, []),
        { type: "turn.start", turnId: "t1", model: "Sonnet 5.5", effort: "Élevé" },
        { type: "toolCall", turnId: "t1", id: "r1", title: "A lu Header.tsx", kind: "read", status: "completed" },
        { type: "turn.end", turnId: "t1", stopReason: "error", durationMs: 4000 },
        { type: "error", id: "e1", scope: "thread", turnId: "t1", title: "Claude s'est arrêté en route", message: "La connexion avec Claude Code sur cet ordinateur a été perdue. Rien n'a été modifié.",
          detail: "claude-agent-acp exited with code 1\nECONNRESET while reading stdout", actions: [{ id: "retry", label: "Réessayer" }] }] }],
    "6.8-viser": [st(conv("Nouveau chat", { source: "Checkout.tsx:42" })), { type: "thread.reset", conversationId: "new", items: [] }, { type: "pick.state", active: true }],
    "6.9-ecrire": [st(conv("Nouveau chat", { source: "Checkout.tsx:42" })), { type: "thread.reset", conversationId: "new", items: [] },
      typeIn("Aligne-le à droite, et en pleine largeur sur mobile comparé à "), () => send({ type: "element.attached", element: EL }), typeIn("dans le canvas"), () => document.activeElement.blur()],
    "6.10-travaille": [st(Object.assign({ running: true }, conv("Bouton de paiement", { source: "Checkout.tsx:42", running: true }))),
      { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", ASK), { type: "turn.start", turnId: "t1", model: "Sonnet 5.5", effort: "Élevé", at: ago(8000) },
        { type: "thought", turnId: "t1", id: "th", text: "Le bouton est dans Checkout.tsx, la largeur vient de checkout.css.", done: true, durationMs: 4000 },
        { type: "message.agentChunk", turnId: "t1", messageId: "m1", text: "Le bouton a une largeur fixe de 240 px dans checkout.css. Je le passe à droite et en pleine largeur sous" },
        { type: "toolCall", turnId: "t1", id: "r1", title: "A lu Checkout.tsx", kind: "read", status: "completed" },
        { type: "toolCall", turnId: "t1", id: "r2", title: "Lit checkout.css…", kind: "read", status: "in_progress" }] }],
    "6.11-fait": [st(conv("Bouton de paiement", { source: "Checkout.tsx:42" })), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", ASK)].concat(doneTurn("t1")) },
      { type: "usage", used: 41000, size: 200000 }],
    "en-tete-jauge": [st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", ASK)].concat(doneTurn("t1")) },
      { type: "usage", used: 124000, size: 200000 }, () => document.querySelector(".gauge").focus(), wait(160)],
    "en-tete-jauge-pleine": [st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", ASK)].concat(doneTurn("t1")) },
      { type: "usage", used: 172000, size: 200000 }, () => document.querySelector(".gauge").focus(), wait(160)],
    // the memory gauge, track A (Paper « 28 · Chat · actions regroupées »): one state per level, 200k window.
    // « jauge-sans » = no measure yet (the zone kept, nothing shown); « jauge-0 » = a measure of 0 (ring alone).
    "jauge-sans": [st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", ASK)] }],
    ...Object.fromEntries([["0", 0], ["1", 2000], ["2", 4000], ["50", 100000], ["62", 124000], ["80", 160000], ["81", 162000], ["85", 170000], ["100", 200000]].map(([n, used]) =>
      ["jauge-" + n, [st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", ASK)].concat(doneTurn("t1")) },
        { type: "usage", used, size: 200000 }]])),
    // after a summary: full (100 %, amber, still), then the summary done — the level goes down to 15 %, amber fades to white
    "jauge-resume": [st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", ASK)].concat(doneTurn("t1")) },
      { type: "usage", used: 200000, size: 200000 }, wait(120), { type: "usage", used: 30000, size: 200000 }, wait(600)],
    // a long title cut by the panel: the gauge's place is kept before its first value (the title never moves)
    "jauge-titre-long": [st(conv("Rendre le bouton de paiement pleine largeur sur mobile et aligné à droite")), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", ASK)] }],
    // EN: the browser's words for the gauge
    "jauge-en": [() => send({ type: "hello", locale: "en", platform: "windows", strings: { chat_cb_gauge_name: "Chat memory · {0}%", chat_cb_gauge_detail: "{0} / {1} · summarizes at 100%",
      chat_cb_gauge_full: "{0} / {1} · summarizing", chat_cb_gauge_label_detail: "Chat memory: {0}%, {1} of {2} tokens. Summarizes at 100%.",
      chat_cb_gauge_label_full: "Chat memory: {0}%, {1} of {2} tokens. Summarizing.", chat_cb_gauge_warn: "Chat memory almost full: it will be summarized soon." } }),
      st(conv("Checkout button")), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", ASK)].concat(doneTurn("t1")) }, { type: "usage", used: 124000, size: 200000 }],
    "6.1c-outil-mcp": [st(Object.assign({ running: true }, conv("Annotations en attente", { running: true }))),
      { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", "Traite les annotations en attente sur ce site.", null, []),
        { type: "turn.start", turnId: "t1", model: "Sonnet 5.5", effort: "Élevé", at: ago(6000) },
        { type: "toolCall", turnId: "t1", id: "s1", title: "mcp__browser-annotations-preview__browser_annotations_status", kind: "other", status: "completed" }] },
      { type: "permission.request", requestId: "p3", turnId: "t1", title: "Claude veut utiliser l'outil « create_issue » de « github »", kind: "other",
        tool: { name: "mcp__github__create_issue", server: "github" }, input: "{\"repo\":\"atelier/site\",\"label\":\"bug\"}",
        options: [{ optionId: "allow", name: "Autoriser", kind: "allow_once" }, { optionId: "always", name: "Toujours autoriser", kind: "allow_always" }, { optionId: "reject", name: "Refuser", kind: "reject_once" }] },
      wait(30), click(".perm .perm-more")],
    "6.1d-outil-hote": [st(Object.assign({ running: true }, conv("Annotations en attente", { running: true }))),
      { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", "Traite les annotations en attente sur ce site.", null, []), { type: "turn.start", turnId: "t1", model: "Sonnet 5.5", effort: "Élevé", at: ago(6000) }] },
      { type: "permission.request", requestId: "p4", turnId: "t1", title: "Lire les annotations en attente de ce site", kind: "other",
        tool: { name: "mcp__browser-annotations__browser_annotations_list", server: "browser-annotations", label: "Lire les annotations en attente de ce site", serverLabel: "Annotations du navigateur" }, input: "{\"status\":\"pending\",\"fields\":\"all\"}",
        options: [{ optionId: "allow", name: "Autoriser", kind: "allow_once" }, { optionId: "reject", name: "Refuser", kind: "reject_once" }] }],
    "6.12-plan": [st(Object.assign({ mode: "plan" }, conv("Paiement sur mobile", { source: "Checkout.tsx:42" }))),
      { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", "Comment rendre cette page plus claire sur mobile ? Propose un plan, ne touche à rien pour l'instant.", null, []),
        { type: "turn.start", turnId: "t1", model: "Sonnet 5.5", effort: "Élevé" },
        { type: "toolCall", turnId: "t1", id: "r1", title: "A lu Checkout.tsx", kind: "read", status: "completed" },
        { type: "toolCall", turnId: "t1", id: "r2", title: "A lu checkout.css", kind: "read", status: "completed" },
        { type: "toolCall", turnId: "t1", id: "r3", title: "A lu Summary.tsx", kind: "read", status: "completed" },
        { type: "plan", turnId: "t1", id: "plan1", proposed: true, entries: [{ content: "Empiler le formulaire et le récapitulatif sous 768 px", status: "pending" }, { content: "Bouton Payer en pleine largeur, collé en bas de l'écran", status: "pending" }, { content: "Champs de 48 px de haut pour le toucher", status: "pending" }, { content: "Vérifier le rendu à 375, 768 et 1280 px", status: "pending" }] },
        { type: "turn.end", turnId: "t1", stopReason: "end_turn", durationMs: 22000 }] }],
    "plan-en-cours": [st(Object.assign({ running: true, mode: "acceptEdits" }, conv("Paiement sur mobile", { running: true }))),
      { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", "Lance le plan.", null, []), { type: "turn.start", turnId: "t1", model: "Sonnet 5.5", effort: "Élevé" },
        { type: "plan", turnId: "t1", id: "plan1", entries: [{ content: "Empiler le formulaire et le récapitulatif sous 768 px", status: "completed" }, { content: "Bouton Payer en pleine largeur", status: "in_progress" }, { content: "Champs de 48 px de haut", status: "pending" }] }] }],
    "markdown": [st(conv("Explication")), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", "/expliquer", null, []), { type: "turn.start", turnId: "t1", model: "Sonnet 5.5", effort: "Moyen" },
      { type: "message.agentChunk", turnId: "t1", messageId: "m1", text: "## Comment le bouton est construit\n\nLe composant `PayButton` vit dans **Checkout.tsx** et reçoit son style de *checkout.css* :\n\n1. la classe `.btn-primary` fixe la largeur ;\n2. le parent est un `flex` en colonne ;\n3. rien ne change sous 640 px.\n\n- Voir la [doc de flexbox](https://developer.mozilla.org/fr/docs/Web/CSS/flex)\n- Rien d'autre à signaler\n\n> Le texte venu de la page est traité comme non fiable.\n\n| Écran | Largeur |\n|---|---|\n| Mobile | 100 % |\n| Bureau | 240 px |\n\n<script>alert(1)</script> reste du texte, sans danger.\n\n```tsx Checkout.tsx\n" + Array.from({ length: 20 }, (_, i) => "  const line" + (i + 1) + " = " + i + ";").join("\n") + "\n```" },
      { type: "turn.end", turnId: "t1", stopReason: "end_turn", durationMs: 9000 }] }],
    "refus-limite": [st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", ASK), { type: "turn.start", turnId: "t1", model: "Sonnet 5.5", effort: "Élevé" },
      { type: "message.agentChunk", turnId: "t1", messageId: "m1", text: "Je commence par lire le fichier." },
      { type: "toolCall", turnId: "t1", id: "f1", title: "Lit theme.css", kind: "read", status: "failed" },
      { type: "toolCall", turnId: "t1", id: "f2", title: "A lu checkout.css", kind: "read", status: "completed" },
      { type: "turn.end", turnId: "t1", stopReason: "cancelled", durationMs: 3000 }] }],
    "annule-conflit": [st(conv("Bouton de paiement")), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", ASK)].concat(doneTurn("t1")) },
      { type: "turn.undone", turnId: "t1", ok: false, conflicts: ["src/styles/checkout.css"] }],
    "perf-500": [st(conv("Fil de 500 messages")), () => send({ type: "thread.reset", conversationId: "big", items: bigThread(250) })],
    "stream": [st(Object.assign({ running: true }, conv("Texte en flux", { running: true }))), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", "Explique tout en détail.", null, []), { type: "turn.start", turnId: "t1", model: "Sonnet 5.5", effort: "Élevé" }] }],
  };
  Object.assign(SC, C_SCENARIOS);
  // Compact chat B (Paper « 28 · Chat · actions regroupées », « Proposition — Chat compact · B »): the boards' own words.
  // cb-en-cours / cb-replie / cb-deplie = the three states; the others cover what the boards do not draw and the motion.
  const CB_ASK = "Passe ce formulaire en une colonne sur mobile et harmonise les espacements avec le reste du site";
  const CB_EL = { id: "el-form", label: "form.checkout", kind: "form", selector: "form.checkout" };
  const CB_FILES = [["src/styles/tokens.css", 6, 0], ["src/styles/Form.module.css", 14, 11], ["src/components/Field.tsx", 5, 4], ["src/pages/Checkout.tsx", 3, 3],
    ["src/styles/Address.module.css", 8, 6], ["src/styles/Button.module.css", 4, 3], ["src/styles/breakpoints.css", 8, 4]];
  const CB_READ = ["src/pages/Checkout.tsx", "src/styles/Form.module.css", "src/components/Field.tsx", "src/styles/tokens.css", "src/styles/breakpoints.css", "src/styles/Address.module.css"];
  const cbDiff = (f) => ({ path: f[0], added: f[1], removed: f[2], lines: [] });
  const cbTool = (id, kind, path, status, f) => Object.assign({ type: "toolCall", turnId: "t1", id, title: (kind === "read" ? "Read " : "Edit ") + path, kind, status, locations: [{ path }] }, f ? { diff: cbDiff(f) } : {});
  const cbSay = (id, text) => ({ type: "message.agentChunk", turnId: "t1", messageId: id, text });
  // the 8 earlier steps (6 files read, 2 searches), the announcement, 3 edits done, the 4th running — Paper « En cours »
  const cbRunItems = (secs) => [userMsg("u1", CB_ASK, today(15, 34), [CB_EL]),
    { type: "turn.start", turnId: "t1", model: "Sonnet 5.5", effort: "Élevé", agentId: "claude-code", at: ago((secs || 41) * 1000) },
    cbSay("m0", "Je regarde d'abord comment le formulaire est construit."),
    // cas 3's order: three files read, a search, a file, a search, two files
    ...CB_READ.slice(0, 3).map((p, i) => cbTool("r" + i, "read", p, "completed")),
    { type: "toolCall", turnId: "t1", id: "s0", title: "Grep margin: 16px", kind: "search", status: "completed", args: { pattern: "margin: 16px", path: "src" } },
    cbTool("r3", "read", CB_READ[3], "completed"),
    { type: "toolCall", turnId: "t1", id: "s1", title: "Glob *.module.css", kind: "search", status: "completed", args: { pattern: "*.module.css", path: "src" } },
    ...CB_READ.slice(4).map((p, i) => cbTool("r" + (i + 4), "read", p, "completed")),
    cbSay("m1", "Les espacements sont écrits en dur. Je les remplace par les variables du thème."),
    ...CB_FILES.slice(0, 3).map((f, i) => cbTool("e" + i, "edit", f[0], "completed", f)),
    cbTool("e3", "edit", CB_FILES[3][0], "in_progress")];
  const cbEnd = () => [{ type: "toolCallUpdate", id: "e3", status: "completed", diff: cbDiff(CB_FILES[3]) },
    ...CB_FILES.slice(4).map((f, i) => cbTool("e" + (i + 4), "edit", f[0], "completed", f)),
    { type: "toolCall", turnId: "t1", id: "x0", title: "npm run lint", kind: "execute", status: "completed", args: { command: "npm run lint" } },
    { type: "toolCall", turnId: "t1", id: "x1", title: "npm test", kind: "execute", status: "completed", args: { command: "npm test" } },
    cbSay("m2", "C'est fait. Sous 640 px, le formulaire passe en une colonne et les champs gardent 16 px entre eux. Les marges suivent maintenant les variables du thème."),
    { type: "turn.end", turnId: "t1", stopReason: "end_turn", durationMs: 72000, checkpointId: "cp-t1", undoable: true,
      changes: CB_FILES.map((f) => ({ path: f[0], status: "modified", added: f[1], removed: f[2] })) }];
  const CB_RUN = (over) => [st(Object.assign({ running: true }, conv("Formulaire en une colonne", { running: true }), over || {})), { type: "thread.reset", conversationId: "c1", items: cbRunItems() }];
  const CB_DONE = () => [st(conv("Formulaire en une colonne")), { type: "thread.reset", conversationId: "c1", items: cbRunItems().concat(cbEnd()) }];
  // a live turn, one event a frame apart: the thread advancing, folding, then the switch to done
  const cbLive = (gap) => {
    const items = cbRunItems(0).slice(2).concat(cbEnd());
    return [st(Object.assign({ running: true }, conv("Formulaire en une colonne", { running: true }))),
      { type: "thread.reset", conversationId: "c1", items: cbRunItems(0).slice(0, 2) }].concat(...items.map((it) => [it, wait(gap)]));
  };
  Object.assign(SC, {
    "cb-en-cours": CB_RUN(),
    "cb-replie": CB_DONE(),
    "cb-deplie": CB_DONE().concat([wait(30), click(".cb-chip.cb-mod"), wait(260)]),
    "cb-plus-tot-ouvert": CB_RUN().concat([wait(30), click(".cb-earlier"), wait(260)]),
    "cb-lus": CB_DONE().concat([wait(30), click(".cb-chip[data-cb=read]"), wait(260)]),
    "cb-commandes": CB_DONE().concat([wait(30), click(".cb-chip[data-cb=cmd]"), wait(260)]),
    "cb-recherches": CB_DONE().concat([wait(30), click(".cb-chip[data-cb=find]"), wait(260)]),
    "cb-annule": CB_DONE().concat([{ type: "turn.undone", turnId: "t1", ok: true }]),
    "cb-direct": cbLive(220),
    // EN: the browser sends its catalog's words (`hello.strings`) — here the English ones
    "cb-en": [() => send({ type: "hello", locale: "en", platform: "windows", strings: { chat_cb_earlier_one: "{0} earlier step", chat_cb_earlier_other: "{0} earlier steps",
      chat_cb_modified_one: "{0} file changed", chat_cb_modified_other: "{0} files changed", chat_cb_read_one: "{0} file read", chat_cb_read_other: "{0} files read",
      chat_cb_commands_one: "{0} command", chat_cb_commands_other: "{0} commands", chat_cb_searches_one: "{0} search", chat_cb_searches_other: "{0} searches",
      chat_cb_view_changes: "View changes" } })].concat(CB_DONE(), [wait(30), click(".cb-chip.cb-mod"), wait(260)]),
    // hundreds of steps, live: the thread keeps 4 rows, « N étapes plus tôt » counts the rest
    "cb-600": [st(Object.assign({ running: true }, conv("Fil très long", { running: true }))),
      { type: "thread.reset", conversationId: "c1", items: cbRunItems(0).slice(0, 2) }],
  });
  // Compact chat B · the 11 cases Designer drew (Paper « … Chat compact · B · cas 1a » to « … cas 11 »), the boards' words.
  const CBS = (k, ...items) => ({ type: "toolCall", turnId: "t1", id: k, ...Object.assign({}, ...items) });
  const cbRead = (k, path) => CBS(k, { title: "Read " + path, kind: "read", status: "completed", locations: [{ path }] });
  const cbEdit = (k, path, a, r, status) => CBS(k, { title: "Edit " + path, kind: "edit", status: status || "completed", locations: [{ path }] }, a != null ? { diff: { path, added: a, removed: r, lines: [] } } : {});
  const cbCmd = (k, command, failed) => CBS(k, { title: command, kind: "execute", status: failed ? "failed" : "completed", args: { command } });
  const cbFind = (k, pattern, path) => CBS(k, { title: "Search " + pattern, kind: "search", status: "completed", args: Object.assign({ pattern }, path ? { path } : {}) });
  const cbStart = (secs) => ({ type: "turn.start", turnId: "t1", model: "Sonnet 5.5", effort: "Élevé", agentId: "claude-code", at: ago((secs || 0) * 1000) });
  const cbEnd2 = (ms, changes, extra) => Object.assign({ type: "turn.end", turnId: "t1", stopReason: "end_turn", durationMs: ms, checkpointId: "cp-t1", undoable: true, changes: changes || [] }, extra || {});
  const cbChg = (path, a, r, extra) => Object.assign({ path, status: "modified", added: a, removed: r }, extra || {});
  const C_ANS = "C'est fait. Sous 640 px, le formulaire passe en une colonne et les champs gardent 16 px entre eux. Les marges suivent maintenant les variables du thème.";
  const C_READ6 = [["Checkout.tsx", "src/pages/checkout"], ["Form.module.css", "src/components/form"], ["Field.tsx", "src/components/form"], ["tokens.css", "src/styles"],
    ["breakpoints.css", "src/styles"], ["Address.module.css", "src/components/checkout/shipping-address/fields"]].map((f, i) => cbRead("r" + i, f[1] + "/" + f[0]));
  const C_CHG7 = CB_FILES.map((f) => cbChg(f[0], f[1], f[2]));
  const doneWith = (tools, opts) => { const o = Object.assign({ answer: C_ANS, ms: 72000, changes: C_CHG7 }, opts || {});
    return [st(conv("Formulaire en une colonne")), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", CB_ASK, today(15, 34), [CB_EL]), cbStart()]
      .concat(tools, [cbSay("ma", o.answer), cbEnd2(o.ms, o.changes, o.end)]) }]; };
  const runWith = (secs, items) => [st(Object.assign({ running: true }, conv("Formulaire en une colonne", { running: true }))),
    { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", CB_ASK, today(15, 34), [CB_EL]), cbStart(secs)].concat(items) }];
  const openChip = (k) => [wait(30), click(".cb-chip[data-cb=" + k + "]"), wait(300)];
  const C_STD = () => C_READ6.concat([cbCmd("x0", "npm run lint"), cbCmd("x1", "npm test"), cbFind("s0", "margin: 16px", "src"), cbFind("s1", "*.module.css", "src")]);
  // our annotation steps as the host sends them (chat-host-turn.h WordOurCall): kind « other », never « read »; a finished
  // list / get gives the ids of the annotations it read in « notesRead » (none when it read none)
  const ANN = ["ann_k3m7q2xw5tz4ha6pd2rn7vbe5c", "ann_f6t2ya4mq7wz3kc5ne2hr6ud4x", "ann_b5w3zk7pe2qy4mt6ra2vn5cx3h"];
  const annWords = (n) => n + (n > 1 ? " annotations" : " annotation");
  const annSum = (n) => ({ verb: "a lu", object: annWords(n), count: n, one: "annotation", many: "annotations" });
  const cbAnnList = (k, ids, extra) => CBS(k, { title: "A lu " + annWords(ids.length), kind: "other", status: "completed", annotationTool: "list", summary: annSum(ids.length), notesRead: ids }, extra || {});
  const cbAnnGet = (k, id, note, extra) => CBS(k, { title: "A ouvert l'annotation « " + note + " »", kind: "other", status: "completed", annotationTool: "get", summary: { verb: "a ouvert", object: "l'annotation « " + note + " »" }, notesRead: [id] }, extra || {});
  const cbAnnNone = (k) => CBS(k, { title: "N'a trouvé aucune annotation en attente", kind: "other", status: "completed", annotationTool: "list", summary: { verb: "n'a trouvé", object: "aucune annotation en attente" } });
  // a list / get of ours not done: the host words it in the infinitive (OurToolTitle, not done), no summary, no ids; failed, its
  // reason cleaned by the host when it has one (cas 14 for annotations: a failed read, as a file read that failed)
  const cbAnnNotDone = (k, tool, note, extra) => CBS(k, { title: tool === "get" ? "Ouvrir l'annotation « " + note + " »" : "Lire les annotations en attente de ce site", kind: "other", status: "failed", annotationTool: tool }, extra || {});
  // cas 15 · the annotations the turn finished or gave back, as the host sends them with the turn's end (« notesDone »: each
  // annotation once with its LAST state, the reason cleaned host-side, the note as written, else the element's name)
  const ND = (id, state, extra) => Object.assign({ id: "ann_" + id, state }, extra || {});
  const C15 = () => [ND("p4ya2kq7wm3zt6hc5nr2vd4bx", "resolved", { note: "Aligne le bouton à droite" }), ND("t2m6ra4qx7wz3kc5ne2hu6dy4f", "resolved", { note: "Titre sur une seule ligne" }),
    ND("l7c3yb5pe2qx4mt6ra2vn5wz3k", "released", { note: "Agrandis le logo", reason: "Introuvable dans le code" })];
  const C15_STATES = () => [ND("p4ya2kq7wm3zt6hc5nr2vd4bx", "resolved", { note: "Aligne le bouton à droite" }), ND("d3x5kq2wm7zt4hc6nr2vb5ya4p", "dismissed", { note: "Change la police du site", reason: "Hors de ce projet" }),
    ND("n6q2ra4wx7mz3kc5te2hu6dy4b", "needs_info", { note: "Mets-le en couleur", reason: "Quelle couleur voulez-vous ?" }), ND("r2b5yq7pe3wx4mt6ka2vn5cz3h", "released", { name: "Bouton Payer" }),
    ND("s4k7wq2ym5zt3hc6nr2vb4xa7p", "released")];
  const C15_ANS = "C'est fait pour deux annotations : le bouton de paiement est aligné à droite et le titre tient sur une ligne. Je n'ai pas trouvé le logo dans le code, je te la rends.";
  const c15 = (notes, opts) => doneWith([cbRead("r0", "src/components/checkout/PaymentButton.tsx"), cbRead("r1", "src/components/layout/Header.tsx"), cbRead("r2", "src/components/layout/Footer.tsx"), cbFind("s0", "logo", "src")],
    Object.assign({ answer: C15_ANS, ms: 48000, changes: [cbChg("src/components/checkout/PaymentButton.tsx", 4, 2), cbChg("src/components/layout/Header.tsx", 2, 2)], end: notes ? { notesDone: notes } : {} }, opts || {}));
  const C15_EN = { chat_cb_ann_done_one: "{0} annotation done", chat_cb_ann_done_other: "{0} annotations done", chat_cb_ann_left_one: "{0} not handled", chat_cb_ann_left_other: "{0} not handled",
    chat_cb_ann_left_alone_one: "{0} annotation not handled", chat_cb_ann_left_alone_other: "{0} annotations not handled", chat_cb_ann_released: "not handled", chat_cb_ann_released_why: "not handled · {0}",
    chat_cb_ann_needs: "needs details", chat_cb_ann_needs_why: "needs details · {0}", chat_cb_ann_dismissed: "dismissed", chat_cb_ann_dismissed_why: "dismissed · {0}",
    chat_cb_ann_released_tip: "Not handled. It stays pending and comes back in the next batch.", chat_cb_ann_released_tip_why: "Not handled: {0}. It stays pending and comes back in the next batch.",
    chat_cb_ann_needs_tip: "Needs details. Reply to the agent in the chat to continue.", chat_cb_ann_needs_tip_why: "Needs details: {0}. Reply to the agent in the chat to continue.",
    chat_cb_ann_dismissed_tip: "Dismissed by the agent, no reason given. Annotate the element again if needed.", chat_cb_ann_dismissed_tip_why: "Dismissed by the agent: {0}. Annotate the element again if needed.",
    chat_cb_ann_no_note: "Annotation without a note", chat_cb_ann_failed: "not handled · the agent couldn’t finish", chat_cb_ann_failed_why: "not handled · the agent couldn’t finish: {0}",
    chat_cb_ann_failed_tip: "The agent couldn’t finish. Send your message again to retry.", chat_cb_ann_failed_tip_why: "The agent couldn’t finish: {0}. Send your message again to retry." };
  // §7.5 (Designer): a failed answer gives its annotations back with the chat's short reason (or none); « ! » kept; dismissed without a reason
  const C15_FAIL = () => [ND("l7c3yb5pe2qx4mt6ra2vn5wz3k", "released", { note: "Agrandis le logo", reason: "Limite d'utilisation atteinte", end: "failed" }),
    ND("t2m6ra4qx7wz3kc5ne2hu6dy4f", "released", { note: "Titre sur une seule ligne", end: "failed" }), ND("d3x5kq2wm7zt4hc6nr2vb5ya4p", "dismissed", { note: "Change la police du site" }),
    ND("n6q2ra4wx7mz3kc5te2hu6dy4b", "needs_info", { note: "Mets-le en couleur", reason: "Pas dans la charte !" })];
  Object.assign(SC, {
    // cas 1a · files read (name + folder), the annotations apart under a rule
    "cb-cas-1a": doneWith(C_STD().concat([cbAnnList("an", ANN.slice(0, 2))])).concat(openChip("read")),
    // cas 1a · the annotations read, counted once each: a list of two, then one of them opened; a failed, refused, stopped or
    // unfinished read does not count, nor a list that found none
    "cb-notes-liste-get": doneWith([cbRead("r0", "src/styles/landing.css"), cbAnnList("an", ANN.slice(0, 2)), cbAnnGet("ag", ANN[1], "Bouton de paiement"), cbAnnNone("a0"),
      cbAnnNotDone("af", "get", "Titre"), cbAnnNotDone("aq", "get", "Titre", { refused: true }), cbAnnNotDone("as", "get", "Titre", { stopped: true }),
      cbAnnNotDone("ar", "list", "", { status: "in_progress" })], { changes: C_CHG7.slice(0, 1) }).concat(openChip("read")),
    // cas 14 for annotations: a list that failed (its reason cleaned by the host) and a get that failed, after a list that worked —
    // « 1 fichier lu · 2 annotations · 2 échecs », the two rows marked under « 2 annotations »; alone: « 1 échec », its bubble
    "cb-notes-echec": doneWith([cbRead("r0", "src/styles/landing.css"), cbAnnList("an", ANN.slice(0, 2)), cbAnnNotDone("af", "list", "", { reason: "Le magasin d'annotations ne répond pas" }),
      cbAnnNotDone("ag", "get", "Titre")], { changes: C_CHG7.slice(0, 1) }).concat(openChip("read")),
    "cb-notes-echec-seul": doneWith([cbAnnNotDone("af", "list", "")], { changes: [] }),
    // annotations only: the chip says « 2 », its list has only that row; with no modified file, the words of cas 8
    "cb-notes-seules": doneWith([cbAnnList("an", ANN.slice(0, 2))]).concat(openChip("read")),
    "cb-notes-seules-sans-modif": doneWith([cbAnnList("an", ANN.slice(0, 2))], { changes: [] }).concat(openChip("read")),
    // a list that found none: no chip
    "cb-notes-aucune": doneWith([cbAnnNone("a0")], { changes: [] }),
    // a conversation saved before « notesRead »: its annotation steps count nothing (no chip, never a false number)
    "cb-notes-ancienne": doneWith([cbRead("r0", "src/styles/landing.css"), CBS("an", { title: "A lu 2 annotations", kind: "other", status: "completed", summary: annSum(2) }),
      CBS("ag", { title: "A ouvert l'annotation « Titre »", kind: "other", status: "completed", summary: { verb: "a ouvert", object: "l'annotation « Titre »" } })], { changes: [] }),
    // the host's own messages, live: each step starts, then is finished by an update with its ids; then the turn ends
    "cb-notes-direct": runWith(4, []).concat([
      CBS("an", { title: "Lire les annotations en attente de ce site", kind: "other", status: "in_progress", annotationTool: "list" }), wait(40),
      { type: "toolCallUpdate", id: "an", title: "A lu 2 annotations", kind: "other", status: "completed", annotationTool: "list", summary: annSum(2), notesRead: ANN.slice(0, 2) }, wait(40),
      CBS("ag", { title: "Ouvrir l'annotation « Bouton de paiement »", kind: "other", status: "in_progress", annotationTool: "get" }), wait(40),
      { type: "toolCallUpdate", id: "ag", title: "A ouvert l'annotation « Bouton de paiement »", kind: "other", status: "completed", annotationTool: "get", summary: { verb: "a ouvert", object: "l'annotation « Bouton de paiement »" }, notesRead: [ANN[0]] }, wait(40),
      cbSay("ma", C_ANS), cbEnd2(9000, C_CHG7.slice(0, 1))]),
    // cas 15 (Paper « Validé — Chat compact · B · cas 15 · annotations terminées »): the board's turn, the chip closed / open
    "cb-cas-15": c15(C15()),
    "cb-cas-15-liste": c15(C15()).concat(openChip("ann")),
    // given back only: the return arrow and « 1 non traitée »; a stopped turn's line says « tour arrêté »
    "cb-cas-15-rendues": c15([ND("l7c3yb5pe2qx4mt6ra2vn5wz3k", "released", { note: "Agrandis le logo", reason: "tour arrêté" })]).concat(openChip("ann")),
    // Designer's section 6: done; given back without a reason, no note (the element's name), no note nor name; to precise; dismissed
    "cb-cas-15-etats": c15(C15_STATES()).concat(openChip("ann")),
    // §7.5: a failed answer — « non traitée · l’agent n’a pas pu terminer : … », or without a reason; counted in « non traitées »
    "cb-cas-15-erreur": c15(C15_FAIL(), { changes: [] }).concat(openChip("ann")),
    "cb-cas-15-erreur-en": [() => send({ type: "hello", locale: "en", platform: "windows", strings: C15_EN })].concat(c15(C15_FAIL(), { changes: [] }), openChip("ann")),
    // long words at 320 px: the note cut with « … », the reason wrapped, never cut
    "cb-cas-15-long": c15([ND("p4ya2kq7wm3zt6hc5nr2vd4bx", "resolved", { note: "Aligne le bouton de paiement à droite sur grand écran et en pleine largeur sous 640 px dans le panier" }),
      ND("l7c3yb5pe2qx4mt6ra2vn5wz3k", "released", { note: "Agrandis le logo de l'en-tête sur toutes les pages du site", reason: "Le logo vient d'une image servie par un autre site, je ne peux pas la changer depuis ce projet" })]).concat(openChip("ann")),
    // a conversation saved before « notesDone »: no chip, no error
    "cb-cas-15-ancienne": c15(null),
    // English: the browser's catalog words
    "cb-cas-15-en": [() => send({ type: "hello", locale: "en", platform: "windows", strings: C15_EN })].concat(c15(C15_STATES()), openChip("ann")),
    // cas 1b · commands in mono, « échec » in red, the chip « 2 · 1 échec »
    "cb-cas-1b": doneWith(C_READ6.concat([cbCmd("x0", "npx stylelint \"src/**/*.css\"", true), cbCmd("x1", "npx vitest run src/components/form"), cbFind("s0", "margin: 16px", "src"), cbFind("s1", "*.module.css", "src")])).concat(openChip("cmd")),
    // cas 1c · texts searched in mono, the folder in grey (the number of results is not told by the agents)
    "cb-cas-1c": doneWith(C_READ6.concat([cbCmd("x0", "npm run lint"), cbCmd("x1", "npm test"), cbFind("s0", "--space-", "src"), cbFind("s1", "@media (max-width: 640px)", "src/components/checkout"), cbFind("s2", "<Field", "src/pages")])).concat(openChip("find")),
    // cas 2 · the bubble (hover is played by the test)
    "cb-cas-2": doneWith(C_STD()),
    // cas 5 · a refused step, a failed one
    "cb-cas-5-refus": runWith(19, [cbEdit("e0", "src/styles/Form.module.css", 14, 11), cbSay("m1", "Le bouton a encore une largeur fixe. Je le passe en pleine largeur."),
      CBS("e1", { title: "Edit src/pages/Checkout.tsx", kind: "edit", status: "failed", refused: true, locations: [{ path: "src/pages/Checkout.tsx" }] }),
      cbSay("m2", "D'accord, je garde sa largeur. Je règle seulement l'espace autour."), cbEdit("e2", "src/styles/Address.module.css", null, null, "in_progress")]),
    "cb-cas-5-echec": runWith(19, [cbEdit("e0", "src/styles/Form.module.css", 14, 11), cbCmd("x0", "npm run build", true), cbSay("m1", "Le build bloque sur un import de Field.tsx. Je le corrige."),
      cbEdit("e1", "src/components/Field.tsx", null, null, "in_progress")]),
    "cb-cas-5-attente": runWith(19, [cbEdit("e0", "src/styles/Form.module.css", 14, 11), cbSay("m1", "Le bouton a encore une largeur fixe. Je le passe en pleine largeur."),
      CBS("e1", { title: "Edit src/pages/Checkout.tsx", kind: "edit", status: "pending", locations: [{ path: "src/pages/Checkout.tsx" }], diff: { path: "src/pages/Checkout.tsx", added: 2, removed: 2, lines: [] } }),
      { type: "permission.request", requestId: "p1", turnId: "t1", toolCallId: "e1", title: "Claude veut modifier Checkout.tsx", kind: "edit", diff: { path: "src/pages/Checkout.tsx", added: 2, removed: 2, lines: [{ op: "-", text: "<Row columns={2}>" }, { op: "+", text: "<Row columns={{ base: 1, sm: 2 }}>" }] },
        options: [{ optionId: "allow", name: "Autoriser", kind: "allow_once" }, { optionId: "reject", name: "Refuser", kind: "reject_once" }] }]),
    // a command that failed, then ran again with success: no longer a failure (cas 5 · 5)
    "cb-cas-5-relance": doneWith(C_READ6.slice(0, 4).concat([cbCmd("x0", "npm run build", true), cbCmd("x1", "npm run build"), cbCmd("x2", "npm test", true)]),
      { answer: "C'est fait : sous 640 px, le formulaire passe en une colonne. Un test de Checkout échoue encore, il attend l'ancienne largeur du bouton.", ms: 108000, changes: C_CHG7.slice(0, 3) }).concat(openChip("cmd")),
    // cas 6 · stopped by the user during « Modifie Checkout.tsx… »; the error card
    "cb-cas-6-arrete": [st(conv("Formulaire en une colonne")), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", CB_ASK, today(15, 34), [CB_EL]), cbStart()]
      .concat(C_READ6, [cbFind("s0", "margin: 16px", "src"), cbFind("s1", "*.module.css", "src"), cbSay("m1", "Les espacements sont écrits en dur. Je les remplace par les variables du thème."),
        cbEdit("e0", "src/styles/tokens.css", 6, 0), cbEdit("e1", "src/styles/Form.module.css", 14, 11), cbEdit("e2", "src/components/Field.tsx", 5, 4), cbEdit("e3", "src/pages/Checkout.tsx", null, null, "in_progress"),
        { type: "turn.end", turnId: "t1", stopReason: "cancelled", durationMs: 38000, changes: [cbChg("src/styles/tokens.css", 6, 0), cbChg("src/styles/Form.module.css", 14, 11), cbChg("src/components/Field.tsx", 5, 4)] }]) }],
    "cb-cas-6-erreur": [st(Object.assign({ running: true }, conv("Formulaire en une colonne", { running: true }))), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", CB_ASK, today(15, 34), [CB_EL]), cbStart()]
      .concat(C_READ6, [cbFind("s0", "margin: 16px", "src"), cbFind("s1", "*.module.css", "src"), cbSay("m1", "Les espacements sont écrits en dur. Je les remplace par les variables du thème."),
        cbEdit("e0", "src/styles/tokens.css", 6, 0), cbEdit("e1", "src/styles/Form.module.css", 14, 11), cbEdit("e2", "src/components/Field.tsx", 5, 4), cbEdit("e3", "src/pages/Checkout.tsx", null, null, "in_progress")]) },
      { type: "error", id: "err1", scope: "thread", turnId: "t1", title: "Claude s'est arrêté en route", message: "La connexion avec Claude Code sur cet ordinateur a été perdue.", detail: "exit code 7", actions: [{ id: "retry", label: "Réessayer" }] },
      { type: "turn.end", turnId: "t1", stopReason: "error", durationMs: 52000, changes: [cbChg("src/styles/tokens.css", 6, 0), cbChg("src/styles/Form.module.css", 14, 11), cbChg("src/components/Field.tsx", 5, 4)] }],
    // cas 7 · long names (cut in the middle), a long search, a long announcement (3 lines)
    "cb-cas-7-fil": runWith(41, [...[0, 1, 2, 3, 4, 5].map((i) => cbRead("r" + i, "src/f" + i + ".css")),
      cbSay("m1", "Le formulaire d'adresse mélange trois façons d'espacer : des valeurs en dur, les variables du thème et des marges négatives héritées de l'ancienne grille du site, que je remplace une par une en vérifiant chaque champ."),
      cbEdit("e0", "src/checkout/CheckoutShippingAddressFormValidation.module.css", 14, 11), cbFind("s0", "grid-template-columns: repeat(auto-fill, minmax(240px, 1fr))", "src"),
      cbEdit("e1", "src/address/AddressAutocompleteSuggestions.tsx", null, null, "in_progress")]),
    "cb-cas-7-liste": doneWith(C_STD(), { changes: [cbChg("src/checkout/CheckoutShippingAddressFormValidation.module.css", 14, 11), cbChg("src/address/AddressAutocompleteSuggestions.tsx", 62, 0),
      cbChg("src/styles/tokens.css", 6, 0), cbChg("src/forms/index.tsx", 5, 4), cbChg("src/address/index.tsx", 3, 3), cbChg("src/components/Field.tsx", 8, 6), cbChg("src/styles/breakpoints.css", 8, 4)] }).concat(openChip("mod")),
    "cb-cas-7-pastilles": doneWith([...Array(24)].map((_, i) => cbRead("r" + i, "src/p" + i + ".tsx")).concat([...Array(9)].map((_, i) => cbCmd("x" + i, "npm run check " + i)), [...Array(14)].map((_, i) => cbFind("s" + i, "q" + i, "src"))),
      { answer: "C'est fait : les formulaires du tunnel d'achat utilisent maintenant tous les variables du thème.", ms: 400000, changes: [cbChg("src/a.css", 1000, 700)].concat([...Array(11)].map((_, i) => cbChg("src/b" + i + ".css", i === 0 ? 248 : 0, i === 0 ? 96 : 0))) }),
    // cas 8 · one file (its short preview), no file (the chips say their name)
    "cb-cas-8-un": doneWith(C_READ6.slice(0, 2).concat([cbFind("s0", ".pay", "src")]), { answer: "C'est corrigé : sous 640 px, le bouton « Payer » garde 16 px au-dessus de lui, et ses marges suivent les variables du thème.", ms: 24000,
      changes: [cbChg("src/styles/Button.module.css", 2, 2, { diff: { path: "src/styles/Button.module.css", added: 2, removed: 2, lines: [{ op: "@", text: "@@ -42,4 +42,4 @@ .pay {" }, { op: "-", text: "margin-top: 12px;" }, { op: "+", text: "margin-top: var(--space-4);" }, { op: "-", text: "padding: 10px 20px;" }, { op: "+", text: "padding: var(--space-3) var(--space-5);" }] } })] }).concat(openChip("mod")),
    "cb-cas-8-aucun": doneWith(C_READ6.slice(0, 4).concat([cbCmd("x0", "npm test"), cbFind("s0", "margin", "src"), cbFind("s1", "24px", "src")]), { answer: "Les marges viennent de Form.module.css : chaque champ a 24 px en dur. Rien n'a été modifié.", ms: 18000, changes: [] }),
    // cas 9 · after « Tout annuler », and the conflict
    "cb-cas-9-annule": doneWith(C_STD()).concat([{ type: "turn.undone", turnId: "t1", ok: true }]),
    "cb-cas-9-conflit": doneWith(C_STD()).concat([{ type: "turn.undone", turnId: "t1", ok: false, conflicts: ["src/styles/Form.module.css", "src/components/Field.tsx"] }]),
    // cas 10 · web pages (open in a tab), a move (one of the modified files), an external tool
    "cb-cas-10-pages": doneWith(C_READ6.slice(0, 4).concat([cbFind("s0", "@media", "src"),
      CBS("w0", { title: "Fetch https://developer.mozilla.org/fr/docs/Web/CSS/Media_queries", kind: "fetch", status: "completed", args: { url: "https://developer.mozilla.org/fr/docs/Web/CSS/Media_queries" } }),
      CBS("w1", { title: "Fetch https://web.dev/articles/responsive-web-design-basics", kind: "fetch", status: "completed", args: { url: "https://web.dev/articles/responsive-web-design-basics" } }),
      CBS("mv", { title: "Move Address.tsx", kind: "move", status: "completed", locations: [{ path: "src/address/Address.tsx" }, { path: "src/forms/Address.tsx" }] }),
      CBS("t0", { title: "mcp__browser-annotations-preview__browser_page_capture", kind: "other", status: "completed" })]),
      { answer: "C'est fait. Les champs d'adresse sont rangés dans forms/, et la capture à 375 px confirme qu'ils passent en une colonne.", ms: 108000,
        changes: [cbChg("src/components/Field.tsx", 13, 5), cbChg("src/address/Address.tsx", 0, 40, { status: "deleted", to: "src/forms/Address.tsx" }), cbChg("src/forms/Address.tsx", 40, 0, { status: "created", from: "src/address/Address.tsx" }), cbChg("src/forms/index.tsx", 5, 4)] }).concat(openChip("web")),
    // cas 11 · the agent's words become an announcement when an action follows
    "cb-cas-11": runWith(16, [cbRead("r0", "src/pages/Checkout.tsx"), cbRead("r1", "src/styles/Form.module.css"),
      cbSay("m1", "Les marges du formulaire sont écrites en dur, et la grille garde deux colonnes partout. Je commence par les variables du thème."),
      cbEdit("e0", "src/styles/tokens.css", null, null, "in_progress")]),
  });
  SC["cb-cas-10-deplacement"] = SC["cb-cas-10-pages"].slice(0, 2).concat(openChip("mod"));
  // cas 12 · without what the browser is not told (the page of the annotations, a search's results, a page's title): the
  // lists of cas 1a, 1c and 10 as they are; cas 13 · failures (counted in their type, marked in its list) and refusals (a
  // grey row with the word of their kind, never counted)
  const cbFail = (k, kind, path) => CBS(k, { title: (kind === "read" ? "Read " : "Edit ") + path, kind, status: "failed", locations: [{ path }] });
  // QA (screen readers, Val's go 15 Dec 2026): long names in every list — read, a read that failed, a tool, a search
  SC["cb-noms-longs"] = doneWith([cbRead("r0", "src/checkout/CheckoutShippingAddressFormValidation.module.css"), cbRead("r1", "src/address/AddressAutocompleteSuggestions.tsx"),
    cbFail("r2", "read", "src/configuration/ApplicationEnvironmentConfiguration.json"), cbFind("s0", "grid-template-columns: repeat(auto-fill, minmax(240px, 1fr))", "src/components/checkout"),
    CBS("t0", { title: "mcp__design-system-inspector__inspect_component_accessibility_tree", kind: "other", status: "completed" }),
    CBS("t1", { title: "mcp__design-system-inspector__measure_typography_contrast_ratios", kind: "other", status: "failed" })],
    { answer: "C'est fait.", ms: 30000, changes: [] }).concat(openChip("read"));
  const cbRefused = (k, extra) => CBS(k, Object.assign({ status: "failed", refused: true }, extra));
  const C13_EDITS = [cbEdit("e0", "src/styles/Form.module.css", 14, 11), cbEdit("e1", "src/components/Field.tsx", 4, 3), cbFail("e2", "edit", "src/pages/Checkout.tsx"),
    cbSay("m1", "Checkout.tsx est en lecture seule. Je le laisse et je continue."), cbEdit("e3", "src/styles/Address.module.css", 3, 4)];
  Object.assign(SC, {
    "cb-cas-13-modif-live": runWith(24, C13_EDITS.slice(0, 4).concat([cbEdit("e3", "src/styles/Address.module.css", null, null, "in_progress")])),
    "cb-cas-13-modif": doneWith(C_READ6.slice(0, 4).concat([cbCmd("x0", "npm run lint"), cbCmd("x1", "npm test")], C13_EDITS),
      { changes: [cbChg("src/styles/Form.module.css", 14, 11), cbChg("src/components/Field.tsx", 4, 3), cbChg("src/styles/Address.module.css", 3, 4)] }).concat(openChip("mod")),
    "cb-cas-13-lecture": doneWith([cbRead("r0", "src/pages/checkout/Checkout.tsx"), cbRead("r1", "src/components/form/Form.module.css"), cbFail("r2", "read", "src/config.json"),
      cbSay("m1", "config.json est introuvable. Je prends les réglages dans vite.config.ts."), cbRead("r3", "vite.config.ts"), cbRead("r4", "src/components/form/Field.tsx"),
      cbCmd("x0", "npm run lint"), cbCmd("x1", "npm test")], { changes: C_CHG7.slice(0, 3) }).concat(openChip("read")),
    "cb-cas-13-refus": runWith(32, [cbRead("r0", "src/pages/Checkout.tsx"), cbRefused("x0", { title: "npm run build", kind: "execute", args: { command: "npm run build" } }),
      cbSay("m1", "D'accord, je ne lance pas le build."), cbRefused("r1", { title: "Read notes-client.md", kind: "read", locations: [{ path: "docs/notes-client.md" }] }),
      cbEdit("e0", "src/styles/Form.module.css", null, null, "in_progress")]),
    "cb-cas-13-refus-fin": doneWith([cbRead("r0", "src/pages/Checkout.tsx"), cbRead("r2", "src/styles/Form.module.css"), cbRead("r3", "src/components/Field.tsx"), cbRead("r4", "src/styles/tokens.css"),
      cbRefused("x0", { title: "npm run build", kind: "execute", args: { command: "npm run build" } }), cbRefused("r1", { title: "Read notes-client.md", kind: "read", locations: [{ path: "docs/notes-client.md" }] })], { changes: C_CHG7.slice(0, 3) }),
    "cb-cas-13-refus-web": runWith(41, [cbRead("r0", "src/pages/Checkout.tsx"),
      CBS("w0", { title: "Fetch https://developer.mozilla.org/fr/docs/Web/CSS/Media_queries", kind: "fetch", status: "completed", args: { url: "https://developer.mozilla.org/fr/docs/Web/CSS/Media_queries" } }),
      cbRefused("w1", { title: "Fetch https://web.dev/articles/responsive-web-design", kind: "fetch", args: { url: "https://web.dev/articles/responsive-web-design" } }),
      cbRefused("t0", { title: "mcp__browser-annotations-preview__browser_page_capture", kind: "other" }),
      cbEdit("e0", "src/styles/Form.module.css", null, null, "in_progress")]),
    "cb-cas-13-refus-autres": runWith(44, [cbRefused("mv", { title: "Move Address.tsx", kind: "move", locations: [{ path: "src/address/Address.tsx" }, { path: "src/forms/Address.tsx" }] }),
      cbRefused("dl", { title: "Delete Legacy.tsx", kind: "delete", locations: [{ path: "src/Legacy.tsx" }] }),
      cbRefused("ot", { title: "Switch the grid to subgrid", kind: "other" }),
      cbEdit("e0", "src/styles/Form.module.css", null, null, "in_progress")]),
    "cb-cas-13-refus-web-fin": doneWith([cbRead("r0", "src/pages/Checkout.tsx"),
      CBS("w0", { title: "Fetch https://developer.mozilla.org/fr/docs/Web/CSS/Media_queries", kind: "fetch", status: "completed", args: { url: "https://developer.mozilla.org/fr/docs/Web/CSS/Media_queries" } }),
      cbRefused("w1", { title: "Fetch https://web.dev/articles/responsive-web-design", kind: "fetch", args: { url: "https://web.dev/articles/responsive-web-design" } }),
      cbRefused("t0", { title: "mcp__browser-annotations-preview__browser_page_capture", kind: "other" })], { changes: C_CHG7.slice(0, 3) }),
  });
  SC["cb-cas-12-pages"] = SC["cb-cas-10-pages"];
  // Designer (15 Dec 2026): steps cut by « Arrêter » are not failures. As the host sends them: a step the agent reports failed
  // after the stop — `stopped` (it was running) / `notStarted` (it was not) —, or a step still running when the turn ends
  // « cancelled » (in progress: stopped; pending: never started).
  const STOP = { stopReason: "cancelled" };
  const cbStopCmd = (k, command, extra) => CBS(k, Object.assign({ title: command, kind: "execute", args: { command } }, extra));
  const C_STOPANS = "Je passe le formulaire en une colonne.";
  Object.assign(SC, {
    "cb-arret-commande": doneWith([cbRead("r0", "src/landing.html"), cbCmd("x0", "npm run lint"), cbStopCmd("x1", "npm run build", { status: "failed", stopped: true }),
      cbEdit("e0", "src/styles/landing.css", null, null, "in_progress")], { answer: C_STOPANS, ms: 38000, changes: [], end: STOP }).concat(openChip("cmd")),
    "cb-arret-pas-commence": doneWith([cbRead("r0", "src/landing.html"), cbCmd("x0", "npm run lint"), cbStopCmd("x1", "npm run build", { status: "in_progress" }),
      cbStopCmd("x2", "npm test", { status: "pending" }), cbStopCmd("x3", "npm run e2e", { status: "failed", notStarted: true }),
      CBS("s0", { title: "Search grid", kind: "search", status: "pending", args: { pattern: "grid" } })], { answer: C_STOPANS, ms: 21000, changes: [], end: STOP }).concat(openChip("cmd")),
    "cb-arret-tout": doneWith([cbRead("r0", "src/landing.html"), cbStopCmd("x0", "npm run build", { status: "failed", stopped: true }), cbStopCmd("x1", "npm test", { status: "in_progress" })],
      { answer: C_STOPANS, ms: 12000, changes: [], end: STOP }).concat(openChip("cmd")),
    "cb-arret-et-echec": doneWith([cbRead("r0", "src/landing.html"), cbCmd("x0", "npm run lint"), cbCmd("x1", "npx stylelint src", true), cbStopCmd("x2", "npm run build", { status: "failed", stopped: true }),
      CBS("s0", { title: "Search grid", kind: "search", status: "failed", stopped: true, args: { pattern: "grid", path: "src" } }),
      CBS("w0", { title: "Fetch", kind: "fetch", status: "failed", stopped: true, args: { url: "https://web.dev/learn/css" } })], { answer: C_STOPANS, ms: 44000, changes: [], end: STOP }).concat(openChip("cmd")),
  });
  // cas 14 · failures of the other steps: a search, a page, a tool that could not happen, a command that ran then failed
  const cbFailed = (k, extra) => CBS(k, Object.assign({ status: "failed" }, extra));
  const C14 = [cbRead("r0", "src/pages/Checkout.tsx"), cbRead("r1", "src/components/Field.tsx"), cbRead("r2", "src/styles/Form.module.css"),
    cbFailed("s0", { title: "Search (max-width", kind: "search", args: { pattern: "(max-width", path: "src" } }), cbFind("s1", "@media", "src"),
    cbFailed("w0", { title: "Fetch https://web.dev/learn/css", kind: "fetch", args: { url: "https://web.dev/learn/css" } }),
    cbFailed("t0", { title: "mcp__browser-annotations-preview__browser_page_capture", kind: "other" }),
    cbCmd("x0", "npm run build", true), cbSay("m1", "Le build ne trouve pas vite.config.ts. Je regarde ailleurs.")];
  Object.assign(SC, {
    "cb-cas-14-direct": runWith(38, C14.concat([CBS("x1", { title: "npm run typecheck", kind: "execute", status: "in_progress", args: { command: "npm run typecheck" } })])),
    "cb-cas-14": doneWith(C14.concat([cbCmd("x1", "npm run typecheck")]), { answer: "C'est fait : sous 640 px, le formulaire passe en une colonne. Le build échoue encore (vite.config.ts introuvable), le typecheck passe.",
      ms: 126000, changes: [cbChg("src/styles/Form.module.css", 14, 7), cbChg("src/components/Field.tsx", 4, 2)] }).concat(openChip("cmd")),
    // cas 14 · 3: the bubble of a chip that has only failures — one of each type, several, and too long for one line
    "cb-cas-14-bulles-un": doneWith([cbFail("r0", "read", "src/config.json"), cbCmd("x0", "npm run build", true),
      cbFailed("s0", { title: "Search (max-width", kind: "search", args: { pattern: "(max-width", path: "src" } }),
      cbFailed("w0", { title: "Fetch https://web.dev", kind: "fetch", args: { url: "https://web.dev/" } }),
      cbFailed("t0", { title: "mcp__browser-annotations-preview__browser_page_capture", kind: "other" }), cbFail("e0", "edit", "src/pages/Checkout.tsx")],
      { answer: "Rien n'a pu se faire.", ms: 9000, changes: [] }),
    // the two examples of the board (cas 14 · 3): hover on a lone failed command; keyboard on two pages that failed
    "cb-cas-14-3-survol": doneWith([cbRead("r0", "vite.config.ts"), cbRead("r1", "package.json"), cbCmd("x0", "npm run build", true)],
      { answer: "Le build échoue : vite.config.ts est introuvable. Je n'ai rien changé, dis-moi où est la config.", ms: 41000, changes: [] }),
    "cb-cas-14-3-focus": doneWith([cbFailed("w0", { title: "Fetch", kind: "fetch", args: { url: "https://web.dev/learn/css" } }),
      cbFailed("w1", { title: "Fetch", kind: "fetch", args: { url: "https://developer.mozilla.org/fr/docs/Web/CSS" } })],
      { answer: "C'est fait avec ce que je connais déjà : les deux pages de doc n'ont pas pu s'ouvrir.", ms: 64000, changes: [cbChg("src/styles/Form.module.css", 2, 1)] }),
    "cb-cas-14-bulles-plusieurs": doneWith([cbFail("e0", "edit", "src/pages/Checkout.tsx"), cbFail("e1", "edit", "src/pages/Cart.tsx"),
      cbFailed("w0", { title: "Fetch https://web.dev/learn/css", kind: "fetch", args: { url: "https://web.dev/learn/css" } }),
      cbFailed("w1", { title: "Fetch https://developer.mozilla.org/fr/docs/Web/CSS", kind: "fetch", args: { url: "https://developer.mozilla.org/fr/docs/Web/CSS" } }),
      cbFailed("t0", { title: "mcp__browser-annotations-preview__browser_page_capture", kind: "other" }), cbFailed("t1", { title: "mcp__github__create_issue", kind: "other" }),
      cbCmd("x0", "npm run build", true), cbCmd("x1", "npm test", true)], { answer: "Rien n'a pu se faire.", ms: 9000, changes: [] }),
    "cb-cas-14-bulles-longues": doneWith([cbCmd("x0", "npx vitest run src/components/checkout/shipping-address --reporter=verbose --coverage", true),
      cbFail("r0", "read", "src/checkout/CheckoutShippingAddressFormValidation.module.css"),
      cbFailed("w0", { title: "Fetch", kind: "fetch", args: { url: "https://developer.mozilla.org/fr/docs/Web/CSS/CSS_media_queries/Using_media_queries" } })],
      { answer: "Rien n'a pu se faire.", ms: 9000, changes: [] }),
    "cb-cas-14-que-echecs": doneWith([cbRead("r0", "src/pages/Checkout.tsx"), cbFail("e0", "edit", "src/pages/Checkout.tsx")],
      { answer: "Je n'ai rien changé : Checkout.tsx est en lecture seule. Rends-le modifiable et je recommence.", ms: 32000, changes: [] }).concat(openChip("mod")),
  });
  // « Ton agent » (worker B): the first message's block while no agent is ready (Paper 22N3-0), from `agents.setup` as
  // src/chat-ton-agent.h sends it (the words are the host's catalogue). `ta(...)` builds one; the rows from the agents' one status.
  const TA_ROW = {
    absent: () => ({ icon: "download", ink: "grey", status: "Pas installé", action: { id: "install", label: "Installer", strong: true } }),
    desktop: () => ({ icon: "download", ink: "grey", status: "Pas installé", note: "L'appli Claude est installée, mais le chat a besoin de Claude Code (même compte).", action: { id: "install", label: "Installer", strong: true } }),
    old: () => ({ icon: "download", ink: "grey", status: "Version trop ancienne", action: { id: "install", label: "Mettre à jour", strong: true } }),
    installing: () => ({ icon: "download", ink: "accent", animate: true, status: "Installation…" }),
    signedOut: () => ({ icon: "wifi", ink: "grey", status: "Pas connecté", action: { id: "signIn", label: "Se connecter", strong: true } }),
    signingIn: () => ({ icon: "wifi", ink: "accent", status: "Connexion…", action: { id: "cancel", label: "Annuler", strong: false } }),
    failed: () => ({ icon: "error", ink: "danger", status: "Échec de l'installation", manual: "Installer moi-même ↗", action: { id: "retry", label: "Réessayer", strong: false } }),
    signInFailed: () => ({ icon: "error", ink: "danger", status: "Échec de la connexion", action: { id: "retry", label: "Réessayer", strong: false } }),
    // QC chat 5 / 9: the reason under the state (the host's catalogue), its raw cause for the tooltip, the copy line
    network: () => ({ icon: "error", ink: "danger", status: "Échec de l'installation", manual: "Installer moi-même ↗", action: { id: "retry", label: "Réessayer", strong: false },
                      reason: "Pas d’accès à Internet (ou proxy bloquant). Vérifiez votre réseau, puis réessayez.", detail: "Invoke-RestMethod: The remote name could not be resolved: 'claude.ai'" }),
    policy: () => ({ icon: "error", ink: "danger", status: "Échec de l'installation", manual: "Installer moi-même ↗", action: { id: "retry", label: "Réessayer", strong: false }, manualFirst: true,
                     reason: "PowerShell est bloqué par une règle de l’administrateur. Installez Claude Code vous-même, ou demandez au service informatique." }),
    signInLate: () => ({ icon: "error", ink: "danger", status: "Échec de la connexion", action: { id: "retry", label: "Réessayer", strong: false },
                         reason: "Connexion au compte non terminée en 15 minutes. Réessayez, puis terminez-la dans la page qui s’ouvre." }),
    copied: () => Object.assign(TA_ROW.network(), { copy: { ok: true, text: "Commande copiée : collez-la dans PowerShell." } }),
    refused: () => Object.assign(TA_ROW.network(), { copy: { ok: false, text: "Copie impossible. Copiez la commande depuis la page officielle avec Ctrl+C.", detail: "Clipboard refused: Access is denied. (5)" } }),
  };
  const RAF2 = () => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));   // the next message in a frame of its own
  const MARK = () => { window.__mark = posted.length; };   // a scenario's checkpoint: what the page posted until then
  const ta = (claude, codex, over) => Object.assign({ type: "agents.setup", show: true, title: "Choisissez votre agent", body: "Le chat utilise Claude Code ou Codex, installés sur cet ordinateur.",
    note: "Claude Code demande un compte Claude payant (Pro, Max, Team ou Enterprise).", accent: "#0099A0", hint: "Connectez un agent pour envoyer",
    rows: [Object.assign({ id: "claude", name: "Claude Code" }, TA_ROW[claude]()), Object.assign({ id: "codex", name: "Codex" }, TA_ROW[codex]())] }, over || {});
  // the chat's own view of the same status (A's src/chat-agent-status.h)
  const TA_AGENTS = { agents: [Object.assign({}, CLAUDE, { status: "notInstalled", detail: "Pas installé", models: [] }), Object.assign({}, CODEX, { status: "notConnected", detail: "Pas connecté", models: [] })], agentId: "claude-code" };
  Object.assign(SC, {
    "ta-premier-message": [st(TA_AGENTS), { type: "thread.reset", conversationId: "new", items: [] }, ta("absent", "signedOut")],
    "ta-installation": [st(TA_AGENTS), { type: "thread.reset", conversationId: "new", items: [] }, ta("installing", "signedOut")],
    "ta-erreur": [st(TA_AGENTS), { type: "thread.reset", conversationId: "new", items: [] }, ta("failed", "signedOut")],
    "ta-desktop": [st(TA_AGENTS), { type: "thread.reset", conversationId: "new", items: [] }, ta("desktop", "absent")],
    "ta-connexion": [st(TA_AGENTS), { type: "thread.reset", conversationId: "new", items: [] }, ta("old", "signingIn")],
    "ta-raison": [st(TA_AGENTS), { type: "thread.reset", conversationId: "new", items: [] }, ta("network", "signInLate")],   // QC chat 5
    "ta-raison-regle": [st(TA_AGENTS), { type: "thread.reset", conversationId: "new", items: [] }, ta("policy", "signedOut")],   // QC chat 5: PowerShell blocked
    "ta-copie": [st(TA_AGENTS), { type: "thread.reset", conversationId: "new", items: [] }, ta("copied", "signedOut")],   // QC chat 9
    "ta-copie-refusee": [st(TA_AGENTS), { type: "thread.reset", conversationId: "new", items: [] }, ta("refused", "signedOut")],   // QC chat 9
    "ta-connexion-echec": [st(TA_AGENTS), { type: "thread.reset", conversationId: "new", items: [] }, ta("absent", "signInFailed")],
    "ta-pret": [st(), { type: "thread.reset", conversationId: "new", items: [] }, ta("absent", "signedOut", { show: false })],
    "ta-fil": [st(TA_AGENTS), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", "Plus grand")] }, ta("absent", "signedOut")],
    "c-ta-premier-message": [LAY(), st(TA_AGENTS), { type: "thread.reset", conversationId: "new", items: [] }, ta("absent", "signedOut")],
    "c-ta-erreur": [LAY(), st(TA_AGENTS), { type: "thread.reset", conversationId: "new", items: [] }, ta("failed", "signedOut")],
    // A bubble opening as the host sends it, each message in its own frame (journeys C1, night of 25/11): the block's
    // message must never publish the bubble's size before the conversation is in (it flashed empty at 105 px, then 256).
    // the host's opening order since: state, thread, then the block; then the block sent again (an agent's state changed)
    // (MARK: what was posted until then; the block's messages after it must post no size)
    "c-ta-ouverture-pret": [LAY(), st(), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", "Plus grand")] }, RAF2, MARK,
                            ta("absent", "signedOut", { show: false }), RAF2, ta("absent", "signedOut", { show: false }), RAF2],
    "c-ta-ouverture-pas-pret": [LAY(), st(TA_AGENTS), { type: "thread.reset", conversationId: "new", items: [] }, ta("absent", "signedOut"), RAF2, MARK,
                                ta("absent", "signedOut"), RAF2, ta("absent", "signedOut"), RAF2],
    "ta-ouverture-pret": [st(), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", "Plus grand")] }, ta("absent", "signedOut", { show: false }), RAF2, ta("absent", "signedOut", { show: false }), RAF2],
  });

  // #128 v2 (Paper « #128 Menu des modèles · v2 ancien menu + groupes (maquette prête) »): the old menu with a header per
  // agent, the latest models first, the others under « Plus de modèles », in the panel and in the comment bubble. The model
  // names are this fake host's agents' (the board's names are only examples): the page writes none of its own.
  // tests/chat-panel/model_menu_128.py drives these.
  const CLAUDE_A = Object.assign({}, CLAUDE, { models: [{ id: "opus", label: "Opus 5.5" }, { id: "sonnet", label: "Sonnet 5.5", isDefault: true }, { id: "fable", label: "Fable 5.2" }, { id: "haiku", label: "Haiku 5.5" },
    { id: "opus-5", label: "Opus 5" }, { id: "sonnet-5", label: "Sonnet 5" }, { id: "opus-4.6", label: "Opus 4.6" }, { id: "sonnet-4.6", label: "Sonnet 4.6" }, { id: "haiku-4.5", label: "Haiku 4.5" }] });
  const CODEX_A = Object.assign({}, CODEX, { models: [{ id: "gpt-5.5", label: "GPT-5.5" }, { id: "gpt-5.5-mini", label: "GPT-5.5 mini" },
    { id: "gpt-5.4", label: "GPT-5.4" }, { id: "gpt-5.4-mini", label: "GPT-5.4 mini" }, { id: "gpt-5.3-codex", label: "GPT-5.3-Codex" }] });
  const AGENTS_A = (codex) => ({ agents: [CLAUDE_A, Object.assign({}, CODEX_A, codex || {})] });
  // the bubble at an edge of the page area: `room` (CSS px from the surface to the page area's edges, as the host measures
  // it) and the window's margin there (window.__grant caps the inset, as a screen edge does)
  const EDGE = {
    haut: { room: { top: 8, right: 700, bottom: 620, left: 300 }, grant: { top: 8 } },
    bas: { room: { top: 620, right: 700, bottom: 8, left: 300 }, grant: { bottom: 8 } },
    gauche: { room: { top: 300, right: 900, bottom: 300, left: 8 }, grant: { left: 8 } },
    droite: { room: { top: 300, right: 8, bottom: 300, left: 900 }, grant: { right: 8 } },
    // Val's trial (0.3.833): near the banner, little room under it either (a short window): above nor under holds it
    serre: { room: { top: 24, right: 700, bottom: 200, left: 300 }, grant: { top: 24 } },
  };
  const edge = (k, then) => [() => { window.__grant = EDGE[k].grant; }, LAY({ maxWidth: 320, room: EDGE[k].room }), st(Object.assign(AGENTS_A(), conv("Bouton de paiement"))),
    { type: "thread.reset", conversationId: "c1", items: cDoneItems() }].concat([wait(30), click(".model .m"), wait(80)], then || []);
  const OFF = { status: "notConnected", detail: "Pas connecté", authMethods: [{ id: "chatgpt", label: "ChatGPT" }] };
  const withChat = (over) => [st(Object.assign(AGENTS_A(), conv("Bouton de paiement"), over || {})), { type: "thread.reset", conversationId: "c1", items: [userMsg("u1", ASK)].concat(doneTurn("t1")) }];
  const openModels = [wait(30), click(".model .m"), wait(80)];
  Object.assign(SC, {
    "128-panneau": withChat().concat(openModels),
    "128-panneau-vide": [st(AGENTS_A()), { type: "thread.reset", conversationId: "new", items: [] }].concat(openModels),
    "128-codex-non-connecte": withChat(AGENTS_A(OFF)).concat(openModels),
    "128-codex-pas-installe": withChat(AGENTS_A({ status: "notInstalled", detail: "Pas installé", models: [] })).concat(openModels),
    "128-codex-erreur": withChat(AGENTS_A({ status: "error", detail: "Codex est trop ancien" })).concat(openModels),
    "128-effort": withChat().concat(openModels, [click(".menu .mi[data-key='effort']"), wait(80)]),
    // #129 in the new list: providers ready, no model said yet — each group names the model its agent will use
    "128-modeles-inconnus": [st({ agents: [Object.assign({}, CLAUDE, { models: [] }), Object.assign({}, CODEX, { models: [] })], model: null, efforts: [], effort: null }),
      { type: "thread.reset", conversationId: "new", items: [] }].concat(openModels),
    "128-codex-choisi": withChat({ agentId: "codex", model: "gpt-5.5", efforts: [{ id: "medium", label: "Medium" }, { id: "high", label: "High" }] }).concat(openModels),
    "c-128-bulle": [LAY({ maxWidth: 320 }), st(Object.assign(AGENTS_A(), conv("Bouton de paiement"))), { type: "thread.reset", conversationId: "c1", items: cDoneItems() }].concat(openModels),
    "c-128-bulle-vide": [LAY({ maxWidth: 320 }), st(AGENTS_A()), { type: "thread.reset", conversationId: "new", items: [] }].concat(openModels),
    "c-128-bulle-non-connecte": [LAY({ maxWidth: 320 }), st(Object.assign(AGENTS_A(OFF), conv("Bouton de paiement"))), { type: "thread.reset", conversationId: "c1", items: cDoneItems() }].concat(openModels),
    "c-128-bulle-effort": [LAY({ maxWidth: 320 }), st(Object.assign(AGENTS_A(), conv("Bouton de paiement"))), { type: "thread.reset", conversationId: "c1", items: cDoneItems() }].concat(openModels, [click(".menu .mi[data-key=effort]"), wait(120)]),
    "c-128-modeles-inconnus": [LAY({ maxWidth: 320 }), st({ agents: [Object.assign({}, CLAUDE, { models: [] }), Object.assign({}, CODEX, { models: [] })], model: null, efforts: [], effort: null }),
      { type: "thread.reset", conversationId: "new", items: [] }].concat(openModels),
    // #128 v2: « Plus de modèles » — the panel's list replaces the menu; the bubble's opens beside it
    "128-panneau-plus": withChat().concat(openModels, [click(".menu .mi[data-key='more']"), wait(80)]),
    "c-128-bulle-plus": [LAY({ maxWidth: 320 }), st(Object.assign(AGENTS_A(), conv("Bouton de paiement"))), { type: "thread.reset", conversationId: "c1", items: cDoneItems() }].concat(openModels, [click(".menu .mi[data-key=more]"), wait(120)]),
    // #128: the bubble at each edge of the page area, its menu then each sub-menu (never cut by the bubble)
    "c-128-bord-haut": edge("haut"), "c-128-bord-bas": edge("bas"), "c-128-bord-gauche": edge("gauche"), "c-128-bord-droite": edge("droite"), "c-128-bord-serre": edge("serre"),
    "c-128-bord-haut-plus": edge("haut", [click(".menu .mi[data-key=more]"), wait(120)]), "c-128-bord-bas-plus": edge("bas", [click(".menu .mi[data-key=more]"), wait(120)]),
    "c-128-bord-gauche-plus": edge("gauche", [click(".menu .mi[data-key=more]"), wait(120)]), "c-128-bord-droite-plus": edge("droite", [click(".menu .mi[data-key=more]"), wait(120)]),
    "c-128-bord-serre-plus": edge("serre", [click(".menu .mi[data-key=more]"), wait(120)]),
    "c-128-bord-droite-effort": edge("droite", [click(".menu .mi[data-key=effort]"), wait(120)]), "c-128-bord-bas-effort": edge("bas", [click(".menu .mi[data-key=effort]"), wait(120)]),
  });
  function bigThread(n) {
    const out = [];
    for (let i = 0; i < n; i++) {
      out.push({ type: "message.user", id: "u" + i, text: "Demande numéro " + i + " : ajuste la marge de la carte " + i + ".", at: new Date(Date.now() - (n - i) * 60000).toISOString(), elements: [] });
      out.push({ type: "turn.start", turnId: "t" + i, model: "Sonnet 5.5", effort: "Élevé" });
      out.push({ type: "message.agentChunk", turnId: "t" + i, messageId: "m" + i, text: "J'ai changé la marge de **16 px** à `24 px` dans card.css. Voici le détail :\n\n- carte " + i + "\n- rien d'autre" });
      out.push({ type: "toolCall", turnId: "t" + i, id: "r" + i, title: "A lu card.css", kind: "read", status: "completed" });
      out.push({ type: "turn.end", turnId: "t" + i, stopReason: "end_turn", durationMs: 5000, changes: [{ path: "card.css", status: "modified", added: 1, removed: 1 }], checkpointId: "cp" + i, undoable: true });
    }
    return out;
  }
  // streaming helper for the perf test: words at ~60 Hz for `ms`
  window.devHost.stream = (ms) => new Promise((done) => {
    const words = ("Le texte arrive au fil de l'eau sans animation par mot. Chaque phrase terminée est annoncée aux lecteurs d'écran. " +
                   "Le fil suit tant qu'on est en bas, et `le code` reste lisible. ").split(" ");
    let k = 0; const t0 = performance.now();
    const step = () => {
      if (performance.now() - t0 > ms) { send({ type: "turn.end", turnId: "t1", stopReason: "end_turn", durationMs: ms }); done(k); return; }
      send({ type: "message.agentChunk", turnId: "t1", messageId: "m1", text: words[k % words.length] + " " + (k % 40 === 39 ? "\n\n" : "") }); k++;
      setTimeout(step, 16);
    };
    step();
  });

  // ------------------------------------------------------------------ host side of the protocol
  let turnSeq = 100;
  function onPanel(m) {
    switch (m.type) {
      case "ready": run(); break;
      case "mention.query": send({ type: "mentions", query: m.query, elements: [EL, EL2], files: [{ path: "Checkout.tsx", dir: "src/pages" }] }); break;
      case "history.open": if (!window.__historyLoaded) send({ type: "history", items: [] }); break;
      // QC chat 13: the files that would go back, said at the editor's opening (a test may set its own); the send waits for the test's answer
      case "message.editOpen": send({ type: "edit.files", messageId: m.messageId, files: window.__editFiles || ["src/styles/checkout.css"] }); break;
      case "setModel":   // another provider's model: the host starts a new conversation with that agent
        if (m.agentId && m.agentId !== (window.__agentId || "claude-code")) { window.__agentId = m.agentId; send({ type: "state", agentId: m.agentId, model: m.id, conversation: null }); send({ type: "thread.reset", conversationId: "new", items: [] }); }
        else send({ type: "state", model: m.id });
        break;
      case "setEffort": send({ type: "state", effort: m.id }); break;
      case "setMode": send({ type: "state", mode: m.id }); break;
      case "copy": if (window.__copyOk !== null) send({ type: "copy.done", ok: window.__copyOk !== false }); break;   // a test sets false (refused) or null (it answers itself)
      case "pickElement": send({ type: "pick.state", active: !!m.active }); break;
      case "setAgent": send({ type: "state", agentId: m.id, model: m.id === "codex" ? "terra" : "sonnet", conversation: null }); send({ type: "thread.reset", conversationId: "new", items: [] }); break;
      case "checkpoint.viewChanges": if (window.__noChangesDiff) break; send({ type: "changes.diff", turnId: m.turnId, diffs: /^c-/.test(window.__scenarioName || "") && window.__scenarioName !== "c-diff-plusieurs-fichiers" ? [C_DIFF] : FULL_DIFFS }); break;
      // bubble layout: the fake host's window follows the bubble (a real host resizes the WebView)
      // B 1.9: the overflow asked around the surface is granted (window.__grant caps a side, to play a screen edge) and
      // answered with `layout {open: false, inset}`, as the real host does
      // cv3 (R19): the host's window is always larger than the surface — a fixed transparent margin of up to 400 px on each
      // side (window.__grant caps a side, to play a screen edge); `layout {open: false, inset}` gives it after each
      // bubble.size. The overflow asked only sets the visible and clickable region (not played here).
      case "bubble.size": {
        // sauts (15 Dec 2026): the real host answers one message later (window.__hostLag images; the page's frames are
        // drawn meanwhile), sets its region when it gets the size (window.__region, device px of the window as
        // chat-bubble.h Reframe rounds them), says the height it placed (`height`) and, once the opening is
        // acknowledged, shows the surface (`bubble.shown`, window.__revealLag ms later: its measure of the element)
        const answer = () => {
          const g = window.__grant || {}, side = (k) => Math.max(0, Math.min(400, g[k] == null ? 400 : g[k]));
          const inset = { top: side("top"), right: side("right"), bottom: side("bottom"), left: side("left") };
          // R19: a bubble above its element keeps its bottom: its window is as tall as it may grow, its top moves
          if (lastLay.side === "above" && !m.resized && !window.__flatInsets) inset.top += Math.max(0, (lastLay.maxHeight || 520) - m.height);
          window.__inset = inset; window.__surface = { width: m.width, height: m.height };
          const k = window.devicePixelRatio || 1, px = (c) => Math.floor(c * k + 0.5);
          const ot = Math.min(m.overflowTop || 0, inset.top), ol = Math.min(m.overflowLeft || 0, inset.left), ob = Math.min(m.overflowBottom || 0, inset.bottom), orr = Math.min(m.overflowRight || 0, inset.right);
          window.__region = { x: inset.left - ol, y: inset.top - ot, width: m.width + ol + orr, height: m.height + ot + ob,
            dev: { left: px(inset.left) - px(ol), top: px(inset.top) - px(ot), right: px(inset.left) + Math.round(m.width * k) + px(orr), bottom: px(inset.top) + Math.round(m.height * k) + px(ob) } };
          (window.__regions = window.__regions || []).push([performance.now(), window.__region.dev]);
          return () => {
          document.documentElement.style.width = (m.width + inset.left + inset.right) + "px"; document.documentElement.style.height = (m.height + inset.top + inset.bottom) + "px";
          send({ type: "layout", mode: "bubble", open: false, maxWidth: lastLay.maxWidth, maxHeight: lastLay.maxHeight, side: lastLay.side, element: lastLay.element, inset, height: m.height });
          // region handshake (as the real host, chat-host-ui.h): the region of this size is set — answered after the layout
          if (!window.__oldHost && !window.__noRegionAck && Number.isSafeInteger(m.seq)) send({ type: "bubble.region", seq: m.seq });
          if (waitingAck) {
            waitingAck = false;
            const show = () => { window.__shownAt = performance.now(); if (bubbleOn) send({ type: "bubble.shown" }); };
            if (window.__revealLag) setTimeout(show, window.__revealLag); else show();
          }
          };
        };
        // the host gets the size after window.__hostLag images and sets its region at once; its answer reaches the page
        // window.__answerLag images later. Late host (its UI thread held up): window.__hostLagMs / __answerLagMs, in ms
        const later = (n, ms, fn) => {
          if (ms > 0) { setTimeout(() => later(n, 0, fn), ms); return; }
          if (!n) { fn(); return; } const f = () => { if (--n > 0) requestAnimationFrame(f); else fn(); }; requestAnimationFrame(f);
        };
        later(window.__hostLag || 0, window.__hostLagMs || 0, () => { const send2 = answer(); later(window.__answerLag || 0, window.__answerLagMs || 0, send2); });
        break;
      }
      case "bubble.sideOut": sideLand(); break;
      case "close": if (bubbleOn && window.__scenarioName === "interactive") setTimeout(() => { send(LAY()); send({ type: "focus", target: "composer" }); }, 700); break;
      case "retry": if (window.__scenarioName === "interactive") fakeTurn("Réessayer"); break;
      case "queue.remove": send({ type: "queue", items: [] }); break;
      case "pickElement": send({ type: "pick.state", active: m.active }); if (m.active) setTimeout(() => send({ type: "element.attached", element: EL }), 600); break;
      case "attachImage": send({ type: "attachment.added", attachment: { id: "img" + Date.now(), kind: "image", name: m.name || "capture.png", thumb: thumbPng() } }); break;
      case "send": {
        if (window.__scenarioName === "interactive" || !window.__scenarioName) fakeTurn(m.text);
        break;
      }
      case "stop": send({ type: "turn.end", turnId: curTurn || "t" + turnSeq, stopReason: "cancelled", durationMs: 1000 }); send({ type: "state", running: false }); break;
      case "permission.respond": send({ type: "state", running: true }); break;
      case "newChat": send({ type: "state", conversation: null }); send({ type: "thread.reset", conversationId: "new", items: [] }); break;
      default: break;
    }
  }
  // QA (sauts « changement de côté »): the bubble's window on the screen — the page drawn in a box moved by `translate`, so the
  // surface's rectangle is where a real window would show it — and the host's two ways of changing side: lot 4's 120 ms glide
  // of the window (before), or now: `bubble.side out`, the page's `bubble.sideOut`, the window placed, `bubble.side in`.
  // « reduced »: placed at once, nothing sent. window.__flatInsets keeps the 400 px margins on every side (the place is the box's).
  const bubbleAt = (x, y) => { document.documentElement.style.translate = (x - 400) + "px " + (y - 400) + "px"; window.__at = [x, y]; };
  let swap = null, glideRaf = 0;
  function sideLand() {
    if (!swap) return;
    const s2 = swap; swap = null;
    bubbleAt(s2.x, s2.y);
    send(Object.assign({}, lastLay, { type: "layout", mode: "bubble", open: false, side: s2.to, inset: { top: 400, right: 400, bottom: 400, left: 400 } }));
    send({ type: "bubble.side", phase: "in", side: s2.to, moved: true });
  }
  window.__bubbleAt = bubbleAt;
  window.__sideChange = (to, x, y, mode) => {
    if (mode === "glide") {
      cancelAnimationFrame(glideRaf);
      const [x0, y0] = window.__at || [x, y], t0 = performance.now();
      send(Object.assign({}, lastLay, { type: "layout", mode: "bubble", open: false, side: to, inset: { top: 400, right: 400, bottom: 400, left: 400 } }));
      const step = () => { const t = Math.min(1, (performance.now() - t0) / 120), left = Math.pow(1 - t, 3);
        bubbleAt(x + (x0 - x) * left, y + (y0 - y) * left); if (t < 1) glideRaf = requestAnimationFrame(step); };
      step(); return;
    }
    if (mode === "reduced") { bubbleAt(x, y); send(Object.assign({}, lastLay, { type: "layout", mode: "bubble", open: false, side: to, inset: { top: 400, right: 400, bottom: 400, left: 400 } })); return; }
    if (swap) {   // already fading out: the room came back (back to its side), or another side
      if (to === swap.from) { swap = null; send({ type: "bubble.side", phase: "in", side: to }); return; }
      swap.to = to; swap.x = x; swap.y = y; return;
    }
    swap = { from: lastLay.side, to, x, y };
    send({ type: "bubble.side", phase: "out", side: lastLay.side });
  };
  function fakeTurn(text) {
    const id = "t" + (++turnSeq);
    send({ type: "message.user", id: "u" + turnSeq, text, at: new Date().toISOString(), elements: [] });
    send({ type: "state", running: true, conversation: { id: "c1", title: text.slice(0, 40), running: true } });
    send({ type: "turn.start", turnId: id, model: "Sonnet 5.5", effort: "Élevé", at: new Date().toISOString() });
    send({ type: "toolCall", turnId: id, id: id + "r", title: "Lit checkout.css…", kind: "read", status: "in_progress" });
    setTimeout(() => send({ type: "toolCallUpdate", id: id + "r", status: "completed", title: "A lu checkout.css" }), 600);
    const answer = "D'accord. Je regarde le fichier puis je propose un changement. ";
    answer.split(" ").forEach((w, i) => setTimeout(() => send({ type: "message.agentChunk", turnId: id, messageId: id + "m", text: w + " " }), 800 + i * 60));
    setTimeout(() => { send({ type: "turn.end", turnId: id, stopReason: "end_turn", durationMs: 2000, changes: CHANGES, checkpointId: "cp" + id, undoable: true }); send({ type: "state", running: false, conversation: { id: "c1", title: text.slice(0, 40) } }); }, 1600);
  }

  async function run() {
    const name = new URLSearchParams(location.search).get("scenario") || "interactive";
    window.__scenarioName = name;
    // window.__hello (set by a test before the page): its fields replace the greeting's (locale, the catalog's strings)
    send(Object.assign({ type: "hello", locale: "fr", platform: "windows", bubbleShown: !window.__oldHost, regionAck: !window.__oldHost && !window.__noRegionAck }, window.__hello || {}));
    // dev.html?layout=bubble (no scenario): the interactive fake host in the comment-mode bubble
    const bubble = new URLSearchParams(location.search).get("layout") === "bubble";
    const steps = SC[name] || (bubble ? [LAY()] : []).concat([st(), { type: "thread.reset", conversationId: "new", items: [] }]);
    if (name === "6.7b-historique") window.__historyLoaded = true;
    for (const s of steps) {
      if (typeof s === "function") await s();
      else send(s);
      await new Promise((r) => setTimeout(r, 0));
    }
    await new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
    window.__scenarioDone = true;
  }
  window.__scenarios = Object.keys(SC);

})();
