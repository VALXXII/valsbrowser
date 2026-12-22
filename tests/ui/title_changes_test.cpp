// A page that keeps changing its title must not disturb the browser (performance audit of 22 Dec 2026, point 7).
// src/main.cpp's own window procedure, timers, painting and history, on a window of a Windows desktop of its own that is
// never displayed. Tabs carry no WebView2 controller (TabTitleChanged is what DocumentTitleChanged calls); every file goes
// to <out>. The parts that need src/history-save.h are compiled only when it exists (HISTORY_SAVE_GROUPED), so the
// others also run on a build without the fix, where they fail.
//  - drawing: only the changed tab's place is repainted, nothing when the text is the same or not shown (compact column,
//    fullscreen); the tooltip text, the screen readers' name and the window title follow at once; the same pixels as a
//    whole repaint, long titles and their fade included;
//  - history: changes close together are one write, not made by the title event itself; the last title is saved, also when
//    Windows ends the session, a profile leaves the screen or its window; a private window writes nothing;
//  - clearing (all, or a period) while a write waits or is under way: nothing cleared comes back;
//  - another window's pages are kept, and a visit saved during a write is counted once.
// Usage: title_changes_test.exe <repo root> <out folder> [animations]
#ifndef BROWSER_MAIN_HOST_TESTS   // tests/main-host/main_host_tests.cpp includes src/main.cpp once for several tests
#include "../../src/main.cpp"
#endif
#include <cstdio>
#include <fstream>
#include <thread>

