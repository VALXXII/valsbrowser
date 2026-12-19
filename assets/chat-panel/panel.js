// Chat panel (internal page). Talks only to the host through chrome.webview messages; protocol v1
// is specified in design/chat-panel.md. No network, no storage, no eval, and nothing received is
// ever parsed as HTML: text goes through textContent and markdown.js.
"use strict";
(function () {
  const V = 1;
  const BUILD = "chat-panel-1";
  const ID = /^[A-Za-z0-9._:-]{1,128}$/;
  const IMG = /^data:image\/(png|jpeg|webp|gif);base64,[A-Za-z0-9+/=]+$/;
  const KINDS = ["button", "link", "text", "heading", "image", "video", "icon", "input", "select", "checkbox", "form", "list", "table", "block"];
  const reduceMQ = window.matchMedia("(prefers-reduced-motion: reduce)");

  // ---------------------------------------------------------------- tiny DOM helpers
  function h(tag, props, ...kids) {
    const n = typeof tag === "string" ? document.createElement(tag) : tag;
    if (props) for (const k in props) {
      const v = props[k];
      if (v == null || v === false) continue;
      if (k === "class") n.className = v;
      else if (k === "text") n.textContent = v;
      else if (k === "title") continue;   // B 1.9 (audit D7): never a system tooltip — Paper draws its own bubbles; names live in aria-label
      else if (k.startsWith("on")) n.addEventListener(k.slice(2), v);
      else if (k === "style") n.style.cssText = v;
      else n.setAttribute(k, v === true ? "" : v);
    }
    for (const c of kids.flat()) if (c != null && c !== false) n.appendChild(typeof c === "string" ? document.createTextNode(c) : c);
    return n;
  }
  const SVGNS = "http://www.w3.org/2000/svg";
  // H1 (QC chat): each icon was parsed again from its markup — the pass's buttons (copy, « Revenir », edit) added icons to every
  // exchange and a 40-exchange opening went past its 30 ms. Parsed once per name, then cloned.
  const iconParsed = new Map();
  function icon(name, cls) {
    let t = iconParsed.get(name);
    if (!t) {
      const def = window.ChatIcons[name] || window.ChatIcons["k-block"];
      t = document.createElementNS(SVGNS, "svg");
      t.setAttribute("viewBox", def[0]);
      t.setAttribute("class", "i");
      t.setAttribute("aria-hidden", "true");
      t.setAttribute("focusable", "false");
      t.setAttribute("fill", "currentColor");
      t.innerHTML = def[1]; // constant strings from icons.js only
      iconParsed.set(name, t);
    }
    const s = t.cloneNode(true);
    if (cls) s.setAttribute("class", "i " + cls);
    return s;
  }
  const agentIcon = (a, cls) => icon(a && (a.icon === "codex" || a.id === "codex") ? "codex" : a && (a.icon === "claude" || /claude/.test(a.id || "")) ? "claude" : "k-icon", cls);
  const clear = (n) => { while (n.firstChild) n.firstChild.remove(); return n; };
  const plural = (n, one, many) => n + " " + (n > 1 ? many : one);
  function dur(ms) {
    const s = Math.max(0, Math.round(ms / 1000));
    if (s < 60) return s + " s";
    const m = Math.floor(s / 60), r = s % 60;
    return r ? m + " min " + r + " s" : m + " min";
  }
  const isReduced = () => reduceMQ.matches || document.documentElement.classList.contains("reduce-motion");

  // ---------------------------------------------------------------- bridge
  const wv = window.chrome && window.chrome.webview;
  function post(type, fields) {
    const m = Object.assign({ v: V, type }, fields || {});
    try { if (wv) wv.postMessage(m); } catch (e) { /* host gone */ }
  }
  function warn(message) { post("panel.log", { level: "warn", message: String(message).slice(0, 2000) }); }

  // ---------------------------------------------------------------- state
  const S = {
    st: { site: null, folder: undefined, folderSuggestion: null, agents: [], agentId: null, model: null, efforts: [], effort: null,
          modes: [], mode: null, conversation: null, running: false, suggestions: [], capabilities: {}, disabledReason: null },
    users: new Map(), turns: new Map(), tools: new Map(),
    lastUser: null, lastTurn: null, lastAt: 0,
    perms: [], queue: [], queueOpen: false, queueMore: "", strips: new Map(), history: null, historyOpen: false, commands: [],
    picking: false, menu: null, atBottom: true, newCount: 0, newMsg: false,
    cEls: new Map(), cAtt: new Map(), editing: null, replay: false, fatal: false,
    planPending: null,
    // B 1.8 — comment mode: the page as a compact bubble next to the element (Paper 18NS-0 … 19IO-0)
    sub: null,
    lay: { mode: "panel", maxW: 320, maxH: 520, side: "right", element: "" },
    bview: null, berr: null,
    // B 1.9 (R3): margins of transparent window around the surface — asked (`bubble.size` overflow*) and granted (`layout.inset`)
    inset: { top: 0, right: 0, bottom: 0, left: 0 }, ovAsk: { top: 0, right: 0, bottom: 0, left: 0 },
  };
  const BUB = () => S.lay.mode === "bubble";
  const folderName = (f) => (f && ((typeof f.name === "string" && f.name) || String(f.path || "").split(/[\\/]/).filter(Boolean).pop())) || "";
  const agentById = (id) => (S.st.agents || []).find((a) => a.id === id) || null;
  const curAgent = () => agentById(S.st.agentId) || (S.st.agents || [])[0] || null;
  const curAgentName = () => (curAgent() && curAgent().name) || "l'agent";
  function curModel() {
    const a = curAgent();
    return a && a.models ? a.models.find((m) => m.id === S.st.model) || null : null;
  }
  // R13 (fix 0.3.690): before an agent has ever said its models here (new profile, no saved lists, adapter still being
  // prepared) the button still names a model, never the tool. The models the pinned adapter announces, with its default
  // (claude-agent-acp 0.107.3: « Default (recommended) » = Opus 5.5); the agent's live list replaces it as soon as it comes.
  // Codex builds its list from the Codex CLI at run time: no fixed name to promise, a neutral word instead.
  const FALLBACK_MODEL = { claude: { label: "Opus 5.5", effort: "Moyen" }, codex: { label: "Modèle par défaut", effort: "Moyen" } };
  const fallbackModel = (a) => (a && (FALLBACK_MODEL[a.id] || FALLBACK_MODEL[a.icon])) || { label: "Modèle par défaut", effort: "" };
  // The model the button and a new turn name: the chosen one, else the agent's default, else its first, else the fallback.
  function shownModelLabel(a) {
    const m = curModel() && a === curAgent() ? curModel() : null;
    const x = m || (a && a.models && (a.models.find((y) => y.isDefault) || a.models[0])) || null;
    return x ? x.label : "";
  }
  // Efforts (V1.2, Paper 17VU-0): the levels the agent announces, named in French; its « Default » is not a level.
  const EFFORT_FR = { minimal: "Minimal", low: "Faible", medium: "Moyen", high: "Élevé", xhigh: "X-Élevé", "x-high": "X-Élevé", "extra high": "X-Élevé", max: "Max", maximum: "Max", ultra: "Ultra", none: "Aucun" };
  const isDefaultChoice = (o) => !!o && (/^default$/i.test(String(o.id || "")) || /^(default|par défaut)\b/i.test(String(o.label || "")));
  const effortName = (id, label) => EFFORT_FR[String(id || "").toLowerCase()] || EFFORT_FR[String(label || "").toLowerCase()] || label || id || "";
  const turnEffort = (label) => (!label || /^(default|par défaut)\b/i.test(label) ? "" : effortName(label, label));
  const visibleEfforts = () => (S.st.efforts || []).filter((e) => !isDefaultChoice(e));
  const curEffort = () => visibleEfforts().find((e) => e.id === S.st.effort) || null;
  // Model menu (#128, Paper « #128 Menu des modèles · A liste groupée (validée) »): every provider the host lists, in its
  // order, connected or not — a provider not ready to answer keeps its group, its models greyed out (`CONNECTED` = usable).
  const CONNECTED = ["ready", "starting", "preparing"];
  // Modes (B 1.9, Paper 14RK-0 as updated by the user): exactly these four rows, in this order, with these words. A mode
  // the agent does not have is not shown; anything else (the adapter's « bypass every permission », unknown modes) never is.
  // `kind` comes from the host; before 1.9 acceptEdits came as « auto » — its id still tells it apart.
  const MODE_ROWS = [
    // the owner, 17 Dec 2026: these two in the browser's language (Designer's French words; English unchanged); the review
    // of 18 Dec: all four in the browser's language — an English menu had « Demander » and « Planifier » in French
    { kind: "edits", label: () => tr("chat_mode_edits"), desc: () => tr("chat_mode_edits_desc"), icon: "chevronsUp" },
    { kind: "auto", label: () => tr("chat_mode_auto"), desc: () => tr("chat_mode_auto_desc", curAgentName().replace(/ Code$/, "")), icon: "bolt" },
    { kind: "ask", label: () => tr("chat_mode_ask"), desc: () => tr("chat_mode_ask_desc"), icon: "shield" },
    { kind: "plan", label: () => tr("chat_mode_plan"), desc: () => tr("chat_mode_plan_desc"), icon: "list" },
  ];
  const modeKind = (m) => (m.kind === "edits" || (m.kind === "auto" && /accept|edit|workspace/i.test(String(m.id))) ? "edits"
    : ["auto", "ask", "plan"].includes(m.kind) ? m.kind : "other");
  function shownModes() {
    const all = (S.st.modes || []).filter((m) => m && ID.test(String(m.id)));
    const out = [];
    for (const row of MODE_ROWS) { const m = all.find((x) => modeKind(x) === row.kind); if (m) out.push({ id: m.id, kind: row.kind, label: typeof row.label === "function" ? row.label() : row.label, desc: row.desc(), icon: row.icon }); }
    return out;
  }
  const curMode = () => shownModes().find((m) => m.id === S.st.mode) || null;

  // ---------------------------------------------------------------- skeleton
  const app = document.getElementById("app");
  const live = h("div", { class: "sr-only", role: "status", "aria-live": "polite" });
  const alertLive = h("div", { class: "sr-only", role: "alert", "aria-live": "assertive" });

  // header
  const hdLogo = h("span", { class: "hd-logo" });
  const hdSource = h("button", { class: "hd-source", type: "button", hidden: true, onclick: () => S.st.conversation && S.st.conversation.source && post("file.open", srcRef(S.st.conversation.source)) });
  const hdTitleText = h("span", { class: "hd-title-text", text: "Nouveau chat" });
  // B 1.9 (R11): the title no longer opens the history (its own button sits right next to it). A double-click (or F2)
  // renames the conversation in place: Entrée keeps the name, Échap or leaving the field puts the old one back.
  const hdTitle = h("span", { class: "hd-title", tabindex: "-1", role: "heading", "aria-level": "1",
                              "aria-keyshortcuts": "F2", ondblclick: () => startRename(),
                              onkeydown: (e) => { if (e.key === "F2" || (e.key === "Enter" && !e.repeat)) { e.preventDefault(); startRename(); } } }, hdTitleText);
  let renaming = null;
  function startRename() {
    const c = S.st.conversation;
    if (renaming || !c || !ID.test(String(c.id || ""))) return;
    const before = hdTitleText.textContent;
    const input = h("input", { class: "hd-rename", type: "text", maxlength: "120", "aria-label": "Nom de la conversation", spellcheck: "false" });
    input.value = before;
    renaming = { input, before };
    hdTitle.replaceWith(input);
    input.focus(); input.select();
    const done = (keep) => {
      if (!renaming || renaming.input !== input) return;
      renaming = null;
      const title = input.value.replace(/\s+/g, " ").trim().slice(0, 120);
      if (keep && title && title !== before) { post("conversation.rename", { id: c.id, title }); hdTitleText.textContent = title; if (S.st.conversation) S.st.conversation.title = title; say("Conversation renommée : " + title + "."); }
      input.replaceWith(hdTitle);
      renderHeader();
      hdTitle.focus();
    };
    input.addEventListener("keydown", (e) => {
      if (e.key === "Enter" && !e.isComposing) { e.preventDefault(); done(true); }
      else if (e.key === "Escape") { e.preventDefault(); e.stopPropagation(); done(false); }
    });
    input.addEventListener("blur", () => done(false));
  }
  // Context gauge (B 1.2 `usage`): how much of the agent's context window this chat uses before it gets summarised.
  // Track A (Paper « 28 · Chat · actions regroupées », board « Proposition — Chat · jauge « Mémoire du chat » · A / B », row A;
  // values read in Paper by Designer, 15 Dec 2026): a closed ring that fills from the bottom like a glass of water — a level,
  // never a stroke that turns (the old arc read as a spinner at 2 %). viewBox 16: ring r 7.25 stroke 1.5; the level is the
  // disc r 5 (y 3 … 13) cut horizontally, its height 10 × p from the bottom, never under 8 % once measured.
  // Motion: the level is a rect translated (CSS transform) inside the disc's fixed clip — nothing is laid out again, and a
  // new value mid-glide starts from the level on screen (a CSS transition restarts from the current value).
  const gaugeSvg = document.createElementNS(SVGNS, "svg");
  gaugeSvg.setAttribute("viewBox", "0 0 16 16"); gaugeSvg.setAttribute("aria-hidden", "true");
  const svgEl = (tag, attrs) => { const n = document.createElementNS(SVGNS, tag); for (const k in attrs) n.setAttribute(k, attrs[k]); return n; };
  const gaugeClip = svgEl("clipPath", { id: "gauge-cup" });
  gaugeClip.appendChild(svgEl("circle", { cx: "8", cy: "8", r: "5" }));
  const gaugeLvl = svgEl("rect", { class: "lvl", x: "3", y: "3", width: "10", height: "10" });
  const gaugeCup = svgEl("g", { "clip-path": "url(#gauge-cup)" });
  gaugeCup.appendChild(gaugeLvl);
  gaugeSvg.append(svgEl("defs", {}), svgEl("circle", { class: "ring", cx: "8", cy: "8", r: "7.25", fill: "none", "stroke-width": "1.5" }), gaugeCup);
  gaugeSvg.firstChild.appendChild(gaugeClip);
  const gaugeTip1 = h("span", { class: "t1" }), gaugeTip2 = h("span", { class: "t2" });
  const gaugeTip = h("span", { class: "tip", "aria-hidden": "true" }, gaugeTip1, gaugeTip2);
  // its 24 × 24 place is kept from the start (`off`: invisible, not focusable): its first value never pushes the title
  const gauge = h("span", { class: "gauge off", tabindex: "0", role: "img" }, gaugeSvg, gaugeTip);
  // B 1.5: the bubble shows 300 ms after the pointer enters and goes as soon as it leaves the gauge. The WebView does not
  // always get a leave when the pointer goes straight out of the panel (page, band, another window): the panel also
  // listens to the document's own leave and the window's blur, and tells the host a bubble is up (`hover`); the host
  // then watches the real cursor and answers `pointer.leave` once it is outside the panel.
  // Several anchors share it (the gauge, the send button): the first bubble waits 300 ms; while one is up, the next one
  // shows at once (emil-design-eng: tooltips skip the delay once one is open).
  let tipTimer = 0, tipHost = false, tipOn = null, tipAt = 0;
  function tipShow(el) {
    clearTimeout(tipTimer);
    const instant = !!tipOn || Date.now() - tipAt < 400;
    if (tipOn && tipOn !== el) tipOn.classList.remove("tip-on");
    if (tipOn && tipOn !== el && tipOn._tip) tipOn._tip(false);
    tipTimer = setTimeout(() => { tipTimer = 0; el.classList.add("tip-on"); tipOn = el; if (el._tip) el._tip(true); }, instant || isReduced() ? 0 : 300);
    if (!tipHost) { tipHost = true; post("hover", { active: true }); }
  }
  function tipHide() { clearTimeout(tipTimer); tipTimer = 0; if (tipOn) { tipOn.classList.remove("tip-on"); if (tipOn._tip) tipOn._tip(false); tipAt = Date.now(); } tipOn = null; if (tipHost) { tipHost = false; post("hover", { active: false }); } }
  function withTip(el) {
    el.addEventListener("pointerenter", (e) => { if (e.pointerType !== "touch") tipShow(el); });
    el.addEventListener("pointerleave", tipHide);
    el.addEventListener("pointerdown", tipHide);   // pressing it: the bubble goes, the action speaks
  }
  withTip(gauge);
  // the gauge's bubble (Designer, 15 Dec 2026): 4 px under the gauge, its left edge 8 px left of it — slid to the left when
  // needed so that at least 8 px stay between it and the panel's right edge (never above). Placed before it shows (in the
  // same task as `tip-on` / the focus: no visible move while it fades in), and again when the panel, the title or its text change.
  function placeGaugeTip() {
    if (gauge.classList.contains("off")) return;
    const ar = app.getBoundingClientRect(), gr = gauge.getBoundingClientRect();
    const inL = ar.left + app.clientLeft, inR = inL + app.clientWidth;
    const w = gaugeTip.getBoundingClientRect().width;   // its drawn width (offsetWidth rounds: 0.4 px short of the 8)
    let x = gr.left - 8;
    if (x + w > inR - 8) x = inR - 8 - w;
    if (x < inL + 8) x = Math.min(gr.left - 8, inL + 8);   // a panel narrower than the bubble: its left edge stays inside
    gaugeTip.style.left = Math.floor((x - gr.left) * 100) / 100 + "px";
  }
  gauge._tip = (on) => { if (on) placeGaugeTip(); };
  gauge.addEventListener("focus", placeGaugeTip);
  // Échap while its bubble shows (hover `tip-on`, or keyboard focus: shown by :focus-visible) hides only the bubble, like the
  // compact chat's bubbles: never « stop » nor « close » (approved 15 Dec 2026). `tip-esc` keeps it hidden until the
  // gauge loses the focus or the pointer enters it again; a second Échap then goes on as before.
  const gaugeTipShown = () => !gauge.classList.contains("off") && !gauge.classList.contains("tip-esc") &&
    (gauge.classList.contains("tip-on") || (document.activeElement === gauge && gauge.matches(":focus-visible")));
  window.addEventListener("keydown", (e) => {
    if (e.key !== "Escape" || !gaugeTipShown()) return;
    e.preventDefault(); e.stopPropagation();
    if (tipOn === gauge) tipHide();
    gauge.classList.add("tip-esc");
  }, true);
  gauge.addEventListener("blur", () => gauge.classList.remove("tip-esc"));
  gauge.addEventListener("pointerenter", () => gauge.classList.remove("tip-esc"));
  if (window.ResizeObserver) { const ro = new ResizeObserver(() => placeGaugeTip()); ro.observe(app); ro.observe(hdTitle); }
  window.addEventListener("resize", placeGaugeTip);
  document.documentElement.addEventListener("pointerleave", tipHide);
  document.addEventListener("mouseout", (e) => { if (!e.relatedTarget) tipHide(); });
  window.addEventListener("blur", tipHide);
  const histBtn = h("button", { class: "hd-btn", type: "button", "aria-label": "Historique", "aria-haspopup": "dialog", "aria-expanded": "false", "aria-controls": "history",
                               onclick: () => toggleHistory() }, icon("history"));
  const hd = h("header", { class: "hd" },
    h("div", { class: "hd-main" }, hdLogo, h("div", { class: "hd-titles" }, hdSource, h("div", { class: "hd-row" }, hdTitle, gauge))),
    h("button", { class: "hd-btn", type: "button", "aria-label": "Nouveau chat", onclick: (e) => askWhileWorking(e.currentTarget, null, () => post("newChat")) }, icon("plus")),   // QC chat 12
    histBtn,
    h("button", { class: "hd-btn", type: "button", "aria-label": "Fermer le chat", onclick: () => post("close") }, icon("close")));
  hdSource.style.cssText = "background:none;border:0;padding:0;text-align:left;font:inherit;font-size:12px;line-height:16px;color:#FFFFFF80;align-self:flex-start;max-width:100%";
  function srcRef(s) { const m = /^(.*?)(?::(\d+))?$/.exec(s); return m[2] ? { path: m[1], line: +m[2] } : { path: s }; }

  // body
  const log = h("div", { class: "log", role: "log", "aria-label": "Conversation", "aria-live": "off", id: "log" });
  const first = h("div", { class: "first", hidden: true });
  const empty = h("div", { class: "empty", hidden: true });
  const tasEl = h("section", { class: "tas", hidden: true });   // « Ton agent »: the first message's block
  const scroller = h("div", { class: "scroller", tabindex: "-1" }, first, empty, tasEl, log);
  const newSteps = h("button", { class: "newsteps", type: "button", hidden: true, onclick: () => scrollToEnd(true) }, icon("arrowDown"), h("span"));
  const historyEl = h("div", { class: "history", id: "history", role: "dialog", "aria-label": "Historique des conversations", hidden: true });
  const dock = h("div", { class: "dock" });
  const body = h("div", { class: "body" }, scroller, newSteps);
  const changesEl = h("div", { class: "changes", id: "changes", role: "dialog", "aria-modal": "false", "aria-label": "Changements", hidden: true });
  // Bubble only (B 1.8): the diff « en grand », the hairline above the input, the fade over a scrolled thread, the steps' bubble
  const bviewEl = h("div", { class: "bview", id: "bview", role: "dialog", "aria-modal": "false", hidden: true });
  // cv5 R40: the resize handle of the diff « en grand » — two short oblique strokes, white 30 %, 10 px, bottom right
  const gripSvg = document.createElementNS(SVGNS, "svg");
  gripSvg.setAttribute("viewBox", "0 0 10 10"); gripSvg.setAttribute("aria-hidden", "true"); gripSvg.setAttribute("class", "i");
  for (const d of ["M9 3 L3 9", "M9 6.5 L6.5 9"]) { const pth = document.createElementNS(SVGNS, "path"); pth.setAttribute("d", d); gripSvg.appendChild(pth); }
  const gripEl = h("div", { class: "b-grip", role: "separator", "aria-orientation": "horizontal", "aria-label": "Redimensionner l'aperçu", tabindex: "-1", hidden: true }, gripSvg);
  const ruleEl = h("div", { class: "b-rule", "aria-hidden": "true", hidden: true });
  const fadeEl = h("div", { class: "b-fade", "aria-hidden": "true" });
  const btipEl = h("div", { class: "b-tip", id: "b-tip", role: "tooltip", hidden: true });
  const main = h("div", { class: "main" }, body, bviewEl, ruleEl, dock, historyEl, changesEl);
  // Menus and hover bubbles live in their own layer, outside the surface: in the bubble they may leave it (B 1.9, R3) —
  // the host grows the transparent window around the surface for them. The layer has the surface's origin.
  const menuLayer = h("div", { class: "layer" }, btipEl);
  // cards #2 / #3: what leaves the dock fades over what arrives (its own layer, over the surface, never in the flow)
  const dockGhosts = h("div", { class: "dock-ghosts", "aria-hidden": "true" });
  app.append(hd, main, gripEl, live, alertLive, dockGhosts);
  // R47: the fade covers the top of the thread only (it lives in the thread's box), never the permission card nor its buttons
  body.appendChild(fadeEl);
  let grip = null, gripFrame = 0;
  function sizeBounds() {
    const base = S.viewBase || { w: S.lay.maxW, h: S.pendH || 224 };
    const min = { w: S.lay.rMin ? Math.max(S.lay.rMin.w, base.w) : base.w, h: Math.max(S.lay.rMin ? S.lay.rMin.h : 0, base.h) };   // the host says 320
    const max = S.lay.rMax || { w: S.lay.maxW, h: S.lay.maxH };
    return { min, max: { w: Math.max(min.w, max.w), h: Math.max(min.h, max.h) } };
  }
  gripEl.addEventListener("pointerdown", (e) => {
    if (!BUB() || !S.bview || e.button !== 0) return;
    e.preventDefault();
    try { gripEl.setPointerCapture(e.pointerId); } catch (err) { /* a synthetic pointer (QA) has nothing to capture */ }
    const cur = S.bsize || { w: curW(), h: S.pendH || Math.ceil(bubbleNatural()) };
    grip = { id: e.pointerId, sx: e.screenX, sy: e.screenY, w0: cur.w, h0: cur.h };
    app.classList.add("resizing");
  });
  gripEl.addEventListener("pointermove", (e) => {
    if (!grip || e.pointerId !== grip.id) return;
    const b = sizeBounds();
    const w = Math.round(Math.max(b.min.w, Math.min(b.max.w, grip.w0 + e.screenX - grip.sx)));
    const hh = Math.round(Math.max(b.min.h, Math.min(b.max.h, grip.h0 + e.screenY - grip.sy)));
    S.bsize = { w, h: hh };
    if (!gripFrame) gripFrame = requestAnimationFrame(() => { gripFrame = 0; publishSize(); });   // one bubble.size per image
  });
  const gripEnd = (e) => { if (!grip || e.pointerId !== grip.id) return; grip = null; app.classList.remove("resizing"); cancelAnimationFrame(gripFrame); gripFrame = 0; publishSize(); };
  gripEl.addEventListener("pointerup", gripEnd);
  gripEl.addEventListener("pointercancel", gripEnd);
  document.body.appendChild(menuLayer);

  // QC chat 21: during the smooth scroll to the end (the pill), the scroll events half-way said « not at the end »: text
  // arriving then left the thread behind and the pill came back. While it glides down it stays « at the end »; a move up
  // (wheel, keys, bar) ends the glide, and so does its end.
  let glideEnd = false, glideTop = 0, glideTimer = 0;
  const glideStop = () => { glideEnd = false; clearTimeout(glideTimer); };
  scroller.addEventListener("scrollend", () => { if (glideEnd) { glideStop(); S.atBottom = scroller.scrollHeight - scroller.scrollTop - scroller.clientHeight < 24; } });
  scroller.addEventListener("scroll", () => {
    const at = scroller.scrollHeight - scroller.scrollTop - scroller.clientHeight < 24;
    if (glideEnd && (at || scroller.scrollTop < glideTop)) glideStop();
    glideTop = scroller.scrollTop;
    S.atBottom = at || glideEnd;
    if (at && S.newCount) { S.newCount = 0; S.newMsg = false; newSteps.hidden = true; }
    bFade(); noteLog();
  }, { passive: true });
  // The end of the thread's own content: never the brief overflow of a row sliding below it (a FLIP transform). Glued to
  // scrollHeight, the thread followed that overflow one frame after a list opened and came back (11 px, cas 15's list).
  const logEnd = () => Math.max(0, Math.ceil(scroller.scrollTop + log.getBoundingClientRect().bottom - scroller.getBoundingClientRect().top - scroller.clientTop - scroller.clientHeight));
  // Item heights settle after layout (content-visibility, fonts, code blocks): stay glued to the end.
  if (window.ResizeObserver) {
    new ResizeObserver(() => { if (S.atBottom) scroller.scrollTop = logEnd(); noteLog(); publishSize(); }).observe(log);
    // cards #5: in the panel too — a request's card (or the input growing) makes the thread's box shorter: glued to the
    // end, the last lines stay above the dock instead of sliding under it
    new ResizeObserver(() => { pinAfterDock(); if (BUB()) bFade(); }).observe(scroller);
    new ResizeObserver(() => publishSize()).observe(dock);
  }
  // Cards #8 / #2 (measured frame by frame): glued to its end, the thread moved by the dock's whole change of height in one
  // image (a card of 150 px arriving, or leaving with the answer) — now it glides there with the card (200 ms, the card's
  // curve), from where it was drawn; a change during the glide adds to it (never a restart). Only for a change of the dock
  // (a window resized moves it at once, as before). Scrolled up, a short thread (it sits at the bottom of its box) glides
  // the same way. Reduced motion: at once.
  // (where the thread was drawn: noted at each pin, scroll and change of content — a short thread sits at the bottom of its
  // box, so the box growing moves it without any scroll)
  let glideDockH = -1, logTop = null;
  const noteLog = () => { logTop = log.getBoundingClientRect().top; };
  function pinAfterDock() {
    const dh = dock.offsetHeight, changed = glideDockH >= 0 && dh !== glideDockH; glideDockH = dh;
    const was = changed && !S.replay && !isReduced() && log.animate ? logTop : null;
    if (S.atBottom) scroller.scrollTop = scroller.scrollHeight;
    noteLog();
    if (was == null) return;
    const d = was - logTop;
    if (Math.abs(d) >= 0.5 && Math.abs(d) < scroller.clientHeight + 400)
      log.animate([{ transform: "translateY(" + d + "px)" }, { transform: "translateY(0)" }], { duration: 200, easing: "cubic-bezier(0.23, 1, 0.32, 1)", composite: "add" });
  }
  let scrollQueued = false;
  function stick() {
    if (scrollQueued) return;
    scrollQueued = true;
    requestAnimationFrame(() => { scrollQueued = false; if (S.atBottom) scroller.scrollTop = logEnd(); });
  }
  function noteNew(n, kind) {
    if (S.replay || S.atBottom) return;
    S.newCount += n;
    if (kind === "message") S.newMsg = true;   // QC chat 21: an answer's end or an error is a message, not « 1 nouvelle étape »
    newSteps.lastChild.textContent = S.newMsg ? tr("chat_new_message") : S.newCount > 1 ? S.newCount + " nouvelles étapes" : "1 nouvelle étape";
    newSteps.hidden = false;
  }
  function scrollToEnd(smooth) {
    S.atBottom = true; S.newCount = 0; S.newMsg = false; newSteps.hidden = true;
    const glide = smooth && !isReduced();
    glideStop();
    if (glide && scroller.scrollHeight - scroller.scrollTop - scroller.clientHeight >= 24) {
      glideEnd = true; glideTop = scroller.scrollTop;
      glideTimer = setTimeout(glideStop, 1500);   // a glide that never says its end (no scrollend) never keeps the thread glued
    }
    scroller.scrollTo({ top: scroller.scrollHeight, behavior: glide ? "smooth" : "auto" });
  }

  // ---------------------------------------------------------------- announcements
  let politeTimer = 0, politeBuf = "";
  function say(text) {
    if (S.replay || !text) return;
    politeBuf = (politeBuf + " " + text).trim();
    if (politeTimer) return;
    politeTimer = setTimeout(() => { live.textContent = ""; requestAnimationFrame(() => { live.textContent = politeBuf; politeBuf = ""; politeTimer = 0; }); }, 250);
  }
  function shout(text) { if (S.replay) return; alertLive.textContent = ""; requestAnimationFrame(() => { alertLive.textContent = text; }); }
  const plain = (md) => md.replace(/```[\s\S]*?(```|$)/g, " (bloc de code) ").replace(/[*_`#>|~]/g, "").replace(/\[([^\]]*)\]\([^)]*\)/g, "$1").replace(/\s+/g, " ").trim();

  // ---------------------------------------------------------------- composer
  const cin = h("div", { class: "cin", contenteditable: "true", role: "textbox", "aria-multiline": "true", "aria-label": "Message à l'agent",
                         spellcheck: "true", "data-placeholder": "Que faut-il changer ?", id: "composer-input" });
  const thumbs = h("div", { class: "thumbs", hidden: true });
  // B 1.7: the switch of the page's selection (« viseur » cursor, hover, a click picks an element). Pressed = on. Off:
  // the page is the page again, the chat stays as it is. Ctrl+Maj+A does the same from anywhere while the chat is open.
  const pickBtn = h("button", { class: "tb pick", type: "button", "aria-label": "Sélection d'éléments sur la page",
                                "aria-pressed": "false", "aria-keyshortcuts": "Control+Shift+A",
                                onclick: () => { S.picking = !S.picking; renderComposerBar(); post("pickElement", { active: S.picking }); } }, icon("cursor", "ic"));
  const plusBtn = h("button", { class: "tb", type: "button", "aria-label": "Joindre", "aria-haspopup": "menu", "aria-expanded": "false",
                                onclick: (e) => openPlusMenu(e.currentTarget) }, icon("plus", "ic"));
  const modeBtn = h("button", { class: "tb mode", type: "button", "aria-haspopup": "menu", "aria-expanded": "false", onclick: (e) => openModeMenu(e.currentTarget) });
  const modeTip = h("span", { class: "tip ftip mtip", role: "tooltip", id: "mode-tip", "aria-hidden": "true" });
  menuLayer.appendChild(modeTip);
  const modelName = h("span", { class: "mn" });
  const modelLogo = h("span", { style: "display:flex" });
  const effortTxt = h("span");
  const effortEl = h("span", { class: "e" }, effortTxt);
  // The whole « modèle · effort » chip is one trigger for one menu (efforts live in its « Effort › » sub-view).
  const modelBtn = h("button", { class: "m", type: "button", "aria-haspopup": "menu", "aria-expanded": "false", "aria-keyshortcuts": "Control+/",
                                 onclick: (e) => openModelMenu(e.currentTarget) }, h("span", { class: "mw" }, modelLogo, modelName), effortEl, icon("chevron", "mcv"));
  const sendBtn = h("button", { class: "send", type: "button", "aria-keyshortcuts": "Enter", "aria-describedby": "send-tip", onclick: () => onSendButton() });
  const sendTip = h("span", { class: "tip", id: "send-tip", role: "tooltip", "aria-hidden": "true" },
    h("span", { class: "tr" }, h("span", { text: "Demander à l'agent" }), h("span", { class: "kc" }, "↵")));
  const sendWrap = h("span", { class: "sendw" }, sendBtn, sendTip);
  withTip(sendWrap);
  // Bubble (B 1.9, R3): the send button's bubble lives in the layer and may leave the surface — above the button, right
  // edges aligned (never cut).
  function sendTipFloat(on) {
    if (!BUB()) return;
    if (!on || sendWrap.classList.contains("no-tip")) { sendTip.classList.remove("on"); floatDrop(sendTip); return; }
    sendTip.classList.add("on");
    floatSet(sendTip, (lim, H) => {
      const ar = app.getBoundingClientRect(), r = sendBtn.getBoundingClientRect(), W = S.lay.maxW;
      const tw = sendTip.offsetWidth, th = sendTip.offsetHeight;
      const x = Math.max(-lim.left, Math.min(r.right - ar.left - tw, W + lim.right - tw));
      let y = r.top - ar.top - 6 - th;
      if (y < -lim.top) y = r.bottom - ar.top + 6 + th <= H + lim.bottom ? r.bottom - ar.top + 6 : Math.max(0, r.top - ar.top - 6 - th);
      sendTip.style.left = Math.round(x) + "px"; sendTip.style.top = Math.round(y) + "px";
      return { x, y, w: tw, h: th, pad: SHADOW.tip };
    });
  }
  sendWrap._tip = sendTipFloat;
  // R21: the mode's name above its icon (bubble only), same drawing as the send button's bubble, left edges aligned
  function modeTipFloat(on) {
    if (!BUB() || !on || S.menu || !modeBtn.classList.contains("solo")) { modeTip.classList.remove("on"); floatDrop(modeTip); return; }
    if (modeTip.parentNode !== menuLayer) menuLayer.appendChild(modeTip);
    modeTip.classList.add("on");
    floatSet(modeTip, (lim, H) => {
      const ar = app.getBoundingClientRect(), r = modeBtn.getBoundingClientRect(), W = S.lay.maxW;
      const tw = modeTip.offsetWidth, th = modeTip.offsetHeight;
      const x = Math.max(-lim.left, Math.min(r.left - ar.left, W + lim.right - tw));
      let y = r.top - ar.top - 6 - th;
      if (y < -lim.top) y = r.bottom - ar.top + 6;
      modeTip.style.left = Math.round(x) + "px"; modeTip.style.top = Math.round(y) + "px";
      return { x, y, w: tw, h: th, pad: SHADOW.tip };
    });
  }
  modeBtn._tip = modeTipFloat;
  withTip(modeBtn);
  modeBtn.addEventListener("pointerdown", () => modeTipFloat(false));
  sendBtn.addEventListener("focus", () => { if (BUB() && sendBtn.matches(":focus-visible")) sendTipFloat(true); });
  sendBtn.addEventListener("blur", () => { if (BUB() && tipOn !== sendWrap) sendTipFloat(false); });
  const foot = h("div", { class: "foot" });
  const composer = h("div", { class: "composer" }, thumbs, cin,
    h(foot, null, h("div", { class: "tools" }, pickBtn, plusBtn, modeBtn), h("div", { class: "grow" }),
      h("div", { class: "model" }, modelBtn), sendWrap));
  // « Ton agent »: while the agent cannot take a message (not installed, signed out, installing, signing in) what was typed
  // stays and this line says why it does not go (the host's catalogue: `agents.setup.hint`). No board draws it yet: the
  // keys row's look (12/16 #FFFFFF80), provisional.
  const sendHint = h("div", { class: "send-hint", id: "send-hint", role: "status", hidden: true });
  const keysRow = h("div", { class: "keys", "aria-hidden": "true", hidden: true },
    h("span", { class: "k" }, h("span", { class: "kc" }, "↵"), "Envoyer"),
    h("span", { class: "k" }, h("span", { class: "kcs" }, h("span", { class: "kc" }, "Maj"), h("span", { class: "kc" }, "↵")), "Nouvelle ligne"));

  function composerText() {
    let out = "";
    const walk = (n) => {
      for (const c of n.childNodes) {
        if (c.nodeType === 3) out += c.nodeValue;
        else if (c.nodeName === "BR") out += "\n";
        else if (c.classList && c.classList.contains("chip")) out += c.dataset.label;
        else if (c.nodeType === 1) { if (c.nodeName === "DIV" && out && !out.endsWith("\n")) out += "\n"; walk(c); }
      }
    };
    walk(cin);
    return out.replace(/ /g, " ");
  }
  const chipsInComposer = () => Array.from(cin.querySelectorAll(".chip")).map((c) => c.dataset.id);
  function hasContent() { return composerText().trim().length > 0 || S.cAtt.size > 0; }
  function canSend() {
    const a = curAgent();
    return !S.st.disabledReason && !!S.st.folder && !hasDangerStrip() && (!a || a.status === "ready" || a.status === "starting");
  }
  function updateSend() {
    const running = !!S.st.running, content = hasContent();
    clear(sendBtn);
    sendBtn.className = "send";
    if (running && (!content || BUB())) {   // bubble: no input during a turn (Paper 1B30-0), the button is always « Arrêter »
      sendBtn.classList.add("stop"); sendBtn.appendChild(icon(BUB() ? "stopB" : "stop"));
      sendBtn.setAttribute("aria-label", "Arrêter (Échap)"); sendBtn.removeAttribute("aria-disabled");
      sendWrap.classList.add("no-tip");
    } else {
      sendBtn.appendChild(icon("arrowUp"));
      // Bubble (Paper 1AIB-0, 1B16-0): the button stays lit over an empty input — pressing it then puts the cursor in the
      // input. It only goes out when sending is impossible (no folder, agent not ready, site not local).
      const ok = canSend() && (content || BUB());
      if (ok) sendBtn.classList.add("ready");
      sendBtn.setAttribute("aria-label", running ? "Ajouter à la file" : "Envoyer");
      sendBtn.removeAttribute("title"); sendWrap.classList.remove("no-tip");   // the bubble says it (no second, native tooltip)
      if (ok) sendBtn.removeAttribute("aria-disabled"); else sendBtn.setAttribute("aria-disabled", "true");
    }
    const lines = composerText().split("\n").length;
    keysRow.hidden = BUB() || !(lines > 1 && document.activeElement === cin);
    updateSendHint(running, content);
  }
  // The agent is why nothing can be sent (the site and the folder are fine): the typed text waits for it.
  function agentBlocks() {
    const a = curAgent();
    return !!a && !S.st.disabledReason && !!S.st.folder && a.status !== "ready" && a.status !== "starting";
  }
  function updateSendHint(running, content) {
    const on = !running && content && agentBlocks() && !!(TA && TA.hint);
    if (sendHint.hidden !== !on) { sendHint.hidden = !on; publishSize(); }
    if (on && sendHint.textContent !== TA.hint) sendHint.textContent = TA.hint;
    if (on) sendBtn.setAttribute("aria-describedby", "send-tip send-hint"); else sendBtn.setAttribute("aria-describedby", "send-tip");
  }
  function onSendButton() {
    if (sendBtn.classList.contains("stop")) { post("stop"); return; }
    if (BUB() && !hasContent()) { cin.focus(); return; }
    send();
  }
  function send() {
    if (!hasContent() || !canSend()) return;
    const text = composerText().replace(/\s+$/, "");
    const msg = { text, elements: chipsInComposer().filter((id) => S.cEls.has(id)), attachments: Array.from(S.cAtt.keys()) };
    post("send", msg);
    if (BUB()) drafts.delete("b:el:" + (S.lay.elementKey || S.lay.element || ""));
    if (BUB() && text) { holdInput(); outboxSet(text); }
    S.cEls.clear(); S.cAtt.clear(); clear(cin); renderThumbs(); closeMenu();
    updateSend();
  }
  function placeholder() {
    let p = "Que faut-il changer ?";
    if (S.planPending) p = "Ajouter une précision au plan…";
    else if (BUB()) {   // Paper 1AE7-0 (stopped) / 1AWI-0 (done)
      const lt = S.lastTurn && S.turns.get(S.lastTurn);
      if (lt) p = lt.stop && lt.stop !== "end_turn" ? "Que voulez-vous ajouter ?" : "Que voulez-vous ajouter de plus ?";
    }
    else if (S.st.running) p = "Ajouter une suite…";
    else if (S.lastTurn) p = "Autre chose à changer ?";
    cin.setAttribute("data-placeholder", p);
  }
  // cv4 R26 (contract §22.1): a pause of 120 ms on a chip asks the host to show its element in the page (smooth scroll if
  // needed, frame, labels and inspector, as on hover); leaving it gives the page back. One chip at a time.
  let hoverChip = null, hoverTimer = 0;
  function chipHover(id, on) {
    clearTimeout(hoverTimer); hoverTimer = 0;
    if (on && ID.test(String(id))) { hoverTimer = setTimeout(() => { hoverTimer = 0; if (hoverChip === id) return; hoverChip = id; post("element.hover", { id, active: true }); }, 120); return; }
    if (hoverChip) { const was = hoverChip; hoverChip = null; post("element.hover", { id: was, active: false }); }
  }
  function chipNode(e, inComposer) {
    const n = h("span", { class: "chip", "data-id": e.id, "data-label": e.label, contenteditable: inComposer ? "false" : null,
                         onpointerenter: (ev) => { if (ev.pointerType !== "touch") chipHover(e.id, true); }, onpointerleave: () => chipHover(null, false) },
      icon(inComposer || KINDS.includes(e.kind) && !e.picked ? "k-" + (KINDS.includes(e.kind) ? e.kind : "block") : "corners"), h("span", { class: "chip-label", text: e.label }));
    if (inComposer) {
      n.setAttribute("role", "img");
      n.setAttribute("aria-label", "Élément " + e.label);
      n.appendChild(h("button", { class: "chip-x", type: "button", tabindex: "-1", "aria-label": "Retirer " + e.label,
                                  onmousedown: (ev) => ev.preventDefault(), onclick: () => { n.remove(); syncChips(); } }, icon("close")));
    }
    return n;
  }
  function insertNodeAtCaret(node) {
    cin.focus();
    const sel = window.getSelection();
    let r = sel.rangeCount ? sel.getRangeAt(0) : null;
    if (!r || !cin.contains(r.commonAncestorContainer)) { r = document.createRange(); r.selectNodeContents(cin); r.collapse(false); }
    r.deleteContents();
    const space = document.createTextNode(" ");
    r.insertNode(space); r.insertNode(node);
    r.setStartAfter(space); r.collapse(true);
    sel.removeAllRanges(); sel.addRange(r);
  }
  function syncChips() {
    const present = new Set(chipsInComposer());
    for (const id of Array.from(S.cEls.keys())) if (!present.has(id)) { S.cEls.delete(id); post("element.remove", { id }); }
    updateSend();
  }
  function renderThumbs() {
    clear(thumbs);
    for (const a of S.cAtt.values()) {
      thumbs.appendChild(h("div", { class: "thumb" }, h("img", { src: a.thumb, alt: a.name, style: "width:100%;height:100%;object-fit:cover;border-radius:5px;display:block" }),
        h("button", { class: "x", type: "button", "aria-label": "Retirer l'image " + a.name, onclick: () => { S.cAtt.delete(a.id); post("attachment.remove", { id: a.id }); clearComposerErrors(); renderThumbs(); updateSend(); } }, icon("close"))));
    }
    thumbs.hidden = S.cAtt.size === 0;
  }

  cin.addEventListener("input", (e) => {
    if (errGhost() && !e.isComposing && hasContent()) errGhostEnd();   // H1 monkey #29: written after an error — the input comes back
    if (!e.isComposing && hasContent()) clearComposerErrors();   // QC chat 1: a word typed after a refused image or folder
    if (!composerText().trim() && !cin.querySelector(".chip")) clear(cin);
    syncChips(); detectTrigger();
  });
  cin.addEventListener("compositionend", () => { if (errGhost() && hasContent()) errGhostEnd(); });   // …also once a composed character (IME) is done
  cin.addEventListener("focus", updateSend);
  cin.addEventListener("blur", () => setTimeout(updateSend, 0));
  cin.addEventListener("paste", (e) => {
    e.preventDefault();
    const dt = e.clipboardData;
    const file = dt && Array.from(dt.files || []).find((f) => /^image\/(png|jpeg|webp|gif)$/.test(f.type));
    if (file) {
      if (file.size > 9 * 1024 * 1024) { composerRefusal(tr("chat_err_image_heavy")); return; }   // QC chat 2: shown like the host's refusals, not only said
      const fr = new FileReader();
      fr.onload = () => { const s = String(fr.result); post("attachImage", { source: "paste", name: file.name || "image", mime: file.type, data: s.slice(s.indexOf(",") + 1) }); };
      fr.readAsDataURL(file);
      return;
    }
    const text = dt ? dt.getData("text/plain") : "";
    if (text) document.execCommand("insertText", false, text.slice(0, 100000));
  });
  cin.addEventListener("drop", (e) => e.preventDefault());
  cin.addEventListener("keydown", (e) => {
    if (S.menu && S.menu.combo && comboKey(e)) return;
    if (e.key === "Enter" && !e.shiftKey && !e.isComposing) { e.preventDefault(); send(); return; }
    if (e.key === "Enter" && e.shiftKey) { e.preventDefault(); document.execCommand("insertText", false, "\n"); return; }
    if (e.key === "Tab" && e.shiftKey && shownModes().length > 1 && !errGhost()) {   // (out of sight after an error: Maj+Tab goes back to the buttons)
      e.preventDefault();
      const ms = shownModes(), i = ms.findIndex((m) => m.id === S.st.mode);
      const next = ms[(i + 1) % ms.length];
      post("setMode", { id: next.id }); S.st.mode = next.id; renderComposerBar(); say("Mode " + next.label);
    }
  });

  // @ and / triggers
  let mentionTimer = 0;
  function detectTrigger() {
    const text = composerText();
    if (/^\/[\w-]*$/.test(text)) { openCommandMenu(text.slice(1)); return; }
    const sel = window.getSelection();
    if (sel.rangeCount && sel.anchorNode && sel.anchorNode.nodeType === 3 && cin.contains(sel.anchorNode)) {
      const before = sel.anchorNode.nodeValue.slice(0, sel.anchorOffset);
      const m = /(^|[\s ])@([^\s@ ]{0,60})$/.exec(before);
      if (m) {
        const q = m[2];
        clearTimeout(mentionTimer);
        mentionTimer = setTimeout(() => post("mention.query", { query: q }), 80);
        openMentionMenu(q, sel.anchorNode, sel.anchorOffset - q.length - 1);
        return;
      }
    }
    if (S.menu && S.menu.combo) closeMenu();
  }

  // ---------------------------------------------------------------- composer bar (mode, model, effort)
  function renderComposerBar() {
    // pass 1 #8 (R22): « + » with its single action (a folder found for sure) opens the image picker — it is not a menu
    const plusMenu = !(S.st.folder && S.st.askFolder !== true) || (S.st.capabilities && S.st.capabilities.image === false);
    if (plusMenu) { plusBtn.setAttribute("aria-haspopup", "menu"); if (!plusBtn.hasAttribute("aria-expanded")) plusBtn.setAttribute("aria-expanded", "false"); }
    else { plusBtn.removeAttribute("aria-haspopup"); plusBtn.removeAttribute("aria-expanded"); }
    S.picking ? pickBtn.setAttribute("aria-pressed", "true") : pickBtn.setAttribute("aria-pressed", "false");
    const mode = curMode();
    clear(modeBtn);
    modeBtn.className = "tb mode";
    modeBtn.hidden = !shownModes().length;
    if (mode) {
      const kind = mode.kind, lit = kind === "auto" || kind === "edits";   // the two automatic modes wear the accent
      if (BUB()) {   // R21 (user's decision over Paper 18TZ-0): the icon alone; the name shows in the drawn bubble on hover
        if (lit) modeBtn.classList.add("auto");
        modeBtn.classList.add("solo");
        modeBtn.append(icon(mode.icon, "ic"));
        modeTip.textContent = mode.label;
      }
      else if (lit) { modeBtn.classList.add("auto"); modeBtn.append(icon(mode.icon, "ic"), h("span", { class: "lbl", text: mode.label })); }
      else modeBtn.append(icon(mode.icon, "ic"), icon("chevron", "cv"));
      modeBtn.setAttribute("aria-label", "Mode : " + mode.label);
      modeBtn.setAttribute("aria-keyshortcuts", "Shift+Tab");
    }
    const a = curAgent(), m = curModel();
    clear(modelLogo).appendChild(agentIcon(a));
    // R13: always a model (the chosen one, else the agent's default, else its first) — the agent's name only while none is known
    const shown = m || (a && a.models && (a.models.find((x) => x.isDefault) || a.models[0])) || null;
    // cv4 R28: a label once shown for this agent stays until another model is known (no flicker to the agent's name)
    if (shown && a) S.lastModel = { agent: a.id, label: shown.label };
    const kept = !shown && a && S.lastModel && S.lastModel.agent === a.id ? S.lastModel.label : "";
    modelName.textContent = shown ? shown.label : kept || fallbackModel(a).label;   // R13: never the tool's name
    const e = curEffort();
    // cv4 R28: the effort never disappears — the chosen level, else the remembered id named in French, else the last shown
    const eLabel = e ? effortName(e.id, e.label) : S.st.effort && !/^default$/i.test(String(S.st.effort)) ? effortName(S.st.effort, S.st.effort) : S.lastEffort || (shown || kept ? "" : fallbackModel(a).effort);
    if (eLabel) S.lastEffort = eLabel;
    effortEl.hidden = !eLabel;
    effortTxt.textContent = eLabel;
    modelBtn.setAttribute("aria-label", "Modèle et effort : " + modelName.textContent + (e ? " · " + effortTxt.textContent : ""));
    placeholder();
    updateSend();
    fitFoot();
  }
  // The foot keeps one line: when it does not fit, the mode's chevron goes first; then the model name is cut (CSS
  // ellipsis), never the effort nor the provider's logo (V1.2).
  const FIT = ["fit-chev"];
  const NAME_MIN = 28;   // px: about three letters and « … » at 12 px
  function fitFoot() {
    if (!foot.isConnected || !foot.clientWidth) return;
    foot.classList.remove(...FIT);
    foot.classList.add("measure");
    for (const c of FIT) { if (foot.scrollWidth <= foot.clientWidth) break; foot.classList.add(c); }
    foot.classList.remove("measure");
    // QC chat (review of 18 Dec): a model name left less room than its start and its « … » goes whole — the logo alone,
    // the name stays in the button's accessible name — never one cut letter (« Modifier seul » in a 320 px panel)
    foot.classList.remove("fit-noname");
    if (modelName.scrollWidth > modelName.clientWidth + 0.5 && modelName.clientWidth < NAME_MIN) foot.classList.add("fit-noname");
  }
  if (window.ResizeObserver) new ResizeObserver(() => fitFoot()).observe(composer);

  // ---------------------------------------------------------------- menus
  // QC chat 8 (Designer, board « Sorties des menus, historique, autorisation »): a button's menu (Modèle, Mode, « + ») no
  // longer leaves in one image — it fades out in 120 ms CSS ease-out, scale(0.97) translateY(4px) toward its --origin (its
  // entrance played backwards). From the first image it is gone for everything else: S.menu = null, aria-expanded false,
  // the focus back on its button; the copy that leaves is inert, aria-hidden and lets the pointer through. Another menu
  // opened meanwhile removes it at once. In the bubble the region asked of the host keeps its box until the end
  // (floatDrop then). Reduced motion: removed at once.
  const leavingMenus = new Set();
  function dropLeaving(el) { if (!leavingMenus.delete(el)) return; clearTimeout(el._leaveTimer); el.remove(); floatDrop(el); }
  function menuLeave(el) {
    el.classList.add("menu-out"); el.setAttribute("aria-hidden", "true"); el.removeAttribute("role"); el.inert = true;
    leavingMenus.add(el);
    el._leaveTimer = setTimeout(() => dropLeaving(el), 140);   // 120 ms + one image (animationend is not waited for: a hidden page never sends it)
  }
  function closeMenu(restore) {
    if (!S.menu) return;
    const m = S.menu;
    closeSub();
    S.menu = null;
    // QC chat 8's exit (120 ms) for a menu that was seen and settled; one still in its transition (waiting for its region,
    // never drawn, or halfway through a morph out of another menu, whose region the morph owns) goes at once with what it
    // was replacing, as before (region handshake, dropMenu)
    if (!m.combo && !isReduced() && m.el.isConnected && !S.replay && !m.el._tr) menuLeave(m.el);
    else { dropMenu(m.el); floatDrop(m.el); }
    if (m.anchor) m.anchor.setAttribute("aria-expanded", "false");
    if (m.combo) { cin.removeAttribute("aria-activedescendant"); cin.removeAttribute("aria-controls"); }
    releaseModelLists();   // the lists that came while the model menu was open (holdModelLists)
    if (restore && m.anchor) m.anchor.focus();
  }
  function place(menuEl, anchor, align, width) {
    const ar = app.getBoundingClientRect(), r = anchor.getBoundingClientRect();
    const w = Math.min(width, ar.width - 16);
    menuEl.style.width = w + "px";
    let left = align === "right" ? r.right - ar.left - w : r.left - ar.left;
    left = Math.max(8, Math.min(left, ar.width - 8 - w));
    menuEl.style.left = left + "px";
    const side = align === "right" ? "right" : "left";
    if (!BUB()) {
      menuEl.style.top = ""; menuEl.style.bottom = (ar.bottom - r.top + 6) + "px";
      menuEl.style.setProperty("--origin", "bottom " + side);
      return;
    }
    // Bubble (B 1.9, R3, Paper 17US-0 / 17VU-0 / 14RK-0): a drop-down above its button that may leave the bubble; the
    // host grows the transparent window around the surface for it (`bubble.size` overflow*, granted by `layout.inset`).
    menuEl.style.bottom = "";
    floatSet(menuEl, (lim, H) => {
      if (menuEl._morphBox) return menuEl._morphBox;   // R41: while it transforms, its final box (not the moving one)
      const ar = app.getBoundingClientRect(), r = anchor.getBoundingClientRect(), W = S.lay.maxW;
      menuEl.style.width = width + "px"; menuEl.style.maxHeight = "";
      const mh = menuEl.offsetHeight;
      let x = align === "right" ? r.right - ar.left - width : r.left - ar.left;
      x = Math.max(-lim.left, Math.min(x, W + lim.right - width));
      const aTop = r.top - ar.top, aBot = r.bottom - ar.top;
      const top = -lim.top, bottom = H + lim.bottom;         // what the window may show around the surface (floatNeed's room)
      let y = null, origin = "bottom";
      // #128 v2: redrawn live under the pointer (refreshModelMenu) — its top stays while it still fits, the row under the pointer with it
      const kept = Number.isFinite(menuEl._keepTop) && menuEl._keepTop >= top && menuEl._keepTop + mh <= bottom ? [[menuEl._keepTop, "top"]] : [];
      for (const [yy, o] of kept.concat([[aTop - 6 - mh, "bottom"], [aBot + 6, "top"]])) if (yy >= top && yy + mh <= bottom) { y = yy; origin = o; break; }
      if (y == null) {
        // #128 (Val's real trial, comment bubble near the banner): neither above nor under its button holds it whole. It was
        // squeezed into the surface (max-height = the bubble's height − 12: one row and a scrollbar). It now stays a layer
        // over the bubble, WHOLE: on the side with more room, slid along until it fits the room there is (it may cover its
        // button); only a menu taller than all that room scrolls, at that height (a window shorter than the menu).
        if (mh > bottom - top) { menuEl.style.maxHeight = (bottom - top) + "px"; y = top; origin = "top"; }
        else if (aTop - 6 - top >= bottom - (aBot + 6)) { y = top; origin = "bottom"; }
        else { y = bottom - mh; origin = "top"; }
      }
      menuEl.style.left = Math.round(x) + "px"; menuEl.style.top = Math.round(y) + "px";
      menuEl.style.setProperty("--origin", origin + " " + side);
      return { x, y, w: width, h: menuEl.offsetHeight, pad: menuEl.classList.contains("models") ? SHADOW.none : SHADOW.menu };   // Paper 17US-0 / 17VU-0: no shadow
    });
  }
  // Button-opened menu: focus moves in, arrows move, Enter picks, Escape returns to the trigger.
  function openMenu(anchor, opts) {
    if (S.menu && S.menu.anchor === anchor && !opts.keep) { closeMenu(true); return; }
    // cv5 R41: another menu already open (not a combo) — it does not leave; the new one grows out of it (morph; with
    // « Réduire les animations » the two are swapped in one image)
    const prev = S.menu && !S.menu.combo && S.menu.anchor !== anchor ? S.menu : null;
    let from = null;
    for (const g of Array.from(leavingMenus)) dropLeaving(g);   // QC chat 8: a menu still leaving goes at once
    if (prev) { from = leaveMenu(prev.el); closeSub(); S.menu = null; if (prev.anchor) prev.anchor.setAttribute("aria-expanded", "false"); }
    else closeMenu();
    releaseModelLists();   // the model menu left for another one (morph): what it held applies now
    const el = h("div", { class: "menu await-region" + (opts.cls ? " " + opts.cls : ""), role: "menu", "aria-label": opts.label, tabindex: "-1" });
    S.menu = { el, anchor, opts };
    fillMenu(el, opts.items);
    menuLayer.appendChild(el);
    place(el, anchor, opts.align, opts.width);
    enterMenu(el, from);
    anchor.setAttribute("aria-expanded", "true");
    const items = menuItems();
    (items.find((i) => i.getAttribute("aria-checked") === "true") || items[0] || el).focus({ preventScroll: BUB() });   // bubble: the window grows for the menu, nothing must scroll meanwhile
    el.addEventListener("keydown", (e) => {
      const its = menuItems(), i = its.indexOf(document.activeElement);
      if (e.key === "ArrowDown" || e.key === "ArrowUp") { e.preventDefault(); const n = its.length; if (n) its[(i + (e.key === "ArrowDown" ? 1 : n - 1) + n) % n].focus(); }
      else if (e.key === "Home") { e.preventDefault(); its[0] && its[0].focus(); }
      else if (e.key === "End") { e.preventDefault(); its[its.length - 1] && its[its.length - 1].focus(); }
      else if (e.key === "Escape") { e.preventDefault(); e.stopPropagation(); if (S.sub) closeSub(true); else closeMenu(true); }
      else if (e.key === "Tab") closeMenu();
      else if (e.key === "ArrowRight" && document.activeElement && document.activeElement.dataset.sub) { e.preventDefault(); document.activeElement.click(); }
      else if (e.key === "ArrowLeft" && S.menu && S.menu.view && S.menu.view !== "main") { e.preventDefault(); showModelView("main", S.menu.view); }
    });
  }
  // R41 (cv5): the old menu stays where it was, without its surface, its content fading out; its box stays in the region
  // asked of the host (the union of both) until the end, so no image shows a gap or a flash.
  // Region handshake (the comment bubble's menus were cut for a few images, mostly on a loaded computer): the host sets its
  // window's region (what is shown) when it reads the page's `bubble.size` — one message after the page drew, later still
  // when its UI thread is held up. A menu that opens, or turns into another, now waits unseen (`await-region`: no entrance
  // played, no click taken) until the host says that region is set (`bubble.region`, see whenRegion); the menu it replaces
  // stays as it is meanwhile. Then the same movement as before, from its first image. A morph's region (both boxes) is let
  // go once the morph has ended: nothing is drawn outside the new menu's box then.
  const MORPH_MS = 200;
  const padOf = (el) => (el.classList.contains("models") ? SHADOW.none : SHADOW.menu);   // Paper 17US-0 / 17VU-0: no shadow
  // The menu on screen leaves for another one: it stays where it is, inert, until the new one takes over (enterStart).
  // Returns where the new one starts — or, for a menu still waiting for its region (never seen), what IT was replacing.
  function leaveMenu(oldEl) {
    const tr = oldEl._tr;
    if (tr && !tr.started) {   // never drawn: it goes now; the menu still on screen is the one the next starts from
      regionCancel(tr.wait); oldEl.remove(); floats.delete(oldEl);
      return tr.from;
    }
    if (tr && tr.n && !tr.frozen) freezeMenu(oldEl);   // halfway through its own morph: it stops where it is on screen
    const ar = app.getBoundingClientRect(), r = oldEl.getBoundingClientRect();
    let l = r.left, t = r.top, rr = r.right, bb = r.bottom;
    if (!(tr && tr.n) && oldEl.getAnimations().some((a) => { const c = a.effect && a.effect.getComputedTiming(); return c && c.progress !== null && c.progress < 1; })) {
      // its entrance (scale .97) still plays: it goes on to its own box, where its content also fades out — both are asked
      const p = oldEl.offsetParent, pr = p ? p.getBoundingClientRect() : { left: 0, top: 0 }, x = pr.left + oldEl.offsetLeft, y = pr.top + oldEl.offsetTop;
      l = Math.min(l, x); t = Math.min(t, y); rr = Math.max(rr, x + oldEl.offsetWidth); bb = Math.max(bb, y + oldEl.offsetHeight);
    }
    const box = { x: l - ar.left, y: t - ar.top, w: rr - l, h: bb - t, pad: padOf(oldEl) };
    oldEl.setAttribute("aria-hidden", "true"); oldEl.removeAttribute("role"); oldEl.inert = true;
    if (BUB()) floats.set(oldEl, () => box);   // no bubble.size yet: the first one, once the new menu is placed, asks for both
    return { el: oldEl, box, left: r.left, top: r.top, width: r.width, height: r.height };
  }
  // A transforming menu left halfway (a third menu, R41): its box, its size and its content's fade stay what is on screen
  // now; leaving, its content fades out from there (--ghost-from), never from a jump to full
  function freezeMenu(el) {
    const cs = getComputedStyle(el), kids = Array.from(el.children), op = kids.length ? getComputedStyle(kids[0]).opacity : "1";
    el.style.transition = "none"; el.style.transform = cs.transform; el.style.width = cs.width; el.style.height = cs.height;
    el.classList.replace("morph-in", "morphed");
    for (const k of kids) k.style.opacity = op;
    el.style.setProperty("--ghost-from", op);
    el._morphBox = null; el._tr.frozen = true;
  }
  // A menu closed (Échap, a choice, a click elsewhere): it goes at once, and with it a menu it was replacing that it never
  // took over from (that one was still on screen as it was)
  function dropMenu(el) {
    const tr = el._tr;
    if (tr) { regionCancel(tr.wait); tr.wait = null; if (!tr.started && tr.from) { tr.from.el.remove(); floats.delete(tr.from.el); } }
    el.remove();
  }
  // The new menu (placed, unseen): alone it plays its entrance; out of another it starts on that one's box (position, width,
  // height) and moves to its own, its content fading in. Either way once the host's region holds it.
  function enterMenu(el, from) {
    const tr = el._tr = { from, wait: null, started: false, frozen: false, timer: 0, n: null, fw: "" };
    if (from && !isReduced()) {
      tr.fw = el.style.width;
      el.classList.add("morph-in");   // first: the menus' entrance (scale .97, opacity 0) must not touch this box nor this surface
      const n = tr.n = el.getBoundingClientRect(), ar = app.getBoundingClientRect(), pad = padOf(el);
      // the final box, shadow included, stays in the region asked of the host until the transformation is over (with the
      // old box, kept by the old menu): the region never shrinks under the growing menu. The old box is asked with the
      // larger of the two shadows: the new menu starts there with its own (a model menu has none, the others 48 px blur)
      el._morphBox = { x: n.left - ar.left, y: n.top - ar.top, w: n.width, h: n.height, pad };
      if (BUB()) { const b = from.box, both = {}; for (const k of SIDES) both[k] = Math.max(b.pad[k], pad[k]); floats.set(from.el, () => Object.assign({}, b, { pad: both })); }
      el.style.transition = "none"; el.style.overflow = "hidden";
      el.style.width = from.width + "px"; el.style.height = from.height + "px";
      const r0 = el.getBoundingClientRect();
      el.style.transform = "translate(" + (from.left - r0.left) + "px," + (from.top - r0.top) + "px)";
    }
    if (BUB()) publishSize();
    tr.wait = whenRegion(() => enterStart(el, tr));
  }
  function enterStart(el, tr) {
    tr.wait = null; tr.started = true;
    const from = tr.from;
    if (from && !tr.n) { from.el.remove(); floats.delete(from.el); }   // « Réduire les animations »: swapped in one image
    else if (from) from.el.classList.add("menu-ghost");   // its surface goes, its content fades out (120 ms)
    el.classList.remove("await-region");
    if (!tr.n) { if (from && BUB()) publishSize(); if (el._tr === tr) el._tr = null; return; }
    void el.offsetWidth;
    el.style.transition = "transform " + MORPH_MS + "ms var(--ease-out), width " + MORPH_MS + "ms var(--ease-out), height " + MORPH_MS + "ms var(--ease-out)";
    el.style.transform = "none"; el.style.width = tr.n.width + "px"; el.style.height = tr.n.height + "px";
    tr.timer = setTimeout(() => {
      if (!tr.frozen && el.isConnected) {
        el.style.transition = ""; el.style.transform = ""; el.style.height = ""; el.style.overflow = ""; el.style.width = tr.fw;
        el.classList.replace("morph-in", "morphed");   // the menus' entrance stays blocked: removing it replayed the fade from 0
        el._morphBox = null;
      }
      if (el._tr === tr) el._tr = null;
      from.el.remove(); floatDrop(from.el);   // the region: the new menu's only (the morph has ended, the old content faded out)
    }, MORPH_MS + 20);
  }
  const menuItems = () => S.menu ? Array.from(S.menu.el.querySelectorAll(".mi:not([aria-disabled='true']), .menu .btn, .menu .btn-s, .menu .mm-act")) : [];
  function fillMenu(el, items) {
    clear(el);
    for (const it of items) {
      if (it.sep) { el.appendChild(h("div", { class: "sep", role: "separator" })); continue; }
      if (it.head) { el.appendChild(h("div", { class: "mh", role: "presentation", text: it.head })); continue; }
      if (it.node) { el.appendChild(it.node); continue; }
      const b = h("button", { class: "mi" + (it.desc ? " top" : "") + (it.back ? " back" : "") + (it.cls ? " " + it.cls : ""), type: "button", role: it.radio ? "menuitemradio" : "menuitem", tabindex: "-1",
                              "aria-checked": it.radio ? String(!!it.checked) : null, "aria-disabled": it.disabled ? "true" : null, "data-sub": it.sub ? "1" : null, "data-key": it.key || null,
                              "aria-haspopup": it.sub && BUB() ? "menu" : null, "aria-expanded": it.sub && BUB() ? "false" : null,
                              onclick: () => { if (!it.disabled) it.onSelect(); } });
      if (it.lead) b.appendChild(it.lead);
      const g = h("span", { class: "grow", style: "flex:1" }, h("span", { class: "row1" }, h("span", { class: "lb", text: it.label }), it.tag ? h("span", { class: "tag", text: it.tag }) : null));
      if (it.desc) g.appendChild(h("span", { class: "ds", text: it.desc }));
      if (it.hint) g.appendChild(h("span", { class: "mm-hint", text: it.hint }));   // #128: shown on hover / keyboard focus (CSS)
      b.appendChild(g);
      if (it.value) b.appendChild(h("span", { class: "val", text: it.value }));
      if (it.checked) b.appendChild(icon("check", "ck"));
      if (it.sub) b.appendChild(icon("chevron", "sub"));
      el.appendChild(b);
    }
  }
  document.addEventListener("pointerdown", (e) => {
    if (BUB() && !app.contains(e.target) && !menuLayer.contains(e.target)) { bTipHide(); tipHide(); }
    const trigger = e.target && e.target.closest && e.target.closest(".foot [aria-haspopup='menu']");
    if (S.menu && !S.menu.combo && trigger && trigger !== S.menu.anchor) return;   // R41: its click turns this menu into the other
    if (S.menu && !S.menu.el.contains(e.target) && !(S.sub && S.sub.el.contains(e.target)) && !(S.menu.anchor && S.menu.anchor.contains(e.target)) && e.target !== cin && !cin.contains(e.target)) closeMenu();
  }, true);

  // #128 v2 (Paper « #128 Menu des modèles · v2 ancien menu + groupes »): the old menu (6.4, 17US-0), 300 px; the class
  // before the menu is placed (its rows set its height)
  const MM_W = 300, SUB_W = 214;
  // #128: the hint under another provider's model (hover, keyboard focus) makes its menu taller: the region asked of the
  // host follows (bubble)
  function reaskOnHint(el) {
    const reask = () => requestAnimationFrame(() => { if (S.menu && el.isConnected && el.querySelector(".mm-x")) publishSize(); });
    for (const t of ["pointerover", "pointerout", "focusin"]) el.addEventListener(t, reask);
  }
  function openModelMenu(anchor) {
    openMenu(anchor, { label: "Modèle et effort", items: modelItems("main"), align: "right", width: MM_W, cls: "models" });
    if (!S.menu) return;
    S.menu.view = "main";
    if (!BUB()) return;
    // Bubble: « Plus de modèles › » and « Effort › » open a real sub-menu next to this one (pointer: a short pause on the row)
    S.menu.el.addEventListener("pointerover", (e) => {
      const row = e.target.closest && e.target.closest(".mi");
      if (!row || !S.menu || !S.menu.el.contains(row)) return;
      clearTimeout(subTimer);
      if (row.dataset.sub) { if (!S.sub || S.sub.view !== row.dataset.key) subTimer = setTimeout(() => openSub(row.dataset.key, row, false), 120); }
      else if (S.sub) subTimer = setTimeout(() => closeSub(), 250);
    });
    reaskOnHint(S.menu.el);
    S.menu.el.addEventListener("pointerleave", () => { if (S.menu) S.menu.el._keepTop = null; });   // #128 v2: see refreshModelMenu
  }
  // B 1.9 / #128 v2 (Paper 6.4: 17VU-0 next to 17US-0): in the bubble, « Plus de modèles » and « Effort » are true sub-menus
  // beside the model menu, 214 px — on its right, or on its left when there is no room (`overflowRight` / `overflowLeft`).
  // Tops aligned, 4 px apart, slid to stay whole in the room there is (never cut). ArrowRight, Entrée or the pointer opens;
  // ArrowLeft or Échap closes it and returns to its row. The panel, too narrow for two menus side by side (320-380 px, at the
  // window's right edge), keeps the view inside the menu (« ‹ Plus de modèles », « ‹ Effort »), as the old menu did.
  let subTimer = 0;
  function subItems(view) { const it = modelItems(view); while (it.length && (it[0].back || it[0].sep)) it.shift(); return it; }
  function closeSub(restore) {
    clearTimeout(subTimer);
    const sub = S.sub;
    if (!sub) return;
    S.sub = null;
    dropMenu(sub.el); floatDrop(sub.el);
    if (sub.row) sub.row.setAttribute("aria-expanded", "false");
    if (restore && sub.row && sub.row.isConnected) sub.row.focus({ preventScroll: true });
  }
  function openSub(view, row, focus) {
    if (!S.menu || !row) return;
    clearTimeout(subTimer);
    if (S.sub && S.sub.view === view) { if (focus) subFocus(); return; }
    let from = null;
    if (S.sub) {   // R41: Effort ↔ Plus de modèles: the sub-menu transforms (« Réduire les animations »: swapped in one image)
      const old = S.sub; S.sub = null; clearTimeout(subTimer);
      if (old.row) old.row.setAttribute("aria-expanded", "false");
      from = leaveMenu(old.el);
    }
    const width = SUB_W;   // Paper 17VU-0 / #128 v2: both sub-menus 214 px
    const el = h("div", { class: "menu models sub-menu await-region", role: "menu", "aria-label": view === "effort" ? "Effort" : "Plus de modèles", tabindex: "-1" });
    fillMenu(el, subItems(view));
    menuLayer.appendChild(el);
    S.sub = { el, view, row };
    row.setAttribute("aria-expanded", "true");
    const parent = S.menu.el;
    floatSet(el, (lim, H) => {
      const W = S.lay.maxW, top = -lim.top, bottom = H + lim.bottom;
      el.style.width = width + "px"; el.style.maxHeight = "";
      const x0 = parseFloat(parent.style.left) || 0, y0 = parseFloat(parent.style.top) || 0, pw = parent.offsetWidth;
      let sh = el.offsetHeight;
      let x = x0 + pw + 4, from = "left";
      if (x + width > W + lim.right) { x = x0 - 4 - width; from = "right"; if (x < -lim.left) { x = Math.max(-lim.left, Math.min(x0 + pw - width, W + lim.right - width)); from = "left"; } }
      // #128: whole in the room there is — slid up (or down) from the menu's top; taller than all that room: it scrolls there
      if (sh > bottom - top) { el.style.maxHeight = (bottom - top) + "px"; sh = el.offsetHeight; }
      const y = Math.max(top, Math.min(y0, bottom - sh));
      el.style.left = Math.round(x) + "px"; el.style.top = Math.round(y) + "px";
      el.style.setProperty("--origin", "top " + from);
      return { x, y, w: width, h: sh, pad: SHADOW.none };
    });
    enterMenu(el, from);
    reaskOnHint(el);
    el.addEventListener("pointerover", () => clearTimeout(subTimer));
    el.addEventListener("keydown", (e) => {
      const its = Array.from(el.querySelectorAll(".mi:not([aria-disabled='true'])")), i = its.indexOf(document.activeElement);
      if (e.key === "ArrowDown" || e.key === "ArrowUp") { e.preventDefault(); const n = its.length; if (n) its[(i + (e.key === "ArrowDown" ? 1 : n - 1) + n) % n].focus(); }
      else if (e.key === "Home") { e.preventDefault(); its[0] && its[0].focus(); }
      else if (e.key === "End") { e.preventDefault(); its[its.length - 1] && its[its.length - 1].focus(); }
      else if (e.key === "ArrowLeft" || e.key === "Escape") { e.preventDefault(); e.stopPropagation(); closeSub(true); }
      else if (e.key === "Tab") closeMenu();
    });
    if (focus) subFocus();
  }
  function subFocus() {
    if (!S.sub) return;
    const its = Array.from(S.sub.el.querySelectorAll(".mi:not([aria-disabled='true'])"));
    (its.find((i) => i.getAttribute("aria-checked") === "true") || its[0] || S.sub.el).focus({ preventScroll: true });
  }
  const subOrView = (view) => () => {
    if (!BUB()) { showModelView(view); return; }
    const row = S.menu && S.menu.el.querySelector(".mi[data-key='" + view + "']");
    openSub(view, row, true);
  };
  function showModelView(view, from) {
    if (!S.menu) return;
    S.menu.view = view;
    fillMenu(S.menu.el, modelItems(view));
    S.menu.el.setAttribute("aria-label", view === "effort" ? "Effort" : view === "more" ? "Plus de modèles" : "Modèle et effort");
    place(S.menu.el, S.menu.anchor, "right", view === "effort" ? SUB_W : MM_W);   // « ‹ Plus de modèles »: 300 (Paper v2, board 1)
    const its = menuItems();
    const back = from && S.menu.el.querySelector(".mi[data-key='" + from + "']");
    (back || its.find((i) => i.getAttribute("aria-checked") === "true") || its.find((i) => !i.classList.contains("back")) || its[0] || S.menu.el).focus({ preventScroll: BUB() });
  }
  // The model menu never changes under the user (the owner, on the published version: it opened with one list, then redrew
  // itself in place with another). While it is open, what a new state says about models — each agent's list (the background
  // read, a session that starts, the cache), the chosen model and agent, the efforts — waits (holdModelLists): the menu, its
  // sub-menus and the closed button keep what they showed. It applies when the menu closes (releaseModelLists), with
  // today's rule for a chosen model the new list lacks (the host's); the next opening shows it. A choice the user made in
  // the menu meanwhile wins over a held value (the host confirms it in its next state).
  const HELD = ["agentId", "model", "efforts", "effort"];
  const modelMenuOpen = () => !!(S.menu && !S.menu.combo && S.menu.view);
  function holdModelLists(m) {
    if (!modelMenuOpen()) { releaseModelLists(); return; }
    const hd = S.held || (S.held = { was: {}, val: {}, models: null });
    for (const k of HELD) if (k in m) { if (!(k in hd.was)) hd.was[k] = S.st[k]; hd.val[k] = m[k]; m[k] = S.st[k]; }
    if (Array.isArray(m.agents)) {
      hd.models = new Map();
      for (const a of m.agents) {
        if (!a || typeof a !== "object" || typeof a.id !== "string") continue;
        const old = agentById(a.id); hd.models.set(a.id, a.models);
        if (old) a.models = old.models;
      }
    }
  }
  function releaseModelLists() {
    const hd = S.held; if (!hd) return;
    S.held = null;
    for (const k of Object.keys(hd.val)) if (S.st[k] === hd.was[k]) S.st[k] = hd.val[k];
    if (hd.models) for (const a of S.st.agents || []) if (hd.models.has(a.id)) a.models = hd.models.get(a.id);
    if (!S.st.agentId && S.st.agents && S.st.agents[0]) S.st.agentId = S.st.agents[0].id;
    renderHeader(); renderComposerBar(); updateView(); renderDock(); refreshWaiting();
  }
  // #128 v2: an open model menu is redrawn only for what is not held above (a provider's state, the chat's first message):
  // the same view, the keyboard focus on the same row (else the chosen one); while the pointer is over the menu its top
  // stays where it is (it grows downward, over its button if need be, still whole), so the row under the pointer stays
  // under it; the bubble's open sub-menu is redrawn too. Nothing changed: nothing is touched.
  const menuSig = (el) => Array.from(el.children).map((n) => n.className + "|" + n.textContent + "|" + (n.getAttribute("aria-checked") || "") + (n.getAttribute("aria-disabled") || "")).join("|");
  function rowKey(n) {
    if (!n || !n.classList) return "";
    if (n.classList.contains("mm-act")) return "act:" + n.getAttribute("aria-label");
    if (!n.classList.contains("mi")) return "";
    if (n.classList.contains("back")) return "back";
    if (n.dataset.key) return "key:" + n.dataset.key;
    let g = n.previousElementSibling; while (g && !g.classList.contains("mm-head")) g = g.previousElementSibling;
    return "row:" + (g ? g.querySelector(".mm-hl").textContent : "") + "|" + n.querySelector(".lb").textContent;
  }
  const findRow = (root, key) => key ? Array.from(root.querySelectorAll(".mi, .mm-act")).find((n) => rowKey(n) === key) || null : null;
  function refreshModelMenu() {
    const M = S.menu;
    if (!M || M.combo || !M.view || !M.el.isConnected || M.el.classList.contains("menu-ghost")) return;
    const fresh = h("div"); fillMenu(fresh, modelItems(M.view));
    const sub = S.sub && S.sub.el.isConnected ? S.sub : null, freshSub = sub ? h("div") : null;
    if (sub) fillMenu(freshSub, subItems(sub.view));
    if (menuSig(fresh) === menuSig(M.el) && (!sub || menuSig(freshSub) === menuSig(sub.el))) return;
    const a = document.activeElement, inSub = !!(sub && sub.el.contains(a)), inMain = M.el.contains(a);
    const key = inMain || inSub ? rowKey(a) : "";
    const hovered = M.el.matches(":hover") || !!(sub && sub.el.matches(":hover"));
    const was = M.el.getBoundingClientRect();
    clear(M.el); while (fresh.firstChild) M.el.appendChild(fresh.firstChild);
    if (sub) {
      const row = M.el.querySelector(".mi[data-key='" + sub.view + "']");
      if (!row || !freshSub.querySelector(".mi")) closeSub();
      else { clear(sub.el); while (freshSub.firstChild) sub.el.appendChild(freshSub.firstChild); sub.row = row; row.setAttribute("aria-expanded", "true"); }
    }
    if (BUB()) {
      M.el._keepTop = hovered ? was.top - app.getBoundingClientRect().top : null;
      publishSize();
    } else if (hovered) {   // the panel: the same top, the menu whole in the page
      const box = M.el.offsetParent ? M.el.offsetParent.getBoundingClientRect() : { top: 0, height: innerHeight };
      M.el.style.bottom = ""; M.el.style.top = Math.max(8, Math.min(was.top - box.top, box.height - 8 - M.el.offsetHeight)) + "px";
    } else place(M.el, M.anchor, "right", M.view === "effort" ? SUB_W : MM_W);
    if (!key) return;
    const root = inSub && S.sub ? S.sub.el : M.el;
    const t = findRow(root, key) || root.querySelector(".mi[aria-checked='true']") || root.querySelector(".mi:not(.back):not([aria-disabled='true'])");
    if (t) t.focus({ preventScroll: true });
  }
  // R42: the model changes at any time with no confirmation. The same provider keeps the chat; another provider (#128)
  // opens a new chat when this one has messages — the host decides (`setModel` / `setAgent` with the other agent), the page
  // only tells it beforehand (the row's hint). Agents are compared by id: the state is sent again often (bubble), so the
  // same agent may be another object.
  const chatHasMessages = () => S.users.size > 0 || S.turns.size > 0;
  // #128 v2 — which models the first level shows (Val: « seulement les derniers modèles »), from the names the agent gives,
  // the same rule for every agent (nothing written per agent or per model):
  //   · a model's LINE is what its name says before its version number — after it when the name starts with the number —
  //     and its VERSION that number: « Opus 5.5 » → opus 5.5, « GPT-5.5 mini » → gpt 5.5, « GPT-5.3-Codex » → gpt 5.3,
  //     Codex's own names « 6.2 Sol » → sol 6.2, « 6.1 Terra » → terra 6.1;
  //   · first level: the models of each line's newest version, in the agent's order (Opus 5.5, Sonnet 5.5, Fable 5.2,
  //     Haiku 5.5; GPT-5.5, GPT-5.5 mini). A context-size variant of one of them (« (1M context) », « [1m] ») is not;
  //   · the agent's default model (« Par défaut ») is always on the first level;
  //   · a name without a version: « Plus de modèles » when the agent versions its other models; an agent that versions
  //     none keeps its first 4 models on the first level (the old menu's « au-delà de 4 modèles »);
  //   · everything else: « Plus de modèles », in the agent's order.
  const CTX_VARIANT = /\s*(?:\(\s*\d+\s*[mk]\b[^)]*\)|\[\s*\d+\s*[mk]\s*\])\s*$/i, FIRST_WHEN_UNVERSIONED = 4;
  function splitModels(models) {
    const ms = models || [];
    const info = ms.map((m) => {
      const name = String(m.label || m.id || ""), base = name.replace(CTX_VARIANT, ""), v = /\d+(?:\.\d+)*/.exec(base);
      const before = v ? base.slice(0, v.index).toLowerCase().replace(/[\s\-_.:/]+$/, "").trim() : null;
      return { m, ctx: base !== name, v: v ? v[0].split(".").map(Number) : null, line: v ? before || base.slice(v.index + v[0].length).toLowerCase().replace(/^[\s\-_.:/]+/, "").trim() : null };
    });
    const cmp = (a, b) => { for (let i = 0; i < Math.max(a.length, b.length); i++) { const d = (a[i] || 0) - (b[i] || 0); if (d) return d; } return 0; };
    let firstSet;
    if (!info.some((x) => x.v)) firstSet = new Set(info.slice(0, FIRST_WHEN_UNVERSIONED).map((x) => x.m));
    else {
      const newest = new Map();
      for (const x of info) if (x.v && (!newest.has(x.line) || cmp(x.v, newest.get(x.line)) > 0)) newest.set(x.line, x.v);
      firstSet = new Set(info.filter((x) => x.v && !x.ctx && cmp(x.v, newest.get(x.line)) === 0).map((x) => x.m));
    }
    for (const x of info) if (x.m.isDefault) firstSet.add(x.m);
    return { first: ms.filter((m) => firstSet.has(m)), more: ms.filter((m) => !firstSet.has(m)) };
  }
  function chooseModel(a, m) {
    const cur = curAgent();
    closeSub(); closeMenu(true);
    if (m) { post("setModel", { id: m.id, agentId: a.id }); S.st.model = m.id; }
    else if (!cur || a.id !== cur.id) post("setAgent", { id: a.id });
    if (!cur || a.id !== cur.id) S.st.agentId = a.id;
    renderComposerBar();
  }
  function modelItems(view) {
    const cur = curAgent(), items = [];
    const back = (label) => ({ back: true, label, lead: icon("chevron", "lead backi"), onSelect: () => showModelView("main", view) });
    const efforts = visibleEfforts();
    if (view === "effort") {
      items.push(back("Effort"), { sep: true });
      for (const e of efforts) items.push({ radio: true, label: effortName(e.id, e.label), checked: e.id === S.st.effort,
        onSelect: () => { post("setEffort", { id: e.id }); S.st.effort = e.id; closeMenu(true); renderComposerBar(); } });
      return items;
    }
    // #128 v2 (Paper « #128 Menu des modèles · v2 ancien menu + groupes »): the old menu, and one group per provider the host
    // lists, in its order (Claude Code, then Codex): its header (logo, name), then its LATEST models (`splitModels`, never a
    // name written here); every other model under « Plus de modèles › », grouped the same way. A provider that cannot answer
    // yet keeps its group: the header says why with the action that fixes it (Connecter, Installer, Réessayer — the existing
    // flows), its models greyed out (32 %), not choosable. A model of the other provider says, under its name, that it opens
    // a new chat (when this one has messages). « Plus de modèles › » then « Effort › » at the bottom, as before.
    const hasChat = chatHasMessages(), agents = S.st.agents || [];
    const row = (a, label, m, usable) => {
      const other = !cur || a.id !== cur.id;
      return { radio: true, label, tag: m && m.isDefault ? "Par défaut" : null, cls: other && usable && hasChat ? "mm-x" : null,
               hint: other && usable && hasChat ? "Passer à " + a.name + " ouvre un nouveau chat" : null, disabled: !usable,
               checked: !other && (m ? m.id === S.st.model : !curModel()), onSelect: () => chooseModel(a, m) };
    };
    if (view === "more") {
      items.push(back("Plus de modèles"));
      for (const a of agents) {
        const rest = splitModels(a.models).more;
        if (!rest.length) continue;
        const usable = CONNECTED.includes(a.status);
        items.push({ sep: true }, { node: groupHead(a, usable) });
        for (const m of rest) items.push(row(a, m.label, m, usable));
      }
      return items;
    }
    let more = false;
    agents.forEach((a, i) => {
      const usable = CONNECTED.includes(a.status), ms = a.models || [], split = splitModels(ms);
      if (i) items.push({ sep: true });
      items.push({ node: groupHead(a, usable) });
      for (const m of split.first) items.push(row(a, m.label, m, usable));
      if (split.more.length) more = true;
      // #129 / R13: a provider ready but whose models are not known yet (new profile, its agent never started here) — its
      // group and one row naming the model it will use (the button's own fallback, FALLBACK_MODEL): the bubble's menu
      // is never the empty 14 px box #129 fixed, and the choice is a model, never « Claude Code » / « Codex »
      if (!ms.length && usable) items.push(row(a, fallbackModel(a).label, null, true));
    });
    if (more || efforts.length) items.push({ sep: true });
    if (more) items.push({ label: "Plus de modèles", sub: true, key: "more", onSelect: subOrView("more") });
    if (efforts.length) items.push({ label: "Effort", value: curEffort() ? effortName(curEffort().id, curEffort().label) : "", sub: true, key: "effort", onSelect: subOrView("effort") });
    return items;
  }
  // #128 v2: a provider's header (Paper: logo 14 + name 12/16 Medium #929292, 8 apart, padding 6 10 2, not clickable); not
  // ready: « Codex · non connecté » and its action at the right (accent button 22 px)
  const MM_STATE = { notConnected: "non connecté", notInstalled: "pas installé", error: "erreur" };
  function groupHead(a, usable) {
    const act = usable ? null : agentAction(a);
    const word = usable ? "" : MM_STATE[a.status] || "";
    const label = act && a.status === "notConnected" ? "Connecter" : act ? act.label : "";
    return h("div", { class: "mm-head" + (act ? " mm-off" : ""), role: "presentation" },
      h("span", { class: "mm-hl" }, agentIcon(a, "mm-logo"), h("span", { class: "mm-hn", text: a.name + (word ? " · " + word : "") })),
      act ? h("button", { class: "mm-act", type: "button", role: "menuitem", tabindex: "-1", "aria-label": label + " " + a.name,
                          onclick: () => { act.run(); closeMenu(true); } }, label) : null);
  }
  function agentAction(a) {
    if (a.status === "notConnected") return { label: "Se connecter", run: () => post("agent.connect", { agentId: a.id, methodId: a.authMethods && a.authMethods[0] ? a.authMethods[0].id : undefined }) };
    if (a.status === "notInstalled") return { label: "Installer", run: () => post("agents.setup.open") };   // « Ton agent »: the screen, where the click is the consent
    if (a.status === "error") return { label: a.update === true ? tr("agents_action_update") : "Réessayer", run: () => post("agent.prepare", { agentId: a.id }) };   // QC chat 11: too old → « Mettre à jour » (the screen it opens says it)
    return null;
  }
  const statusText = (a) => a.detail || ({ ready: "Installé", starting: "Démarrage…", preparing: "Préparation…", notInstalled: "Pas installé", notConnected: "Pas connecté", error: "Erreur" })[a.status] || "";
  function openModeMenu(anchor) {
    // Paper 14RK-0: 290 px, rows 8/10, the two automatic modes' icons in the accent (16 px), the others white (15 px)
    const items = shownModes().map((m) => ({ radio: true, label: m.label, desc: m.desc, checked: m.id === S.st.mode,
      lead: icon(m.icon, "lead m-" + m.kind),
      onSelect: () => { post("setMode", { id: m.id }); S.st.mode = m.id; closeMenu(true); renderComposerBar(); } }));
    openMenu(anchor, { label: "Mode", items, align: "left", width: 290, cls: "modes" });
  }
  function openPlusMenu(anchor) {
    const items = [];
    // R22: with one action only (the folder is sure), « + » does it at once — no menu
    if ((S.st.folder && S.st.askFolder !== true) && !(S.st.capabilities && S.st.capabilities.image === false)) { closeMenu(); post("attachImage", { source: "picker" }); return; }
    if (S.st.capabilities && S.st.capabilities.image === false) items.push({ label: "Joindre une image", desc: "Cet agent ne lit pas les images", disabled: true, lead: icon("k-image", "lead"), onSelect: () => {} });
    else items.push({ label: "Joindre une image", lead: icon("k-image", "lead"), onSelect: () => { closeMenu(true); post("attachImage", { source: "picker" }); } });
    // B 1.9 (R5): a folder found for sure is never shown nor changed from the input. Only when the browser is not sure
    // (`askFolder`, or no folder yet) does the menu offer to choose it — by its name, not its path (Paper 156L-0).
    if (!S.st.folder || S.st.askFolder === true)
      items.push({ label: "Choisir le dossier…", desc: folderName(S.st.folder) || null, lead: icon("folder", "lead"), onSelect: () => { closeMenu(true); post("folder.choose"); } });
    openMenu(anchor, { label: "Joindre", items, align: "left", width: 260 });
  }

  // Combobox menus (@ and /): focus stays in the composer, aria-activedescendant follows the row.
  function openCombo(kind, rows, foot) {
    const id = "combo";
    const el = h("div", { class: "menu", role: "listbox", id, "aria-label": kind === "@" ? "Éléments et fichiers" : "Actions" });
    const prev = S.menu && S.menu.combo === kind ? S.menu.active : 0;
    if (S.menu && !S.menu.combo) closeMenu();
    if (S.menu) S.menu.el.remove();
    S.menu = { el, combo: kind, rows, active: Math.min(prev, Math.max(0, rows.filter((r) => r.pick).length - 1)) };
    let n = 0;
    for (const r of rows) {
      if (r.head) { el.appendChild(h("div", { class: "mh", role: "presentation", text: r.head })); continue; }
      const k = n++;
      const opt = h("div", { class: kind === "/" ? "mi slash" : "mi pick", role: "option", id: "opt-" + k, "aria-selected": String(k === S.menu.active),
                             onmousedown: (e) => e.preventDefault(), onclick: () => { r.pick(); } });
      if (kind === "/") opt.append(h("span", { class: "lb", text: "/" + r.label }), r.desc ? h("span", { class: "ds", text: r.desc }) : null);
      else opt.append(icon(r.icon, "kind"), h("span", { class: "lb", text: r.label }), r.hint ? h("span", { class: "hint", text: r.hint }) : null);
      el.appendChild(opt);
    }
    if (!n) el.appendChild(h("div", { class: "mh", text: kind === "@" ? "Aucun élément ni fichier" : "Aucune action" }));
    el.appendChild(h("div", { class: "mfoot", "aria-hidden": "true" },
      h("span", { class: "k" }, h("span", { class: "kcs" }, h("span", { class: "kc" }, "↑"), h("span", { class: "kc" }, "↓")), "Choisir"),
      h("span", { class: "k" }, h("span", { class: "kc" }, "↵"), "Ajouter"),
      h("span", { class: "k" }, h("span", { class: "kc" }, "Echap"), "Fermer")));
    menuLayer.appendChild(el);
    place(el, composer, "left", composer.getBoundingClientRect().width);
    cin.setAttribute("aria-controls", id);
    cin.setAttribute("aria-activedescendant", n ? "opt-" + S.menu.active : "");
  }
  function comboKey(e) {
    const opts = Array.from(S.menu.el.querySelectorAll("[role=option]"));
    const picks = S.menu.rows.filter((r) => r.pick);
    if (e.key === "ArrowDown" || e.key === "ArrowUp") {
      e.preventDefault();
      if (!opts.length) return true;
      S.menu.active = (S.menu.active + (e.key === "ArrowDown" ? 1 : opts.length - 1)) % opts.length;
      opts.forEach((o, i) => o.setAttribute("aria-selected", String(i === S.menu.active)));
      opts[S.menu.active].scrollIntoView({ block: "nearest" });
      cin.setAttribute("aria-activedescendant", "opt-" + S.menu.active);
      return true;
    }
    if ((e.key === "Enter" || e.key === "Tab") && !e.shiftKey && picks[S.menu.active]) { e.preventDefault(); picks[S.menu.active].pick(); return true; }
    if (e.key === "Escape") { e.preventDefault(); e.stopPropagation(); closeMenu(); return true; }
    return false;
  }
  const kindOf = (k) => (KINDS.includes(k) ? "k-" + k : "k-block");
  let mentionCtx = null;
  function openMentionMenu(q, node, offset) {
    mentionCtx = { q, node, offset };
    const ms = S.mentions && S.mentions.query === q ? S.mentions : S.mentions || { elements: [], files: [] };
    const ql = q.toLowerCase();
    const els = (ms.elements || []).filter((e) => !ql || (e.label + " " + (e.hint || "")).toLowerCase().includes(ql)).slice(0, 6);
    const files = (ms.files || []).filter((f) => !ql || f.path.toLowerCase().includes(ql)).slice(0, 6);
    const rows = [];
    if (els.length) rows.push({ head: "Éléments de la page" });
    for (const e of els) rows.push({ label: e.label, hint: e.hint || e.text || "", icon: kindOf(e.kind), pick: () => pickMention({ element: e }) });
    if (files.length) rows.push({ head: "Fichiers du projet" });
    for (const f of files) rows.push({ label: f.path.split(/[\\/]/).pop(), hint: f.dir || "", icon: "code", pick: () => pickMention({ file: f }) });
    openCombo("@", rows);
  }
  function pickMention(choice) {
    const c = mentionCtx;
    closeMenu();
    if (!c || !c.node.isConnected) return;
    const r = document.createRange();
    r.setStart(c.node, Math.max(0, c.offset));
    r.setEnd(c.node, Math.min(c.node.nodeValue.length, c.offset + 1 + c.q.length));
    const sel = window.getSelection(); sel.removeAllRanges(); sel.addRange(r);
    if (choice.element) { S.cEls.set(choice.element.id, choice.element); insertNodeAtCaret(chipNode(choice.element, true)); }
    else document.execCommand("insertText", false, "@" + (choice.file.dir ? choice.file.dir.replace(/[\\/]$/, "") + "/" : "") + choice.file.path.split(/[\\/]/).pop() + " ");
    updateSend();
  }
  function openCommandMenu(q) {
    const ql = q.toLowerCase();
    // the commands are the agent's own (the panel has none)
    const all = S.commands || [];
    const rows = all.filter((c) => c.name.toLowerCase().startsWith(ql) || !ql).slice(0, 8)
      .map((c) => ({ label: c.name, desc: c.description, pick: () => {
        closeMenu(); clear(cin); cin.focus();
        document.execCommand("insertText", false, "/" + c.name + " "); updateSend(); } }));
    openCombo("/", rows);
  }

  // ---------------------------------------------------------------- dock (strips, queue, permission, composer)
  function derivedStrips() {
    const out = [];
    if (S.st.disabledReason) out.push({ id: "site", tone: "neutral", text: S.st.disabledReason });
    // bubble: there is no « Où est le code de ce site ? » screen — one line says what is missing, with its action
    else if (BUB() && S.st.folder === null) out.push({ id: "folder", tone: "neutral", text: "Choisissez le dossier du projet pour commencer.", action: { id: "choose", label: "Choisir le dossier…" } });
    const a = curAgent();
    if (a && S.st.folder && !(tasShown() && !log.firstChild)) {   // « Ton agent »: the block (empty chat) already says it
      if (a.status === "notConnected") out.push({ id: "agent", tone: "danger", text: typeof a.notice === "string" && a.notice && a.notice.length <= 200 ? a.notice : a.name + " n'est pas connecté.", action: { id: "connect", label: "Se connecter" } });
      else if (a.status === "notInstalled") out.push({ id: "agent", tone: "neutral", text: a.name + " n'est pas installé sur cet ordinateur.", action: { id: "prepare", label: "Installer" } });
      // QC chat 18: « Connexion… » (a sign-in page left open in a tab) can be cancelled from here too, as in the block
      else if (a.status === "preparing") out.push({ id: "agent", tone: "neutral", text: (a.detail || "Préparation de " + a.name + "…"), progress: a.progress, action: a.signingIn === true ? { id: "cancel", label: tr("ton_agent_row_cancel") } : undefined });
      else if (a.status === "error") out.push({ id: "agent", tone: "danger", text: a.detail || a.name + " n'a pas pu démarrer.", action: { id: "prepare", label: agentAction(a).label } });
    }
    return out;
  }
  function allStrips() {
    let all = Array.from(S.strips.values()).concat(derivedStrips());
    // bubble: the waiting message already says « Commencera après le travail en cours sur … » under itself (queue.after);
    // the host's strip that says the same thing (`wait`) would repeat it
    if (BUB() && S.queue.some((q) => q.after)) all = all.filter((s) => s.id !== "wait");
    return all;
  }
  function activeStrip() {
    const all = allStrips();
    return all.find((s) => s.tone === "danger") || all[0] || null;
  }
  // QC chat 1: a refusal of the input (an image, a folder: `error` scope composer, `errorId`) says why above it but never
  // locks it — only what stops a message from leaving (an agent not connected, a broken agent) greys the input
  const hasDangerStrip = () => allStrips().some((s) => s.tone === "danger" && !s.errorId);
  // …and it goes at the next action: an image added or removed, a folder chosen, a word typed, another conversation
  function clearComposerErrors() {
    let gone = false;
    for (const k of Array.from(S.strips.keys())) if (S.strips.get(k).errorId) { S.strips.delete(k); gone = true; }
    if (gone) renderDock(true);
    return gone;
  }
  // QC chat 2: a refusal the page makes itself (a pasted image over 9 Mo) shows as the host's do — the last one only
  function composerRefusal(text, id, action) {
    for (const k of Array.from(S.strips.keys())) if (S.strips.get(k).errorId) S.strips.delete(k);
    const errorId = id || "page";
    S.strips.set("err:" + errorId, { id: "err:" + errorId, errorId, tone: "danger", text, action });
    renderDock(true);
  }
  function stripAction(s) {
    if (s.id === "folder") { post("folder.choose"); return; }
    if (s.id === "agent" && s.action && s.action.id === "cancel") { const a = curAgent(); if (a) post("agents.setup.act", { agentId: a.id, action: "cancel" }); return; }   // QC chat 18
    if (s.id === "agent") { const a = curAgent(); const act = a && agentAction(a); if (act) act.run(); return; }
    if (s.errorId) post("error.action", { errorId: s.errorId, actionId: s.action.id });
    else post("strip.action", { stripId: s.id, actionId: s.action.id });
  }
  function stripNode(s) {
    return h("div", { class: "strip " + (s.tone === "danger" ? "danger" : ""), role: s.tone === "danger" ? "alert" : "status" },
      h("div", { class: "tx" }, s.text, s.progress != null ? h("div", { class: "progress", role: "progressbar", "aria-valuemin": "0", "aria-valuemax": "100", "aria-valuenow": String(Math.round(s.progress * 100)) },
        h("i", { style: "width:" + Math.round(s.progress * 100) + "%" })) : null),
      s.action ? h("button", { class: "btn-s", type: "button", onclick: () => stripAction(s) }, s.action.label) : null);
  }
  // O10: while a request is shown, a redraw of the dock (another request queued behind it, a strip, the state) keeps the
  // card the user is answering — the words typed in « à la place », the switch, the keyboard — and only its « 1 sur N »
  // changes. A card is built for a new request only.
  function permKept(p) {
    const card = dock.querySelector(".perm, .bperm");
    if (!card || card.__req !== p.requestId) return false;
    let of = card.querySelector(".perm-of");
    if (S.perms.length > 1) { if (!of) { of = h("span", { class: "perm-of" }); card.querySelector("#perm-t").after(of); } of.textContent = "1 sur " + S.perms.length; }
    else if (of) of.remove();
    return true;
  }
  // Cards #2 / #3 (Fix's audit): the input left the dock in one image while the card rose from nothing (~100 ms of an
  // almost empty dock), the card left in one image on the answer, and the next request blinked from nothing though it is
  // the same card with other words. What leaves now stays where it was, over what arrives, and fades in 120 ms (a copy, in
  // a layer of its own — out of the flow, out of the screen reader); the card still rises in, the input comes back with a
  // fade, and a next request takes the answered one's place with only its words fading in.
  let dockShown = "";
  function dockHandOver(next) {
    const was = dockShown; dockShown = next;
    if (!was || was === next || was[0] === "v" || next[0] === "v" || S.replay || !dock.isConnected || !dock.firstChild) return "";
    const r = dock.getBoundingClientRect(), ar = app.getBoundingClientRect();
    if (!r.height || !dockGhosts.animate) return "";
    const g = dock.cloneNode(true);
    const ins = dock.querySelectorAll("input"), gins = g.querySelectorAll("input");
    gins.forEach((n, i) => { if (ins[i]) n.value = ins[i].value; });
    for (const n of [g, ...g.querySelectorAll("*")]) {   // a picture only: no id, no role, nothing to focus or read
      for (const at of Array.from(n.attributes)) if (at.name === "id" || at.name === "role" || at.name === "tabindex" || at.name === "contenteditable" || at.name.startsWith("aria-")) n.removeAttribute(at.name);
      n.classList.remove("pop-in", "dock-in", "perm-swap", "enter");
    }
    g.inert = true;
    g.style.cssText = "position:absolute;margin:0;pointer-events:none;left:" + (r.left - ar.left - app.clientLeft) + "px;width:" + r.width + "px;bottom:" + (ar.top + app.clientTop + app.clientHeight - r.bottom) + "px";
    dockGhosts.appendChild(g);
    const a = g.animate([{ opacity: 1 }, { opacity: 0 }], { duration: 120, easing: "ease-out", fill: "forwards" });
    a.onfinish = a.oncancel = () => g.remove();
    return was[0] === "p" && next[0] === "p" ? "swap" : "in";
  }
  function dockIn(n) { if (!n || S.replay) return; n.classList.remove("dock-in"); void n.offsetWidth; n.classList.add("dock-in"); }
  // cards #9: a strip's progress (an agent being prepared: « … 42 % », then « … 70 % ») changes in place — its words and
  // its bar's width; the bar glides (its 200 ms transition, which never ran on a bar drawn new at each step)
  const dockStrip = (s) => (s ? Object.assign({}, s, { text: undefined, progress: s.progress != null ? 0 : undefined }) : s);
  function stripProgress(s) {
    const st = s ? dock.querySelector(".strip") : null, tx = st && st.querySelector(".tx");
    if (!tx) return;
    if (tx.firstChild && tx.firstChild.nodeType === 3 && tx.firstChild.data !== s.text) tx.firstChild.data = s.text;
    const bar = s.progress != null ? tx.querySelector(".progress") : null;
    if (!bar) return;
    const v = Math.round(s.progress * 100);
    if (bar.getAttribute("aria-valuenow") !== String(v)) { bar.setAttribute("aria-valuenow", String(v)); bar.firstChild.style.width = v + "%"; }
  }
  let lastDockKey = "";
  function renderDock(force) {
    if (BUB()) { renderDockB(force); return; }
    const p = S.perms[0];
    const s = activeStrip();
    const key = JSON.stringify([p && p.requestId, S.perms.length, dockStrip(s), S.queue, S.st.disabledReason]);
    if (!force && key === lastDockKey) { composer.classList.toggle("disabled", !!(S.st.disabledReason || hasDangerStrip())); updateSend(); stripProgress(s); return; }
    lastDockKey = key;
    if (p && permKept(p)) { dockShown = "p:" + p.requestId; return; }
    const hadFocusInComposer = composer.contains(document.activeElement);
    const ho = dockHandOver(p ? "p:" + p.requestId : "c");
    clear(dock);
    if (cbTipFor && !cbTipFor.isConnected) cbTipHide();   // QC chat 10: a waiting message's bubble never outlives its row
    dock.className = "dock"; ruleEl.hidden = true;
    if (p) { dock.appendChild(permCard(p, hadFocusInComposer, ho === "swap")); return; }
    for (const q of S.queue) {
      // QC chat 10: a waiting message cut by « … » shows its whole text in the chat's bubble (C5) — on hover of the text, and
      // on keyboard focus of « Envoyer maintenant » (what will leave is read before it leaves); only when it is cut
      const tx = h("span", { class: "tx", text: q.text });
      const now = h("button", { class: "btn-s", type: "button", onclick: () => post("queue.sendNow", { id: q.id }) }, "Envoyer maintenant");
      const whole = q.text.length > 800 ? q.text.slice(0, 799) + "…" : q.text;
      const cutOnly = () => (tx.scrollWidth - tx.clientWidth > 0.5 || /\n/.test(q.text.trim()) ? whole : "");
      cbTipBind(tx, cutOnly); cbTipBind(now, cutOnly);
      dock.appendChild(h("div", { class: "queue", role: "group", "aria-label": "Suite en file" },
        h("span", { class: "tag", text: "En file" }), tx, now,
        h("button", { class: "icon-btn", type: "button", "aria-label": "Retirer de la file", onclick: () => post("queue.remove", { id: q.id }) }, icon("close"))));
    }
    const stack = h("div", { class: "stack" });
    if (s) stack.appendChild(stripNode(s));
    stack.appendChild(composer);
    if (ho) dockIn(stack);
    composer.classList.toggle("disabled", !!(S.st.disabledReason || hasDangerStrip()));
    cin.setAttribute("contenteditable", S.st.disabledReason ? "false" : "true");
    cin.setAttribute("aria-disabled", S.st.disabledReason ? "true" : "false");
    dock.append(stack, sendHint, keysRow);
    if (hadFocusInComposer) cin.focus();
    updateSend();
  }

  // Tool names never reach the reader raw: mcp__<server>__<tool> becomes « Lister les annotations » (Annotations du navigateur).
  const TOOL_RE = /\bmcp__([A-Za-z0-9.-]+(?:_[A-Za-z0-9.-]+)*?)__([A-Za-z0-9_.-]+)/;
  const VERBS = { list: "Lister", get: "Lire", read: "Lire", fetch: "Récupérer", show: "Afficher", view: "Afficher", create: "Créer", add: "Ajouter", new: "Créer",
    update: "Modifier", edit: "Modifier", set: "Régler", write: "Écrire", save: "Enregistrer", delete: "Supprimer", remove: "Retirer", search: "Chercher", find: "Chercher",
    query: "Interroger", resolve: "Marquer comme traitée", claim: "Prendre en charge", release: "Relâcher", open: "Ouvrir", close: "Fermer", run: "Lancer",
    start: "Démarrer", stop: "Arrêter", capture: "Capturer", screenshot: "Capturer", navigate: "Ouvrir", click: "Cliquer sur", send: "Envoyer", reply: "Répondre à",
    check: "Vérifier", count: "Compter", select: "Choisir", reload: "Recharger", wait: "Attendre", evaluate: "Évaluer", install: "Installer" };
  const NOUNS = { annotations: "les annotations", annotation: "une annotation", screenshot: "une capture", screenshots: "des captures", file: "un fichier", files: "les fichiers",
    page: "la page", pages: "les pages", console: "la console", logs: "les journaux", log: "le journal", element: "un élément", elements: "les éléments",
    selection: "la sélection", tab: "un onglet", tabs: "les onglets", site: "le site", sites: "les sites", comment: "un commentaire", comments: "les commentaires",
    status: "l'état", url: "l'adresse", network: "le réseau", requests: "les requêtes", errors: "les erreurs", styles: "les styles", snapshot: "un instantané" };
  const SERVERS = { "browser-annotations": "Annotations du navigateur" };
  const cap = (t) => (t ? t[0].toUpperCase() + t.slice(1) : t);
  function serverLabel(srv) { const base = srv.replace(/[-_](preview|dev|local|beta|test)$/i, ""); return SERVERS[base] || cap(base.replace(/[-_.]+/g, " ")); }
  function toolLabel(tool, srv) {
    const toks = tool.split(/[_.-]+/).filter(Boolean).map((t) => t.toLowerCase());
    const vi = toks.findIndex((t) => VERBS[t]);
    if (vi < 0) { const rest = toks.filter((t) => !["browser", "mcp", "tool"].includes(t)); return cap((rest.length ? rest : toks).join(" ")); }
    let obj = toks.filter((t, i) => i !== vi && !["browser", "mcp", "tool"].includes(t));
    const srvToks = new Set((srv || "").toLowerCase().split(/[_.-]+/));
    if (obj.length > 1 && obj.some((t) => !srvToks.has(t))) obj = obj.filter((t) => !srvToks.has(t) || NOUNS[t]);
    if (obj.length > 1 && NOUNS[obj[obj.length - 1]]) obj = [obj[obj.length - 1]];
    const what = obj.length === 1 && NOUNS[obj[0]] ? NOUNS[obj[0]] : obj.join(" ");
    return (VERBS[toks[vi]] + (what ? " " + what : "")).trim();
  }
  function parseTool(raw) { const m = TOOL_RE.exec(raw || ""); return m ? { name: m[0], server: m[1], tool: m[2] } : null; }
  // Rewrites a text that contains raw tool names; a text that is only a tool name becomes « Label (Serveur) ».
  function humanizeTools(text) {
    if (!text || !/mcp__/.test(text)) return text;
    const whole = parseTool(text);
    if (whole && whole.name === text.trim()) return toolLabel(whole.tool, whole.server) + " (" + serverLabel(whole.server) + ")";
    return text.replace(new RegExp(TOOL_RE.source, "g"), (m0, srv, tool) => "« " + toolLabel(tool, srv) + " »");
  }
  function permissionTitle(m) {
    const who = curAgentName().replace(/ Code$/, "");
    const t = m.tool && typeof m.tool === "object" ? m.tool : null;
    const raw = parseTool((t && t.name) || "") || parseTool(m.title || "");
    const human = typeof m.title === "string" && m.title.trim() && !/mcp__|\b[a-z0-9]+(?:_[a-z0-9]+){2,}\b/.test(m.title);
    if (human) return m.title.trim();
    if (t && isStr(t.label, 200) && t.label) return who + " veut utiliser l'outil « " + t.label + " »" + (isStr(t.serverLabel, 200) && t.serverLabel ? " (" + t.serverLabel + ")" : "");
    if (raw) return who + " veut utiliser l'outil « " + toolLabel(raw.tool, raw.server) + " » (" + serverLabel(raw.server) + ")";
    if (t && isStr(t.name, 300) && t.name) return who + " veut utiliser l'outil « " + toolLabel(t.name, t.server || "") + " »";
    return (m.title || "").replace(/\b[a-z0-9]+(?:_[a-z0-9]+){2,}\b/g, (w) => "« " + toolLabel(w, "") + " »").trim() || who + " demande votre accord";
  }
  function permissionDetails(m) {
    const t = m.tool && typeof m.tool === "object" ? m.tool : null;
    const raw = (t && isStr(t.name, 300) && t.name) || (parseTool(m.title || "") || {}).name || "";
    let input = isStr(m.input, 4000) ? m.input : "";
    if (input) { try { input = JSON.stringify(JSON.parse(input), null, 2); } catch (e) { /* shown as sent */ } }
    if (!raw && !input) return "";
    return (raw ? "Outil : " + raw : "") + (raw && input ? "\n" : "") + (input ? "Arguments :\n" + input : "");
  }

  // SEC-23 (audit 2026-11-23): a request never takes a keypress or a click meant for something else. The card is not focused
  // on « Autoriser » (the card itself, or nothing while the user was typing in the composer), and it takes no Enter, Space or
  // click to allow for PERM_ARM_MS after it appears (or replaces the previous one); a key held down (repeat) never allows.
  // « Toujours » is sent only with its switch on: no fallback to an allow_always option.
  const PERM_ARM_MS = 600;
  const permArmed = (card, e) => !(e && e.repeat) && performance.now() - (card.__shownAt || 0) >= PERM_ARM_MS;
  function permCard(p, typing, swap) {
    const allowOnce = p.options.find((o) => o.kind === "allow_once");
    const allowAlways = p.options.find((o) => o.kind === "allow_always");
    const reject = p.options.find((o) => o.kind === "reject_once") || p.options.find((o) => /^reject/.test(o.kind));
    let always = false;
    const instead = h("input", { class: "instead", type: "text", placeholder: "Dire à " + curAgentName().replace(/ Code$/, "") + " quoi faire à la place…",
                                 "aria-label": "Dire à l'agent quoi faire à la place", maxlength: "4000" });
    const sw = allowAlways ? h("button", { class: "always", type: "button", role: "switch", "aria-checked": "false",
                                           onclick: () => { always = !always; sw.setAttribute("aria-checked", String(always)); } },
                                h("span", { class: "sw", "aria-hidden": "true" }, h("i")), "Toujours autoriser") : h("span", { class: "always" });
    const respond = (opt, message) => {
      if (!opt || !S.perms[0] || S.perms[0].requestId !== p.requestId) return;   // one answer per request
      post("permission.respond", Object.assign({ requestId: p.requestId, optionId: opt.optionId }, message ? { message } : {}));
      permAnswered(p, opt);
      S.perms.shift();
      refreshWaiting();
      renderDock(true);
      if (!S.perms.length) cin.focus(); else dock.querySelector(".perm") && dock.querySelector(".perm").focus();   // SEC-23: the next card, never its « Autoriser »
    };
    const refuse = h("button", { class: "btn", type: "button", "aria-keyshortcuts": "Escape", onclick: () => respond(reject, instead.value.trim() || undefined) },
      "Refuser");   // Paper (boards 8 / 9 of the permission card, 24 Nov 2026): no key drawn on « Refuser » — Échap still refuses
    const allow = h("button", { class: "btn primary", type: "button",
                                onclick: (e) => { if (permArmed(card, e)) respond(always && allowAlways ? allowAlways : allowOnce); } },
      "Autoriser", h("span", { class: "kbd", "aria-hidden": "true" }, "↵"));
    instead.addEventListener("keydown", (e) => {
      if (e.key === "Enter" && !e.isComposing) { e.preventDefault(); if (instead.value.trim()) respond(reject, instead.value.trim()); else if (permArmed(card, e)) allow.click(); }
    });
    const card = h("div", { class: "perm" + (S.replay ? "" : swap ? " perm-swap" : " pop-in"), role: "alertdialog", "aria-modal": "false", "aria-labelledby": "perm-t", "aria-describedby": "perm-d", tabindex: "-1" },
      h("div", { class: "perm-hd" }, h("span", { class: "perm-t", id: "perm-t", text: p.title }),
        S.perms.length > 1 ? h("span", { class: "perm-of", text: "1 sur " + S.perms.length }) : null,
        p.diff ? h("span", { class: "num plus", text: "+" + p.diff.added }) : null, p.diff ? h("span", { class: "num minus", text: "−" + p.diff.removed }) : null),
      h("div", { id: "perm-d" }, p.diff ? diffView(p.diff) : null, p.command ? h("pre", { class: "cmd", text: p.command }) : null),
      p.details ? detailsBlock(p.details) : null,
      reject ? instead : null,
      h("div", { class: "perm-ft" }, sw, h("div", { class: "perm-acts" }, reject ? refuse : null, allow)));   // F10: no refuse option, no « Refuser »; QC chat 20: one group
    card.__shownAt = p.shownAt || (p.shownAt = performance.now()); card.__req = p.requestId;
    card.addEventListener("keydown", (e) => {
      if (e.key === "Escape") { e.preventDefault(); e.stopPropagation(); if (!e.repeat) refuse.click(); }   // O10: a held Échap refuses this card only
      else if ((e.key === "Enter" || e.key === " ") && e.repeat && e.target !== instead) e.preventDefault();   // SEC-23: a held key answers nothing
      else if (e.key === "Enter" && e.target !== instead && e.target.tagName !== "BUTTON") { e.preventDefault(); if (permArmed(card, e)) allow.click(); }
    });
    // Owner decision (24 Nov 2026) — the card tells the truth: « ↵ » on « Autoriser » and its `aria-keyshortcuts` are there
    // only while Entrée really allows, i.e. while the keyboard is in the card. After the user's own message the keyboard
    // stays out of it (SEC-23, unchanged): no symbol, nothing announced. They come back when the card takes the focus.
    // The class is `kbd-on`, never `keys`: `.keys` is the composer's shortcuts row (centred, its own padding) — the card
    // took that layout on the first click or Tab (owner's trial 0.3.952: title centred, the diff out of the card).
    const keys = (on) => { card.classList.toggle("kbd-on", on); if (on) allow.setAttribute("aria-keyshortcuts", "Enter"); else allow.removeAttribute("aria-keyshortcuts"); };
    keys(card.__enter = !typing && document.hasFocus());
    // One request, one click (« ↵ » once widened « Autoriser »; its place is now kept and it only fades) — while a button of the mouse is down the
    // card does not change (the press and its release must land on the same button); the symbol comes at the release.
    let pressing = null;
    card.addEventListener("pointerdown", () => {
      if (pressing) return;
      const ac = pressing = new AbortController();
      const up = () => { ac.abort(); pressing = null; if (card.isConnected) keys(card.contains(document.activeElement)); };
      for (const ev of ["pointerup", "pointercancel", "blur"]) window.addEventListener(ev, up, { capture: true, signal: ac.signal });
    }, true);
    card.addEventListener("focusin", () => { if (!pressing) keys(true); });
    card.addEventListener("focusout", (e) => { if (!pressing && !card.contains(e.relatedTarget)) keys(false); });
    requestAnimationFrame(() => { if (!typing && card.isConnected) card.focus(); });   // SEC-23: never on « Autoriser »
    return card;
  }
  // Refused: the step it was for never happened — the thread says nothing of it (no « A modifié », no « échec »).
  function permAnswered(p, opt) {
    const r = p.toolCallId && /^reject/.test(opt.kind) ? S.tools.get(p.toolCallId) : null;
    if (r) { r.x.refused = true; queueRender(r.seg); }
  }
  // The diff « en grand » of a request closes with its request (withdrawn, its turn over) — « Arrêter » is one click away
  // under it: never a diff left open over nothing to answer.
  function permViewGone() {
    if (S.bview && S.bview.kind === "perm" && !S.perms.some((p) => p.requestId === S.bview.p.requestId)) { closeView(true); updateView(); }
  }
  // Cards #6: the arguments appeared in one image while the chevron turned for 150 ms — one clock now: they open and close
  // with it (150 ms, its curve), their height and the gap above them with them, and fade. Turned around halfway: it goes
  // back from where it is. Reduced motion: at once.
  function detailsBlock(text) {
    const pre = h("pre", { class: "detail", id: "perm-details", hidden: true, text });
    const b = h("button", { class: "more perm-more", type: "button", "aria-expanded": "false", "aria-controls": "perm-details" }, icon("chevron", "dcv"), "Détails");
    let anim = null;
    const settle = () => { const a = anim; anim = null; if (!a) return; if (a.closing) pre.hidden = true; pre.style.overflow = ""; a.cancel(); };
    b.addEventListener("click", () => {
      const opening = pre.hidden || !!(anim && anim.closing);
      b.setAttribute("aria-expanded", String(opening));
      if (anim) { anim.closing = !opening; anim.reverse(); return; }
      if (S.replay || isReduced() || !pre.animate) { pre.hidden = !opening; return; }
      pre.hidden = false;
      const c = getComputedStyle(pre), hgt = pre.getBoundingClientRect().height;
      pre.style.overflow = "hidden";
      anim = pre.animate([{ height: "0px", paddingTop: "0px", paddingBottom: "0px", marginTop: "-6px", opacity: 0 },
                          { height: hgt + "px", paddingTop: c.paddingTop, paddingBottom: c.paddingBottom, marginTop: "0px", opacity: 1 }],
                         { duration: 150, easing: CB_EASE, fill: "both" });
      anim.closing = !opening;
      if (!opening) anim.reverse();
      anim.onfinish = settle;
    });
    return h("div", { class: "perm-details" }, b, pre);
  }
  function diffView(d) {
    const box = h("div", { class: "diff", role: "region", "aria-label": "Aperçu du changement dans " + d.path, tabindex: "0" });
    const lines = (d.lines || []).slice(0, 400);
    for (const l of lines) {
      const cls = l.op === "+" ? "add" : l.op === "-" ? "del" : l.op === "@" ? "hunk" : "";
      box.appendChild(h("div", { class: "l " + cls, text: (l.op === "@" ? "" : (l.op === " " ? " " : l.op === "-" ? "-" : "+") + "  ") + l.text }));
    }
    if (d.truncated) box.appendChild(h("div", { class: "more-l", text: "… aperçu tronqué" }));
    return box;
  }

  // ---------------------------------------------------------------- comment-mode bubble (B 1.8, design/chat-panel.md §19)
  // Same thread, same messages, another drawing: a 305 px bubble next to the element, no header, no conversation list.
  // Its height follows its content — every change is published (`bubble.size`) and the host resizes the window.
  // Nothing is ever drawn outside the bubble: menus and hover bubbles open inside it.
  let lastSize = "";
  const curW = () => (S.bview && S.bsize ? S.bsize.w : S.lay.maxW);
  function bubbleNatural() {
    // cv5 R40: the diff « en grand » keeps the bubble's size of before (or the one chosen with the handle)
    if (S.bview && S.bsize) return S.bsize.h;
    if (S.bview && S.viewBase && !(S.bview.kind === "perm" && !S.bview.p.diff)) return S.viewBase.h;
    if (S.bview) {                                           // the diff « en grand » takes all the room there is;
      const box = !(S.bview.kind === "perm" && !S.bview.p.diff) ? null : bviewEl.querySelector(".bview-body");
      if (!box) return S.lay.maxH;
      let inner = 12;                                        // a command or a tool's arguments: their own height, never
      for (const c of box.children) inner += c.offsetHeight; // smaller than the bubble of a turn in progress (224)
      // 24 of padding + the card's border and padding (22) + its title row and gap (28) + the content + 10 + the answer (the dock) + the row under the card
      return Math.max(224, 84 + inner + dock.offsetHeight + (composer.parentNode === app ? 12 + composer.offsetHeight : 0));
    }
    let hgt = 24, n = 0;                                     // 12 px of padding above and under
    const part = (x) => { if (x > 0) { hgt += x; n++; } };
    if (!body.hidden) part(log.offsetHeight + tasEl.offsetHeight);   // measured on the content: independent of the window's size (« Ton agent »: the block)
    if (!ruleEl.hidden) part(ruleEl.offsetHeight);   // 1 px — nothing when the thread gave way to a request's card (perm-tight2)
    part(dock.offsetHeight);
    return hgt + Math.max(0, n - 1) * 12;
  }
  // B 1.9 (R3): what floats outside the surface (a menu, a hover bubble). Each placer draws its node for the room it may
  // use (`lim`, px around the surface) and returns its box (+ the room its shadow wants). The union, beyond the surface,
  // is the overflow the page asks for; a side the host granted less than asked becomes a limit, and the floats are placed
  // again (above, then under, then inside the surface). The limits only shrink while something floats: it ends.
  // The one bound (px CSS) on the transparent margin around the surface — the host's inset and the overflow asked — so a
  // bubble whose bottom stays fixed can grow by up to this much at once without its surface moving (H1: PageInsetCapCss)
  const SIDES = ["top", "right", "bottom", "left"], CAP = 1000, OV_MAX = 400;
  const SHADOW = { none: { top: 0, right: 0, bottom: 0, left: 0 },
                   menu: { top: 32, right: 48, bottom: 64, left: 48 },    // 0 16px 48px #00000080 (Paper 14RK-0)
                   tip: { top: 16, right: 24, bottom: 32, left: 24 } };   // 0 8px 24px #00000080 (send button bubble)
  const floats = new Map();
  let lim = { top: CAP, right: CAP, bottom: CAP, left: CAP };
  // Region handshake: each `bubble.size` carries a number (`seq`); a host that says so (`hello.regionAck`) answers
  // `bubble.region {seq}` once the region that size asks for is set on its window. `coverSeq`: the size that holds what
  // floats now (the last one sent, or the next when it waits for the opening's acknowledgement). whenRegion(fn) runs fn
  // once that region is set — at once with a host that does not answer, in the panel, or when it is already set; after
  // REGION_WAIT_MS at the latest (a lost answer must never keep a menu unseen).
  let regionSeq = 0, regionDone = 0, coverSeq = 0;
  const regionWaits = [], REGION_WAIT_MS = 1000;
  function whenRegion(fn) {
    const seq = coverSeq;
    if (!BUB() || !S.regionAck || seq <= regionDone) { fn(); return null; }
    const w = { seq, fn, timer: 0 };
    w.timer = setTimeout(() => { warn("menu region: no answer from the host after " + REGION_WAIT_MS + " ms, shown anyway"); regionRun(w); }, REGION_WAIT_MS);
    regionWaits.push(w);
    return w;
  }
  function regionRun(w) { const i = regionWaits.indexOf(w); if (i < 0) return; regionWaits.splice(i, 1); clearTimeout(w.timer); w.fn(); }
  function regionCancel(w) { const i = w ? regionWaits.indexOf(w) : -1; if (i < 0) return; regionWaits.splice(i, 1); clearTimeout(w.timer); }
  function regionSet(seq) {
    if (!(seq > regionDone) || seq > regionSeq) return;   // an answer to a size this page never sent is ignored
    regionDone = seq;
    for (const w of regionWaits.slice()) if (w.seq <= regionDone) regionRun(w);
  }
  function floatSet(el, placer) { floats.set(el, placer); publishSize(); }
  function floatDrop(el) {
    if (!floats.delete(el)) return;
    if (!floats.size) lim = { top: CAP, right: CAP, bottom: CAP, left: CAP };
    publishSize();
  }
  function floatNeed(H) {
    const need = { top: 0, right: 0, bottom: 0, left: 0 }, W = S.lay.maxW;
    // cv3 (R19): the host's window keeps a fixed transparent margin around the surface (`layout.inset`); a float stays inside it
    const room = {};
    // E4 (b): and inside the page area the host measured (`layout.room`, px from each side of the surface to the page area's
    // edge) — a menu turns before the host has to refuse it
    // #128: and never more than the host shows of an overflow (`bubble.size` overflow* are bounded to OV_MAX, chat-bubble.h
    // MaxOverflowCss): a menu placed further out was cut at 400 px from the surface
    for (const k of SIDES) room[k] = Math.min(lim[k], OV_MAX, S.insetKnown ? S.inset[k] : CAP, S.lay.room && Number.isFinite(S.lay.room[k]) ? S.lay.room[k] : CAP);
    for (const [el, placer] of Array.from(floats)) {
      if (!el.isConnected || el.hidden) { floats.delete(el); continue; }
      const r = placer(room, H), p = r.pad || SHADOW.none;
      need.top = Math.max(need.top, p.top - r.y); need.left = Math.max(need.left, p.left - r.x);
      need.right = Math.max(need.right, r.x + r.w + p.right - W); need.bottom = Math.max(need.bottom, r.y + r.h + p.bottom - H);
    }
    for (const k of SIDES) need[k] = Math.max(0, Math.min(room[k], CAP, Math.ceil(need[k])));
    return need;
  }
  // `layout.inset`: where the host really put the surface in its window. Drawn at once; a side short of what was asked
  // becomes a limit and the floats move.
  function applyInset(inset, placedH) {
    const v = {};
    for (const k of SIDES) v[k] = inset && Number.isFinite(inset[k]) ? Math.max(0, Math.min(CAP, Math.floor(inset[k]))) : 0;
    S.insetKnown = !!inset;
    S.inset = v;
    S.surfBottom = inset && Number.isFinite(placedH) && placedH > 0 ? v.top + Math.floor(placedH) : null;   // sauts #3: where the host has the surface's bottom
    const st = document.documentElement.style;
    for (const k of SIDES) st.setProperty("--i" + k[0], v[k] + "px");
    if (BUB() && S.pendH && bottomFixed() && S.surfBottom != null) keepBottom(S.pendH);   // the height drawn since, on the same bottom
    // R19: the height the page asked for and the host's inset land together — the surface never moves nor stretches
    // (since sauts #3 the height is drawn when it is asked; the host's inset is the truth for its edges)
    if (BUB() && S.pendH) drawBox(S.bview && S.bsize ? S.bsize.w : curW(), S.pendH);
    for (const k of SIDES) if (floats.size && S.ovAsk[k] > v[k] && lim[k] > v[k]) lim[k] = v[k];
    if (floats.size) publishSize();
  }
  // Q's journeys: the host shows the bubble at the size of the acknowledgement of its opening layout. Sent before the
  // thread (which H1 sends right after the layout, in the same go), it said the empty bubble's height and the bubble grew
  // by up to 500 px once shown. The acknowledgement now leaves with the thread drawn — at its `thread.reset`, else at the
  // next image — still the first `bubble.size` after the layout, with the height the bubble keeps.
  // Sauts #3 / #4 / cards #1 (Fix's audit of 15 Dec 2026, measured frame by frame): the content changed in the page's task,
  // the surface's height only at the host's answer (`layout {open: false}`), one round trip later — for one or more images
  // the new content was laid out in the old height (the thread squeezed and, glued to its end, jumped up then down; the
  // input's foot cut), or the old taller surface was drawn under a region already shrunk. The page now draws the height in
  // the same task it asks for it: the window is already as tall as the bubble may grow (R19), and the host's region follows
  // (a shrink: the region last, nothing seen; a growth: the region one message late — to check on the server). A bubble
  // whose bottom stays fixed (side « above ») keeps that bottom: the host's answer says the height it placed (`height`), so
  // the page knows where the bottom is (inset top + that height) and moves its top with the new height, as the host will
  // (its answer may correct the top by a device pixel of rounding). A host that does not say it: drawn at its answer.
  // Saut #17: the surface's edges land on the device pixels of the host's region — px(inset) + lround(size × k)
  // (chat-bubble.h Reframe, chat-comment.h OnBubbleSize), not round((inset + size) × k): one rounding for one edge.
  function drawBox(w, hh) {
    const st = document.documentElement.style, k = window.devicePixelRatio || 1;
    const px = (c) => Math.floor(c * k + 0.5);
    const edge = (start, size) => (px(start) + Math.round(size * k)) / k - start;
    st.setProperty("--bw", edge(S.inset ? S.inset.left : 0, w) + "px"); st.setProperty("--bh", edge(S.inset ? S.inset.top : 0, hh) + "px");
    // glued to the end in the same task: a scroll event of this new height (dispatched before the ResizeObservers of the
    // next image) must find the thread at its end, not take it for a scroll up
    if (S.atBottom && BUB()) pinAfterDock();
  }
  const bottomFixed = () => document.documentElement.classList.contains("bub-up") && !S.bsize;
  function keepBottom(hh) {   // side « above »: the top that keeps the surface's bottom where the host has it
    const it = S.surfBottom - hh;
    if (it < 0 || it > CAP) return false;
    if (it !== S.inset.top) { S.inset.top = it; document.documentElement.style.setProperty("--it", it + "px"); }
    return true;
  }
  function drawHeightNow(w, hh) {
    if (!BUB() || !S.insetKnown) return;
    if (bottomFixed() && !(S.surfBottom != null && keepBottom(hh))) return;   // drawn at the host's answer
    drawBox(w, hh);
  }
  let ackPending = false;
  function ackSoon() { ackPending = true; requestAnimationFrame(ackNow); }
  function ackNow() { if (!ackPending) return; ackPending = false; publishSize(true); }
  function publishSize(force) {
    if (!BUB() || S.fatal) return;
    if (ackPending && !force) { coverSeq = regionSeq + 1; return; }   // nothing before the acknowledgement (it carries the final size)
    // R47 / plan rule 8: « Refuser » and « Autoriser » are always whole. When the height offered is short, what is around the
    // card gives way, in this order: the row under it, the thread, then the « à la place » field (the host offers 120 px at least).
    {
      const cl = app.classList; cl.remove("perm-tight2", "perm-tight3"); dock.classList.remove("tight");
      const card = !S.bview && !S.bsize ? dock.querySelector(".bperm") : null;
      if (card) {
        const max = S.lay.maxH, thread = !body.hidden && log.firstChild ? 49 : 0;   // 12 + the hairline + 12, and one line of the thread (24)
        if (24 + dock.offsetHeight + thread > max) {
          dock.classList.add("tight");
          if (24 + card.offsetHeight + thread > max) { cl.add("perm-tight2"); if (24 + card.offsetHeight > max) cl.add("perm-tight3"); }
        }
      }
    }
    bQueueRoom();   // the waiting messages take what the height offered leaves: the input is always whole, inside the surface
    const hgt = Math.max(1, Math.min(S.bsize ? Infinity : S.lay.maxH, Math.ceil(bubbleNatural())));
    const need = floats.size ? floatNeed(hgt) : { top: 0, right: 0, bottom: 0, left: 0 };
    const key = curW() + "x" + hgt + ":" + SIDES.map((k) => need[k]).join(",") + (S.bsize ? ":r" : "");
    bFade();
    S.pendH = hgt;   // R19: drawn with the host's inset when it answers (layout open:false) — and now (sauts #3) at once
    if (!S.bsize) drawHeightNow(curW(), hgt);
    if (!force && key === lastSize) return;
    lastSize = key;
    S.ovAsk = need;
    const m = { width: curW(), height: hgt };
    if (S.bview && S.bsize) {   // R40: a size chosen with the handle — drawn at once (the host only answers when it grants less)
      m.resized = true;
      drawBox(m.width, hgt);
    }
    if (need.top) m.overflowTop = need.top;
    if (need.right) m.overflowRight = need.right;
    if (need.bottom) m.overflowBottom = need.bottom;
    if (need.left) m.overflowLeft = need.left;
    m.seq = coverSeq = ++regionSeq;   // region handshake (whenRegion)
    post("bubble.size", m);
  }
  // Paper 1ANU-0: once the bubble has reached its maximum, the thread scrolls and its top fades.
  function bFade() { app.classList.toggle("faded", BUB() && !body.hidden && scroller.scrollTop > 0.5 && bubbleNatural() > S.lay.maxH); }
  // cv4 R35: the input's words, chips and images belong to one conversation (the panel's, or one element's bubble); a
  // `thread.reset` puts them aside and brings back the ones of the conversation shown. A bubble never shows a chip (R7).
  const drafts = new Map();
  let draftKey = "";
  // F6 (review): while a bubble's conversation is empty (nothing sent), its draft belongs to the element (layout.elementKey,
  // else its label) — a click elsewhere then on the element again finds the words back; once sent, to the conversation.
  const draftKeyFor = (conv, empty) => BUB() ? (empty ? "b:el:" + (S.lay.elementKey || S.lay.element || "") : "b:" + (conv && conv !== "new" ? conv : "new:" + (S.lay.elementKey || S.lay.element || "")))
                                             : "p:" + (conv && conv !== "new" ? conv : "new");
  function stashDraft() {
    if (!draftKey) { clear(cin); S.cEls.clear(); S.cAtt.clear(); return; }
    const frag = document.createDocumentFragment();
    while (cin.firstChild) frag.appendChild(cin.firstChild);
    drafts.delete(draftKey);
    if (frag.textContent.trim() || frag.querySelector && frag.querySelector(".chip") || S.cAtt.size) drafts.set(draftKey, { frag, els: new Map(S.cEls), att: new Map(S.cAtt) });
    while (drafts.size > 40) drafts.delete(drafts.keys().next().value);   // F5 (review): the oldest drafts go (nothing grows without end)
    S.cEls.clear(); S.cAtt.clear();
  }
  function restoreDraft(key) {
    draftKey = key;
    const d = drafts.get(key);
    drafts.delete(key);
    clear(cin);
    if (d) { cin.appendChild(d.frag); for (const [k, v] of d.els) S.cEls.set(k, v); for (const [k, v] of d.att) S.cAtt.set(k, v); }
    if (BUB()) for (const c of Array.from(cin.querySelectorAll(".chip"))) { S.cEls.delete(c.dataset.id); c.remove(); }
    renderThumbs(); updateSend();
  }
  let resetGen = 0;
  // Q's journeys (first openings 150 to 211 ms): each exchange costs ~3.5 ms to draw. Before the first image only the last
  // exchanges that fill the bubble are drawn (their height estimated from their text, never under it: 1.5 × the bubble's
  // height, at least one exchange); the bubble has its full height at once, nothing jumps when the older ones come above.
  function firstCut(items) {
    const users = []; items.forEach((it, i) => { if (it && it.type === "message.user") users.push(i); });
    if (users.length < 2) return 0;
    const want = (BUB() ? S.lay.maxH : 900) * 1.5;
    let hgt = 0;
    for (let u = users.length - 1, end = items.length; u >= 1; end = users[u], u--) {
      for (let i = users[u]; i < end; i++) {
        const it = items[i]; if (!it) continue;
        const tx = typeof it.text === "string" ? it.text.length : 0;
        hgt += it.type === "message.user" || it.type === "message.agentChunk" ? 24 + Math.ceil(tx / 60) * 18 : it.type === "toolCall" ? 24 : 0;
      }
      if (hgt >= want) return users[u];
    }
    return 0;
  }
  function prependOlder(items) {
    const anchor = log.firstChild;
    const keep = { lastUser: S.lastUser, lastTurn: S.lastTurn, lastAt: S.lastAt, berr: S.berr, planPending: S.planPending, switched: S.switched };
    S.lastUser = null; S.lastTurn = null; S.lastAt = 0;
    S.prependAt = anchor; S.replay = true;
    try { for (const it of items) if (it && typeof it.type === "string" && it.type !== "thread.reset" && it.type !== "thread.append") receive(Object.assign({ v: V }, it)); }
    finally { S.replay = false; S.prependAt = null; }
    flushRender();
    Object.assign(S, keep);
    for (const t of S.turns.values()) if (t.running && t.id !== S.lastTurn) { S.replay = true; try { onTurnEnd({ turnId: t.id, stopReason: "cancelled", interrupted: true }); } finally { S.replay = false; } }
    updateView(); renderDock(true);
    if (S.atBottom) scroller.scrollTop = scroller.scrollHeight;
    publishSize();
  }
  // Q's journeys: the faces load when first used (font-display: block = text hidden meanwhile); ask for all of them now,
  // so no opening waits for a face (a code block's mono, a title's medium)
  try { for (const f of ["400 13px 'Inter Display'", "500 13px 'Inter Display'", "600 13px 'Inter Display'", "400 12px 'JetBrains Mono'"]) document.fonts.load(f).catch(() => {}); } catch (e) { /* no FontFaceSet */ }
  function resetThread() {
    resetGen++; dockShown = "";   // another conversation: its dock is drawn, not handed over
    closeChanges();
    S.usage = null; S.usageWarned = false; renderGauge();
    S.queueOpen = false;
    clear(log); S.users.clear(); S.turns.clear(); S.tools.clear(); S.perms = []; S.lastUser = null; S.lastTurn = null; S.lastAt = 0; S.planPending = null; S.editing = null;
    S.atBottom = true; S.newCount = 0; S.newMsg = false; newSteps.hidden = true;
    S.berr = null; closeView(true); bTipHide();
    for (const k of Array.from(S.strips.keys())) if (S.strips.get(k).errorId) S.strips.delete(k);   // QC chat 1: another conversation
    tick();
  }
  function applyLayout(changed) {
    const b = BUB(), root = document.documentElement;
    root.classList.toggle("bub", b);
    root.classList.toggle("bub-up", b && S.lay.side === "above");
    if (b) {
      app.setAttribute("role", "dialog"); app.setAttribute("aria-modal", "false"); app.setAttribute("tabindex", "-1");
      app.setAttribute("aria-label", S.lay.element ? "Commentaire sur " + S.lay.element : "Commentaire");
      root.style.setProperty("--bw", S.lay.maxW + "px");
      menuLayer.appendChild(sendTip); sendTip.classList.add("ftip");   // its bubble may leave the surface (R3)
      // R18: the slide comes from the element's side (the bubble is right of it: it comes from the left, and so on)
      // Saut #8: `var()` in the keyframes follows the live value — a new side while the entrance plays (the host placed
      // the bubble again with its real height) turned the slide mid-way. The side is kept while it plays, taken after.
      S.bSide = S.lay.side;
      if (!app.classList.contains("b-in") || app.classList.contains("b-wait")) bSideApply();
    } else {
      for (const a of ["role", "aria-modal", "aria-label", "tabindex"]) app.removeAttribute(a);
      // GRAVE (Q 0.3.546): a real closing (bubble.hidden: inert, aria-hidden, b-gone) before « Chat à droite » left the panel dead
      bGoneNow(false); clearTimeout(bWaitTimer); bWaitTimer = 0; S.bShown = false;
      app.classList.remove("b-in", "b-wait", "b-out", "b-gone", "faded", "view", "running", "has-thread");
      app.inert = false; app.removeAttribute("aria-hidden");
      body.hidden = false; ruleEl.hidden = true; lastSize = "";
      if (sendTip.parentNode !== sendWrap) { sendWrap.appendChild(sendTip); sendTip.classList.remove("ftip", "on"); }
    }
    if (!changed) return;
    closeMenu(); if (S.historyOpen) toggleHistory(false);
    resetThread();                                           // a `thread.reset` follows: the thread is drawn again in the new layout
    renderHeader(); renderComposerBar(); updateView(); renderDock(true);
  }
  // Opening: from the element's side (transform-origin), 180 ms. Closing (Échap): the host is told at once — it hides the
  // bubble, the agent keeps working — and the surface goes in 120 ms; it stays invisible until the next `layout` / `focus`.
  function bSideApply() {
    const side = S.bSide || "right";
    app.style.setProperty("--b-origin", ({ left: "right top", above: "left bottom", inside: "right top" })[side] || "left top");
    const from = ({ right: [-12, 0], left: [12, 0], below: [0, -12], above: [0, 12], inside: [-12, 0] })[side] || [-12, 0];
    app.style.setProperty("--b-dx", from[0] + "px"); app.style.setProperty("--b-dy", from[1] + "px");
  }
  // Saut #2: the entrance's clock started when the page got the opening layout; the host shows the surface later (at the
  // page's acknowledgement, at its first measure of the element, or at its safety delay) — the bubble appeared already
  // half faded in, part-way through its slide, or with its 250 ms over. A host that says when it shows it (`hello.bubbleShown`,
  // then `bubble.shown`) gets an entrance held at its first image (`b-wait`) until then. A click on the element of the
  // bubble on screen (the host's « again ») keeps it as it is: no entrance replayed over it.
  let bWaitTimer = 0;
  function bShownNow() {
    clearTimeout(bWaitTimer); bWaitTimer = 0;
    S.bShown = true;
    if (app.classList.contains("b-wait")) { app.classList.remove("b-wait"); if (!app.classList.contains("b-in")) bSideApply(); }
  }
  // The bubble changes side (the host found no room on its side): Designer — it fades out in place (60 ms), then appears on
  // the other side with a 100 ms fade and a 4 px slide that starts from its element and moves away from it; at once with
  // « Réduire les animations » (the host then moves it in one step and sends nothing). The window cannot fade
  // (WS_EX_NOREDIRECTIONBITMAP): the page does. « out »: from the opacity on screen to 0, then the page tells the host
  // (`bubble.sideOut`) once that image is drawn — only then does the host move the window (never the old content at the new
  // place, never a slide across the element). « in »: the host has placed it (its layout came first); from the opacity on
  // screen to 1 and, when it moved, from 4 px toward its element to its place. Turned around halfway: from what is on screen.
  let swapTimer = 0, swapDone = 0;
  const SWAP_FROM = { above: [0, 4], below: [0, -4], left: [4, 0], right: [-4, 0], inside: [0, 0] };
  function bSwap(phase, side, moved) {
    clearTimeout(swapTimer); clearTimeout(swapDone); swapTimer = swapDone = 0;
    const st = app.style;
    if (app.classList.contains("b-in")) {   // an entrance still playing: taken over from where it is
      const c = getComputedStyle(app); st.opacity = c.opacity; st.transform = c.transform === "none" ? "" : c.transform;
      app.classList.remove("b-in", "b-wait");
    }
    if (isReduced()) {   // the host moves it in one step; nothing fades, nothing slides
      st.transition = "none"; st.opacity = phase === "out" ? "0" : ""; st.transform = "";
      if (phase === "out") requestAnimationFrame(() => post("bubble.sideOut"));
      return;
    }
    if (phase === "out") {
      st.transition = "opacity 60ms linear"; st.opacity = "0";
      swapTimer = setTimeout(() => requestAnimationFrame(() => requestAnimationFrame(() => post("bubble.sideOut"))), 60);
      return;
    }
    const from = moved ? SWAP_FROM[side] || [0, 0] : null;
    if (from) { st.transition = "none"; st.transform = "translate(" + from[0] + "px," + from[1] + "px)"; void app.offsetWidth; }
    st.transition = "opacity 100ms var(--ease-out), transform 100ms var(--ease-out)"; st.opacity = "1"; st.transform = "translate(0px,0px)";
    swapDone = setTimeout(() => { st.transition = ""; st.opacity = ""; st.transform = ""; }, 140);
  }
  function bOpen() {
    bGoneNow(false);
    clearTimeout(swapTimer); clearTimeout(swapDone); swapTimer = swapDone = 0; app.style.transition = ""; app.style.opacity = ""; app.style.transform = "";
    const again = S.bShown && !app.classList.contains("b-out") && S.bShownKey === S.lay.elementKey + "\u0001" + S.lay.element;
    app.classList.remove("b-out", "b-gone"); app.inert = false; app.removeAttribute("aria-hidden");
    if (!S.replay && !again) {
      app.classList.remove("b-in", "b-wait"); bSideApply();
      void app.offsetWidth; app.classList.add("b-in");
      if (S.hostShown) {
        app.classList.add("b-wait"); S.bShown = false; clearTimeout(bWaitTimer);
        bWaitTimer = setTimeout(bShownNow, 2600);   // the host's own longest wait is 2 s and its 300 ms after: never held longer
      }
    }
    S.bShownKey = S.lay.elementKey + "\u0001" + S.lay.element;
    requestAnimationFrame(() => { if (BUB() && !S.perms.length && !S.bview && !S.st.running) cin.focus(); });
  }
  app.addEventListener("animationend", (e) => { if (e.target === app && e.animationName !== "fade-out") { app.classList.remove("b-in"); if (S.bSide && BUB()) bSideApply(); } });
  // The surface never scrolls: a focus landing on something the window does not show yet (it is being resized) must not shift it.
  app.addEventListener("scroll", () => { if (BUB() && (app.scrollTop || app.scrollLeft)) { app.scrollTop = 0; app.scrollLeft = 0; } });
  document.addEventListener("scroll", () => { if (BUB() && (window.scrollX || window.scrollY)) window.scrollTo(0, 0); });
  function bClose() { chipHover(null, false); post("close"); app.classList.remove("b-in", "b-wait"); app.classList.add("b-out"); app.inert = true; app.setAttribute("aria-hidden", "true"); }
  // Saut #1: a real closing (`bubble.hidden`) made the surface invisible in the same task — its 120 ms exit never showed.
  // The exit now plays (inert and hidden from screen readers at once), and the surface is emptied when it is over — or
  // at once when an opening comes first. The host keeps its region for those 120 ms (chat-comment.h CloseBubble).
  let bGoneTimer = 0;
  function bGoneNow(gone) {
    if (!bGoneTimer) return;
    clearTimeout(bGoneTimer); bGoneTimer = 0;
    releaseInput(); stashDraft(); draftKey = ""; resetThread(); clear(cin); closeView(true);
    if (gone && BUB()) app.classList.add("b-out", "b-gone");
  }

  function dockKeyB() {
    const p = S.perms[0], s = activeStrip(), running = !!S.st.running, none = !log.firstChild, err = !running && !p ? S.berr : null;
    return JSON.stringify(["b", p && p.requestId, S.perms.length, dockStrip(s), S.queue, S.queueOpen, S.st.disabledReason, running, err && err.id, !!S.bview, none, S.outbox && S.outbox.shown && S.outbox.text]);
  }
  function renderDockB(force) {
    const p = S.perms[0], s = activeStrip(), running = !!S.st.running, none = !log.firstChild;
    const err = !running && !p ? S.berr : null;
    const off = !!(S.st.disabledReason || hasDangerStrip());
    const key = dockKeyB();
    if (!force && key === lastDockKey) { composer.classList.toggle("disabled", off); updateSend(); stripProgress(s); return; }
    lastDockKey = key;
    const a = document.activeElement;
    const mine = composer.contains(a) || a === app || a === document.body || !a;
    // Paper 1AQU-0 (26K6-0) and 19RN-0 (26JW-0), 24 Nov 2026: the mode and « Arrêter » stay under the card for as long as
    // the request waits — the agent can be stopped while it waits for an answer.
    // Under the open diff (19RN-0) one card holds the diff and the answer: the row is then the bubble's own last line.
    const permFoot = () => {
      const home = S.bview ? app : dock;
      app.classList.toggle("running", running); app.classList.toggle("view-perm", !!S.bview);
      if (!running) { if (composer.parentNode === dock || composer.parentNode === app) composer.remove(); return; }
      if (composer.parentNode !== home) { if (home === app) app.insertBefore(composer, gripEl); else dock.appendChild(composer); }
      composer.classList.toggle("disabled", off); updateSend();
    };
    if (p && permKept(p)) { dockShown = (S.bview ? "v" : "") + "p:" + p.requestId; permFoot(); ruleEl.hidden = none || !!S.bview; return; }
    const ho = dockHandOver((S.bview ? "v" : "") + (p ? "p:" + p.requestId : err ? "e:" + err.id : "c"));
    clear(dock);
    dock.className = "dock" + (p ? " has-perm" : "");
    app.classList.toggle("running", running); app.classList.remove("view-perm");
    if (composer.parentNode === app) composer.remove();   // back from the open diff of a request: the input goes home (the dock) below
    if (p) { dock.appendChild(bPerm(p, composer.contains(a), ho === "swap")); permFoot(); ruleEl.hidden = none || !!S.bview; return; }
    if (err) {
      // H1 (monkey seed 1 #29): the input used to leave the page here — whatever was typed next went nowhere until
      // « Annuler ». It stays in the page, out of sight (Paper 1AAE-0 draws the two buttons alone), and keeps the keyboard:
      // the first character written brings it back (errGhostEnd). After an error the user can always write and send.
      dock.classList.add("err-ghost"); dock.append(composer, bErrFoot(err)); ruleEl.hidden = true;
      if (ho) dockIn(dock.lastChild);
      composer.classList.toggle("disabled", off);
      cin.setAttribute("contenteditable", S.st.disabledReason ? "false" : "true");
      cin.setAttribute("aria-disabled", S.st.disabledReason ? "true" : "false");
      if (mine && document.hasFocus()) dockFocusSoon();
      updateSend(); return;
    }
    const waiting = bQueue(); if (waiting) dock.appendChild(waiting);
    if (s) dock.appendChild(stripNode(s));
    dock.append(composer, sendHint);
    if (ho) dockIn(composer);
    if (waiting) bQueueFit(waiting);
    composer.classList.toggle("disabled", off);
    cin.setAttribute("contenteditable", S.st.disabledReason ? "false" : "true");
    cin.setAttribute("aria-disabled", S.st.disabledReason ? "true" : "false");
    ruleEl.hidden = running || (none && !S.bview);
    // no input during a turn: the focus waits on the bubble itself (never on « Arrêter »: Entrée must not stop the agent)
    if (mine && document.hasFocus()) dockFocusSoon();
    updateSend();
  }
  // Q's journeys: focus() lays the page out; called by each dock drawing of an opening (thread, turn ends, state) it laid the
  // whole thread out several times before the first image. One focus, at the image, with what is true then.
  let dockFocusPending = false;
  function dockFocusSoon() {
    if (dockFocusPending) return;
    dockFocusPending = true;
    requestAnimationFrame(() => {
      dockFocusPending = false;
      const a = document.activeElement;
      if (!BUB() || !document.hasFocus() || S.perms.length || !(composer.contains(a) || a === app || a === document.body || !a)) return;
      if (S.st.running) { if (a !== app) app.focus({ preventScroll: true }); } else if (!S.bview && composer.isConnected && a !== cin) cin.focus();
    });
  }
  function permRespond(p, opt, message) {
    if (!opt || !S.perms[0] || S.perms[0].requestId !== p.requestId) return;   // one answer per request
    post("permission.respond", Object.assign({ requestId: p.requestId, optionId: opt.optionId }, message ? { message } : {}));
    permAnswered(p, opt);
    S.perms.shift();
    closeView(true);
    refreshWaiting(); updateView(); renderDock(true);
    if (S.perms.length) { const b = dock.querySelector(".bperm"); if (b) b.focus(); }   // SEC-23: the next card, never its « Autoriser »
    else if (S.st.running) app.focus({ preventScroll: true }); else cin.focus();
  }
  // Paper 1ANU-0: the request sits in the bubble, in place of the input.
  function bPerm(p, typing, swap) {
    const allowOnce = p.options.find((o) => o.kind === "allow_once");
    const allowAlways = p.options.find((o) => o.kind === "allow_always");
    const reject = p.options.find((o) => o.kind === "reject_once") || p.options.find((o) => /^reject/.test(o.kind));
    const detail = !!(p.diff || p.command || p.details);
    const kids = [h("span", { class: "t", id: "perm-t", text: p.title }),
      S.perms.length > 1 ? h("span", { class: "perm-of", text: "1 sur " + S.perms.length }) : null,
      p.diff ? h("span", { class: "num plus", text: "+" + p.diff.added }) : null, p.diff ? h("span", { class: "num minus", text: "−" + p.diff.removed }) : null,
      detail ? icon("chevron", "cv") : null];
    const file = detail ? h("button", { class: "bperm-file", type: "button", "aria-haspopup": "dialog", onclick: () => openView({ kind: "perm", p }) }, kids) : h("div", { class: "bperm-file" }, kids);
    const instead = h("input", { class: "instead", type: "text", placeholder: "Dire à " + curAgentName().replace(/ Code$/, "") + " quoi faire à la place…",
                                 "aria-label": "Dire à l'agent quoi faire à la place", maxlength: "4000" });
    const sw = allowAlways ? h("button", { class: "always", type: "button", role: "switch", "aria-checked": String(!!p.always), "aria-label": "Auto : toujours autoriser ce type de demande",
                                           onclick: () => { p.always = !p.always; sw.setAttribute("aria-checked", String(p.always)); } },
                                h("span", { class: "sw", "aria-hidden": "true" }, h("i")), h("span", { text: "Auto." })) : h("span", { class: "always" });
    const refuse = h("button", { class: "btn", type: "button", onclick: () => permRespond(p, reject, instead.value.trim() || undefined) }, "Refuser");
    const allow = h("button", { class: "btn primary", type: "button", "aria-keyshortcuts": "Enter", onclick: (e) => { if (permArmed(card, e)) permRespond(p, p.always && allowAlways ? allowAlways : allowOnce); } }, "Autoriser");
    instead.addEventListener("keydown", (e) => {
      if (e.key === "Enter" && !e.isComposing) { e.preventDefault(); if (instead.value.trim()) permRespond(p, reject, instead.value.trim()); else if (permArmed(card, e)) allow.click(); }
    });
    const card = h("div", { class: "bperm" + (S.replay || p.shown ? "" : swap ? " perm-swap" : " pop-in"), role: "alertdialog", "aria-modal": "false", "aria-labelledby": "perm-t", tabindex: "-1" },
      h("div", { class: "bperm-rows" }, file, reject ? h("label", { class: "bperm-in" }, icon("pencilFill", "ic"), instead) : null),
      h("div", { class: "bperm-ft" }, sw, h("div", { class: "perm-acts" }, reject ? refuse : null, allow)));   // F10; QC chat 20: one group
    card.__shownAt = p.shownAt || (p.shownAt = performance.now()); card.__req = p.requestId;   // SEC-23: armed from its first appearance (a redraw of the same request does not re-arm)
    card.addEventListener("keydown", (e) => {
      if ((e.key === "Enter" || e.key === " ") && e.repeat && e.target !== instead) e.preventDefault();   // SEC-23: a held key answers nothing
      else if (e.key === "Enter" && e.target !== instead && e.target.tagName !== "BUTTON") { e.preventDefault(); if (permArmed(card, e)) allow.click(); } });
    if (!p.shown) requestAnimationFrame(() => { if (!typing && card.isConnected) card.focus(); });   // SEC-23: never on « Autoriser »
    p.shown = true;
    return card;
  }
  // H1 (monkey #29): the input is in the page behind « Annuler / Réessayer », out of sight (renderDockB). The first thing
  // written brings it back — as « Annuler » does — with what was written and the caret at its end.
  const errGhost = () => BUB() && dock.classList.contains("err-ghost");
  function errGhostEnd() {
    S.berr = null; renderDock(true); placeholder(); cin.focus();
    const s = window.getSelection(); if (s) { s.selectAllChildren(cin); s.collapseToEnd(); }
  }
  // Paper 1AAE-0: after an error, the two ways out. « Annuler » is local (the input comes back); « Réessayer » asks the host.
  function bErrFoot(err) {
    const act = err.action && err.action.id !== "retry" ? err.action : null;
    const cancel = h("button", { class: "btn", type: "button", onclick: () => { S.berr = null; renderDock(true); placeholder(); cin.focus(); } }, "Annuler");
    const retry = h("button", { class: "btn danger", type: "button", onclick: () => {
      S.berr = null;
      if (act) post("error.action", { errorId: err.id, actionId: act.id }); else post("retry", err.turnId ? { turnId: err.turnId } : {});
      renderDock(true); placeholder(); } }, act ? act.label : "Réessayer");
    return h("div", { class: "b-errft", role: "group", "aria-label": "Après l'erreur" }, cancel, retry);
  }
  // Monkey 3 #63/#70: what the bubble sent stays seen (dimmed, like a waiting message) until the host takes it — its echo
  // (message.user) or its queue (§19.6, which then shows it with « Commencera après… » and « × »). Shown only after 150 ms:
  // an ordinary send is echoed sooner and never flickers. Ends with the echo, the queue that holds it, an error, another element.
  let outboxTimer = 0;
  function outboxSet(text) {
    clearTimeout(outboxTimer);
    S.outbox = { text, shown: false };
    outboxTimer = setTimeout(() => { releaseInput(); if (S.outbox) { S.outbox.shown = true; renderDock(); } }, 150);
  }
  function outboxEnd(text) {
    if (!S.outbox || (text != null && text.trim() !== S.outbox.text.trim())) return;
    clearTimeout(outboxTimer); const was = S.outbox.shown; S.outbox = null;
    releaseInput();
    if (was) renderDock();
  }
  // Saut #12: the words left the input at once (the bubble got shorter) and arrived in the thread a moment later (taller
  // again). The input keeps its height until they arrive — the echo, the queue that holds them, or the 150 ms after which
  // they show as sent — and gives it back in the same task as the thread grows: one change of height, not two.
  let inputHold = 0;
  function holdInput() {
    if (S.replay || !cin.isConnected) return;
    const hgt = cin.getBoundingClientRect().height;
    if (hgt > 0) { cin.style.minHeight = hgt + "px"; clearTimeout(inputHold); inputHold = setTimeout(releaseInput, 400); }
  }
  function releaseInput() { clearTimeout(inputHold); inputHold = 0; if (cin.style.minHeight) cin.style.minHeight = ""; }
  // One agent turn at a time: a request written in another element's bubble waits (B 1.8 `queue.items[].after`).
  function bQueued(q) {
    if (q.local) return h("div", { class: "bq", role: "group", "aria-label": "Message envoyé" }, h("div", { class: "bubble pending" }, h("span", { class: "bq-tx", text: q.text })));
    return h("div", { class: "bq", role: "group", "aria-label": "Message en attente" },
      h("div", { class: "bubble pending" }, h("span", { class: "bq-tx", text: q.text })),
      h("div", { class: "bq-cap" },
        // H1 c342b23: « held » = kept the time the element's image gets ready, then sent
        h("span", { class: "tx" }, q.after ? ["Commencera après le travail en cours sur ", h("span", { class: "el", text: q.after })] : q.id === "held" ? "Envoi dans un instant…" : "En file : commencera après le travail en cours"),
        h("button", { class: "icon-btn", type: "button", "aria-label": "Retirer ce message de la file", onclick: () => post("queue.remove", { id: q.id }) }, icon("close"))));
  }

  // Lot R (validated by the owner, 2026-11-24; fixes O5 — 4 waiting messages pushed the input out of the bubble): the
  // bubble shows the 2 most recent waiting messages, each cut at 2 lines under a fade (never « … »). With more than 2, a
  // compact line « +N en attente » above them opens the whole list (160 px high at most, its own scroll, a fade at its
  // top) and closes it again. The queue shrinks, never the input.
  function bQueue() {
    const all = S.queue.slice();
    if (S.outbox && S.outbox.shown) all.push({ text: S.outbox.text, local: true });
    const more = Math.max(0, all.length - 2);
    if (!more) S.queueOpen = false;
    if (!all.length) return null;
    const box = h("div", { class: "bqs" + (S.queueOpen ? " open" : "") });
    if (more) {
      const label = (n) => (S.queueMore && S.queueMore.includes("{n}") ? S.queueMore : "+{n} en attente").replace("{n}", String(n));
      const tx = h("span", { text: label(more) });
      box.__count = (hiddenList) => { const t = label(hiddenList ? all.length : more); if (tx.textContent !== t) tx.textContent = t; };   // bQueueRoom
      const moreBtn = h("button", { class: "bq-more", type: "button", "aria-expanded": String(!!S.queueOpen), "aria-controls": "bq-list",
        onclick: () => bQueueToggle(box, moreBtn) }, tx, icon("chevron", "cv"));
      box.appendChild(moreBtn);
    }
    const list = h("div", { class: "bq-list", id: "bq-list" });
    for (const q of (S.queueOpen ? all : all.slice(-2))) list.appendChild(bQueued(q));
    box.appendChild(list);
    return box;
  }
  // Saut #11: « +N en attente » rebuilt the whole dock — its chevron came back already turned (the 150 ms turn never
  // played) and the list came whole. It now opens and closes in place: the same chevron turns, the 2 messages shown stay
  // where they are, the older ones fade in above them.
  function bQueueToggle(box, btn) {
    const list = box.querySelector(".bq-list");
    if (!box.isConnected || !list) { S.queueOpen = !S.queueOpen; renderDock(true); return; }
    const all = S.queue.slice();
    if (S.outbox && S.outbox.shown) all.push({ text: S.outbox.text, local: true });
    S.queueOpen = !S.queueOpen;
    box.classList.toggle("open", S.queueOpen); btn.setAttribute("aria-expanded", String(S.queueOpen));
    if (S.queueOpen) {
      const older = all.slice(0, Math.max(0, all.length - list.children.length)).map(bQueued);
      if (!S.replay) for (const n of older) n.classList.add("bq-in");
      list.prepend(...older);
    } else while (list.children.length > 2) list.firstChild.remove();
    lastDockKey = dockKeyB();
    bQueueFit(box);
    publishSize();
    btn.focus();   // the focus stays on the line (a click by the keyboard or the mouse)
  }
  // Once in the page: which texts are cut (their fade), the open list at its end (the most recent), its top fade.
  function bQueueFit(box) {
    for (const t of box.querySelectorAll(".bq-tx")) t.classList.toggle("cut", t.scrollHeight > t.clientHeight + 1);
    const list = box.querySelector(".bq-list");
    if (!list) return;
    list.addEventListener("scroll", () => list.classList.toggle("scrolled", list.scrollTop > 0), { passive: true });
    if (box.classList.contains("open")) { list.scrollTop = list.scrollHeight; list.classList.toggle("scrolled", list.scrollTop > 0); }
    bQueueRoom();
  }
  // « The input always whole » when little height is offered (#110, and the clicks « through » the bubble #185 / #219 —
  // lot 1b's replay, 24 Nov 2026: a bubble squeezed between its element and the window's edge got 269 px; two waiting
  // messages and the input need 272, so the input and the buttons were drawn under the surface the host shows and makes
  // clickable, and a click aimed at them reached the site's page). The thread gives its height first (it scrolls); then
  // the list takes what is left, never more — cut at its top under the open list's fade, the most recent at its end, its
  // own scroll. With no room for a line of it, the list goes and « +N en attente » counts them all; with no room for
  // that line either, nothing of the queue is drawn. Run with each size published (the height offered changes).
  const BQ_MIN = 28;
  function bQueueRoom() {
    const box = BUB() && !S.bview ? dock.querySelector(".bqs") : null, list = box && box.querySelector(".bq-list");
    if (!list) return;
    if (box.hidden || list.hidden) { box.hidden = false; list.hidden = false; }   // measured in the page
    const want = box.classList.contains("open") ? Math.min(160, list.scrollHeight) : list.scrollHeight;
    const thread = () => (body.hidden ? 0 : log.offsetHeight);
    const room = S.bsize ? want : S.lay.maxH - (Math.ceil(bubbleNatural()) - list.offsetHeight - thread());
    const cap = room >= want ? 0 : room >= BQ_MIN ? room : -1;   // 0: its own height; -1: no list
    box.classList.toggle("tight", cap !== 0);
    list.hidden = cap < 0;
    if (box.__count) box.__count(cap < 0);
    const more = box.querySelector(".bq-more"); if (more) more.disabled = cap < 0;
    const css = cap > 0 ? cap + "px" : "";
    if (list.style.maxHeight !== css) { list.style.maxHeight = css; if (cap > 0) list.scrollTop = list.scrollHeight; }
    if (cap > 0) list.classList.toggle("scrolled", list.scrollTop > 0);
    else if (!box.classList.contains("open")) list.classList.remove("scrolled");
    if (cap < 0 && (!more || Math.ceil(bubbleNatural()) - thread() > S.lay.maxH)) box.hidden = true;
  }

  // The diff « en grand » (Paper 19ON-0 for a request, 19IO-0 for a finished turn): it takes the bubble, the thread waits.
  function openView(v) {
    closeMenu(); bTipHide();
    S.viewBase = { w: S.lay.maxW, h: S.pendH || Math.ceil(bubbleNatural()) }; S.bsize = null;   // R40: the size of before
    S.bview = v;
    app.classList.add("view"); gripEl.hidden = !BUB();
    if (v.kind === "changes") post("checkpoint.viewChanges", { turnId: v.t.id });
    renderView();
    updateView(); renderDock(true); publishSize();
    const x = bviewEl.querySelector(".bview-x"); if (x) x.focus();
    say("Affiché en grand. Échap pour revenir.");
  }
  function closeView(silent) {
    const v = S.bview;
    if (!v) return;
    S.bview = null; app.classList.remove("view"); gripEl.hidden = true; clear(bviewEl); bviewEl.hidden = true;
    const wasResized = !!S.bsize; S.bsize = null; S.viewBase = null;   // R40: closing gives the size of before back
    if (wasResized) { document.documentElement.style.setProperty("--bw", S.lay.maxW + "px"); lastSize = ""; }
    if (silent) return;
    updateView(); renderDock(true); publishSize();
    const back = v.kind === "perm" ? dock.querySelector(".bperm-file") : v.t.barEl && v.t.barEl.querySelector(".bt-bar-main");
    if (back && back.isConnected) back.focus(); else if (!S.st.running) cin.focus();
    S.atBottom = true; requestAnimationFrame(() => { scroller.scrollTop = scroller.scrollHeight; });
  }
  function diffLines(box, d) {
    for (const l of d.lines) {
      const cls = l.op === "+" ? "add" : l.op === "-" ? "del" : l.op === "@" ? "hunk" : "";
      box.appendChild(h("div", { class: "l " + cls }, l.op === "+" ? h("span", { class: "sr-only", text: "ajouté : " }) : l.op === "-" ? h("span", { class: "sr-only", text: "retiré : " }) : null,
        (l.op === "@" ? "" : (l.op === " " ? " " : l.op) + "  ") + l.text));
    }
    if (d.truncated) box.appendChild(h("div", { class: "l hunk", text: "… aperçu tronqué" }));
  }
  const turnDiff = (t, c) => (t.fullDiffs && t.fullDiffs.get(c.path)) || validDiff(c.diff, 4000);
  function changesText(t) {
    const out = [];
    for (const c of t.changes || []) { const d = turnDiff(t, c); if (d) out.push((t.changes.length > 1 ? "--- " + c.path + "\n" : "") + diffText(d)); }
    return out.length ? out.join("\n\n") : t.copyText || "";
  }
  function bCopy(get, label, cls) {
    const b = h("button", { class: cls, type: "button", "aria-label": label }, icon("copy"), h("span", { text: "Copier" }));
    b.addEventListener("click", () => { lastCopy = b; post("copy", { text: get() }); });
    return b;
  }
  function renderView() {
    const v = S.bview;
    if (!v) return;
    const hadFocus = bviewEl.contains(document.activeElement);
    clear(bviewEl); bviewEl.hidden = false;
    const box = h("div", { class: "bview-body", role: "region", tabindex: "0" });
    let title, added = null, removed = null, lead = null, copy = null;
    if (v.kind === "perm") {
      const p = v.p;
      title = p.title;
      if (p.diff) { added = p.diff.added; removed = p.diff.removed; diffLines(box, p.diff); }
      if (p.command) box.appendChild(h("pre", { class: "bview-pre", text: p.command }));
      if (p.details) box.appendChild(h("pre", { class: "bview-pre dim", text: p.details }));
      box.setAttribute("aria-label", p.diff ? "Aperçu du changement dans " + p.diff.path : "Détail de la demande");
    } else {
      const t = v.t, files = t.changes;
      added = files.reduce((n, c) => n + (c.added || 0), 0); removed = files.reduce((n, c) => n + (c.removed || 0), 0);
      title = files.length === 1 ? baseName(files[0].path) : plural(files.length, "fichier modifié", "fichiers modifiés");
      lead = icon("code", "ic");
      for (const c of files) {
        if (files.length > 1) box.appendChild(h("div", { class: "l file", text: c.path }));
        const d = turnDiff(t, c);
        if (d) diffLines(box, d); else box.appendChild(h("div", { class: "l hunk", text: t.fullDiffs ? "Pas d'aperçu pour ce fichier." : "Chargement du détail…" }));
      }
      box.setAttribute("aria-label", "Différences dans " + title);
      copy = bCopy(() => changesText(t), "Copier les changements", "bview-copy");
    }
    bviewEl.setAttribute("aria-label", title);
    bviewEl.append(
      h("div", { class: "bview-hd" }, lead, h("span", { class: "t", text: title }),
        added != null ? h("span", { class: "nums" }, h("span", { class: "num plus", text: "+" + added }), h("span", { class: "num minus", text: "−" + removed })) : null,
        h("button", { class: "bview-x", type: "button", "aria-label": "Fermer l'aperçu", "aria-keyshortcuts": "Escape", onclick: () => closeView() }, icon("x"))),
      h("div", { class: "bview-wrap" }, box, copy));
    if (hadFocus) { const x = bviewEl.querySelector(".bview-x"); if (x) x.focus(); }
  }

  // Hover bubble of a turn's steps (Paper 1AIE-0 while it works; the same list under « Historique » once it is done).
  // It opens inside the bubble: above its line when there is room, else under it; right edges aligned.
  let btipFor = null, btipPinned = false;
  function bTipRows(steps) {
    const rows = [];
    for (const x of steps) {
      if (x.say) { rows.push({ icon: "check", text: x.say, cls: "say" }); continue; }
      const failed = x.status === "failed";
      if (!failed && !x.summary && TOOL_RE.test(x.title || "")) {      // raw MCP calls count together: « A utilisé 2 outils MCP »
        const last = rows[rows.length - 1];
        if (last && last.mcp) last.mcp++; else rows.push({ mcp: 1 });
      } else rows.push({ icon: failed ? "x" : "check", text: stepTitle(x) + (failed ? " (échec)" : ""), cls: failed ? "fail" : "" });
    }
    const out = rows.map((r) => (r.mcp ? { icon: "plug", text: "A utilisé " + plural(r.mcp, "outil MCP", "outils MCP"), cls: "mcp" } : r));
    return out.length > 6 ? [{ text: plural(out.length - 5, "étape", "étapes") + " avant", cls: "more" }].concat(out.slice(-5)) : out;
  }
  // B 1.9 (audit D4, Paper 1B30-0 / 1AIE-0): a step is always said in French, with the file's name alone — « Lit
  // checkout.css… » while it runs, « A lu checkout.css » once done — never the agent's raw title (« Edit styles\landing.css »).
  // Order: the host's `summary` (verb + object); else `kind` + the name of `locations[0]`; a raw MCP call; the title last
  // (humanised, « … » while it runs) only when the kind says nothing.
  const PRESENT = { "a lu": "Lit", "a modifié": "Modifie", "a supprimé": "Supprime", "a déplacé": "Déplace", "a cherché": "Cherche", "a lancé": "Lance",
    "a exécuté": "Exécute", "a consulté": "Consulte", "a marqué": "Marque", "a utilisé": "Utilise", "a réfléchi": "Réfléchit", "a créé": "Crée", "a écrit": "Écrit" };
  const KIND_VERB = { read: "a lu", edit: "a modifié", delete: "a supprimé", move: "a déplacé", search: "a cherché", execute: "a lancé", fetch: "a consulté" };
  const KIND_NONE = { search: "dans le projet", execute: "une commande", fetch: "une page" };
  function stepLabel(x, running) {
    const say = (verb, object, after) => {
      const v = running ? PRESENT[verb] || cap(verb) : cap(verb);
      return v + (object ? " " + object : "") + (after ? " " + after : "") + (running ? "…" : "");
    };
    if (x.summary) return say(x.summary.verb, x.summary.object, x.summary.after);
    const raw = String(x.title || "").replace(/[`"]/g, "").trim();
    // no `locations`: the file named in the title (« Edit styles\landing.css » → landing.css)
    const named = /(?:^|[\s(])((?:[^\s"'`()]*[\\/])?[\w@.-]+\.[A-Za-z][A-Za-z0-9]{0,7})(?=$|[\s:,)…])/.exec(raw);
    const file = (x.locations || []).map((l) => l && l.path).find((p) => typeof p === "string" && p) || (named && !/^mcp__/.test(named[1]) ? named[1] : "");
    if (TOOL_RE.test(raw)) {
      const t = parseTool(raw);
      return running ? "Utilise l'outil « " + toolLabel(t.tool, t.server) + " »…" : "A utilisé 1 outil MCP";
    }
    if (x.kind === "think") return running ? "Réfléchit…" : "A réfléchi";
    if (KIND_VERB[x.kind]) {
      if (file) return say(KIND_VERB[x.kind], baseName(file));
      if (x.kind === "execute") {   // the title of an execute step is its command line: kept when short
        const cmd = raw.replace(/^(run|execute|exécute|lance|a lancé|a exécuté)\s+/i, "").replace(/…$/, "");
        return say("a lancé", cmd && cmd.length <= 40 && !/\n/.test(cmd) ? cmd : "une commande");
      }
      return say(KIND_VERB[x.kind], KIND_NONE[x.kind] || "");
    }
    const t = humanizeTools(raw) || (file && baseName(file)) || "Étape";
    return running && !/…$/.test(t) ? t + "…" : t;
  }
  // Designer (15 Dec 2026): a step cut by « Arrêter » is not a failure, and one that had not started is not counted at all.
  // `stopped` / `notStarted` come from the host (a failure reported after the stop was asked: in progress before, or not
  // started yet), or from the turn's end « cancelled » for a step still running (in progress / pending). Neither is running.
  const isRunning = (x) => !x.stopped && !x.notStarted && (x.status === "in_progress" || x.status === "pending");
  // Until the user answers, a step is only wanted: « Veut modifier style.css » — the card's own words (the host's, in the
  // browser's language: « … veut modifier … » / « … wants to edit … ») without the agent's name. « Modifie… » comes with
  // the agreement, « A modifié » when the change is made; a refused step is not shown at all.
  const wantOf = (x) => (isRunning(x) && !x.refused && S.perms.find((p) => p.toolCallId && p.toolCallId === x.id)) || null;
  function wantLabel(p) {
    const m = /(?:^|\s)(veut|wants) (\S.*)$/i.exec(p.title);
    return m ? cap(m[1].toLowerCase()) + " " + m[2] : "Attend votre accord";
  }
  const stepTitle = (x) => { const p = wantOf(x); return p ? wantLabel(p) : stepLabel(x, isRunning(x)); };
  // Compact B (panel): the same words as stepLabel through the catalogue (chat_cb_did_* done / chat_cb_doing_* running), whole
  // sentences per kind; the host's own `summary` and the agent's titles stay as they come. French identical to stepLabel's.
  const CB_KIND = { read: "read", edit: "edit", delete: "delete", move: "move", search: "search", execute: "run" };
  function cbStepLabel(x, running) {
    const raw = String(x.title || "").replace(/[`"]/g, "").trim();
    if (x.summary) return stepLabel(x, running);
    const named = /(?:^|[\s(])((?:[^\s"'`()]*[\\/])?[\w@.-]+\.[A-Za-z][A-Za-z0-9]{0,7})(?=$|[\s:,)…])/.exec(raw);
    const file = (x.locations || []).map((l) => l && l.path).find((p) => typeof p === "string" && p) || (named && !/^mcp__/.test(named[1]) ? named[1] : "");
    const did = (k, o) => tr((running ? "chat_cb_doing_" : "chat_cb_did_") + k, o);
    if (TOOL_RE.test(raw)) { const t = parseTool(raw); return running ? tr("chat_cb_using_tool", toolLabel(t.tool, t.server)) : tr("chat_cb_used_one_mcp"); }
    if (x.kind === "think") return running ? tr("chat_cb_thinking") : tr("chat_cb_thought_plain");
    if (x.kind === "fetch") return file ? tr(running ? "chat_cb_fetching" : "chat_cb_fetched", baseName(file)) : did("fetch_any");
    if (CB_KIND[x.kind]) {
      if (file) return did(CB_KIND[x.kind], baseName(file));
      if (x.kind === "execute") {
        const cmd = raw.replace(/^(run|execute|exécute|lance|a lancé|a exécuté)\s+/i, "").replace(/…$/, "");
        return cmd && cmd.length <= 40 && !/\n/.test(cmd) ? did("run", cmd) : did("run_any");
      }
      if (x.kind === "search") return did("search_project");
    }
    const t = humanizeTools(raw) || (file && baseName(file)) || tr("chat_cb_step");
    return running && !/…$/.test(t) ? t + "…" : t;
  }
  const cbStepTitle = (x) => { const p = wantOf(x); if (!p) return cbStepLabel(x, isRunning(x)); const m = /(?:^|\s)(veut|wants) (\S.*)$/i.exec(p.title); return m ? wantLabel(p) : tr("chat_cb_waiting_plain"); };
  function bTipShow(el) {
    const rows = el._rows ? el._rows() : [];
    if (!rows.length) { if (btipFor === el) bTipHide(); return; }
    clear(btipEl);
    for (const r of rows) btipEl.appendChild(h("div", { class: "r" + (r.cls ? " " + r.cls : "") }, r.icon ? icon(r.icon) : null, h("span", { text: r.text })));
    const fresh = btipFor !== el;
    if (btipFor && fresh) btipFor.removeAttribute("aria-describedby");
    btipFor = el; btipEl.hidden = false; el.setAttribute("aria-describedby", "b-tip");
    bTipPlace();
    if (fresh) { btipEl.classList.remove("on"); void btipEl.offsetWidth; btipEl.classList.add("on"); }
  }
  // Paper 1AIE-0: the list sits right above its step, left edges aligned, 2 px apart, 178 px wide — it may leave the
  // bubble (7 px above it and 38 px right of it on the board). Under the step when the host cannot give the room above.
  function bTipPlace() {
    const el = btipFor;
    if (!el || !el.isConnected) { bTipHide(); return; }
    if (!BUB()) return;
    floatSet(btipEl, (lim, H) => {
      const ar = app.getBoundingClientRect(), r = el.getBoundingClientRect(), W = S.lay.maxW;
      btipEl.style.maxHeight = "";
      const tw = btipEl.offsetWidth, th = btipEl.offsetHeight;
      const x = Math.max(-lim.left, Math.min(r.left - ar.left, W + lim.right - tw));
      let y = r.top - ar.top - 2 - th, up = true;
      if (y < -lim.top) {
        const under = r.bottom - ar.top + 2;
        if (under + th <= H + lim.bottom) { y = under; up = false; }
        else { y = Math.max(-lim.top, 0); btipEl.style.maxHeight = Math.max(40, r.top - ar.top - 2 - y) + "px"; }
      }
      btipEl.style.top = Math.round(y) + "px"; btipEl.style.left = Math.round(x) + "px";
      btipEl.classList.toggle("up", up);
      return { x, y, w: tw, h: btipEl.offsetHeight, pad: SHADOW.none };
    });
  }
  function bTipHide() {
    if (btipFor) btipFor.removeAttribute("aria-describedby");
    btipFor = null; btipPinned = false; btipEl.classList.remove("on"); btipEl.hidden = true; floatDrop(btipEl);
  }
  function bTipBind(el, rows) {
    el._rows = rows;
    el._tip = (on) => { if (on) bTipShow(el); else if (!btipPinned) bTipHide(); };
    withTip(el);
    el.addEventListener("focus", () => { if (el.matches(":focus-visible")) bTipShow(el); });
    el.addEventListener("blur", () => { if (btipFor === el) bTipHide(); });
    // a click (or Entrée / Espace) pins it: the path for touch and keyboard
    el.addEventListener("click", () => { if (btipFor === el && btipPinned) bTipHide(); else { bTipShow(el); btipPinned = btipFor === el; } });
  }
  // Right of « modèle · effort »: the step in progress, « S'est arrêté », or « Historique ».
  function bStatus(t) {
    if (!t.b) return;
    const steps = [];
    for (const s of t.segs) if (s.kind === "steps") steps.push(...s.tools.filter((x) => !x.refused));   // a refused step never happened
    let kind = "", label = "", rows = [];
    if (t.running) {
      const cur = steps.slice().reverse().find((x) => isRunning(x) && !x.refused);
      // Paper « App réelle · Mode Commentaire 4 »: while a request waits, the status says so — never the step as if it ran
      label = S.perms.some((p) => p.turnId === t.id) ? "Attend votre accord…" : cur ? stepTitle(cur) : t.segs.some((s) => s.kind === "thought" && !s.done) ? "Réfléchit…" : "Travaille…";
      rows = bTipRows(steps.filter((x) => x !== cur && !isRunning(x) && !x.refused));
      kind = "run";
    } else if (t.stop === "cancelled") { kind = "stop"; label = "S'est arrêté"; }
    else if (t.stop !== "error" && steps.length) {
      kind = "done"; label = "Historique";
      const hist = [];   // R43: the announcements join the list, in their order
      for (const s of t.segs) { if (s.kind === "text" && s.closed) hist.push({ say: plain(s.text) }); else if (s.kind === "steps") hist.push(...s.tools.filter((x) => !x.refused)); }
      rows = bTipRows(hist);
    }
    t.stRows = rows;
    // B 1.9 (R8, Paper 1B30-0): until the agent's first words arrive, the step in progress sits where its message will be,
    // under « modèle · effort », like a message — then the words take that place and the step moves right of the model.
    const hasText = t.segs.some((s) => s.kind === "text");
    const inBody = kind === "run" && !hasText;
    if (inBody && !t.pendEl) t.pendEl = h("div", { class: "bt-pend" });
    if (inBody && t.pendEl.parentNode !== t.textBox) t.textBox.prepend(t.pendEl);
    if (!inBody && t.pendEl) t.pendEl.remove();
    t.textBox.hidden = !inBody && !hasText;
    bCards(t);
    const home = inBody ? t.pendEl : t.statusEl;
    const live = rows.length > 0 && kind !== "stop", sig = kind + "|" + live + "|" + inBody;
    if (t.stSig !== sig) {
      t.stSig = sig;
      if (btipFor && t.stBtn && t.stBtn.contains(btipFor)) bTipHide();
      clear(t.statusEl); if (t.pendEl) clear(t.pendEl); t.stBtn = null; t.stLb = null;
      if (!kind) return;
      const ic = kind === "run" ? h("span", { class: "spin", style: "display:flex" }, icon("spinnerB")) : icon(kind === "stop" ? "prohibit" : "history");
      t.stLb = h("span", { class: "lb" });
      t.stBtn = h(live ? "button" : "span", Object.assign({ class: "bt-st " + kind }, live ? { type: "button" } : {}, live && kind === "done" ? { "aria-label": "Historique des actions de ce tour" } : {}), ic, t.stLb);
      if (live) bTipBind(t.stBtn, () => t.stRows);
      home.appendChild(t.stBtn);
    }
    if (t.stLb && t.stLb.textContent !== label) { t.stLb.textContent = label; }
    if (btipFor && btipFor === t.stBtn) bTipShow(t.stBtn);       // the list follows the steps while it is open
  }
  // R17 (Paper 1AZV-0): the agent's cards are a group, 2 px apart; the corners follow the place in the group — the first
  // 4/10/4/4, the middle ones 4, the result bar last (4/4/10/10); a lone card 4/12/16/12; a closing card 4/4/16/12.
  function bCards(t) {
    const cards = Array.from(t.el.querySelectorAll(":scope > .bt-text")).filter((c) => !c.hidden && !c.classList.contains("bt-follow") && !c.classList.contains("fl-closing"));
    const n = cards.length, bar = !!t.barEl;
    cards.forEach((c, i) => {
      const first = i === 0, last = i === n - 1 && !bar;
      c.classList.toggle("c-top", first && !last);
      c.classList.toggle("c-mid", !first && !last);
      c.classList.toggle("c-end", !first && last);
    });
  }
  // Paper 1AWI-0: « 1 fichier modifié +6 −2 › » opens the diff « en grand »; « Copier » copies it.
  function bBar(t) {
    const files = t.changes;
    const added = files.reduce((n, c) => n + (c.added || 0), 0), removed = files.reduce((n, c) => n + (c.removed || 0), 0);
    const label = plural(files.length, "fichier modifié", "fichiers modifiés");
    const open = h("button", { class: "bt-bar-main", type: "button", "aria-haspopup": "dialog", onclick: () => openView({ kind: "changes", t }) },
      icon("code", "ic"), h("span", { class: "name", text: label }),
      h("span", { class: "num plus", text: "+" + added }), h("span", { class: "num minus", text: "−" + removed }), icon("chevron", "cv"));
    return h("div", { class: "bt-bar", role: "group", "aria-label": "Changements de ce tour" }, open, bCopy(() => changesText(t), "Copier les changements", "bt-copy"));
  }
  // Paper 1AAE-0 / 1A6L-0: the agent's text turns red, one line says an error happened, « Plus d'infos » unfolds the
  // technical line (fixed-width) and the plain explanation — what happened, what changed or not, what to do.
  function bError(m) {
    let t = (m.turnId && S.turns.get(m.turnId)) || (S.lastTurn && S.turns.get(S.lastTurn)) || null;
    const retryId = t && !t.pseudo ? t.id : null;            // the turn « Réessayer » relaunches
    if (!t || t.err) { t = newTurn("e:" + m.id); t.pseudo = true; t.running = false; t.stop = "error"; t.el.setAttribute("aria-busy", "false"); tick(); }
    t.err = m.id; t.el.classList.add("b-err");
    const id = "errd-" + m.id.replace(/[^\w-]/g, "");
    const title = (m.title || "").trim(), msg = (m.message || "").trim();
    const plainText = [title && msg ? title + (/[.!?…»:]$/.test(title) ? "" : ".") : title, msg].filter(Boolean).join(" ");
    const code = isStr(m.detail, 4000) && m.detail.trim() ? m.detail.trim().split("\n").slice(0, 4).join("\n") : "";
    const det = h("div", { class: "bt-errd", id, hidden: true }, h("div", { class: "tx" }, code ? [h("span", { class: "ecode", text: code }), h("br")] : null, plainText));
    const more = h("button", { class: "bt-more", type: "button", "aria-expanded": "false", "aria-controls": id }, h("span", { text: "Plus d'infos" }), icon("caretRight", "cv"));
    more.addEventListener("click", () => {
      const openNow = det.hidden;
      det.hidden = !openNow; more.setAttribute("aria-expanded", String(openNow)); t.el.classList.toggle("b-err-open", openNow);
      stick(); publishSize();
    });
    t.el.append(h("div", { class: "bt-err" }, h("span", { class: "w" }, icon("xCircle"), h("span", { text: "Une erreur est apparue." })), more), det);
    const first = (m.actions || []).find((a) => a && ID.test(a.id) && isStr(a.label, 40));
    S.berr = { id: m.id, turnId: retryId, action: first || null };
    bStatus(t); stick(); renderDock(true);
    noteNew(1, "message");
    shout("Une erreur est apparue. " + plainText);
  }

  // ---------------------------------------------------------------- thread
  function updateView() {
    if (BUB()) {   // no first-run screen, no suggestions: the input, and the thread once there is one
      const none = !log.firstChild, ta = none && tasShown();   // « Ton agent »: the block until an agent is ready
      first.hidden = true; empty.hidden = true; log.hidden = none; body.hidden = (none && !ta) || !!S.bview;
      tasEl.hidden = !ta; if (ta) renderTas();
      app.classList.toggle("has-thread", !none);
      renderDock();
      return;
    }
    body.hidden = false;
    const firstRun = S.st.askFolder === true || (S.st.askFolder === undefined && S.st.folder === null);
    const isEmpty = !log.firstChild, ta = !firstRun && isEmpty && tasShown();   // « Ton agent »: in the place of « Que voulez-vous changer ? »
    first.hidden = !firstRun;
    empty.hidden = firstRun || !isEmpty || ta;
    tasEl.hidden = !ta;
    log.hidden = firstRun || isEmpty;
    if (firstRun) renderFirst();
    else if (ta) renderTas();
    else if (isEmpty) renderEmpty();
  }
  function add(node, liveItem) {
    if (!S.replay) node.classList.add("enter", "live");
    if (S.prependAt && S.prependAt.parentNode === log) log.insertBefore(node, S.prependAt); else log.appendChild(node);
    if (liveItem === false || S.replay) node.classList.remove("live");
    if (!empty.hidden || log.hidden) updateView();
    stick();
    return node;
  }
  // Q's journeys: a formatter made per call (toLocale…String) cost ~11 ms at the first opening with a thread (ICU data
  // loaded then); made once, at start
  const FMT_HM = new Intl.DateTimeFormat("fr-FR", { hour: "2-digit", minute: "2-digit" }), FMT_DM = new Intl.DateTimeFormat("fr-FR", { day: "numeric", month: "short" });
  function dayLabel(t) {
    const d = new Date(t), now = new Date();
    const hm = FMT_HM.format(d);
    const sameDay = (a, b) => a.toDateString() === b.toDateString();
    const y = new Date(now); y.setDate(now.getDate() - 1);
    if (sameDay(d, now)) return "Aujourd'hui · " + hm;
    if (sameDay(d, y)) return "Hier · " + hm;
    return FMT_DM.format(d) + " · " + hm;
  }

  function onUser(m) {
    outboxEnd(m.text);   // also in a replay: the host may redraw the thread that already holds it
    const at = Date.parse(m.at) || Date.now();
    if (!S.lastAt || new Date(at).toDateString() !== new Date(S.lastAt).toDateString() || at - S.lastAt > 30 * 60 * 1000) add(h("div", { class: "date", text: dayLabel(at) }), false);
    S.lastAt = at;
    const els = (m.elements || []).filter(validElement);
    const bubble = h("div", { class: "bubble" });
    const inlineIds = fillWithChips(bubble, m.text, BUB() ? [] : els);   // B 1.9 (R7): in the bubble the element is implicit — no chip
    const pencil = m.editable === false || BUB() ? null : h("button", { class: "icon-btn", type: "button", "aria-label": "Modifier ce message", onclick: () => startEdit(m.id) }, icon("pencil"));
    const row = h("div", { class: "um-row" }, h("div", { class: "um-tools" }, pencil), bubble);
    const under = h("div", { class: "um-attach" });
    if (!BUB()) for (const e of els) if (!inlineIds.has(e.id)) under.appendChild(chipNode(Object.assign({ picked: true }, e), false));
    for (const a of (m.attachments || []).filter(validAttachment)) under.appendChild(h("div", { class: "thumb" }, h("img", { src: a.thumb, alt: a.name, style: "width:100%;height:100%;object-fit:cover;border-radius:5px;display:block" })));
    const node = h("div", { class: "um", "data-id": m.id }, row, under.firstChild ? under : null);
    S.users.set(m.id, { el: node, row, bubble, text: m.text, els, m });
    S.lastUser = m.id;
    add(node);
    if (!S.replay) { scrollToEnd(false); }
    if (BUB()) { S.berr = null; renderDock(); }   // a new request: the « Annuler / Réessayer » of an earlier error goes
  }
  // Chips sit where their label appears in the text (first occurrence); the rest go under the bubble.
  function fillWithChips(parent, text, els) {
    const used = new Set();
    let rest = text;
    const parts = [];
    while (rest) {
      let best = null;
      for (const e of els) { if (used.has(e.id)) continue; const i = rest.indexOf(e.label); if (i >= 0 && (!best || i < best.i)) best = { i, e }; }
      if (!best) { parts.push(rest); break; }
      if (best.i) parts.push(rest.slice(0, best.i));
      parts.push(best.e); used.add(best.e.id);
      rest = rest.slice(best.i + best.e.label.length);
    }
    for (const p of parts) parent.appendChild(typeof p === "string" ? document.createTextNode(p) : chipNode(Object.assign({ picked: true }, p), false));
    return used;
  }

  function newTurn(id, model, effort, at, agentId) {
    const t = { id, model: model || shownModelLabel((agentId && agentById(agentId)) || curAgent()) || fallbackModel((agentId && agentById(agentId)) || curAgent()).label, effort: effort ? turnEffort(effort) : (curEffort() ? effortName(curEffort().id, curEffort().label) : ""), start: Date.parse(at) || Date.now(),
                running: true, segs: [], userId: S.lastUser, metaEl: h("div", { class: "meta" }), workEl: h("div", { class: "working", "aria-hidden": "true" }), waitEl: null, endEl: null };
    t.el = h("div", { class: "turn", "data-turn": id, "aria-busy": "true" }, t.metaEl, t.workEl);
    t.who = (agentId && agentById(agentId)) || curAgent();
    setMeta(t, [t.model, t.effort].filter(Boolean).join(" · "));
    t.workEl.append(BUB() ? "Travaille… " : tr("chat_cb_working") + " ", h("span", { class: "t", text: BUB() ? "0 s" : cbDur(0) }));
    if (BUB()) {   // Paper 1B64-0: « modèle · effort » and the step in progress on one line, the agent's words in one block under it
      t.b = true;
      t.statusEl = h("span", { class: "bt-stw" });
      t.textBox = h("div", { class: "bt-text", hidden: true });
      const who = t.who;
      t.el = h("div", { class: "turn bt", "data-turn": id, "aria-busy": "true" },
        h("div", { class: "bt-head" }, t.modelEl = h("span", { class: "bt-model" }), t.statusEl),
        t.textBox);
      bModel(t);
      S.berr = null;
      S.turns.set(id, t); S.lastTurn = id;
      add(t.el);
      bStatus(t); tick();
      return t;
    }
    const prev = S.lastTurn && S.turns.get(S.lastTurn);
    const said = S.switched; S.switched = false;
    if (!said && prev && (prev.model !== t.model || prev.effort !== t.effort)) {
      const u = S.users.get(t.userId);
      const mk = h("div", { class: "marker", role: "note", text: "Passé à " + [t.model, t.effort].filter(Boolean).join(" · ") });
      if (u && u.el.isConnected) log.insertBefore(mk, u.el); else add(mk, false);
    }
    t.cbt = cbThread(t);   // compact B: the live thread, between « modèle · effort » and « Travaille… »
    t.el.insertBefore(t.cbt.el, t.workEl);
    S.turns.set(id, t); S.lastTurn = id;
    add(t.el);
    tick();
    return t;
  }
  const turnOf = (id) => S.turns.get(id) || newTurn(id);
  // B 1.9 (R12): the provider's logo left of the model's name, as in the input (14 px in the bubble, 12 px on the panel's 14 px line)
  function setMeta(t, text) {
    clear(t.metaEl).append(agentIcon(t.who, "mlogo"), h("span", { text }));
    t.metaEl.hidden = !text;   // never a logo alone on its line: then it leads « Travaille… » (same line, centred)
    if (t.workEl) { const lead = t.workEl.querySelector(":scope > .mlogo"); if (!text && !lead) t.workEl.prepend(agentIcon(t.who, "mlogo")); else if (text && lead) lead.remove(); }
  }
  function bModel(t) { const who = t.who; clear(t.modelEl).append(agentIcon(who), h("span", { class: "n", text: t.model || fallbackModel(who).label }), t.effort ? h("span", { class: "e", text: t.effort }) : null); }
  // B 1.9: a second `turn.start` with the same turnId, once the agent has said its model and effort, only updates this
  // turn's header (model, effort, agent) — nothing else moves, no « Passé à … » marker.
  function updateTurnHead(t, model, effort, agentId) {
    if (model) t.model = model;
    if (effort != null) t.effort = turnEffort(effort);
    if (agentId && agentById(agentId)) t.who = agentById(agentId);
    if (t.b) { bModel(t); return; }
    setMeta(t, (t.running ? [t.model, t.effort] : [t.model, t.effort, (t.b ? dur : cbDur)(t.durMs || 0)]).filter(Boolean).join(" · "));   // B: « Sonnet 5.5 · Élevé · 1 min 12 s »
  }
  // R43 (Paper « 5 · Suivi vs réponse », columns B and D): a text of the agent followed by an action in the same turn is an
  // announcement — a grey follow-up line without a card (13/20, #FFFFFF80; a 12 px check, white 40 %, once its action is
  // done; a small ring while it runs). The last text of the turn is the answer (a card). At the end of the turn the lines
  // close softly (height and fade, 250 ms) and join the « Historique » list; only the answer and the changes bar stay.
  function markFollow(t, seg, on) {
    if (!!seg.follow === on) return;
    seg.follow = on;
    if (on) seg.wasFollow = true;
    if (t.b) {
      const box = seg.box;
      if (!box) return;
      box.classList.toggle("bt-follow", on);
      if (on) { seg.ic = h("span", { class: "fl-ic", "aria-hidden": "true" }); box.prepend(seg.ic); }
      else if (seg.ic) { seg.ic.remove(); seg.ic = null; }
      bCards(t);
      return;
    }
    // compact B: the announcement joins the live thread (a dot and its words); the next words of the agent start below it
    if (on) { seg.cbItem = { kind: "say", seg }; if (seg.el.isConnected) seg.el.remove(); t.cbt.add(seg.cbItem); }
    else if (seg.cbItem) { t.cbt.drop(seg.cbItem); seg.cbItem = null; if (!seg.el.isConnected) t.el.insertBefore(seg.el, t.workEl.isConnected ? t.workEl : null); }
  }
  function refreshFollow(t) {
    t.segs.forEach((seg, i) => {
      if (!seg.follow || !seg.ic) return;
      const after = [];
      for (let j = i + 1; j < t.segs.length && t.segs[j].kind !== "text"; j++) if (t.segs[j].kind === "steps") after.push(...t.segs[j].tools);
      const run = after.some((x) => x.status === "in_progress" || x.status === "pending") || (!after.length && t.running);
      const state = run ? "run" : "done";
      if (seg.icState === state) return;
      seg.icState = state;
      clear(seg.ic).appendChild(run ? h("span", { class: "spin", style: "display:flex" }, icon("spinnerB")) : icon("check"));
      seg.ic.className = "fl-ic " + state;
    });
  }
  function closeFollows(t) {
    const texts = t.segs.filter((x) => x.kind === "text");
    if (!t.b) { for (const seg of texts) if (seg.follow && seg !== texts[texts.length - 1]) { seg.follow = false; seg.closed = true; } return; }   // compact B: they leave with the thread (cbFinish)
    const last = texts[texts.length - 1];
    if (last && last.follow) markFollow(t, last, false);   // the last text of the turn is the answer
    for (const seg of texts) {
      if (!seg.follow) continue;
      const el = t.b ? seg.box : seg.wrap;
      seg.follow = false; seg.closed = true;
      if (!el) continue;
      if (S.replay || isReduced()) { el.remove(); continue; }
      el.style.height = el.offsetHeight + "px"; el.classList.add("fl-closing");
      void el.offsetWidth;
      el.style.height = "0px";
      setTimeout(() => { el.remove(); if (t.b) bCards(t); stick(); publishSize(); }, 270);
    }
    if (t.b) bCards(t);
  }
  function addSeg(t, seg) {
    t.segs.push(seg);
    if (t.b) {   // bubble: the words go in the agent's block; steps and thoughts are not lines, they feed the status and its hover list
      for (const s of t.segs) if (s.kind === "text" && s !== seg) s.el.classList.remove("streaming");   // the caret only while the words are the last thing
      if (seg.kind === "text") {
        const used = t.segs.some((x) => x !== seg && x.kind === "text");
        if (!used) { t.textBox.appendChild(seg.el); seg.box = t.textBox; }
        else {   // R17: each new message of the agent is a new card, right after the last one
          const card = h("div", { class: "bt-text" + (S.replay ? "" : " enter") }, seg.el);
          const cards = t.el.querySelectorAll(":scope > .bt-text");
          cards[cards.length - 1].after(card);
          seg.box = card;
        }
      }
      else if (seg.kind === "plan" || seg.kind === "error") t.el.appendChild(seg.el);
      bStatus(t);
      return seg;
    }
    const before = t.waitEl && t.waitEl.isConnected ? t.waitEl : t.workEl.isConnected ? t.workEl : null;
    t.el.insertBefore(seg.el, before);
    return seg;
  }

  const pendingRender = new Set();
  let renderQueued = false;
  function queueRender(seg) {
    pendingRender.add(seg);
    if (S.replay) { flushRender(); return; }
    if (!renderQueued) { renderQueued = true; requestAnimationFrame(flushRender); }
  }
  function flushRender() {
    renderQueued = false;
    for (const seg of pendingRender) seg.render();
    pendingRender.clear();
    stick();
  }

  function codeBlock(b) {
    const lines = b.code.split("\n");
    const pre = h("pre", { class: "code", text: b.code, tabindex: "0", "aria-label": "Code " + (b.name || b.lang || "") });
    const box = h("div", { class: "card4", role: "group", "aria-label": "Bloc de code " + (b.name || b.lang || "") },
      h("div", { class: "card4-hd" }, h("span", { class: "name", text: b.name || b.lang || "Code" }), h("span", { class: "grow" }), copyButton(() => b.code, "Copier le code")), pre);
    if (lines.length > 15) {
      pre.classList.add("clamped");
      const more = h("button", { class: "more", type: "button", "aria-expanded": "false" }, "Afficher plus");
      more.addEventListener("click", () => { const open = pre.classList.toggle("clamped"); more.textContent = open ? "Afficher plus" : "Afficher moins"; more.setAttribute("aria-expanded", String(!open)); });
      box.appendChild(more);
    }
    return box;
  }
  const mdOpts = { onLink: (url) => post("link.open", { url }), codeBlock };

  function textSeg(t, messageId) {
    const el = h("div", { class: "text" });
    const doc = new window.ChatMarkdown.Doc(el, mdOpts);
    const seg = { kind: "text", messageId, text: "", spoken: 0, el, render() { doc.set(seg.text); el.classList.toggle("streaming", !S.replay && t.running && seg === (t.b ? t.segs[t.segs.length - 1] : t.segs.filter((s) => s.kind === "text").pop())); } };
    noteNew(1);
    return addSeg(t, seg);
  }
  function onChunk(m) {
    const t = turnOf(m.turnId);
    let seg = t.segs[t.segs.length - 1];
    if (!seg || seg.kind !== "text" || seg.messageId !== m.messageId) {
      for (const s of t.segs) if (s.kind === "text") s.el.classList.remove("streaming");
      seg = textSeg(t, m.messageId);
    }
    seg.text += m.text;
    queueRender(seg);
    // speak finished sentences only, so a screen reader is not flooded per token
    const rest = seg.text.slice(seg.spoken);
    const cut = Math.max(rest.lastIndexOf(". "), rest.lastIndexOf(".\n"), rest.lastIndexOf("! "), rest.lastIndexOf("? "), rest.lastIndexOf(":\n"));
    if (cut > 0) { say(plain(rest.slice(0, cut + 1))); seg.spoken += cut + 1; }
  }

  function onThought(m) {
    const t = turnOf(m.turnId);
    let seg = t.segs.find((s) => s.kind === "thought" && s.id === m.id);
    if (!seg) {
      const btn = h("button", { class: "fold", type: "button", "aria-expanded": "false" }, h("span"), icon("chevron", "chev"));
      const det = h("div", { class: "fold-body", hidden: true });
      btn.addEventListener("click", () => { const o = btn.getAttribute("aria-expanded") !== "true"; btn.setAttribute("aria-expanded", String(o)); det.hidden = !o; stick(); });
      const el = h("div", { style: "display:flex;flex-direction:column;gap:10px" }, btn, det);
      const start = Date.now();
      seg = { kind: "thought", id: m.id, text: "", done: false, el, render() {
        if (t.b) { bStatus(t); return; }
        if (t.cbt) { t.cbt.touch(); return; }   // compact B: a row of the live thread
        btn.firstChild.textContent = seg.done ? "A réfléchi " + dur(seg.ms != null ? seg.ms : Date.now() - start) : "Réfléchit…";
        det.textContent = seg.text;
        det.id = det.id || "th-" + Math.random().toString(36).slice(2);
        btn.setAttribute("aria-controls", det.id);
      } };
      addSeg(t, seg);
      if (t.cbt) { el.hidden = true; seg.cbItem = { kind: "thought", seg }; t.cbt.add(seg.cbItem); }
      seg.start = start;
    }
    if (m.text) seg.text += m.text;
    if (m.done) { seg.done = true; seg.ms = typeof m.durationMs === "number" ? m.durationMs : Date.now() - seg.start; }
    queueRender(seg);
  }

  // Folded summary of a group of steps (B 1.3). Each step contributes, in order of preference:
  //  1. the host's `summary` {verb, object, after?, afterMany?, count?, one?, many?} — never guessed;
  //  2. the real paths it touched (read / edit / delete / move with `locations`): only those are called « fichier » ;
  //  3. its own title. A group of one step shows that step's title as is.
  const FILE_VERB = { read: "a lu", edit: "a modifié", delete: "a supprimé", move: "a déplacé" };
  const COUNTED = { search: ["a cherché", "fois", "fois"], execute: ["a lancé", "commande", "commandes"], fetch: ["a consulté", "page", "pages"] };
  function validSummary(s) {
    if (!s || typeof s !== "object" || !isStr(s.verb, 80) || !isStr(s.object, 300) || !s.verb.trim() || !s.object.trim()) return null;
    const out = { verb: s.verb.trim(), object: s.object.trim(), after: isStr(s.after, 120) ? s.after.trim() : "", afterMany: isStr(s.afterMany, 120) ? s.afterMany.trim() : "" };
    if (Number.isInteger(s.count) && s.count > 0 && s.count < 1e6 && isStr(s.one, 40) && isStr(s.many, 40) && s.one && s.many) Object.assign(out, { count: s.count, one: s.one, many: s.many });
    return out;
  }
  // the annotations a finished list / get of ours read (host « notesRead », the step's kind stays « other »): their ids,
  // each once, at most 500; anything else is dropped (no field: an older conversation, nothing counted, never a guess)
  function validNotesRead(a) {
    if (!Array.isArray(a)) return null;
    const ids = a.slice(0, 500).filter((v) => typeof v === "string" && /^ann_[a-z0-9_]{1,60}$/.test(v));
    return ids.length ? Array.from(new Set(ids)) : null;
  }
  // which of our annotation tools a step is (host « annotationTool »): a failed list / get is a failed read of annotations
  const ANN_TOOLS = ["list", "get", "claim", "resolve", "release"];
  const validAnnTool = (v) => (ANN_TOOLS.includes(v) ? v : null);
  // cas 15 · the annotations the turn finished or gave back (host « notesDone » on the turn's end, each with its last state):
  // the id, the state, the reason the host cleaned, the note as written, else the element's name; anything else is dropped
  // (no field: an older conversation — no chip, never a guess)
  const NOTE_STATES = ["resolved", "needs_info", "dismissed", "released"];
  function validNotesDone(a) {
    if (!Array.isArray(a)) return null;
    const out = [], seen = new Set();
    for (const n of a.slice(0, 200)) {
      if (!n || typeof n.id !== "string" || !/^ann_[a-z0-9_]{1,60}$/.test(n.id) || seen.has(n.id) || !NOTE_STATES.includes(n.state)) continue;
      seen.add(n.id);
      const one = (s, max) => (isStr(s, max) ? s.replace(/\s+/g, " ").trim() : "");
      out.push({ id: n.id, state: n.state, reason: n.state === "resolved" ? "" : one(n.reason, 1200), note: one(n.note, 800), name: one(n.name, 400), end: n.state === "released" && n.end === "failed" ? "failed" : "" });   // end: a failed answer gave it back (§7.5)
    }
    return out.length ? out : null;
  }
  function stepPart(x) {
    if (x.summary) return x.summary;
    const files = (x.locations || []).map((l) => l && l.path).filter((p) => typeof p === "string" && p);
    if (FILE_VERB[x.kind] && files.length) return { verb: FILE_VERB[x.kind], after: "", afterMany: "", files };
    if (COUNTED[x.kind]) { const c = COUNTED[x.kind]; return { verb: c[0], after: "", afterMany: "", count: 1, one: c[1], many: c[2], object: "" }; }
    return { title: humanizeTools(x.title) || "" };
  }
  const baseName = (p) => p.split(/[\\/]/).pop();
  const listFr = (xs) => (xs.length < 2 ? xs.join("") : xs.slice(0, -1).join(", ") + " et " + xs[xs.length - 1]);
  const lowerFirst = (t) => (t && t.length > 1 && t[1] === t[1].toLowerCase() ? t[0].toLowerCase() + t.slice(1) : t);
  // The folded line of a group. What is done is said as done; a step waiting for the user's agreement is said as wanted
  // (« A lu 2 fichiers, veut modifier style.css ») — never as done.
  function stepsSummary(tools) {
    if (tools.length === 1) return wantOf(tools[0]) ? stepTitle(tools[0]) : stepLabel(tools[0], false);
    const wanted = tools.filter((x) => wantOf(x)), rest = tools.filter((x) => !wantOf(x));
    if (!wanted.length) return summaryText(tools.map(stepPart));
    const parts = (rest.length === 1 ? [stepLabel(rest[0], false)] : rest.length ? [summaryText(rest.map(stepPart))] : []).concat(wanted.map(stepTitle));
    return parts.map((t, i) => (i ? lowerFirst(t) : t)).join(", ");
  }
  function summaryText(parts) {
    const groups = [], byKey = new Map(), titles = [];
    for (const p of parts) {
      if (p.title !== undefined) { titles.push(p.title); continue; }
      const key = p.verb + "|" + p.after;
      let g = byKey.get(key);
      if (!g) { g = { verb: p.verb, after: p.after, afterMany: p.afterMany, files: [], counted: new Map(), objects: [] }; byKey.set(key, g); groups.push(g); }
      if (p.files) { for (const f of p.files) if (!g.files.includes(f)) g.files.push(f); }
      else if (p.count) { const c = g.counted.get(p.many) || { n: 0, one: p.one, many: p.many }; c.n += p.count; g.counted.set(p.many, c); }
      else if (!g.objects.includes(p.object)) g.objects.push(p.object);
      if (p.afterMany) g.afterMany = p.afterMany;
    }
    const clauses = [];
    let prevFilesOnly = false;
    for (const g of groups) {
      const filesOnly = g.files.length && !g.counted.size && !g.objects.length;
      if (filesOnly) {
        clauses.push(prevFilesOnly && /^a /.test(g.verb) ? "en " + g.verb + " " + g.files.length : g.verb + " " + plural(g.files.length, "fichier", "fichiers"));
      } else {
        const items = Array.from(g.counted.values()).map((c) => plural(c.n, c.one, c.many)).concat(g.objects,
          g.files.length > 2 ? [plural(g.files.length, "fichier", "fichiers")] : g.files.map(baseName));
        const many = Array.from(g.counted.values()).reduce((a, c) => a + c.n, 0) + g.objects.length + g.files.length > 1;
        const after = many && g.afterMany ? g.afterMany : g.after;
        clauses.push(g.verb + " " + listFr(items) + (after ? " " + after : ""));
      }
      prevFilesOnly = !!filesOnly;
    }
    const named = titles.filter(Boolean);
    if (titles.length > 2 || named.length < titles.length) { if (titles.length) clauses.push(plural(titles.length, clauses.length ? "autre étape" : "étape", clauses.length ? "autres étapes" : "étapes")); }
    else clauses.push(...named.map((t, i) => (clauses.length || i ? lowerFirst(t) : t)));
    const text = clauses.join(", ").replace(/« /g, "« ").replace(/ »/g, " »");   // guillemets never orphaned at a line end
    return text ? text[0].toUpperCase() + text.slice(1) : plural(parts.length, "étape", "étapes");
  }
  function stepLine(x) {
    const run = x.status === "in_progress" || x.status === "pending";
    const fail = x.status === "failed";
    // Designer, 25 Nov 2026: a step whose request waits has its own state — a still clock (no spinning ring) and « Attend
    // votre accord », like the panel's line under the thread. The answer makes it a running step again, or a refused one.
    if (wantOf(x)) return h("div", { class: "step want", role: "listitem" }, icon("clock"), h("span", { text: "Attend votre accord" }));
    const ic = run ? h("span", { class: "spin", style: "display:flex" }, icon("spinner")) : fail ? icon("x") : icon("check");
    const label = stepTitle(x);
    return h("div", { class: "step " + (run ? "run" : fail ? "fail" : "done"), role: "listitem" }, ic, h("span", { text: label }), fail ? h("span", { class: "fail-tag", text: " (échec)" }) : null);
  }
  function stepsSeg(t) {
    const el = h("div", { class: "steps" });
    let open = false;
    const seg = { kind: "steps", tools: [], el, render() {
      if (t.b) { bStatus(t); return; }
      if (t.cbt) { el.hidden = true; t.cbt.touch(); return; }   // compact B: the steps are rows of the live thread
      clear(el);
      const tools = seg.tools.filter((x) => !x.refused);     // a refused step never happened: nothing is said of it
      el.hidden = !tools.length;
      if (!tools.length) return;
      const liveGroup = t.running && seg === t.segs[t.segs.length - 1] && !t.waitEl;
      const list = h("div", { class: "steps", role: "list" }, tools.map(stepLine));
      if (liveGroup) { el.appendChild(list); return; }
      const failed = tools.filter((x) => x.status === "failed").length;
      const btn = h("button", { class: "fold", type: "button", "aria-expanded": String(open) }, h("span", { text: stepsSummary(tools) }),
        failed ? h("span", { class: "fail", text: " (échec)" }) : null, icon("chevron", "chev"));
      btn.addEventListener("click", () => { open = !open; seg.render(); stick(); });
      el.appendChild(btn);
      if (open) { list.style.paddingLeft = "2px"; el.appendChild(list); }
    } };
    noteNew(1);
    return addSeg(t, seg);
  }
  function onToolCall(m) {
    const t = turnOf(m.turnId);
    let seg = t.segs[t.segs.length - 1];
    if (seg && seg.kind === "text" && t.running) markFollow(t, seg, true);   // R43
    if (!seg || seg.kind !== "steps") seg = stepsSeg(t);
    else noteNew(1);
    const x = { id: m.id, title: m.title, kind: m.kind || "other", status: m.status || "pending", locations: m.locations || [], diff: m.diff, summary: validSummary(m.summary), refused: m.refused === true, args: validArgs(m.args), notesRead: validNotesRead(m.notesRead), annotationTool: validAnnTool(m.annotationTool),
                stopped: m.stopped === true, notStarted: m.notStarted === true };
    takeWhy(x, m);   // cleaned by the host (src/chat-reason.h): its reason, its kind
    seg.tools.push(x);
    if (t.cbt) t.cbt.add({ kind: "tool", x });
    S.tools.set(m.id, { x, seg, t });
    queueRender(seg);
    refreshFollow(t);
    if (x.status === "in_progress") say(x.title);
  }
  function onToolUpdate(m) {
    const r = S.tools.get(m.id);
    if (!r) return;
    for (const k of ["title", "status", "locations", "diff"]) if (m[k] != null) r.x[k] = m[k];
    if (m.args != null) r.x.args = Object.assign({}, r.x.args, validArgs(m.args));
    if (m.summary != null) r.x.summary = validSummary(m.summary);
    if (m.notesRead != null) r.x.notesRead = validNotesRead(m.notesRead);
    if (m.annotationTool != null) r.x.annotationTool = validAnnTool(m.annotationTool);
    if (m.refused === true || (m.status === "failed" && r.x.dropped)) r.x.refused = true;
    // why it failed: the host sends a reason only once cleaned (src/chat-reason.h: no path of the PC, no secret, one short line;
    // none when in doubt — the fallback « raison inconnue » then shows); the panel cuts it again and never takes markup
    takeWhy(r.x, m);
    if (m.stopped === true) r.x.stopped = true;
    if (m.notStarted === true) r.x.notStarted = true;
    queueRender(r.seg);
    refreshFollow(r.t);
    if (m.status === "failed" && !r.x.refused && !r.x.stopped && !r.x.notStarted) say(r.t.cbt ? (cbWhy(r.x) ? tr("chat_cb_step_failed_said_reason", cbReason(r.x.title, true), cbLowerFirst(cbWhy(r.x))) : tr("chat_cb_step_failed_said", cbReason(r.x.title, true))) : "Étape en échec : " + r.x.title);
  }

  // ---------------------------------------------------------------- compact turn (Paper « 28 · Chat · actions regroupées »,
  // artboards « Proposition — Chat compact · B » and « … · cas 1a » to « … · cas 11 »; values in
  // design/chat-compact-b-paper-values.md). Panel only: the comment-mode bubble keeps its own turn. While the agent works,
  // one live thread: the last 4 steps (with the agent's announcements and thoughts between them), the older ones folded into
  // « N étapes plus tôt ». Once it is done the thread goes; the answer stays, with one row of chips by type (modified files
  // first), each opening its own list.
  // Texts come from the browser's catalog (hello.strings, src/i18n-catalog.inc); the French below is the dev page's fallback.
  const L10N = { strings: null, en: false };
  const CB_FR = {
    chat_cb_earlier_one: "{0} étape plus tôt", chat_cb_earlier_other: "{0} étapes plus tôt",
    chat_cb_modified_one: "{0} fichier modifié", chat_cb_modified_other: "{0} fichiers modifiés",
    chat_cb_read_one: "{0} fichier lu", chat_cb_read_other: "{0} fichiers lus",
    chat_cb_commands_one: "{0} commande", chat_cb_commands_other: "{0} commandes",
    chat_cb_searches_one: "{0} recherche", chat_cb_searches_other: "{0} recherches",
    chat_cb_pages_one: "{0} page web consultée", chat_cb_pages_other: "{0} pages web consultées",
    chat_cb_tools_one: "{0} outil externe", chat_cb_tools_other: "{0} outils externes",
    chat_cb_failures_one: "{0} échec", chat_cb_failures_other: "{0} échecs",
    chat_cb_annotations_one: "{0} annotation", chat_cb_annotations_other: "{0} annotations",
    chat_cb_annotations_read_one: "{0} annotation lue", chat_cb_annotations_read_other: "{0} annotations lues",
    // case 15: the chip of finished annotations
    chat_cb_ann_done_one: "{0} annotation terminée",
    chat_cb_ann_done_other: "{0} annotations terminées",
    chat_cb_ann_left_one: "{0} non traitée",
    chat_cb_ann_left_other: "{0} non traitées",
    chat_cb_ann_left_alone_one: "{0} annotation non traitée",
    chat_cb_ann_left_alone_other: "{0} annotations non traitées",
    chat_cb_ann_released: "non traitée",
    chat_cb_ann_released_why: "non traitée · {0}",
    chat_cb_ann_needs: "à préciser",
    chat_cb_ann_needs_why: "à préciser · {0}",
    chat_cb_ann_dismissed: "écartée",
    chat_cb_ann_dismissed_why: "écartée · {0}",
    chat_cb_ann_released_tip: "Non traitée. Elle reste en attente et reviendra au prochain lot.",
    chat_cb_ann_released_tip_why: "Non traitée : {0}. Elle reste en attente et reviendra au prochain lot.",
    chat_cb_ann_needs_tip: "À préciser. Répondez à l’agent dans le chat pour continuer.",
    chat_cb_ann_needs_tip_why: "À préciser : {0}. Répondez à l’agent dans le chat pour continuer.",
    chat_cb_ann_dismissed_tip: "Écartée par l’agent, sans raison donnée. Annotez à nouveau l’élément si besoin.",
    chat_cb_ann_dismissed_tip_why: "Écartée par l’agent : {0}. Annotez à nouveau l’élément si besoin.",
    chat_cb_ann_no_note: "Annotation sans note",
    chat_cb_ann_failed: "non traitée · l’agent n’a pas pu terminer",
    chat_cb_ann_failed_why: "non traitée · l’agent n’a pas pu terminer : {0}",
    chat_cb_ann_failed_tip: "L’agent n’a pas pu terminer. Renvoyez votre message pour réessayer.",
    chat_cb_ann_failed_tip_why: "L’agent n’a pas pu terminer : {0}. Renvoyez votre message pour réessayer.",
    chat_cb_added_one: "{0} ligne ajoutée", chat_cb_added_other: "{0} lignes ajoutées",
    chat_cb_removed_one: "{0} retirée", chat_cb_removed_other: "{0} retirées",
    chat_cb_kept_one: "Le fichier déjà modifié est gardé.", chat_cb_kept_other: "Les {0} fichiers déjà modifiés sont gardés.",
    chat_cb_view_changes: "Voir les changements", chat_cb_undone: "Modifications annulées", chat_cb_steps: "Étapes de l'agent",
    chat_cb_failed: "échec", chat_cb_moved: "déplacé", chat_cb_on_page: "sur {0}", chat_cb_in_folder: "dans {0}",
    chat_cb_waiting: "Attend votre accord…", chat_cb_stopped_file: "Arrêté. {0} n'a pas été modifié.",
    chat_cb_refused_edit: "Modification refusée · {0}", chat_cb_refused_command: "Commande refusée · {0}", chat_cb_refused_step: "Étape refusée · {0}",
    chat_cb_refused_read: "Lecture refusée · {0}", chat_cb_refused_page: "Page web refusée · {0}", chat_cb_refused_tool: "Outil refusé · {0}",
    chat_cb_refused_move: "Déplacement refusé · {0}", chat_cb_refused_delete: "Suppression refusée · {0}",
    chat_cb_failed_edit: "N'a pas pu modifier {0}", chat_cb_failed_read: "N'a pas pu lire {0}",
    chat_cb_failed_search: "N'a pas pu chercher « {0} »", chat_cb_failed_page: "N'a pas pu ouvrir {0}", chat_cb_failed_tool: "N'a pas pu utiliser {0}",
    chat_cb_stopped_one: "{0} arrêtée", chat_cb_stopped_other: "{0} arrêtées", chat_cb_stopped_word: "arrêtée",
    chat_cb_failed_command: "Échec de {0}", chat_cb_failed_edit_tip: "Modification en échec · {0}",
    chat_cb_failed_tip_read: "Lecture en échec · {0}", chat_cb_failed_tip_command: "Commande en échec · {0}", chat_cb_failed_tip_search: "Recherche en échec · {0}",
    chat_cb_failed_tip_page: "Page web en échec · {0}", chat_cb_failed_tip_tool: "Outil en échec · {0}",
    chat_cb_failed_n_edit_one: "{0} modification en échec", chat_cb_failed_n_edit_other: "{0} modifications en échec",
    chat_cb_failed_n_read_one: "{0} lecture en échec", chat_cb_failed_n_read_other: "{0} lectures en échec",
    chat_cb_failed_n_command_one: "{0} commande en échec", chat_cb_failed_n_command_other: "{0} commandes en échec",
    chat_cb_failed_n_search_one: "{0} recherche en échec", chat_cb_failed_n_search_other: "{0} recherches en échec",
    chat_cb_failed_n_page_one: "{0} page web en échec", chat_cb_failed_n_page_other: "{0} pages web en échec",
    chat_cb_failed_n_tool_one: "{0} outil en échec", chat_cb_failed_n_tool_other: "{0} outils en échec",
    chat_cb_searched: "A cherché « {0} »", chat_cb_searching: "Cherche « {0} »…", chat_cb_fetched: "A consulté {0}", chat_cb_fetching: "Consulte {0}…",
    chat_cb_moved_to: "A déplacé {0} vers {1}", chat_cb_moving_to: "Déplace {0} vers {1}…", chat_cb_used_tool: "A utilisé {0}",
    // a thought in the thread, its duration; a preview's place; « Tout annuler » refused (whole sentences, one / several files)
    chat_cb_thinking: "Réfléchit…", chat_cb_thought: "A réfléchi {0}",
    chat_cb_dur_s: "{0} s", chat_cb_dur_min: "{0} min", chat_cb_dur_min_s: "{0} min {1} s", chat_cb_line: "ligne {0}",
    chat_cb_conflict_one: "Rien n'a été annulé : {0} a changé depuis. Aucun fichier n'a été écrasé.",
    chat_cb_conflict_other: "Rien n'a été annulé : {0} ont changé depuis. Aucun fichier n'a été écrasé.",
    // the rest of compact B's own words (Val's go, 15 Dec 2026): steps, timer, announcements, turn end, plan, copy
    chat_cb_did_read: "A lu {0}",
    chat_cb_doing_read: "Lit {0}…",
    chat_cb_did_edit: "A modifié {0}",
    chat_cb_doing_edit: "Modifie {0}…",
    chat_cb_did_delete: "A supprimé {0}",
    chat_cb_doing_delete: "Supprime {0}…",
    chat_cb_did_move: "A déplacé {0}",
    chat_cb_doing_move: "Déplace {0}…",
    chat_cb_did_search: "A cherché {0}",
    chat_cb_doing_search: "Cherche {0}…",
    chat_cb_did_search_project: "A cherché dans le projet",
    chat_cb_doing_search_project: "Cherche dans le projet…",
    chat_cb_did_run: "A lancé {0}",
    chat_cb_doing_run: "Lance {0}…",
    chat_cb_did_run_any: "A lancé une commande",
    chat_cb_doing_run_any: "Lance une commande…",
    chat_cb_did_fetch_any: "A consulté une page",
    chat_cb_doing_fetch_any: "Consulte une page…",
    chat_cb_using_tool: "Utilise l'outil « {0} »…",
    chat_cb_used_one_mcp: "A utilisé 1 outil MCP",
    chat_cb_thought_plain: "A réfléchi",
    chat_cb_step: "Étape",
    chat_cb_waiting_plain: "Attend votre accord",
    chat_cb_working: "Travaille…",
    chat_cb_step_failed_said: "Étape en échec : {0}. L'agent n'a pas donné de raison. Pour relancer, renvoyez votre message.",
    chat_cb_step_failed_said_reason: "Étape en échec : {0}. {1}. Pour relancer, renvoyez votre message.",
    chat_cb_undone_said: "Modifications annulées.",
    chat_cb_not_undone_said: "Rien n'a été annulé.",
    chat_cb_undo_failed: "Impossible d'annuler les changements. Vérifiez les fichiers concernés.",
    chat_cb_undo_failed_reason: "Impossible d'annuler les changements : {0}. Vérifiez les fichiers concernés.",
    chat_cb_preview_label: "Aperçu du changement dans {0}",
    chat_cb_end_stopped: "Arrêté.",
    chat_cb_end_refusal: "L'agent a refusé de continuer cette demande.",
    chat_cb_end_max_tokens: "La réponse a atteint sa longueur maximale. Demandez la suite pour continuer.",
    chat_cb_done_said: "Terminé.",
    chat_cb_done_files_said_one: "Terminé. {0} fichier modifié.",
    chat_cb_done_files_said_other: "Terminé. {0} fichiers modifiés.",
    chat_cb_plan_proposed_one: "Plan proposé · {0} étape",
    chat_cb_plan_proposed_other: "Plan proposé · {0} étapes",
    chat_cb_plan_progress: "Plan · {0} sur {1}",
    chat_cb_plan_said_one: "Plan proposé, {0} étape.",
    chat_cb_plan_said_other: "Plan proposé, {0} étapes.",
    chat_cb_plan_item_done: "(fait)",
    chat_cb_plan_item_running: "(en cours)",
    chat_cb_plan_run: "Lancer le plan",
    chat_cb_plan_edit: "Modifier",
    chat_cb_copy: "Copier",
    chat_cb_copied: "Copié",
    chat_cb_copied_said: "Copié.",
    // the changes view (« Voir les changements »), Val's go 15 Dec 2026
    chat_cb_view_title: "Changements",
    chat_cb_view_back: "Retour au fil",
    chat_cb_view_said_one: "Changements : {0} fichier. Échap pour revenir au fil.",
    chat_cb_view_said_other: "Changements : {0} fichiers. Échap pour revenir au fil.",
    chat_cb_view_files_one: "{0} fichier",
    chat_cb_view_files_other: "{0} fichiers",
    chat_cb_view_lines_added_one: "{0} ligne ajoutée",
    chat_cb_view_lines_added_other: "{0} lignes ajoutées",
    chat_cb_view_lines_removed_one: "{0} ligne retirée",
    chat_cb_view_lines_removed_other: "{0} lignes retirées",
    chat_cb_view_file_added_one: "{0} ajoutée",
    chat_cb_view_file_added_other: "{0} ajoutées",
    chat_cb_view_file_removed_one: "{0} retirée",
    chat_cb_view_file_removed_other: "{0} retirées",
    chat_cb_view_undo_all: "Tout annuler",
    chat_cb_view_files_label: "Fichiers modifiés",
    chat_cb_view_go_to: "Aller à {0}",
    chat_cb_view_loading: "Aperçu en cours de chargement…",
    chat_cb_view_no_preview: "Aperçu indisponible pour l'instant. Patientez ou affichez le fichier dans son dossier.",
    chat_cb_why_access: "Accès refusé",
    chat_cb_why_access_windows: "Accès refusé par Windows",
    chat_cb_why_not_found: "Introuvable",
    chat_cb_why_timeout: "Délai dépassé",
    chat_cb_why_exit: "La commande s'est arrêtée (code {0})",
    chat_cb_why_none: "Raison non transmise",
    chat_cb_state_access: "accès refusé",
    chat_cb_state_not_found: "introuvable",
    chat_cb_state_timeout: "délai dépassé",
    chat_cb_state_exit: "code {0}",
    chat_cb_view_open_file: "Afficher dans le dossier", chat_cb_view_open_file_label: "Afficher dans le dossier : {0}", chat_cb_view_file_deleted: "Fichier supprimé",
    chat_cb_view_no_preview_type: "Pas d'aperçu pour les fichiers {0}. Affichez ce fichier dans son dossier.",
    chat_cb_view_copy_diff: "Copier le diff de {0}",
    chat_cb_view_diff_label: "Différences dans {0}",
    chat_cb_view_line_added: "ajouté :",
    chat_cb_view_line_removed: "retiré :",
    chat_cb_view_show_unchanged_one: "Afficher {0} ligne inchangée",
    chat_cb_view_show_unchanged_other: "Afficher {0} lignes inchangées",
    chat_cb_view_unchanged_one: "{0} ligne inchangée",
    chat_cb_view_unchanged_other: "{0} lignes inchangées",
    chat_cb_view_shown_said_one: "{0} ligne affichée.",
    chat_cb_view_shown_said_other: "{0} lignes affichées.",
    chat_cb_view_truncated: "… aperçu tronqué",
    chat_cb_tag_new: "nouveau",
    chat_cb_tag_deleted: "supprimé",
    // the header's memory gauge (track A)
    chat_cb_gauge_name: "Mémoire du chat · {0} %", chat_cb_gauge_detail: "{0} / {1} · se résume à 100 %", chat_cb_gauge_full: "{0} / {1} · résumé en cours",
    chat_cb_gauge_label_detail: "Mémoire du chat : {0} %, {1} tokens sur {2}. Se résume à 100 %.", chat_cb_gauge_label_full: "Mémoire du chat : {0} %, {1} tokens sur {2}. Résumé en cours.",
    chat_cb_gauge_warn: "Mémoire du chat presque pleine : elle se résumera bientôt.",
    // quality pass of 16 Dec, zone Chat (the catalog's French; tests/chat-panel/qc_chat.py checks they match)
    chat_err_image_heavy: "Image trop lourde : 9 Mo au plus. Choisissez une image plus légère.",
    agents_action_update: "Mettre à jour",
    chat_copy_failed_said: "Copie impossible : une autre application utilise le presse-papiers. Réessayez.",
    ton_agent_row_cancel: "Annuler",
    chat_new_message: "Nouveau message",
    chat_busy_title: "{0} travaille encore",
    chat_busy_new: "Ouvrir un nouveau chat arrête son travail.",
    chat_busy_open: "Ouvrir « {0} » arrête son travail.",
    chat_busy_kept: "Cette conversation reste dans l’historique.",
    chat_busy_kept_one: "Cette conversation reste dans l’historique, avec le fichier déjà modifié.",
    chat_busy_kept_other: "Cette conversation reste dans l’historique, avec les {0} fichiers déjà modifiés.",
    chat_busy_queue_one: "La suite en file ne sera pas envoyée.",
    chat_busy_queue_other: "Les {0} suites en file ne seront pas envoyées.",
    chat_busy_keep: "Continuer ici",
    chat_busy_stop: "Arrêter et ouvrir",
    chat_edit_switch_one: "Renvoyer fait aussi revenir {0} comme avant ce message. Les changements faits après seront perdus, sans retour possible.",
    chat_edit_switch_other: "Renvoyer fait aussi revenir {0} comme avant ce message. Les changements faits après seront perdus, sans retour possible.",
    chat_edit_files_one: "{0} fichier",
    chat_edit_files_other: "{0} fichiers",
    chat_edit_go_back: "Revenir et renvoyer",
    chat_edit_resend: "Renvoyer",
    chat_edit_cancel: "Annuler",
    chat_edit_retry: "Réessayer",
    chat_edit_fail_locked: "Rien n’est revenu : {0} est ouvert dans un autre programme ou protégé contre l’écriture. Fermez-le, puis réessayez. Votre message n’est pas parti.",
    chat_edit_fail_conflict: "Ces fichiers ont changé depuis : {0}. Rien n’est revenu. Coupez l’interrupteur pour renvoyer sans revenir.",
    chat_edit_fail_gone: "Ce point de reprise n’existe plus. Coupez l’interrupteur pour renvoyer sans revenir.",
    chat_edit_fail_misc: "Rien n’est revenu. Réessayez, ou coupez l’interrupteur pour renvoyer sans revenir. Votre message n’est pas parti.",
    chat_edit_fail_busy: "L’agent travaille encore : attendez la fin de sa réponse, puis réessayez. Votre message n’est pas parti.",
    chat_edit_fail_damaged: "Rien n’est revenu : la copie gardée de ce tour est abîmée. Coupez l’interrupteur pour renvoyer sans revenir.",
    chat_edit_fail_store_busy: "Rien n’est revenu : un autre chat utilise les copies de ce dossier. Réessayez dans un instant. Votre message n’est pas parti.",
    chat_edit_fail_store: "Rien n’est revenu : les copies de Browser n’ont pas pu être lues ou écrites. Réessayez ; si ça recommence, redémarrez Browser. Votre message n’est pas parti.",
    chat_edit_not_sent: "Votre message n’est pas parti.",
    chat_edit_remove_image: "Retirer l’image",
    chat_edit_remove: "Retirer {0}",
    chat_rw_go: "Revenir",
    chat_rw_label: "Revenir avant ce message",
    chat_rw_title: "Revenir avant ce message ?",
    chat_rw_files_one: "{0} fichier reviendra comme avant : {1}.",
    chat_rw_files_other: "{0} fichiers reviendront comme avant : {1}.",
    chat_rw_more_one: "et {0} autre",
    chat_rw_more_other: "et {0} autres",
    chat_rw_turns_one: "Les changements du tour suivant seront perdus, sans retour possible.",
    chat_rw_turns_other: "Les changements des {0} tours suivants seront perdus, sans retour possible.",
    chat_rw_nothing: "Aucun fichier n’a changé depuis ce message.",
    chat_rw_done_one: "{0} fichier revenu comme avant ce message",
    chat_rw_done_other: "{0} fichiers revenus comme avant ce message",
    chat_rw_done_none: "Revenu avant ce message",
    chat_rw_undone: "Revenu en arrière",
    chat_rw_fail_locked: "Rien n’est revenu : {0} est ouvert dans un autre programme ou protégé contre l’écriture. Fermez-le, puis réessayez.",
    chat_rw_fail_conflict: "Ces fichiers ont changé depuis : {0}. Rien n’est revenu.",
    chat_rw_fail_gone: "Ce point de reprise n’existe plus. Rien n’est revenu.",
    chat_rw_fail_misc: "Rien n’est revenu. Réessayez.",
    chat_rw_fail_damaged: "Rien n’est revenu : la copie gardée de ce tour est abîmée. Demandez à l’agent de revenir en arrière.",
    chat_rw_fail_store_busy: "Rien n’est revenu : un autre chat utilise les copies de ce dossier. Réessayez dans un instant.",
    chat_rw_fail_store: "Rien n’est revenu : les copies de Browser n’ont pas pu être lues ou écrites. Réessayez ; si ça recommence, redémarrez Browser.",
    chat_rw_fail_busy: "L’agent travaille encore : attendez la fin de sa réponse, puis réessayez.",
    chat_hist_limit: "Browser garde vos {0} dernières conversations, tous sites confondus. Au-delà, les plus anciennes sont effacées.",
    chat_hist_limit_count: "{0} conversations sur {1}",
    chat_hist_limit_near: "{0}, tous sites confondus. La prochaine effacée sera « {1} » ({2}, {3}). Pour la garder, ouvrez‑la et envoyez‑lui un message : elle redevient récente.",
    chat_hist_open: "Ouvrir « {0} »",
    chat_busy_finished: "L’agent a terminé.",
    chat_cb_ann_gone: "Cet élément n’est plus sur la page.",
    chat_cb_ann_other_page: "Cet élément est sur une autre page : {0}",
    chat_mode_edits: "Modifier seul",
    chat_mode_edits_desc: "Modifie les fichiers sans demander.",
    chat_mode_auto: "Automatique",
    chat_mode_auto_desc: "{0} décide seul des autorisations.",
    chat_mode_ask: "Demander",
    chat_mode_ask_desc: "Propose chaque modification.",
    chat_mode_plan: "Planifier",
    chat_mode_plan_desc: "Propose un plan, ne touche à aucun fichier.",
  };
  function tr(id, ...args) {
    const s = (L10N.strings && typeof L10N.strings[id] === "string" && L10N.strings[id]) || CB_FR[id] || "";
    return s.replace(/\{(\d)\}/g, (_, i) => String(args[+i] == null ? "" : args[+i]));
  }
  // cas 7: big numbers keep a non-breaking space (« +1 248 »); counts in the words too
  const cbNum = (n) => (L10N.en ? Number(n).toLocaleString("en-US") : Number(n).toLocaleString("fr-FR").replace(/[ \s]/g, " "));
  const trp = (id, n) => tr(id + ((L10N.en ? n === 1 : n === 0 || n === 1) ? "_one" : "_other"), cbNum(n));
  // A reason (the agent's or the host's) said or shown inside a sentence of ours: never markup (tags dropped; it is set as text
  // anyway), one line, at most 120 characters, its own final mark dropped and its first letter lowered (the sentence has its own)
  function cbReason(s, keepCase) {
    let t = String(s || "").replace(/<[^>]*>/g, " ").replace(/\s+/g, " ").trim().replace(/[.!?…:;,\s]+$/, "");
    if (t.length > 120) t = t.slice(0, 119).replace(/\s+\S*$/, "") + "…";
    return keepCase ? t : cbLowerFirst(t);
  }
  // a failed step's reason as the host sends it: the cleaned message (`reason`, at most 120 characters, its case kept) and its
  // kind (`reasonKind`: access, notFound, timeout, exit with `reasonCode`) — the kind may come alone (its text held a path)
  const WHY_KINDS = ["access", "accessWindows", "notFound", "timeout", "exit"];
  function takeWhy(x, m) {
    if (isStr(m.reason, 4000)) x.reason = cbReason(m.reason, true);
    if (WHY_KINDS.includes(m.reasonKind)) { x.reasonKind = m.reasonKind; x.reasonCode = Number.isInteger(m.reasonCode) && m.reasonCode >= 0 && m.reasonCode < 100000 ? m.reasonCode : null; }
  }
  // its short reason (Designer): the kind in our words, else the cleaned message as it is, else "" (none)
  function cbWhy(x) {
    const k = x.reasonKind;
    if (k === "accessWindows") return tr("chat_cb_why_access_windows");   // Windows' own words only
    if (k === "access") return tr("chat_cb_why_access");
    if (k === "notFound") return tr("chat_cb_why_not_found");
    if (k === "timeout") return tr("chat_cb_why_timeout");
    if (k === "exit" && x.reasonCode != null) return tr("chat_cb_why_exit", x.reasonCode);
    return x.reason || "";
  }
  // a list's state column: the kind in a word or two, else « échec »
  function cbStateWord(r) {
    const k = r.reasonKind;
    return k === "access" || k === "accessWindows" ? tr("chat_cb_state_access") : k === "notFound" ? tr("chat_cb_state_not_found") : k === "timeout" ? tr("chat_cb_state_timeout")
      : k === "exit" && r.reasonCode != null ? tr("chat_cb_state_exit", r.reasonCode) : tr("chat_cb_failed");
  }
  // inside a sentence of ours: its first letter lowered when it starts a sentence of its own (« Permission… » → « permission… »)
  function cbLowerFirst(t) { return t && /^[A-ZÀ-Ý][a-zà-ÿ'’ ]/.test(t) ? t[0].toLowerCase() + t.slice(1) : t; }
  const trn = (id, n) => tr(id + ((L10N.en ? n === 1 : n === 0 || n === 1) ? "_one" : "_other"), n);   // the plain number, as plural() writes it
  // a duration in the catalog's words (« 6 s », « 1 min 12 s »; English « 6s », « 1m 12s »)
  function cbDur(ms) {
    const s = Math.max(0, Math.round(ms / 1000));
    if (s < 60) return tr("chat_cb_dur_s", s);
    const m = Math.floor(s / 60), r = s % 60;
    return r ? tr("chat_cb_dur_min_s", m, r) : tr("chat_cb_dur_min", m);
  }
  const CB_WINDOW = 4;          // tool steps kept in the live thread
  const CB_EASE = "cubic-bezier(0.23, 1, 0.32, 1)";   // --ease-out
  // FLIP (transform only): where the nodes are before a change, then each slides from there to its new place.
  // Interruptible: the first positions include a running slide, which is cancelled before the new one starts.
  const cbAnims = new WeakMap();
  function flipFirst(nodes) {
    const m = new Map();
    if (S.replay || isReduced()) return m;
    for (const n of nodes) if (n && n.isConnected && !n.hidden) m.set(n, n.getBoundingClientRect().top);
    return m;
  }
  // `follow`: [ghost, anchor] pairs — a leaving ghost moves with what sits above it (glued to the end, the content comes
  // down: the list sinks with it while it fades, clipped at the thread's edge, instead of lying under the text that slides)
  function flipPlay(first, ms, follow) {
    if (!first.size) return;
    for (const n of first.keys()) { const a = cbAnims.get(n); if (a) { a.cancel(); cbAnims.delete(n); } }
    const moves = [];
    for (const [n, top] of first) if (n.isConnected && !n.hidden) moves.push([n, top - n.getBoundingClientRect().top]);
    // added to what the node already does (an entrance's rise keeps its own offset: replacing it made the row jump)
    for (const [n, d] of moves) if (Math.abs(d) >= 0.5 && n.animate) cbAnims.set(n, n.animate([{ transform: "translateY(" + d + "px)" }, { transform: "translateY(0)" }], { duration: ms || 220, easing: CB_EASE, composite: "add" }));
    for (const [g, anchor] of follow || []) {
      const m = g && g.isConnected && g.animate && moves.find((x) => x[0] === anchor);
      if (m && Math.abs(m[1]) >= 0.5) g.animate([{ transform: "translateY(0)" }, { transform: "translateY(" + -m[1] + "px)" }], { duration: ms || 220, easing: CB_EASE, fill: "forwards", composite: "add" });
    }
  }
  // The nodes that may move when a turn changes height: the thread's items before and after it (on screen only), the
  // turn's own children (never the turn itself: a node and its parent never slide together) and the thread's rows.
  function flipScope(t, extra) {
    const out = [];
    if (S.replay || isReduced()) return out;
    const top = scroller.getBoundingClientRect(), lo = top.top - top.height - 400, hi = top.bottom + top.height + 400;   // what may come into view
    for (let n = log.lastElementChild; n; n = n.previousElementSibling) {   // from the end: stop at the first one above the view
      if (n === t.el) continue;
      const r = n.getBoundingClientRect();
      if (r.bottom < lo) break;
      if (r.top <= hi) out.push(n);
    }
    for (const n of t.el.children) if (n !== t.cbt.el && !n.classList.contains("cb-ghost")) out.push(n);
    if (extra) out.push(...extra);
    return out;
  }
  // stay glued to the end at once (not at the next frame) so the slides start from the final scroll
  function pinNow() { if (S.atBottom) scroller.scrollTop = logEnd(); }
  // a node leaves: it stays where it was on screen and fades; the rest slides into its place. Its ghost lives in a layer of
  // its own over the thread (`.cb-ghosts`), OUT of the scrolled content: left in it (absolute), it kept the content as tall
  // as before, the scroll could not follow the change, and its removal 150 ms later made the browser clamp the scroll — the
  // whole thread jumped by its height in one frame (Val's trial, closing a chip's list). Caught where it is, mid-entrance too
  // (its current opacity and place, never its end state).
  const cbGhostLayer = h("div", { class: "cb-ghosts", "aria-hidden": "true" });
  body.appendChild(cbGhostLayer);
  function ghostOut(node, host, ms) {
    if (!node || !node.isConnected) return;
    if (S.replay || isReduced() || !node.animate || node.hidden) { node.remove(); return; }
    const br = body.getBoundingClientRect(), r = node.getBoundingClientRect(), op = parseFloat(getComputedStyle(node).opacity) || 0;
    for (const a of node.getAnimations ? node.getAnimations() : []) a.cancel();
    const fa = cbAnims.get(node); if (fa) { fa.cancel(); cbAnims.delete(node); }
    node.classList.remove("cb-in", "enter", "cb-fade"); node.classList.add("cb-ghost");
    node.setAttribute("aria-hidden", "true"); node.inert = true;
    node.style.cssText += ";position:absolute;margin:0;left:" + (r.left - br.left) + "px;top:" + (r.top - br.top) + "px;width:" + r.width + "px;opacity:" + op + ";pointer-events:none";
    cbGhostLayer.appendChild(node);
    if (op <= 0.01) { node.remove(); return null; }
    const a = node.animate([{ opacity: op }, { opacity: 0 }], { duration: (ms || 150) * Math.max(0.3, op), easing: "ease-out", fill: "forwards" });
    a.onfinish = a.oncancel = () => node.remove();
    return node;
  }
  const enterNode = (n) => { if (!S.replay) n.classList.add("enter"); return n; };
  // `.log > *` has paint containment once a turn is no longer live: a fading ghost, or a slide from outside the turn's new
  // box, would be cut. The turn stays « live » while it moves.
  function holdLive(t, ms) {
    if (S.replay) return;
    t.el.classList.add("live");
    clearTimeout(t.liveTimer);
    t.liveTimer = setTimeout(() => { if (!t.running) t.el.classList.remove("live"); }, ms || 360);
  }

  // ---- cas 7 · a file name is cut in the middle, never at the end: its start and its extension stay (« CheckoutShipp…
  // Validation.module.css »), the +/− are never cut. Measured with the page's own font (canvas), one row at a time.
  let cbCanvas = null;
  function cbMeasure(text, font) {
    if (!cbCanvas) cbCanvas = document.createElement("canvas").getContext("2d");
    cbCanvas.font = font;
    return cbCanvas.measureText(text).width;
  }
  function midCut(name, room, font, plain) {   // plain: no extension to keep (a path of an address)
    if (room <= 0 || cbMeasure(name, font) <= room) return name;
    const dot = plain ? -1 : name.lastIndexOf(".");
    const tailMin = dot > 0 ? name.length - dot : Math.min(6, name.length);
    let lo = 1, hi = name.length - 1, best = name.slice(0, 1) + "…" + name.slice(-tailMin);
    while (lo <= hi) {   // the most characters that fit, split about 1/3 before « … » and 2/3 after (the extension side)
      const keep = (lo + hi) >> 1;
      const tail = Math.max(tailMin, Math.ceil(keep * 0.55)), head = Math.max(1, keep - tail);
      const s = name.slice(0, head) + "…" + name.slice(name.length - tail);
      if (head + tail < name.length && cbMeasure(s, font) <= room) { best = s; lo = keep + 1; } else hi = keep - 1;
    }
    return best;
  }
  // A cut name is read whole by a screen reader (quality check, Val's go 15 Dec 2026). Inside the name: the cut text, hidden
  // from it, then an empty inline `.cb-sr` (1 px, clipped, its 1 px given back) that says the whole name through its
  // ::before (attr data-sr). No text is added (the name's textContent is the cut text, as drawn), nothing moves, never both
  // (cut + whole), inline: heard in the row's sentence, no break, no added space. Made again with every cut: a recut
  // (ResizeObserver, faces, resize), a row drawn in a new state.
  function cbSrCut(nameEl, cut, full) {
    const shown = h("span", { "aria-hidden": "true" }), sr = h("span", { class: "cb-sr" });
    shown.textContent = cut; sr.dataset.sr = full;
    nameEl.textContent = ""; nameEl.append(shown, sr);
  }
  // `nameEl` holds the full name in data-full; it shrinks to what its row leaves it (the row's other parts never shrink)
  function cbFit(nameEl) {
    const full = nameEl.dataset.full;
    if (full == null || !nameEl.isConnected) return;
    nameEl.textContent = full;   // measured as it is drawn: the whole name
    const box = nameEl.closest(".cb-fitbox") || nameEl.parentNode;
    const over = box.scrollWidth - box.clientWidth;
    if (over <= 0.5) { nameEl.classList.remove("cb-cut"); return; }
    const cs = getComputedStyle(nameEl);
    const room = nameEl.getBoundingClientRect().width - over - 1;
    const cut = midCut(full, room, cs.fontWeight + " " + cs.fontSize + " " + cs.fontFamily);
    nameEl.classList.toggle("cb-cut", cut !== full);
    if (cut !== full) cbSrCut(nameEl, cut, full); else nameEl.textContent = full;
  }
  // A cut is right only for the width it was made for. It was made once, when the row was drawn: the thread's scrollbar
  // appearing a moment later (8 px), a narrower panel or another zoom left the row too long — its « +14 −11 » clipped by the
  // row's own ellipsis (8 px on the server's trial, depending on when the scrollbar came). Each row (or list) is watched:
  // when its width changes the cut is made again, before that image is drawn (no re-flow seen); also when a face arrives.
  const fitRO = window.ResizeObserver ? new ResizeObserver((list) => {
    for (const e of list) {
      const w = Math.round(e.contentRect.width * 4) / 4;
      if (e.target.__fitW === w) continue;
      e.target.__fitW = w;
      if (e.target.isConnected) for (const n of e.target.querySelectorAll("[data-full]")) cbFit(n);
    }
  }) : null;
  const cbFitAll = (root) => {
    for (const n of root.querySelectorAll("[data-full]")) cbFit(n);
    if (fitRO && !root.__fitWatched) { root.__fitWatched = true; root.__fitW = Math.round(root.getBoundingClientRect().width * 4) / 4; fitRO.observe(root); }
  };
  try { document.fonts.addEventListener("loadingdone", () => { for (const n of document.querySelectorAll("[data-full]")) cbFit(n); }); } catch (e) { /* no FontFaceSet */ }
  window.addEventListener("resize", () => { for (const n of log.querySelectorAll(".turn.live [data-full], .cb-list [data-full]")) cbFit(n); });
  const pathLines = (p) => { const d = dirOf(p); return d ? d + "/\n" + baseName(p) : p; };
  const nameSpan = (full, shown) => { const s = h("span", { class: "cb-nm" }); s.dataset.full = shown || full; s.textContent = shown || full; return s; };

  // ---- cas 2 · the chips' hover bubble — Browser's tooltip C5 (« Libellé seul »): #171717, 28 px, padding 8, radius 6,
  // 14/20 #FFFFFFE6, 1 px #FFFFFF14, no shadow, centred 4 px under its target (above it when there is no room under), never
  // cut at the sides (8 px). After 600 ms of hover, at once on keyboard focus; 120 ms fade, none in reduced motion; goes on
  // leave, blur, click and Échap. Also the whole text of a cut row (cas 1b, 1c, 7).
  const cbTipEl = h("div", { class: "cb-tipf", id: "cb-tip", role: "tooltip", hidden: true });
  let cbTipFor = null, cbTipTimer = 0;
  function cbTipPlace(el) {
    const ar = app.getBoundingClientRect(), r = el.getBoundingClientRect();
    const tw = cbTipEl.offsetWidth, th = cbTipEl.offsetHeight, W = app.clientWidth, H = app.clientHeight;
    const ox = ar.left + app.clientLeft, oy = ar.top + app.clientTop;   // its place counts from the chat's inner edge (inside its 1 px line): centred to the pixel
    let x = r.left - ox + r.width / 2 - tw / 2;
    x = Math.max(8, Math.min(x, W - 8 - tw));
    let y = r.bottom - oy + 4;
    if ((el._cbAbove && el._cbAbove() && r.top - oy - 4 - th >= 8) || y + th > H - 8) y = r.top - oy - 4 - th;   // a refused copy's bubble: above its button (Designer, 17 Dec)
    cbTipEl.style.left = Math.round(x) + "px"; cbTipEl.style.top = Math.round(y) + "px";
  }
  function cbTipShow(el, now) {
    clearTimeout(cbTipTimer);
    const text = el._cbTip ? el._cbTip() : "";
    if (!text) { cbTipHide(); return; }
    const go = () => {
      cbTipFor = el;
      if (cbTipEl.parentNode !== app) app.appendChild(cbTipEl);
      cbTipEl.textContent = text; cbTipEl.hidden = false;
      cbTipEl.classList.remove("on"); cbTipPlace(el); void cbTipEl.offsetWidth; cbTipEl.classList.add("on");
    };
    if (now || isReduced()) go(); else cbTipTimer = setTimeout(go, 600);
  }
  function cbTipHide() { clearTimeout(cbTipTimer); cbTipTimer = 0; cbTipFor = null; cbTipEl.classList.remove("on"); cbTipEl.hidden = true; }
  function cbTipBind(el, text) {
    el._cbTip = text;
    el.addEventListener("pointerenter", (e) => { if (e.pointerType !== "touch") cbTipShow(el, false); });
    el.addEventListener("pointerleave", () => { if ((cbTipFor === el || cbTipTimer) && !(el._cbHold && el._cbHold())) cbTipHide(); });   // a refused copy's bubble holds 4 s
    el.addEventListener("pointerdown", cbTipHide);
    el.addEventListener("click", cbTipHide);
    el.addEventListener("focus", () => { if (el.matches(":focus-visible")) cbTipShow(el, true); });
    el.addEventListener("blur", () => { if ((cbTipFor === el || cbTipTimer) && !(el._cbHold && el._cbHold())) cbTipHide(); });
    el.addEventListener("keydown", (e) => { if (e.key === "Escape" && (cbTipFor === el || cbTipTimer)) { e.stopPropagation(); e.preventDefault(); cbTipHide(); } });
  }
  window.addEventListener("blur", cbTipHide);
  scroller.addEventListener("scroll", () => { if (cbTipFor) cbTipHide(); }, { passive: true });
  // Échap hides a bubble that is up, and only that (the list stays open, the chat stays open)
  window.addEventListener("keydown", (e) => { if (e.key === "Escape" && (cbTipFor || cbTipTimer)) { e.stopPropagation(); e.preventDefault(); cbTipHide(); } }, true);
  // the whole text of a row only when the row is cut
  const cutText = (el, full) => () => (el.querySelector(".cb-cut") || el.scrollWidth - el.clientWidth > 0.5 || Array.from(el.querySelectorAll(".cb-cutend")).some((n) => n.scrollWidth - n.clientWidth > 0.5) ? full : "");

  // ---- the words of a step (panel). The thread's verbs as before (stepLabel), with what the host now tells (contract B
  // 1.11 `args`): the text searched (cas 3, « A cherché « margin: 16px » »), the page visited (cas 10, « A consulté
  // developer.mozilla.org »), a move (« A déplacé Address.tsx vers forms/ »), a finished tool by its name (« A utilisé
  // Capturer la page »). The file name is its own part (`name`), cut in the middle when the row is short.
  const domainOf = (url) => { try { return new URL(url).hostname.replace(/^www\./, ""); } catch (e) { return ""; } };
  const dirOf = (p) => { const parts = String(p || "").split(/[\\/]/).filter(Boolean); parts.pop(); return parts.join("/"); };
  const lastDir = (p) => { const d = dirOf(p).split("/").filter(Boolean).pop(); return d ? d + "/" : ""; };
  function cbStepWords(x, running) {
    const a = x.args || {};
    if (x.kind === "search" && a.pattern) return { text: tr(running ? "chat_cb_searching" : "chat_cb_searched", a.pattern) };
    if (x.kind === "fetch" && a.url && domainOf(a.url)) return { text: tr(running ? "chat_cb_fetching" : "chat_cb_fetched", domainOf(a.url)) };
    const paths = (x.locations || []).map((l) => l && l.path).filter((p) => typeof p === "string" && p);
    if (x.kind === "move" && paths.length >= 2) {
      const tpl = tr(running ? "chat_cb_moving_to" : "chat_cb_moved_to", "\u0001", lastDir(paths[1]) || paths[1]);
      const at = tpl.indexOf("\u0001");
      return { before: tpl.slice(0, at), name: baseName(paths[0]), after: tpl.slice(at + 1) };
    }
    if (!running && TOOL_RE.test(String(x.title || "").replace(/[`"]/g, "").trim()) && !x.summary) {
      const t = parseTool(String(x.title).replace(/[`"]/g, "").trim());
      return { text: tr("chat_cb_used_tool", toolLabel(t.tool, t.server)) };
    }
    const text = cbStepTitle(x);
    const file = paths[0] && !x.summary ? baseName(paths[0]) : "";
    const at = file ? text.lastIndexOf(file) : -1;
    return at >= 0 ? { before: text.slice(0, at), name: file, after: text.slice(at + file.length) } : { text };
  }
  // cas 5 · a step refused by the user: a grey row « Modification refusée · Checkout.tsx » (never in the chips). Cas 13 · 3
  // and 4: the word of its kind — « Commande refusée · npm run build » (the whole command), « Lecture refusée · notes.md »,
  // « Page web refusée · web.dev », « Outil refusé · Capturer la page », « Déplacement refusé · … », « Suppression refusée
  // · … »; any other kind « Étape refusée · » and the step's title.
  const fileWords = (id, name) => { const tpl = tr(id, "\u0001"), at = tpl.indexOf("\u0001"); return { before: tpl.slice(0, at), name, after: tpl.slice(at + 1) }; };
  function cbRefusedWords(x) {
    const paths = (x.locations || []).map((l) => l && l.path).filter((p) => typeof p === "string" && p);
    const a = x.args || {}, raw = String(x.title || "").replace(/[`"]/g, "").trim();
    if (x.kind === "execute") return { text: tr("chat_cb_refused_command", a.command || raw) };
    if (x.kind === "fetch" && a.url && domainOf(a.url)) return { text: tr("chat_cb_refused_page", domainOf(a.url)) };
    if (TOOL_RE.test(raw)) { const t = parseTool(raw); return { text: tr("chat_cb_refused_tool", toolLabel(t.tool, t.server)) }; }
    if (paths[0]) {
      const id = { edit: "chat_cb_refused_edit", read: "chat_cb_refused_read", move: "chat_cb_refused_move", delete: "chat_cb_refused_delete" }[x.kind];
      if (id) return fileWords(id, baseName(paths[0]));
    }
    return { text: tr("chat_cb_refused_step", humanizeTools(raw) || cbStepLabel(x, false)) };   // the step's title
  }
  // cas 13 · 1 and 2: a failed change or read says it in its words — « N'a pas pu modifier Checkout.tsx », « N'a pas pu
  // lire config.json » (no « (échec) » after them, no +/−); another kind (not drawn) keeps its words and « (échec) »
  // cas 14: what did not happen — « N'a pas pu chercher « (max-width » », « N'a pas pu ouvrir web.dev/learn/css »,
  // « N'a pas pu utiliser Capturer la page »; a command that ran, then failed — « Échec de npm run build »
  const shownUrl = (u) => String(u || "").replace(/^https?:\/\/(www\.)?/i, "").replace(/\/$/, "");
  function cbFailedWords(x) {
    const paths = (x.locations || []).map((l) => l && l.path).filter((p) => typeof p === "string" && p);
    const a = x.args || {}, raw = String(x.title || "").replace(/[`"]/g, "").trim();
    const id = paths[0] && { edit: "chat_cb_failed_edit", read: "chat_cb_failed_read" }[x.kind];
    if (id) return Object.assign(fileWords(id, baseName(paths[0])), { said: true });
    if (x.kind === "search" && a.pattern) return { text: tr("chat_cb_failed_search", a.pattern), said: true };
    if (x.kind === "fetch" && a.url && domainOf(a.url)) return { text: tr("chat_cb_failed_page", shownUrl(a.url)), said: true };
    if (x.kind === "execute" && (a.command || raw)) return { text: tr("chat_cb_failed_command", a.command || raw), said: true };
    if (TOOL_RE.test(raw)) { const t = parseTool(raw); return { text: tr("chat_cb_failed_tool", toolLabel(t.tool, t.server)), said: true }; }
    return cbStepWords(x, false);   // not drawn: another kind keeps its words and « (échec) »
  }
  // cas 13: a failed row's mark in its list — a red cross and « échec », 64 px, at the right (the +/− columns' place)
  const failState = (r) => h("span", { class: "cb-state cb-fstate" }, icon("x"), h("span", { text: r ? cbStateWord(r) : tr("chat_cb_failed") }));
  // a command cut by « Arrêter »: a still square (the cross's 12 px slot) and « arrêtée », white 50 % (Designer, 15 Dec 2026)
  const stopState = () => h("span", { class: "cb-state cb-fstate cb-sstate" }, h("i", { class: "cb-sq" }), h("span", { text: tr("chat_cb_stopped_word") }));
  const cbDiffOf = (x) => {
    const p = wantOf(x), d = (p && p.diff) || (x.diff && typeof x.diff === "object" ? x.diff : null);
    return { plus: d && d.added > 0 ? d.added | 0 : 0, minus: d && d.removed > 0 ? d.removed | 0 : 0 };
  };

  // A row of the live thread. Paper: a 12 × 18 marker on the canvas colour (it hides the rail behind it), 8 px, the words
  // 13/18 — done #FFFFFF80 with its check at 50 %, running #FFFFFFCC with the ring, an announcement #FFFFFFB3 after a 5 px
  // dot #FFFFFF4D (3 lines at most, cas 7), waiting #A6A6A6 with a still clock and its +/− (cas 5), failed: red cross and
  // « (échec) », refused: « interdit » at 40 % and #FFFFFF66; « +6 » #7FD39A and « −11 » #FF8A80 two spaces after the words.
  function cbRowState(it) {
    if (it.kind === "say") return { k: "say", w: { text: plain(it.seg.text) } };
    if (it.kind === "thought") {   // cas 5 · 1: like a step running / done; never counted, never a chip
      const s = it.seg;
      return s.done ? { k: "done", w: { text: tr("chat_cb_thought", cbDur(s.ms != null ? s.ms : 0)) } } : { k: "run", w: { text: tr("chat_cb_thinking") } };
    }
    const x = it.x;
    if (x.refused) return { k: "refused", w: cbRefusedWords(x) };
    if (x.stopped || x.notStarted) {   // cut by « Arrêter » (or never started): no red, no « échec » — a still square, the step's words
      const w = cbStepWords(x, true);
      for (const k of ["text", "after"]) if (typeof w[k] === "string") w[k] = w[k].replace(/…$/, "");
      return { k: "stop", w };
    }
    if (wantOf(x)) return Object.assign({ k: "want", w: cbStepWords(x, true) }, cbDiffOf(x));
    if (isRunning(x)) return { k: "run", w: cbStepWords(x, true) };
    if (x.status === "failed") return { k: "fail", w: cbFailedWords(x), why: cbWhy(x) || tr("chat_cb_why_none"), whyTip: x.reason || "" };
    return Object.assign({ k: "done", w: cbStepWords(x, false) }, cbDiffOf(x));
  }
  const wordsKey = (w) => [w.text, w.before, w.name, w.after].join("\u0002");
  function cbPaint(it) {
    const st = cbRowState(it), sig = st.k + "|" + wordsKey(st.w) + "|" + (st.plus || 0) + "|" + (st.minus || 0) + "|" + (st.why || "") + "|" + (st.whyTip || "");
    if (it.node && it.sig === sig) return it.node;
    it.sig = sig;
    const n = it.node || (it.node = h("div", { role: "listitem" }));
    // its state class only: an entrance still running (enter / cb-fade) keeps going (cutting it made the row jump)
    n.className = "cb-row cb-" + st.k + (n.classList.contains("enter") ? " enter" : "") + (n.classList.contains("cb-fade") ? " cb-fade" : "");
    const mk = h("span", { class: "cb-mk", "aria-hidden": "true" },
      st.k === "say" ? h("i", { class: "cb-dot" }) : st.k === "run" ? h("span", { class: "spin", style: "display:flex" }, icon("spinner")) :
      st.k === "want" ? icon("clock") : st.k === "fail" ? icon("x") : st.k === "refused" ? icon("prohibit") : st.k === "stop" ? h("i", { class: "cb-sq" }) : icon("check"));
    const w = st.w;
    const tx = h("span", { class: "cb-tx" + (st.k === "say" ? "" : " cb-fitbox") });
    if (w.name != null) tx.append(w.before || "", nameSpan(w.name), w.after || ""); else tx.append(w.text);
    if (st.plus || st.minus) {
      tx.append("  ");
      if (st.plus) tx.append(h("span", { class: "cb-p", text: "+" + cbNum(st.plus) }));
      if (st.plus && st.minus) tx.append(" ");
      if (st.minus) tx.append(h("span", { class: "cb-m", text: "−" + cbNum(st.minus) }));
    }
    if (st.k === "fail" && !w.said) tx.append(" ", h("span", { class: "fail-tag", text: "(" + tr("chat_cb_failed") + ")" }));
    clear(n).append(mk, tx);
    if (st.why) {   // Designer: the short reason alone, red, on a line of its own under the words, one line, « … » when cut
      const why = h("span", { class: "cb-why", text: st.why });
      // the whole cleaned message on hover, when there is one and the line does not already show it whole (a kind alone: none)
      cbTipBind(why, () => (st.whyTip && (st.whyTip !== st.why || why.scrollWidth - why.clientWidth > 0.5) ? st.whyTip : ""));
      n.append(why);
    }
    n._full = w.name != null ? (w.before || "") + w.name + (w.after || "") : w.text;
    if (!n._tipBound && st.k !== "say") {   // cas 7: the whole words of a cut row in the bubble
      n._tipBound = true;
      cbTipBind(n, () => { const x = n.querySelector(".cb-tx"); return x && (x.querySelector(".cb-cut") || x.scrollWidth - x.clientWidth > 0.5) ? n._full : ""; });
    }
    return n;
  }
  function cbThread(t) {
    const rail = h("div", { class: "cb-rail", "aria-hidden": "true" });
    const earlierTx = h("span", { class: "cb-tx" });
    const earlier = h("button", { class: "cb-row cb-earlier", type: "button", "aria-expanded": "false", hidden: true },
      h("span", { class: "cb-mk", "aria-hidden": "true" }, h("i", { class: "cb-dot" })), earlierTx, icon("chevron", "cb-chev"));
    const el = h("div", { class: "cb-thread", role: "list", "aria-label": tr("chat_cb_steps"), hidden: true }, rail, earlier);
    const items = [], byX = new Map();
    let open = false, shown = [], queued = false, gone = false;
    const th = { el, items, add, touch, drop, get open() { return open; } };
    function add(it) { items.push(it); if (it.x) byX.set(it.x, it); touch(); }
    function drop(it) { const i = items.indexOf(it); if (i >= 0) items.splice(i, 1); touch(); }
    function touch() {
      if (gone) return;
      if (S.replay) { queued = false; return; }   // a finished turn replayed from history never shows its thread
      if (!queued) { queued = true; requestAnimationFrame(sync); }
    }
    // cas 3 · unfolding: the older rows appear at once above (150 ms fade, no slide); what was being read stays where it was
    // what moves with the rows: the rail and « N étapes plus tôt » (the thread's box itself never slides: its children do)
    const own = () => shown.map((i) => i.node).concat([rail, earlier]);
    earlier.addEventListener("click", () => {
      const before = new Set(shown), keep = earlier.getBoundingClientRect().top;
      const first = flipFirst(flipScope(t, own()));
      open = !open; sync("click");   // folding: the older rows on screen fade where they are (the others just go)
      if (open && !isReduced()) for (const it of items) if (it.node && !before.has(it) && it.node.isConnected) { it.node.classList.remove("enter", "cb-fade"); void it.node.offsetWidth; it.node.classList.add("cb-fade"); first.delete(it.node); }
      const moved = earlier.getBoundingClientRect().top - keep;   // the line clicked stays under the pointer
      if (Math.abs(moved) > 0.5) scroller.scrollTop += moved;
      S.atBottom = scroller.scrollHeight - scroller.scrollTop - scroller.clientHeight < 24;   // following the end only if it was already there
      flipPlay(first, 200);   // what the new rows push (or the old ones leave) slides; the new rows only fade in (cas 3)
    });
    // the window: from the 4th tool step from the end (the agent's words and thoughts between them stay with them); what
    // comes before folds into « N étapes plus tôt », N counting the tool steps only (a refused one too, cas 5 · 4) —
    // never words, never thoughts, never 0
    function sync(now) {
      queued = false;
      if (gone) return;
      let from = 0, tools = 0;
      for (let i = items.length - 1; i >= 0; i--) if (items[i].kind === "tool" && ++tools === CB_WINDOW) { from = i; break; }
      while (from > 0 && items[from - 1].kind !== "tool") from--;   // the words that announce the oldest step shown stay with it
      let hiddenTools = 0;
      for (let i = 0; i < from; i++) if (items[i].kind === "tool") hiddenTools++;
      if (!hiddenTools) { from = 0; open = false; }
      const want = open ? items : items.slice(from);
      const keep = new Set(want);
      const live = now !== true && now !== "click" && !S.replay && !isReduced();
      const sr = now === "click" && !isReduced() ? scroller.getBoundingClientRect() : null;
      const onScreen = (n) => { if (!sr) return false; const r = n.getBoundingClientRect(); return r.bottom > sr.top && r.top < sr.bottom; };
      const first = live ? flipFirst(flipScope(t, own())) : new Map();
      const shownBefore = new Set(shown), leaving = [];
      for (const it of shown) if (!keep.has(it) && it.node && it.node.isConnected) {
        if ((live || onScreen(it.node)) && it.node.parentNode === el) { const n = it.node; it.node = null; it.sig = ""; leaving.push([ghostOut(n, el, 120), earlier]); } else it.node.remove();
      }
      let prev = earlier;
      const painted = [];
      for (const it of want) {
        const fresh = !it.node || !it.node.isConnected;
        const sig0 = it.sig;
        const n = cbPaint(it);
        if (prev.nextSibling !== n) prev.after(n);
        if (fresh && live && !shownBefore.has(it)) enterNode(n);
        if (fresh || sig0 !== it.sig) painted.push(n);
        prev = n;
      }
      shown = want;
      earlier.hidden = !hiddenTools;
      if (hiddenTools) {
        const label = trp("chat_cb_earlier", hiddenTools);
        if (earlierTx.textContent !== label) earlierTx.textContent = label;
        earlier.setAttribute("aria-expanded", String(open));
        earlier.classList.toggle("cb-open", open);
      }
      el.hidden = !want.length;
      for (const n of painted) cbFitAll(n);
      if (live) { pinNow(); flipPlay(first, 200, leaving); }
      if (now !== true && now !== "click") stick();
    }
    th.sync = sync;
    th.end = () => { gone = true; queued = false; };
    return th;
  }

  // ---- the chips (Paper « Pastilles par type », cas 1a to 10): modified files (+a −b; a move is one of them, « déplacé »),
  // files read, commands (« 2 · 1 échec »), searches, web pages, external tools — a type with nothing has no chip. Each
  // opens its own list right under the rows; one list at a time; the open chip closes it.
  function cbGroups(t, changes) {
    const tools = [];
    for (const s of t.segs) if (s.kind === "steps") for (const x of s.tools) if (!x.refused && !x.notStarted) tools.push(x);   // never started: not counted at all
    const pathsOf = (x) => (x.locations || []).map((l) => l && l.path).filter((p) => typeof p === "string" && p);
    // cas 1a · files read: name + folder, once each, in reading order; a read that is no file (annotations) is apart
    // cas 13 · 2: a read that failed keeps its place, marked (a later read of the same file that worked clears it)
    const read = new Map();
    let notes = 0;
    for (const x of tools) if (x.kind === "read" && !isRunning(x) && !x.stopped) {   // a read cut by the stop did not happen
      const paths = pathsOf(x), failed = x.status === "failed";
      for (const p of paths) { const r = read.get(p); if (!r) read.set(p, { path: p, failed, reason: x.reason, reasonKind: x.reasonKind, reasonCode: x.reasonCode }); else if (!failed) r.failed = false; else Object.assign(r, { reason: x.reason, reasonKind: x.reasonKind, reasonCode: x.reasonCode }); }
      if (!failed && !paths.length && x.summary && x.summary.count) notes += x.summary.count;
    }
    // cas 1a · annotations read by our list / get (kind « other », ids in « notesRead »): each once, a list then a get
    // of the same annotation is one; only a finished step counts (failed, stopped, refused, still running: none)
    const noteIds = new Set();
    for (const x of tools) if (x.notesRead && x.status === "completed" && !isRunning(x) && !x.stopped) for (const id of x.notesRead) noteIds.add(id);
    notes += noteIds.size;
    // cas 14 for annotations: a list / get of ours that failed keeps its place under the rule, marked, never in the number
    const noteFails = tools.filter((x) => (x.annotationTool === "list" || x.annotationTool === "get") && x.status === "failed" && !isRunning(x) && !x.stopped)
      .map((x) => ({ words: cbStepTitle(x), failed: true, reason: x.reason, reasonKind: x.reasonKind, reasonCode: x.reasonCode }));
    const readFailures = Array.from(read.values()).filter((r) => r.failed).length;
    // cas 13 · 1: a change that failed — its file is in no change of the turn — keeps its place among the modified files
    const changed = new Set(changes.map((c) => c.path));
    const order = new Map(), failedEdits = [];
    tools.forEach((x, i) => {
      if (!["edit", "delete", "move"].includes(x.kind) || isRunning(x) || x.stopped) return;   // a change cut by the stop: « Arrêté. X n'a pas été modifié. » says it
      const p = pathsOf(x)[0]; if (!p) return;
      if (!order.has(p)) order.set(p, i);
      if (x.status === "failed" && !changed.has(p) && !failedEdits.some((f) => f.path === p)) failedEdits.push({ path: p, failed: true, reason: x.reason, reasonKind: x.reasonKind, reasonCode: x.reasonCode });
      if (x.status !== "failed") { const k = failedEdits.findIndex((f) => f.path === p); if (k >= 0) failedEdits.splice(k, 1); }
    });
    // cas 1b · commands: as launched, in order; a command run again with success no longer counts as a failure (cas 5 · 5)
    // a command cut while running counts in the number, said « arrêtée » (Designer, 15 Dec 2026), never a failure
    const runs = tools.filter((x) => x.kind === "execute" && !isRunning(x)).map((x) => ({ cmd: (x.args && x.args.command) || String(x.title || "").replace(/[`"]/g, "").trim(), failed: x.status === "failed" && !x.stopped, stopped: !!x.stopped, reason: x.reason, reasonKind: x.reasonKind, reasonCode: x.reasonCode }));
    const lastRun = new Map();
    for (const r of runs) lastRun.set(r.cmd, r.failed);
    const failures = Array.from(lastRun.values()).filter(Boolean).length;
    // cas 1c · searches: the text searched (mono), the folder searched in; the number of results is not told by the agents
    // cas 14: a failed search, page or tool keeps its place in its list (marked), never in the number — only what happened counts
    const finds = tools.filter((x) => x.kind === "search" && !isRunning(x) && !x.stopped).map((x) => ({ x, pattern: (x.args && x.args.pattern) || "", folder: (x.args && x.args.path) || "", words: cbStepTitle(x), failed: x.status === "failed", reason: x.reason, reasonKind: x.reasonKind, reasonCode: x.reasonCode }));
    // cas 10 · web pages (each opens in a tab) and external tools (MCP), by name and server
    const pages = new Map();
    for (const x of tools) if (x.kind === "fetch" && !isRunning(x) && !x.stopped && x.args && /^https?:\/\//i.test(x.args.url || "")) {
      const was = pages.get(x.args.url), failed = x.status === "failed";
      if (!was) pages.set(x.args.url, { url: x.args.url, failed, reason: x.reason, reasonKind: x.reasonKind, reasonCode: x.reasonCode }); else if (!failed) was.failed = false; else Object.assign(was, { reason: x.reason, reasonKind: x.reasonKind, reasonCode: x.reasonCode });
    }
    const mcp = [];
    for (const x of tools) {
      const raw = String(x.title || "").replace(/[`"]/g, "").trim();
      if (!isRunning(x) && !x.stopped && !x.summary && TOOL_RE.test(raw)) { const p = parseTool(raw); mcp.push({ name: toolLabel(p.tool, p.server), server: serverLabel(p.server), failed: x.status === "failed", reason: x.reason, reasonKind: x.reasonKind, reasonCode: x.reasonCode }); }
    }
    const fails = (rows) => rows.filter((r) => r.failed).length;
    const out = [];
    if (changes.length || failedEdits.length) out.push({ key: "mod", icon: "pencil", rows: changes, failedRows: failedEdits, order, failures: failedEdits.length });
    if (read.size || notes || noteFails.length) out.push({ key: "read", icon: "fileText", rows: Array.from(read.values()), notes, noteFails, n: (read.size - readFailures) || notes, failures: readFailures + noteFails.length, fileFailures: readFailures });
    if (runs.length) out.push({ key: "cmd", icon: "terminal", rows: runs, n: runs.length, failures, stopped: runs.filter((r) => r.stopped).length });
    if (finds.length) out.push({ key: "find", icon: "search", rows: finds, n: finds.length - fails(finds), failures: fails(finds) });
    if (pages.size) { const pr = Array.from(pages.values()); out.push({ key: "web", icon: "globe", rows: pr, n: pr.length - fails(pr), failures: fails(pr) }); }
    if (mcp.length) out.push({ key: "mcp", icon: "plugs", rows: mcp, n: mcp.length - fails(mcp), failures: fails(mcp) });
    // cas 15 (Designer, 17 Dec 2026): last, the annotations the turn finished (the check counts only the real « terminées »);
    // the ones given back, then « à préciser » and « écartées », under a rule — « · N non traitées »
    const nd = t.notesDone || [];
    if (nd.length) {
      const done = nd.filter((n) => n.state === "resolved");
      const left = nd.filter((n) => n.state === "released").concat(nd.filter((n) => n.state === "needs_info" || n.state === "dismissed"));
      out.push({ key: "ann", icon: done.length ? "check" : "arrowUUpLeft", rows: done, left, n: done.length });
    }
    return out;
  }
  // what a chip says (its accessible name and its hover bubble, cas 2)
  // cas 14: a chip that has only failures says « 1 échec » alone (no « 0 », no +/−); its bubble the detail when it is drawn
  // (« Modification en échec · Checkout.tsx »), else the failures' number (not drawn for the other types)
  const onlyFails = (g) => !!g.failures && (g.key === "mod" ? !g.rows.length : g.key === "cmd" ? g.rows.every((r) => r.failed) : !g.n);
  // cas 14 · 3: its bubble — one failure: the type, then what failed (« Commande en échec · npm run build », « Lecture en
  // échec · config.json », « Page web en échec · web.dev »); several: the number and the type (« 2 pages web en échec »).
  // On one line: a command (or a text searched) too long is cut at its end, a file, a domain or a tool in the middle.
  const FAIL_KIND = { mod: "edit", read: "read", cmd: "command", find: "search", web: "page", mcp: "tool" };
  function failTip(g) {
    const k = FAIL_KIND[g.key];
    const failed = (g.key === "mod" ? g.failedRows || [] : g.key === "read" ? g.rows.concat(g.noteFails || []) : g.rows).filter((r) => r.failed);
    if (g.failures > 1 || failed.length !== 1) return { text: trp("chat_cb_failed_n_" + k, g.failures) };
    const r = failed[0];
    const tpl = tr(g.key === "mod" ? "chat_cb_failed_edit_tip" : "chat_cb_failed_tip_" + k, ""), at = tpl.indexOf("");
    if (g.key === "web") return { before: tpl.slice(0, at), what: domainOf(r.url) || shownUrl(r.url), after: tpl.slice(at + 1), plain: true };   // Designer: the domain only (cut in the middle if too long)
    const what = g.key === "cmd" ? r.cmd : g.key === "find" ? r.pattern || r.words : g.key === "mcp" ? r.name : r.path ? baseName(r.path) : r.words;   // an annotation read: its step's words
    return { before: tpl.slice(0, at), what, after: tpl.slice(at + 1), end: g.key === "cmd" || g.key === "find" || !r.path, plain: g.key === "mcp" };
  }
  const failTipText = (f) => (f.text != null ? f.text : f.before + f.what + f.after);
  function failTipFit(f) {   // what the bubble shows: one line, at most the panel's width less 8 px each side
    if (f.text != null) return f.text;
    const font = "400 14px " + getComputedStyle(app).fontFamily;   // the bubble's 14 px (it may be out of the page until shown)
    const room = app.clientWidth - 16 - 16 - 2 - cbMeasure(f.before + f.after, font) - 1;
    if (cbMeasure(f.what, font) <= room) return failTipText(f);
    let cut = f.what;
    if (f.end) { let lo = 0, hi = f.what.length; while (lo < hi) { const m = (lo + hi + 1) >> 1; if (cbMeasure(f.what.slice(0, m) + "…", font) <= room) lo = m; else hi = m - 1; } cut = f.what.slice(0, Math.max(1, lo)) + "…"; }
    else cut = midCut(f.what, room, font, f.plain);
    return f.before + cut + f.after;
  }
  function chipWords(g) {
    if (onlyFails(g)) return failTipText(failTip(g));
    const fails = g.failures ? " · " + trp("chat_cb_failures", g.failures) : "";
    if (g.key === "ann") return g.n ? trp("chat_cb_ann_done", g.n) + (g.left.length ? " · " + trp("chat_cb_ann_left", g.left.length) : "") : trp("chat_cb_ann_left_alone", g.left.length);   // cas 15
    if (g.key === "read") return (g.rows.length ? trp("chat_cb_read", g.rows.length - (g.fileFailures || 0)) + (g.notes ? " · " + trp("chat_cb_annotations", g.notes) : "") : trp("chat_cb_annotations_read", g.notes)) + fails;
    if (g.key === "cmd") return trp("chat_cb_commands", g.n) + (g.failures ? " · " + trp("chat_cb_failures", g.failures) : "") + (g.stopped ? " · " + trp("chat_cb_stopped", g.stopped) : "");
    if (g.key === "find") return trp("chat_cb_searches", g.n) + fails;
    if (g.key === "web") return trp("chat_cb_pages", g.n) + fails;
    if (g.key === "mcp") return trp("chat_cb_tools", g.n) + fails;
    return "";
  }
  // a modified file and its siblings of the same name (cas 7: two « index.tsx » keep their folder in grey)
  function modRows(changes) {
    const moved = new Set(changes.filter((c) => c.from).map((c) => c.from));
    const rows = changes.filter((c) => !(c.status === "deleted" && (c.to || moved.has(c.path))));   // a move is one row (cas 10)
    const names = new Map();
    for (const c of rows) { const b = baseName(c.path); names.set(b, (names.get(b) || 0) + 1); }
    return rows.map((c) => ({ c, dup: names.get(baseName(c.path)) > 1 }));
  }
  // a failed row of a list: its bubble adds « Échec · {raison} » (or « … raison inconnue ») under what it said (provisional)
  const failTipFor = (r, base) => () => { const b = base(); return r.failed && r.reason ? [b, r.reason].filter(Boolean).join("\n") : b; };
  // cas 15 · one annotation of the chip's list: its note as written (else its element's name, else « Annotation sans note »),
  // one line cut with « … »; given back / to precise / dismissed: the state and its reason under it, never cut. A click shows
  // it on the page (« annotation.show », as the message's card). The reason is the host's, cleaned (src/chat-reason.h).
  const ANN_KIND = { released: "released", needs_info: "needs", dismissed: "dismissed" };
  function annRow(r, left) {
    const note = r.note || r.name || tr("chat_cb_ann_no_note");
    // §7.4 (Designer): only a final period goes, « ? » and « ! » stay — and no period after them in a sentence (« quel bouton ? Répondez… »)
    const why = r.reason ? cbLowerFirst(r.reason.replace(/\s+$/, "").replace(/([^.])\.$/, "$1")) : "", k = r.end === "failed" ? "failed" : ANN_KIND[r.state] || "released";
    const say = (key) => { const s = tr(key, why); return /[?!]$/.test(why) ? s.split(why + ".").join(why) : s; };
    const sub = left ? (why ? say("chat_cb_ann_" + k + "_why") : tr("chat_cb_ann_" + k)) : "";
    const nt = h("span", { class: "cb-fn", text: note });
    const b = h("button", Object.assign({ class: "cb-file cb-ann" + (left ? " cb-annleft" : ""), type: "button", onclick: (e) => { if (!annOff(r.id)) { annShown = e.currentTarget; post("annotation.show", { id: r.id }); } } }, left ? { "aria-label": note + ", " + sub } : {}),
      h("span", { class: "cb-annic" }, icon(left ? "arrowUUpLeft" : "check")), left ? h("span", { class: "cb-anntx" }, nt, h("span", { class: "cb-annwhy", text: sub })) : nt);
    const tip = left ? () => (why ? say("chat_cb_ann_" + k + "_tip_why") : tr("chat_cb_ann_" + k + "_tip")) : () => (nt.scrollWidth - nt.clientWidth > 0.5 ? note : "");
    cbTipBind(b, () => (annOff(r.id) ? failTipFit(annWhyTip(annWhere.get(r.id))) : tip()));
    b._ann = { id: r.id, name: left ? note + ", " + sub : "" };
    annRows.add(b); annRowSet(b);
    return b;
  }
  // Designer (17 Dec 2026): a row whose element is not on the page shown is no longer clickable (normal cursor, no hover
  // fill); its C5 bubble says why — « Cet élément n’est plus sur la page. », or « … est sur une autre page : {site/path} »
  // (the page cut in the middle with « … » when long) — and its name says it too, after its own. The host answers
  // `annotation.where` when the list opens and again when the page changes (navigation, reload); a click whose element
  // left meanwhile gets the same answer and the row switches.
  const annWhere = new Map(), annRows = new Set(); let annShown = null;
  const annOff = (id) => { const w = annWhere.get(id); return !!w && w.at !== "here"; };
  function annWhyTip(w) {
    if (w.at !== "other") return { text: tr("chat_cb_ann_gone") };
    const [before, after] = tr("chat_cb_ann_other_page", "\u0000").split("\u0000");
    return { before, what: w.page, after: after || "", plain: true };
  }
  function annRowSet(b) {
    const w = annWhere.get(b._ann.id), off = annOff(b._ann.id);
    b.classList.toggle("cb-annoff", off);
    if (off) b.setAttribute("aria-disabled", "true"); else b.removeAttribute("aria-disabled");
    const own = b._ann.name || b.querySelector(".cb-fn").textContent;
    if (off) b.setAttribute("aria-label", own + ", " + failTipText(annWhyTip(w)));
    else if (b._ann.name) b.setAttribute("aria-label", b._ann.name); else b.removeAttribute("aria-label");
  }
  function onAnnWhere(m) {
    if (!Array.isArray(m.items)) return;
    for (const it of m.items.slice(0, 50)) {
      if (!it || typeof it.id !== "string" || it.id.length > 64 || !["here", "gone", "other"].includes(it.at)) continue;
      annWhere.set(it.id, { at: it.at, page: typeof it.page === "string" ? it.page.slice(0, 300) : "" });
    }
    for (const b of annRows) {
      if (!b.isConnected) { annRows.delete(b); continue; }
      annRowSet(b);
      if (cbTipFor === b || (b === annShown && annOff(b._ann.id))) cbTipShow(b, true);   // its bubble follows; the row just clicked says at once why nothing showed
    }
    annShown = null;
  }
  function cbChips(t, changes) {
    const groups = cbGroups(t, changes);
    const box = h("div", { class: "cb-acts" });
    if (!groups.length) { box.hidden = true; box._render = () => {}; return box; }
    const row = h("div", { class: "cb-chips" });
    const base = "cb-" + t.id.replace(/[^\w-]/g, "");
    const chips = new Map();
    let openKey = null, listEl = null, undoneState = null, noteEl = null;
    const counted = modRows(changes).map((r) => r.c).filter((c) => !c.from);   // a move alone adds no lines (cas 10)
    const added = counted.reduce((a, c) => a + (c.added || 0), 0), removed = counted.reduce((a, c) => a + (c.removed || 0), 0);
    // cas 8: no « modifiés » chip — the others say their name if they fit; cas 14 · 3 (board, example 1): not when a chip has
    // only failures (they stay icon + number, « 1 échec », and its bubble names them)
    const named = !groups.some((g) => g.key === "mod") && !groups.some(onlyFails) && !groups.some((g) => g.stopped);   // stopped (15 Dec): « 2 · 1 arrêtée » keeps its white 50 %
    for (const g of groups) {
      const listId = base + "-" + g.key;
      const b = h("button", { class: "cb-chip", type: "button", "aria-expanded": "false", "data-cb": g.key });   // aria-controls while its list exists
      if (g.key === "mod") {
        const n = modRows(changes).length;
        b.classList.add("cb-mod");
        if (onlyFails(g)) {   // cas 14: only failures — the icon and « 1 échec » in red; its bubble the detail
          const words = chipWords(g);
          b.setAttribute("aria-label", words);
          b.append(icon("pencil", "cb-ic"), h("span", { class: "cb-fails", text: trp("chat_cb_failures", g.failures) }));
          cbTipBind(b, () => (openKey === g.key ? "" : failTipFit(failTip(g))));
        } else {
          b.setAttribute("aria-label", [trp("chat_cb_modified", n), trp("chat_cb_added", added), trp("chat_cb_removed", removed)].join(", ") + (g.failures ? ", " + trp("chat_cb_failures", g.failures) : ""));
          b.append(icon("pencil", "cb-ic"), h("span", { class: "cb-lb", text: trp("chat_cb_modified", n) }),
            h("span", { class: "cb-p", text: "+" + cbNum(added) }), h("span", { class: "cb-m", text: "−" + cbNum(removed) }));
          if (g.failures) b.append(h("span", { class: "cb-fails" }, h("span", { class: "cb-sep", text: "·  " }), trp("chat_cb_failures", g.failures)));   // cas 13 · 1
        }
      } else if (g.key === "ann") {   // cas 15: ✓ 2 · 1 non traitée — given back only: ↩ 1 non traitée; the bubble says it in full
        const words = chipWords(g);
        b.setAttribute("aria-label", words);
        b.append(icon(g.icon, "cb-ic"));
        if (g.n) b.append(h("span", { class: "cb-n", text: cbNum(g.n) }));
        if (g.left.length) b.append(h("span", { class: "cb-left", text: (g.n ? "· " : "") + trp("chat_cb_ann_left", g.left.length) }));
        cbTipBind(b, () => (openKey === g.key ? "" : words));
      } else {
        const words = chipWords(g);
        b.setAttribute("aria-label", words);
        const short = onlyFails(g) ? h("span", { class: "cb-n cb-fails", text: trp("chat_cb_failures", g.failures) }) : h("span", { class: "cb-n" }, cbNum(g.n));   // cas 14: no « 0 »
        if (g.failures && !onlyFails(g)) short.append(h("span", { class: "cb-sep", text: " · " }), h("span", { class: "cb-m", text: trp("chat_cb_failures", g.failures) }));
        // a command cut by the stop: « 2 · 1 arrêtée », all of them: « 2 arrêtées » — white 50 %, never red (Designer, 15 Dec)
        if (g.stopped && g.stopped === g.n) { short.textContent = ""; short.append(h("span", { class: "cb-stopw", text: trp("chat_cb_stopped", g.stopped) })); }
        else if (g.stopped) short.append(h("span", { class: "cb-sep", text: " · " }), h("span", { class: "cb-stopw", text: trp("chat_cb_stopped", g.stopped) }));
        const long = h("span", { class: "cb-n cb-long", hidden: true }, words);
        b.append(icon(g.icon, "cb-ic"), short, long);
        b._names = (on) => { short.hidden = on; long.hidden = !on; b.classList.toggle("cb-named", on); };
        // no bubble on a chip whose list is open (the list answers) nor once its name is written in full
        cbTipBind(b, () => (openKey === g.key || b.classList.contains("cb-named") ? "" : onlyFails(g) ? failTipFit(failTip(g)) : words));
      }
      b.addEventListener("click", () => toggle(g.key));
      chips.set(g.key, { b, g, listId });
      row.appendChild(b);
    }
    box.appendChild(row);
    // cas 8: the names in full when they all hold on one line, else icons and numbers
    box._fitNames = () => {
      if (!named || !box.isConnected) return;
      const list = Array.from(chips.values()).filter((c) => c.b._names);
      for (const c of list) c.b._names(true);
      if (row.getBoundingClientRect().height > 29) for (const c of list) c.b._names(false);
    };
    const folderRow = (name, folder, extra) => h("div", { class: "cb-file cb-item cb-fitbox", role: "listitem" }, nameSpan(name), folder ? h("span", { class: "cb-dir cb-cutend", text: folder }) : null, extra || null);
    function listFor(c) {
      const g = c.g;
      if (g.key === "mod") {
        const mrows = modRows(g.rows).map(({ c: f, dup }) => {
          const tag = f.from ? h("span", { class: "tag", text: tr("chat_cb_moved") }) : statusTag(f);
          const sub = f.from ? (lastDir(f.from) || "./") + " → " + (lastDir(f.path) || "./") : dup ? lastDir(f.path) : "";
          const b = h("button", { class: "cb-file", type: "button", "aria-label": f.path + (f.from ? " (" + tr("chat_cb_moved") + " : " + f.from + ")" : "") + ", " + trp("chat_cb_added", f.added || 0) + ", " + trp("chat_cb_removed", f.removed || 0),
            onclick: (e) => openChanges(t, f.path, e.currentTarget) },
            h("span", { class: "cb-fn cb-fitbox" + (f.from ? " cb-shrink" : "") }, nameSpan(baseName(f.path)), sub ? h("span", { class: "cb-sub", text: "  " + sub }) : null),
            tag, f.from ? h("span", { class: "cb-grow" }) : null,
            h("span", { class: "cb-num cb-p", text: !f.from && f.added ? "+" + cbNum(f.added) : "" }), h("span", { class: "cb-num cb-m", text: !f.from && f.removed ? "−" + cbNum(f.removed) : "" }));
          cbTipBind(b, () => (b.querySelector(".cb-cut") ? pathLines(f.path) : ""));   // cas 7: the whole path of a cut name, its folder on its own line
          b._at = g.order && g.order.has(f.path) ? g.order.get(f.path) : Infinity;
          return b;
        });
        // cas 13 · 1: the change that failed keeps its place — its name at 50 %, a red cross and « échec » in the +/− columns;
        // it does not open (there is nothing to show)
        for (const f of g.failedRows || []) {
          const r = h("div", { class: "cb-file cb-failed", role: "listitem", "aria-label": f.path + ", " + tr("chat_cb_failed") },
            h("span", { class: "cb-fn cb-fitbox" }, nameSpan(baseName(f.path))), failState(f));
          cbTipBind(r, failTipFor(f, () => (r.querySelector(".cb-cut") ? pathLines(f.path) : "")));
          r._at = g.order.get(f.path); mrows.push(r);
        }
        const rows = mrows.map((r, i) => [r, i]).sort((a, b) => (a[0]._at === b[0]._at ? a[1] - b[1] : a[0]._at === Infinity ? 1 : b[0]._at === Infinity ? -1 : a[0]._at - b[0]._at)).map((x) => x[0]);
        const one = g.rows.length === 1 ? validDiff(g.rows[0].diff) : null;   // cas 8: one file shows a short preview under its row
        if (!g.rows.length) return h("div", { class: "cb-list", id: c.listId, role: "group", "aria-label": chipWords(g) }, rows);   // cas 14: nothing to see — no « Voir les changements »
        return h("div", { class: "cb-list", id: c.listId, role: "group", "aria-label": trp("chat_cb_modified", mrows.length - (g.failedRows || []).length) }, rows,
          one ? cbPreview(one) : null, h("div", { class: "cb-rule", "aria-hidden": "true" }),
          h("button", { class: "cb-view", type: "button", "aria-haspopup": "dialog", onclick: (e) => openChanges(t, null, e.currentTarget) },
            h("span", { text: tr("chat_cb_view_changes") }), icon("chevron", "cb-chev")));
      }
      const L = h("div", { class: "cb-list", id: c.listId, role: "list", "aria-label": chipWords(g) });
      if (g.key === "read") {   // cas 1a: name, folder in grey; the annotations apart, under a rule
        for (const r of g.rows) {
          const d = dirOf(r.path), rw = folderRow(baseName(r.path), d, r.failed ? failState(r) : null);
          if (r.failed) { rw.classList.add("cb-failed"); rw.setAttribute("aria-label", r.path + ", " + tr("chat_cb_failed")); }   // cas 13 · 2
          cbTipBind(rw, failTipFor(r, cutText(rw, r.path))); L.append(rw);
        }
        if (g.notes || g.noteFails.length) {   // cas 12: « 2 annotations » alone — the page they were read on does not reach the browser
          if (g.rows.length) L.append(h("div", { class: "cb-rule", "aria-hidden": "true" }));
          if (g.notes) L.append(h("div", { class: "cb-file cb-item cb-notes", role: "listitem" }, h("span", { class: "cb-nt", text: trp("chat_cb_annotations", g.notes) })));
        }
        for (const r of g.noteFails) {   // cas 14: a read of annotations that failed, as a file read that failed — its step's words, marked
          const rw = folderRow(r.words, "", failState(r));
          rw.classList.add("cb-failed", "cb-notefail"); rw.setAttribute("aria-label", r.words + ", " + tr("chat_cb_failed"));
          cbTipBind(rw, failTipFor(r, cutText(rw, r.words))); L.append(rw);
        }
      } else if (g.key === "cmd") {   // cas 1b: the command in mono, cut at the end; a check, or « échec » in red
        for (const r of g.rows) {
          // Chief + cas 14: a failed command at 50 %, « × échec » (the cross before the word), a 64 px column for every row
          const rw = h("div", { class: "cb-file cb-item cb-cmdrow" + (r.failed ? " cb-failed" : r.stopped ? " cb-stopped" : ""), role: "listitem" }, h("span", { class: "cb-code cb-cutend", text: r.cmd }),
            r.failed ? failState(r) : r.stopped ? stopState() : h("span", { class: "cb-state" }, icon("check")));
          cbTipBind(rw, failTipFor(r, cutText(rw, r.cmd))); L.append(rw);
        }
      } else if (g.key === "find") {   // cas 1c: the text searched in mono, « dans » its folder in grey (cut first)
        for (const r of g.rows) {
          const rw = h("div", { class: "cb-file cb-item" + (r.failed ? " cb-failed" : ""), role: "listitem" }, h("span", { class: "cb-code cb-cutend", text: r.pattern || r.words }),
            r.pattern && r.folder ? h("span", { class: "cb-dir cb-cutend", text: tr("chat_cb_in_folder", r.folder) }) : h("span", { class: "cb-grow" }), r.failed ? failState(r) : null);   // cas 14
          cbTipBind(rw, failTipFor(r, cutText(rw, (r.pattern || r.words) + (r.folder ? "  " + tr("chat_cb_in_folder", r.folder) : "")))); L.append(rw);
        }
      } else if (g.key === "web") {   // cas 10: a page opens in a new tab
        L.setAttribute("role", "group");
        for (const r of g.rows) {
          // cas 12: the address — its domain in clear (500), its path in grey, cut in the middle of the path (the domain
          // and the end stay); without https:// nor www.; the whole address in the bubble
          const shown = r.url.replace(/^https?:\/\/(www\.)?/i, "").replace(/\/$/, ""), cut = shown.search(/[/?#]/);
          const dom = cut < 0 ? shown : shown.slice(0, cut), path = cut < 0 ? "" : shown.slice(cut);
          const words = h("span", { class: "cb-fn cb-fitbox" }, h("span", { class: "cb-dom", text: dom }), path ? Object.assign(nameSpan(path), { className: "cb-nm cb-path" }) : null);
          // cas 14: a page that could not be opened keeps its place, marked; it opens nothing
          const rw = r.failed ? h("div", { class: "cb-file cb-page cb-failed", role: "listitem" }, words, failState(r))
            : h("button", { class: "cb-file cb-page", type: "button", onclick: () => post("link.open", { url: r.url }) }, words, icon("arrowOut", "cb-out"));
          cbTipBind(rw, failTipFor(r, cutText(rw, r.url))); L.append(rw);
        }
      } else if (g.key === "ann") {   // cas 15: done first (a check), a rule, then given back, to precise, dismissed (the return arrow)
        L.setAttribute("role", "group");
        for (const r of g.rows) L.append(annRow(r, false));
        if (g.rows.length && g.left.length) L.append(h("div", { class: "cb-rule cb-annrule", "aria-hidden": "true" }));
        for (const r of g.left) L.append(annRow(r, true));
        const ids = g.rows.concat(g.left).map((r) => r.id).filter((id) => typeof id === "string" && id).slice(0, 50);
        if (ids.length) post("annotation.where", { ids });   // Designer 17 Dec: where each element is, now
      } else if (g.key === "mcp") {   // cas 10: the tool's name, its server in grey
        for (const r of g.rows) { const rw = folderRow(r.name, r.server, r.failed ? failState(r) : null); if (r.failed) rw.classList.add("cb-failed"); cbTipBind(rw, failTipFor(r, cutText(rw, r.name + " · " + r.server))); L.append(rw); }
      }
      return L;
    }
    function toggle(key) {
      if (key === "mod" && undoneState) return;
      cbTipHide();
      holdLive(t);
      const first = flipFirst(flipScope(t));
      const was = openKey;
      let gone = null;
      if (listEl) { const old = listEl; listEl = null; gone = ghostOut(old, t.el, 140); }
      if (was) { const c = chips.get(was); c.b.setAttribute("aria-expanded", "false"); c.b.removeAttribute("aria-controls"); c.b.classList.remove("cb-on"); }
      openKey = was === key ? null : key;
      if (was === "ann" && openKey !== "ann") post("annotation.where", { ids: [] });   // the review of 18 Dec: closed, the host stops following its elements
      if (openKey) {
        const c = chips.get(openKey);
        listEl = listFor(c);
        if (!S.replay && !isReduced()) listEl.classList.add("cb-in");
        (noteEl || row).after(listEl);
        cbFitAll(listEl);
        c.b.setAttribute("aria-expanded", "true"); c.b.setAttribute("aria-controls", c.listId); c.b.classList.add("cb-on");
      }
      pinNow(); flipPlay(first, 220, gone ? [[gone, box]] : null);
      stick();
    }
    // cas 9 · after « Tout annuler »: « Modifications annulées », greyed, no list; a conflict: the red line under the chips
    box._render = (state) => {
      const c = chips.get("mod");
      if (noteEl) { noteEl.remove(); noteEl = null; }
      if (!state || !c) return;
      if (state.undone) {
        if (openKey === "mod") toggle("mod");
        undoneState = state;
        c.b.classList.add("undone"); c.b.setAttribute("aria-disabled", "true"); c.b.removeAttribute("aria-expanded"); c.b.removeAttribute("aria-label");
        const w0 = state.back && !S.replay && c.b.animate ? c.b.getBoundingClientRect().width : 0;
        clear(c.b).append(icon("undo", "cb-ic"), h("span", { class: "cb-lb", text: tr(state.back ? "chat_rw_undone" : "chat_cb_undone") }));   // QC chat 14: « Revenir »'s own word
        if (w0) { c.b.lastChild.animate([{ opacity: 0 }, { opacity: 1 }], { duration: 120, easing: "ease-out" }); const w1 = c.b.getBoundingClientRect().width; if (!isReduced() && Math.abs(w1 - w0) >= 1) c.b.animate([{ width: w0 + "px" }, { width: w1 + "px" }], { duration: 120, easing: EASE_UI }); }
        return;
      }
      const nc = state.conflicts ? state.conflicts.length : 0;   // one sentence per number (« a » / « ont »), never glued from pieces
      const text = state.conflicts ? tr((L10N.en ? nc === 1 : nc <= 1) ? "chat_cb_conflict_one" : "chat_cb_conflict_other", state.conflicts.map(baseName).join(", ")) : state.message;
      if (text) { noteEl = h("div", { class: "cb-conflict", role: "alert", text }); row.after(noteEl); }
    };
    box._open = (key) => { if (openKey !== key) toggle(key); };
    return box;
  }
  // cas 8 · one file's short preview under its row: #0E0E0E, radius 4, JetBrains Mono 12/18; removed #FFB3AB on red 10 %,
  // added #A6E3B8 on green 10 %, the place in grey (« ligne 42 · .pay { »); scrolls beyond 186 px
  function cbPreview(d) {
    const box = h("div", { class: "cb-prev", role: "region", tabindex: "0", "aria-label": tr("chat_cb_preview_label", d.path) });
    for (const l of d.lines.slice(0, 400)) {
      if (l.op === "@") {
        const m = /^@@ -\d+(?:,\d+)? \+(\d+)(?:,\d+)? @@\s*(.*)$/.exec(l.text);
        box.appendChild(h("div", { class: "cb-pl cb-ph", text: m ? tr("chat_cb_line", m[1]) + (m[2] ? " · " + m[2] : "") : l.text }));
      } else box.appendChild(h("div", { class: "cb-pl" + (l.op === "+" ? " cb-pa" : l.op === "-" ? " cb-pd" : ""), text: (l.op === "+" ? "+" : l.op === "-" ? "−" : " ") + "  " + l.text }));
    }
    return h("div", { class: "cb-prevw" }, box);
  }
  // Running → done: the thread and « Travaille… » fade where they are while the answer and what follows slide up into
  // their place; the chips rise in. One measure before, one after, transforms and opacity only.
  // cas 6 · a stopped turn or an error: the same, and its end comes last, under the chips — « Arrêté. Checkout.tsx n'a pas
  // été modifié. » (the step cut by the stop), or the error card, which says the files already changed are kept.
  function cbFinish(t, changes, first, stop) {
    first = first || new Map();
    t.cbt.end();
    const texts = t.segs.filter((s) => s.kind === "text");
    const last = texts[texts.length - 1];   // the last words of the turn are its answer, even if an action came after them
    if (last && last.cbItem) { t.cbt.drop(last.cbItem); last.cbItem = null; last.follow = false; if (last.el.parentNode !== t.el) t.cbt.el.after(last.el); }
    const follow = [[ghostOut(t.cbt.el, t.el, 180), t.metaEl]];
    if (t.workEl.isConnected) follow.push([ghostOut(t.workEl, t.el, 120), t.metaEl]);
    if (t.waitEl) { follow.push([ghostOut(t.waitEl, t.el, 120), t.metaEl]); t.waitEl = null; }
    t.changesEl = cbChips(t, changes);
    if (!t.changesEl.hidden) t.el.appendChild(enterNode(t.changesEl));
    if (stop && stop.note) t.el.appendChild(stop.note);
    const kept = modRows(changes).length;
    for (const s of t.segs) if (s.kind === "error") {
      t.el.appendChild(s.el);
      const msg = s.el.querySelector(".err-m");
      if (kept && msg && !msg.dataset.kept) { msg.dataset.kept = "1"; msg.textContent = (msg.textContent ? msg.textContent + " " : "") + trp("chat_cb_kept", kept); }
    }
    pinNow(); flipPlay(first, 240, follow);
    if (t.changesEl._fitNames) { t.changesEl._fitNames(); requestAnimationFrame(() => t.changesEl._fitNames && t.changesEl._fitNames()); }
  }
  window.addEventListener("resize", () => { for (const t of S.turns.values()) if (t.changesEl && t.changesEl._fitNames) t.changesEl._fitNames(); });

  function onPlan(m) {
    const t = turnOf(m.turnId);
    let seg = t.segs.find((s) => s.kind === "plan" && s.id === m.id);
    if (!seg) {
      const el = h("div", { class: "plan", role: "group" });
      seg = { kind: "plan", id: m.id, entries: [], proposed: false, el, render() {
        clear(el);
        const done = seg.entries.filter((e) => e.status === "completed").length;
        const title = !t.b ? (seg.proposed ? trp("chat_cb_plan_proposed", seg.entries.length) : tr("chat_cb_plan_progress", done, seg.entries.length))
          : seg.proposed ? "Plan proposé · " + plural(seg.entries.length, "étape", "étapes") : "Plan · " + done + " sur " + seg.entries.length;
        el.setAttribute("aria-label", title);
        el.appendChild(h("div", { class: "plan-hd" }, icon("list"), h("span", { text: title })));
        el.appendChild(h("ol", null, seg.entries.map((e, i) => h("li", { class: e.status || "pending" },
          h("span", { class: "n", "aria-hidden": "true" }, e.status === "completed" ? icon("check") : e.status === "in_progress" ? h("span", { class: "spin", style: "display:flex" }, icon("spinner")) : String(i + 1)),
          h("span", { class: "tx", text: e.content }), h("span", { class: "sr-only", text: e.status === "completed" ? " " + (t.b ? "(fait)" : tr("chat_cb_plan_item_done")) : e.status === "in_progress" ? " " + (t.b ? "(en cours)" : tr("chat_cb_plan_item_running")) : "" })))));
        if (seg.proposed) {
          el.appendChild(h("hr"));
          el.appendChild(h("div", { class: "row" },
            h("button", { class: "btn l primary", type: "button", onclick: () => { post("plan.run", { planId: seg.id }); S.planPending = null; seg.proposed = false; seg.render(); placeholder(); } }, t.b ? "Lancer le plan" : tr("chat_cb_plan_run")),
            h("button", { class: "btn l", type: "button", onclick: () => { post("plan.edit", { planId: seg.id }); placeholder(); cin.focus(); } }, t.b ? "Modifier" : tr("chat_cb_plan_edit"))));
        }
      } };
      addSeg(t, seg);
      noteNew(1);
    }
    seg.entries = (m.entries || []).filter((e) => e && typeof e.content === "string");
    seg.proposed = !!m.proposed;
    S.planPending = seg.proposed ? seg.id : S.planPending === seg.id ? null : S.planPending;
    queueRender(seg);
    placeholder();
    if (seg.proposed) say(!t.b ? trp("chat_cb_plan_said", seg.entries.length) : "Plan proposé, " + plural(seg.entries.length, "étape", "étapes") + ".");
  }

  function refreshWaiting() {
    for (const t of S.turns.values()) {
      if (t.b) { bStatus(t); continue; }
      const p = S.perms.find((x) => x.turnId === t.id) || (t.id === S.lastTurn ? S.perms[0] : null);
      if (p && t.running) {
        const what = /veut (.+)$/.exec(p.title);
        const txt = what ? "Attend votre accord pour " + what[1] : "Attend votre accord";
        // cas 5 · 2 (compact B): « Attend votre accord… » in the place of « Travaille… », still, no clock, no timer
        if (!t.waitEl) { t.waitEl = t.cbt ? h("div", { class: "cb-wait" }, h("span")) : h("div", { class: "waiting" }, icon("clock"), h("span")); t.el.insertBefore(t.waitEl, t.workEl); }
        t.waitEl.lastChild.textContent = t.cbt ? tr("chat_cb_waiting") : txt;
        t.workEl.hidden = true;
      } else {
        if (t.waitEl) { t.waitEl.remove(); t.waitEl = null; }
        t.workEl.hidden = !t.running;
      }
      const last = t.segs[t.segs.length - 1];
      if (last && last.kind === "steps") queueRender(last);
    }
    stick();
  }
  function onPermission(m) {
    const ok = Array.isArray(m.options) && m.options.every((o) => o && ID.test(o.optionId) && typeof o.name === "string");
    if (!ok) { warn("permission.request: bad options"); return; }
    const title = permissionTitle(m);
    // B 1.9 (R9): after each `thread.reset` (every opening of the bubble) the host sends again the request still waiting —
    // the card comes back; the same request twice never makes two cards
    const req = { requestId: m.requestId, toolCallId: ID.test(m.toolCallId) ? m.toolCallId : null, turnId: m.turnId || S.lastTurn, title, details: permissionDetails(m), kind: m.kind, diff: validDiff(m.diff), command: typeof m.command === "string" ? m.command : null, options: m.options };
    // …and it stays the request it was: its place in the queue, its card (what the user wrote in it, its switch), the time
    // it appeared (SEC-23) — and its one answer
    const again = S.perms.find((p) => p.requestId === m.requestId);
    if (again) { Object.assign(again, req); refreshWaiting(); renderDock(true); return; }
    S.perms.push(req);
    refreshWaiting();
    renderDock(true);
    noteNew(1);
    // said only where it is true (owner decision, 24 Nov 2026): « Entrée » when the card shown has the keyboard, « Échap »
    // when this request is the one shown (Échap answers the card shown, not one waiting behind it)
    const shown = !BUB() && S.perms[0] && S.perms[0].requestId === m.requestId ? dock.querySelector(".perm") : null;
    // « Échap » refuses the card shown while the keyboard is in the chat (the page's own Échap; in the site's page Échap
    // leaves the mode instead) and the request can be refused
    const esc = !!shown && document.hasFocus() && m.options.some((o) => /^reject/.test(o.kind));
    shout(title + (BUB() ? ". Autoriser avec Entrée." : shown && shown.__enter ? (esc ? ". Autoriser avec Entrée, refuser avec Échap." : ". Autoriser avec Entrée.") : esc ? ". Refuser avec Échap." : "."));
  }

  // Designer (17 Dec 2026, item 325): a « Copier » with its word (a code block, a file of the changes view) — copied: the
  // word becomes « Copié » for 1.5 s and the icon the check, as the icon-only one; refused: the same bubble as the icon-only
  // one. The button keeps the width of the longer of its two words (the other one sits under it, hidden): nothing moves.
  function copyButton(get, label) {
    const word = BUB() ? "Copier" : tr("chat_cb_copy"), done = BUB() ? "Copié" : tr("chat_cb_copied");
    const w = h("span", { class: "cp-w", text: word, "data-w": done });
    const b = h("button", { class: "btn-s cp-btn", type: "button", "aria-label": label || word }, h("i", { class: "cp-ic" }, icon("copy"), icon("check")), w);
    copyWire(b, label || word, get, { el: w, word, done });
    return b;
  }
  let lastCopy = null;
  // Designer (17 Dec 2026), an icon-only « Copier »: copied = the icon becomes a check (same size, same colour) for 1.5 s,
  // 120 ms cross-fade (none under reduced motion), its bubble and its name « Copié » meanwhile; refused = the icon stays,
  // nothing turns red, its C5 bubble shows by itself for 4 s (or as long as the pointer or the focus stays on it) with the
  // reason and what to do; the screen reader hears the same sentence, once
  function iconCopy(label, get) {
    const b = h("button", { class: "icon-btn cp-btn", type: "button", "aria-label": label }, h("i", { class: "cp-ic" }, icon("copy"), icon("check")));
    copyWire(b, label, get, null);
    return b;
  }
  // the two share this: `word` (its span and its two words) for a button with a word, null for an icon alone; a second
  // click in either state starts again from it; a button removed meanwhile is left alone (its timer stops there)
  function copyWire(b, label, get, word) {
    const C = b._cp = { label, word, state: "", timer: 0, until: 0 };
    cbTipBind(b, () => (C.state === "fail" ? tr("chat_copy_failed_said") : word ? "" : C.state === "done" ? tr("chat_cb_copied") : label));
    b.addEventListener("click", () => { lastCopy = b; post("copy", { text: get() }); });
    const over = () => b.matches(":hover") || (document.activeElement === b && b.matches(":focus-visible"));
    const leave = () => { if (C.state === "fail" && Date.now() >= C.until && !over()) copyReset(b); };
    b.addEventListener("pointerleave", () => setTimeout(leave, 0)); b.addEventListener("blur", () => setTimeout(leave, 0));
    C.over = over; b._cbHold = () => C.state === "fail" && Date.now() < C.until; b._cbAbove = () => C.state === "fail";
  }
  function copyReset(b) {
    const C = b._cp; clearTimeout(C.timer); C.timer = 0;
    const was = C.state; C.state = ""; b.classList.remove("done"); b.setAttribute("aria-label", C.label);
    if (C.word) { C.word.el.textContent = C.word.word; C.word.el.dataset.w = C.word.done; }
    if (cbTipFor === b) { if (!b.isConnected || (was === "fail" && !C.over())) cbTipHide(); else cbTipShow(b, true); }
  }
  function copyDone(b, ok) {
    const C = b._cp; clearTimeout(C.timer); C.timer = 0;
    if (!b.isConnected) { C.state = ""; return; }   // removed meanwhile (the thread or the view redrawn): nothing to show
    if (ok) {
      C.state = "done"; b.classList.add("done"); b.setAttribute("aria-label", C.word ? C.word.done : tr("chat_cb_copied"));
      if (C.word) { C.word.el.textContent = C.word.done; C.word.el.dataset.w = C.word.word; }
      if (cbTipFor === b) cbTipShow(b, true);
      say(BUB() ? "Copié." : tr("chat_cb_copied_said"));
      C.timer = setTimeout(() => copyReset(b), 1500);
      return;
    }
    if (C.state === "done") copyReset(b);
    C.state = "fail"; C.until = Date.now() + 4000;
    cbTipShow(b, true);
    say(tr("chat_copy_failed_said"));
    C.timer = setTimeout(() => { C.timer = 0; if (!b.isConnected || !C.over()) copyReset(b); }, 4000);   // else: it goes when the pointer or the focus leaves
  }
  function onCopyDone(m) {
    const b = lastCopy;
    if (!b) return;
    if (b._cp) { copyDone(b, !!m.ok); return; }
    // QC chat 15: the bubble's own « Copier » (bCopy): a copy the clipboard refused is said, with its reason and what to do
    if (!m.ok) { say(tr("chat_copy_failed_said")); return; }
    const span = b.querySelector("span");
    if (span) { span.textContent = "Copié"; setTimeout(() => { span.textContent = "Copier"; }, 1500); }
    say("Copié.");
  }

  // ---------------------------------------------------------------- changes view (checkpoint.viewChanges → changes.diff)
  // Opens at once with the diffs turn.end already carried, then fills in when the host answers.
  function openChanges(t, path, trigger) {
    if (!t || !t.changes) return;
    closeMenu();
    if (S.historyOpen) toggleHistory(false);
    const diffs = new Map();
    for (const c of t.changes) { const d = validDiff(c.diff, 4000); if (d) diffs.set(c.path, d); }
    for (const [p, d] of t.fullDiffs || []) diffs.set(p, d);
    // pin: keep the asked file in place while late diffs grow the files above it, until the user scrolls
    S.view = { turnId: t.id, t, files: t.changes, diffs, path, pin: path || null, trigger, loading: !t.fullDiffs, folded: new Map() };
    // the host may never answer (no restore point, no folder): « loading » gives way to « not available yet » after 8 s
    const shown = S.view;
    if (shown.loading) setTimeout(() => { if (S.view === shown && shown.loading) { shown.loading = false; rerenderChanges(); } }, 8000);
    post("checkpoint.viewChanges", Object.assign({ turnId: t.id }, path ? { path } : {}));
    changesEl.hidden = false;
    renderChanges(true);
    say(trn("chat_cb_view_said", t.changes.length));
  }
  function closeChanges() {
    if (!S.view) return;
    const trig = S.view.trigger;
    S.view = null;
    changesEl.hidden = true;
    clear(changesEl);
    if (trig && trig.isConnected) trig.focus(); else cin.focus();
  }
  function onChangesDiff(m) {
    const t = S.turns.get(m.turnId);
    const map = new Map();
    for (const d of m.diffs) { const v = validDiff(d, 4000); if (v) map.set(v.path, v); }
    if (t) t.fullDiffs = map;
    const v = S.view;
    if (S.bview && S.bview.kind === "changes" && S.bview.t === t) renderView();
    if (!v || v.turnId !== m.turnId) return;
    if (Array.isArray(m.files)) { const f = m.files.filter((c) => c && isStr(c.path, 1000)); if (f.length) v.files = f; }
    for (const [p, d] of map) v.diffs.set(p, d);
    v.loading = false;
    rerenderChanges();
  }
  function rerenderChanges(focusId) {
    const a = document.activeElement;
    if (!focusId && a && changesEl.contains(a)) focusId = a.id || (a.classList.contains("chg-back") ? "chg-back" : null);
    const top = changesEl.scrollTop;
    renderChanges(false);
    changesEl.scrollTop = top;
    if (S.view && S.view.pin) scrollToFile(S.view.pin);
    if (focusId) { const n = document.getElementById(focusId); if (n) n.focus(); }
  }
  function scrollToFile(path) {
    const k = S.view ? S.view.files.findIndex((c) => c.path === path) : -1;
    const n = k >= 0 && S.view.files.length > 1 && document.getElementById("chg-" + k);
    if (n) changesEl.scrollTop = n.offsetTop - 60;
  }
  for (const ev of ["wheel", "pointerdown", "keydown", "touchstart"]) changesEl.addEventListener(ev, () => { if (S.view) S.view.pin = null; }, { passive: true });
  // Late layout (fonts, long lines) can grow the files above the pinned one: follow it until the user scrolls.
  const chgRO = window.ResizeObserver ? new ResizeObserver(() => { if (S.view && S.view.pin) scrollToFile(S.view.pin); }) : null;
  const diffText = (d) => d.lines.map((l) => (l.op === "@" ? l.text : l.op + l.text)).join("\n");
  function unifiedView(d, key) {
    const v = S.view;
    const box = h("div", { class: "udiff", role: "region", tabindex: "0", id: key + "-d", "aria-label": tr("chat_cb_view_diff_label", d.path) });
    let oldNo = null, newNo = null;
    const row = (l) => {
      if (l.op === "@") {
        const m = /^@@ -(\d+)(?:,\d+)? \+(\d+)/.exec(l.text);
        if (m) { oldNo = +m[1]; newNo = +m[2]; }
        return h("div", { class: "ul hunk" }, h("span", { class: "tx", text: l.text }));
      }
      const o = l.op !== "+" && oldNo != null ? String(oldNo++) : "";
      const n = l.op !== "-" && newNo != null ? String(newNo++) : "";
      return h("div", { class: "ul " + (l.op === "+" ? "add" : l.op === "-" ? "del" : "") },
        h("span", { class: "ln", "aria-hidden": "true", text: o }), h("span", { class: "ln", "aria-hidden": "true", text: n }),
        h("span", { class: "sg", "aria-hidden": "true", text: l.op === " " ? "" : l.op === "-" ? "−" : "+" }),
        h("span", { class: "tx" }, l.op === "+" ? h("span", { class: "sr-only", text: tr("chat_cb_view_line_added") + " " }) : l.op === "-" ? h("span", { class: "sr-only", text: tr("chat_cb_view_line_removed") + " " }) : null, l.text || " "));
    };
    // Long runs of unchanged lines fold down to the 3 lines around each change.
    const L = d.lines;
    let i = 0;
    while (i < L.length) {
      if (L[i].op !== " ") { box.appendChild(row(L[i])); i++; continue; }
      let j = i; while (j < L.length && L[j].op === " ") j++;
      const run = L.slice(i, j);
      const head = i === 0 || L[i - 1].op === "@" ? 0 : 3, tail = j === L.length || L[j].op === "@" ? 0 : 3;
      const fkey = key + ":" + i;
      if (run.length - head - tail >= 4 && !v.folded.get(fkey)) {
        run.slice(0, head).forEach((l) => box.appendChild(row(l)));
        const hidden = run.length - head - tail;
        if (oldNo != null) oldNo += hidden;
        if (newNo != null) newNo += hidden;
        const b = h("button", { class: "unfold", type: "button", "aria-expanded": "false", "aria-label": trn("chat_cb_view_show_unchanged", hidden) },
          icon("chevronsUp"), trn("chat_cb_view_unchanged", hidden));
        b.addEventListener("click", () => { v.folded.set(fkey, true); rerenderChanges(key + "-d"); say(trn("chat_cb_view_shown_said", hidden)); });
        box.appendChild(b);
        run.slice(run.length - tail).forEach((l) => box.appendChild(row(l)));
      } else run.forEach((l) => box.appendChild(row(l)));
      i = j;
    }
    if (d.truncated) box.appendChild(h("div", { class: "ul hunk" }, h("span", { class: "tx", text: tr("chat_cb_view_truncated") })));
    return box;
  }
  const statusTag = (c) => c.status === "created" ? h("span", { class: "tag", text: tr("chat_cb_tag_new") }) : c.status === "deleted" ? h("span", { class: "tag", text: tr("chat_cb_tag_deleted") }) : null;
  // the types with no text to show (images, fonts, media, archives, documents, binaries) or kept out of the view (secrets)
  const NO_PREVIEW_TYPES = /^(png|jpe?g|gif|webp|avif|bmp|ico|tiff?|heic|psd|woff2?|ttf|otf|eot|mp[34]|m4a|wav|ogg|webm|mov|avi|zip|gz|tgz|7z|rar|tar|pdf|docx?|xlsx?|pptx?|exe|dll|so|dylib|bin|wasm|class|jar|env|pem|key|p12|pfx|crt|cer|keystore|npmrc)$/i;
  function noPreviewText(path) {
    const name = baseName(path), dot = name.lastIndexOf("."), ext = dot >= 0 ? name.slice(dot + 1) : name.replace(/^\./, "");
    return NO_PREVIEW_TYPES.test(ext) ? tr("chat_cb_view_no_preview_type", ext.toUpperCase()) : tr("chat_cb_view_no_preview");
  }
  // A path in the changes view: its folder is cut (« … » at its end), its file name stays whole (Chief, 16 Dec 2026)
  function pathCell(path) {
    const slash = Math.max(path.lastIndexOf("/"), path.lastIndexOf("\\")), name = path.slice(slash + 1);
    const pn = h("span", { class: "pn", text: name }); pn.dataset.full = name;   // cut in its middle by cbFit when the folder is gone
    return h("span", { class: "p pp" }, slash >= 0 ? h("span", { class: "pd", text: path.slice(0, slash + 1) }) : null, pn);
  }
  // the whole path on hover (and keyboard focus) when its folder or its name is cut
  const pathTip = (el, path) => cbTipBind(el, () => { const p = el.querySelector(".p.pp"), d = p && p.querySelector(".pd");
    return p && (p.querySelector(".cb-cut") || (d && d.scrollWidth - d.clientWidth > 0.5)) ? path : ""; });
  // A file with no preview (Chief, 16 Dec 2026): « loading » while the detail is awaited; a deleted file says so, no button;
  // otherwise why, and « Ouvrir le fichier » — the host shows it selected in the Explorer, never runs it, and only for a file
  // of this turn inside the conversation's folder (checked host-side)
  function emptyCell(v, c) {
    if (v.loading) return h("div", { class: "chg-empty", role: "status", text: tr("chat_cb_view_loading") });
    if (c.status === "deleted") return h("div", { class: "chg-empty", role: "status", text: tr("chat_cb_view_file_deleted") });
    return h("div", { class: "chg-empty" }, h("span", { role: "status", text: noPreviewText(c.path) }),
      h("button", { class: "btn-s chg-open", type: "button", "aria-label": tr("chat_cb_view_open_file_label", c.path), onclick: () => post("file.open", { path: c.path, turnId: v.turnId }) },
        icon("folderOpen"), h("span", { text: tr("chat_cb_view_open_file") })));
  }
  function renderChanges(first) {
    const v = S.view;
    if (!v) return;
    if (chgRO) chgRO.disconnect();
    clear(changesEl);
    const files = v.files;
    const added = files.reduce((a, c) => a + (c.added || 0), 0), removed = files.reduce((a, c) => a + (c.removed || 0), 0);
    const back = h("button", { class: "hd-btn chg-back", id: "chg-back", type: "button", "aria-label": tr("chat_cb_view_back"), "aria-keyshortcuts": "Escape", onclick: () => closeChanges() }, icon("chevron"));
    changesEl.setAttribute("aria-label", tr("chat_cb_view_title"));
    const canUndo = v.t.undoable && !(v.t.changesEl && v.t.changesEl.querySelector(".undone"));
    changesEl.appendChild(h("div", { class: "chg-hd" }, back,
      h("div", { class: "chg-t" }, h("h2", { id: "changes-h", text: tr("chat_cb_view_title") }),
        h("div", { class: "chg-sub" }, trn("chat_cb_view_files", files.length) + " · ", h("span", { class: "num plus", text: "+" + added, "aria-label": trn("chat_cb_view_lines_added", added) }), " ",
          h("span", { class: "num minus", text: "−" + removed, "aria-label": trn("chat_cb_view_lines_removed", removed) }))),
      canUndo ? h("button", { class: "btn-s", type: "button", onclick: () => { post("undo.turn", { turnId: v.turnId }); closeChanges(); } }, icon("undo"), tr("chat_cb_view_undo_all")) : null));
    const ids = new Map(files.map((c, k) => [c.path, "chg-" + k]));
    if (files.length > 1) changesEl.appendChild(h("div", { class: "files chg-nav", role: "group", "aria-label": tr("chat_cb_view_files_label") }, files.map((c) =>
      ((b) => (pathTip(b, c.path), b))(h("button", { class: "file", type: "button", "aria-label": tr("chat_cb_view_go_to", c.path),
                    onclick: () => { const n = document.getElementById(ids.get(c.path)); if (n) { n.scrollIntoView({ block: "start", behavior: isReduced() ? "auto" : "smooth" }); n.querySelector(".chg-fh").focus({ preventScroll: true }); } } },
        pathCell(c.path), statusTag(c),
        h("span", { class: "num plus", text: "+" + (c.added || 0) }), h("span", { class: "num minus", text: "−" + (c.removed || 0) }))))));
    files.forEach((c) => {
      const id = ids.get(c.path);
      const d = v.diffs.get(c.path);
      const closed = !!v.folded.get("file:" + c.path);
      const fh = h("button", { class: "chg-fh", type: "button", "aria-expanded": String(!closed), "aria-controls": id + "-b", id: id + "-h" },
        icon("chevron", "cv"), pathCell(c.path), statusTag(c),
        h("span", { class: "num plus", text: "+" + (c.added || 0), "aria-label": trn("chat_cb_view_file_added", c.added || 0) }), h("span", { class: "num minus", text: "−" + (c.removed || 0), "aria-label": trn("chat_cb_view_file_removed", c.removed || 0) }));
      fh.addEventListener("click", () => { v.folded.set("file:" + c.path, !closed); rerenderChanges(id + "-h"); });
      pathTip(fh, c.path);
      const body = h("div", { class: "chg-body", id: id + "-b", hidden: closed },
        d ? unifiedView(d, id) : emptyCell(v, c));
      changesEl.appendChild(h("section", { class: "card4 chg-file", id, "aria-labelledby": id + "-h" },
        h("div", { class: "card4-hd" }, h("h3", { class: "chg-h3" }, fh), d ? copyButton(() => diffText(d), tr("chat_cb_view_copy_diff", c.path)) : null), body));
    });
    cbFitAll(changesEl);   // the names cut in their middle when the row is too short (and again when its width changes)
    if (chgRO && v.pin) for (const c of changesEl.children) chgRO.observe(c);
    if (first) requestAnimationFrame(() => {
      if (v.path) scrollToFile(v.path);
      const b = document.getElementById("chg-back"); if (b) b.focus({ preventScroll: true });
    });
  }

  function onTurnEnd(m) {
    const t = turnOf(m.turnId);
    const cbFirst = t.cbt && t.running ? flipFirst(flipScope(t)) : null;   // compact B: measured before anything moves
    t.running = false;
    t.stop = typeof m.stopReason === "string" ? m.stopReason : "end_turn";
    t.notesDone = validNotesDone(m.notesDone);   // cas 15
    if (t.stop === "cancelled") for (const s of t.segs) if (s.kind === "steps") for (const x of s.tools) {   // what the stop cut
      if (x.stopped || x.notStarted || x.refused) continue;
      if (x.status === "in_progress") x.stopped = true; else if (x.status === "pending") x.notStarted = true;
    }
    t.el.setAttribute("aria-busy", "false");
    if (!t.cbt) t.workEl.remove();
    if (t.waitEl) { t.waitEl.remove(); t.waitEl = null; }
    S.perms = S.perms.filter((p) => p.turnId !== t.id); permViewGone();
    const d = typeof m.durationMs === "number" ? m.durationMs : m.interrupted ? null : Date.now() - t.start;
    t.durMs = d;
    setMeta(t, [t.b ? t.model.replace(/\s+[\d.]+$/, "") : t.model, t.effort, d == null ? "" : (t.b ? dur : cbDur)(d)].filter(Boolean).join(" · "));   // compact B (panel): « Sonnet 5.5 · Élevé · 1 min 12 s »
    for (const s of t.segs) { if (s.kind === "text") { s.render(); s.el.classList.remove("streaming"); const rest = s.text.slice(s.spoken); if (rest.trim()) say(plain(rest)); s.spoken = s.text.length; } else s.render(); }
    const notes = t.cbt ? { cancelled: tr("chat_cb_end_stopped"), refusal: tr("chat_cb_end_refusal"), max_tokens: tr("chat_cb_end_max_tokens") } : { cancelled: "Arrêté.", refusal: "L'agent a refusé de continuer cette demande.", max_tokens: "La réponse a atteint sa longueur maximale. Demandez la suite pour continuer." };
    let stopNote = null;
    if (notes[m.stopReason] && !(t.b && m.stopReason === "cancelled")) {
      stopNote = h("div", { class: "note", text: notes[m.stopReason] });
      if (t.cbt && m.stopReason === "cancelled") {   // cas 6: « Arrêté. Checkout.tsx n'a pas été modifié. » — the change the stop cut
        const all = []; for (const s of t.segs) if (s.kind === "steps") all.push(...s.tools);
        const lastTool = all[all.length - 1];
        const cut = lastTool && ["edit", "delete", "move"].includes(lastTool.kind) && lastTool.status !== "completed" ? (lastTool.locations || []).map((l) => l && l.path).find((q) => typeof q === "string" && q) : "";
        if (cut) stopNote.textContent = tr("chat_cb_stopped_file", baseName(cut));
      }
      if (!t.cbt) t.el.appendChild(stopNote);   // compact B: it comes last, under the chips (cbFinish)
    }
    const changes = Array.isArray(m.changes) ? m.changes.filter((c) => c && typeof c.path === "string") : [];
    const copyText = typeof m.copyText === "string" ? m.copyText : t.segs.filter((s) => s.kind === "text").map((s) => s.text).join("\n\n");
    t.copyText = copyText;
    if (changes.length && t.b) { t.changes = changes; t.barEl = bBar(t); if (!S.replay) t.barEl.classList.add("enter"); t.el.appendChild(t.barEl); t.el.classList.add("has-bar"); bCards(t); }
    else if (t.cbt) { if (changes.length) { t.changes = changes; t.undoable = m.undoable !== false; } cbFinish(t, changes, cbFirst, { note: stopNote }); }   // compact B: the chips replace the bar
    closeFollows(t);
    if (t.b) bStatus(t);   // « S'est arrêté », or « Historique » (Paper 1AE7-0, 1AWI-0): no hover actions, no « Revenir » in the bubble
    else if (m.stopReason !== "error") t.el.appendChild(h("div", { class: "actions" },
      iconCopy("Copier la réponse", () => copyText),   // QC chat 15: its answer is said too; Designer 17 Dec: the check, or the bubble that says why
      h("button", { class: "icon-btn", type: "button", "aria-label": "Relancer", onclick: () => post("retry", { turnId: t.id }) }, icon("history"))));
    if (!t.b && m.checkpointId && ID.test(m.checkpointId)) rwButton(t, m.checkpointId);   // QC chat 14: it asks first
    t.el.classList.remove("live");
    if (t.cbt) holdLive(t);
    refreshWaiting();
    renderDock(true);
    placeholder();
    noteNew(1, "message");
    stick();
    if (!S.replay) say(t.cbt ? (changes.length ? trp("chat_cb_done_files_said", changes.length) : notes[m.stopReason] || tr("chat_cb_done_said")) : changes.length ? "Terminé. " + plural(changes.length, "fichier modifié", "fichiers modifiés") + "." : notes[m.stopReason] || "Terminé.");
  }
  function onUndone(m) {
    // QC chat 13 / 14: an edit's restore or a « Revenir » failed: said in its editor or its question, once — from any turn
    // of what it took back (a partial restore is answered for the turns it did undo, not always the one asked)
    if (!m.ok && S.undoWait && S.undoWait.turns.has(m.turnId)) { const f = S.undoWait.fn; S.undoWait = null; f(m); return; }
    const back = m.ok && rwBack.has(m.turnId);   // QC chat 14: « Revenir » done — its own line says it (no « Modifications annulées. » per turn)
    if (back) rwDone(m.turnId);
    const t = S.turns.get(m.turnId);
    if (!t || !t.changesEl) return;
    // QC chat 6: a host that says why (`why`) sends the whole sentence, its cause and what to do — shown as it is
    const said = isStr(m.why, 40) && isStr(m.message, 400) && m.message.trim() ? m.message : "";
    t.changesEl._render(m.ok ? { undone: true, back } : { conflicts: m.conflicts && m.conflicts.length ? m.conflicts : null, message: m.conflicts && m.conflicts.length ? null : said ? said : t.cbt ? (cbReason(m.message) ? tr("chat_cb_undo_failed_reason", cbReason(m.message)) : tr("chat_cb_undo_failed")) : m.message || "L'annulation n'a pas abouti." });
    if (!back) say(t.cbt ? tr(m.ok ? "chat_cb_undone_said" : "chat_cb_not_undone_said") : m.ok ? "Modifications annulées." : "Rien n'a été annulé.");
  }

  function onError(m) {
    outboxEnd();
    if (m.scope === "composer") {
      for (const k of Array.from(S.strips.keys())) if (S.strips.get(k).errorId) S.strips.delete(k);   // QC chat 1: the last refusal only
      S.strips.set("err:" + m.id, { id: "err:" + m.id, errorId: m.id, tone: "danger", text: m.message || m.title, action: (m.actions || [])[0] });
      renderDock(true);
      shout(m.title + ". " + (m.message || ""));
      return;
    }
    if (BUB()) { bError(m); return; }
    const det = m.detail ? h("pre", { class: "detail", hidden: true, text: m.detail }) : null;
    const acts = (m.actions || []).filter((a) => a && ID.test(a.id)).map((a, i) =>
      h("button", { class: "btn" + (i ? " ghost" : ""), type: "button", onclick: () => a.id === "retry" ? post("retry", { turnId: m.turnId || S.lastTurn }) : post("error.action", { errorId: m.id, actionId: a.id }) }, a.label));
    if (det) {
      const b = h("button", { class: "btn ghost", type: "button", "aria-expanded": "false" }, "Voir le détail");
      b.addEventListener("click", () => { det.hidden = !det.hidden; b.setAttribute("aria-expanded", String(!det.hidden)); b.textContent = det.hidden ? "Voir le détail" : "Masquer le détail"; stick(); });
      acts.push(b);
    }
    const card = h("div", { class: "err", role: "group", "aria-label": m.title },
      h("div", { style: "display:flex;flex-direction:column;gap:3px" }, h("div", { class: "err-t" }, icon("x"), h("span", { text: m.title })), h("div", { class: "err-m", text: m.message || "" })),
      acts.length ? h("div", { class: "row" }, acts) : null, det);
    const t = m.turnId && S.turns.get(m.turnId);
    if (t) { if (t.running) addSeg(t, { kind: "error", el: card, render() {} }); else t.el.appendChild(card); stick(); }
    else add(card);
    noteNew(1, "message");
    shout(m.title + ". " + (m.message || ""));
  }

  // edit a sent message (6.7 C) — QC chat 13 (Designer, board « Modifier un message, images et éléments gardés »): the
  // editor shows the message's images and elements as the input does (an image's × always, an element's on hover and
  // focus) and sends them again. At its opening the host says which files changed since (`edit.files`): a switch, on by
  // default, says they go back too and what is lost — the button is then « Revenir et renvoyer » (neutral: it loses
  // changes), off « Renvoyer » (the accent). Sent, it stays open, its buttons in place at 32 % and inactive, until the
  // answer: the thread redrawn (the message left) or a failure (`edit.failed`, or the restore's own `turn.undone`) — a
  // red line says why and what to do (its raw cause in the chat's tooltip), « Réessayer » takes the focus; nothing typed,
  // kept or queued is lost. « Annuler » / Échap keep what was written as a draft: the pencil opens it again as it was,
  // while the conversation is open. The pencil is not shown while the agent works (the host refuses an edit then).
  const edDrafts = new Map(); let draftsConv = "";
  const EASE_UI = "cubic-bezier(0.2, 0, 0, 1)";
  const edBase = (p) => String(p || "").split(/[\\/]/).filter(Boolean).pop() || String(p || "");
  const edForm = (n) => (L10N.en ? n === 1 : n === 0 || n === 1) ? "_one" : "_other";
  // its height glides (160 ms, the chat's entrance curve) when a line comes or goes; reduced: at once
  function edGrow(ed, change) {
    const anim = !isReduced() && !S.replay && ed.isConnected && !!ed.animate;
    const from = anim ? ed.getBoundingClientRect().height : 0;
    if (ed._grow) ed._grow.cancel();
    change();
    if (!anim) { stick(); return; }
    const to = ed.getBoundingClientRect().height;
    if (Math.abs(to - from) < 1) return;
    const a = ed.animate([{ height: from + "px", overflow: "hidden" }, { height: to + "px", overflow: "hidden" }], { duration: 160, easing: CB_EASE });
    ed._grow = a;
    a.onfinish = a.oncancel = () => { if (ed._grow === a) ed._grow = null; stick(); };
    stick();
  }
  const edFadeIn = (n) => { if (!S.replay && n.animate) n.animate([{ opacity: 0 }, { opacity: 1 }], { duration: 120, easing: "ease-out" }); };
  // the button says what it does: « Réessayer » after a failure that may pass, « Revenir et renvoyer » while the switch is
  // on, « Renvoyer » otherwise; its label cross-fades (120 ms) and its width glides (120 ms, --ease-ui)
  function edGoUpdate(E) {
    const back = !E.retry && E.files.length > 0 && E.restore;
    const label = tr(E.retry ? "chat_edit_retry" : back ? "chat_edit_go_back" : "chat_edit_resend");
    const go = E.go, t = go.firstChild;
    if (t.textContent === label && go.classList.contains("primary") === !back) return;
    const anim = !S.replay && go.isConnected && !!go.animate && t.textContent !== "";
    const w0 = anim ? go.getBoundingClientRect().width : 0;
    t.textContent = label; go.classList.toggle("primary", !back); go.classList.toggle("neutral", back);
    if (!anim) return;
    t.animate([{ opacity: 0 }, { opacity: 1 }], { duration: 120, easing: "ease-out" });
    const w1 = go.getBoundingClientRect().width;
    if (!isReduced() && Math.abs(w1 - w0) >= 1) go.animate([{ width: w0 + "px" }, { width: w1 + "px" }], { duration: 120, easing: EASE_UI });
  }
  // the images and elements, as in the input: an image's × always shown, an element's on hover and focus
  function edParts(E) {
    clear(E.parts);
    for (const a of E.atts) {
      const n = h("div", { class: "thumb", "data-att": a.id }, h("img", { src: a.thumb, alt: a.name, style: "width:100%;height:100%;object-fit:cover;border-radius:5px;display:block" }));
      n.appendChild(h("button", { class: "x", type: "button", "aria-label": tr("chat_edit_remove_image"), onclick: () => edRemove(E, "atts", a.id, n) }, icon("close")));
      E.parts.appendChild(n);
    }
    for (const e of E.els) {
      const n = chipNode(Object.assign({ picked: true }, e), false);
      n.appendChild(h("button", { class: "chip-x", type: "button", "aria-label": tr("chat_edit_remove", e.label), onclick: () => edRemove(E, "els", e.id, n) }, icon("close")));
      E.parts.appendChild(n);
    }
    E.parts.hidden = !E.parts.firstChild;
  }
  // a part removed fades (120 ms), then its row closes up (120 ms, --ease-ui); the focus goes to the text
  function edRemove(E, kind, id, node) {
    if (E.state === "wait") return;
    E[kind] = E[kind].filter((x) => x.id !== id);
    edCan(E);
    E.ta.focus({ preventScroll: true });
    const done = () => edGrow(E.el, () => { node.remove(); E.parts.hidden = !E.parts.firstChild; });
    if (isReduced() || S.replay || !node.animate) { done(); return; }
    node.style.pointerEvents = "none";
    const w = node.getBoundingClientRect().width;
    node.animate([{ opacity: 1 }, { opacity: 0 }], { duration: 120, easing: "ease-out", fill: "forwards" }).onfinish = () => {
      node.style.overflow = "hidden";
      node.animate([{ width: w + "px", marginRight: "0px" }, { width: "0px", marginRight: "-6px" }], { duration: 120, easing: EASE_UI, fill: "forwards" }).onfinish = done;
    };
  }
  // the switch line: « Renvoyer fait aussi revenir 3 fichiers comme avant ce message. … sans retour possible. » — the
  // chat's own switch (« Toujours autoriser »'s), the files' names in the tooltip of the count
  function edFiles(E) {
    const n = E.files.length;
    edGrow(E.el, () => {
      clear(E.filesEl);
      E.filesEl.hidden = !n;
      if (!n) return;
      const [before, after] = tr("chat_edit_switch" + edForm(n), "\u0000").split("\u0000");
      const count = h("b", { text: tr("chat_edit_files" + edForm(n), cbNum(n)) });
      cbTipBind(count, () => E.files.join("\n"));
      const sw = h("button", { class: "ed-sw", type: "button", role: "switch", "aria-checked": String(E.restore), "aria-description": E.files.map(edBase).join(", "),
                               onclick: () => { if (E.state === "wait") return; E.restore = !E.restore; E.retry = false; sw.setAttribute("aria-checked", String(E.restore)); edGoUpdate(E); } },
        h("span", { class: "sw" }, h("i")), h("span", { class: "ed-sw-t" }, before || "", count, after || ""));
      E.sw = sw;
      E.filesEl.appendChild(sw);
    });
    if (n) edFadeIn(E.filesEl);
    edGoUpdate(E);
  }
  function edWait(E, on) {
    E.state = on ? "wait" : "idle";
    E.el.classList.toggle("wait", on);
    E.ta.readOnly = on;
    for (const b of E.el.querySelectorAll("button")) b.disabled = on;
    if (!on) edCan(E);
  }
  // « Renvoyer » sends a text, or an image or an element alone (as the input does); with none of them it is disabled
  const edHas = (E) => !!E.ta.value.trim() || E.els.length > 0 || E.atts.length > 0;
  function edCan(E) { if (E.state !== "wait") E.go.disabled = !edHas(E); }
  // a failure: the red line (why and what to do; a file's name in 500), its raw cause in the tooltip; a restore that can
  // never pass (the files changed since, the restore point gone) turns the switch off and the button back to « Renvoyer »
  function edFail(E, text, opts) {
    edWait(E, false);
    E.state = "failed";
    E.retry = !!opts.retry;
    if (opts.cut && E.sw) { E.restore = false; E.sw.setAttribute("aria-checked", "false"); }
    const line = h("div", { class: "ed-fail", role: "alert" });
    const bold = opts.bold && text.indexOf(opts.bold) >= 0 ? opts.bold : "";
    if (bold) { const i = text.indexOf(bold); line.append(text.slice(0, i), h("b", { text: bold }), text.slice(i + bold.length)); } else line.textContent = text;
    if (opts.detail) {
      const did = "ed-d-" + (++edSeq);
      line.tabIndex = 0; line.setAttribute("aria-describedby", did);
      line.appendChild(h("span", { class: "sr-only", id: did, text: opts.detail }));
      cbTipBind(line, () => opts.detail);
    }
    edGrow(E.el, () => { E.failEl.replaceWith(line); E.failEl = line; });
    edFadeIn(line);
    edGoUpdate(E);
    E.go.focus({ preventScroll: true });
    stick();
  }
  let edSeq = 0;
  // the restore's own failure (`turn.undone`, ok false, for the turn after this message), in the editor's words
  function edUndoFailed(E, m) {
    const detail = isStr(m.detail, 300) ? m.detail : "", file = isStr(m.file, 260) ? m.file : "";
    const names = (Array.isArray(m.conflicts) ? m.conflicts : []).filter((c) => isStr(c, 1000)).map(edBase);
    const listed = names.slice(0, 3).join(", ") + (names.length > 3 ? ", …" : "");
    if (m.why === "conflict") edFail(E, tr("chat_edit_fail_conflict", listed || file), { cut: true, bold: listed || file, detail });
    else if (m.why === "gone") edFail(E, tr("chat_edit_fail_gone"), { cut: true, detail });
    else if (m.why === "locked" && file) edFail(E, tr("chat_edit_fail_locked", file), { retry: true, bold: file, detail });
    // a partial restore undid the turns: trying again could only answer « this restore point no longer exists » — the
    // switch goes off, the button resends (the sentence says what to do)
    else if (m.why === "partial" && isStr(m.message, 400) && m.message.trim()) edFail(E, m.message.trim() + " " + tr("chat_edit_not_sent"), { cut: true, bold: file, detail });
    // the review of 18 Dec: each other cause its own sentence — a damaged copy would be read again (the switch goes off);
    // another chat on the copies, the agent still working, Browser's copies unreadable: trying again can work
    else if (m.why === "damaged") edFail(E, tr("chat_edit_fail_damaged"), { cut: true, detail });
    else if (m.why === "storeBusy") edFail(E, tr("chat_edit_fail_store_busy"), { retry: true, detail });
    else if (m.why === "busy") edFail(E, tr("chat_edit_fail_busy"), { retry: true, detail });
    else if (m.why === "store") edFail(E, tr("chat_edit_fail_store"), { retry: true, detail });
    else edFail(E, tr("chat_edit_fail_misc"), { retry: true, detail });
  }
  function startEdit(id) {
    const u = S.users.get(id);
    if (!u || S.editing || S.st.running) return;
    S.editing = id;
    const d = edDrafts.get(id);
    const ta = h("textarea", { rows: "1", "aria-label": "Modifier le message" });
    ta.value = d ? d.text : u.text;
    const E = { id, ta, parts: h("div", { class: "thumbs ed-parts" }), filesEl: h("div", { class: "ed-files", hidden: true }), failEl: h("div", { class: "ed-fail", hidden: true }),
                els: d ? d.els.slice() : u.els.slice(), atts: d ? d.atts.slice() : ((u.m && u.m.attachments) || []).filter(validAttachment),
                files: [], restore: d ? d.restore : true, retry: false, state: "idle", sw: null };
    E.cancel = h("button", { class: "btn ghost", type: "button", onclick: () => endEdit() }, tr("chat_edit_cancel"));
    E.go = h("button", { class: "btn primary ed-go", type: "button", onclick: () => submit() }, h("span", { class: "ed-go-t" }));
    E.row = h("div", { class: "row" }, E.cancel, E.go);
    E.el = h("div", { class: "editor" + (S.replay ? "" : " pop-in") }, E.parts, ta, E.filesEl, E.failEl, E.row);
    edParts(E); edGoUpdate(E); edCan(E);
    const fit = () => { ta.style.height = "auto"; ta.style.height = Math.min(ta.scrollHeight, 120) + "px"; };
    ta.addEventListener("input", fit); ta.addEventListener("input", () => edCan(E));
    ta.addEventListener("keydown", (e) => {
      if (e.key === "Enter" && !e.shiftKey && !e.isComposing) { e.preventDefault(); submit(); }
      if (e.key === "Escape") { e.preventDefault(); e.stopPropagation(); endEdit(); }
    });
    function submit() {
      const text = ta.value.trim();
      if (!edHas(E) || E.state === "wait" || S.st.running) return;   // an image alone goes, as from the input
      const restore = E.files.length > 0 && E.restore;
      edWait(E, true);
      S.undoWait = restore ? { turns: new Set([id.slice(1)]), fn: (m) => { if (u.editor === E) edUndoFailed(E, m); } } : null;
      post("message.edit", { messageId: id, text, elements: E.els.map((x) => x.id), attachments: E.atts.map((x) => x.id), restore });
    }
    E.submit = submit;
    u.editor = E;
    u.el.replaceChild(E.el, u.row);
    const under = u.el.querySelector(".um-attach"); if (under) under.hidden = true;   // its parts are in the editor
    u.el.style.alignItems = "stretch";
    fit(); ta.focus(); ta.setSelectionRange(ta.value.length, ta.value.length);
    post("message.editOpen", { messageId: id });
  }
  const edKeep = (id, E) => edDrafts.set(id, { text: E.ta.value, els: E.els.slice(), atts: E.atts.slice(), restore: E.restore });
  // « Annuler » / Échap: closed, nothing sent, what was written kept as a draft (never while it waits for the host)
  function endEdit() {
    const u = S.users.get(S.editing);
    if (u && u.editor && u.editor.state === "wait") return;
    const id = S.editing;
    S.editing = null; S.undoWait = null;
    if (!u || !u.editor) return;
    edKeep(id, u.editor);
    u.el.replaceChild(u.row, u.editor.el);
    const under = u.el.querySelector(".um-attach"); if (under) under.hidden = false;
    u.el.style.alignItems = "";
    u.editor = null;
    const pencil = u.row.querySelector(".icon-btn"); if (pencil) pencil.focus();
  }
  // the thread redrawn: an edit that waited has left (its resend redraws the thread); one still open is kept as a draft
  function edBeforeReset(conv) {
    if (conv !== draftsConv) { edDrafts.clear(); draftsConv = conv; }
    const u = S.editing && S.users.get(S.editing);
    if (u && u.editor) { if (u.editor.state === "wait") edDrafts.delete(S.editing); else edKeep(S.editing, u.editor); }
    S.undoWait = null; rwAsk = null; rwBack.clear();   // QC chat 14: its question goes with the thread
  }
  // QC chat 14 (Designer, board « « Revenir » demande d'abord »): « Revenir » sits under the bubble, left of the elements
  // (shown on the message's hover or focus, never while the agent works); its click asks first, in the thread under the
  // message: how many files go back (3 names at most, the rest in the tooltip) and how many turns' changes are lost, « sans
  // retour possible ». « Annuler » is the safe choice (the accent, the focus); « Revenir » (neutral) answers only after
  // 600 ms, as the permission card. Done: the question leaves, « 5 fichiers revenus comme avant ce message » (a status), the
  // lost turns' chips say « Revenu en arrière », « Revenir » leaves this message. Failed: nothing moved, the question stays
  // with a red line (why, what to do, the raw cause in the tooltip) and « Réessayer » when trying again may pass.
  let rwAsk = null; const rwBack = new Set();
  function rwButton(t, cp) {
    const u = S.users.get(t.userId);
    if (!u || u.el.querySelector(".rewind")) return;
    let under = u.el.querySelector(".um-attach");
    if (!under) { under = h("div", { class: "um-attach" }); u.el.appendChild(under); }
    const btn = h("button", { class: "rewind", type: "button", "aria-label": tr("chat_rw_label"), "aria-haspopup": "dialog", onclick: () => rwOpen(u, t, cp, btn) }, icon("undo"), h("span", { text: tr("chat_rw_go") }));
    under.insertBefore(btn, under.firstChild);
  }
  // a button's label changes: a cross-fade (120 ms), its width glides (120 ms, --ease-ui)
  function btnSwap(btn, label, primary) {
    const t = btn.firstChild;
    if (t.textContent === label && btn.classList.contains("primary") === primary) return;
    const anim = !S.replay && btn.isConnected && !!btn.animate && t.textContent !== "";
    const w0 = anim ? btn.getBoundingClientRect().width : 0;
    t.textContent = label; btn.classList.toggle("primary", primary); btn.classList.toggle("neutral", !primary);
    if (!anim) return;
    t.animate([{ opacity: 0 }, { opacity: 1 }], { duration: 120, easing: "ease-out" });
    const w1 = btn.getBoundingClientRect().width;
    if (!isReduced() && Math.abs(w1 - w0) >= 1) btn.animate([{ width: w0 + "px" }, { width: w1 + "px" }], { duration: 120, easing: EASE_UI });
  }
  function rwOpen(u, t, cp, btn) {
    if (S.st.running || (rwAsk && rwAsk.state === "wait")) return;
    if (rwAsk) { const same = rwAsk.btn === btn; rwClose(false); if (same) { btn.focus(); return; } }   // one question at a time
    const all = Array.from(S.turns.values()), from = all.indexOf(t);
    const turns = all.slice(Math.max(0, from)).filter((x) => x.changes && x.changes.length && !(x.changesEl && x.changesEl.querySelector(".undone")));
    const files = []; for (const x of turns) for (const c of x.changes) if (!files.includes(c.path)) files.push(c.path);
    const n = files.length, k = turns.length, q = ++edSeq;
    const body = h("div", { class: "rw-b", id: "rw-b-" + q });
    if (n) {
      const [before, after] = tr("chat_rw_files" + edForm(n), cbNum(n), "\u0000").split("\u0000");
      body.append(before);
      files.slice(0, 3).map(edBase).forEach((f, j) => { if (j) body.append(", "); body.append(h("b", { text: f })); });
      if (n > 3) { const more = h("span", { class: "rw-more", text: " " + tr("chat_rw_more" + edForm(n - 3), cbNum(n - 3)) }); cbTipBind(more, () => files.join("\n")); body.append(more); }
      body.append(after || "");
    }
    if (k) body.append((n ? " " : "") + tr("chat_rw_turns" + edForm(k), cbNum(k)));
    if (!n && !k) body.append(tr("chat_rw_nothing"));
    const cancel = h("button", { class: "btn primary rw-cancel", type: "button", onclick: () => rwClose(true) }, h("span", { text: tr("chat_edit_cancel") }));
    const go = h("button", { class: "btn neutral rw-go", type: "button", onclick: () => rwGo() }, h("span", { text: tr("chat_rw_go") }));
    const el = h("div", { class: "rw-ask" + (S.replay ? "" : " pop-in"), role: "alertdialog", "aria-labelledby": "rw-t-" + q, "aria-describedby": "rw-b-" + q, "aria-description": files.join(", ") || null },
      h("div", { class: "rw-tx" }, h("div", { class: "rw-t", id: "rw-t-" + q, text: tr("chat_rw_title") }), body),
      h("div", { class: "row" }, cancel, go));
    el.__shownAt = performance.now();
    el.addEventListener("keydown", (e) => { if (e.key === "Escape") { e.preventDefault(); e.stopPropagation(); rwClose(true); } });
    rwAsk = { el, u, t, cp, btn, cancel, go, n, turns, state: "idle", failEl: null };
    btn.classList.add("rw-on"); btn.setAttribute("aria-expanded", "true");
    u.el.after(el);
    cancel.focus({ preventScroll: true });
    stick();
  }
  function rwWait(on) {
    const a = rwAsk; if (!a) return;
    a.state = on ? "wait" : "idle";
    a.el.classList.toggle("wait", on);
    for (const x of a.el.querySelectorAll("button")) x.disabled = on;
  }
  function rwGo() {
    const a = rwAsk;
    if (!a || a.state === "wait" || performance.now() - (a.el.__shownAt || 0) < 600) return;   // a click that came with the question does not take files back
    rwWait(true);
    rwBack.clear(); for (const x of a.turns) rwBack.add(x.id); rwBack.add(a.t.id);
    S.undoWait = { turns: new Set(rwBack), fn: (m) => { if (rwAsk === a) rwFail(m); } };
    post("checkpoint.restore", { checkpointId: a.cp, turnId: a.t.id });   // its turn: the host answers a failure to it even when it does not know the checkpoint
  }
  // « Annuler », Échap (the focus back on « Revenir »), or done: it fades (120 ms) while the thread closes up (160 ms)
  function rwClose(back) {
    const a = rwAsk; if (!a || (a.state === "wait" && back)) return;
    rwAsk = null; S.undoWait = null;
    if (a.state !== "done") rwBack.clear();   // cancelled or failed: a later « Tout annuler » of these turns says its own result
    a.btn.classList.remove("rw-on"); a.btn.removeAttribute("aria-expanded");
    const el = a.el; el.inert = true; el.removeAttribute("role");
    if (S.replay || !el.animate || !el.isConnected) el.remove();
    else {
      el.animate([{ opacity: 1 }, { opacity: 0 }], { duration: 120, easing: "ease-out", fill: "forwards" });
      const hgt = el.getBoundingClientRect().height;
      const done = () => { el.remove(); stick(); };
      if (isReduced()) setTimeout(done, 120);
      else { el.style.overflow = "hidden"; el.animate([{ height: hgt + "px", marginBottom: "0px" }, { height: "0px", marginBottom: -(parseFloat(getComputedStyle(log).rowGap) || 0) + "px" }], { duration: 160, easing: CB_EASE, fill: "forwards" }).onfinish = done; }
    }
    if (back && a.btn.isConnected) a.btn.focus({ preventScroll: true });
  }
  // done (the first `turn.undone` ok of its turns): the line under the bubble, « Revenir » leaves this message
  function rwDone(turnId) {
    const a = rwAsk;
    if (!a || a.state !== "wait" || !rwBack.has(turnId)) return;
    a.state = "done";
    rwClose(false);
    const line = h("div", { class: "rw-done", role: "status" }, icon("undo"), h("span", { text: a.n ? tr("chat_rw_done" + edForm(a.n), cbNum(a.n)) : tr("chat_rw_done_none") }));
    a.u.el.appendChild(line); edFadeIn(line);
    const b = a.btn;
    if (S.replay || !b.animate) b.remove(); else { b.inert = true; b.animate([{ opacity: getComputedStyle(b).opacity }, { opacity: 0 }], { duration: 120, easing: "ease-out", fill: "forwards" }).onfinish = () => b.remove(); }
    if (document.activeElement === document.body || !document.activeElement || a.el.contains(document.activeElement)) cin.focus({ preventScroll: true });
    stick();
  }
  function rwFail(m) {
    const a = rwAsk; if (!a) return;
    rwWait(false);
    a.state = "failed"; rwBack.clear();   // nothing of it is « Revenu en arrière »: a later « Tout annuler » says its own result
    const detail = isStr(m.detail, 300) ? m.detail : "", file = isStr(m.file, 260) ? m.file : "";
    const names = (Array.isArray(m.conflicts) ? m.conflicts : []).filter((c) => isStr(c, 1000)).map(edBase);
    const listed = names.slice(0, 3).join(", ") + (names.length > 3 ? ", …" : "");
    let text, bold = "", retry = true;
    if (m.why === "conflict") { text = tr("chat_rw_fail_conflict", listed || file); bold = listed || file; retry = false; }
    else if (m.why === "gone") { text = tr("chat_rw_fail_gone"); retry = false; }
    else if (m.why === "locked" && file) { text = tr("chat_rw_fail_locked", file); bold = file; }
    else if (m.why === "partial" && isStr(m.message, 400) && m.message.trim()) { text = m.message.trim(); bold = file; retry = false; }   // the turns are undone: a retry could only fail
    // the review of 18 Dec: each other cause its own sentence — a damaged copy would be read again: no « Réessayer »
    else if (m.why === "damaged") { text = tr("chat_rw_fail_damaged"); retry = false; }
    else if (m.why === "storeBusy") text = tr("chat_rw_fail_store_busy");
    else if (m.why === "busy") text = tr("chat_rw_fail_busy");
    else if (m.why === "store") text = tr("chat_rw_fail_store");
    else text = tr("chat_rw_fail_misc");
    const line = h("div", { class: "ed-fail", role: "alert" });
    if (bold && text.indexOf(bold) >= 0) { const i = text.indexOf(bold); line.append(text.slice(0, i), h("b", { text: bold }), text.slice(i + bold.length)); } else line.textContent = text;
    if (detail) { const did = "rw-d-" + (++edSeq); line.tabIndex = 0; line.setAttribute("aria-describedby", did); line.appendChild(h("span", { class: "sr-only", id: did, text: detail })); cbTipBind(line, () => detail); }
    edGrow(a.el, () => { if (a.failEl) a.failEl.replaceWith(line); else a.el.querySelector(".row").before(line); a.failEl = line; });
    edFadeIn(line);
    if (retry) {
      btnSwap(a.go, tr("chat_edit_retry"), true); a.cancel.classList.replace("primary", "ghost");
      a.go.focus({ preventScroll: true });
    } else {
      a.go.remove(); a.cancel.classList.replace("ghost", "primary");
      a.cancel.focus({ preventScroll: true });
    }
    stick();
  }
  function onEditFiles(m) {
    const u = S.users.get(m.messageId);
    if (!u || !u.editor) return;
    u.editor.files = (m.files || []).filter((f) => isStr(f, 1000)).slice(0, 40);
    edFiles(u.editor);
  }
  function onEditFailed(m) {
    const u = S.users.get(m.messageId);
    if (!u || !u.editor) return;
    S.undoWait = null;
    edFail(u.editor, isStr(m.message, 400) && m.message ? m.message : tr("chat_edit_not_sent"), { retry: m.why === "busy" || m.why === "unusable" || m.why === "notLocal", cut: m.why === "restoreGone" });   // no snapshot any more: the switch goes off
  }

  // ---------------------------------------------------------------- first run (6.2) and empty chat (6.7 A)
  function renderFirst() {
    clear(first);
    const site = S.st.site ? S.st.site.label : "ce site";
    const sug = S.st.folderSuggestion;
    const q = h("section", { class: "q", "aria-labelledby": "first-h" },
      h("div", null, h("h2", { id: "first-h", text: "Où est le code de ce site ?" }), h("p", { class: "sub", text: "Choisissez le dossier à partir duquel " + site + " est construit. On ne le demande qu'une fois." })));
    // B 1.8 (Paper 156L-0): the folder's name says which project this is; its full path stays in the tooltip
    if (sug) q.appendChild(h("div", { class: "tile found", "aria-description": sug.path }, icon("folder", "ic"),
      h("div", { class: "grow" }, h("div", { class: "nm" }, h("span", { text: folderName(sug) }), h("span", { class: "badge", text: "Détecté auto" }))),
      h("button", { class: "btn primary", type: "button", "aria-label": "Utiliser le dossier " + folderName(sug), onclick: () => post("folder.use", { path: sug.path }) }, "Utiliser")));
    q.appendChild(h("button", { class: "tile other", type: "button", onclick: () => post("folder.choose") }, icon("plus", "ic"), h("span", { class: "lb", text: "Choisir un autre dossier…" })));
    q.querySelector(".tile.other .ic").style.opacity = ".6";
    if (sug) q.querySelector(".tile.found .ic").style.opacity = ".8";
    first.appendChild(q);
    const agents = S.st.agents || [];
    if (agents.length && !(curAgent() && curAgent().status === "ready")) {
      const group = h("div", { class: "agents", role: "radiogroup", "aria-labelledby": "agent-h" });
      for (const a of agents) {
        const act = a.status !== "ready" ? agentAction(a) : null;
        const sel = a.id === S.st.agentId;
        const row = h("div", { class: "agent", role: "radio", tabindex: sel ? "0" : "-1", "aria-checked": String(sel), onclick: () => pick(a) },
          h("span", { class: "logo", style: "display:flex" }, agentIcon(a)), h("span", { class: "grow" }, h("span", { class: "nm", text: a.name }), h("span", { class: "dt", text: statusText(a) })),
          act ? h("button", { class: "btn-s", type: "button", onclick: (e) => { e.stopPropagation(); act.run(); } }, act.label) : null,
          sel ? icon("check", "ck") : null);
        row.querySelector(".logo svg").style.cssText = "width:18px;height:18px";
        row.addEventListener("keydown", (e) => {
          const i = agents.indexOf(a);
          if (e.key === "ArrowDown" || e.key === "ArrowRight") { e.preventDefault(); pick(agents[(i + 1) % agents.length], true); }
          if (e.key === "ArrowUp" || e.key === "ArrowLeft") { e.preventDefault(); pick(agents[(i - 1 + agents.length) % agents.length], true); }
          if (e.key === " " || e.key === "Enter") { e.preventDefault(); pick(a, true); }
        });
        group.appendChild(row);
      }
      first.appendChild(h("section", { style: "display:flex;flex-direction:column;gap:8px" }, h("h3", { class: "sect", id: "agent-h", text: "Agent" }), group));
    }
    function pick(a, focus) {
      if (a.id !== S.st.agentId) { post("setAgent", { id: a.id }); S.st.agentId = a.id; renderFirst(); renderComposerBar(); }
      if (focus) { const r = first.querySelector(".agent[aria-checked='true']"); if (r) r.focus(); }
    }
  }
  function renderEmpty() {
    clear(empty);
    const sugs = [];
    // a suggestion never shows twice (same id or same words)
    const seen = new Set();
    for (const s of S.st.suggestions || []) {
      if (!s || !ID.test(s.id) || typeof s.label !== "string") continue;
      const k = s.label.trim().toLowerCase();
      if (seen.has(s.id) || seen.has(k)) continue;
      seen.add(s.id); seen.add(k); sugs.push(s);
    }
    if (S.st.disabledReason) sugs.length = 0;
    empty.append(h("h2", { id: "empty-h", text: "Que voulez-vous changer ?" }),
      h("div", { class: "sugs", role: "group", "aria-labelledby": "empty-h" }, sugs.map((s) =>
        h("button", { class: "sug", type: "button", onclick: () => post("suggestion.run", { id: s.id }) }, h("span", { class: "lb", text: s.label }), s.badge ? h("span", { class: "ct", text: s.badge, "aria-hidden": "true" }) : null))));
  }

  // ---------------------------------------------------------------- history (6.7 B)
  let histTimer = 0, histLeave = 0;
  // QC chat 8: the history leaves as it came, backwards — opacity 1 → 0, translateY(0 → −6px), 120 ms CSS ease-out; hidden
  // only at the end. Meanwhile it is inert and lets the pointer through, aria-expanded is false and the focus is back on its
  // button at once. Opened again meanwhile: the entrance starts from the opacity it had. Reduced motion: hidden at once.
  // QC chat 12 (Designer, board « Nouveau chat pendant le travail »): while the agent works, « + » (the header's, the
  // history's « Nouveau ») and another conversation of the history ask first — a stopped turn does not resume and its
  // queue is thrown away. The question hangs 4 under what was clicked, the panel's width less 8 a side; it says what
  // stops, what stays (the files already changed in this turn) and what is lost (the queue). « Continuer ici » is the safe
  // choice, in the profile's accent, with the focus; Échap or a click outside is « Continuer ici », the focus back on the
  // button. Only « Arrêter et ouvrir » posts `newChat` / `history.select`. No turn: it opens at once, as before.
  let busyAsk = null, busySeq = 0;
  const cbUpperFirst = (t) => (t ? t[0].toUpperCase() + t.slice(1) : t);   // « l'agent travaille encore » starts a title
  function busyFiles() {   // the files changed so far in the running turn (as its chips count them: a failed or cut change is none)
    const t = S.lastTurn && S.turns.get(S.lastTurn);
    if (!t || !t.running) return 0;
    const paths = new Set();
    for (const s of t.segs || []) if (s.kind === "steps") for (const x of s.tools) {
      if (!["edit", "delete", "move"].includes(x.kind) || x.refused || x.notStarted || isRunning(x) || x.stopped || x.status === "failed") continue;
      const p = (x.locations || []).map((l) => l && l.path).find((q) => typeof q === "string" && q); if (p) paths.add(p);
    }
    return paths.size;
  }
  // its place: under its button or row (over it when the panel has no room under), redrawn with the history's list
  function busyPlace() {
    const a = busyAsk; if (!a) return;
    const at = a.sel ? historyEl.querySelector(a.sel) : a.anchor;
    if (!at || !at.isConnected || (a.inHistory && (!S.historyOpen || historyEl.hidden))) { busyClose(false); return; }
    if (at !== a.anchor) { a.anchor.classList.remove("ask-on"); a.anchor = at; at.classList.add("ask-on"); }
    const ar = app.getBoundingClientRect(), r = at.getBoundingClientRect();
    a.el.style.left = (ar.left + 8) + "px"; a.el.style.width = Math.max(0, ar.width - 16) + "px";
    const hgt = a.el.offsetHeight, under = r.bottom + 4;
    const top = under + hgt <= ar.bottom - 8 || r.top - 4 - hgt < ar.top + 8 ? under : r.top - 4 - hgt;
    a.el.style.top = top + "px";
    a.el.style.setProperty("--origin", top === under ? "top center" : "bottom center");
  }
  function busyClose(back) {
    const a = busyAsk; if (!a) return;
    busyAsk = null;
    a.anchor.classList.remove("ask-on");
    document.removeEventListener("pointerdown", a.outside, true);
    if (a.inHistory) historyEl.removeEventListener("scroll", busyPlace);
    window.removeEventListener("resize", busyPlace);
    const el = a.el;
    el.classList.add("ask-out"); el.inert = true; el.removeAttribute("role"); el.setAttribute("aria-hidden", "true");
    setTimeout(() => el.remove(), 140);   // 120 ms + one image (a hidden page never sends animationend)
    const at = a.sel && !a.anchor.isConnected ? historyEl.querySelector(a.sel) : a.anchor;   // its row drawn again meanwhile
    if (back && at && at.isConnected) at.focus({ preventScroll: true });
  }
  function askWhileWorking(anchor, title, go, same) {
    if (same && S.st.running) { toggleHistory(false); return; }   // the conversation already open: back to it (the host would stop the turn to open it again)
    if (!S.st.running || same) { go(); return; }
    if (busyAsk) { const was = busyAsk.anchor; busyClose(true); if (was === anchor) return; }
    closeMenu();
    const files = busyFiles(), queued = S.queue.length, n = ++busySeq;
    const body = [title ? tr("chat_busy_open", title) : tr("chat_busy_new"),
      files === 0 ? tr("chat_busy_kept") : files === 1 ? tr("chat_busy_kept_one") : tr("chat_busy_kept_other", cbNum(files))];
    if (queued) body.push(queued === 1 ? tr("chat_busy_queue_one") : tr("chat_busy_queue_other", cbNum(queued)));
    const keep = h("button", { class: "btn primary", type: "button", onclick: () => busyClose(true) }, tr("chat_busy_keep"));
    const stop = h("button", { class: "btn neutral", type: "button", onclick: () => { busyClose(false); go(); } }, tr("chat_busy_stop"));
    const el = h("div", { class: "ask", role: "alertdialog", "aria-modal": "true", "aria-labelledby": "ask-t-" + n, "aria-describedby": "ask-b-" + n },
      h("div", { class: "ask-tx" }, h("div", { class: "ask-t", id: "ask-t-" + n, text: tr("chat_busy_title", cbUpperFirst(curAgentName())) }), h("div", { class: "ask-b", id: "ask-b-" + n, text: body.join(" ") })),
      h("div", { class: "ask-ft" }, keep, stop));
    el.addEventListener("keydown", (e) => {
      if (e.key === "Escape") { e.preventDefault(); e.stopPropagation(); busyClose(true); }
      else if (e.key === "Tab") { e.preventDefault(); (document.activeElement === keep ? stop : keep).focus(); }   // Tab stays in the question
    });
    const inHistory = historyEl.contains(anchor);
    const sel = !inHistory ? "" : anchor.dataset.hid ? '.hrow[data-hid="' + anchor.dataset.hid + '"]' : anchor.dataset.hlid ? '.hl-open[data-hlid="' + anchor.dataset.hlid + '"]' : anchor.classList.contains("h-new") ? ".h-new" : "";
    busyAsk = { el, anchor, inHistory, sel };
    busyAsk.outside = (e) => { if (busyAsk && !el.contains(e.target) && !busyAsk.anchor.contains(e.target)) busyClose(true); };   // its own button: its click closes it
    document.addEventListener("pointerdown", busyAsk.outside, true);
    if (inHistory) historyEl.addEventListener("scroll", busyPlace);
    window.addEventListener("resize", busyPlace);
    anchor.classList.add("ask-on");
    menuLayer.appendChild(el);
    busyPlace();
    keep.focus({ preventScroll: true });
  }
  function toggleHistory(force) {
    const open = force != null ? force : !S.historyOpen;
    const was = S.historyOpen;
    S.historyOpen = open;
    histBtn.setAttribute("aria-expanded", String(open));
    clearTimeout(histLeave);
    if (open) {
      const leaving = historyEl.classList.contains("h-out");
      const from = leaving ? parseFloat(getComputedStyle(historyEl).opacity) : null;
      historyEl.classList.remove("h-out"); historyEl.inert = false; historyEl.hidden = false;
      if (leaving && !isReduced() && historyEl.animate) {
        historyEl.style.animation = "none";   // the CSS entrance would start from 0 again
        historyEl.animate([{ opacity: from, transform: "translateY(" + (-6 * (1 - from)) + "px)" }, { opacity: 1, transform: "none" }], { duration: 180, easing: "cubic-bezier(0.23, 1, 0.32, 1)" });
      }
      closeMenu(); post("history.open"); renderHistory(); const i = historyEl.querySelector("input"); if (i) i.focus();
      return;
    }
    if (busyAsk && busyAsk.inHistory) busyClose(false);   // QC chat 12: its question goes with the history
    const end = () => { historyEl.hidden = true; historyEl.classList.remove("h-out"); historyEl.inert = false; historyEl.style.animation = ""; };
    if (was && !historyEl.hidden && !isReduced() && !S.replay) {
      if (historyEl.getAnimations) for (const a of historyEl.getAnimations()) if (!(window.CSSAnimation && a instanceof CSSAnimation)) a.cancel();   // a re-entry still running
      historyEl.style.animation = ""; historyEl.classList.add("h-out"); historyEl.inert = true;
      histLeave = setTimeout(end, 140);
    } else end();
    histBtn.focus();
  }
  function relTime(iso) {
    const t = Date.parse(iso); if (!t) return "";
    const d = new Date(t), now = new Date(), diff = now - d;
    if (diff < 60 * 60 * 1000) return Math.max(1, Math.round(diff / 60000)) + " min";
    if (d.toDateString() === now.toDateString()) return d.toLocaleTimeString("fr-FR", { hour: "2-digit", minute: "2-digit" });
    const y = new Date(now); y.setDate(now.getDate() - 1);
    if (d.toDateString() === y.toDateString()) return "Hier";
    if (diff < 6 * 24 * 3600 * 1000) { const w = d.toLocaleDateString("fr-FR", { weekday: "long" }); return w[0].toUpperCase() + w.slice(1); }
    return d.toLocaleDateString("fr-FR", { day: "numeric", month: "short" });
  }
  function renderHistory() {
    const prevInput = historyEl.querySelector("input");
    const q = prevInput ? prevInput.value : "";
    const hadFocus = prevInput && document.activeElement === prevInput;
    clear(historyEl);
    const input = h("input", { type: "search", placeholder: "Rechercher une conversation", "aria-label": "Rechercher une conversation", value: q });
    input.value = q;
    input.addEventListener("input", () => { clearTimeout(histTimer); histTimer = setTimeout(() => post("history.search", { query: input.value }), 120); renderHistoryList(); });
    historyEl.appendChild(h("div", { class: "search" }, icon("search"), input,
      h("button", { class: "btn-s h-new", type: "button", onclick: (e) => askWhileWorking(e.currentTarget, null, () => { toggleHistory(false); post("newChat"); }) }, icon("plus"), "Nouveau")));   // QC chat 12
    historyEl.appendChild(h("div", { class: "hlist", role: "group", "aria-label": "Conversations", style: "display:flex;flex-direction:column;gap:4px" }));
    historyEl.addEventListener("keydown", histKeys);
    renderHistoryList();
    if (hadFocus) { input.focus(); input.setSelectionRange(q.length, q.length); }
  }
  function histKeys(e) {
    if (e.key !== "ArrowDown" && e.key !== "ArrowUp") return;
    const rows = Array.from(historyEl.querySelectorAll(".hrow, input"));
    const i = rows.indexOf(document.activeElement);
    if (i < 0) return;
    e.preventDefault();
    const n = rows[Math.max(0, Math.min(rows.length - 1, i + (e.key === "ArrowDown" ? 1 : -1)))];
    n.focus();
  }
  function renderHistoryList() {
    const list = historyEl.querySelector(".hlist");
    if (!list) return;
    clear(list);
    const input = historyEl.querySelector("input"); input.removeAttribute("aria-describedby");   // QC chat 17: set again with its line
    const q = (input.value || "").toLowerCase();
    const items = ((S.history && S.history.items) || []).filter((it) => !q || (it.title + " " + (it.subtitle || "") + " " + (it.siteLabel || "")).toLowerCase().includes(q));
    if (!S.history) { list.appendChild(h("div", { class: "hnone", text: "Chargement…" })); return; }
    if (!items.length) { list.appendChild(h("div", { class: "hnone", role: "status", text: q ? "Aucune conversation ne contient « " + q + " »." : "Aucune conversation pour l'instant." })); return; }
    const mine = items.filter((i) => i.thisSite), others = items.filter((i) => !i.thisSite);
    const row = (it, other) => h("button", { class: "hrow", type: "button", "data-hid": it.id, "aria-current": it.current ? "true" : null,
      onclick: (e) => askWhileWorking(e.currentTarget, it.title, () => { post("history.select", { id: it.id }); toggleHistory(false); }, !!it.current) },   // QC chat 12
      agentIcon({ icon: it.agentIcon, id: it.agentIcon }),
      h("span", { class: "grow" }, h("span", { class: "t", text: it.title }), h("span", { class: "s", title: other && it.siteLabel ? it.siteLabel : null, text: other ? [isStr(it.folderName, 200) && it.folderName || it.siteLabel, it.subtitle].filter(Boolean).join(" · ") : it.subtitle || "" })),
      it.running ? h("span", { class: "live" }, h("i"), "En cours") : h("span", { class: "when", text: relTime(it.updatedAt) }));
    // B 1.8 (Paper 156L-0): the project folder's name rather than the address — « 127.0.0.1:5173 » does not say what it is
    const here = folderName(S.st.folder) || (S.st.site ? S.st.site.label : "");
    if (mine.length) { list.appendChild(h("div", { class: "hsec", text: "Ce site" + (here ? " · " + here : "") })); mine.forEach((i) => list.appendChild(row(i, false))); }
    if (others.length) { list.appendChild(h("div", { class: "hsec" + (mine.length ? " next" : ""), text: "Autres sites" })); others.forEach((i) => list.appendChild(row(i, true))); }
    if (!q) list.appendChild(histLimit(input));   // QC chat 17: not during a search
    busyPlace();   // QC chat 12: the question follows its row, redrawn (« En cours » changes while the agent works)
  }

  // QC chat 17 (Designer, board « Limite des 200 conversations »): the store keeps the 200 most recent conversations, all
  // sites together; the history's last line says so (12/16, white 50 %, 12 8 4, it scrolls with the list). From 190 on:
  // white, the count in 500, the next one deleted (its site, its date), how to keep it, and a button that opens it (24
  // high, #292929, 13 500; a long title cut by « … » on one line, whole in the tooltip). Near the limit it also describes
  // the search field. No motion of its own: it comes with the list.
  function histLimit(input) {
    const H = S.history, max = H.max || 200, total = H.total, o = H.oldest;
    const el = h("div", { class: "hlimit", id: "hlimit" });
    if (!o || total == null || total < max - 10) { el.textContent = tr("chat_hist_limit", cbNum(max)); return el; }
    el.classList.add("near");
    const t = Date.parse(o.updatedAt);
    const when = t ? new Intl.DateTimeFormat(L10N.en ? "en-US" : "fr-FR", { day: "numeric", month: "short" }).format(new Date(t)) : "";
    const [a, z] = tr("chat_hist_limit_near", "\u0000", o.title, o.siteLabel, when).split("\u0000");
    const p = h("p", null, a, h("b", { text: tr("chat_hist_limit_count", cbNum(total), cbNum(max)) }), z || "");
    const [x, y] = tr("chat_hist_open", "\u0000").split("\u0000");
    const tl = h("span", { class: "hl-t", text: o.title });
    const btn = h("button", { class: "hl-open", type: "button", "data-hlid": o.id, "aria-label": tr("chat_hist_open", o.title),
      onclick: () => o.thisSite ? askWhileWorking(btn, o.title, () => { post("history.select", { id: o.id }); toggleHistory(false); }, false)
                                : (post("history.openOldest", { id: o.id }), toggleHistory(false)) }, h("span", { text: x }), tl, h("span", { text: y || "" }));
    cbTipBind(btn, () => (tl.scrollWidth > tl.clientWidth + 0.5 ? o.title : ""));
    el.append(p, btn);
    input.setAttribute("aria-describedby", "hlimit");
    return el;
  }

  // ---------------------------------------------------------------- header
  function renderHeader() {
    const c = S.st.conversation;
    clear(hdLogo).appendChild(agentIcon(curAgent()));
    hdLogo.firstChild.style.cssText = "width:16px;height:16px";
    hdTitleText.textContent = c && c.title ? c.title : "Nouveau chat";
    const src = c && c.source;
    hd.classList.toggle("with-source", !!src);
    hdSource.hidden = !src;
    hdSource.textContent = src || "";
    hdSource.setAttribute("aria-label", src ? "Ouvrir " + src : "");
    renderGauge();
    const canRename = !!(c && ID.test(String(c.id || "")));
    hdTitle.tabIndex = canRename ? 0 : -1;   // a new chat's title has nothing to rename: not a Tab stop
    if (canRename) hdTitle.setAttribute("aria-description", "Double-clic ou F2 pour renommer"); else hdTitle.removeAttribute("aria-description");
  }

  // Track A's level (viewBox units, the disc's 10 of height): 10 × p from the bottom, at least 8 % once a measure says
  // something is used; 0 before that (ring alone). Rising: 200 ms; going down (after a summary): 400 ms, amber fading to
  // white over 200 ms at the same time; « Réduire les animations »: no motion.
  // The glide is only for the same chat's level changing (up after a message, down after a summary). Any other new value
  // is shown at once, level and colour (Designer, 15 Dec 2026: otherwise one would think the memory moved): the first value,
  // another conversation (thread.reset: switching, new chat, a saved chat opened, the layout switched, the panel reopened),
  // another agent / model / window size (the key below), a `hello` sent again.
  let gaugeLevel = -1, gaugeKey = "", gaugeSnapNext = true, gaugeHideRaf = 0, gaugeHideTimer = 0, gaugeUsed = -1, gaugeSize = -1;
  function gaugeLevelOf(u) { return u.used > 0 ? Math.max(0.08, Math.min(1, u.used / u.size)) : 0; }
  const gaugeKeyOf = (u) => { const c = S.st.conversation; return [c && c.id || "", S.st.agentId || "", S.st.model || "", u.size].join("\u0001"); };
  function gaugeOff() {
    if (gaugeHideRaf) { cancelAnimationFrame(gaugeHideRaf); clearTimeout(gaugeHideTimer); }
    gaugeHideRaf = 0; gaugeHideTimer = 0;
    if (S.usage) return;
    gauge.classList.add("off"); gaugeLevel = -1; gauge.removeAttribute("aria-label");
    if (tipOn === gauge) tipHide();
  }
  function renderGauge(fromHost) {
    const u = S.usage;
    if (!u) {
      // a reset is followed at once by the new chat's usage when it is known: the gauge goes only if none came before the
      // next image (no blink between the two); its next value is drawn at once
      gaugeSnapNext = true;
      // (a timer too: a WebView that draws nothing — hidden, covered — runs no animation frame)
      if (!gauge.classList.contains("off") && !gaugeHideRaf) { gaugeHideRaf = requestAnimationFrame(gaugeOff); gaugeHideTimer = setTimeout(gaugeOff, 100); }
      return;
    }
    if (gaugeHideRaf) { cancelAnimationFrame(gaugeHideRaf); clearTimeout(gaugeHideTimer); gaugeHideRaf = 0; gaugeHideTimer = 0; }
    gauge.classList.remove("off");
    const pct = Math.max(0, Math.min(100, Math.round((u.used / u.size) * 100)));
    // the words: « 100 % » and « résumé en cours » only when it is really full (from 99.5 % it rounded to 100 before);
    // the colour, the level and the warning keep `pct` as it was
    const full = u.used >= u.size, said = full ? 100 : Math.min(99, pct);
    const level = gaugeLevelOf(u);
    const tf = "translateY(" + (10 * (1 - level)).toFixed(3) + "px)";
    // another agent / model (a `state`) re-renders the old value first: the snap waits for the value that comes with it
    const key = gaugeKeyOf(u);
    if (key !== gaugeKey) { gaugeKey = key; gaugeSnapNext = true; }
    const same = level === gaugeLevel && u.used === gaugeUsed && u.size === gaugeSize;
    const snap = gaugeLevel < 0 || (gaugeSnapNext && !same);
    // pending until a value changes, or until the host's own usage says the value is unchanged (nothing moved)
    if (snap || (same && fromHost)) gaugeSnapNext = false;
    gaugeUsed = u.used; gaugeSize = u.size;
    gauge.classList.toggle("snap", snap);
    gauge.classList.toggle("down", !snap && level < gaugeLevel);
    gaugeLvl.style.transform = tf;
    gauge.classList.toggle("high", pct > 80);   // Paper: amber strictly above 80 % (80 stays white, 81 turns amber)
    if (snap) { void gauge.getBoundingClientRect(); gauge.classList.remove("snap"); }
    gaugeLevel = level;
    // bubble (Paper, row A): « Mémoire du chat · 2 % » / « 4k / 200k · se résume à 100 % »; at 100 %: « … · résumé en cours »
    const k = (n) => (n >= 1000 ? Math.round(n / 1000) + "k" : String(n));
    gaugeTip1.textContent = tr("chat_cb_gauge_name", said);
    gaugeTip2.textContent = tr(full ? "chat_cb_gauge_full" : "chat_cb_gauge_detail", k(u.used), k(u.size));
    // its accessible name says both lines of the bubble (whole sentences in the catalogue, one per state)
    gauge.setAttribute("aria-label", tr(full ? "chat_cb_gauge_label_full" : "chat_cb_gauge_label_detail", said, cbNum(u.used), cbNum(u.size)));
    placeGaugeTip();
    if (pct > 80 && !S.usageWarned) { S.usageWarned = true; say(tr("chat_cb_gauge_warn")); }
    if (pct <= 80) S.usageWarned = false;
  }

  // ---------------------------------------------------------------- timers
  let ticker = 0;
  function tick() {
    let any = false;
    for (const t of S.turns.values()) if (t.running) { any = true; t.workEl.lastChild.textContent = (t.b ? dur : cbDur)(Date.now() - t.start); }
    if (any && !ticker) ticker = setInterval(tick, 1000);
    if (!any && ticker) { clearInterval(ticker); ticker = 0; }
  }

  // ---------------------------------------------------------------- validation
  const isStr = (x, max) => typeof x === "string" && x.length <= (max || 100000);
  function validElement(e) {
    if (!e || !ID.test(e.id) || !isStr(e.label, 300)) return false;
    if (e.thumb != null && !(isStr(e.thumb, 350000) && IMG.test(e.thumb))) e.thumb = null;
    if (!KINDS.includes(e.kind)) e.kind = "block";
    return true;
  }
  const validAttachment = (a) => a && ID.test(a.id) && isStr(a.name, 260) && isStr(a.thumb, 350000) && IMG.test(a.thumb);
  function validArgs(a) {
    if (!a || typeof a !== "object" || Array.isArray(a)) return null;
    const out = {};
    for (const k of ["command", "pattern", "path", "url"]) if (isStr(a[k], 2000) && a[k].trim()) out[k] = a[k].replace(/\s+/g, " ").trim();
    return Object.keys(out).length ? out : null;
  }
  function validDiff(d, max) {
    max = max || 400;
    if (!d || !isStr(d.path, 1000) || !Array.isArray(d.lines)) return null;
    return { path: d.path, added: d.added | 0, removed: d.removed | 0, truncated: !!d.truncated || d.lines.length > max,
             lines: d.lines.filter((l) => l && isStr(l.text, 4000) && ["+", "-", " ", "@"].includes(l.op)).slice(0, max) };
  }
  const REQ = {
    "thread.reset": (m) => Array.isArray(m.items), "thread.append": (m) => Array.isArray(m.items),
    "message.user": (m) => ID.test(m.id) && isStr(m.text), "turn.start": (m) => ID.test(m.turnId),
    "message.agentChunk": (m) => ID.test(m.turnId) && ID.test(m.messageId) && isStr(m.text, 1000000),
    thought: (m) => ID.test(m.turnId) && ID.test(m.id) && (m.text == null || isStr(m.text, 1000000)),
    toolCall: (m) => ID.test(m.turnId) && ID.test(m.id) && isStr(m.title || "", 2000), toolCallUpdate: (m) => ID.test(m.id),
    plan: (m) => ID.test(m.turnId) && ID.test(m.id) && Array.isArray(m.entries),
    "permission.request": (m) => ID.test(m.requestId) && isStr(m.title, 2000), "permission.cancel": (m) => ID.test(m.requestId),
    "turn.end": (m) => ID.test(m.turnId), "turn.undone": (m) => ID.test(m.turnId),
    error: (m) => ID.test(m.id) && isStr(m.title, 500), strip: (m) => ID.test(m.id), queue: (m) => Array.isArray(m.items),
    history: (m) => Array.isArray(m.items), "element.attached": (m) => validElement(m.element), "attachment.added": (m) => validAttachment(m.attachment),
    "pick.state": (m) => typeof m.active === "boolean", "bubble.shown": () => true, "bubble.region": (m) => Number.isSafeInteger(m.seq) && m.seq > 0, "bubble.side": (m) => m.phase === "out" || m.phase === "in", mentions: (m) => isStr(m.query, 200), commands: (m) => Array.isArray(m.items),
    usage: (m) => Number.isFinite(m.used) && Number.isFinite(m.size) && m.used >= 0 && m.size >= 0,
    layout: (m) => m.mode === "panel" || m.mode === "bubble",
    "changes.diff": (m) => ID.test(m.turnId) && Array.isArray(m.diffs), "edit.files": (m) => ID.test(m.messageId) && Array.isArray(m.files), "edit.failed": (m) => ID.test(m.messageId), state: (m) => true, hello: (m) => true, focus: () => true, "copy.done": () => true, "pointer.leave": () => true,
  };

  // ---------------------------------------------------------------- dispatch
  const H = {
    hello(m) {
      // Saut #18: sent again when « Réduire les animations » changes — the class follows it both ways
      document.documentElement.classList.toggle("reduce-motion", !!m.reducedMotion); app.removeAttribute("aria-busy");
      S.hostShown = m.bubbleShown === true;   // saut #2: this host says when it shows the bubble (`bubble.shown`)
      S.regionAck = m.regionAck === true;   // region handshake: this host says when the region of a `bubble.size` is set
      if (!S.regionAck) for (const w of regionWaits.slice()) regionRun(w);
      gaugeSnapNext = true;   // the panel greeted again (reopened): the gauge's next value is drawn at once
      // B 1.10: the browser's own words for the compact turn (src/i18n-catalog.inc, chat_cb_*), in its language
      L10N.en = m.locale === "en";
      if (m.strings && typeof m.strings === "object" && !Array.isArray(m.strings)) {
        const out = {};
        // every id the host sends (PanelStrings: chat_cb_*, and the quality pass's chat_rw_*, chat_edit_*, chat_mode_*,
        // agents_action_update…): only chat_cb_* were kept, so an English browser showed the pass's words in French
        for (const k of Object.keys(m.strings).slice(0, 1000)) if (/^[a-z][a-z0-9_]{1,60}$/.test(k) && isStr(m.strings[k], 400)) out[k] = m.strings[k];
        L10N.strings = out;
      }
    },
    state(m) {
      const keys = ["site", "folder", "folderSuggestion", "askFolder", "agents", "agentId", "model", "efforts", "effort", "modes", "mode", "conversation", "running", "suggestions", "capabilities", "disabledReason"];
      holdModelLists(m);   // the model menu open: its lists and the chosen model wait for its closing
      if ("folder" in m && m.folder && m.folder.path !== (S.st.folder && S.st.folder.path)) for (const k of Array.from(S.strips.keys())) if (S.strips.get(k).errorId) S.strips.delete(k);   // QC chat 1: a folder chosen
      for (const k of keys) if (k in m) S.st[k] = m[k];
      app.classList.toggle("turn-on", !!S.st.running);   // QC chat 13: no pencil while the agent works
      if (S.st.running && rwAsk && rwAsk.state !== "wait") rwClose(false);   // QC chat 14: nor a « Revenir » question
      S.st.agents = (S.st.agents || []).filter((a) => a && ID.test(a.id) && isStr(a.name, 100));
      if (!S.st.agentId && S.st.agents[0]) S.st.agentId = S.st.agents[0].id;
      renderHeader(); renderComposerBar(); updateView(); renderDock(); refreshWaiting();
      if (S.historyOpen) renderHistoryList();
      // Designer (17 Dec 2026): the agent finished while « … travaille encore » was asked: it closes with its drawn exit, what
      // was asked does not start, nothing on screen; « L’agent a terminé. » politely, the focus back on its button (after the
      // history is drawn again: its row is a new one)
      if (!S.st.running && busyAsk) { busyClose(true); say(tr("chat_busy_finished")); }
      refreshModelMenu();   // #128 v2: an open model menu follows what is not held (a provider's state), never a new list
    },
    // B 1.8: the page's layout — the panel on the right (default) or the comment-mode bubble. Sent at each opening and switch.
    layout(m) {
      const was = S.lay.mode;
      S.lay.mode = m.mode;
      S.lay.maxW = Math.max(240, Math.min(320, Number.isFinite(m.maxWidth) && m.maxWidth > 0 ? Math.floor(m.maxWidth) : 320));   // R20: 320 px (user's decision over Paper's 305)
      S.lay.maxH = Math.max(104, Number.isFinite(m.maxHeight) && m.maxHeight > 0 ? Math.floor(m.maxHeight) : 520);
      S.lay.side = ["right", "left", "below", "above", "inside"].includes(m.side) ? m.side : "right";
      if (m.mode !== "bubble" || (isStr(m.elementKey, 1000) ? m.elementKey : "") !== S.lay.elementKey || (isStr(m.element, 300) ? m.element : "") !== S.lay.element) outboxEnd();
      S.lay.element = isStr(m.element, 300) ? m.element : "";
      S.lay.elementKey = isStr(m.elementKey, 1000) ? m.elementKey : "";
      if (m.room && typeof m.room === "object") { const r = {}; for (const k of ["top", "right", "bottom", "left"]) if (Number.isFinite(m.room[k])) r[k] = Math.max(0, Math.floor(m.room[k])); S.lay.room = r; }
      else if (m.open !== false) S.lay.room = null;   // F6: a stable key of the element (selector or source)
      const dim = (o) => (o && Number.isFinite(o.width) && Number.isFinite(o.height) ? { w: Math.floor(o.width), h: Math.floor(o.height) } : null);
      if (m.resizeMax !== undefined) S.lay.rMax = dim(m.resizeMax);   // R40: the largest size from the anchored corner
      if (m.resizeMin !== undefined) S.lay.rMin = dim(m.resizeMin);
      applyLayout(was !== m.mode);
      if (!BUB()) { applyInset(null); return; }
      // B 1.9: an opening layout is acknowledged (`bubble.size`, even unchanged). A layout with `open: false` is the
      // host's answer to a `bubble.size` (granted `inset`, new bounds): the page answers it only if what it wants changed.
      const opening = m.open !== false;
      if (opening) { closeMenu(); bTipHide(); }
      applyInset(m.inset, m.height);
      if (opening) bOpen();
      updateView();
      if (opening) ackSoon(); else publishSize();
    },
    "thread.reset"(m) {
      const conv = isStr(m.conversationId, 128) ? m.conversationId : "";
      edBeforeReset(conv);   // QC chat 13
      stashDraft();
      resetThread();
      // H1's measure (opening < 150 ms): a long conversation draws its last exchanges first — what the bubble shows, at the
      // end — and the older ones right after the first image, put above without moving what is seen
      const gen = ++resetGen;
      const cut = firstCut(m.items);
      if (cut > 0) {
        const older = m.items.slice(0, cut);
        const lastOlderAt = older.filter((it) => it && it.type === "message.user").map((it) => Date.parse(it.at) || 0).pop() || 0;
        S.lastAt = lastOlderAt;
        H["thread.append"]({ items: m.items.slice(cut) });
        requestAnimationFrame(() => setTimeout(() => { if (gen === resetGen) prependOlder(older); }, 0));
      } else H["thread.append"](m);
      restoreDraft(draftKeyFor(conv, !log.firstChild));
      // M11 (review): a replayed turn with no end while nothing runs (the browser was closed during it) ends as stopped
      if (!S.st.running) for (const t of Array.from(S.turns.values())) if (t.running) { S.replay = true; try { onTurnEnd({ turnId: t.id, stopReason: "cancelled", interrupted: true }); } finally { S.replay = false; } }
      renderDock(true); placeholder(); updateView();
      scroller.scrollTop = scroller.scrollHeight; ackNow();
      requestAnimationFrame(() => { scroller.scrollTop = scroller.scrollHeight; });
    },
    "thread.append"(m) {   // (see also prependOlder: the older part of a long conversation, put above after the first image)
      S.replay = true;
      try { for (const it of m.items) if (it && typeof it.type === "string" && it.type !== "thread.reset" && it.type !== "thread.append") receive(Object.assign({ v: V }, it)); }
      finally { S.replay = false; }
      for (const t of S.turns.values()) if (t.cbt && t.running) t.cbt.sync(true);   // compact B: a turn still running shows its live thread, as is
      flushRender(); updateView();
    },
    "message.user": onUser,
    // R42: « Passé à Opus 5.5 · Moyen » — a model or a provider changed in the same chat (sent live, kept in the thread)
    "model.switch"(m) {
      const a = isStr(m.agentId, 128) ? agentById(m.agentId) : null;
      const who = isStr(m.model, 100) && m.model ? m.model : isStr(m.agentName, 100) && m.agentName ? m.agentName : a ? a.name : "";
      if (!who) return;
      const eff = isStr(m.effort, 100) || isStr(m.effortId, 100) ? turnEffort(effortName(m.effortId || "", m.effort || m.effortId || "")) : "";
      add(h("div", { class: "marker mswitch", role: "note", text: "Passé à " + [who, isStr(m.model, 100) && m.model ? eff : ""].filter(Boolean).join(" · ") }), !S.replay);
      S.switched = true;
      if (!S.replay) say("Passé à " + who + ".");
    },
    "turn.start"(m) {
      const t = S.turns.get(m.turnId);
      if (t) { updateTurnHead(t, isStr(m.model, 100) ? m.model : null, isStr(m.effort, 100) ? m.effort : null, ID.test(m.agentId || "") ? m.agentId : null); return; }
      newTurn(m.turnId, isStr(m.model, 100) ? m.model : null, isStr(m.effort, 100) ? m.effort : null, m.at, ID.test(m.agentId || "") ? m.agentId : null);
    },
    "message.agentChunk": onChunk, thought: onThought, toolCall: onToolCall, toolCallUpdate: onToolUpdate, plan: onPlan,
    "permission.request": onPermission,
    "permission.cancel"(m) {
      // withdrawn unanswered (the turn was stopped while the card waited): if its step then fails, it never happened
      const p = S.perms.find((x) => x.requestId === m.requestId), r = p && p.toolCallId ? S.tools.get(p.toolCallId) : null;
      if (r) { r.x.dropped = true; if (r.x.status === "failed") r.x.refused = true; }
      S.perms = S.perms.filter((x) => x.requestId !== m.requestId); permViewGone(); refreshWaiting(); renderDock(true);
    },
    "turn.end": onTurnEnd, "turn.undone": onUndone, error: onError,
    strip(m) {
      if (m.clear) S.strips.delete(m.id);
      else S.strips.set(m.id, { id: m.id, tone: ["danger", "info", "neutral"].includes(m.tone) ? m.tone : "neutral", text: String(m.text || ""), action: m.action && ID.test(m.action.id) && isStr(m.action.label, 80) ? m.action : null });
      renderDock();
      const s = S.strips.get(m.id); if (s && s.tone === "danger") shout(s.text);
    },
    queue(m) {
      S.queue = m.items.filter((q) => q && ID.test(q.id) && isStr(q.text)).map((q) => ({ id: q.id, text: q.text, after: isStr(q.after, 300) ? q.after : "" }));
      if (isStr(m.more, 80)) S.queueMore = m.more;
      for (const q of S.queue) outboxEnd(q.text);
      renderDock();
    },
    history(m) {
      const o = m.oldest && ID.test(m.oldest.id) && isStr(m.oldest.title, 300) ? { id: m.oldest.id, title: m.oldest.title, siteLabel: isStr(m.oldest.siteLabel, 300) ? m.oldest.siteLabel : "", updatedAt: isStr(m.oldest.updatedAt, 40) ? m.oldest.updatedAt : "", thisSite: m.oldest.thisSite === true } : null;
      S.history = { items: m.items.filter((i) => i && ID.test(i.id) && isStr(i.title, 300)), query: m.query,
                    total: Number.isInteger(m.total) && m.total >= 0 ? m.total : null, max: Number.isInteger(m.max) && m.max > 0 ? m.max : 200, oldest: o };   // QC chat 17
      if (S.historyOpen) renderHistoryList();
    },
    "element.attached"(m) {
      if (BUB()) return;   // cv4 R35 / R7: the bubble's element is implicit — a chip never lands in a bubble
      if (S.cEls.has(m.element.id)) return;
      S.cEls.set(m.element.id, m.element);
      insertNodeAtCaret(chipNode(m.element, true)); updateSend();
      S.picking = false; renderComposerBar();
      say("Élément " + m.element.label + " ajouté.");
    },
    "attachment.added"(m) { S.cAtt.set(m.attachment.id, m.attachment); clearComposerErrors(); renderThumbs(); updateSend(); say("Image " + m.attachment.name + " jointe."); },
    "pick.state"(m) { S.picking = m.active; renderComposerBar(); },   // B 1.7: the button's aria-pressed says it (the browser announces the change)
    mentions(m) { S.mentions = { query: m.query, elements: (m.elements || []).filter(validElement), files: (m.files || []).filter((f) => f && isStr(f.path, 1000)) }; if (S.menu && S.menu.combo === "@" && mentionCtx) openMentionMenu(mentionCtx.q, mentionCtx.node, mentionCtx.offset); },
    commands(m) { S.commands = m.items.filter((c) => c && isStr(c.name, 80) && /^[\w-]+$/.test(c.name)); },
    "edit.files": onEditFiles, "edit.failed": onEditFailed,   // QC chat 13
    focus() {
      app.classList.remove("b-out");
      // SEC-23: the card, never its « Autoriser ». (Until O10 the card was drawn again — and focused again — by each request
      // sent again; kept as it is now, it would have stayed on « Autoriser » after the host's `focus` of a reopening.)
      if (S.perms.length) { const c = dock.querySelector(".perm, .bperm"); if (c && !c.contains(document.activeElement)) c.focus(); }
      else if (BUB() && S.bview) { const x = bviewEl.querySelector(".bview-x"); if (x) x.focus(); }
      else if (BUB() && S.st.running) app.focus({ preventScroll: true });   // no input during a turn (after an error the input is out of sight but takes what is written: H1 monkey #29)
      else cin.focus();
    },
    "copy.done": onCopyDone, "annotation.where": onAnnWhere, "changes.diff": onChangesDiff,
    usage(m) { S.usage = m.size > 0 ? { used: Math.min(m.used, m.size), size: m.size } : null; renderGauge(true); },
    // M2 / F4 (review): a real closing decided by the host (click elsewhere, element gone, mode switch, Échap): the surface goes at
    // once (no animation), inert and hidden from screen readers; the draft is put aside and the thread emptied, so the next
    // opening can never show the old conversation, even for one image before its thread.reset
    "bubble.hidden"() {
      if (!BUB()) return;
      if (swapTimer || swapDone || app.style.opacity) {   // a change of side in progress: its exit goes on from what is on screen
        clearTimeout(swapTimer); clearTimeout(swapDone); swapTimer = swapDone = 0;
        app.style.transition = ""; app.style.transform = ""; app.style.opacity = "";
      }
      closeMenu(); bTipHide(); tipHide(); chipHover(null, false);
      clearTimeout(bWaitTimer); bWaitTimer = 0; S.bShown = false;
      const shown = !app.classList.contains("b-gone") && !app.classList.contains("b-wait");
      app.classList.remove("b-in", "b-wait"); app.classList.add("b-out");
      app.inert = true; app.setAttribute("aria-hidden", "true");
      lastSize = "";
      clearTimeout(bGoneTimer); bGoneTimer = setTimeout(() => bGoneNow(true), shown ? 130 : 0);
      if (!shown) bGoneNow(true);   // nothing was on screen: emptied at once, as before
    },
    // Saut #2: the host shows the surface now (its region set): the entrance starts with what is seen
    "bubble.shown"() { if (BUB()) bShownNow(); },
    "bubble.region"(m) { regionSet(m.seq); },   // region handshake: the region of that `bubble.size` is set (whenRegion)
    // Bubble changing side (Designer, 15 Dec 2026: it never passes over its element): see bSwap
    "bubble.side"(m) { if (BUB()) bSwap(m.phase, m.side, m.moved === true); },
    "pointer.leave"() { tipHide(); chipHover(null, false); },   // B 1.5: the host saw the cursor leave the panel
  };
  function receive(m) {
    if (typeof m === "string") { try { m = JSON.parse(m); } catch (e) { warn("bad json"); return; } }
    if (!m || typeof m !== "object" || typeof m.type !== "string") { warn("bad message"); return; }
    if (m.v !== V) { if (!S.fatal) { S.fatal = true; clear(app).appendChild(h("div", { class: "fatal", role: "alert", text: "Le panneau n'est pas à jour. Fermez-le puis rouvrez-le." })); } return; }
    if (S.fatal) return;
    const fn = H[m.type];
    if (!fn) return; // unknown type: ignored by contract
    if (REQ[m.type] && !REQ[m.type](m)) { warn("invalid " + m.type); return; }
    try { fn(m); } catch (e) { post("panel.log", { level: "error", message: (m.type + ": " + (e && e.stack || e)).slice(0, 2000) }); }
    if (!S.replay) publishSize();   // bubble: the height follows the content (no-op in the panel)
  }

  // ---------------------------------------------------------------- « Ton agent » (worker B): the first message's block
  // Paper « Onboarding agents — Ton agent (maquette prête) » › 22N3-0 « Chat — premier message, rien n'est prêt », its rows'
  // states as the Designer set them for Réglages › Agents (an icon and the words, no coloured dot; one strong button on the
  // missing action). The host (src/chat-ton-agent.h) sends `agents.setup` from the agents' one status — every word from its
  // catalogue — and the block shows on an empty chat while no agent is ready, in the panel and in the bubble. A row's
  // strong button is that agent's: install (its click is the consent), sign in; « Annuler » (neutral) while signing in;
  // « Réessayer » (neutral) and « Installer moi-même ↗ » after a failure.
  let TA = null, taIcons = 0;
  const TA_INKS = ["grey", "accent", "danger"], TA_ACTS = ["install", "signIn", "retry", "cancel"], TA_ICONS = ["download", "wifi", "error", "check"];
  function tasShown() { return !!(TA && TA.show) && !S.st.disabledReason; }
  function validTa(m) {
    if (typeof m.show !== "boolean" || !Array.isArray(m.rows) || m.rows.length > 4 || !isStr(m.title, 200) || !isStr(m.body, 400) || !isStr(m.note, 400)) return null;
    const rows = [];
    for (const r of m.rows) {
      if (!r || !["claude", "codex"].includes(r.id) || !isStr(r.name, 60) || !TA_INKS.includes(r.ink) || !isStr(r.status, 200)) return null;
      const a = r.action && TA_ACTS.includes(r.action.id) && isStr(r.action.label, 60) ? { id: r.action.id, label: r.action.label, strong: !!r.action.strong } : null;
      const cp = r.copy && typeof r.copy.ok === "boolean" && isStr(r.copy.text, 200) ? { ok: r.copy.ok, text: r.copy.text, detail: isStr(r.copy.detail, 300) ? r.copy.detail : "" } : null;   // QC chat 9
      rows.push({ id: r.id, name: r.name, icon: TA_ICONS.includes(r.icon) ? r.icon : "", ink: r.ink, status: r.status, animate: r.animate === true,
                  note: isStr(r.note, 300) ? r.note : "", manual: isStr(r.manual, 80) ? r.manual : "", action: a,
                  reason: isStr(r.reason, 400) ? r.reason : "", detail: isStr(r.detail, 300) ? r.detail : "", manualFirst: r.manualFirst === true, copy: cp });   // QC chat 5
    }
    return { show: m.show, title: m.title, body: m.body, note: m.note, accent: /^#[0-9A-Fa-f]{6}$/.test(m.accent || "") ? m.accent : "", hint: isStr(m.hint, 200) ? m.hint : "", rows };
  }
  // « Installation… »: the Downloads button's morph (design/lottie/download-progress.py: the same strokes, frames and loop —
  // the tray's arms curl into a ring in 233 ms while the arrow drops in, then the arrow bobs 12 units in 1.3 s), drawn in
  // SVG in the row's ink; a clear band is cut around the arrow where it crosses the ring. Reduced motion: the still icon.
  function installingIcon() {
    if (isReduced()) return icon("ta-download", "tas-i");
    const id = "tasCut" + (++taIcons);   // no « - »: SMIL reads « a-b.end » as an offset
    const el = (tag, attrs, ...kids) => { const n = document.createElementNS(SVGNS, tag); for (const k in attrs) n.setAttribute(k, attrs[k]); for (const c of kids) n.appendChild(c); return n; };
    const TRAY = "M216 144C216 144 216 208 216 208C216 208 128 208 128 208C128 208 40 208 40 208C40 208 40 144 40 144";
    const RING = "M128 40C176.601 40 216 79.399 216 128C216 176.601 176.601 216 128 216C79.399 216 40 176.601 40 128C40 79.399 79.399 40 128 40";
    const SETTLE = ".45 0 .15 1", SINE = ".45 0 .55 1";
    const arrow = (w, tag) => el("g", {}, el("path", { d: "M128 32L128 140", "stroke-width": w }), el("path", { d: "M88 100L128 140L168 100", "stroke-width": w }),
      el("animateTransform", { attributeName: "transform", type: "translate", values: "0 0;0 30", dur: "0.2333s", fill: "freeze", calcMode: "spline", keyTimes: "0;1", keySplines: SETTLE, id: id + tag.slice(1) }),
      el("animateTransform", { attributeName: "transform", type: "translate", values: "0 30;0 42;0 30", keyTimes: "0;0.5;1", dur: "1.3s", begin: id + tag.slice(1) + ".end", repeatCount: "indefinite", calcMode: "spline", keySplines: SINE + ";" + SINE }));
    const mask = el("mask", { id, maskUnits: "userSpaceOnUse", x: "0", y: "0", width: "256", height: "256" }, el("rect", { width: "256", height: "256", fill: "#FFFFFF" }),
      el("g", { stroke: "#000000", fill: "none", "stroke-linecap": "round", "stroke-linejoin": "round" }, arrow("46", "-m")));
    return el("svg", { viewBox: "0 0 256 256", class: "i tas-i tas-anim", "aria-hidden": "true", focusable: "false" }, el("defs", {}, mask),
      el("g", { mask: "url(#" + id + ")", fill: "none", stroke: "currentColor", "stroke-width": "24", "stroke-linecap": "round", "stroke-linejoin": "round" },
        el("path", { d: TRAY }, el("animate", { attributeName: "d", values: TRAY + ";" + RING, dur: "0.2333s", fill: "freeze", calcMode: "spline", keyTimes: "0;1", keySplines: SETTLE }))),
      el("g", { fill: "none", stroke: "currentColor", "stroke-linecap": "round", "stroke-linejoin": "round" }, arrow("24", "-a")));
  }
  function stateIcon(r) {
    if (!r.icon) return null;
    if (r.animate) return installingIcon();
    return icon(r.icon === "check" ? "check" : "ta-" + r.icon, "tas-i");
  }
  // Cards #10: the host sends the whole block again on every change; drawn again, the « Installation… » morph was moved
  // into a new row — an SVG timeline re-inserted restarts (the tray curled into the ring again, the arrow dropped again).
  // Its rows are now updated in place: the morph never leaves the page while it plays.
  // Cards #11: an install that ends cut from the morph to the still icon in one image; the morph now fades out over the
  // still icon (150 ms, its own colour kept), as the tutorial's ending fades into the error icon.
  // QC chat 5 / 9 (Designer, boards « Raison d'un échec d'installation » and « Installer moi-même, copie visible »): a failed
  // row (its « Réessayer ») says why under its state — the note's 13/17 #8C8C8C, the whole column wide — then its actions on
  // a line of their own (padding-top 6): « Réessayer » (neutral) and the « Installer moi-même ↗ » link 12 apart, or, when
  // trying again cannot help (PowerShell blocked), « Installer moi-même ↗ » as the strong button and « Réessayer » 8 apart;
  // then, once « Installer moi-même » was clicked, the copy line (✓ #2FD1D9 / ✕ #FF7B6E, 14 px, and its words). The row is
  // aligned at the top. The reason's raw cause is in the C5 tooltip (600 ms hover, at once on keyboard focus); none
  // without a cause. The block enters and leaves with its height and opacity, 150 ms (0.23, 1, 0.32, 1).
  const tasFailed = (r) => !!(r.action && r.action.id === "retry");
  function tasFail(r) {
    const kids = [];
    if (r.reason) {
      const rn = h("span", { class: "tas-rn tas-why", text: r.reason });
      if (r.detail) {
        const d = h("span", { class: "sr-only", id: "tas-d-" + r.id, text: r.detail });
        rn.tabIndex = 0; rn.setAttribute("aria-describedby", d.id); cbTipBind(rn, () => r.detail);
        kids.push(rn, d);
      } else kids.push(rn);
    }
    const retry = h("button", { class: "tas-btn", type: "button", "data-tas": r.id, "aria-label": r.action.label + " " + r.name,
                                onclick: () => post("agents.setup.act", { agentId: r.id, action: r.action.id }) }, r.action.label);
    const mine = () => post("agents.setup.manual", { agentId: r.id });
    const acts = !r.manual ? [retry]
      : r.manualFirst ? [h("button", { class: "tas-btn strong", type: "button", "data-tas": "manual-" + r.id, onclick: mine }, r.manual), retry]
      : [retry, h("button", { class: "tas-link", type: "button", "data-tas": "manual-" + r.id, onclick: mine }, r.manual)];
    kids.push(h("div", { class: "tas-acts" + (r.manual && r.manualFirst ? " two" : "") }, acts));
    if (r.copy) kids.push(tasCopyLine(r.copy));
    return h("div", { class: "tas-fail" }, kids);
  }
  function tasCopyLine(c) {
    const tx = h("span", { class: "tas-cp-t", text: c.text });
    const line = h("div", { class: "tas-copy " + (c.ok ? "ok" : "bad"), "data-ok": String(c.ok) }, icon(c.ok ? "check" : "x", "tas-cp-i"), tx);
    if (!c.ok && c.detail) { tx.tabIndex = 0; cbTipBind(tx, () => c.detail); }
    return line;
  }
  // height 0 ↔ its content, opacity 0 ↔ 1, the 2 px gap above it too (as the chat's detailsBlock); reduced motion: at once
  function tasGrow(el, opening, done) {
    if (S.replay || isReduced() || !el.animate || !el.isConnected) { if (done) done(); return; }
    const hgt = el.getBoundingClientRect().height;
    el.style.overflow = "hidden";
    const a = el.animate([{ height: "0px", opacity: 0, marginTop: "-2px" }, { height: hgt + "px", opacity: 1, marginTop: "0px" }],
                         { duration: 150, easing: CB_EASE, fill: opening ? "none" : "forwards", direction: opening ? "normal" : "reverse" });
    a.onfinish = () => { el.style.overflow = ""; if (done) done(); };
  }
  function tasRowKids(r, ic) {
    if (tasFailed(r)) return [h("span", { class: "tas-logo" }, icon(r.id, "tas-l")),
      h("span", { class: "tas-tx" }, h("span", { class: "tas-nm", text: r.name }), h("span", { class: "tas-st " + r.ink }, ic, h("span", { text: r.status })), tasFail(r)), null];
    return [h("span", { class: "tas-logo" }, icon(r.id, "tas-l")),
      h("span", { class: "tas-tx" }, h("span", { class: "tas-nm", text: r.name }),
        h("span", { class: "tas-st " + r.ink }, ic, h("span", { text: r.status })),
        r.note ? h("span", { class: "tas-rn", text: r.note }) : null,
        r.manual ? h("button", { class: "tas-link", type: "button", "data-tas": "manual-" + r.id, onclick: () => post("agents.setup.manual", { agentId: r.id }) }, r.manual) : null),
      r.action ? h("button", { class: "tas-btn" + (r.action.strong ? " strong" : ""), type: "button", "data-tas": r.id, "aria-label": r.action.label + " " + r.name,
                               onclick: () => post("agents.setup.act", { agentId: r.id, action: r.action.id }) }, r.action.label) : null];
  }
  function tasIconOut(old, st) {
    if (S.replay || isReduced() || !old.animate || !old.isConnected) { old.remove(); return; }
    const r = old.getBoundingClientRect(), pr = st.getBoundingClientRect();
    old.style.cssText += ";position:absolute;left:" + (r.left - pr.left) + "px;top:" + (r.top - pr.top) + "px;color:" + getComputedStyle(old).color + ";pointer-events:none";
    old.setAttribute("aria-hidden", "true");
    const a = old.animate([{ opacity: 1 }, { opacity: 0 }], { duration: 150, easing: "ease-out", fill: "forwards" });
    a.onfinish = a.oncancel = () => old.remove();
  }
  function renderTas() {
    const keep = tasEl.contains(document.activeElement) ? document.activeElement.dataset.tas : "";   // a click keeps its place
    const t = TA;
    if (!t) { clear(tasEl); return; }
    if (t.accent) tasEl.style.setProperty("--ta-accent", t.accent); else tasEl.style.removeProperty("--ta-accent");
    const card = tasEl.querySelector(".tas-card");
    const same = !!card && Array.from(card.children).map((n) => n.dataset.row).join() === t.rows.map((r) => r.id).join();
    if (!same) {
      clear(tasEl);
      const rows = t.rows.map((r) => h("div", { class: "tas-row" + (tasFailed(r) ? " fail" : ""), role: "listitem", "data-row": r.id, "data-st": r.icon + "|" + r.animate + "|" + r.ink }, tasRowKids(r, stateIcon(r))));
      tasEl.append(h("h2", { class: "tas-h", id: "tas-h", text: t.title }), h("p", { class: "tas-sub", text: t.body }), h("div", { class: "tas-card", role: "list" }, rows));
      tasEl.setAttribute("aria-labelledby", "tas-h");   // only once its title is there (the audit: no label pointing at nothing)
      tasEl.append(h("p", { class: "tas-note", text: t.note }));
    } else {
      const txt = (sel, v) => { const n = tasEl.querySelector(sel); if (n && n.textContent !== v) n.textContent = v; };
      txt(".tas-h", t.title); txt(".tas-sub", t.body); txt(".tas-note", t.note);
      t.rows.forEach((r, i) => {
        const row = card.children[i], key = r.icon + "|" + r.animate + "|" + r.ink;
        const fresh = tasRowKids(r, null), tx = row.querySelector(".tas-tx"), st = row.querySelector(".tas-st");
        if (!tx || !st) { row.replaceChildren(...tasRowKids(r, stateIcon(r))); row.dataset.st = key; return; }
        // the row's nodes stay in the page (the status line and its icon above all); only what changed is replaced
        txt("[data-row='" + r.id + "'] .tas-nm", r.name);
        st.className = "tas-st " + r.ink;
        const word = st.querySelector(":scope > span"); if (word && word.textContent !== r.status) word.textContent = r.status;
        if (row.dataset.st !== key) {
          const old = st.querySelector(":scope > svg:not(.gone)"), ic = stateIcon(r);
          if (old) { if (old.classList.contains("tas-anim") && ic) { old.classList.add("gone"); tasIconOut(old, st); } else old.remove(); }
          if (ic) st.insertBefore(ic, st.firstChild);
          row.dataset.st = key;
        }
        for (const cls of ["tas-rn", "tas-link"]) { const n = tx.querySelector(":scope > ." + cls); if (n) n.remove(); }
        // QC chat 5 / 9: the failure's block — kept in place while the row stays failed (only the copy line comes, or its
        // words change with a 150 ms fade); it grows in when the row fails, out when it no longer does
        const oldFail = tx.querySelector(":scope > .tas-fail:not(.gone)"), newFail = fresh[1].querySelector(":scope > .tas-fail");
        row.classList.toggle("fail", !!newFail);
        if (oldFail && newFail) {
          const oldCopy = oldFail.querySelector(":scope > .tas-copy"), newCopy = newFail.querySelector(":scope > .tas-copy");
          if (oldCopy && !newCopy) oldCopy.remove();
          for (const n of Array.from(oldFail.children)) if (!n.classList.contains("tas-copy")) n.remove();
          const keepCopy = oldFail.querySelector(":scope > .tas-copy");
          for (const n of Array.from(newFail.children)) { if (n.classList.contains("tas-copy")) continue; keepCopy ? oldFail.insertBefore(n, keepCopy) : oldFail.appendChild(n); }
          if (newCopy && !oldCopy) { oldFail.appendChild(newCopy); tasGrow(newCopy, true); }
          else if (newCopy && oldCopy && (oldCopy.dataset.ok !== newCopy.dataset.ok || oldCopy.textContent !== newCopy.textContent)) {
            oldCopy.replaceWith(newCopy);
            if (!S.replay && !isReduced() && newCopy.animate) newCopy.animate([{ opacity: 0 }, { opacity: 1 }], { duration: 150, easing: "ease-out" });
          }
        } else {
          if (oldFail) { oldFail.classList.add("gone"); oldFail.setAttribute("aria-hidden", "true"); oldFail.inert = true; tasGrow(oldFail, false, () => oldFail.remove()); }
          for (const n of Array.from(fresh[1].children).slice(2)) tx.appendChild(n);
          if (newFail && !oldFail) tasGrow(newFail, true);
        }
        const btn = row.querySelector(":scope > .tas-btn"); if (btn) btn.remove();
        if (fresh[2]) row.appendChild(fresh[2]);
      });
    }
    if (keep) { const b = tasEl.querySelector("[data-tas='" + keep + "']"); if (b) b.focus({ preventScroll: true }); }
  }
  REQ["agents.setup"] = (m) => !!validTa(m);
  H["agents.setup"] = (m) => {
    // The block shows or goes, or changes while shown: the view and the dock follow (it leaves once an agent is ready:
    // the empty chat follows). Otherwise nothing is redrawn — only the send hint's words — so a bubble opening publishes
    // its size once, with its conversation (journeys C1, night of 25/11: it flashed empty at 105 px, then 256 px).
    const shownBefore = tasShown();
    // 2nd defect of 25 Nov (Fix's « absent » check: typed, « Installer », « Se connecter », ready, Entrée did nothing): the
    // keys were on the block's button, gone with the block — Entrée fell on the page's body. The block leaving takes the
    // keys back to the input when they were on it or nowhere: Entrée sends what waited there.
    const keysOnBlock = tasEl.contains(document.activeElement) || document.activeElement === document.body || !document.activeElement;
    TA = validTa(m);
    if (TA && TA.accent) document.documentElement.style.setProperty("--ta-accent", TA.accent);   // QC chat 12-14: the profile's accent for the whole panel's questions
    if (shownBefore || tasShown()) { updateView(); renderDock(); } else updateSend();
    if (shownBefore && !tasShown() && keysOnBlock && cin.isConnected) {
      cin.focus({ preventScroll: true }); const s = window.getSelection(); if (s) { s.selectAllChildren(cin); s.collapseToEnd(); }
    }
  };

  // ---------------------------------------------------------------- global keys
  document.addEventListener("keydown", (e) => {
    if ((e.ctrlKey || e.metaKey) && e.key === "/") { e.preventDefault(); if (modelBtn.offsetParent) openModelMenu(modelBtn); return; }
    if (e.key !== "Escape" || e.defaultPrevented) return;
    if (e.repeat) { e.preventDefault(); return; }   // O10: a held Échap does one thing — it never goes on to the next card, to « stop », to « close »
    if (S.menu) { e.preventDefault(); closeMenu(!S.menu.combo); return; }
    if (BUB()) {   // B 1.8: Échap never stops the agent nor refuses a request — it closes what is open, then the bubble
      e.preventDefault();
      if (btipPinned) bTipHide(); else if (S.bview) closeView(); else bClose();
      return;
    }
    if (S.view) { e.preventDefault(); closeChanges(); return; }
    if (S.historyOpen) { e.preventDefault(); toggleHistory(false); return; }
    if (S.editing) { e.preventDefault(); endEdit(); return; }
    if (S.perms.length) { e.preventDefault(); const r = dock.querySelector(".perm .btn:not(.primary)"); if (r) r.click(); return; }
    if (S.st.running) { e.preventDefault(); post("stop"); say("Arrêt demandé."); return; }
    post("close");
  });
  window.addEventListener("resize", () => { if (!BUB()) closeMenu(); });   // the bubble's window is resized for the menu itself
  reduceMQ.addEventListener && reduceMQ.addEventListener("change", () => {});

  // ---------------------------------------------------------------- boot
  // `index.html?layout=bubble`: the bubble from the first paint, before the host's `layout` (no flash of the panel).
  if (/[?&]layout=bubble(&|$)/.test(location.search)) { S.lay.mode = "bubble"; applyLayout(false); }
  renderHeader(); renderComposerBar(); renderDock(true); updateView();
  if (wv) wv.addEventListener("message", (e) => receive(e.data));
  // Sauts #3: the bubble's height is drawn inside the ResizeObservers that see its content change (the same image); the
  // thread's box, above them in the tree, then changes too and its observer is told at the next image — Chromium reports
  // that as « ResizeObserver loop completed with undelivered notifications ». Nothing is lost (drawBox already keeps the
  // thread at its end): not a fault of the page, not logged.
  window.addEventListener("error", (e) => { if (/^ResizeObserver loop/.test(String(e.message))) return; post("panel.log", { level: "error", message: String(e.message).slice(0, 2000) }); });
  post("ready", { v: V, build: BUILD });
})();
