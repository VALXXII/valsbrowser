"""« Conserver » whose file could not be placed (QA 16/12 Téléchargements N1): the kept-aside rows. Real browser, real
engine, local server only.

    python tests/downloads/kept_aside_e2e.py --app <built app dir> --out <dir under the repo's build/> [--desktop hidden|visible]

The list file is written before the start with three rows of a keep that went wrong (what src/download-kept.h leaves):
« Gardé à part · nom pris » (KEEP_NAME_TAKEN), « Gardé à part · retiré » (KEEP_REMOVED), each with its hidden copy in
<app>/kept-downloads/aside, and « Non conservé · copie ratée » (KEEP_COPY_FAILED (112)). The transition itself is
tests/downloads/held_download_e2e.py keep-aside-removed and keep-blocked.
  1. the rows: accessible names « <fichier>, Gardé à part : nom pris. <phrase> » with the folder's own name, one
     « Enregistrer sous… » button each (no « Retirer », no « Réessayer »); the not-kept row: its sentence, « Réessayer »
     and « Retirer »;
  2. « Enregistrer sous… »: the save dialog proposes the file's name; the hidden copy moves to the chosen place, the row
     becomes a finished download there; attachment services check it even though the copy carried its zone mark (review 4);
  3. the row's menu from the keyboard (focus, the Menu key): the popover stays open, the menu says « Enregistrer sous… »,
     « Supprimer la copie… »; « Supprimer la copie… » asks (« Supprimer la copie de … ? », « Annuler » / « Supprimer »);
     « Annuler » keeps everything; « Supprimer » while a program holds the copy (review 3): the error notice says why,
     everything stays; its « Réessayer » once the program let go (Designer 17/12): no question again, the copy and the row go;
  4. with --desktop visible (screen lock held by the caller): captures of the rows, the menu and the question to <out>/*.png;
  4b. review 1c: a copy in kept-downloads/aside that no row names (its row lost), with its note: at the start it gets its row
     back, « Gardé à part · retiré » at the place its note gives;
  5. erasing data (review 1b, Val): « the last hour » then « all » (the real ClearLocalTracesSelected / ClearLocalTraces,
     through --workspace-test's « qa clear-downloads »): the kept-aside row and its copy stay, without their address, the
     other finished row goes; after a restart the row is still there and « Enregistrer sous… » (step 2) still saves it;
  5b. review 2 (after the restart): a kept-aside row whose hidden copy is gone (an antivirus took it): « Enregistrer sous… »
     opens no dialog, the row says « Copie disparue » (KEEP_COPY_GONE) with « Retirer » (its address was erased);
  6. no agent found or started (guard), nothing left running.

Isolation as tests/downloads/retry_more_e2e.py (held_download_e2e.py's helpers): a throwaway copy of the app and its profile,
a sealed environment with the agent guard, every process in a job object and stopped through it only, files only under <out>.
"""
import argparse, http.server, importlib.util, json, shutil, sys, threading, time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / 'tests' / 'hygiene')); import hygiene  # noqa: E402,F401
_spec = importlib.util.spec_from_file_location('retry_more_e2e', HERE / 'retry_more_e2e.py')
rm = importlib.util.module_from_spec(_spec); _spec.loader.exec_module(rm)
hd, dn, k32, u32 = rm.hd, rm.dn, rm.k32, rm.u32

WM_KEYDOWN, VK_APPS, VK_DOWN, VK_RETURN = 0x0100, 0x5D, 0x28, 0x0D
QA_COPYDATA = 0x464F5250   # « PROF »: the window protocol's « qa ... » commands, --workspace-test only
NAME_TAKEN, REMOVED, NOT_KEPT, SAVED_AS = 'rapport-annuel.pdf', 'outil-installation.exe', 'archive-photos.zip', 'rapport-final.pdf'
ORPHAN = 'facture-mars.pdf'   # a copy aside whose row was lost: brought back at the start (the oldest: out of the popover)
GONE = 'notes-reunion.docx'   # kept aside, its hidden copy gone before the start (the oldest row: out of the popover's four until step 5b)

