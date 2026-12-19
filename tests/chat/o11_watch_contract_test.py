#!/usr/bin/env python3
"""O11 (design/annotation-plan-2026-11-24.md §2.2, lot 5) — the UI thread watch is a diagnostic of the TEST mode only.

From 0.3.630 to 0.3.769 every click in Commentaire started a thread that posted a message to the bubble's window every
10 ms for as long as a bubble was open, in the published browser too (it only served the QA's « UI thread held up » lines).
Contract, read on the source with its comments removed (same reader as tests/chat/host_contract_test.py):

    python -I tests/chat/o11_watch_contract_test.py

  - the thread starts only when Chat::TestMode() says so (BROWSER_ANNOTATIONS_TEST), and the guard comes before the thread;
  - the 10 ms beat (WM_APP + 5) is posted from that thread only, and handled by UiBeat only;
  - nothing else in the comment mode wakes on a period (its other thread, the scroll follower, waits on an event);
  - BROWSER_CHAT_UI_WATCH=0 turns it off under test (what tests/chat/chat_qa_idle_bubble.py measures as « published »).
The measure itself (real window, a bubble open, 30 s at rest) is tests/chat/chat_qa_idle_bubble.py.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
SRC = ROOT / 'src'
checks = []
for _s in (sys.stdout, sys.stderr):
    try:
        _s.reconfigure(encoding='utf-8')
    except Exception:
        pass


def check(ok, what, detail=''):
    checks.append(bool(ok))
    print(('PASS ' if ok else 'FAIL ') + what + (' — ' + str(detail)[:400] if detail and not ok else ''))


def code(name):
    """The file without comments (// to the end of the line, /* */), strings kept."""
    t = (SRC / name).read_text(encoding='utf-8')
    out, i, n = [], 0, len(t)
    while i < n:
        c = t[i]
        if c == '"' or c == "'":
            j = i + 1
            while j < n and t[j] != c:
                j += 2 if t[j] == '\\' else 1
            out.append(t[i:j + 1]); i = j + 1; continue
        if t.startswith('//', i):
            j = t.find('\n', i); i = n if j < 0 else j; continue
        if t.startswith('/*', i):
            j = t.find('*/', i + 2); i = n if j < 0 else j + 2; continue
        out.append(c); i += 1
    return ''.join(out)


def block_after(text, marker):
    at = text.find(marker)
    if at < 0:
        return ''
    s = text.find('{', at); depth = 0
    for j in range(s, len(text)):
        depth += text[j] == '{'; depth -= text[j] == '}'
        if depth == 0:
            return text[s:j + 1]
    return ''


comment = code('chat-comment.h')
host = code('chat-host.h')

test_mode = re.search(r'bool TestMode\(\)\s*\{([^}]*)\}', host)
check(test_mode and 'BROWSER_ANNOTATIONS_TEST' in test_mode.group(1), 'O11: Chat::TestMode() is the BROWSER_ANNOTATIONS_TEST guard', test_mode and test_mode.group(0))

wanted = re.search(r'bool UiWatchWanted\(\)\s*\{([^}]*)\}', comment)
check(wanted and re.search(r'static const bool on = TestMode\(\) &&', wanted.group(1)), 'O11: the watch is wanted only in test mode (read once)', wanted and wanted.group(0))
check(wanted and 'BROWSER_CHAT_UI_WATCH' in wanted.group(1) and '!= L"0"' in wanted.group(1), 'O11: BROWSER_CHAT_UI_WATCH=0 turns it off under test too (the idle measure of the published behaviour)')

start = block_after(comment, 'void UiWatchStart()')
guard, thread = start.find('if (!UiWatchWanted()'), start.find('std::thread(')
check(start and 0 <= guard < thread and re.search(r'if \(!UiWatchWanted\(\) \|\| uiWatch\.started\.exchange\(true\)\) return;', start),
      'O11: UiWatchStart returns before creating its thread when the watch is not wanted', start[:200])
check('UI thread watch started' in start, 'O11: the thread says in the log that it started (the idle measure reads that line)')
check(comment.count('PostMessageW(h, WM_APP + 5') == 1 and 'PostMessageW(h, WM_APP + 5' in start, 'O11: the 10 ms beat is posted from that thread only')
# the only other thread of the comment mode (the scroll follower) sleeps on an event: it never wakes by itself
follower = block_after(comment, 'void FollowLater()')
check(comment.count('std::thread(') == 2 and 'std::thread(' in follower and 'WaitForSingleObject(follower.wake, INFINITE)' in follower,
      'O11: the only other thread of the comment mode waits on an event (no periodic wake)', comment.count('std::thread('))
check(len(re.findall(r'\bSleep\(', comment)) == len(re.findall(r'\bSleep\(', start)) > 0, 'O11: nothing else in the comment mode wakes on a period (Sleep only in the watch)',
      [len(re.findall(r'\bSleep\(', comment)), len(re.findall(r'\bSleep\(', start))])
check(len(re.findall(r'\bUiWatchStart\(\)', comment)) == 2, 'O11: one definition, one call (at the click\'s early opening)', len(re.findall(r'\bUiWatchStart\(\)', comment)))
check(re.search(r'if \(m == WM_APP \+ 5\) \{ UiBeat\(w\); return 0; \}', comment), 'O11: the beat is handled by UiBeat only')
# the watch's target is only ever set while a bubble is open, and cleared when it closes (no beat to a closed bubble under test)
close = block_after(comment, 'void CloseBubble(bool focusPage) {')
check('uiWatch.to = nullptr' in close, 'O11: under test, the beat stops when the bubble closes')

print(f'o11 watch contract: {sum(checks)}/{len(checks)} checks passed')
sys.exit(0 if all(checks) else 1)
