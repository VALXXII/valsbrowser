#!/usr/bin/env python3
"""R41 (comment bubble: one menu replaces another), real window: the EXISTING check (chat_qa_comment_v5.morph, unchanged)
run N rounds in a row, each switch traced on one clock — what the page drew at each of its images against the window
region the host had set at that moment.

    CHAT_QA_BUILD=<dir under build/> python -X utf8 -I tests/chat/menu_region_trace.py [--rounds 20] [--out <dir>] [--load-note <text>] [--keep-frames N] [--no-probe]

Per switch (model -> mode, mode -> model, model -> Effort):
  clickMs     the page's own `click` event, after the check's clock started (t_click): the DevTools click's delivery
  postMs      the page's first `bubble.size` after that click (its new region asked)
  regionMs    the first region sample (GetWindowRgnBox, ~4 ms) that holds the new menu's box (the check's « new »)
  confirmMs   the host's confirmation (`bubble.region`), when this host sends it
  outImages   the page's images (one sample per requestAnimationFrame) whose drawn menus (surface, and shadow while the
              surface is drawn) reach outside the region the host had at that image's time, and the same 17 ms later
              (what DWM composes next); the worst overflow in px
  check       the check's own verdict for that switch (« the region covers the menus at every image... »)
The page's clock is tied to this process's (perf_counter) by a timed DevTools round trip (its half is the error bound,
reported). Same guards as chat_qa_comment_v5 (fake agent only, agent guard, fingerprints, our processes by PID).
Frames of the check are written only for its red switches (at most 6), to keep the disk small.
"""
from __future__ import annotations
import json
import os
import pathlib
import sys
import time
import traceback

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import chat_qa as C   # noqa: E402
import chat_qa_comment as CC   # noqa: E402
import chat_qa_comment_v2 as V   # noqa: E402
import chat_qa_comment_v3 as V3   # noqa: E402
import chat_qa_comment_v5 as V5   # noqa: E402

args = sys.argv[1:]
opt = lambda n, d=None: args[args.index(n) + 1] if n in args else d
ROUNDS = int(opt('--rounds', '20'))
OUT = pathlib.Path(opt('--out', str(C.QA / 'menu-region-trace'))).resolve()
NOTE = opt('--load-note', '')
NOPROBE = '--no-probe' in args   # the check alone, exactly as in chat_qa_comment_v5 (no page probe, no clock round trips)
KEEP = int(opt('--keep-frames', '0'))   # the check's images of the first N switches are written even when green (captures)
V5.OUT = OUT

# the check's region sampler, kept to read its samples afterwards (the check itself is not changed)
_samplers = []
class _KeptSampler(V3.Sampler):
    def __init__(self, *a, **k):
        super().__init__(*a, **k); _samplers.append(self)
V3.Sampler = _KeptSampler

# the check's frames: kept in memory, written only for a red switch
_pending = []
def _hold_png(frame, name):
    _pending.append((frame, name))
V5.save_png = _hold_png

