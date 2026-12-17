// Quality review 16/12/2026, zone « Onglets » (src/tabs-integration.h and the src/main.cpp lines that call it), through
// the host's own state on a window of its own desktop, never displayed: nothing reaches the user's screen, mouse,
// keyboard or foreground. Tabs carry no WebView2 controller (no runtime, no network); files go to <out> only.
//   2   the keyboard stays in the strip after Entrée on a close button and after Ctrl+Maj+Page préc. / suiv.;
//   7   the column's list scrolls on its own while a dragged row stays at its end (the timing rule);
//   8   Ctrl+Maj+F is said (on / off), and « Mode Focus »'s note follows the tabs' position;
//   9   a session or volumes save that fails shows the error toast with « Réessayer », which saves again;
//   10  « Rouvrir l'onglet fermé » at 128 tabs: the limit toast, the menus' row active (Fenêtres 26);
//   13  the close question's cases; a window closed among others is set aside (5 at most, until the browser closes,
//       never a private window, erased with the history) and Ctrl+Maj+T / the menus / the profile menu reopen it;
//   15  a refused split view drop: the reason is the last thing said.
// Points 12, 21: tests/i18n_test.cpp; 13: tests/modal_test.cpp; 14: tests/session_test.cpp; 20 and the note of 8 in
// the real Réglages drawer: tests/atelier-a/settings_layout_keep_test.cpp.
// Usage: tabs_qa_test.exe <out folder>
#ifndef BROWSER_MAIN_HOST_TESTS   // tests/main-host/main_host_tests.cpp includes src/main.cpp once for several tests
#include "../../src/main.cpp"
#endif
#include <cstdio>
#include <filesystem>

