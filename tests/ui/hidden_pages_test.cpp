// A movement resizes only the pages on screen (src/main.cpp, ApplyPages / LatePagesTick; audit of 22/12: a fold of the
// side column held the window 0.6 s with 40 tabs, 0.2 with two, because every hidden page was resized at every step).
// Real window procedure and layout, 40 stand-in WebView2 controllers that record every resize and every show, in order:
//  - during a fold, a window resize and a layout glide no hidden page is resized; once it is over each one gets its final
//    size, once, the last used first, in short turns (a slow engine never holds the window), and not while another tab
//    just chosen is being drawn;
//  - a page is never shown at a wrong size, whatever shows it: a click, the keyboard, a close, a split view, another
//    group, a profile change, full screen, a minimised window, a scale change, Mode Focus, all of it half-way too;
//  - a page just created is placed at once; a hidden page is at its size before it is printed;
//  - at rest nothing is resized any more.
// The window lives on a Windows desktop of its own, never displayed. No WebView2: the engine's own cost and its first
// image at the new size are measured and captured on the real browser, not here.
// Usage: hidden_pages_test.exe <repo root> <out folder>
#ifndef BROWSER_MAIN_HOST_TESTS   // tests/main-host/main_host_tests.cpp includes src/main.cpp once for several tests
#include "../../src/main.cpp"
#endif
#include <algorithm>
#include <cstdio>
#include <functional>

static int failures = 0, checks = 0;
static void Expect(bool ok, const std::string& what) { ++checks; std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str()); if (!ok) ++failures; }
static std::string Text(const RECT& r) { char b[80]; std::snprintf(b, sizeof b, "(%ld,%ld %ldx%ld)", r.left, r.top, r.right - r.left, r.bottom - r.top); return b; }

static int engineCostMs = 0;   // what one resize costs this thread (a slow engine)
struct FakePage;
static std::vector<FakePage*> resizedInOrder; static int turnResizes = 0, worstTurn = 0;
#include "fake_page.h"
static void Resized(FakePage& p) { if (!p.visible) { resizedInOrder.push_back(&p); ++turnResizes; } if (engineCostMs) Sleep(engineCostMs); }
static FakePage& PageOf(const std::shared_ptr<Tab>& t) { return *static_cast<FakePage*>(t->controller.p); }