# The help text (UIA HelpText) of one element: a notice's sentence after its title, read by screen readers (src/context-toast.h)
HELP = r'''param([int]$Hwnd, [string]$Id, [string]$Out)
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
$r = 'missing'
try { $root = [System.Windows.Automation.AutomationElement]::FromHandle([IntPtr]$Hwnd)
  $e = $root.FindFirst([System.Windows.Automation.TreeScope]::Subtree, (New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::AutomationIdProperty, $Id)))
  if ($e) { $r = 'help:' + $e.Current.HelpText } } catch { $r = 'error: ' + $_.Exception.Message }
[System.IO.File]::WriteAllText($Out, $r)
'''

INVOKE = r'''param([int]$Hwnd, [string]$Id, [string]$Out)
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
$r = 'missing'
try { $root = [System.Windows.Automation.AutomationElement]::FromHandle([IntPtr]$Hwnd)
  $e = $root.FindFirst([System.Windows.Automation.TreeScope]::Descendants, (New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::AutomationIdProperty, $Id)))
  if ($e) { $p = $null; if ($e.TryGetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern, [ref]$p)) { $p.Invoke(); $r = 'invoked:' + $e.Current.Name } else { $r = 'no-invoke' } } } catch { $r = 'error: ' + $_.Exception.Message }
[System.IO.File]::WriteAllText($Out, $r)
'''


def set_created(p, unix_ms):
    """The file's creation time (the start time a row brought back takes)."""
    c, W = hd.ctypes, hd.W
    k = c.WinDLL('kernel32', use_last_error=True)
    k.CreateFileW.restype = c.c_void_p
    k.CreateFileW.argtypes = [W.LPCWSTR, W.DWORD, W.DWORD, c.c_void_p, W.DWORD, W.DWORD, c.c_void_p]
    k.SetFileTime.argtypes = [c.c_void_p, c.POINTER(W.FILETIME), c.c_void_p, c.c_void_p]
    k.CloseHandle.argtypes = [c.c_void_p]
    h = k.CreateFileW(str(p), 0x100, 7, None, 3, 0, None)   # FILE_WRITE_ATTRIBUTES, OPEN_EXISTING
    t = (unix_ms + 11644473600000) * 10000
    ft = W.FILETIME(t & 0xFFFFFFFF, t >> 32)
    k.SetFileTime(h, c.byref(ft), None, None); k.CloseHandle(h)


