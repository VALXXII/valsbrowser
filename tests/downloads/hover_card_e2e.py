"""The small windows of the Downloads and History icons, opened by resting on them while a card is on screen: real window,
real pointer.

    python tests/downloads/hover_card_e2e.py --app <built app dir> --out <dir under build/> [--only notes-compact,notes-top,notes-side,notice,update-compact,update-top] [--size 1044x788]

A SCREEN test, as hover_drag_e2e.py: it moves the real pointer and needs the session's desktop for itself. Until 0.6.2 a card
that had been clicked, or reached with F6, was the front window: resting on an icon then opened nothing until the page was
clicked.

  - notes-*:  just after an update (the files the helper leaves), « Nouveautés » on screen. Resting on each icon opens its
              window with the card never touched, then once it was clicked; the front stays where it was. Échap closes the
              small window and leaves the card, a second one closes the card. compact: nothing was ever downloaded. top: the
              card in its large size, which the small window overlaps in a window of this height: it is whole and above;
  - notice:   the same for a notification (a page removed from the history), reached with F6;
  - update-*: the same for the update's card (an ordinary start, offered from the saved result, no network), reached with F6.

In the compact column, for each of the three: the card in front, then a menu, « À propos », the full history or another
application is opened: still nothing at hover.

Isolation: a synthetic install root of <out> (LOCALAPPDATA there), the agent guard, one KILL_ON_JOB_CLOSE job per browser. The
only page loaded is on 127.0.0.1; the history and the downloads are fake files.
"""
from __future__ import annotations
import argparse, ctypes, ctypes.wintypes as W, http.server, importlib.util, json, os, shutil, subprocess, sys, threading, time, types
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('latest_pages_e2e', ROOT / 'tests' / 'history' / 'latest_pages_e2e.py')
L = importlib.util.module_from_spec(spec); spec.loader.exec_module(L)
sys.path.insert(0, str(ROOT / 'tests' / 'agent-guard')); import agent_guard as G   # noqa: E402
H, hd, dn, u32, hygiene = L.H, L.hd, L.dn, L.u32, L.hygiene
move, glide, click, key, rect, pointer = H.move, H.glide, H.click, H.key, H.rect, H.pointer
HISTORY, DOWNLOADS, DRAWER = L.OURS, L.THEIRS, L.DRAWER
CARD, UPDATE, TOAST, MENU = 'BrowserModalDialog', 'BrowserUpdateToast', 'LisiereContextToast', 'LisiereContextMenu'
VK_CONTROL, VK_ESCAPE, VK_F6 = H.VK_CONTROL, H.VK_ESCAPE, 0x75