static int titleFailures = 0, titleChecks = 0;
static void TitleExpect(bool ok, const std::string& what) { ++titleChecks; std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str()); if (!ok) ++titleFailures; }
static int titleWrites = 0; static ProfileStore::Stamp titleSeen;   // how many times the history file was replaced (its id changes)
static void TitleLook() { const auto s = ProfileStore::StampOf(HistoryFile()); if (s != titleSeen) { titleSeen = s; ++titleWrites; } }
static void TitleCountFrom() { titleSeen = ProfileStore::StampOf(HistoryFile()); titleWrites = 0; }
static void TitlePump(int ms) {
    const ULONGLONG end = GetTickCount64() + ms; MSG m;
    do { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } TitleLook(); Sleep(2); } while (GetTickCount64() < end);
}
static std::shared_ptr<Tab> TitleTab(const std::wstring& name) { auto t = std::make_shared<Tab>(); t->title = name; t->home = false; t->uri = L"https://" + name + L".test/"; t->revealed = true; return t; }
static std::string TitleRead(const std::wstring& file) { std::string s; ProfileStore::ReadAll(file, s); return s; }
static bool TitleOnDisk(const char* text) { return TitleRead(HistoryFile()).find(text) != std::string::npos; }
static size_t TitleLines() { return ProfileStore::RecordLines(TitleRead(HistoryFile())); }
[[maybe_unused]] static AddressBar::History TitleParse() { std::istringstream in(TitleRead(HistoryFile())); return AddressBar::History::Read(in); }
[[maybe_unused]] static int TitleVisits(const std::wstring& url) { const auto h = TitleParse(); for (const auto& v : h.Items()) if (v.url == url) return v.visits; return 0; }
static void TitleSettle() { TitlePump(700); InvalidateRect(window, nullptr, FALSE); UpdateWindow(window); ValidateRect(window, nullptr); }
static RECT TitleDirty() { RECT r{}; if (!GetUpdateRect(window, &r, FALSE)) SetRectEmpty(&r); return r; }
static const NativeChrome::Region* TitleRegion(int tab) { for (auto& r : chrome.regions) if (r.id == NativeChrome::TabBase + tab) return &r; return nullptr; }
// Every pixel of the client as the window drew it.
static std::vector<UINT32> TitlePixels() {
    RECT c; GetClientRect(window, &c); BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), c.right, -c.bottom, 1, 32, BI_RGB, 0, 0, 0, 0, 0}; void* bits = nullptr;
    HDC dc = GetDC(window), mem = CreateCompatibleDC(dc); HBITMAP dib = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0); std::vector<UINT32> out;
    if (dib && bits) { auto old = SelectObject(mem, dib); PrintWindow(window, mem, PW_CLIENTONLY | 0x2); GdiFlush(); out.assign(static_cast<UINT32*>(bits), static_cast<UINT32*>(bits) + static_cast<size_t>(c.right) * c.bottom); for (auto& v : out) v &= 0xFFFFFF; SelectObject(mem, old); DeleteObject(dib); }
    DeleteDC(mem); ReleaseDC(window, dc); return out;
}
static bool TitleBlank(const std::vector<UINT32>& p) { return p.empty() || std::all_of(p.begin(), p.end(), [&](UINT32 v) { return v == p[0]; }); }
// The changed tab's place only: inside its region (2 px around for the rounding), and it covers the title.
static bool TitleOnlyTab(int tab) {
    const auto* r = TitleRegion(tab); if (!r) return false;
    RECT place = ChromePx(r->rect), dirty = TitleDirty(); InflateRect(&place, S(1) + 1, S(1) + 1);
    return !IsRectEmpty(&dirty) && dirty.left >= place.left && dirty.top >= place.top && dirty.right <= place.right && dirty.bottom <= place.bottom && dirty.right - dirty.left >= S(40);
}
static void TitleDraws(const std::string& where, bool shown) {
    const std::wstring longTitle = L"Un titre bien trop long pour sa place, avec 😀 et des accents éèà, qui doit se fondre à la fin sans points de suspension";
    TitleSettle(); TabTitleChanged(pages[2], L"(1) Messages");
    if (shown) TitleExpect(TitleOnlyTab(2), where + ": another tab's title: only its place is repainted");
    else { const RECT r = TitleDirty(); TitleExpect(IsRectEmpty(&r), where + ": no title is shown: nothing is repainted"); }
    { const auto* r = TitleRegion(2); TitleExpect(r && r->tip && std::wstring(r->tip) == L"(1) Messages", where + ": its tooltip text follows at once, before any paint"); }
    { const auto nodes = AccessibleNodes(); TitleExpect(std::any_of(nodes.begin(), nodes.end(), [](const Accessibility::Node& n) { return n.name.find(L"(1) Messages") != std::wstring::npos; }), where + ": screen readers read the new title at once"); }
    UpdateWindow(window); ValidateRect(window, nullptr); TabTitleChanged(pages[2], L"(1) Messages");
    { const RECT r = TitleDirty(); TitleExpect(IsRectEmpty(&r), where + ": the same title again: nothing is repainted"); }
    TitleSettle(); TabTitleChanged(pages[1], L"Onglet affiché 2"); wchar_t text[256]{}; GetWindowTextW(window, text, 256);
    TitleExpect(std::wstring(text).find(L"Onglet affiché 2") != std::wstring::npos, where + ": the tab on screen: the window title (taskbar) follows at once");
    if (shown) TitleExpect(TitleOnlyTab(1), where + ": the tab on screen: only its place is repainted");
    for (const auto& title : {longTitle, std::wstring(L"Court"), std::wstring()}) {
        TitleSettle(); TabTitleChanged(pages[2], title); TabTitleChanged(pages[1], title + L"."); UpdateWindow(window); const auto part = TitlePixels();
        InvalidateRect(window, nullptr, FALSE); UpdateWindow(window); const auto whole = TitlePixels(); size_t differ = 0;
        for (size_t i = 0; i < part.size() && i < whole.size(); ++i) differ += part[i] != whole[i];
        TitleExpect(!TitleBlank(whole) && part.size() == whole.size() && differ == 0, where + ": a title of " + std::to_string(title.size()) + " characters: the same pixels as a whole repaint (" + (TitleBlank(whole) ? std::string("the capture is BLANK") : std::to_string(differ) + " differ") + ")");
    }
}

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 3) { std::fputs("usage: title_changes_test <repo root> <out folder> [animations]\n", stderr); return 2; }
    base = argv[1]; const std::wstring out = argv[2]; const bool animations = argc > 3; std::filesystem::create_directories(out);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HDESK desk = CreateDesktopW((L"BrowserTitleChanges" + std::to_wstring(GetCurrentProcessId())).c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk || !SetThreadDesktop(desk)) { std::fprintf(stderr, "FAIL: own desktop (%lu)\n", GetLastError()); return 1; }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); instance = GetModuleHandleW(nullptr); I18n::SetForProcess(I18n::Locale::Fr);
    dataDir = out + L"\\data"; std::filesystem::remove_all(dataDir); std::filesystem::create_directories(dataDir); logFile = out + L"\\title-changes.log"; std::filesystem::remove(logFile);
    sessionFile = dataDir + L"\\session"; downloadsFile = dataDir + L"\\downloads";
    for (auto name : NativeChrome::FontFiles) AddFontResourceExW((base + L"\\assets\\fonts\\" + name).c_str(), FR_PRIVATE, nullptr);
    paper = CreateSolidBrush(BG);
    WNDCLASSW wc{}; wc.lpfnWndProc = WndProc; wc.hInstance = instance; wc.lpszClassName = L"TitleChangesTest"; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); RegisterClassW(&wc);
    CreateWindowW(wc.lpszClassName, L"browser", WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_CLIPCHILDREN, 100, 100, 1180, 740, nullptr, nullptr, instance, nullptr);
    if (!window) { std::fputs("FAIL: window\n", stderr); return 1; }
    if (FAILED(chrome.Init(window, base))) { std::fputs("FAIL: chrome\n", stderr); return 1; }
    if (tooltip) { DestroyWindow(tooltip); tooltip = nullptr; }   // as in the browser: its own tooltip replaced the classic one
    motion.SetReducedMotion(!animations); chrome.SetMotion(&motion); UpdateFont();
    pages = {TitleTab(L"alpha"), TitleTab(L"beta"), TitleTab(L"gamma")}; current = 1;
    const std::int64_t now = NativeChrome::DownloadsUI::UnixNowMs(), old = now - 90 * 86400000LL;
    for (int i = 0; i < 900; ++i) history.Record(L"https://site" + std::to_wstring(i % 180) + L".example/page-" + std::to_wstring(i), L"Page " + std::to_wstring(i), old - i);
    for (auto& t : pages) history.Record(t->uri, t->title, now);
    SaveHistory(); const size_t entries = TitleLines(); TitleExpect(entries == 903, "the history file holds " + std::to_string(entries) + " pages");

    // ---- Drawing -----------------------------------------------------------------------------------------------------
    settings.tabsPosition = BrowserSettings::TabsPosition::Top; ApplyLayout(); ShowWindow(window, SW_SHOWNORMAL); Layout(); TitleDraws("tabs at the top", true);
    settings.tabsPosition = BrowserSettings::TabsPosition::Side; ApplyLayout(); Layout(); TitlePump(1200); TitleDraws("side column", true);
    settings.tabsPosition = BrowserSettings::TabsPosition::Compact; ApplyLayout(); Layout(); TitlePump(1500); TitleExpect(chrome.side.mode == NativeChrome::Sidebar::Mode::Compact, "the column folds to its icons"); TitleDraws("folded column", false);
    settings.tabsPosition = BrowserSettings::TabsPosition::Top; ApplyLayout(); Layout(); TitleSettle();

    // ---- History: grouped --------------------------------------------------------------------------------------------
    TitlePump(4500); TitleCountFrom(); bool inEvent = false;
    for (int i = 1; i <= 10; ++i) { TabTitleChanged(pages[2], L"Compteur " + std::to_wstring(i)); inEvent = inEvent || ProfileStore::StampOf(HistoryFile()) != titleSeen; TitlePump(200); }
    TitlePump(4500);
    TitleExpect(!inEvent, "the title event itself writes nothing");
    TitleExpect(titleWrites == 1, "ten changes in two seconds: one write (" + std::to_string(titleWrites) + ")");
    TitleExpect(TitleOnDisk("\tCompteur 10\n") && TitleLines() == entries, "  … the last title, and every page still there");
    TitleCountFrom(); for (int i = 1; i <= 24; ++i) { TabTitleChanged(pages[2], L"Sans fin " + std::to_wstring(i)); TitlePump(500); }
    TitleExpect(titleWrites >= 2 && titleWrites <= 5, "changes that never stop, 12 s: still saved every few seconds (" + std::to_string(titleWrites) + " writes)");
    TitlePump(4500); TitleExpect(TitleOnDisk("\tSans fin 24\n"), "  … and the last one afterwards");
    TabTitleChanged(pages[0], L"Fin de session Windows"); SendMessageW(window, WM_ENDSESSION, TRUE, 0);
    TitleExpect(TitleOnDisk("\tFin de session Windows\n"), "Windows ends the session: saved at once");
    { const std::string before = TitleRead(HistoryFile()); privateWindow = true; TabTitleChanged(pages[0], L"Secret"); TitlePump(4000); SendMessageW(window, WM_ENDSESSION, TRUE, 0); privateWindow = false;
      TitleExpect(TitleRead(HistoryFile()) == before, "a private window writes nothing"); history.SetTitle(pages[0]->uri, L"alpha"); SaveHistory(); }