// The box each page would have on screen now: its split panel's, else the page area.
static RECT BoxOf(const std::shared_ptr<Tab>& t) {
    auto v = CurrentSplit(); if (v.group && t->group == v.group) for (auto& s : v.a.slots) if (!s.rail && v.members[s.member] == t) return PixelRect(s.box);
    return PixelRect(ContentBox());
}
// The column goes on moving while the test compares: as a page is shown, its box is read at once, and what the fold can have
// covered since the action began (2 px a millisecond, its spring goes 1.4 at most) is no error. A page still at its old size
// is much further off. A busy machine changes the allowance, never the verdict.
static double actedAt = 0; static std::vector<std::pair<FakePage*, std::pair<RECT, double>>> boxAtShow;
static void Shown(FakePage& p) { for (auto& t : pages) if (t->controller.p == &p) boxAtShow.push_back({&p, {BoxOf(t), SidebarNowMs() - actedAt}}); }
static bool Near(const RECT& a, const RECT& b, double px) { return std::labs(a.left - b.left) <= px && std::labs(a.top - b.top) <= px && std::labs(a.right - b.right) <= px && std::labs(a.bottom - b.bottom) <= px; }
static double Allowed(double ms) { return std::min(1 + 2 * ms * GetDpiForWindow(window) / 96., 40.); }
static std::string Rail(const std::shared_ptr<Tab>& t) {   // a split without room for its pages leaves this one out, by design
    auto v = CurrentSplit(); if (v.group && t->group == v.group) for (auto& s : v.a.slots) if (s.rail && v.members[s.member] == t) return " (a rail: no room for its page in " + Text(PixelRect(ContentBox())) + ")";
    return "";
}
static bool ShownRight(const std::shared_ptr<Tab>& t, std::string& detail) {
    auto& p = PageOf(t); detail += " " + Utf8(t->title) + (p.shownAt.empty() ? " never shown" + Rail(t) + ";" : ""); if (!p.visible || p.shownAt.size() != 1) return false;
    for (auto& b : boxAtShow) if (b.first == &p) { const double allowed = Allowed(b.second.second); detail += " shown at " + Text(p.shownAt[0]) + ", box " + Text(b.second.first) + ", " + std::to_string((int)allowed) + " px allowed;"; return Near(p.shownAt[0], b.second.first, allowed); }
    return false;
}
// A page placed by what began at `actedAt`, against its box now.
static bool PlacedRight(const RECT& at, const RECT& box) { return Near(at, box, Allowed(SidebarNowMs() - actedAt)); }
static void Dispatch(MSG& m) { turnResizes = 0; TranslateMessage(&m); DispatchMessageW(&m); worstTurn = std::max(worstTurn, turnResizes); }
static void Pump(int ms) {
    const ULONGLONG end = GetTickCount64() + ms; MSG m;
    do { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) Dispatch(m); Sleep(1); } while (GetTickCount64() < end);
}
static void Settle() {   // the movement, the wait and every hidden page's turn, however busy the machine is
    Pump(900); const ULONGLONG end = GetTickCount64() + 8000; auto late = [] { for (auto& t : pages) if (t->controller.p) { const RECT want = BoxOf(t); if (!EqualRect(&PageOf(t).bounds, &want)) return true; } return false; };
    while (late() && GetTickCount64() < end) Pump(20);
}
static void Forget() { for (auto& t : pages) PageOf(t).Forget(); resizedInOrder.clear(); worstTurn = 0; }
static std::shared_ptr<Tab> MakeTab(int i) {
    auto t = std::make_shared<Tab>(); t->title = L"Page " + std::to_wstring(i); t->home = false; t->uri = L"https://page" + std::to_wstring(i) + L".test/"; t->revealed = true;
    t->controller.p = new FakePage(); t->usedAt = ++useClock; return t;
}
static int HiddenResizes() { int n = 0; for (auto& t : pages) n += PageOf(t).hiddenResizes; return n; }
static int WrongHidden() { int n = 0; const RECT full = PixelRect(ContentBox()); for (auto& t : pages) if (!PageOf(t).visible && !EqualRect(&PageOf(t).bounds, &full)) ++n; return n; }
static bool AllRight(std::string& why) {
    for (auto& t : pages) { const RECT want = BoxOf(t); if (!EqualRect(&PageOf(t).bounds, &want) || !EqualRect(&t->placed, &want)) { why = Utf8(t->title) + " at " + Text(PageOf(t).bounds) + ", its box is " + Text(want); return false; } }
    return true;
}
static void ExpectAllRight(const std::string& what) { std::string why; const bool ok = AllRight(why); Expect(ok, what + ": every page, hidden or not, at its final size" + (ok ? "" : " (" + why + ")")); }
using BrowserSettings::TabsPosition;
static void Fold(bool compact) { SetTabsPosition(compact ? TabsPosition::Compact : TabsPosition::Side); }

