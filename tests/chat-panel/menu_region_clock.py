"""Comment bubble, one menu replaces another (R41): at every image the window region the host has set holds everything the
page draws — the leaving menu, the arriving one, their shadows — and it shrinks only once nothing is drawn outside it.
Deterministic: a fake clock drives the page (its timers, its images, every CSS animation and transition), whatever the
computer's load.

  python -I tests/chat-panel/menu_region_clock.py [--assets <folder with chat-panel/>] [--edge <msedge.exe>] [--out <dir>]

Bug (Builder, 17 Dec 2026, also on the published version): the real-window check of the menus (tests/chat/chat_qa_comment_v5.py
morph) red 3 times in 5, more on a loaded computer. The page drew the new menu in the task that asked the host for its region
(`bubble.size`); the host sets its window region when it reads that message — one message later, much later when its UI thread
is held up — so the menu growing out of the old one was drawn outside the region (cut on screen) for those images. And the
old box was asked with the OLD menu's shadow only (a model menu has none) while the new menu starts there with its own
(48 px blur): its shadow was cut at the start of every « modèle → mode » switch, even with a host on time.

The fake host (assets/chat-panel/dev-host.js) plays a host on time or late: `__hostLagMs` (it reads the size that much later
and sets its region then), answered at once. The page's own images may be late too: a stall (its main thread held up 50, 100
or 250 ms) right after the click or halfway. Each run samples every image (the page's requestAnimationFrame, after its own
callbacks) and checks:
  - region: every drawn menu box (surface + shadow, or a fading content) inside the region at that image and 17 ms later
    (what the compositor shows next);
  - no gap: a menu surface on screen at every image of a switch;
  - the end: one menu, at its own place, the region back to that menu's box (shadow included) — no region left too large;
  - (host on time, no stall) the region back to the new menu no later than before the fix (click + 240 ms + one image), the
    new menu starting on the old one's box at the click's first image, its move 200 ms.
`--assets` replays the same runs on older panel files (served with this dev-host.js): the « region » checks fail there.
Interruptions: a third menu while the second waits for its region and halfway through its move, Échap at both moments, a
new layout from the host (its window resized) halfway; « Réduire les animations » (the two swapped in one image).
Exit code 0 when every check passes.
"""
import json, os, shutil, sys, tempfile

sys.stdout.reconfigure(encoding="utf-8")
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import _headless as H

args = sys.argv[1:]
opt = lambda n, d=None: args[args.index(n) + 1] if n in args else d
ASSETS = os.path.abspath(opt("--assets", os.path.join(H.ROOT, "assets")))
OUT = os.path.abspath(opt("--out", os.path.join(H.ROOT, "build", "chat-qa", "menu-region-clock")))
os.makedirs(OUT, exist_ok=True)

failures, count, table = [], [0], []
def check(ok, run, name, detail=""):
    count[0] += 1
    print(("ok   " if ok else "FAIL ") + f"[{run}] " + name + (" — " + json.dumps(detail, ensure_ascii=False)[:700] if not ok and detail != "" else ""))
    if not ok: failures.append(f"[{run}] {name}")

# the panel files under test (--assets) with this tree's fake host and test page; fonts for the real metrics
ROOTDIR = tempfile.mkdtemp(prefix="menu-region-clock-")
os.makedirs(os.path.join(ROOTDIR, "chat-panel"))
for f in ("index.html", "panel.css", "panel.js", "markdown.js", "icons.js"):
    shutil.copy2(os.path.join(ASSETS, "chat-panel", f), os.path.join(ROOTDIR, "chat-panel", f))
for f in ("dev.html", "dev-host.js"):
    shutil.copy2(os.path.join(H.ROOT, "assets", "chat-panel", f), os.path.join(ROOTDIR, "chat-panel", f))
shutil.copytree(os.path.join(H.ROOT, "assets", "fonts"), os.path.join(ROOTDIR, "fonts"))

