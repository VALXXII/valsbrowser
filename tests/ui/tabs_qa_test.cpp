// Quality review 16/12/2026, zone « Onglets » (src/tabs-integration.h and the src/main.cpp lines that call it), through
// the host's own state on a window of its own desktop, never displayed: nothing reaches the user's screen, mouse,
// keyboard or foreground. Tabs carry no WebView2 controller (no runtime, no network); files go to <out> only.
//   2   the keyboard stays in the strip after Entrée on a close button and after Ctrl+Maj+Page préc. / suiv.;
//   7   the column's list scrolls on its own while a dragged row stays at its end (the timing rule);
//   8   Ctrl+Maj+F is said (on / off), and « Mode Focus »'s note follows the tabs' position;
//   9   a session or volumes save that fails shows the error toast with « Réessayer », which saves again;
//   10  « Rouvrir l'onglet fermé » at 128 tabs: the limit toast, the menus' row active (Fenêtres 26);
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
                 "13: neither: « Vous les retrouverez dans l'historique. »");
        settings.restoreTabs = restore; settings.clearOnExit = clear;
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