PROBE = r"""(function(){
  var now = function(){ return performance.timeOrigin + performance.now(); };
  var T = window.__rt = {posts: [], answers: [], ev: [], frames: [], wrapped: !!window.__rtWrapped};
  if (!window.__rtWrapped) {
    try {
      var wv = window.chrome.webview, post = wv.postMessage.bind(wv);
      wv.postMessage = function(m){ try { if (m && m.type === 'bubble.size' && window.__rt) window.__rt.posts.push([now(), m.overflowTop||0, m.overflowRight||0, m.overflowBottom||0, m.overflowLeft||0, m.width, m.height, m.seq||0]); } catch(e){} return post(m); };
      wv.addEventListener('message', function(e){ var d = e.data; if (window.__rt && d && (d.type === 'layout' || d.type === 'bubble.region')) window.__rt.answers.push([now(), d.type, d.seq||0]); });
      ['pointerdown', 'click'].forEach(function(t){ document.addEventListener(t, function(){ if (window.__rt) window.__rt.ev.push([now(), t]); }, true); });
      window.__rtWrapped = true; T.wrapped = true;
    } catch (e) { T.wrapErr = String(e); }
  }
  var ext = function(cs){   // the shadow's reach: blur + spread around the offset box (px CSS)
    var s = cs.boxShadow; if (!s || s === 'none') return null;
    var n = (s.replace(/rgba?\([^)]*\)/g, '').match(/-?[\d.]+px/g) || []).map(parseFloat);
    if (n.length < 3) return null; var ox = n[0], oy = n[1], b = n[2], sp = n[3] || 0;
    return [b + sp - ox, b + sp - oy, b + sp + ox, b + sp + oy];   // left, top, right, bottom
  };
  var end = now() + 2500;
  var f = function(){
    var t = now(), ms = [];
    document.querySelectorAll('.menu').forEach(function(m){
      var r = m.getBoundingClientRect(), cs = getComputedStyle(m), op = +cs.opacity;
      var kid = m.firstElementChild, kop = kid ? +getComputedStyle(kid).opacity : 0;
      var surf = op > 0.01 && cs.backgroundColor !== 'rgba(0, 0, 0, 0)' && cs.backgroundColor !== 'transparent';
      var sh = surf ? ext(cs) : null;
      if (!surf && !(op > 0.01 && kop > 0.01)) return;   // nothing of it drawn
      var b = [r.left, r.top, r.right, r.bottom];
      if (sh) b = [r.left - sh[0], r.top - sh[1], r.right + sh[2], r.bottom + sh[3]];
      ms.push({c: m.className, b: b.map(function(v){ return Math.round(v * 100) / 100; }), op: Math.round(op * 100) / 100, kop: Math.round(kop * 100) / 100, surf: surf});
    });
    T.frames.push([t, ms]);
    if (t < end) requestAnimationFrame(f);
  };
  requestAnimationFrame(f);
  return [T.wrapped, T.wrapErr || ''];
})()"""


def clock_offset():
    """page epoch ms - this process's perf_counter ms, and the error bound (half the round trip)."""
    best = None
    for _ in range(5):
        t0 = time.perf_counter(); p = C.panel('performance.timeOrigin + performance.now()'); t1 = time.perf_counter()
        if not isinstance(p, (int, float)):
            continue
        cand = (p - (t0 + t1) / 2 * 1000, (t1 - t0) / 2 * 1000)
        if best is None or cand[1] < best[1]:
            best = cand
    return best


def analyse(label, t_click, off, rt, regions, wr, k, new_box):
    """Everything relative to t_click (ms). Region samples are screen px; the page's boxes are CSS px of the bubble's window."""
    if not off or not rt:
        return {'error': 'no clock or no page trace'}
    o, err = off
    page_ms = lambda e: e - o - t_click * 1000   # page epoch ms -> ms after t_click
    ev = [(round(page_ms(t), 1), n) for t, n in rt.get('ev', [])]
    click = next((t for t, n in ev if n == 'click' and t > -5), None)
    posts = [[round(page_ms(p[0]), 1)] + p[1:] for p in rt.get('posts', [])]
    post_after = next((p[0] for p in posts if click is not None and p[0] >= click - 1), None)
    answers = [[round(page_ms(a[0]), 1), a[1], a[2]] for a in rt.get('answers', [])]
    confirm = next((a[0] for a in answers if a[1] == 'bubble.region' and post_after is not None and a[0] >= post_after), None)
    rs = [((t - t_click) * 1000, r) for t, r in regions if isinstance(r, tuple) and len(r) == 4]
    holds = lambda r, b: r[0] <= b[0] and r[1] <= b[1] and r[2] >= b[2] and r[3] >= b[3]
    region_ms = next((round(t, 1) for t, r in rs if t > 0 and holds(r, new_box)), None)
    def region_at(ms):
        cur = None
        for t, r in rs:
            if t <= ms: cur = r
            else: break
        return cur
    scr = lambda b: (wr[0] + b[0] * k, wr[1] + b[1] * k, wr[0] + b[2] * k, wr[1] + b[3] * k)
    out_now, out_next, worst, examples = 0, 0, 0.0, []
    images = 0
    for t, ms in rt.get('frames', []):
        tm = page_ms(t)
        if click is None or tm < click - 1 or tm > click + 600 or not ms:
            continue
        images += 1
        boxes = [scr(m['b']) for m in ms]
        def over(reg):
            if reg is None: return 0.0
            return max(max(reg[0] - b[0], reg[1] - b[1], b[2] - reg[2], b[3] - reg[3], 0) for b in boxes)
        a, b = over(region_at(tm)), over(region_at(tm + 17))
        if a > 0.5: out_now += 1
        if b > 0.5:
            out_next += 1
            if len(examples) < 4: examples.append({'ms': round(tm, 1), 'over_px': round(b, 1), 'region': region_at(tm + 17), 'menus': ms})
        worst = max(worst, b)
    timeline = []
    for t, r in rs:
        if not timeline or timeline[-1][1] != r: timeline.append((round(t), r))
    return {'clockErrorMs': round(err, 2), 'clickMs': click, 'postMs': post_after, 'confirmMs': confirm, 'regionMs': region_ms,
            'pageImagesAfterClick': images, 'outImagesAtTheirTime': out_now, 'outImages17msLater': out_next, 'worstOverPx': round(worst, 1),
            'examples': examples, 'events': ev[:6], 'posts': posts[:6], 'answers': answers[:8], 'regionTimeline': timeline[:8]}


