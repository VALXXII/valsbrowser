// A movement resizes only the pages on screen (src/main.cpp, ApplyPages / LatePagesTick; audit of 22/12: a fold of the
// side column held the window 0.6 s with 40 tabs, 0.2 with two, because every hidden page was resized at every step).
// Real window procedure and layout, 40 stand-in WebView2 controllers that record every resize and every show, in order:
//  - during a fold, a window resize and a layout glide no hidden page is resized; once it is over each one gets its final
//    size, once, the last used first, in short turns (a slow engine never holds the window);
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
struct FakePage final : ICoreWebView2Controller {
    LONG refs = 1; RECT bounds{}; BOOL visible = FALSE;
    int hiddenResizes = 0, shownResizes = 0, shows = 0; std::vector<RECT> shownAt;   // its bounds each time it was shown
    void Forget() { hiddenResizes = shownResizes = shows = 0; shownAt.clear(); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override { if (!out) return E_POINTER; if (id == IID_IUnknown) { *out = static_cast<IUnknown*>(this); AddRef(); return S_OK; } *out = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override { const LONG n = InterlockedDecrement(&refs); if (!n) delete this; return (ULONG)n; }
    HRESULT STDMETHODCALLTYPE get_IsVisible(BOOL* v) override { if (v) *v = visible; return S_OK; }
    HRESULT STDMETHODCALLTYPE put_IsVisible(BOOL v) override { if (v && !visible) { ++shows; shownAt.push_back(bounds); } visible = v; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_Bounds(RECT* r) override { if (r) *r = bounds; return S_OK; }
    HRESULT STDMETHODCALLTYPE put_Bounds(RECT r) override {
        bounds = r; if (visible) ++shownResizes; else { ++hiddenResizes; resizedInOrder.push_back(this); ++turnResizes; }
        if (engineCostMs) Sleep(engineCostMs); return S_OK; }
    HRESULT STDMETHODCALLTYPE get_ZoomFactor(double* z) override { if (z) *z = 1; return S_OK; }
    HRESULT STDMETHODCALLTYPE put_ZoomFactor(double) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE add_ZoomFactorChanged(ICoreWebView2ZoomFactorChangedEventHandler*, EventRegistrationToken*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE remove_ZoomFactorChanged(EventRegistrationToken) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetBoundsAndZoomFactor(RECT r, double) override { return put_Bounds(r); }
    HRESULT STDMETHODCALLTYPE MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE add_MoveFocusRequested(ICoreWebView2MoveFocusRequestedEventHandler*, EventRegistrationToken*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE remove_MoveFocusRequested(EventRegistrationToken) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE add_GotFocus(ICoreWebView2FocusChangedEventHandler*, EventRegistrationToken*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE remove_GotFocus(EventRegistrationToken) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE add_LostFocus(ICoreWebView2FocusChangedEventHandler*, EventRegistrationToken*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE remove_LostFocus(EventRegistrationToken) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE add_AcceleratorKeyPressed(ICoreWebView2AcceleratorKeyPressedEventHandler*, EventRegistrationToken*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE remove_AcceleratorKeyPressed(EventRegistrationToken) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE get_ParentWindow(HWND* h) override { if (h) *h = window; return S_OK; }
    HRESULT STDMETHODCALLTYPE put_ParentWindow(HWND) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE NotifyParentWindowPositionChanged() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE Close() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE get_CoreWebView2(ICoreWebView2** v) override { if (v) *v = nullptr; return E_NOTIMPL; }
};
static FakePage& PageOf(const std::shared_ptr<Tab>& t) { return *static_cast<FakePage*>(t->controller.p); }

// The box each page would have on screen now: its split panel's, else the page area.
static RECT BoxOf(const std::shared_ptr<Tab>& t) {
    auto v = CurrentSplit(); if (v.group && t->group == v.group) for (auto& s : v.a.slots) if (!s.rail && v.members[s.member] == t) return PixelRect(s.box);
    return PixelRect(ContentBox());
}
static void Dispatch(MSG& m) { turnResizes = 0; TranslateMessage(&m); DispatchMessageW(&m); worstTurn = std::max(worstTurn, turnResizes); }
static void Pump(int ms) {
    const ULONGLONG end = GetTickCount64() + ms; MSG m;
    do { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) Dispatch(m); Sleep(1); } while (GetTickCount64() < end);
}
static void Settle() { Pump(900); }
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
    const auto shown = act();
    bool right = !shown.empty(); std::string detail;
    for (auto& t : shown) { auto& p = PageOf(t); const RECT want = BoxOf(t);
        const bool ok = p.visible && p.shownAt.size() == 1 && EqualRect(&p.shownAt[0], &want) && EqualRect(&p.bounds, &want); right = right && ok;
        detail += " " + Utf8(t->title) + (p.shownAt.empty() ? " never shown" : " shown at " + Text(p.shownAt[0])) + ", box " + Text(want) + ";"; }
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
    for (int i = 0; i < 40; ++i) pages.push_back(MakeTab(i));
    current = 0; pages[0]->usedAt = ++useClock;
    settings.tabsPosition = TabsPosition::Side; ApplyLayout(); ShowWindow(window, SW_SHOWNORMAL); Layout(); Settle();
    Expect(chrome.sidebar && PageOf(pages[0]).visible, "setup: 40 tabs in the side panel, the first one on screen at " + Text(PageOf(pages[0]).bounds)); ExpectAllRight("setup");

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
        Expect(during == 0 && followed > 4, std::string(c.name) + ": the page on screen followed (" + std::to_string(followed) + " sizes), hidden pages resized meanwhile: " + std::to_string(during));
        Settle(); int most = 0; for (auto& t : pages) most = std::max(most, PageOf(t).hiddenResizes);
        Expect(most == 1, std::string(c.name) + ": then each hidden page is resized once (at most " + std::to_string(most) + ")"); ExpectAllRight(c.name);
    }
    // ---- A slow engine (6 ms a resize): the end of the movement in short turns, the last used first -------------------
    {   Settle(); pages[7]->usedAt = ++useClock; pages[23]->usedAt = ++useClock; Forget(); engineCostMs = 6; Fold(true); while (sidebarFold.Moving(SidebarNowMs())) Pump(1); resizedInOrder.clear(); worstTurn = 0;
        Pump(2200); engineCostMs = 0;
        Expect(worstTurn == 1, "a slow engine: one page per turn at most (" + std::to_string(worstTurn) + ")");
        Expect(resizedInOrder.size() == 39 && resizedInOrder[0] == &PageOf(pages[23]) && resizedInOrder[1] == &PageOf(pages[7]), "a slow engine: the last used pages first, " + std::to_string(resizedInOrder.size()) + " in all"); ExpectAllRight("a slow engine"); }
    // ---- A new movement while the hidden pages get their size: they wait again, and end at the last size --------------
    {   Settle(); engineCostMs = 6; Fold(false); while (sidebarFold.Moving(SidebarNowMs())) Pump(1); Pump(260); const int some = HiddenResizes(); Fold(true); Forget(); Pump(120); const int during = HiddenResizes(); engineCostMs = 0;
        Expect(some > 0 && during == 0, "folded again half-way through (" + std::to_string(some) + " resizes so far): none during the new fold (" + std::to_string(during) + ")"); Settle(); ExpectAllRight("folded again half-way through"); }

    // ---- Shown half-way through a fold ---------------------------------------------------------------------------------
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
    // ---- Shown after something else changed the page area, before any hidden page got its size --------------------------
    auto after = [](const std::string& what, const std::function<void()>& change, int to) {
        Settle(); Forget(); change(); const int waiting = WrongHidden(); Select(to); auto& p = PageOf(pages[to]); const RECT want = BoxOf(pages[to]);
        Expect(waiting > 0 && p.visible && p.shownAt.size() == 1 && EqualRect(&p.shownAt[0], &want), what + ", then a tab at once (" + std::to_string(waiting) + " hidden pages waiting): shown at " + (p.shownAt.empty() ? std::string("nothing") : Text(p.shownAt[0])) + ", its box " + Text(want));
        Settle(); ExpectAllRight(what); };
    after("Mode Focus", [] { settings.focusMode = true; Layout(); }, 5);
    after("Mode Focus left", [] { settings.focusMode = false; Layout(); }, 6);
    after("minimised, then restored larger", [] { ShowWindow(window, SW_MINIMIZE); ShowWindow(window, SW_MAXIMIZE); }, 7);
    after("a window half as wide", [] { ShowWindow(window, SW_RESTORE); RECT r{}; GetWindowRect(window, &r); SetWindowPos(window, nullptr, 0, 0, (r.right - r.left) * 3 / 4, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER); }, 8);
    after("another screen scale", [] { RECT r{}; GetWindowRect(window, &r); r.right += 160; r.bottom -= 40; SendMessageW(window, WM_DPICHANGED, MAKEWPARAM(GetDpiForWindow(window), GetDpiForWindow(window)), (LPARAM)&r); }, 10);
    // ---- A page just created half-way, a hidden page printed half-way -------------------------------------------------
    {   Settle(); Fold(sidebarFold.target == SBar::Mode::Complete); Pump(60); auto t = MakeTab(99); pages.push_back(t); Layout(); const RECT box = PixelRect(ContentBox());
        Expect(!PageOf(t).visible && EqualRect(&PageOf(t).bounds, &box), "a background tab created during a fold: placed at once at " + Text(PageOf(t).bounds)); Settle(); ExpectAllRight("a tab created during a fold"); }
    {   Settle(); Fold(sidebarFold.target == SBar::Mode::Complete); Pump(60); Layout(); const RECT box = PixelRect(ContentBox()), was = PageOf(pages[2]).bounds; RECT at{};
        PrintOp op; op.serial = pages[2]->serial; op.start = [&at](unsigned token) { at = PageOf(pages[2]).bounds; PrintOpDone(token); }; PrintQueue(std::move(op));
        Expect(!EqualRect(&was, &box) && EqualRect(&at, &box), "a hidden page printed during a fold: at its size before the print starts (" + Text(was) + " -> " + Text(at) + ")"); Settle(); ExpectAllRight("a hidden page printed"); }
    // ---- At rest ------------------------------------------------------------------------------------------------------
    {   Settle(); Forget(); Pump(1500); Expect(HiddenResizes() == 0 && PageOf(Active()).shownResizes == 0, "at rest: 1.5 s without a single resize"); }

    std::printf("%s: %d checks, %d failures\n", failures ? "FAIL" : "PASS", checks, failures);
    std::fflush(stdout); TerminateProcess(GetCurrentProcess(), failures ? 1 : 0); return failures ? 1 : 0;
}