static int qaFailures = 0, qaChecks = 0;
static void QaExpect(bool ok, const char* what) { ++qaChecks; std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++qaFailures; }
static std::shared_ptr<Tab> QaTab(const wchar_t* name) { auto t = std::make_shared<Tab>(); t->title = name; t->home = false; t->uri = std::wstring(L"https://") + name + L".test/"; t->revealed = true; return t; }
static bool QaEnabled(const std::vector<CM::Item>& items, int id) { for (const auto& i : items) if (i.id == id) return i.enabled; return false; }
static const CM::Item* QaItem(const std::vector<CM::Item>& items, int id) { for (const auto& i : items) if (i.id == id) return &i; return nullptr; }

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2) { std::fputs("usage: tabs_qa_test <out folder>\n", stderr); return 2; }
    const std::wstring out = argv[1]; std::filesystem::create_directories(out);
    const std::wstring deskName = L"BrowserTabsQa" + std::to_wstring(GetCurrentProcessId());
    HDESK desk = CreateDesktopW(deskName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk || !SetThreadDesktop(desk)) { std::fprintf(stderr, "FAIL: own desktop (%lu)\n", GetLastError()); return 1; }
    instance = GetModuleHandleW(nullptr); logFile = out + L"\\tabs-qa.log"; std::filesystem::remove(logFile);
    window = CreateWindowExW(0, L"STATIC", L"tabs qa", WS_POPUP, 0, 0, 1180, 815, nullptr, nullptr, instance, nullptr);
    if (!window) { std::fputs("FAIL: window\n", stderr); return 1; }
    ShowWindow(window, SW_SHOWNORMAL); chrome.width = 1180; chrome.height = 815;

    // 2. Entrée on a close button, Ctrl+Maj+Page préc. / suiv.: the keyboard lands on a tab, never on nothing.
    {   auto a = QaTab(L"Alpha"), b = QaTab(L"Beta"), c = QaTab(L"Gamma"), d = QaTab(L"Delta");
        pages = {a, b, c, d}; current = 1; b->usedAt = ++useClock; ApplyPages(); chrome.Build((int)pages.size(), current);
        SetFocus(window); QaExpect(GetFocus() == window, "2: the window takes the keyboard (its own desktop)");
        keyboardFocus = NativeChrome::CloseBase + 1; WndProc(window, WM_KEYDOWN, VK_RETURN, 0);   // the active tab's close button
        QaExpect(pages.size() == 3 && Active() != b && keyboardFocus == NativeChrome::TabBase + current && GetFocus() == window && keyboardModality,
                 "2: Entrée on the active tab's close button: the keyboard on the tab now active");
        const auto active = Active(); keyboardFocus = NativeChrome::CloseBase + 2; WndProc(window, WM_KEYDOWN, VK_RETURN, 0);   // a background tab (the last)
        QaExpect(pages.size() == 2 && Active() == active && keyboardFocus == NativeChrome::TabBase + 1 && GetFocus() == window,
                 "2: Entrée on a background tab's close button: the keyboard on its neighbour");
        a = QaTab(L"One"); b = QaTab(L"Two"); c = QaTab(L"Three");   // fresh tabs: the closed ones stay closed
        pages = {a, b, c}; current = 1; b->usedAt = ++useClock; ApplyPages(); chrome.Build(3, current);
        SetFocus(window); keyboardFocus = NativeChrome::TabBase + 1; Command(MoveTabLeft);
        QaExpect(pages[0] == b && current == 0 && keyboardFocus == NativeChrome::TabBase + 0 && GetFocus() == window, "2: Ctrl+Maj+Page préc.: the keyboard follows the moved tab");
        Command(MoveTabRight); Command(MoveTabRight);
        QaExpect(pages[2] == b && current == 2 && keyboardFocus == NativeChrome::TabBase + 2, "2: Ctrl+Maj+Page suiv. twice: still on the moved tab");
        keyboardFocus = 0; Command(MoveTabLeft);
        QaExpect(pages[1] == b && keyboardFocus == 0, "2: a move made while the keyboard is not in the strip does not pull it there");
    }

    // 7. The rule: 480 DIP a second in the 16 DIP bands, never past the ends, a stalled frame capped at 50 ms.
    {   const float top = 100, bottom = 500, max = 1000;
        QaExpect(SidebarAutoScrollDirection(490, top, bottom, 200, max) == 1 && SidebarAutoScrollDirection(110, top, bottom, 200, max) == -1, "7: the bands at both ends");
        QaExpect(SidebarAutoScrollDirection(300, top, bottom, 200, max) == 0 && SidebarAutoScrollDirection(110, top, bottom, 0, max) == 0 && SidebarAutoScrollDirection(490, top, bottom, max, max) == 0,
                 "7: nothing in the middle nor past an end");
        QaExpect(std::fabs(SidebarAutoScrolled(490, top, bottom, 200, max, 1000.0 / 60) - 208) < .01f, "7: one 60 Hz frame = the former 8 DIP step");
        float s = 200; for (int i = 0; i < 60; ++i) s = SidebarAutoScrolled(490, top, bottom, s, max, 1000.0 / 60);
        QaExpect(std::fabs(s - 680) < .1f, "7: a still pointer for one second: 480 DIP (before: 0)");
        QaExpect(SidebarAutoScrolled(110, top, bottom, 10, max, 1000) == 0 && SidebarAutoScrolled(490, top, bottom, 990, max, 1000) == max, "7: stops at the list's ends");
        QaExpect(std::fabs(SidebarAutoScrolled(490, top, bottom, 200, max, 5000) - 224) < .01f, "7: a stalled thread never jumps the list (50 ms at most)");
        SidebarAutoScrollTick(); QaExpect(sidebarAutoScrollAt == 0, "7: no drag: the timer stops itself");
    }

    // 8. Ctrl+Maj+F said; the note names the edge that brings the bars back.
    {   pages = {QaTab(L"Focus")}; current = 0; ApplyPages();
        settings.focusMode = true; FocusModeAnnounce();
        QaExpect(tabsSaid.text == TR(focus_mode_on_announce) && tabsSaid.activity == L"FocusMode" && tabsSaid.text.find(L"Ctrl+") != std::wstring::npos, "8: Mode Focus on: said, with the way out");
        settings.focusMode = false; FocusModeAnnounce();
        QaExpect(tabsSaid.text == TR(focus_mode_off_announce), "8: Mode Focus off: said");
        using BrowserSettings::TabsPosition; namespace SU = NativeChrome::SettingsUI;
        QaExpect(std::wstring(SU::FocusModeNote(TabsPosition::Top)) == TR(settings_focus_mode_note) && std::wstring(SU::FocusModeNote(TabsPosition::Side)) == TR(settings_focus_mode_note_side) &&
                 std::wstring(SU::FocusModeNote(TabsPosition::Compact)) == TR(settings_focus_mode_note_side), "8: the note: top bar -> the top, both side layouts -> the left edge");
    }

    // 9. A save that fails while browsing: the error toast with the reason and « Réessayer », which saves again.
    {   pages = {QaTab(L"Saved"), QaTab(L"Kept")}; current = 1; ApplyPages(); sessionReady = true;
        const std::wstring good = out + L"\\data", bad = out + L"\\missing\\folder";
        std::filesystem::create_directories(good); std::filesystem::remove_all(out + L"\\missing");
        sessionFile = bad + L"\\session"; tabsToastShown = {}; SaveSession();
        QaExpect(tabsToastShown.id == L"TabsNotSavedToast" && tabsToastShown.done, "9: session not written: the error toast");
        QaExpect(tabsToastShown.detail == TR(not_saved_busy) && tabsToastShown.help == TR(not_saved_busy_help),
                 "9: a folder that is not there: « Fichier occupé ou bloqué » on the line, the whole sentence for the tooltip and screen readers");
        sessionFile = good + L"\\session"; std::filesystem::remove(sessionFile); tabsToastCleared.clear(); if (tabsToastShown.done) tabsToastShown.done(true);
        QaExpect(tabsToastCleared == L"TabsNotSavedToast", "9: the save that worked takes the toast away");
        {   std::string bytes; ProfileStore::ReadAll(sessionFile, bytes); std::istringstream in(bytes); const auto back = BrowserSession::Read(in);
            QaExpect(back.urls.size() == 2 && back.active == 1, "9: « Réessayer » writes the session"); }
        dataDir = bad; tabsToastShown = {}; SaveAudioVolumes();
        QaExpect(tabsToastShown.id == L"VolumesNotSavedToast" && tabsToastShown.done && !tabsToastShown.detail.empty() && !tabsToastShown.help.empty(), "9: volumes not written: the error toast, a reason and its sentence");
        dataDir = good; std::filesystem::remove(AudioFile()); if (tabsToastShown.done) tabsToastShown.done(true);
        QaExpect(std::filesystem::exists(AudioFile()), "9: « Réessayer » writes the volumes");
        dataDir = bad; windowClosing = true; tabsToastShown = {}; SaveAudioVolumes(); sessionFile = bad + L"\\session"; SaveSession(); windowClosing = false;
        QaExpect(tabsToastShown.id.empty(), "9: nothing while the window closes (it is gone right after)");
        QaExpect(TabsWriteFailure(ENOSPC) == 1 && TabsWriteFailure(EACCES) == 2 && TabsWriteFailure(EROFS) == 2 && TabsWriteFailure(ENOENT) == 0 &&
                 TabsReplaceFailure(ERROR_DISK_FULL) == 1 && TabsReplaceFailure(ERROR_HANDLE_DISK_FULL) == 1 && TabsReplaceFailure(ERROR_WRITE_PROTECT) == 2 &&
                 TabsReplaceFailure(ERROR_ACCESS_DENIED) == 0 && TabsReplaceFailure(ERROR_SHARING_VIOLATION) == 0,
                 "9: the reason comes from the error: disk full, write-protected, else busy or unreachable (a held file: access denied at the replace)");
        for (auto help : {TR(not_saved_disk_full_help), TR(not_saved_write_protected_help), TR(not_saved_busy_help), TR(profile_busy_detail)})
            QaExpect(std::wstring(help).find(L". ") != std::wstring::npos && std::wstring(help).find(L":\\") == std::wstring::npos, "9: the tooltip says the reason, then what to do, no path");
        sessionReady = false; dataDir = good;
    }

    // 10 (Fenêtres 26). « Rouvrir l'onglet fermé » with 128 tabs: the limit toast, nothing opened, the rows active.
    {   pages.clear(); for (int i = 0; i < 128; ++i) pages.push_back(QaTab(L"Full")); current = 0; ApplyPages();
        closedTabs = {{L"https://closed.test/", L"Closed", 3}}; tabsToastShown = {};
        Command('U');
        QaExpect(pages.size() == 128 && tabsToastShown.id == L"TabLimitToast" && closedTabs.size() == 1, "10: Ctrl+Maj+T at 128 tabs: the limit toast, the closed tab kept");
        if (tabsToastShown.done) tabsToastShown.done(false);
        QaExpect(closedTabs.size() == 1, "10: the toast dismissed: the closed tab still listed");
        QaExpect(QaEnabled(EmptyAreaMenuItems(), EmptyReopen), "10: the tab bar's menu: « Rouvrir l'onglet fermé » active at the limit");
        closedTabs.clear(); QaExpect(!QaEnabled(EmptyAreaMenuItems(), EmptyReopen), "10: nothing closed: the row greyed as before");
        tabsToastShown = {}; Command('U'); QaExpect(tabsToastShown.id.empty(), "10: nothing closed: no toast");
    }

    // 13. The close question's sentence says what really happens (the profile's last window here: no window id).
    {   namespace MD = NativeChrome::Modal; windowId.clear(); const bool restore = settings.restoreTabs, clear = settings.clearOnExit;
        settings.restoreTabs = true; settings.clearOnExit = true;
        QaExpect(CloseWindowNote() == 1 && MD::CloseWindowSpec(12, L"", L"", CloseWindowNote()).body == TR(close_window_restore_note),
                 "13: « Effacer en quittant » and « Rouvrir les onglets » on: « Les onglets seront rouverts au prochain démarrage. »");
        sessionFile = dataDir + L"\\session"; downloadsFile = dataDir + L"\\downloads";
        { std::ofstream f{std::filesystem::path(sessionFile)}; f << "browser-session-2\n0\n1\n\"https://kept.test/\"\n0\n"; }
        WipeLocalTraceFiles();   // what « Effacer en quittant » erases on disk at the close
        QaExpect(std::filesystem::exists(sessionFile) && std::filesystem::file_size(sessionFile) > 0, "13: « Effacer en quittant » keeps the session file: that sentence stays true");
        settings.restoreTabs = false;
        QaExpect(CloseWindowNote() == 2 && MD::CloseWindowSpec(12, L"", L"", CloseWindowNote()).body == TR(close_window_cleared_note),
                 "13: « Effacer en quittant » on, not reopened: « L’historique sera effacé : ces onglets ne pourront pas être rouverts. »");
        settings.clearOnExit = false;
        QaExpect(CloseWindowNote() == 0 && MD::CloseWindowSpec(12, L"", L"", CloseWindowNote()).body == TR(close_window_history_note),
                 "13: neither: « Ils ne seront pas rouverts au prochain démarrage. Les pages restent dans l’Historique. »");
        settings.restoreTabs = restore; settings.clearOnExit = clear;
    }

    // 13 (lot 2). One window closed among others: set aside, then reopened by Ctrl+Maj+T, the menus, the profile menu.
    {   namespace MD = NativeChrome::Modal; namespace WS = WindowSessions; namespace CW = WindowSessions::Closed; namespace PM = NativeChrome::ProfileMenu;
        const std::wstring savedData = dataDir; dataDir = out + L"\\closed-windows"; std::filesystem::remove_all(dataDir); std::filesystem::create_directories(WS::Dir(dataDir));
        auto session = [&](const std::wstring& id) { std::ofstream f{std::filesystem::path(WS::File(dataDir, id))}; f << "browser-session-2\n0\n1\n\"https://kept.test/\"\n0\n"; };
        windowId = L"wself"; HANDLE self = WS::Claim(dataDir, windowId); session(windowId);
        HANDLE other = WS::Claim(dataDir, L"wother"); session(L"wother");
        const auto spec = MD::CloseWindowSpec(12, L"", L"", CloseWindowNote());
        QaExpect(CloseWindowNote() == 3 && spec.body == TR(close_window_reopen_keys) && spec.bodyKeys.size() == 3 && spec.bodyKeys[1] == TR(key_shift) && spec.bodyKeys[2] == L"T",
                 "13: another window stays open: « Vous pourrez rouvrir la fenêtre avec Ctrl Maj T »");
        auto a = QaTab(L"Alpha"), b = QaTab(L"Beta"), c = QaTab(L"Gamma"); b->title = L"Beta « 2 »"; pages = {a, b, c}; current = 1; ApplyPages(); sessionReady = true; closedTabs.clear();
        const std::string text = ClosedWindowText();
        privateWindow = true; QaExpect(ClosedWindowText().empty(), "13: a private window is never set aside"); privateWindow = false;
        QaExpect(!text.empty() && WS::Release(dataDir, windowId, false, self, text) && !std::filesystem::exists(WS::File(dataDir, L"wself")), "13: the closing window leaves the open ones");
        auto list = CW::List(dataDir);
        QaExpect(list.size() == 1 && list[0].state.urls.size() == 3 && list[0].state.active == 1 && list[0].titles.size() == 3 && list[0].titles[1] == L"Beta « 2 »" && list[0].place.right > list[0].place.left,
                 "13: set aside with its 3 tabs, the active one, their titles and its place");
        QaExpect(WS::List(dataDir).size() == 1 && WS::Orphans(dataDir).empty(), "13: never brought back as an orphan at the next start");
        // This process is now the other window.
        windowId = L"wother"; pages = {QaTab(L"Delta")}; current = 0; ApplyPages();
        {   const auto items = EmptyAreaMenuItems(); const CM::Item* row = QaItem(items, EmptyReopen);
            QaExpect(row && row->label == TR(cmd_reopen_window) && row->second == TRP(closed_window_tabs, 3) && row->help == row->second && row->enabled, "13: the menus' row: « Rouvrir la fenêtre fermée  3 onglets »"); }
        closedTabs.push_back({L"https://later.test/", L"Later", 0, CW::NowMs() + 60000});
        {   const auto items = EmptyAreaMenuItems(); const CM::Item* row = QaItem(items, EmptyReopen);
            QaExpect(row && row->label == TR(cmd_reopen_tab) && row->second.empty(), "13: a tab closed after it: the row (and Ctrl+Maj+T) reopen the tab first"); }
        {   PM::Model m = ProfileMenuModel(); QaExpect(m.reopenRow && m.closed.tabs.size() == 3 && m.closed.tabs[1].title == L"Beta « 2 »", "13: the profile menu's row previews the closed window's tabs"); }
        closedTabs.clear();
        std::wstring launched, extra; reopenLaunchForTest = [&](const std::wstring& id, const std::wstring& e) { launched = id; extra = e; return true; };
        tabsSaid = {};
        QaExpect(ReopenClosedWindow(-1, true) && CW::List(dataDir).empty(), "13: Ctrl+Maj+T reopens it (taken out of the closed windows)");
        {   std::string handed; ProfileStore::ReadAll(WS::File(dataDir, launched), handed); std::istringstream in(handed); const auto st = BrowserSession::Read(in);
            QaExpect(st.urls.size() == 3 && st.active == 1 && st.urls[2] == "https://Gamma.test/" && extra.find(L" --reopened 3") != std::wstring::npos && extra.find(L" --window-place at") != std::wstring::npos,
                     "13: handed to a new window: the same 3 tabs, the same active tab, its count and place"); }
        QaExpect(!ReopenClosedWindow(-1, true), "13: nothing left: Ctrl+Maj+T reopens tabs as before");
        {   PM::Model m = ProfileMenuModel(); PM::Menu menu; const auto nodes = menu.TestMenuNodes(m); bool greyed = false;
            for (const auto& n : nodes) if (n.automationId == L"ProfileMenuReopenWindow") greyed = !n.enabled && n.name == TR(cmd_reopen_window);
            QaExpect(m.reopenRow && m.closed.tabs.empty() && greyed, "13: nothing to reopen: the profile menu's row stays, greyed (UIA IsEnabled false)"); }
        {   PM::Model m; m.privateWindow = true; ClosedWindowMenu(m); QaExpect(!m.reopenRow, "13: a private window's menu has no closed window"); }
        // The preview's tab: the window comes back with that tab active.
        BrowserSession::State three; three.urls = {"https://a.test/", "https://b.test/", "https://c.test/"}; three.active = 0;
        { ProfileStore::Lock lock(dataDir, 10000); CW::Put(dataDir, L"wprev", CW::Text(CW::NowMs(), {}, false, {"A", "B", "C"}, three)); }
        QaExpect(ReopenClosedWindow(2, false) && extra.find(L"--window-place") == std::wstring::npos, "13: the profile menu's preview: reopened, no place known: Windows' usual place");
        {   std::string handed; ProfileStore::ReadAll(WS::File(dataDir, launched), handed); std::istringstream in(handed); QaExpect(BrowserSession::Read(in).active == 2, "13: with the chosen tab active"); }
        // At most 5, the newest; « Effacer les données › Historique » for a period; the last window; a crash.
        { ProfileStore::Lock lock(dataDir, 10000); for (int i = 0; i < 7; ++i) CW::Put(dataDir, L"wk" + std::to_wstring(i), CW::Text(1000 + i, {}, false, {"T"}, three)); }
        list = CW::List(dataDir);
        QaExpect(list.size() == 5 && list.front().id == L"wk6" && list.back().id == L"wk2", "13: the newest 5 closed windows only");
        {   std::vector<bool> what(8, false); what[0] = true; ClearLocalTracesSelected(what, 1005); }
        list = CW::List(dataDir); QaExpect(list.size() == 3 && list.front().id == L"wk4", "13: « Effacer les données › Historique » for a period: the windows closed in it go");
        WS::Release(dataDir, L"wother", false, other);
        QaExpect(CW::List(dataDir).empty() && std::filesystem::exists(WS::File(dataDir, L"wother")), "13: the last window closes: its session kept for the next start, the closed windows dropped");
        { ProfileStore::Lock lock(dataDir, 10000); CW::Put(dataDir, L"wcrash", CW::Text(5, {}, false, {"T"}, three)); }
        {   auto adopted = WS::Adopt(dataDir, L"", L"", true); QaExpect(CW::List(dataDir).empty(), "13: the first window after a crash: no closed window from before");
            if (adopted.live) CloseHandle(adopted.live); for (HANDLE r : adopted.reservations) if (r) CloseHandle(r); }
        // The reopened window's own start: its count and place, then forgotten (an update's relaunch is not a reopening).
        {   wchar_t line[] = L"--profile p1 --restore-window w1 --reopened 3 --window-place at-1910,20,-1110,620,1 --side-panel";
            reopenedTabs = 0; reopenedPlace = {}; reopenedMaximized = false; ReopenedWindowArgs(line);
            QaExpect(reopenedTabs == 3 && reopenedPlace.left == -1910 && reopenedPlace.right == -1110 && reopenedPlace.bottom == 620 && reopenedMaximized && !wcsstr(line, L"--reopened") && !wcsstr(line, L"--window-place") && !wcsstr(line, L" 3 ") && wcsstr(line, L"--restore-window w1") && wcsstr(line, L"--side-panel"),
                     "13: the reopened window reads --reopened and --window-place, then blanks them");
            {   const auto parsed = LaunchArgs::Parse({L"--restore-window", L"w1", L"--reopened", L"3", L"--window-place", L"at-1910,20,-1110,620,1"});
                QaExpect(parsed.target.empty() && parsed.switches.find(L"--window-place at-1910") != std::wstring::npos, "13: their values are never read as a link to open"); }
            pages = {a, b, c}; current = 1; tabsSaid = {}; ReopenedWindowAnnounce();
            QaExpect(tabsSaid.activity == L"WindowReopened" && tabsSaid.text == TRP(window_reopened, 3), "13: « Fenêtre rouverte, 3 onglets »");
            tabsSaid = {}; ReopenedWindowAnnounce(); QaExpect(tabsSaid.text.empty(), "13: said once"); }
        reopenLaunchForTest = nullptr; windowId.clear(); dataDir = savedData; closedTabs.clear();
    }

    // 15. A refused split view drop: the reason is said, not covered by « Glisser annulé ».
    {   auto a = QaTab(L"Left"), b = QaTab(L"Right"); pages = {a, b}; current = 0; ApplyPages(); chrome.Build(2, current);
        tabDrag = {}; tabDrag.tab = b; tabDrag.active = true; tabDrag.lifted = true; tabDrag.origin = 1; tabDrag.target.kind = SV::Kind::Refuse; tabDrag.target.needed = 4;
        tabsSaid = {}; CommitSplitDrag();
        QaExpect(tabsSaid.activity == L"SplitView" && tabsSaid.text.find(RefusalTitle(4)) != std::wstring::npos && tabsSaid.text != TR(split_announce_drag_canceled),
                 "15: the refusal's reason is the last thing said");
        QaExpect(!tabDrag.lifted && !b->group && pages[1] == b, "15: the drag is over, nothing split, the tab at its place");
        CancelTabDrag();
    }

    pages.clear(); current = -1; DestroyWindow(window); window = nullptr;
    std::printf("%s: %d checks, %d failures\n", qaFailures ? "FAIL" : "PASS", qaChecks, qaFailures);
    std::fflush(stdout); TerminateProcess(GetCurrentProcess(), qaFailures ? 1 : 0); return qaFailures ? 1 : 0;
}
