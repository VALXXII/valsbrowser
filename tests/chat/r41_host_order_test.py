#!/usr/bin/env python3
"""R41's excuse (tests/chat/chat_qa_comment_v5.py r41_judge) rests on one order in the host: the window's region for a size
the page asks for (« bubble.size » with its seq) is set BEFORE the host answers « bubble.region » with that seq. This
reads the source and goes red if someone swaps or defers them:

  1. src/chat-host-ui.h, the « bubble.size » message: OnBubbleSize(...) is called, directly, before Send("bubble.region").
  2. src/chat-comment.h, OnBubbleSize: PlaceBubble() is called directly (not from a timer, a posted message or a lambda).
  3. src/chat-comment.h, PlaceBubble: the region of a shown bubble is set by a direct SetWindowRgn in its « regionChanges »
     branch (not deferred).

Then the same reading on mutated copies of the two files (written under build/, removed after): each must be red.

    python -X utf8 -I tests/chat/r41_host_order_test.py
"""
import pathlib
import re
import shutil
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
HOST = ROOT / 'src' / 'chat-host-ui.h'
BUBBLE = ROOT / 'src' / 'chat-comment.h'

LAMBDA = re.compile(r'\[[^\]\n]*\]\s*(?:\([^)]*\)\s*)?(?:mutable\s*)?(?:->\s*[\w:<>]+\s*)?\{')   # [..] (..) {  or  [..] {
DEFER = ('SetTimer(', 'PostMessage', 'std::thread', 'CreateThread', 'Ann::Run(', 'std::async')
REGION_SET = 'else if (regionChanges) { bubble.region = rg; if (!BubbleHidden()) SetWindowRgn(bubble.hwnd, CreateRectRgn(rg.left, rg.top, rg.right, rg.bottom)'


def block(s, start):
    """The text from `start` (an index at or before an opening brace) to its matching closing brace."""
    b = s.index('{', start); d = 0
    for i in range(b, len(s)):
        if s[i] == '{':
            d += 1
        elif s[i] == '}':
            d -= 1
            if d == 0:
                return s[b:i + 1]
    return s[b:]


def in_lambda(body, pos):
    """Is `pos` inside a lambda's body opened in `body` before it (its brace not closed yet)?"""
    for m in LAMBDA.finditer(body, 0, pos):
        inner = block(body, m.end() - 1)
        if m.end() - 1 + len(inner) > pos:
            return True
    return False


def statement_line(body, pos):
    a = body.rfind('\n', 0, pos) + 1; b = body.find('\n', pos)
    return body[a:b if b >= 0 else len(body)]


def check_order(host_text, bubble_text):
    """[] when the order holds, else the reasons."""
    bad = []
    i = host_text.find('if (type == "bubble.size")')
    if i < 0:
        return ['chat-host-ui.h: no « bubble.size » message handler']
    hb = block(host_text, i)
    call, ans = hb.find('OnBubbleSize('), hb.find('Send("bubble.region"')
    if call < 0:
        bad.append('chat-host-ui.h: « bubble.size » does not call OnBubbleSize')
    if ans < 0:
        bad.append('chat-host-ui.h: « bubble.size » does not answer « bubble.region »')
    if call >= 0 and ans >= 0:
        if call > ans:
            bad.append('chat-host-ui.h: « bubble.region » is answered before OnBubbleSize sets the region')
        if in_lambda(hb, call) or any(w in statement_line(hb, call) for w in DEFER):
            bad.append('chat-host-ui.h: OnBubbleSize is deferred (lambda, timer or posted message)')
        if any(w in hb[call:ans] for w in DEFER):
            bad.append('chat-host-ui.h: something deferred between OnBubbleSize and the answer')
    i = bubble_text.find('void OnBubbleSize(')
    if i < 0:
        return bad + ['chat-comment.h: no OnBubbleSize']
    ob = block(bubble_text, i)
    p = ob.find('PlaceBubble(')
    if p < 0:
        bad.append('chat-comment.h: OnBubbleSize does not call PlaceBubble')
    elif in_lambda(ob, p) or any(w in statement_line(ob, p) for w in DEFER):
        bad.append('chat-comment.h: OnBubbleSize defers PlaceBubble (lambda, timer or posted message)')
    i = bubble_text.find('void PlaceBubble(bool scrolling) {')
    if i < 0:
        return bad + ['chat-comment.h: no PlaceBubble']
    pb = block(bubble_text, i)
    r = pb.find(REGION_SET)
    if r < 0:
        bad.append('chat-comment.h: PlaceBubble does not set the region of a shown bubble directly (« regionChanges » branch)')
    elif in_lambda(pb, r) or any(w in statement_line(pb, r) for w in DEFER):
        bad.append('chat-comment.h: PlaceBubble defers the region (lambda, timer or posted message)')
    return bad


