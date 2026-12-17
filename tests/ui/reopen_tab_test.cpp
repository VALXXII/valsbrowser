// Quality review 16/12, « Onglets » 3: a tab reopened with Ctrl+Maj+T gets its pages back (Back / Forward) and its split
// view (src/tabs-integration.h « Onglets » 3, src/tab-journal.h). src/main.cpp's own window procedure on a window of a
// Windows desktop of its own that is never displayed. Tabs carry no WebView2 controller: the reopening is what ReopenTab
// does once CreateTab has put the new tab in place (inserted where it was, selected), then ReopenedTabSettle.
//  - a closed tab keeps its list of pages and place, its neighbour, side, shares and orientation;
//  - reopened: the list back (its engine holds the shown page only), Back active; the pair again (same side, same
//    shares), said « {0} rouvert, en vue partagée avec {1} »;
//  - the neighbour closed: alone, said « … seul : {1} est fermé »; reopening the neighbour afterwards forms the pair;
//  - a window too narrow: alone, said « … seul : pas de place pour deux sites »; a group of 3: the tab goes back in it;
//  - history cleared (JournalClearAll, called by ClearLocalTraces and the period clearing): every list empties (open and closed tabs); one page deleted: it leaves them;
//  - a private window keeps no list; no address in the log.
// Usage: reopen_tab_test.exe <repo root> <out folder>
#ifndef BROWSER_MAIN_HOST_TESTS
#include "../../src/main.cpp"
#endif
#include <cstdio>
#include <fstream>

