// « Sometimes, when I open a new tab, it is not created and I have to do it again » (user report, 0.3.12xx, two
// weeks of use). Counts the new tabs ASKED for against the tabs CREATED through every path a person uses, at a
// person's pace, on src/main.cpp's own window procedure:
//   * the « + » button (top bar and side panel), clicked again while it still slides from the previous opening or
//     from a closed tab (a press of 60 to 130 ms, the pointer still);
//   * Ctrl+T from the page, the address bar and the find bar (Ctrl+F);
//   * « + » / Ctrl+T in the first moments after the start, before the engine is ready;
//   * a stress run: many opens at random gaps, then rapid Ctrl+T.
// Every tab the window creates asks a stand-in WebView2 environment for its controller: that count is the truth
// (a tab added to the strip without a controller would show nothing).
// Screen-free: the window lives on a desktop of its own (CreateDesktop) that is never displayed. Shown and clicked
// there (posted to its own window procedure), it never reaches the user's screen, mouse, keyboard or foreground.
// No WebView2, no network, no profile (everything the window writes goes to <out>\data).
//   python -I tests/new-tab/run.py      (or: new_tab_test.exe <repo root> <out folder>)
// Also run by tests/update-integration/run_all.py through the shared host (tests/main-host).
#ifndef BROWSER_MAIN_HOST_TESTS   // tests/main-host/main_host_tests.cpp includes src/main.cpp once for several tests
#include "../../src/main.cpp"
#endif
#include <cstdio>
#include <random>

static int failures = 0, checks = 0;
static void Expect(bool ok, const std::string& what) { ++checks; std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str()); if (!ok) ++failures; }