# The fake clock and the runner, in the page. Installed once the scenario has settled (real time); from then on nothing of
# the page runs on real time: setTimeout / requestAnimationFrame / performance.now are the clock's, and every animation and
# transition is paused and set to (now - its birth) at each step. One run is ONE synchronous call: no real image happens
# in between (layout is read with getBoundingClientRect, which applies the animations' current values).
CLOCK = r"""
(() => {
  window.__install = () => {
    const realST = window.setTimeout, realCT = window.clearTimeout;
    let now = 0, ids = 1e7; const timers = []; let rafs = [];
    const base = performance.now();
    window.setTimeout = (fn, ms, ...a) => { const id = ++ids; timers.push({ id, at: now + Math.max(0, +ms || 0), fn: typeof fn === "function" ? () => fn(...a) : () => {} }); return id; };
    window.clearTimeout = (id) => { const i = timers.findIndex((t) => t.id === id); if (i >= 0) timers.splice(i, 1); else realCT(id); };
    window.requestAnimationFrame = (fn) => { const id = ++ids; rafs.push({ id, fn }); return id; };
    window.cancelAnimationFrame = (id) => { rafs = rafs.filter((r) => r.id !== id); };
    Object.defineProperty(performance, "now", { value: () => base + now, configurable: true });
    const births = new Map();
    for (const a of document.getAnimations()) { a.pause(); births.set(a, now - (a.currentTime || 0)); }   // what already plays keeps its state
    const sync = () => { for (const a of document.getAnimations()) { if (!births.has(a)) births.set(a, now); a.pause(); a.currentTime = Math.max(0, now - births.get(a)); } };
    // the host's region, with its history (set by dev-host.js when it reads a size)
    let cur = window.__region; const hist = [[now, cur ? [cur.x, cur.y, cur.x + cur.width, cur.y + cur.height] : null]];
    Object.defineProperty(window, "__region", { configurable: true, get: () => cur, set: (v) => { cur = v; hist.push([now, v ? [v.x, v.y, v.x + v.width, v.y + v.height] : null]); } });
    window.__fc = { timers, get now() { return now; }, set now(v) { now = v; }, sync, hist, takeRafs: () => { const l = rafs; rafs = []; return l; } };
  };
  const SH = { none: [0, 0, 0, 0], menu: [48, 32, 48, 64] };   // left, top, right, bottom: 0 16px 48px (Paper 14RK-0)
  const reach = (cs) => {   // the shadow's reach around the box (left, top, right, bottom)
    const s = cs.boxShadow; if (!s || s === "none") return [0, 0, 0, 0];
    const n = (s.replace(/rgba?\([^)]*\)/g, "").match(/-?[\d.]+px/g) || []).map(parseFloat); if (n.length < 3) return [0, 0, 0, 0];
    const [ox, oy, b, sp = 0] = n; return [b + sp - ox, b + sp - oy, b + sp + ox, b + sp + oy];
  };
  const probe = () => {
    const ms = [];
    for (const m of document.querySelectorAll(".menu")) {
      const r = m.getBoundingClientRect(), cs = getComputedStyle(m), op = +cs.opacity;
      const kid = m.firstElementChild, kop = kid ? +getComputedStyle(kid).opacity : 0;
      const surf = op > 0.004 && cs.backgroundColor !== "rgba(0, 0, 0, 0)" && cs.backgroundColor !== "transparent";
      const content = op > 0.004 && kop > 0.004;
      if (!surf && !content) continue;   // nothing of it on screen
      const sh = surf ? reach(cs) : [0, 0, 0, 0];
      ms.push({ c: m.className.replace(/\s+/g, " ").trim(), b: [r.left - sh[0], r.top - sh[1], r.right + sh[2], r.bottom + sh[3]], box: [r.left, r.top, r.right, r.bottom],
                op: Math.round(op * 1000) / 1000, kop: Math.round(kop * 1000) / 1000, surf, tf: cs.transform });
    }
    return ms;
  };
  const target = (a) => {
    if (a === "mode") return document.querySelector(".tb.mode");
    if (a === "model") return document.querySelector(".model .m");
    if (a === "effort" || a === "more") return document.querySelector(".menu:not(.menu-ghost) .mi[data-key='" + a + "']");
    return null;
  };
  const act = (a) => {
    if (a === "esc") { const t = document.activeElement || document.body; t.dispatchEvent(new KeyboardEvent("keydown", { key: "Escape", bubbles: true, cancelable: true })); return true; }
    if (a === "relayout") {   // the browser's window resized: the host's new bounds (open: false), as after a resize
      window.devHost.send({ type: "layout", mode: "bubble", open: false, maxWidth: 320, maxHeight: 500, side: "right", element: "button.btn-primary",
                            inset: window.__inset || { top: 400, right: 400, bottom: 400, left: 400 }, room: { top: 400, right: 400, bottom: 400, left: 400 },
                            height: window.__surface ? window.__surface.height : undefined });
      return true;
    }
    const n = target(a); if (!n) return false;
    n.dispatchEvent(new PointerEvent("pointerdown", { bubbles: true })); n.click(); return true;
  };
  // spec: { acts: [[ms, name]], lag: host lag ms, stalls: [[at, ms]], dur, frame: 16.667 }
  window.__runClock = (spec) => {
    const fc = window.__fc, F = spec.frame || 1000 / 60;
    window.__hostLagMs = spec.lag || 0; window.__answerLagMs = 0;
    const stalls = spec.stalls || [];
    const eff = (x) => { for (const [s, d] of stalls) if (x >= s && x < s + d) return s + d; return x; };   // held up: runs at the stall's end
    const acts = (spec.acts || []).map(([at, name]) => ({ at, name, done: false }));
    const frames = [], log = [], t0 = fc.now; let k = 1, missing = [];
    const end = t0 + spec.dur;
    const sizes0 = (window.__posted || []).filter((m) => m.type === "bubble.size").length;
    for (let guard = 0; guard < 100000; guard++) {
      // the next thing that runs: an input, a timer, an image (vsync), each delayed past a stall
      const nextAct = acts.find((x) => !x.done);
      const ta = nextAct ? eff(t0 + nextAct.at) : Infinity;
      let tt = Infinity, ti = -1;
      fc.timers.forEach((t, i) => { const e = eff(t.at); if (e < tt || (e === tt && t.id < fc.timers[ti].id)) { tt = e; ti = i; } });
      const nominal = t0 + k * F, tf = eff(nominal);   // an image held up by a stall comes at its end (a late image)
      const t = Math.min(ta, tt, tf);
      if (t > end) break;
      fc.now = Math.max(fc.now, t);
      if (ta === t) { nextAct.done = true; const ok = act(nextAct.name); if (!ok) missing.push(nextAct.name); log.push([Math.round(fc.now - t0), "act " + nextAct.name]); fc.sync(); continue; }
      if (tt === t) { const x = fc.timers.splice(ti, 1)[0]; x.fn(); fc.sync(); continue; }
      // an image: its requestAnimationFrame callbacks, then what it shows
      for (const r of fc.takeRafs()) r.fn(performance.now());
      fc.sync();
      frames.push({ t: Math.round((fc.now - t0) * 100) / 100, late: tf !== nominal, ms: probe() });
      k = Math.floor((fc.now - t0) / F + 1e-6) + 1;
    }
    const a = document.getElementById("app").getBoundingClientRect();
    const sizes = (window.__posted || []).filter((m) => m.type === "bubble.size").slice(sizes0).map((m) => [m.overflowTop || 0, m.overflowRight || 0, m.overflowBottom || 0, m.overflowLeft || 0, m.seq || 0]);
    const last = document.querySelectorAll(".menu"), lm = last.length === 1 ? last[0] : null;
    let expect = null;
    if (lm) {
      const r = lm.getBoundingClientRect(), p = lm.classList.contains("models") ? SH.none : SH.menu;
      expect = [Math.min(a.left, r.left - p[0]), Math.min(a.top, r.top - p[1]), Math.max(a.right, r.right + p[2]), Math.max(a.bottom, r.bottom + p[3])];
    }
    return { frames, log, missing, hist: fc.hist.map(([t, r]) => [Math.round((t - t0) * 100) / 100, r]), sizes,
             menus: last.length, expect, app: [a.left, a.top, a.right, a.bottom], panelLog: (window.__posted || []).filter((m) => m.type === "panel.log").map((m) => m.message),
             ghost: document.querySelectorAll(".menu-ghost").length, waiting: document.querySelectorAll(".menu.await-region").length };
  };
})();
"""