static int reopenFailures = 0, reopenChecks = 0;
static void ReopenExpect(bool ok, const std::string& what) { ++reopenChecks; std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str()); if (!ok) ++reopenFailures; }
static void ReopenPump(int ms) {
    const ULONGLONG end = GetTickCount64() + ms; MSG m;
    do { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(5); } while (GetTickCount64() < end);
}
static std::shared_ptr<Tab> ReopenSite(const std::wstring& name) { auto t = std::make_shared<Tab>(); t->title = name; t->home = false; t->uri = L"https://" + name + L".test/"; t->revealed = true; return t; }
// A tab that went through three pages (the list as SourceChanged builds it).
static void ReopenWalk(const std::shared_ptr<Tab>& t) {
    for (auto page : {L"one", L"two", L"three"}) { t->uri = L"https://" + t->title + L".test/" + page; TabJournal::Commit(t->journal, t->uri, TabJournal::Kind::New, false); }
}
// What ReopenTab does with the newest closed tab, CreateTab standing in: the new tab in its place, selected, then settled.
static std::shared_ptr<Tab> ReopenNewest() {
    const ClosedTab c = closedTabs.back(); closedTabs.pop_back();
    auto t = std::make_shared<Tab>(); t->uri = c.uri; t->title = c.title; t->home = false; t->revealed = true;
    const int at = std::min(c.index, (int)pages.size()); pages.insert(pages.begin() + at, t); Select(at);
    ReopenedTabSettle(c); return t;
}
static int ReopenIndex(const std::shared_ptr<Tab>& t) { return (int)(std::find(pages.begin(), pages.end(), t) - pages.begin()); }
static void ReopenPair(const std::shared_ptr<Tab>& a, const std::shared_ptr<Tab>& b, float wa, float wb) {
    const int g = nextSplitGroup++; splitGroups[g] = SV::Orientation::Row; a->group = b->group = g; a->weight = wa; b->weight = wb;
}

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 3) { std::fputs("usage: reopen_tab_test <repo root> <out folder>\n", stderr); return 2; }
    base = argv[1]; const std::wstring out = argv[2]; std::filesystem::create_directories(out);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const std::wstring deskName = L"BrowserReopenTab" + std::to_wstring(GetCurrentProcessId());
    HDESK desk = CreateDesktopW(deskName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk || !SetThreadDesktop(desk)) { std::fprintf(stderr, "FAIL: own desktop (%lu)\n", GetLastError()); return 1; }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); instance = GetModuleHandleW(nullptr);
    I18n::SetForProcess(I18n::Locale::Fr);
    dataDir = out + L"\\data"; std::filesystem::remove_all(dataDir); std::filesystem::create_directories(dataDir); logFile = out + L"\\reopen-tab.log"; std::filesystem::remove(logFile);
    for (auto name : NativeChrome::FontFiles) AddFontResourceExW((base + L"\\assets\\fonts\\" + name).c_str(), FR_PRIVATE, nullptr);
    paper = CreateSolidBrush(BG);
    WNDCLASSW wc{}; wc.lpfnWndProc = WndProc; wc.hInstance = instance; wc.lpszClassName = L"ReopenTabTest"; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); RegisterClassW(&wc);
    CreateWindowW(wc.lpszClassName, L"browser", WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_CLIPCHILDREN, 100, 100, 1400, 800, nullptr, nullptr, instance, nullptr);
    if (!window) { std::fputs("FAIL: window\n", stderr); return 1; }
    if (FAILED(chrome.Init(window, base))) { std::fputs("FAIL: chrome\n", stderr); return 1; }
    motion.SetReducedMotion(true); chrome.SetMotion(&motion); UpdateFont();
    settings.tabsPosition = BrowserSettings::TabsPosition::Top; ApplyLayout(); ShowWindow(window, SW_SHOWNORMAL); Layout(); ReopenPump(150);

    // ---- A pair: YouTube | Paper; Paper closed then reopened ----------------------------------------------------------
    auto a = ReopenSite(L"alpha"), y = ReopenSite(L"youtube"), p = ReopenSite(L"paper");
    pages = {a, y, p}; current = 2; ReopenPair(y, p, 1.3f, .7f); ReopenWalk(p); Layout(); ReopenPump(50);
    ReopenExpect(VisibleGroup() == p->group && p->journal.pages.size() == 3, "set-up: YouTube | Paper shown, Paper went through 3 pages");
    CloseAt(2); ReopenPump(50);
    {   const auto& c = closedTabs.back();
        ReopenExpect(c.serial == p->serial && c.journal.pages.size() == 3 && c.journal.at == 2, "closed: its 3 pages and its place kept (in memory)");
        ReopenExpect(c.wish.neighbour == y->serial && !c.wish.before && std::fabs(c.wish.weight - .7f) < 1e-4f && std::fabs(c.wish.neighbourWeight - 1.3f) < 1e-4f && c.wish.orientation == (int)SV::Orientation::Row && c.wish.title == L"youtube",
                     "closed: its neighbour, after it, both shares, side by side"); }
    ReopenExpect(!y->group, "closed: the pair is no more (YouTube alone)");
    tabsSaid = {}; auto p2 = ReopenNewest(); ReopenPump(50);
    ReopenExpect(p2->journal.pages.size() == 3 && p2->journal.at == 2 && p2->journal.floor == 2 && p2->journal.ceil == 2 && p2->journal.want == 2 && p2->journal.CanBack() && !p2->journal.EngineBack(),
                 "reopened: its pages back; Back by the list (its new engine holds the shown page only)");
    ReopenExpect(p2->group && p2->group == y->group && ReopenIndex(p2) == ReopenIndex(y) + 1 && std::fabs(p2->weight - .7f) < 1e-4f && std::fabs(y->weight - 1.3f) < 1e-4f,
                 "reopened: back in its split view with YouTube, on the same side, with the same shares");
    ReopenExpect(tabsSaid.text == TRF(split_announce_reopened_pair, L"paper", L"youtube"), "said: « paper rouvert, en vue partagée avec youtube »");
    Update(); ReopenExpect(chrome.Enabled('B') && !chrome.Enabled('F'), "« Précédent » active (50 %), « Suivant » greyed (32 %)");

    // ---- The neighbour closed: alone, then the pair again when it is reopened afterwards -------------------------------
    CloseAt(ReopenIndex(p2)); ReopenPump(30);   // Paper (with YouTube as neighbour)
    ClosedTab paperClosed = closedTabs.back(); closedTabs.pop_back();
    CloseAt(ReopenIndex(y)); ReopenPump(30);    // then YouTube, alone
    ClosedTab youtubeClosed = closedTabs.back(); closedTabs.pop_back();
    closedTabs.push_back(paperClosed);           // Paper first: YouTube is not open
    tabsSaid = {}; auto p3 = ReopenNewest(); ReopenPump(30);
    ReopenExpect(!p3->group && p3->wish.neighbour == youtubeClosed.serial, "the neighbour closed: alone, at its place, waiting for it");
    ReopenExpect(tabsSaid.text == TRF(split_announce_reopened_closed, L"paper", L"youtube"), "said: « paper rouvert, seul : youtube est fermé »");
    closedTabs.push_back(youtubeClosed); tabsSaid = {}; auto y2 = ReopenNewest(); ReopenPump(30);
    ReopenExpect(y2->group && y2->group == p3->group && ReopenIndex(p3) == ReopenIndex(y2) + 1 && !p3->wish.neighbour, "the neighbour reopened afterwards: the pair forms again, Paper still on its side");
    ReopenExpect(tabsSaid.text == TRF(split_announce_reopened_pair, L"youtube", L"paper"), "said: « youtube rouvert, en vue partagée avec paper »");

    // ---- No room: a window too narrow for two sites --------------------------------------------------------------------
    CloseAt(ReopenIndex(p3)); ReopenPump(30);
    {   RECT w{}; GetWindowRect(window, &w); SetWindowPos(window, nullptr, 0, 0, MulDiv(600, GetDpiForWindow(window), 96), w.bottom - w.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE); Layout(); ReopenPump(50);
        tabsSaid = {}; auto p4 = ReopenNewest(); ReopenPump(30);
        ReopenExpect(!p4->group && !y2->group, "too narrow for two sites: alone");
        ReopenExpect(tabsSaid.text == TRF(split_announce_reopened_no_room, L"paper"), "said: « paper rouvert, seul : pas de place pour deux sites »");
        SetWindowPos(window, nullptr, 0, 0, w.right - w.left, w.bottom - w.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE); Layout(); ReopenPump(50);
        CloseAt(ReopenIndex(p4)); closedTabs.pop_back(); }

    // ---- A group of three: the tab goes back in it, between the same neighbours ----------------------------------------
    {   auto m1 = ReopenSite(L"un"), m2 = ReopenSite(L"deux"), m3 = ReopenSite(L"trois");
        pages = {a, m1, m2, m3}; current = 2; const int g = nextSplitGroup++; splitGroups[g] = SV::Orientation::Row; for (auto& t : {m1, m2, m3}) { t->group = g; t->weight = 1; }
        Layout(); ReopenPump(30); CloseAt(2); ReopenPump(30);
        ReopenExpect(Members(g).size() == 2 && closedTabs.back().wish.neighbour == m3->serial && closedTabs.back().wish.before, "a group of three: closed with its next neighbour noted");
        auto m2b = ReopenNewest(); ReopenPump(30);
        ReopenExpect(m2b->group == g && Members(g).size() == 3 && ReopenIndex(m2b) == ReopenIndex(m3) - 1, "reopened: back in the group, before « trois »"); }

    // ---- History cleared, one page deleted ---------------------------------------------------------------------------
    {   auto h = ReopenSite(L"hist"); ReopenWalk(h); auto k = ReopenSite(L"kept"); ReopenWalk(k); pages = {a, h, k}; current = 1; Layout(); ReopenPump(30);
        CloseAt(2); ReopenPump(30); ReopenExpect(!closedTabs.back().journal.Empty(), "set-up: a closed tab with its pages");
        JournalForgetUrl(L"https://hist.test/two", false);
        ReopenExpect(h->journal.pages.size() == 2 && h->journal.pages[0].uri == L"https://hist.test/one", "one page deleted from the history: it leaves the open tab's list");
        JournalForgetUrl(L"https://kept.test/one", false);
        ReopenExpect(closedTabs.back().journal.pages.size() == 2, "… and the closed tab's");
        JournalClearAll();   // what ClearLocalTraces and the period clearing call (no profile file touched here)
        ReopenExpect(h->journal.pages.size() == 1 && !h->journal.CanBack() && closedTabs.back().journal.Empty(), "history cleared: the lists empty (open: the shown page alone; closed: none)");
        Update(); ReopenExpect(!chrome.Enabled('B'), "« Précédent » greyed after the history is cleared"); }

    // ---- A private window keeps no list ------------------------------------------------------------------------------
    {   privateWindow = true; auto q = ReopenSite(L"prive"); pages = {a, q}; current = 1;
        JournalSourceChanged(q, nullptr); q->uri = L"https://prive.test/2"; JournalSourceChanged(q, nullptr);
        ReopenExpect(q->journal.Empty() && !JournalStep(q, -1), "a private window: no list kept");
        q->journal.pages = {{L"https://prive.test/1", L""}, {L"https://prive.test/2", L""}}; q->journal.at = 1;   // even if one were there
        CloseAt(1); ReopenExpect(closedTabs.back().journal.Empty(), "… nor with its closed tab"); closedTabs.clear(); privateWindow = false; }

    // ---- No address in the log ---------------------------------------------------------------------------------------
    {   std::ifstream in(std::filesystem::path(logFile), std::ios::binary); const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        ReopenExpect(text.find(".test/") == std::string::npos, "the log names no address"); }

    std::printf("%s %d checks, %d failures\n", reopenFailures ? "FAIL" : "PASS", reopenChecks, reopenFailures);
    DestroyWindow(window);
    return reopenFailures ? 1 : 0;
}