#ifdef HISTORY_SAVE_GROUPED
    // Holds the background write where it may no longer be given up: the profile's lock taken, nothing written yet.
    std::atomic<bool> hold{false}, held{false};
    historyWriteHeldForTest = [&] { if (!hold.load()) return; held = true; while (hold.load()) Sleep(2); };
    auto startHeld = [&] { hold = true; held = false; HistorySaveTick(); for (int i = 0; i < 1000 && !held.load(); ++i) Sleep(2); return held.load(); };
    auto releaseSoon = [&] { return std::thread([&] { Sleep(150); hold = false; }); };
    // ---- Another window of the profile, a visit during a write ----------------------------------------------------------
    { TabTitleChanged(pages[2], L"Deux fenêtres");
      auto theirs = TitleParse(), theirBase = theirs; theirs.Record(L"https://autre-fenetre.test/", L"Autre", now); theirs.Record(pages[1]->uri, L"", now); const int visits = TitleVisits(pages[1]->uri);
      HistoryCommit(dataDir, HistoryFile(), theirBase, theirs, 5000); TitlePump(4500);
      TitleExpect(TitleOnDisk("autre-fenetre.test") && TitleOnDisk("\tDeux fenêtres\n") && TitleVisits(pages[1]->uri) == visits + 1 && TitleLines() == entries + 1, "another window saved meanwhile: its page and visit, and this title, are all kept"); }
    { TabTitleChanged(pages[2], L"Pendant"); const int visits = TitleVisits(pages[2]->uri); const bool under = startHeld(); auto release = releaseSoon();
      history.Record(pages[2]->uri, L"Pendant la visite", NativeChrome::DownloadsUI::UnixNowMs()); SaveHistory(); release.join(); TitlePump(300);
      TitleExpect(under && TitleVisits(pages[2]->uri) == visits + 1 && TitleOnDisk("\tPendant la visite\n"), "a visit saved while the write is under way: counted once, its title is the last");
      SaveHistory(); TitleExpect(TitleVisits(pages[2]->uri) == visits + 1, "  … and still once after the next save"); }
    { TabTitleChanged(pages[2], L"Avant"); const bool under = startHeld(); TabTitleChanged(pages[2], L"Après"); hold = false; TitlePump(4500);
      TitleExpect(under && TitleOnDisk("\tAprès\n") && history == historyBase, "a title changed while the write is under way is saved by the next one"); }
    { // The lock held by another window: the browser does not wait, the title is saved once it is free.
      TabTitleChanged(pages[2], L"Occupé"); std::atomic<bool> taken{false}, leave{false}; std::thread other([&] { ProfileStore::Lock l(dataDir); taken = l.Held(); while (!leave.load()) Sleep(2); });
      while (!taken.load()) Sleep(1); const auto a = std::chrono::steady_clock::now(); HistorySaveTick(); const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
      TitlePump(300); const bool waited = !TitleOnDisk("\tOccupé\n"); leave = true; other.join(); TitlePump(600);
      TitleExpect(waited && ms < 200 && TitleOnDisk("\tOccupé\n"), "the profile busy in another window: the interface does not wait (" + std::to_string((int)ms) + " ms), the title is saved after"); }
    // ---- Clearing -------------------------------------------------------------------------------------------------------
    auto visit = [&] { for (auto& t : pages) history.Record(t->uri, L"Visite", NativeChrome::DownloadsUI::UnixNowMs()); SaveHistory(); };
    { visit(); TabTitleChanged(pages[2], L"À effacer"); ClearLocalTracesSelected({true, false, false, false, false}, NativeChrome::DownloadsUI::UnixNowMs() - 3600000); TabTitleChanged(pages[2], L"Encore"); TitlePump(4500);
      TitleExpect(!TitleOnDisk("gamma.test") && TitleOnDisk("site1.example"), "the last hour cleared while a write waits: nothing comes back, older pages stay"); }
    { visit(); TabTitleChanged(pages[2], L"À effacer"); const bool under = startHeld(); auto release = releaseSoon();
      ClearLocalTracesSelected({true, false, false, false, false}, NativeChrome::DownloadsUI::UnixNowMs() - 3600000); release.join(); TitlePump(4500);
      TitleExpect(under && !TitleOnDisk("gamma.test") && TitleOnDisk("site1.example"), "  … and while a write is under way"); }
    { visit(); TabTitleChanged(pages[2], L"À effacer"); ClearLocalTraces(); TabTitleChanged(pages[2], L"Encore"); TitlePump(4500);
      TitleExpect(TitleLines() == 0 && history.Items().empty(), "everything cleared while a write waits: nothing comes back"); }
    { visit(); TabTitleChanged(pages[2], L"À effacer"); const bool under = startHeld(); auto release = releaseSoon(); ClearLocalTraces(); release.join(); TitlePump(4500); SaveHistory();
      TitleExpect(under && TitleLines() == 0 && history.Items().empty(), "  … and while a write is under way"); }
    { // Given up before it began: the lock is elsewhere while the data is cleared.
      visit(); TabTitleChanged(pages[2], L"À effacer"); std::atomic<bool> taken{false}; std::thread other([&] { ProfileStore::Lock l(dataDir); taken = l.Held(); Sleep(400); }); while (!taken.load()) Sleep(1);
      HistorySaveTick(); ClearLocalTraces(); other.join(); TitlePump(4500); TitleExpect(TitleLines() == 0, "  … and while a write waits for the profile"); }
    // ---- Profiles in one window ------------------------------------------------------------------------------------------
    { visit(); ShowWindow(window, SW_HIDE); StartWorkspaces(); auto* first = activeWorkspace; const std::wstring firstFile = HistoryFile(), secondDir = out + L"\\data2"; std::filesystem::remove_all(secondDir); std::filesystem::create_directories(secondDir);
      auto tab = pages[2]; TabTitleChanged(tab, L"Profil quitté");
      { auto w = std::make_unique<Workspace>(); w->id = L"second01"; w->started = true; w->s.dataDir = secondDir; w->s.sessionFile = secondDir + L"\\session"; w->s.downloadsFile = secondDir + L"\\downloads"; workspaces.push_back(std::move(w)); }
      activeWorkspace = workspaces.back().get(); BringToGlobals(activeWorkspace); TitlePump(4500);
      TitleExpect(TitleRead(firstFile).find("\tProfil quitté\n") != std::string::npos && !std::filesystem::exists(secondDir + L"\\history"), "the profile left the screen: its title goes to its own file, the other's is not touched");
      { WorkspaceScope scope(first); TabTitleChanged(tab, L"Caché"); } DisposeWorkspace(*first);
      TitleExpect(TitleRead(firstFile).find("\tCaché\n") != std::string::npos, "a hidden profile leaves the window: its last title is saved first"); }
    historyWriteHeldForTest = nullptr;
#else
    TitleExpect(false, "history writes are not grouped in this build: the parts about clearing, other windows and profiles are not run");
#endif
    std::printf("%s: %d checks, %d failures (animations %s)\n", titleFailures ? "FAIL" : "PASS", titleChecks, titleFailures, animations ? "on" : "off");
    std::fflush(stdout); TerminateProcess(GetCurrentProcess(), titleFailures ? 1 : 0); return titleFailures ? 1 : 0;
}