class Session(L.Session):
    """One browser started from an install root of its own; `updated`: as the helper leaves it after an update."""

    def __init__(self, src, out, name, base, layout, size, updated=False, offer=False, downloads=False):
        self.name, self.out, self.layout = name, out / name, layout
        root = self.out / 'lad' / 'browser'; data = root / 'data'; version = json.loads((src / 'version.json').read_text('utf-8'))['version']
        for d in (root / 'versions', root / 'updates', data):
            d.mkdir(parents=True)
        shutil.copytree(src, root / 'versions' / version)

        def put(path, text):
            path.write_text(text, encoding='utf-8', newline='\n')
        put(root / 'current', version + '\n')
        put(root / 'updates' / 'state', f'browser-update-state 1\nnext-check {int(time.time()) + 9000}\nfailures 0\nnotified -\navailable {"99.9.9 1000" if offer else "-"}\ndismissed -\n')
        if updated:
            put(root / 'previous', 'installed 0.3.379\n'); put(root / 'updates' / 'pending', f'browser-pending 1\nnonce {"ab" * 16}\nversion {version}\n')
        put(data / 'settings', f'browser-settings 1\nrestore-tabs=1\nconfirm-close-tabs=0\ntabs-position={layout}\nannotation-onboarded=1\nannotation-connect-prompt=0\n')
        put(data / 'ui-language', 'browser-ui-language 1\nlanguage=fr\n')
        put(data / 'history', L.history_of(L.local_pages(base, 24)))
        put(data / 'session', f'browser-session-2\n0\n1\n"{base}/page"\n0\n')
        if downloads:
            rows = (f'C\t2000\t{int(time.time() * 1000) - i * 1000}\t{self.out / f"file{i}.txt"}\t{base}/file{i}.txt\t0\n' for i in range(5))   # the small window at its full height
            put(data / 'downloads', 'browser-downloads 2\n' + ''.join(rows))
        exe = root / 'versions' / version / 'browser.exe'; log = data / 'browser.log'
        env = {k: v for k, v in os.environ.items() if not k.upper().startswith(('BROWSER_', 'WEBVIEW2_'))}
        env = G.secure_env(dict(env, LOCALAPPDATA=str(self.out / 'lad'), BROWSER_NO_ONBOARDING='1'), work=self.out, exe=exe, agent=False)
        self.job = hd.Job(); self.pi = hd.Desk(False).start(str(exe), None, str(exe.parent), env, self.job, resume=False)
        self.b = types.SimpleNamespace(pid=self.pi.dwProcessId, log=lambda: log.read_text('utf-8', 'replace') if log.exists() else '')
        self.guard = dn.AgentQuietWatch(self.b.pid, log=log, work=self.out).start(); hd.k32.ResumeThread(self.pi.hThread)   # watched before it runs
        try:
            self.h = dn.wait(lambda: self.shown('LisiereBrowser'), 60)
            if not self.h:
                raise RuntimeError(f'{name}: no window')
            self.s = u32.GetDpiForWindow(self.h) / 96; dn.wait(lambda: f'NAVIGATION OK {base}/page' in self.b.log(), 30); time.sleep(1.0)
            u32.SetWindowPos(self.h, None, 10, 10, *size, 0x4); time.sleep(.8); self.front()
        except BaseException:
            self.close(); raise

    def close(self):
        for h in hd.windows_of(self.b.pid, 'LisiereBrowser'):
            u32.PostMessageW(h, 0x10, 0, 0)
        hd.k32.WaitForSingleObject(self.pi.hProcess, 20000); self.job.drain(20); hd.k32.CloseHandle(self.pi.hProcess); hd.k32.CloseHandle(self.pi.hThread)

    def press(self, x, y):
        """A real click at that place of the screen, the pointer back over the page after it."""
        move(x, y); time.sleep(.2); click(); time.sleep(.5); move(*self.away()); time.sleep(.3)

    def click_card(self, cls):
        l, t, _, _ = rect(self.shown(cls)); self.press(l + round(200 * self.s), t + round(27 * self.s))   # its title row, no button there

    def reach(self, cls):
        """F6 until that card has the keyboard: the page, the bar, then the card."""
        for n in range(9):
            if u32.GetForegroundWindow() == self.shown(cls):
                return True
            if n == 4:   # the keyboard was elsewhere: from the page again
                self.press(*self.away())
            key(VK_F6); time.sleep(.35)
        return u32.GetForegroundWindow() == self.shown(cls)

    def above(self, h):
        """True when no other window shows in front of h (its rounded corners left out)."""
        l, t, r, b = rect(h); m = round(14 * self.s); xs, ys = ([a + m + (z - a - 2 * m) * i // 6 for i in range(7)] for a, z in ((l, r), (t, b)))
        return all(u32.GetAncestor(u32.WindowFromPoint(W.POINT(x, y)), 2) == h for x in xs for y in ys)


def main() -> int:
    ap = argparse.ArgumentParser(); ap.add_argument('--app', required=True); ap.add_argument('--out', required=True); ap.add_argument('--only', default=''); ap.add_argument('--size', default='1044x788')
    a = ap.parse_args(); src, out = Path(a.app).resolve(), Path(a.out).resolve(); size = tuple(int(x) for x in a.size.split('x')); only = {n for n in a.only.split(',') if n}
    shutil.rmtree(out, ignore_errors=True); out.mkdir(parents=True); u32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    res = {'checks': {}, 'failures': []}; before = pointer()

    def check(name, ok, **seen):
        res['checks'][name] = {'ok': bool(ok), **seen}
        print(('ok   ' if ok else 'FAIL ') + name + ('  ' + json.dumps(seen, ensure_ascii=False, default=str) if seen else ''), flush=True)
        if not ok:
            res['failures'].append(name)
        return bool(ok)

    def both(s, icons, state, picture=''):
        """Rests on each icon in turn; the front must not move."""
        for name, cls in (('Downloads', DOWNLOADS), ('History', HISTORY)):
            s.leave(); front = u32.GetForegroundWindow(); ms = s.rest(icons[cls], cls); time.sleep(.35); shown = bool(s.shown(cls)); kept = u32.GetForegroundWindow() == front
            if picture:
                s.grab(f'{s.name}-{picture}-{name}.png', tuple(max(0, v) for v in rect(s.h)))
            check(f'{s.name}: {state}: resting on {name} opens its window, the front stays', kept and ms and shown, ms=ms, front_kept=kept)
        s.leave()

    def escape(s, icons, state, cls, closes):
        """The card in front and a small window open: Échap is for the small window, the next one for the card (the update's
        only gives the keyboard back: it closes with its own buttons)."""
        for name, small in (('Downloads', DOWNLOADS), ('History', HISTORY)):
            s.leave(); s.rest(icons[small], small); time.sleep(.3); was = bool(s.shown(small)); key(VK_ESCAPE); gone = dn.wait(lambda: not s.shown(small), 1.5, .02); time.sleep(.4)
            check(f'{s.name}: {state}: Échap closes the {name} window, the card stays', was and gone and s.shown(cls), was_open=was)
        in_front = u32.GetForegroundWindow() == s.shown(cls); key(VK_ESCAPE)
        if closes:
            check(f'{s.name}: {state}: with no small window open, Échap closes the card', in_front and dn.wait(lambda: not s.shown(cls), 3, .05), in_front=in_front)
        else:
            check(f'{s.name}: {state}: with no small window open, Échap gives the keyboard back, the card stays', in_front and dn.wait(lambda: u32.GetForegroundWindow() == s.h, 2, .05) and s.shown(cls), in_front=in_front)
        s.leave()

    def find(s):
        d = s.find_icon(); y = s.history_icon(d) if d else None
        return {DOWNLOADS: d, HISTORY: y} if check(f'{s.name}: both icons found, no card touched', d and y, downloads=d, history=y) else None

    def refusals(s, icons, cls, bring):
        """The card in front, then something that must keep the icons quiet, once per icon."""
        def dialogs():
            return [h for h in hd.windows_of(s.b.pid, CARD) if u32.IsWindowVisible(h)]   # « Nouveautés » is one of that class too

        def menu():
            s.leave(); click(right=True); return dn.wait(lambda: s.shown(MENU), 3)

        def about():
            had = dialogs(); u32.PostMessageW(s.h, 0x8001, ord('A'), 0); held['about'] = dn.wait(lambda: next((h for h in dialogs() if h not in had), None), 5); return held['about']

        def history():
            key(VK_CONTROL, True); key(ord('H')); key(VK_CONTROL, False)
            if not dn.wait(lambda: s.shown(DRAWER), 1.5):   # the card kept the keys for itself: from the page
                s.press(*s.away()); key(VK_CONTROL, True); key(ord('H')); key(VK_CONTROL, False)
            return dn.wait(lambda: s.shown(DRAWER), 3)

        def another():
            held['other'] = subprocess.Popen([sys.executable, str(ROOT / 'tests' / 'focus' / 'opened_behind_e2e.py'), '--holder'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)   # a plain window of ours
            hold = int(held['other'].stdout.readline()); l, t, r, b = rect(hold); move((l + r) // 2, (t + b) // 2 + 20); time.sleep(.2); click(); time.sleep(.3); return u32.GetForegroundWindow() == hold

        def leave_about():
            if held.get('about'):
                u32.PostMessageW(held['about'], 0x100, VK_ESCAPE, 0); dn.wait(lambda: held['about'] not in dialogs(), 4)

        def leave_other():
            if held.get('other'):
                held['other'].kill(); held.pop('other').wait()
        held = {}
        for what, enter, end, gone in (('a menu', menu, lambda: key(VK_ESCAPE), MENU), ('« À propos »', about, leave_about, None), ('the full history', history, lambda: key(VK_ESCAPE), DRAWER), ('another application', another, leave_other, None)):
            for name, small in (('Downloads', DOWNLOADS), ('History', HISTORY)):
                try:
                    front = bring(); there = bool(enter()); time.sleep(.3); card = bool(s.shown(cls))
                    if small == DOWNLOADS:
                        s.grab(f'{s.name}-refused-{len(res["checks"])}.png', tuple(max(0, v) for v in rect(s.h)))
                    s.leave(); ms = s.rest(icons[small], small); time.sleep(.2)
                    check(f'{s.name}: the card in front, then {what}: resting on {name} opens nothing', front and there and card and not ms and not s.shown(small), ms=ms, card_was_in_front=bool(front), there=there, card_on_screen=card)
                finally:
                    end(); time.sleep(.2)
                if gone:
                    dn.wait(lambda: not s.shown(gone), 3)
                time.sleep(.3); s.front()
        both(s, icons, 'after all that, back on the page')

    def notes(name, layout, downloads):
        s = Session(src, out, name, base, layout, size, updated=True, downloads=downloads)
        try:
            if not check(f'{name}: « Nouveautés » is on screen after the update', dn.wait(lambda: s.shown(CARD), 30)):
                return
            time.sleep(1.5); s.front(); icons = find(s)
            if not icons:
                return
            both(s, icons, 'card never touched'); s.click_card(CARD); check(f'{name}: a click on the card puts it in front', u32.GetForegroundWindow() == s.shown(CARD))
            both(s, icons, 'card clicked', picture='clicked')
            if layout == 'compact':
                def bring():
                    s.click_card(CARD); return u32.GetForegroundWindow() == s.shown(CARD)
                refusals(s, icons, CARD, bring); s.click_card(CARD)
            if layout == 'top':
                key(0x09); time.sleep(.2); was = rect(s.shown(CARD)); uia = out / 'uia.ps1'; uia.write_text(hd.UIA, encoding='utf-8'); s.b.popover = lambda: s.shown(CARD); s.b.desk = hd.Desk(False)
                said = hd.Browser.uia(s.b, uia, 'ReleaseNotesShowAll'); dn.wait(lambda: rect(s.shown(CARD)) != was, 3); time.sleep(1.0); l, t, r, b = rect(s.shown(CARD))
                check(f'{name}: « Voir tout »: the card is in its large size', b - t > was[3] - was[1], said=said, card=(l, t, r, b)); s.click_card(CARD)
                for what, cls in (('Downloads', DOWNLOADS), ('History', HISTORY)):
                    s.leave(); s.rest(icons[cls], cls); time.sleep(.4); p = s.shown(cls); box = rect(p) if p else None
                    s.grab(f'{name}-large-{what}.png', tuple(max(0, v) for v in rect(s.h)))
                    over = bool(p and box[3] > t and box[2] > l)
                    check(f'{name}: large card: the {what} window overlaps it, whole and above it', over and s.above(p), window=box)
            escape(s, icons, 'card in front', CARD, True)
        finally:
            s.close()

    def notice(name):
        s = Session(src, out, name, base, 'compact', size)
        try:
            time.sleep(1.0); icons = find(s)
            if not icons:
                return

            def bring():
                """A page removed from the small History window: its notification, for some seconds, then F6."""
                dn.wait(lambda: not s.shown(TOAST), 12); s.front(); s.leave(); s.rest(icons[HISTORY]); time.sleep(.3)   # the one before has left
                glide(s.part(80, 2), 150); time.sleep(.3); glide(s.part(234, 2), 100); time.sleep(.4); click(); dn.wait(lambda: s.shown(TOAST), 3); s.leave()
                return bool(s.shown(TOAST)) and s.reach(TOAST)
            check(f'{name}: a page removed: its notification is on screen, F6 reaches it', bring()); both(s, icons, 'notification in front', picture='notice')
            refusals(s, icons, TOAST, bring); check(f'{name}: the notification in front again', bring()); escape(s, icons, 'notification in front', TOAST, True)
        finally:
            s.close()

    def update(name, layout):
        s = Session(src, out, name, base, layout, size, offer=True)
        try:
            if not check(f'{name}: the update card is on screen', dn.wait(lambda: s.shown(UPDATE), 60)):
                return
            time.sleep(1.5); s.front(); icons = find(s)
            if not icons:
                return
            both(s, icons, 'update card never touched'); check(f'{name}: F6 reaches the update card', s.reach(UPDATE)); both(s, icons, 'update card reached with F6', picture='update')
            if layout == 'compact':
                refusals(s, icons, UPDATE, lambda: s.reach(UPDATE)); s.reach(UPDATE)
            escape(s, icons, 'update card in front', UPDATE, False)
        finally:
            s.close()

    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), H.Fixture); base = f'http://127.0.0.1:{srv.server_port}'; threading.Thread(target=srv.serve_forever, daemon=True).start()
    cases = {'notes-compact': lambda n: notes(n, 'compact', False), 'notes-top': lambda n: notes(n, 'top', True), 'notes-side': lambda n: notes(n, 'side', True),
             'notice': notice, 'update-compact': lambda n: update(n, 'compact'), 'update-top': lambda n: update(n, 'top')}
    try:
        for name, run in cases.items():
            if not only or name in only:
                try:
                    run(name)
                except Exception as e:   # the next case still runs
                    check(f'{name}: ran to its end', False, error=f'{type(e).__name__}: {e}')
    finally:
        key(VK_CONTROL, False); H.button(False); move(*before)
        (out / 'report.json').write_text(json.dumps(res, indent=1, ensure_ascii=False, default=str), encoding='utf-8'); hygiene.tidy(out, bool(res['failures']))
    print(f'{"FAIL" if res["failures"] else "PASS"}: {len(res["checks"])} checks, {len(res["failures"])} failures', flush=True)
    return 1 if res['failures'] else 0


if __name__ == '__main__':
    sys.exit(main())