// Something shows a page while the column folds, 60 ms after it began and before any hidden page got its size: the page
// is resized to the box of that instant, then shown, never the other way round; at the end everything is at its size.
static void ShownHalfWay(const std::string& what, bool compact, const std::function<std::vector<std::shared_ptr<Tab>>()>& act) {
    Settle(); Forget(); Fold(compact); Pump(60);
    const bool moving = sidebarFold.Moving(SidebarNowMs()); const int waiting = WrongHidden();
    for (auto& t : pages) PageOf(t).shownAt.clear();
    boxAtShow.clear(); actedAt = SidebarNowMs(); const auto shown = act();
    bool right = !shown.empty(); std::string detail; for (auto& t : shown) right = ShownRight(t, detail) && right;
    Expect(moving && right, what + " during a fold (" + std::to_string(waiting) + " hidden pages waiting): resized first, then shown, at the box of that instant;" + detail);
    Settle(); ExpectAllRight(what);
}

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 3) { std::fputs("usage: hidden_pages_test <repo root> <out folder>\n", stderr); return 2; }
    base = argv[1]; const std::wstring out = argv[2]; std::filesystem::create_directories(out);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const std::wstring deskName = L"BrowserHiddenPages" + std::to_wstring(GetCurrentProcessId());
    HDESK desk = CreateDesktopW(deskName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk || !SetThreadDesktop(desk)) { std::fprintf(stderr, "FAIL: own desktop (%lu)\n", GetLastError()); return 1; }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); instance = GetModuleHandleW(nullptr);
    dataDir = out + L"\\data"; std::filesystem::create_directories(dataDir); logFile = out + L"\\hidden-pages.log"; std::filesystem::remove(logFile);
    for (auto name : NativeChrome::FontFiles) AddFontResourceExW((base + L"\\assets\\fonts\\" + name).c_str(), FR_PRIVATE, nullptr);
    paper = CreateSolidBrush(BG);
    WNDCLASSW wc{}; wc.lpfnWndProc = WndProc; wc.hInstance = instance; wc.lpszClassName = L"HiddenPagesTest"; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); RegisterClassW(&wc);
    const UINT sys = GetDpiForSystem();
    CreateWindowW(wc.lpszClassName, L"browser", WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN,
                  MulDiv(20, sys, 96), MulDiv(20, sys, 96), MulDiv(1180, sys, 96), MulDiv(700, sys, 96), nullptr, nullptr, instance, nullptr);
    if (!window) { std::fputs("FAIL: window\n", stderr); return 1; }
    NativeUI::ConfigureFullClientFrame(window); NativeUI::RoundNatively(window);
    if (FAILED(chrome.Init(window, base))) { std::fputs("FAIL: chrome\n", stderr); return 1; }
    motion.SetReducedMotion(false); chrome.SetMotion(&motion); UpdateFont();
    CreateDownloadPanel(); CreateSettingsPanel(); CreateHistoryPanel(); CreateBookmarkSurfaces();
    FakePage::onResize = Resized; FakePage::onShow = Shown; for (int i = 0; i < 40; ++i) pages.push_back(MakeTab(i));
    current = 0; pages[0]->usedAt = ++useClock;
    settings.tabsPosition = TabsPosition::Side; ApplyLayout(); ShowWindow(window, SW_SHOWNORMAL); Layout(); Settle();
    Expect(chrome.sidebar && PageOf(pages[0]).visible, "setup: 40 tabs in the side panel, the first one on screen at " + Text(PageOf(pages[0]).bounds)); ExpectAllRight("setup");
    RECT whole{}; GetWindowRect(window, &whole);

    // ---- A fold, a window resize, a layout glide: only the page on screen follows; then one resize each ----------------
    struct Case { const char* name; std::function<void()> run; };
    const Case cases[] = {
        {"a fold", [] { Fold(true); while (sidebarFold.Moving(SidebarNowMs())) Pump(1); Pump(20); }},
        {"an unfold", [] { Fold(false); while (sidebarFold.Moving(SidebarNowMs())) Pump(1); Pump(20); }},
        {"a window resize (20 steps)", [] { RECT r{}; GetWindowRect(window, &r); for (int i = 1; i <= 20; ++i) { SetWindowPos(window, nullptr, 0, 0, r.right - r.left - 6 * i, r.bottom - r.top - 3 * i, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE); Pump(16); } }},
        {"the glide to the top bar", [] { SetTabsPosition(TabsPosition::Top); while (layoutGlide.phase) Pump(1); }},
        {"the glide back to the side", [] { SetTabsPosition(TabsPosition::Side); while (layoutGlide.phase) Pump(1); }},
    };
    for (auto& c : cases) {
        Settle(); Forget(); c.run(); const int during = HiddenResizes(), followed = PageOf(pages[0]).shownResizes;
        Expect(during == 0 && followed >= 3, std::string(c.name) + ": the page on screen followed (" + std::to_string(followed) + " sizes), hidden pages resized meanwhile: " + std::to_string(during));
        Settle(); int most = 0; for (auto& t : pages) most = std::max(most, PageOf(t).hiddenResizes);
        Expect(most == 1, std::string(c.name) + ": then each hidden page is resized once (at most " + std::to_string(most) + ")"); ExpectAllRight(c.name);
    }
    // ---- A slow engine (6 ms a resize): the end of the movement in short turns, the last used first -------------------
    {   Settle(); pages[7]->usedAt = ++useClock; pages[23]->usedAt = ++useClock; Forget(); engineCostMs = 6; Fold(true); while (sidebarFold.Moving(SidebarNowMs())) Pump(1); resizedInOrder.clear(); worstTurn = 0;
        Settle(); engineCostMs = 0;
        Expect(worstTurn == 1, "a slow engine: one page per turn at most (" + std::to_string(worstTurn) + ")");
        Expect(resizedInOrder.size() == 39 && resizedInOrder[0] == &PageOf(pages[23]) && resizedInOrder[1] == &PageOf(pages[7]), "a slow engine: the last used pages first, " + std::to_string(resizedInOrder.size()) + " in all"); ExpectAllRight("a slow engine"); }
    // ---- That end of the movement: how long it holds the window, and what comes first in the middle of it ---------------
    {   auto half = [] { Settle(); engineCostMs = 6; Fold(sidebarFold.target == SBar::Mode::Complete); while (sidebarFold.Moving(SidebarNowMs())) Pump(1); Forget(); const ULONGLONG until = GetTickCount64() + 3000; while (HiddenResizes() < 5 && GetTickCount64() < until) Pump(1); };
        half(); MSG m; double longest = 0; worstTurn = 0; const ULONGLONG end = GetTickCount64() + 1200;
        while (GetTickCount64() < end) { if (!PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { Sleep(1); continue; } const double t = SidebarNowMs(); Dispatch(m); if (m.message == WM_TIMER && m.wParam == 0x4C50 /* LatePagesTimerId */) longest = std::max(longest, SidebarNowMs() - t); }
        Expect(longest > 0 && worstTurn == 1, "the hidden pages' sizes, 6 ms each: one page a turn (" + std::to_string(worstTurn) + "), the longest turn held the window " + std::to_string((int)longest) + " ms on this machine"); Settle(); ExpectAllRight("that end");
        half(); const RECT want = PixelRect(ContentBox()); int waiting = 0, target = -1; for (int i = 0; i < (int)pages.size(); ++i) if (!EqualRect(&PageOf(pages[i]).bounds, &want)) { ++waiting; target = i; }
        const double chosenAt = SidebarNowMs(); if (target >= 0) Select(target); Expect(target >= 0 && PageOf(pages[target]).shownAt.size() == 1 && EqualRect(&PageOf(pages[target]).shownAt[0], &want), "another tab in the middle of it (" + std::to_string(waiting) + " still waiting): shown at its size");
        const int before = HiddenResizes(); const ULONGLONG limit = GetTickCount64() + 5000; while (HiddenResizes() == before && GetTickCount64() < limit) Pump(1); const double first = SidebarNowMs() - chosenAt;   // a busy machine only makes it later
        Expect(waiting > 1 && HiddenResizes() > before && first >= 500, "another tab in the middle of it: the other pages leave it 500 ms to be drawn (the next one resized " + std::to_string((int)first) + " ms after the choice)");
        engineCostMs = 0; Settle(); ExpectAllRight("another tab in the middle of it"); Select(0); Settle(); }
    // ---- A new movement while the hidden pages get their size: they wait again, and end at the last size --------------
    {   Settle(); Forget(); engineCostMs = 6; Fold(sidebarFold.target == SBar::Mode::Complete); while (sidebarFold.Moving(SidebarNowMs())) Pump(1); const ULONGLONG until = GetTickCount64() + 3000; while (HiddenResizes() < 5 && GetTickCount64() < until) Pump(1); const int some = HiddenResizes(); Fold(sidebarFold.target == SBar::Mode::Complete); Forget(); Pump(120); const int during = HiddenResizes(); engineCostMs = 0;
        Expect(some >= 5 && during == 0, "folded again half-way through (" + std::to_string(some) + " resizes so far): none during the new fold (" + std::to_string(during) + ")"); Settle(); ExpectAllRight("folded again half-way through"); }

    // ---- Shown half-way through a fold ---------------------------------------------------------------------------------
    // The window first gets back the size it had before the resize case: on a screen of 1024 px that case left 714 px for the
    // pages of a split in the middle of a fold, which needs 724 (split-view.h), and one of them was a rail.
    Settle(); SetWindowPos(window, nullptr, 0, 0, whole.right - whole.left, whole.bottom - whole.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    using Tabs = std::vector<std::shared_ptr<Tab>>;
    ShownHalfWay("a click on a tab", false, [] { Select(12); return Tabs{pages[12]}; });
    ShownHalfWay("the keyboard (Ctrl+9, the last tab)", true, [] { Command(SelectTabBase + 8); return Tabs{pages.back()}; });
    ShownHalfWay("closing the active tab", false, [] { CloseAt(current); return Tabs{Active()}; });
    ShownHalfWay("a split view", true, [] { auto a = Active(), b = pages[3]; splitGroups[1] = SV::Orientation::Row; a->group = b->group = 1; b->usedAt = ++useClock; ApplyPages(); return Tabs{b}; });
    ShownHalfWay("another group", false, [] { auto a = pages[20], b = pages[21]; splitGroups[2] = SV::Orientation::Row; a->group = b->group = 2; Select(20); return Tabs{a, b}; });
    ShownHalfWay("a group left for a tab alone", true, [] { Select(9); return Tabs{pages[9]}; });
    ShownHalfWay("a profile change", false, [] { HidePages(); for (auto& t : pages) t->placedVisible = -1; { KeepContentTransition keep; Select(15); } return Tabs{pages[15]}; });
    ShownHalfWay("full screen, then another tab", true, [] { ToggleBrowserFullscreen(); Select(16); return Tabs{pages[16]}; });
    ShownHalfWay("out of full screen, then another tab", false, [] { ToggleBrowserFullscreen(); Select(17); return Tabs{pages[17]}; });
    // ---- A restored tab at its first click, half-way through a fold: made beside the window until it has drawn --------
    // It counts as on screen: it follows every step beside the window and never waits; the hidden pages still do.
    {   auto beside = [](const std::shared_ptr<Tab>& t) { RECT c{}; GetClientRect(window, &c); return PageOf(t).visible && PageOf(t).bounds.left >= c.right; };
        Settle(); auto t = pages[14]; Forget(); Fold(sidebarFold.target == SBar::Mode::Complete); Pump(60); t->unpainted = true; t->paintAsked = false; const double chosenAt = SidebarNowMs(); double last = chosenAt; Select(14);
        bool follows = beside(t), waits = false; int hidden = 0; const int others = HiddenResizes() - PageOf(t).hiddenResizes; const ULONGLONG end = GetTickCount64() + 5000;
        while (t->unpainted && GetTickCount64() < end) { waits = waits || !IsRectEmpty(&t->due); follows = follows && beside(t) && EqualRect(&PageOf(t).bounds, &t->placed); if (SidebarNowMs() - chosenAt < 500) hidden = HiddenResizes() - PageOf(t).hiddenResizes - others; last = SidebarNowMs(); Pump(1); }
        Expect(follows && !waits && PageOf(t).shownResizes >= 1 && hidden == 0, "a tab at its first click during a fold: beside the window, it follows (" + std::to_string(PageOf(t).shownResizes) + " sizes) and never waits; hidden pages resized before it has drawn: " + std::to_string(hidden));
        actedAt = last; Expect(!t->unpainted && !beside(t) && PageOf(t).visible && PlacedRight(PageOf(t).bounds, BoxOf(t)), "  … drawn: in its place at once, " + Text(PageOf(t).bounds));
        Settle(); ExpectAllRight("a tab at its first click");
        // Left for another tab before it has drawn: a hidden page as the others, then shown at its size.
        t->unpainted = true; t->paintAsked = false; Select(6); Settle(); Select(14); const bool was = beside(t); Select(6); const bool gone = !PageOf(t).visible; Settle();
        Expect(was && gone, "a tab left before it has drawn: hidden at once"); ExpectAllRight("a tab left before it has drawn");
        t->unpainted = false; PageOf(t).shownAt.clear(); const RECT want = BoxOf(t); Select(14); Expect(PageOf(t).shownAt.size() == 1 && EqualRect(&PageOf(t).shownAt[0], &want), "  … chosen again: shown at its size"); Settle(); }
    // ---- Shown after something else changed the page area, before any hidden page got its size --------------------------
    auto after = [](const std::string& what, const std::function<void()>& change, int to) {
        Settle(); Forget(); change(); const int waiting = WrongHidden(); boxAtShow.clear(); actedAt = SidebarNowMs(); Select(to); std::string detail; const bool right = ShownRight(pages[to], detail);
        Expect(waiting > 0 && right, what + ", then a tab at once (" + std::to_string(waiting) + " hidden pages waiting):" + detail);
        Settle(); ExpectAllRight(what); };
    after("Mode Focus", [] { settings.focusMode = true; Layout(); }, 5);
    after("Mode Focus left", [] { settings.focusMode = false; Layout(); }, 6);
    after("minimised, then restored larger", [] { ShowWindow(window, SW_MINIMIZE); ShowWindow(window, SW_MAXIMIZE); }, 7);
    after("a window half as wide", [] { ShowWindow(window, SW_RESTORE); RECT r{}; GetWindowRect(window, &r); SetWindowPos(window, nullptr, 0, 0, (r.right - r.left) * 3 / 4, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER); }, 8);
    after("another screen scale", [] { RECT r{}; GetWindowRect(window, &r); r.right += 160; r.bottom -= 40; SendMessageW(window, WM_DPICHANGED, MAKEWPARAM(GetDpiForWindow(window), GetDpiForWindow(window)), (LPARAM)&r); }, 10);
    // ---- A page just created half-way, a hidden page printed half-way -------------------------------------------------
    {   Settle(); Fold(sidebarFold.target == SBar::Mode::Complete); Pump(60); auto t = MakeTab(99); pages.push_back(t); actedAt = SidebarNowMs(); Layout(); const RECT box = PixelRect(ContentBox());
        Expect(!PageOf(t).visible && PlacedRight(PageOf(t).bounds, box), "a background tab created during a fold: placed at once at " + Text(PageOf(t).bounds) + ", the box " + Text(box)); Settle(); ExpectAllRight("a tab created during a fold"); }
    // A tab that had no page all along (made at its first click, or behind the others): whatever moved before, placed at once.
    for (bool clicked : {false, true}) { auto t = MakeTab(98); auto* page = t->controller.p; t->controller.p = nullptr; pages.push_back(t); Settle(); Fold(sidebarFold.target == SBar::Mode::Complete); Settle(); Fold(sidebarFold.target == SBar::Mode::Complete); Pump(60);
        if (clicked) Select((int)pages.size() - 1); const bool none = IsRectEmpty(&t->placed); t->controller.p = page; boxAtShow.clear(); actedAt = SidebarNowMs(); Layout(); const RECT box = PixelRect(ContentBox()); auto& p = PageOf(t); std::string detail; const bool right = clicked ? ShownRight(t, detail) : !p.visible && PlacedRight(p.bounds, box);
        Expect(none && right, std::string("a page made long after its tab, during a fold (") + (clicked ? "chosen" : "in the background") + "): placed at once at " + Text(p.bounds) + ", the box " + Text(box)); Settle(); ExpectAllRight("a page made long after its tab"); }
    {   Settle(); Fold(sidebarFold.target == SBar::Mode::Complete); Pump(60); actedAt = SidebarNowMs(); Layout(); const RECT was = PageOf(pages[2]).bounds; RECT at{};
        PrintOp op; op.serial = pages[2]->serial; op.start = [&at](unsigned token) { at = PageOf(pages[2]).bounds; PrintOpDone(token); }; PrintQueue(std::move(op)); const RECT box = PixelRect(ContentBox());
        Expect(!PlacedRight(was, box) && PlacedRight(at, box), "a hidden page printed during a fold: at its size before the print starts (" + Text(was) + " -> " + Text(at) + ")"); Settle(); ExpectAllRight("a hidden page printed"); }
    // ---- At rest ------------------------------------------------------------------------------------------------------
    {   Settle(); Forget(); Pump(1500); Expect(HiddenResizes() == 0 && PageOf(Active()).shownResizes == 0, "at rest: 1.5 s without a single resize"); }

    std::printf("%s: %d checks, %d failures\n", failures ? "FAIL" : "PASS", checks, failures);
    std::fflush(stdout); TerminateProcess(GetCurrentProcess(), failures ? 1 : 0); return failures ? 1 : 0;
}