// ---- stand-ins ------------------------------------------------------------------------------------------------------
// The environment: every CreateCoreWebView2Controller is one tab really started. The controller never arrives (the
// tab stays « starting »), which is all this test needs: the strip, the selection and the count.
struct FakeEnvironment final : ICoreWebView2Environment {
    LONG refs = 1; int creates = 0;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override { if (!out) return E_POINTER; if (id == IID_IUnknown) { *out = static_cast<IUnknown*>(this); AddRef(); return S_OK; } *out = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override { return (ULONG)InterlockedDecrement(&refs); }   // static lifetime
    HRESULT STDMETHODCALLTYPE CreateCoreWebView2Controller(HWND, ICoreWebView2CreateCoreWebView2ControllerCompletedHandler*) override { ++creates; return S_OK; }
    HRESULT STDMETHODCALLTYPE CreateWebResourceResponse(IStream*, int, LPCWSTR, LPCWSTR, ICoreWebView2WebResourceResponse** r) override { if (r) *r = nullptr; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE get_BrowserVersionString(LPWSTR* v) override {
        if (!v) return E_POINTER; static const wchar_t text[] = L"0.0.0.0 (new-tab test)";
        *v = static_cast<LPWSTR>(CoTaskMemAlloc(sizeof text)); if (*v) std::memcpy(*v, text, sizeof text); return *v ? S_OK : E_OUTOFMEMORY; }
    HRESULT STDMETHODCALLTYPE add_NewBrowserVersionAvailable(ICoreWebView2NewBrowserVersionAvailableEventHandler*, EventRegistrationToken*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE remove_NewBrowserVersionAvailable(EventRegistrationToken) override { return E_NOTIMPL; }
};
static FakeEnvironment engine;

// A page that is already there (the tabs the test starts from): bounds and visibility accepted, nothing else.
struct FakeController final : ICoreWebView2Controller {
    LONG refs = 1; RECT bounds{}; BOOL visible = FALSE;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override { if (!out) return E_POINTER; if (id == IID_IUnknown) { *out = static_cast<IUnknown*>(this); AddRef(); return S_OK; } *out = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override { const LONG n = InterlockedDecrement(&refs); if (!n) delete this; return (ULONG)n; }
    HRESULT STDMETHODCALLTYPE get_IsVisible(BOOL* v) override { if (v) *v = visible; return S_OK; }
    HRESULT STDMETHODCALLTYPE put_IsVisible(BOOL v) override { visible = v; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_Bounds(RECT* r) override { if (r) *r = bounds; return S_OK; }
    HRESULT STDMETHODCALLTYPE put_Bounds(RECT r) override { bounds = r; return S_OK; }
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
static std::shared_ptr<Tab> MakeTab(const std::wstring& title) {
    auto t = std::make_shared<Tab>(); t->title = title; t->home = false; t->uri = L"https://" + title + L".test/"; t->revealed = t->everShown = true;
    t->controller.p = new FakeController(); return t;
}

// ---- the window's own message loop, at a person's pace ----------------------------------------------------------------
// Each message as wWinMain's loop handles it: a key down goes through Key() first (the browser's shortcuts), the
// rest is dispatched. Frames (the motion timer) and paints happen while it pumps, as on screen.
// The pointer of this test is posted, not real: Windows' WM_MOUSELEAVE (TrackMouseEvent reads the real cursor, which
// is not on this desktop) would say it left at once. It stays in the window until the test says otherwise.
static void Pump(int ms) {
    const ULONGLONG end = GetTickCount64() + ms; MSG m;
    do {
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            if (m.message == WM_MOUSELEAVE && m.hwnd == window) continue;
            if (m.message == WM_KEYDOWN || m.message == WM_SYSKEYDOWN) { if (const int cmd = Key((UINT)m.wParam)) { keyboardModality = true; Command(cmd); continue; } }
            TranslateMessage(&m); DispatchMessageW(&m);
        }
        Sleep(2);
    } while (GetTickCount64() < end);
}
static float Scale() { return GetDpiForWindow(window) / 96.f; }
static LPARAM Px(float x, float y) { return MAKELPARAM(std::lround(x * Scale()), std::lround(y * Scale())); }
// The « + » where it is drawn now (client DIP), from the regions of the last painted frame.
static bool Plus(D2D1_RECT_F& out) { for (auto& r : chrome.regions) if (r.id == 'T') { out = r.rect; return true; } return false; }
static std::string Box(const D2D1_RECT_F& r) { char b[96]; std::snprintf(b, sizeof b, "(%.0f,%.0f %.0fx%.0f)", r.left, r.top, r.right - r.left, r.bottom - r.top); return b; }
// A real click: the pointer arrives, presses, stays still for `hold` ms while frames go on, releases at the same place.
static void Click(float x, float y, int hold) {
    SendMessageW(window, WM_MOUSEMOVE, 0, Px(x, y)); SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, Px(x, y));
    Pump(hold); SendMessageW(window, WM_LBUTTONUP, 0, Px(x, y));
}
// Click the « + » where it is drawn now. `moved`: it was no longer under the still pointer at the release.
static bool ClickPlus(int hold, bool* moved = nullptr) {
    D2D1_RECT_F p{}; if (!Plus(p)) return false;
    const float x = (p.left + p.right) / 2, y = (p.top + p.bottom) / 2;
    SendMessageW(window, WM_MOUSEMOVE, 0, Px(x, y)); SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, Px(x, y));
    Pump(hold);
    if (moved) { D2D1_RECT_F q{}; *moved = !Plus(q) || x < q.left || x >= q.right || y < q.top || y >= q.bottom; }
    SendMessageW(window, WM_LBUTTONUP, 0, Px(x, y)); return true;
}
static void Settle() { Pump(30); BuildChrome(); chrome.SettleTabs(); motion.selection.Settle(); BuildChrome(); InvalidateChrome(); Pump(60); }
// Back to `n` settled tabs (the first ones kept), nothing pressed or hovered.
static void Reset(size_t n) {
    while (pages.size() > n) { pages.back()->closed = true; pages.pop_back(); }
    while (pages.size() < n) pages.push_back(MakeTab(L"page" + std::to_wstring(pages.size())));
    if (current >= (int)pages.size()) current = (int)pages.size() - 1;
    if (current < 0) current = 0;
    closedTabs.clear(); chrome.lockedTab = 0; Select(current); Layout(); SendMessageW(window, WM_MOUSELEAVE, 0, 0); Settle();
}
static void Keys(bool ctrl) {   // this thread's keyboard state (GetKeyState): the shortcut's modifier, nothing system-wide
    BYTE k[256]{}; GetKeyboardState(k); k[VK_CONTROL] = k[VK_LCONTROL] = ctrl ? 0x80 : 0; SetKeyboardState(k);
}
static void CtrlT(HWND to) { Keys(true); PostMessageW(to, WM_KEYDOWN, 'T', 0x00140001); PostMessageW(to, WM_KEYUP, 'T', 0xC0140001); Pump(20); Keys(false); }

// ---- the cases --------------------------------------------------------------------------------------------------------
// « + » pressed while it still slides after an opening (the person asks for two tabs, or one more): the pointer does
// not move, only the button moved under it between the press and the release.
static void PlusWhileSliding(const std::string& where, bool slides) {
    std::mt19937 random(7); int asked = 0, slid = 0; const int before = engine.creates;
    for (int i = 0; i < 6; ++i) {
        Reset(3);
        const int c0 = engine.creates; ++asked; ClickPlus(70);   // the first one, at rest
        Expect(engine.creates == c0 + 1, where + ": « + » at rest opens a tab");
        Pump(20 + (int)(random() % 60));                         // the strip reflows: the second press lands on the moving « + »
        bool moved = false; ++asked; ClickPlus(90 + (int)(random() % 40), &moved); slid += moved;
    }
    const int created = engine.creates - before;
    if (slides) Expect(slid > 0, where + ": the « + » really moved under the still pointer during " + std::to_string(slid) + " of the presses (scenario reached)");
    else std::printf("     %s: the « + » moved under the still pointer during %d of the presses\n", where.c_str(), slid);
    Expect(created == asked, where + ", « + » clicked again while it slides after an opening: " + std::to_string(created) + " tabs created / " + std::to_string(asked) + " asked");
}
// The tab's close button under the pointer: id and centre (client DIP), 0 when it is not shown.
static int CloseOf(int index, float& x, float& y) {
    for (auto& r : chrome.regions) if (NativeChrome::IsClose(r.id) && NativeChrome::TabIndex(r.id) == index) { x = (r.rect.left + r.rect.right) / 2; y = (r.rect.top + r.rect.bottom) / 2; return r.id; }
    return 0;
}
// Close the LAST tab with its close button, then click « + » at once where it is drawn: it slides left into the freed
// slot while it is pressed (the strip folds the closed tab). The click must open a tab.
static void PlusAfterClosingLast(const std::string& where) {
    int asked = 0, slid = 0; const int before = engine.creates;
    for (int i = 0; i < 6; ++i) {
        Reset(4); Select(3); Settle();
        float x = 0, y = 0; if (!CloseOf(3, x, y)) { Expect(false, where + ": the last tab's close button is reachable"); return; }
        Click(x, y, 60);
        if (pages.size() != 3) { Expect(false, where + ": the close button closed the tab"); return; }
        Pump(40 + 20 * i);                                        // the pointer travels to « + » (the strip still folds)
        bool moved = false; ++asked; ClickPlus(90 + 5 * i, &moved); slid += moved;
    }
    const int created = engine.creates - before;
    Expect(slid > 0, where + ": the « + » slid under the still pointer during " + std::to_string(slid) + " of the presses (scenario reached)");
    Expect(created == asked, where + ", last tab closed then « + » at once: " + std::to_string(created) + " tabs created / " + std::to_string(asked) + " asked");
}
// Many tabs (narrowed): close one in the middle with its close button. The tabs keep their width while the pointer
// is on the strip (the next close button comes under it). Going to « + » and aiming 150 to 400 ms, the « + » must
// stay where the pointer found it, and the click must open a tab.
static void PlusAfterClosingAmongMany(const std::string& where) {
    int asked = 0, away = 0, narrowed = 0; const int before = engine.creates;
    for (int i = 0; i < 6; ++i) {
        Reset(12); Select(5); Settle();
        float x = 0, y = 0; if (!CloseOf(5, x, y)) { Expect(false, where + ": the middle tab's close button is reachable"); return; }
        Click(x, y, 60);
        if (pages.size() != 11) { Expect(false, where + ": the close button closed the tab"); return; }
        narrowed += chrome.lockedTab > 0;
        Pump(250);                                                // the strip folds the closed tab
        D2D1_RECT_F p{}; if (!Plus(p)) { Expect(false, where + ": « + » shown"); return; }
        const float px = (p.left + p.right) / 2, py = (p.top + p.bottom) / 2;
        SendMessageW(window, WM_MOUSEMOVE, 0, Px(px, py)); Pump(150 + 50 * i);   // on « + », aiming
        D2D1_RECT_F q{}; away += !(Plus(q) && px >= q.left && px < q.right && py >= q.top && py < q.bottom);
        ++asked; Click(px, py, 90);
    }
    const int created = engine.creates - before;
    Expect(narrowed == 6, where + ": closing with the mouse keeps the tabs' width (" + std::to_string(narrowed) + " of 6)");
    Expect(away == 0, where + ": the « + » stays under the pointer that came to it after a close (slid away " + std::to_string(away) + " of 6 times)");
    Expect(created == asked, where + ", a tab closed among many then « + »: " + std::to_string(created) + " tabs created / " + std::to_string(asked) + " asked");
}
// Many opens at a person's random pace (gaps 0 to 400 ms, presses 50 to 140 ms), then 20 rapid Ctrl+T.
static void Stress(const std::string& where) {
    std::mt19937 random(42); Reset(2);
    int asked = 0, hidden = 0, slid = 0; std::string lost; const int before = engine.creates;
    for (int i = 0; i < 24; ++i) {
        const int c0 = engine.creates; bool moved = false;
        if (ClickPlus(50 + (int)(random() % 90), &moved)) { ++asked; slid += moved; if (engine.creates != c0 + 1) lost += " #" + std::to_string(i) + (moved ? "(slid)" : "(still)") + "@" + std::to_string(pages.size()); }
        else ++hidden;
        Pump((int)(random() % 400)); if (pages.size() > 12) Reset(2);
    }
    Expect(hidden == 0, where + ": the « + » is always on screen (" + std::to_string(hidden) + " times not)");
    Expect(engine.creates - before == asked, where + ", " + std::to_string(asked) + " clicks on « + » at random gaps (" + std::to_string(slid) + " while it slid): " + std::to_string(engine.creates - before) + " tabs created / " + std::to_string(asked) + " asked" + (lost.empty() ? "" : ", lost:" + lost));
    Reset(2); const int k0 = engine.creates; const size_t t0 = pages.size();
    for (int i = 0; i < 20; ++i) { CtrlT(window); Pump((int)(random() % 30)); }
    Expect(engine.creates - k0 == 20 && pages.size() == t0 + 20, where + ", 20 rapid Ctrl+T: " + std::to_string(engine.creates - k0) + " created / 20 asked");
    Expect(Active() == pages.back(), where + ": the last new tab is the one shown");
}

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 3) { std::fputs("usage: new_tab_test <repo root> <out folder>\n", stderr); return 2; }
    base = argv[1]; const std::wstring out = argv[2]; std::filesystem::create_directories(out);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    // A desktop of our own, never displayed: set before this thread creates any window.
    const std::wstring deskName = L"BrowserNewTab" + std::to_wstring(GetCurrentProcessId());
    HDESK desk = CreateDesktopW(deskName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk || !SetThreadDesktop(desk)) { std::fprintf(stderr, "FAIL: own desktop (%lu)\n", GetLastError()); return 1; }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); instance = GetModuleHandleW(nullptr);
    dataDir = out + L"\\data"; std::filesystem::remove_all(dataDir); std::filesystem::create_directories(dataDir);
    profileDir = dataDir + L"\\profile"; sessionFile = dataDir + L"\\session"; downloadsFile = dataDir + L"\\downloads"; settingsFile = dataDir + L"\\settings";
    logFile = out + L"\\new-tab.log"; std::filesystem::remove(logFile);
    for (auto name : NativeChrome::FontFiles) AddFontResourceExW((base + L"\\assets\\fonts\\" + name).c_str(), FR_PRIVATE, nullptr);
    paper = CreateSolidBrush(BG);
    WNDCLASSW wc{}; wc.lpfnWndProc = WndProc; wc.hInstance = instance; wc.lpszClassName = L"NewTabTest"; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); RegisterClassW(&wc);
    const UINT sys = GetDpiForSystem();
    CreateWindowW(wc.lpszClassName, L"browser", WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN,
                  MulDiv(160, sys, 96), MulDiv(120, sys, 96), MulDiv(1180, sys, 96), MulDiv(815, sys, 96), nullptr, nullptr, instance, nullptr);
    if (!window) { std::fputs("FAIL: window\n", stderr); return 1; }
    NativeUI::ConfigureFullClientFrame(window); NativeUI::RoundNatively(window);
    if (FAILED(chrome.Init(window, base))) { std::fputs("FAIL: chrome\n", stderr); return 1; }
    motion.SetReducedMotion(false); motion.EnablePolish(); chrome.animateSelection = true; chrome.SetMotion(&motion); UpdateFont();
    CreateDownloadPanel(); CreateSuggestions(); CreateSettingsPanel(); CreateHistoryPanel(); CreateBookmarkSurfaces();
    CreateElementSurfaces();   // the find bar and the other surfaces over the page

    // 1. Right after the start: the window is on screen, the engine is not ready yet (no environment, no tab).
    ShowWindow(window, SW_SHOWNORMAL); Layout(); Pump(60);
    {   // The previous session had two tabs; « Restaurer les onglets » is on (default).
        { std::ofstream s{std::filesystem::path(sessionFile), std::ios::binary}; BrowserSession::State st; st.urls = {"https://one.test/", "https://two.test/"}; st.active = 0; BrowserSession::Write(s, st); }
        settings.restoreTabs = true;
        D2D1_RECT_F p{}; const bool shown = Plus(p);
        Expect(shown && pages.empty() && !environment.p, "start: the window shows its « + » before the engine is ready " + Box(p));
        if (shown) Click((p.left + p.right) / 2, (p.top + p.bottom) / 2, 80);   // « + »
        CtrlT(window);                                                          // Ctrl+T
        // Code that is not a person (start-up, session, profile, the last tab's replacement in CloseAt, tests) calling
        // NewTab without an engine: nothing held, nothing opened later (as before).
        NewTab(L""); NewTab(L"https://internal.test/", -1, L"x");
        environment.set(&engine); EngineReady(); Pump(60);
        // The restored tabs are there and wait for their first click: only the two new tabs start (tests/restore-first-load/on_demand_test.cpp).
        Expect(pages.size() == 4 && engine.creates == 2, "start: the two restored tabs AND the two new tabs asked before the engine was ready, nothing for the internal calls (" + std::to_string(pages.size()) + " tabs, " + std::to_string(engine.creates) + " started)");
        Expect(current == (int)pages.size() - 1 && pages.back()->home, "start: the last new tab asked for is the one shown");
        bool internal = false; for (auto& t : pages) internal |= t->uri == L"https://internal.test/";
        Expect(!internal, "start: an internal NewTab without an engine never comes back later");
    }
    // 1b. Started with a link (browser.exe <url>), « + » and a link handed by another application before the engine.
    {   for (auto& t : pages) t->closed = true; pages.clear(); current = -1; environment.set(nullptr); sessionReady = false;
        { std::ofstream s{std::filesystem::path(sessionFile), std::ios::binary}; BrowserSession::State st; st.urls = {"https://one.test/", "https://two.test/"}; st.active = 1; BrowserSession::Write(s, st); }
        launchTarget = L"https://link.test/";
        const int c0 = engine.creates; Command('T'); OpenHandedTarget(L"https://handed.test/");
        environment.set(&engine); EngineReady(); Pump(60);
        std::string order; for (auto& t : pages) order += " " + (t->home ? std::string("new") : ::Utf8(t->uri));
        Expect(pages.size() == 5 && engine.creates == c0 + 3 && pages[2]->uri == L"https://link.test/" && pages[3]->home && pages[4]->uri == L"https://handed.test/",
               "start with a link: restored, the link, then the new tab and the handed link asked meanwhile, once each (" + order + ")");
        Expect(current == 4, "start with a link: the last one asked for is shown");
    }
    // 2. A fresh start with nothing to restore: the start's own new tab answers the first request (no duplicate blank tab).
    {   for (auto& t : pages) t->closed = true; pages.clear(); current = -1; environment.set(nullptr); sessionReady = false; std::filesystem::remove(sessionFile);
        const int c0 = engine.creates; Command('T');
        environment.set(&engine); EngineReady(); Pump(60);
        Expect(pages.size() == 1 && engine.creates == c0 + 1 && Active() && Active()->home, "fresh start + one « nouvel onglet » before the engine: one new tab, shown (" + std::to_string(pages.size()) + ")");
    }
    // 3. The top bar.
    Reset(3);
    PlusWhileSliding("top bar", true);
    PlusAfterClosingLast("top bar");
    PlusAfterClosingAmongMany("top bar");
    // 4. Ctrl+T wherever the keyboard is: the window (page side), the address bar, the find bar.
    {   Reset(2); int c0 = engine.creates; SetFocus(window); CtrlT(window);
        Expect(engine.creates == c0 + 1, "Ctrl+T, keyboard on the window: a new tab");
        Reset(2); c0 = engine.creates; Command('L'); Pump(20); const bool inAddress = GetFocus() == address; CtrlT(GetFocus());
        Expect(inAddress && engine.creates == c0 + 1, std::string("Ctrl+T, keyboard in the address bar") + (inAddress ? "" : " (not focused)") + ": a new tab");
        Reset(2); c0 = engine.creates; findBar.Show(FindBarArea(), L"mot"); SetFocus(GetWindow(findBar.Window(), GW_CHILD)); Pump(20);   // its field, as Ctrl+F leaves it (no foreground call)
        const bool inFind = InWindow(findBar.Window(), GetFocus()); CtrlT(GetFocus());
        Expect(inFind && engine.creates == c0 + 1, std::string("Ctrl+T, keyboard in the find bar (Ctrl+F)") + (inFind ? "" : " (not focused)") + ": a new tab");
        // The find field keeps its own keys: Ctrl+A / Ctrl+C / Ctrl+V / Ctrl+Z / Ctrl+F stay with it, never a tab.
        Keys(true); int kept = 0; for (UINT k : {UINT('A'), UINT('C'), UINT('V'), UINT('Z'), UINT('X')}) kept += Key(k) == 0; const int find = Key('F'); Keys(false);
        Expect(kept == 5 && find == FindPage, "the find field keeps Ctrl+A/C/V/Z/X, Ctrl+F stays the find bar's");
        findBar.Hide(); SetFocus(window); Pump(20);
        // The address bar with its suggestion list open.
        Reset(2); c0 = engine.creates; Command('L'); Pump(20); SetWindowTextW(address, L"one"); AddressEdited(); Pump(30);
        const bool listed = suggestions.Visible() && GetFocus() == address; CtrlT(GetFocus());
        Expect(listed && engine.creates == c0 + 1, std::string("Ctrl+T, keyboard in the address bar, suggestions open") + (listed ? "" : " (no list)") + ": a new tab");
        HideSuggestions(); SetFocus(window); Pump(20);
        // The drawers: Réglages, Historique, Téléchargements (the keyboard in them, their search field when they have one).
        struct Drawer { const char* name; int command; HWND (*hwnd)(); void (*hide)(); };
        const Drawer drawers[] = {
            {"Réglages", 'S', [] { return settingsDrawer.Window(); }, [] { settingsDrawer.Hide(false, false); }},
            {"Historique", HistoryCommand, [] { return historyDrawer.Window(); }, [] { historyDrawer.Hide(false, false); }},
            {"Historique (small window)", 'Y', [] { return historyPopover.Window(); }, [] { historyPopover.Hide(false); }},
            {"Téléchargements", 'D', [] { return downloadDrawer.Visible() ? downloadDrawer.Window() : downloadPanel.Window(); }, [] { downloadPanel.Hide(false); downloadDrawer.Hide(false, false); }}};
        for (const auto& d : drawers) {
            Reset(2); c0 = engine.creates; Command(d.command); Pump(40);
            if (!InWindow(d.hwnd(), GetFocus())) SetFocus(d.hwnd());
            const bool in = InWindow(d.hwnd(), GetFocus()); CtrlT(GetFocus());
            Expect(in && engine.creates == c0 + 1, std::string("Ctrl+T, keyboard in the ") + d.name + " drawer" + (in ? "" : " (not focused)") + ": a new tab");
            d.hide(); SetFocus(window); Pump(30);
        }
        // « Modifier le favori » (the star): its name field has the keyboard. The new tab comes, the bookmark is kept.
        Reset(2); pages[current]->home = false; pages[current]->uri = L"https://star.test/"; Update(); c0 = engine.creates; const size_t marks = bookmarks.Size();
        Command('K'); Pump(40); const bool inPopover = bookmarkPopover.Visible() && GetFocus() == bookmarkPopover.NameEdit(); CtrlT(GetFocus()); Pump(60);
        Expect(inPopover && engine.creates == c0 + 1 && bookmarks.Size() == marks + 1, std::string("Ctrl+T, keyboard in « Modifier le favori »") + (inPopover ? "" : " (not open)") + ": a new tab, the bookmark kept");
        if (bookmarkPopover.Visible()) bookmarkPopover.KeyForTest(VK_ESCAPE);
        SetFocus(window); Pump(20);
        // A folder's name being renamed in place: the new tab comes, the typed name is applied (focus loss commits).
        Reset(2); c0 = engine.creates; bool committed = false; std::wstring named;
        const bool began = folderRename.Begin(window, 77, RECT{200, 90, 420, 120}, L"Dossier", NativeUI::InlineRename::Style{}, L"Nom",
                                              [&](unsigned long long, bool ok, const std::wstring& text) { committed = ok; named = text; });
        Pump(20); const bool inRename = began && FolderRenameFocus(); if (inRename) SetWindowTextW(GetFocus(), L"Lectures"); CtrlT(GetFocus()); Pump(60);
        Expect(inRename && engine.creates == c0 + 1 && committed && named == L"Lectures", std::string("Ctrl+T, keyboard in a folder's name being renamed") + (inRename ? "" : " (no field)") + ": a new tab, the name applied");
        folderRename.Cancel(); SetFocus(window); Pump(20);
    }
    // 5. Stress, top bar.
    Stress("top bar");
    // 6. The side panel (Paper 04): its « Nouvel onglet » row slides down as a tab opens.
    settings.tabsPosition = BrowserSettings::TabsPosition::Side; ApplyLayout(); Layout(); Pump(60);
    Expect(chrome.sidebar, "side layout on");
    PlusWhileSliding("side panel", false);
    Stress("side panel");

    std::printf("%s: %d checks, %d failures\n", failures ? "FAIL" : "PASS", checks, failures);
    {   std::ifstream in{std::filesystem::path(logFile)}; std::string line; int agents = 0;
        while (std::getline(in, line)) if (line.find("AGENTS") != std::string::npos && line.find("ready") != std::string::npos) ++agents;
        std::printf("log: %d « AGENTS … ready » lines\n", agents); if (agents) ++failures; }
    // The window and its desktop end with the process at once (no WM_DESTROY path, no static teardown of the browser's
    // globals: returning from wmain hung, fullscreen_jump_test 25/11).
    std::fflush(stdout); TerminateProcess(GetCurrentProcess(), failures ? 1 : 0); return failures ? 1 : 0;
}