failures = []
def check(name, ok, detail=''):
    print(('ok   ' if ok else 'FAIL ') + name + ('' if ok else f' — {detail}'))
    if not ok:
        failures.append(name)


host, bub = HOST.read_text(encoding='utf-8'), BUBBLE.read_text(encoding='utf-8')
found = check_order(host, bub)
check('the source: region set, then « bubble.region » answered', not found, found)

# mutated copies, written as files and read back like the real ones
tmp = ROOT / 'build' / 'r41-host-order-copies'
tmp.mkdir(parents=True, exist_ok=True)
try:
    def mutated(name, host_text, bub_text):
        (tmp / 'chat-host-ui.h').write_text(host_text, encoding='utf-8'); (tmp / 'chat-comment.h').write_text(bub_text, encoding='utf-8')
        got = check_order((tmp / 'chat-host-ui.h').read_text(encoding='utf-8'), (tmp / 'chat-comment.h').read_text(encoding='utf-8'))
        check(f'copy red: {name}', bool(got) and host_text + bub_text != host + bub, got or 'the copy was not changed')
        for g in got:
            print(f'       says: {g}')

    # 1. the answer swapped before the region (its whole « if (seq) Send » statement moved before OnBubbleSize)
    i = host.find('if (type == "bubble.size")'); hb = block(host, i)
    a = hb.find('if (const auto* sq = v.Get("seq")'); send = hb[a:a + len(block(hb, a)) + (hb.find('{', a) - a)]
    oc = hb.find('OnBubbleSize('); line0 = hb.rfind('\n', 0, oc) + 1
    swapped = hb.replace(send, '')
    swapped = swapped[:line0] + '        ' + send + '\n' + swapped[line0:]
    mutated('the answer sent before OnBubbleSize', host.replace(hb, swapped), bub)
    # 2. OnBubbleSize deferred to a timer
    mutated('OnBubbleSize deferred', host.replace(hb, hb.replace('OnBubbleSize(', 'SetTimer(nullptr, 0, 0, nullptr); OnBubbleSize(', 1)), bub)
    # 3. PlaceBubble deferred from OnBubbleSize (in a lambda run later)
    mutated('PlaceBubble deferred from OnBubbleSize', host,
            bub.replace('const auto before = bubble.inset; PlaceBubble();', 'const auto before = bubble.inset; Ann::Run([] { PlaceBubble(); });', 1))
    # 4. the region of PlaceBubble set later: its two lines run in a lambda handed to a worker
    wa = '    if (bubble.waitingAck) bubble.region = rg;'
    mutated('the region set in a lambda', host, bub.replace(wa, '    Ann::Run([=] {\n' + wa, 1) if wa in bub else bub)
    # 5. the region statement gone
    mutated('the region not set by PlaceBubble', host, bub.replace(REGION_SET, 'else if (regionChanges) { bubble.region = rg; if (!BubbleHidden()) (void)(bubble.hwnd, CreateRectRgn(rg.left, rg.top, rg.right, rg.bottom)', 1))
finally:
    shutil.rmtree(tmp, ignore_errors=True)

print(f'{len(failures)} failure(s)')
sys.exit(1 if failures else 0)