srv, BASE = H.serve(ROOTDIR)
br = None
try:
    edge = H.find_edge(opt("--edge"))
    check(bool(edge and os.path.exists(edge)), "-", "runtime: headless Chromium (EdgeCore) found", edge or "none")
    if not edge: raise SystemExit(1)
    br = H.Browser(edge)
    cdp = br.cdp
    cdp.call("Page.addScriptToEvaluateOnNewDocument", source=CLOCK)
    print("     panel files:", ASSETS)

    def load(reduced=False):
        cdp.call("Emulation.setDeviceMetricsOverride", width=1200, height=1400, deviceScaleFactor=1, mobile=False)
        cdp.call("Emulation.setEmulatedMedia", features=[{"name": "prefers-reduced-motion", "value": "reduce" if reduced else "no-preference"}])
        cdp.events.clear()
        cdp.call("Page.navigate", url=f"{BASE}/chat-panel/dev.html?scenario=c-menus-morph")
        ok = cdp.js("new Promise(r=>{const t0=performance.now();const f=()=>{if(window.__scenarioDone)r(true);else if(performance.now()-t0>20000)r(false);else setTimeout(f,20)};f()})")
        cdp.js("document.fonts.ready.then(()=>new Promise(r=>setTimeout(r,450)))")   # the model menu's entrance is over
        return ok and cdp.js("!!document.querySelector('.menu') && !!window.__region")

    def contained(b, r):
        import math
        return r is not None and math.floor(b[0]) >= r[0] and math.floor(b[1]) >= r[1] and math.ceil(b[2]) <= r[2] and math.ceil(b[3]) <= r[3]
    def region_at(hist, t):
        cur = None
        for ht, r in hist:
            if ht <= t + 1e-6: cur = r
            else: break
        return cur

    def run(name, acts, lag=0, stalls=(), dur=700, reduced=False, closes=(), switch=True, timing=None):
        if not load(reduced):
            check(False, name, "the scenario opens the model menu in the bubble"); return None
        res = cdp.js("(()=>{window.__install();return window.__runClock(" + json.dumps({"acts": acts, "lag": lag, "stalls": [list(s) for s in stalls], "dur": dur}) + ")})()")
        json.dump(res, open(os.path.join(OUT, name + ".json"), "w", encoding="utf-8"), ensure_ascii=False)
        if res["missing"]:
            check(False, name, "every action found its control", res["missing"]); return res
        hist, frames = res["hist"], res["frames"]
        close_at = [t for t, a in res["log"] if a in ("act esc",)]
        bad = []
        for f in frames:
            if not f["ms"]: continue
            r_now, r_next = region_at(hist, f["t"]), region_at(hist, f["t"] + 17)
            before_close = any(0 <= c - f["t"] <= 17 for c in close_at)   # Échap: the menu and its region go together (as before)
            for m in f["ms"]:
                if not contained(m["b"], r_now) or (not before_close and not contained(m["b"], r_next)):
                    bad.append({"t": f["t"], "late": f["late"], "menu": m["c"], "drawn": [round(v, 1) for v in m["b"]], "op": m["op"], "region": r_now, "region17": r_next})
        check(not bad, name, f"the region holds every drawn menu at each image and 17 ms later (host {lag} ms late, page held up {list(stalls) or 'never'})",
              {"images out": len(bad), "first": bad[:3]})
        if switch:
            t_first = next((t for t, a in res["log"] if a.startswith("act ")), 0)
            gaps = [f["t"] for f in frames if f["t"] >= t_first and not any(m["surf"] and m["op"] >= 0.5 for m in f["ms"])]
            check(not gaps, name, "a menu surface on screen at every image of the switch (no empty image)", {"empty at": gaps[:8]})
        ends_closed = bool(close_at) and close_at[-1] >= max([t for t, a in res["log"]] or [0])
        if ends_closed:
            check(res["menus"] == 0 and res["waiting"] == 0 and res["ghost"] == 0 and hist[-1][1] is not None and hist[-1][1] == [round(v) for v in res["app"]] if hist[-1][1] else False,
                  name, "Échap: no menu left (none waiting, no ghost), the region back to the bubble's surface", {"menus": res["menus"], "region": hist[-1][1], "surface": res["app"]})
        else:
            exp = res["expect"]
            fin = hist[-1][1]
            okend = res["menus"] == 1 and res["waiting"] == 0 and res["ghost"] == 0 and exp is not None and fin is not None and \
                    abs(fin[0] - exp[0]) <= 1 and abs(fin[1] - exp[1]) <= 1 and abs(fin[2] - exp[2]) <= 1 and abs(fin[3] - exp[3]) <= 1
            check(okend, name, "the end: one menu at its place, the region back to that menu's box with its shadow (not left too large)",
                  {"menus": res["menus"], "waiting": res["waiting"], "ghost": res["ghost"], "region": fin, "expected": exp})
        if res["panelLog"]:
            check(False, name, "no panel.log line (a region never confirmed, a page error)", res["panelLog"][:3])
        if timing:
            timing(res)
        return res

    # ------------------------------------------------------------------ the switches, host on time and late, images late
    LAGS = (0, 50, 100, 250)
    STALLS = [(), ((1, 50),), ((1, 100),), ((1, 250),), ((60, 50),), ((60, 100),), ((60, 250),)]
    def stall_name(s): return "none" if not s else f"{'click' if s[0][0] < 10 else 'mid'}{s[0][1]}"

    def timing_mode(res):   # host on time, no stall: the same movement as before, the region given back no later than before
        R = "modele-vers-mode/lag0/timing"
        frames, hist = res["frames"], res["hist"]
        morph = lambda f: next((m for m in f["ms"] if "morph" in m["c"] and m["surf"]), None)
        first = next((f for f in frames if morph(f) and morph(f)["op"] >= .99), None)
        check(first is not None and first["t"] <= 17.0, R, "the new menu shows at the click's first image (a host on time: nothing waits)", {"first": first and first["t"]})
        if not first:
            return
        final = morph(frames[-1])["box"] if morph(frames[-1]) else None
        ghost = next((m for m in first["ms"] if "menu-ghost" in m["c"]), None)
        nb = morph(first)["box"]
        # it starts on the old box: at its first image it is on the way from the old box to its own, near the start
        ps = [(nb[i] - ghost["box"][i]) / (final[i] - ghost["box"][i]) for i in range(4) if ghost and final and abs(final[i] - ghost["box"][i]) > 4] if ghost and final else []
        check(bool(ps) and all(-0.02 <= p <= 0.6 for p in ps) and max(ps) - min(ps) <= 0.05, R, "it starts on the old menu's box and moves toward its own (one curve for every edge)",
              {"progress at the first image": [round(p, 3) for p in ps], "new": nb, "old": ghost and ghost["box"], "final": final})
        done = next((f["t"] for f in frames if morph(f) and final and all(abs(morph(f)["box"][i] - final[i]) <= 0.25 for i in range(4))), None)
        check(done is not None and 200 - 0.5 <= done <= 200 + 16.7, R, "its move lasts 200 ms (as before)", {"at its place at": done})
        shrink = next((t for t, r in hist if t > 100 and r is not None and r == hist[-1][1]), None)
        check(shrink is not None and shrink <= 240 + 17, R, "the region is back to the new menu no later than before the fix (click + 240 ms + an image)", {"at": shrink})

    for lag in LAGS:
        for st in STALLS:
            run(f"modele-vers-mode/lag{lag}/{stall_name(st)}", [[0, "mode"]], lag=lag, stalls=st, timing=timing_mode if (lag == 0 and not st) else None)
    for lag in (0, 100, 250):
        for st in ((), ((60, 100),)):
            run(f"mode-vers-modele/lag{lag}/{stall_name(st)}", [[0, "mode"], [400, "model"]], lag=lag, stalls=tuple((a + 400, d) for a, d in st), dur=1100)
            run(f"modele-vers-effort/lag{lag}/{stall_name(st)}", [[0, "effort"]], lag=lag, stalls=st)
            run(f"effort-vers-plus/lag{lag}/{stall_name(st)}", [[0, "effort"], [400, "more"]], lag=lag, stalls=tuple((a + 400, d) for a, d in st), dur=1100)
            run(f"ouverture/lag{lag}/{stall_name(st)}", [[0, "esc"], [300, "model"]], lag=lag, stalls=tuple((a + 300, d) for a, d in st), dur=1000, switch=False)

    # ------------------------------------------------------------------ interrupted halfway
    run("troisieme-pendant-attente/lag100", [[0, "mode"], [30, "model"]], lag=100, dur=900)
    run("troisieme-a-mi-course/lag0", [[0, "mode"], [80, "model"]], lag=0, dur=900)
    run("troisieme-a-mi-course/lag100", [[0, "mode"], [180, "model"]], lag=100, dur=1000)
    run("echap-pendant-attente/lag100", [[0, "mode"], [30, "esc"]], lag=100, dur=700, switch=False)
    run("echap-a-mi-course/lag0", [[0, "mode"], [80, "esc"]], lag=0, dur=700, switch=False)
    run("redimension-a-mi-course/lag50", [[0, "mode"], [70, "relayout"]], lag=50, dur=900)

    # ------------------------------------------------------------------ « Réduire les animations »: swapped in one image
    for lag in (0, 100, 250):
        res = run(f"reduit/modele-vers-mode/lag{lag}", [[0, "mode"]], lag=lag, reduced=True)
        if res:
            moving = [f["t"] for f in res["frames"] if any(m["tf"] not in ("none", "") for m in f["ms"])]
            both = [f["t"] for f in res["frames"] if len([m for m in f["ms"] if m["surf"]]) > 1]
            check(not moving and not both, f"reduit/modele-vers-mode/lag{lag}", "reduced motion: nothing moves, the two menus are never on screen together (swapped in one image)",
                  {"moving at": moving[:5], "both at": both[:5]})
finally:
    if br: br.close()
    srv.shutdown()
    shutil.rmtree(ROOTDIR, ignore_errors=True)

print(f"\n{count[0] - len(failures)} / {count[0]} checks passed" + (f" — FAILED: {len(failures)}" if failures else ""))
sys.exit(1 if failures else 0)