def main() -> int:
    ap = argparse.ArgumentParser(); ap.add_argument('--app', required=True); ap.add_argument('--out', required=True)
    ap.add_argument('--desktop', choices=('hidden', 'visible'), default='hidden')
    a = ap.parse_args()
    src, out = Path(a.app).resolve(), Path(a.out).resolve()
    shutil.rmtree(out, ignore_errors=True); out.mkdir(parents=True)
    work = out / 'work'; work.mkdir()
    uia = work / 'uia.ps1'; uia.write_text(hd.UIA, encoding='utf-8')
    scripts = {}
    for name, text in (('focus', rm.FOCUS), ('dialog', rm.DIALOG), ('dump', rm.DUMP), ('shot', rm.SHOT), ('invoke', INVOKE), ('help', HELP)):
        scripts[name] = work / f'{name}.ps1'; scripts[name].write_text(text, encoding='utf-8')
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), rm.Fixture); srv.daemon_threads = True; base = f'http://127.0.0.1:{srv.server_port}'
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    desk = hd.Desk(a.desktop == 'hidden')
    visible = a.desktop == 'visible'
    res = {'checks': {}, 'failures': []}
    agent_lines = []

    def check(name, ok, **seen):
        res['checks'][name] = {'ok': bool(ok), **seen}
        if not ok:
            res['failures'].append(name)
        print(('ok   ' if ok else 'FAIL ') + name + ' ' + json.dumps(seen, ensure_ascii=False, default=str)[:2500], flush=True)

    def ps(script, args, o=None):
        o = o or work / f'ps-{time.monotonic_ns()}.txt'
        cmd = f'powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "{script}" {args} -Out "{o}"'
        pi = desk.start(None, cmd, str(work), flags=0x08000000)
        k32.WaitForSingleObject(pi.hProcess, 120000); k32.CloseHandle(pi.hProcess); k32.CloseHandle(pi.hThread)
        try:
            return o.read_bytes().decode('utf-8-sig', 'replace').strip()
        except OSError:
            return 'no output'

    def shot(name):
        if visible:
            p = out / f'{name}.png'; ps(scripts['shot'], '', p); return str(p)
        return ''

    def visible_of(pid, cls):
        return desk.run(lambda: [h for h in hd.windows_of(pid, cls) if u32.IsWindowVisible(h)]) or []

    def reopen(b):
        # the popover again, as a person would: the toolbar's « Téléchargements » button. A second download from the same page
        # no longer does it: the engine first asks « download multiple files? » (src/download-navigation.h), nothing opens.
        shown = next(iter(visible_of(b.pid, 'LisiereDownloads')), None)
        if shown:
            return shown
        h = next(iter(visible_of(b.pid, 'LisiereBrowser')), None)
        if h:
            ps(scripts['invoke'], f'-Hwnd {h} -Id Downloads')
        return dn.wait(lambda: next(iter(visible_of(b.pid, 'LisiereDownloads')), None), 15)

    def rows(b):
        return [l.split('\t') for l in b.model().splitlines()[1:] if l]

    app = out / 'app'; app.mkdir()
    for f in ('browser.exe', 'WebView2Loader.dll', 'version.json'):
        if (src / f).exists():
            shutil.copy2(src / f, app / f)
    shutil.copytree(src / 'assets', app / 'assets')
    for sub in ('Desktop', 'Documents', 'Downloads'):
        (app / 'home' / sub).mkdir(parents=True, exist_ok=True)
    folder = out / 'Telechargements'; folder.mkdir(); chosen = out / 'choisi'; chosen.mkdir()
    aside = app / 'kept-downloads' / 'aside'; aside.mkdir(parents=True)
    copies = {NAME_TAKEN: aside / f'4242-7-{NAME_TAKEN}', REMOVED: aside / f'4242-8-{REMOVED}'}
    contents = {NAME_TAKEN: b'%PDF-1.4 kept aside ' + bytes(range(256)) * 64, REMOVED: b'MZ kept aside ' + bytes(range(256)) * 96}
    for n, p in copies.items():
        p.write_bytes(contents[n])
    # review 4: the copy already carries its zone mark (as a copy of a downloaded file does): attachment services still check
    # the saved file (before, a marked copy skipped them)
    with open(str(copies[NAME_TAKEN]) + ':Zone.Identifier', 'w', encoding='utf-8') as z:
        z.write('[ZoneTransfer]\nZoneId=3\n')
    (folder / NAME_TAKEN).write_bytes(b'another file with the same name')   # what took the name
    now = int(time.time() * 1000)
    seeded = [
        ['F', '2048', str(now - 240000), str(folder / GONE), 'https://exemple.test/notes-reunion.docx', '@download_kept_removed#KEEP_REMOVED', '', str(aside / f'4242-9-{GONE}')],
        ['F', str(len(contents[NAME_TAKEN])), str(now - 120000), str(folder / NAME_TAKEN), 'https://exemple.test/rapport-annuel.pdf', '@download_kept_name_taken#KEEP_NAME_TAKEN', 'application/pdf', str(copies[NAME_TAKEN])],
        ['F', str(len(contents[REMOVED])), str(now - 60000), str(folder / REMOVED), 'https://exemple.test/outil-installation.exe', '@download_kept_removed#KEEP_REMOVED', '', str(copies[REMOVED])],
        ['F', '3000000', str(now - 180000), str(folder / NOT_KEPT), 'https://exemple.test/archive-photos.zip', '@download_not_kept#KEEP_COPY_FAILED (112)', 'application/zip'],
    ]
    orphan = aside / f'4243-12-{ORPHAN}'; orphan.write_bytes(b'%PDF-1.4 orphan ' + bytes(range(256)) * 8)
    (aside / f'4243-12-{ORPHAN}.path').write_bytes(str(folder / ORPHAN).encode('utf-8'))
    set_created(orphan, now - 300000)
    (app / 'downloads').write_text('browser-downloads 2\n' + ''.join('\t'.join(r) + '\n' for r in seeded), encoding='utf-8', newline='\n')
    guard = dn.guarded_env(hd.sealed_env(app, '', dn.free_port(), None), app)   # SAFETY proven before the launch (hd.Browser guards its own too)
    if guard.get('BROWSER_ANNOTATIONS_TEST') != '1':
        raise SystemExit('agent guard missing: nothing started')
    b = hd.Browser(app, base, folder, desk, browser_args='--workspace-test')

    def qa(text):
        class CDS(hd.ctypes.Structure):
            _fields_ = [('dwData', hd.ctypes.c_size_t), ('cbData', hd.W.DWORD), ('lpData', hd.ctypes.c_void_p)]

        def send():
            h = next(iter(hd.windows_of(b.pid, 'LisiereBrowser')), None)
            if not h:
                return 0
            buf = hd.ctypes.create_unicode_buffer(text); cds = CDS(QA_COPYDATA, hd.ctypes.sizeof(buf), hd.ctypes.cast(buf, hd.ctypes.c_void_p))
            r = hd.ctypes.c_size_t(); u32.SendMessageTimeoutW(h, 0x4A, 0, hd.ctypes.byref(cds), 2, 8000, hd.ctypes.byref(r)); return r.value
        return desk.run(send)
    try:
        op = b.connect(lambda t: t.get('url', '') == base + '/page', 60)
        if not op or not dn.wait(lambda: 'NAVIGATION OK ' + base + '/page' in b.log(), 30):
            raise RuntimeError('the fixture page did not load')
        time.sleep(1)
        rm.SLOW['value'] = False
        dn.ev(op, f"location.href='{base}/small.bin'")   # opens the popover
        pop = dn.wait(lambda: b.popover(), 20)
        time.sleep(2)
        tree = ps(scripts['dump'], f'-Hwnd {pop}') if pop else 'no popover'
        lines = tree.splitlines()
        named = lambda n: next((l for l in lines if l.startswith('DownloadItem|' + n)), '')
        ids_after = lambda n: [l.split('|')[0] for l in lines[lines.index(named(n)) + 1:][:2]] if named(n) else []
        shot('rangees-gardees-a-part')
        # ---- 4b. review 1c: the copy without a row got its row back at the start
        back = next((r for r in rows(b) if r[3].endswith(ORPHAN)), [])
        check('copy_without_a_row_gets_its_row_back_at_the_start', back[:1] == ['F'] and back[3:4] == [str(folder / ORPHAN)] and back[4:5] == ['']
              and back[5:6] == ['@download_kept_removed#KEEP_REMOVED'] and back[7:8] == [str(orphan)] and orphan.exists()
              and any('a copy without a row got its row back: ' + ORPHAN in l for l in b.log().splitlines()), row=back)
        # ---- 1. the rows
        taken, removed, notkept = named(NAME_TAKEN), named(REMOVED), named(NOT_KEPT)
        check('kept_aside_rows_say_their_cause_and_folder',
              taken.startswith(f'DownloadItem|{NAME_TAKEN}, Gardé à part : nom pris. Un autre fichier porte déjà ce nom dans « Telechargements »')
              and removed.startswith(f'DownloadItem|{REMOVED}, Gardé à part : retiré. Un programme (souvent l’antivirus) a retiré le fichier de « Telechargements »'),
              name_taken=taken, removed=removed)
        check('kept_aside_rows_offer_save_as_only', ids_after(NAME_TAKEN)[:1] == ['DownloadSaveAs'] and ids_after(REMOVED)[:1] == ['DownloadSaveAs']
              and 'DownloadRemove' not in ids_after(NAME_TAKEN)[1:2] and 'DownloadRemove' not in ids_after(REMOVED)[1:2]
              and any(l == 'DownloadSaveAs|Enregistrer sous…' for l in lines),
              after_name_taken=ids_after(NAME_TAKEN), after_removed=ids_after(REMOVED))
        check('not_kept_row_is_an_ordinary_failure', notkept.startswith(f'DownloadItem|{NOT_KEPT}, Échec : Non conservé · copie ratée. Browser n’a pas pu garder ce fichier. Téléchargez-le de nouveau.')
              and ids_after(NOT_KEPT) == ['DownloadRetry', 'DownloadRemove'], row=notkept, after=ids_after(NOT_KEPT))

        # ---- 3. the menu and the question, on the « retiré » row (first: « Annuler », then « Supprimer »)
        def menu_delete(answer):
            pop = b.popover()
            focused = ps(scripts['focus'], f'-Hwnd {pop} -Match "{REMOVED}"') if pop else 'no popover'
            desk.run(lambda: u32.PostMessageW(pop, WM_KEYDOWN, VK_APPS, 0))
            menu = dn.wait(lambda: next(iter(visible_of(b.pid, 'LisiereContextMenu')), None), 10)
            items = ps(scripts['dump'], f'-Hwnd {menu}') if menu else 'no menu'
            still = bool(b.popover()) and bool(desk.run(lambda: u32.IsWindowVisible(pop)))
            menu_shot = shot('menu-' + answer)
            if menu:
                desk.run(lambda: (u32.PostMessageW(menu, WM_KEYDOWN, VK_DOWN, 0), u32.PostMessageW(menu, WM_KEYDOWN, VK_RETURN, 0)))
            dialog = dn.wait(lambda: next(iter(visible_of(b.pid, 'BrowserModalDialog')), None), 10)
            time.sleep(.6)
            said = ps(scripts['dump'], f'-Hwnd {dialog}') if dialog else 'no dialog'
            question_shot = shot('question-' + answer)
            done = ps(scripts['invoke'], f'-Hwnd {dialog} -Id {"DialogCancel" if answer == "annuler" else "DialogDelete"}') if dialog else 'no dialog'
            time.sleep(1.5)
            return focused, items, still, said, done, menu_shot, question_shot

        focused, items, still, said, done, *_ = menu_delete('annuler')
        check('row_menu_from_the_keyboard_keeps_the_popover_open', focused.startswith('focused:') and still
              and 'Enregistrer sous…' in items and 'Supprimer la copie…' in items and items.index('Enregistrer sous…') < items.index('Supprimer la copie…'),
              focused=focused[:80], popover_still_open=still, menu=items)
        # the body (« Elle ne pourra pas être récupérée. ») is drawn text, not a UIA element: it shows on the capture
        check('delete_question_asks_and_cancel_keeps_everything', f'Supprimer la copie de {REMOVED} ?' in said
              and 'DialogCancel|Annuler' in said and 'DialogDelete|Supprimer' in said and done.startswith('invoked') and copies[REMOVED].exists()
              and any(r[3].endswith(REMOVED) for r in rows(b)), question=said, answer=done)
        # the popover went when the question took the focus: shown again from the toolbar
        reopen(b); time.sleep(1.5)
        # review 3: a program holds the copy (opened without delete sharing): « Supprimer » is refused; the error notice says
        # why and what to do, the copy and the row stay
        held = open(copies[REMOVED], 'rb')
        try:
            focused, items, still, said, done, *_ = menu_delete('refus')
            toast = dn.wait(lambda: next(iter(visible_of(b.pid, 'LisiereContextToast')), None), 10)
            notice = ps(scripts['dump'], f'-Hwnd {toast}') if toast else 'no notice'
            notice += '\n' + (ps(scripts['help'], f'-Hwnd {toast} -Id DownloadKeptDeleteFailed') if toast else '')   # the why: the notice's help text
            shot('suppression-refusee')
        finally:
            held.close()
        check('delete_refused_says_why_and_keeps_the_copy', done.startswith('invoked') and 'La copie n’a pas pu être supprimée' in notice
              and 'Un autre programme (souvent l’antivirus) l’utilise encore. Elle reste gardée à part.' in notice and 'DownloadKeptDeleteFailedAction|Réessayer' in notice
              and copies[REMOVED].exists() and any(r[3].endswith(REMOVED) for r in rows(b)) and any('the copy could not be deleted (32)' in l for l in b.log().splitlines()),
              answer=done, notice=notice, log=[l for l in b.log().splitlines() if 'kept aside' in l or 'notice' in l][-6:])
        # Designer 17/12: the program let go, the notice's « Réessayer » deletes without asking again: the copy and the row go
        retried = ps(scripts['invoke'], f'-Hwnd {toast} -Id DownloadKeptDeleteFailedAction') if toast else 'no notice'
        gone = dn.wait(lambda: not copies[REMOVED].exists() and not any(r[3].endswith(REMOVED) for r in rows(b)), 10)
        asked_again = sum('delete question asked' in l for l in b.log().splitlines())
        check('delete_copy_removes_the_copy_and_the_row', retried.startswith('invoked') and bool(gone) and asked_again == 2
              and any('delete tried again from the notice' in l for l in b.log().splitlines()),
              answer=retried, questions=asked_again, copy_left=copies[REMOVED].exists(), rows=[r[:1] + r[3:4] for r in rows(b)],
              log=[l for l in b.log().splitlines() if 'kept aside' in l or 'MODAL' in l][-12:])

        # ---- 5. erasing data (Val's decision): the kept-aside row and its copy stay, without their address
        def erased(scope):
            answered = qa('qa clear-downloads ' + scope); time.sleep(1.5)
            on_disk = [l.split('\t') for l in (app / 'downloads').read_text(encoding='utf-8').splitlines()[1:] if l]
            kept = next((r for r in on_disk if r[3].endswith(NAME_TAKEN)), [])
            return answered, kept, on_disk
        answered, kept, on_disk = erased('hour')
        check('erase_last_hour_keeps_the_kept_aside_row_without_its_address', answered == 1 and kept[5:6] == ['@download_kept_name_taken#KEEP_NAME_TAKEN']
              and kept[4:5] == [''] and kept[7:8] == [str(copies[NAME_TAKEN])] and copies[NAME_TAKEN].exists()
              and not any(r[3].endswith(NOT_KEPT) for r in on_disk), answered=answered, rows=[r[:1] + r[3:6] for r in on_disk])
        answered, kept, on_disk = erased('all')
        check('erase_all_keeps_the_kept_aside_row_and_its_copy', answered == 1 and kept[5:6] == ['@download_kept_name_taken#KEEP_NAME_TAKEN']
              and kept[7:8] == [str(copies[NAME_TAKEN])] and copies[NAME_TAKEN].exists() and len(on_disk) == 3 and orphan.exists()
              and all(r[5].startswith('@download_kept_') and r[4] == '' for r in on_disk), answered=answered, rows=[r[:1] + r[3:6] for r in on_disk])
        agent_lines.extend(l for l in b.log().splitlines() if dn.AGENT_ACTIVE.search(l))
        b.close()
        b = hd.Browser(app, base, folder, desk, browser_args='--workspace-test')   # the restart: the same profile, read from its files
        op = b.connect(lambda t: t.get('url', '') == base + '/page', 60)
        if not op or not dn.wait(lambda: 'NAVIGATION OK ' + base + '/page' in b.log(), 30):
            raise RuntimeError('the fixture page did not load after the restart')
        time.sleep(1)
        # ---- 2. « Enregistrer sous… » on the « nom pris » row (after the erase and the restart)
        dn.ev(op, f"location.href='{base}/small.bin'"); dn.wait(lambda: b.popover(), 20); time.sleep(1.5)
        invoked = b.uia(uia, 'DownloadSaveAs')
        dialog = dn.wait(lambda: next(iter(visible_of(b.pid, '#32770')), None), 15)
        target = chosen / SAVED_AS
        time.sleep(2.5)
        answer = ps(scripts['dialog'], f'-Hwnd {dialog} -Path "{target}" -Name {NAME_TAKEN}') if dialog else 'no dialog'
        saved = dn.wait(lambda: target.exists() and not copies[NAME_TAKEN].exists(), 20)
        time.sleep(1.5)
        row = next((r for r in rows(b) if r[3] == str(target)), [])
        check('save_as_moves_the_copy_where_chosen_after_erase_and_restart', bool(saved) and target.read_bytes() == contents[NAME_TAKEN] and row[:1] == ['C'] and len(row) < 8
              and (folder / NAME_TAKEN).read_bytes() == b'another file with the same name'
              and any('kept aside, saved: attachment services check it' in l for l in b.log().splitlines()),
              invoked=invoked, answer=[l for l in answer.splitlines() if not l.startswith('el:')][:6], row=row, copy_left=copies[NAME_TAKEN].exists())
        # ---- 5b. review 2: the hidden copy is gone: no dialog, the row says it (now the first « Enregistrer sous… »)
        pop = reopen(b) or b.popover(); time.sleep(1.5)
        tree = ps(scripts['dump'], f'-Hwnd {pop}') if pop else 'no popover'; lines = tree.splitlines()
        gone_before = named(GONE)
        invoked = b.uia(uia, 'DownloadSaveAs')
        no_dialog = not dn.wait(lambda: next(iter(visible_of(b.pid, '#32770')), None), 4)
        gone_row = dn.wait(lambda: next((r for r in rows(b) if r[3].endswith(GONE) and r[5] == '@download_kept_copy_gone#KEEP_COPY_GONE'), None), 10)
        pop = b.popover() or pop
        tree = ps(scripts['dump'], f'-Hwnd {pop}') if pop else 'no popover'; lines = tree.splitlines()
        check('copy_gone_save_as_says_it_instead_of_a_failed_save', gone_before.startswith(f'DownloadItem|{GONE}, Gardé à part') and no_dialog and bool(gone_row)
              and len(gone_row) < 8 and named(GONE).startswith(f'DownloadItem|{GONE}, Échec : Copie disparue. ') and ids_after(GONE)[:1] == ['DownloadRemove']
              and any('hidden copy is gone (before Save as)' in l for l in b.log().splitlines()),
              invoked=invoked, before=gone_before, after=named(GONE), after_ids=ids_after(GONE), row=gone_row)
    except Exception as e:   # noqa: BLE001 - reported as a failure
        check('harness', False, error=repr(e))
    finally:
        agent_lines.extend(l for l in b.log().splitlines() if dn.AGENT_ACTIVE.search(l))
        b.close()
        srv.shutdown()
    check('no_agent_found_or_started', not agent_lines, lines=agent_lines[:5])
    (out / 'result.json').write_text(json.dumps(res, indent=1, ensure_ascii=False), encoding='utf-8')
    n, bad = len(res['checks']), len(res['failures'])
    print(f'{n - bad}/{n} checks passed' + (f'; failed: {", ".join(res["failures"])}' if bad else ''))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