def run():
    OUT.mkdir(parents=True, exist_ok=True)
    summary = {'build': os.environ.get('CHAT_QA_BUILD', ''), 'note': NOTE, 'probe': not NOPROBE, 'rounds': [], 'started': time.strftime('%Y-%m-%d %H:%M:%S')}
    before = C.fingerprints()
    flog = C.WORK / 'fake-agent.log'
    try:
        flog.unlink()
    except OSError:
        pass
    fake = C.TOOLS / 'fake-acp-agent.exe'
    C.launch(extra_env={'BROWSER_CHAT_PANEL_IDLE_MS': '60000', 'BROWSER_CHAT_AGENT_IDLE_MS': '600000',
                        'BROWSER_CHAT_FAKE_AGENT': f'"{fake}" --resume --claude-like --log "{flog}" --edit "{V.GAP_EDIT}"'})
    written = 0
    try:
        time.sleep(1.0)
        C.shortcut('A'); V5.step('mode on', V5.logged(r'ANNOTATE mode on', 0, 10)); time.sleep(1.2)
        if C.invoke('AnnotationConnectLater') or C.invoke('AnnotationConnectClose'):
            time.sleep(0.6)
        V.front()
        m1 = V5.mark(); C.invoke('AnnotationLayoutComment'); V5.logged(r'CHAT layout: Commentaire', m1, 5); time.sleep(1.5)
        C.page("(function(){document.documentElement.style.background='#fff';document.body.style.background='#fff';"
               "var d=document.createElement('div');d.id='qa-mag';d.style.cssText='position:absolute;left:40px;top:320px;width:220px;height:90px;background:#ff00ff;z-index:5';"
               "document.body.appendChild(d);window.scrollTo(0,0);return 1})()")
        time.sleep(0.6)
        m2 = V5.mark(); C.click_page('#qa-mag'); V5.step('the bubble opens on the element', V5.logged(r'CHAT bubble opened on', m2, 10)); V5.logged(r'CHAT panel ready', 0, 5); time.sleep(1.2)
        V.front(); time.sleep(0.3)
        anim = __import__('ctypes').c_int(0); __import__('ctypes').windll.user32.SystemParametersInfoW(0x1042, 0, __import__('ctypes').byref(anim), 0)
        summary['clientAreaAnimation'] = bool(anim.value)
        switches = [('modele-vers-mode', lambda: C.click_panel('button.m'), lambda: C.click_panel('button.tb.mode')),
                    ('mode-vers-modele', lambda: None, lambda: C.click_panel('button.m')),
                    ('modele-vers-effort', lambda: C.click_panel('button.m'), lambda: C.click_panel(text='Effort'))]
        for rnd in range(ROUNDS):
            C.guard_check()
            row = {'round': rnd + 1, 'switches': {}}
            for label, first, then in switches:
                if label == 'modele-vers-effort':
                    V5.close_menus()   # as in chat_qa_comment_v5: its click on the model button must open the model menu, not close it
                _samplers.clear(); _pending.clear()
                bw = V.bubble_hwnd(); h = bw[0][0] if bw else 0
                off = None if NOPROBE else clock_offset()
                hold = {}
                def first_traced(first=first):
                    first()
                    if not NOPROBE: hold['wrapped'] = C.panel(PROBE)   # the probe before the check's clock starts (no round trip added after it)
                def then_traced(then=then):
                    hold['t'] = time.perf_counter(); then()   # = the check's t_click (taken just before it calls this)
                n0 = len(V5.report['steps'])
                ok = V5.morph(label, first_traced, then_traced)
                m = V5.report['measures'].get('r41-' + label, {})
                rt = C.panel('window.__rt') if h and not NOPROBE else None
                wr = V3.win_rect(h) if h else (0, 0, 0, 0); k = C.panel('devicePixelRatio') or 1
                regions = _samplers[0].samples if _samplers else []
                t_click = hold.get('t')
                a = {} if NOPROBE else analyse(label, t_click, off, rt, regions, wr, k, tuple(m.get('new', (0, 0, 0, 0)))) if t_click else {'error': 'no click'}
                a.update({'check': ok, 'regionShort': m.get('regionShort'), 'regionSamplesAfterClick': m.get('regionSamplesAfterClick'),
                          'emptyImages': m.get('emptyImages'), 'blackImages': m.get('blackImages'), 'probe': hold.get('wrapped')})
                row['switches'][label] = a
                if (not ok and written < 6) or (rnd * len(switches) + [x[0] for x in switches].index(label)) < KEEP:
                    for fr, name in _pending:
                        from PIL import Image
                        wv_, hv_, raw = fr
                        Image.frombuffer('RGBA', (wv_, hv_), raw, 'raw', 'BGRA', 0, 1).convert('RGB').save(OUT / f'r{rnd + 1:02d}-{name}')
                    written += 1
                _pending.clear()
                print(f"round {rnd + 1} {label}: check {'PASS' if ok else 'FAIL'} short {a.get('regionShort')} empty {a.get('emptyImages')} black {a.get('blackImages')} click {a.get('clickMs')} post {a.get('postMs')} confirm {a.get('confirmMs')} "
                      f"region {a.get('regionMs')} out {a.get('outImagesAtTheirTime')}/{a.get('outImages17msLater')} of {a.get('pageImagesAfterClick')} worst {a.get('worstOverPx')} px", flush=True)
            V5.close_menus()
            summary['rounds'].append(row)
            (OUT / 'trace.json').write_text(json.dumps(summary, indent=1, ensure_ascii=False, default=str), encoding='utf-8')
    except Exception:
        traceback.print_exc()
        summary['exception'] = traceback.format_exc()[-800:]
    finally:
        C.quit_all()
        after = C.fingerprints()
        summary['fingerprintsUnchanged'] = before == after
        log = C.LOG.read_text(encoding='utf-8', errors='replace') if C.LOG.exists() else ''
        import re
        summary['realAgentReadyLines'] = [l for l in log.splitlines() if re.search(r'AGENTS [^:\r\n]+: ready \d', l)][:5]   # « AGENTS <cli>: ready <version> »: a real agent
        (OUT / 'trace.json').write_text(json.dumps(summary, indent=1, ensure_ascii=False, default=str), encoding='utf-8')
    checks = [s for r in summary['rounds'] for s in r['switches'].values()]
    red = sum(1 for s in checks if not s.get('check'))
    out_any = sum(1 for s in checks if (s.get('outImages17msLater') or 0) > 0)
    print(f"{len(checks)} switches: check red {red}; switches with a drawn image outside the region {out_any}; "
          f"fingerprints unchanged {summary['fingerprintsUnchanged']}; AGENTS ready lines {len(summary['realAgentReadyLines'])}")
    return 0 if 'exception' not in summary and summary['fingerprintsUnchanged'] and not summary['realAgentReadyLines'] else 1


if __name__ == '__main__':
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding='utf-8')
        except Exception:
            pass
    sys.exit(run())
