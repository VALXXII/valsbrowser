// #143 (owner 2026-11-25): the drawers open on the tab panel's side, and a button's tooltip never shows over the menu it
// opened. Drives src/main.cpp itself (its window procedure, Layout, the real Historique / Réglages / Favoris /
// Téléchargements drawers, the side Focus column, the narrow window's column over the page, the toolbar tooltip) on a
// window with the browser's styles, and checks in screen pixels at the desktop's DPI:
//   * the top bar: the drawers on the right as before (the page stops 4 DIP before them);
//   * the side panel (complete, compact) and its Mode Focus: on the LEFT, docked against the panel (in Focus just after
//     the shown column's 1 DIP border), the page starting 4 DIP after them, the corners square (no window corner), the
//     Téléchargements window's margin strip on the page's side;
//   * side Focus (Designer's Q2): a drawer brings the column at rest and keeps it; Échap closes the drawer first; the
//     column leaves with Ctrl+Maj+, taking the drawer; Focus switched on with a drawer open brings the column;
//   * a window narrower than the complete column (Q4): its column over the page and a drawer, one at a time;
//   * the tooltip: muted over its own open menu (Téléchargements, and every other button with a menu), back only once
//     the pointer has left the button and come back; other buttons untouched; the keyboard's focus tips too.
// Screen-free: the window lives on a desktop of its own (CreateDesktop), never displayed: nothing reaches the user's
// screen, mouse, keyboard or foreground. No WebView2 (a stand-in controller), no network, no profile: every file goes to
// <out>. Run it through tests/drawer-side/run.py (job object).
#include "../../src/main.cpp"
#include <cstdio>

static int failures = 0, checks = 0;
static void Expect(bool ok, const std::string& what) { ++checks; std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str()); if (!ok) ++failures; }
static std::string Text(const RECT& r) { char b[80]; std::snprintf(b, sizeof b, "(%ld,%ld %ldx%ld)", r.left, r.top, r.right - r.left, r.bottom - r.top); return b; }
static bool Near(float a, float b, float e = .51f) { return std::fabs(a - b) <= e; }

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

static void Pump(int ms = 150) {
    const ULONGLONG end = GetTickCount64() + ms; MSG m;
    do { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(5); } while (GetTickCount64() < end);
}
static void Relayout() { Layout(); Pump(); }
static std::shared_ptr<Tab> MakeTab(const wchar_t* title) {
    auto t = std::make_shared<Tab>(); t->title = title; t->home = false; t->uri = std::wstring(L"https://") + title + L".test/"; t->revealed = true;
    t->controller.p = new FakeController(); return t;
}
static RECT Win(HWND h) { RECT r{}; GetWindowRect(h, &r); return r; }
static int Px(float dip) { return S(dip); }
// The region the window keeps (window pixels): box and whether its bottom-left / bottom-right pixels are in it.
struct Shape { RECT box{}; bool bottomLeft = false, bottomRight = false; };
static Shape ShapeOf(HWND h) {
    Shape s; HRGN r = CreateRectRgn(0, 0, 0, 0); const RECT w = Win(h);
    if (GetWindowRgn(h, r) != ERROR) { GetRgnBox(r, &s.box); s.bottomLeft = PtInRegion(r, s.box.left, s.box.bottom - 1) != FALSE; s.bottomRight = PtInRegion(r, s.box.right - 1, s.box.bottom - 1) != FALSE; }
    else { s.box = {0, 0, w.right - w.left, w.bottom - w.top}; s.bottomLeft = s.bottomRight = true; }
    DeleteObject(r); return s;
}
static void CloseAll() { CloseDockedDrawers(); Pump(500); }

// One drawer, open at rest: its window docked where the layout says, the page after (or before) it.
static void CheckDocked(const std::string& what, HWND drawer, float widthDip, bool margin) {
    const RECT c = ClientScreen(), w = Win(drawer); const auto box = ContentBox(); const Shape shape = ShapeOf(drawer);
    const int width = Px(widthDip) + (margin ? Px(NativeChrome::Downloads::DrawerLayout::margin) : 0);
    const float top = NativeChrome::Downloads::DrawerLayout::liveTop;
    Expect(IsWindowVisible(drawer) != FALSE, what + ": shown");
    Expect(w.top == c.top + Px(top) && w.bottom == c.bottom && w.right - w.left == width, what + ": " + Text(w) + " from the drawers' top, down to the window's bottom, " + std::to_string(width) + " px wide");
    if (!chrome.sidebar) {
        Expect(!NativeChrome::Downloads::DrawerLayout::liveLeft && w.right == c.right, what + ": top bar, on the RIGHT, flush with the window's edge");
        Expect(Near(box.right, chrome.width - widthDip - 4, 1), what + ": the page stops 4 DIP before it (" + std::to_string(box.right) + ")");
        Expect(shape.bottomLeft && !shape.bottomRight, what + ": its bottom-right corner rounded on the window's");
        return;
    }
    const float dock = chrome.side.drawerDock;
    Expect(NativeChrome::Downloads::DrawerLayout::liveLeft && w.left == c.left + Px(dock), what + ": on the LEFT, docked against the panel at " + std::to_string(dock) + " DIP (" + std::to_string(w.left - c.left) + " px)");
    Expect(Near(box.left, dock + widthDip + 4, 1), what + ": the page starts 4 DIP after it (" + std::to_string(box.left) + ")");
    Expect(shape.bottomLeft && shape.bottomRight, what + ": square corners (no window corner against the panel)");
    if (margin) Expect(shape.box.left == 0 && shape.box.right == Px(widthDip), what + ": the margin strip on the page's side, outside its region " + Text(shape.box));
    if (!pages.empty() && pages[current]->placedVisible == 1) Expect(pages[current]->placed.left >= Px(dock + widthDip), what + ": the page window right of it " + Text(pages[current]->placed));
}

static RECT RegionRect(int id) { for (auto& r : chrome.regions) if (r.id == id) return ChromePx(r.rect); return {}; }
static void HoverOver(int id) { const RECT r = RegionRect(id); ChromeTipHover((r.left + r.right) / 2, (r.top + r.bottom) / 2); }
static void HoverNowhere() { const RECT c = {0, 0, 0, 0}; (void)c; ChromeTipHover(S(chrome.width / 2), S(chrome.height - 20)); }
static bool TipComing() { return chromeTip.Pending() || chromeTip.Visible(); }
// The Réglages drawer rendered offscreen (its own Paint at rest): the grey of its first and last pixel columns, mid-height.
static bool EdgeGreys(const std::wstring& png, int& leftGrey, int& rightGrey) {
    if (!settingsDrawer.RenderForTest(png, GetDpiForWindow(window), 400, base)) return false;
    IWICImagingFactory* wic = nullptr; IWICBitmapDecoder* dec = nullptr; IWICBitmapFrameDecode* frame = nullptr; IWICFormatConverter* conv = nullptr; bool ok = false;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) && SUCCEEDED(wic->CreateDecoderFromFilename(png.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &dec)) &&
        SUCCEEDED(dec->GetFrame(0, &frame)) && SUCCEEDED(wic->CreateFormatConverter(&conv)) && SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
        UINT w = 0, h = 0; conv->GetSize(&w, &h); BYTE px[4]{};
        WICRect a{0, (INT)h / 2, 1, 1}, b{(INT)w - 1, (INT)h / 2, 1, 1};
        if (SUCCEEDED(conv->CopyPixels(&a, 4, 4, px))) { leftGrey = px[1]; if (SUCCEEDED(conv->CopyPixels(&b, 4, 4, px))) { rightGrey = px[1]; ok = true; } }
    }
    if (conv) conv->Release(); if (frame) frame->Release(); if (dec) dec->Release(); if (wic) wic->Release();
    return ok;
}

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 3) { std::fputs("usage: drawer_side_host_test <repo root> <out folder>\n", stderr); return 2; }
    base = argv[1]; const std::wstring out = argv[2]; std::filesystem::create_directories(out);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const std::wstring deskName = L"BrowserDrawerSide" + std::to_wstring(GetCurrentProcessId());
    HDESK desk = CreateDesktopW(deskName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk || !SetThreadDesktop(desk)) { std::fprintf(stderr, "FAIL: own desktop (%lu)\n", GetLastError()); return 1; }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); instance = GetModuleHandleW(nullptr);
    dataDir = out + L"\\data"; std::filesystem::create_directories(dataDir); logFile = out + L"\\drawer-side.log"; std::filesystem::remove(logFile);
    for (auto name : NativeChrome::FontFiles) AddFontResourceExW((base + L"\\assets\\fonts\\" + name).c_str(), FR_PRIVATE, nullptr);
    paper = CreateSolidBrush(BG);
    WNDCLASSW wc{}; wc.lpfnWndProc = WndProc; wc.hInstance = instance; wc.lpszClassName = L"DrawerSideTest"; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); RegisterClassW(&wc);
    const UINT sys = GetDpiForSystem();
    CreateWindowW(wc.lpszClassName, L"browser", WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN,
                  MulDiv(120, sys, 96), MulDiv(120, sys, 96), MulDiv(1180, sys, 96), MulDiv(740, sys, 96), nullptr, nullptr, instance, nullptr);
    if (!window) { std::fputs("FAIL: window\n", stderr); return 1; }
    NativeUI::ConfigureFullClientFrame(window); NativeUI::RoundNatively(window);
    if (FAILED(chrome.Init(window, base))) { std::fputs("FAIL: chrome\n", stderr); return 1; }
    motion.SetReducedMotion(true); chrome.SetMotion(&motion); UpdateFont();
    CreateDownloadPanel(); CreateSettingsPanel(); CreateHistoryPanel(); CreateBookmarkSurfaces();
    { NativeChrome::Tooltip::Hooks th; th.wake = [] {}; chromeTip.Create(instance, window, base, std::move(th)); }
    auto a = MakeTab(L"Planete"); pages = {a}; current = 0; a->usedAt = ++useClock;
    ShowWindow(window, SW_SHOWNORMAL); Relayout();
    std::printf("     window %s, dpi %u (the desktop's)\n", Text(Win(window)).c_str(), GetDpiForWindow(window));

    // ---- 1. Top bar: on the right, unchanged ----
    ShowHistory(false); Pump(700); CheckDocked("top bar, Historique", historyDrawer.Window(), NativeChrome::Downloads::DrawerLayout::width, false); CloseAll();
    ShowSettings(); Pump(700); CheckDocked("top bar, Réglages", settingsDrawer.Window(), NativeChrome::SettingsUI::Layout::width, false);
    { int l = 0, r = 0; const bool drawn = EdgeGreys(out + L"\\settings-top-bar.png", l, r);
      Expect(drawn && l > r && r == 0x17, "top bar, Réglages: its hairline on the LEFT edge, toward the page (" + std::to_string(l) + " | " + std::to_string(r) + ")"); }
    CloseAll();

    // ---- 2. Side panel, complete then compact: on the left, against the panel ----
    for (auto layout : {BrowserSettings::TabsPosition::Side, BrowserSettings::TabsPosition::Compact}) {
        settings.tabsPosition = layout; ApplyLayout(); Relayout();
        const std::string name = layout == BrowserSettings::TabsPosition::Side ? "side complete" : "side compact";
        Expect(chrome.sidebar && Near(chrome.side.drawerDock, layout == BrowserSettings::TabsPosition::Side ? 248.f : 40.f, .01f), name + ": the dock on the column's edge (" + std::to_string(chrome.side.drawerDock) + ")");
        ShowHistory(false); Pump(700); CheckDocked(name + ", Historique", historyDrawer.Window(), NativeChrome::Downloads::DrawerLayout::width, false); CloseAll();
        ShowSettings(); Pump(700); CheckDocked(name + ", Réglages", settingsDrawer.Window(), NativeChrome::SettingsUI::Layout::width, false);
        { int l = 0, r = 0; const bool drawn = EdgeGreys(out + L"\\settings-" + std::wstring(name.begin(), name.end()) + L".png", l, r);
          Expect(drawn && r > l && l == 0x17, name + ", Réglages: its hairline mirrored to the RIGHT edge, toward the page (" + std::to_string(l) + " | " + std::to_string(r) + ")"); }
        CloseAll();
        ShowBookmarksDrawer(false); Pump(700); CheckDocked(name + ", Favoris", bookmarksDrawer.Window(), NativeChrome::Downloads::DrawerLayout::width, false); CloseAll();
        ShowDownloads(); Pump(300); ShowDownloadDrawer(); Pump(900); CheckDocked(name + ", Téléchargements (Voir tout)", downloadDrawer.Window(), NativeChrome::Downloads::DrawerLayout::width, true); CloseAll();
        Expect(Near(ContentBox().left, chrome.SidebarZoneLeft(), .01f), name + ": every drawer closed, the page back against the column");
    }
    // The column's edge cannot be dragged while a drawer is docked against it (its line follows the page's left edge).
    settings.tabsPosition = BrowserSettings::TabsPosition::Side; ApplyLayout(); Relayout();
    Expect(chrome.sidebarResizable, "side complete: the column's edge can be dragged");
    ShowHistory(false); Pump(700); BuildChrome(); Expect(!chrome.sidebarResizable, "side complete, a drawer open: no edge handle"); CloseAll(); BuildChrome();
    Expect(chrome.sidebarResizable, "side complete, the drawer closed: the edge handle back");

    // ---- 3. Side Mode Focus (Designer's Q2 / Q3) ----
    settings.focusMode = true; Relayout();
    Expect(chrome.sideHidden && !sideReveal.open, "side Focus: the column hidden");
    ShowHistory(true); Pump(700);
    Expect(sideReveal.open && sideLive && sideDrawerHold, "side Focus, Historique by the keyboard: the column at rest, held while the drawer is open");
    Expect(Near(chrome.side.drawerDock, chrome.side.column + 1, .01f), "side Focus: the dock just after the column's 1 DIP border (" + std::to_string(chrome.side.drawerDock) + ")");
    CheckDocked("side Focus, Historique", historyDrawer.Window(), NativeChrome::Downloads::DrawerLayout::width, false);
    SideFocusEvaluate(); Pump(100);
    Expect(sideReveal.open, "side Focus: the pointer away, the column stays while the drawer is open");
    Expect(SideFocusEscape() && !historyDrawer.Open() && sideReveal.open, "side Focus, Échap: the drawer first, the column still there");
    keyboardFocus = 0; editing = false; Pump(500); SideFocusEvaluate(); Pump(500);   // nothing of the chrome keeps it (no keyboard stop in it)
    Expect(!sideReveal.open, "side Focus: the drawer closed and the pointer away, the column leaves again");
    ShowSettings(); Pump(700);
    Expect(sideReveal.open && settingsDrawer.Open(), "side Focus, Réglages: the column back with it");
    ToggleSidebar(); Pump(700);
    Expect(!sideReveal.open && !settingsDrawer.Open(), "side Focus, Ctrl+Maj+, : the column leaves and takes the drawer docked against it");
    settings.focusMode = false; Relayout(); ShowHistory(false); Pump(700);
    Expect(historyDrawer.Open() && !chrome.sideHidden, "side, Historique open before Focus");
    settings.focusMode = true; Relayout(); Pump(700);
    Expect(chrome.sideHidden && sideReveal.open && historyDrawer.Open(), "Focus switched on with a drawer open: the column comes to it");
    CheckDocked("Focus switched on, Historique", historyDrawer.Window(), NativeChrome::Downloads::DrawerLayout::width, false);
    CloseAll(); settings.focusMode = false; Relayout();

    // ---- 4. A narrow window (Q4): the column over the page and a drawer, one at a time ----
    {   const RECT before = Win(window); SetWindowPos(window, nullptr, 0, 0, S(700), before.bottom - before.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE); Relayout();
        Expect(chrome.sidebar && chrome.width < SBar::autoCompactBelow && Near(chrome.side.drawerDock, 40, .01f), "narrow window: compact by itself, the dock at 40");
        ShowHistory(false); Pump(700); CheckDocked("narrow, Historique", historyDrawer.Window(), NativeChrome::Downloads::DrawerLayout::width, false);
        ToggleSidebar(); Pump(700);
        Expect(sidebarHover.open && !historyDrawer.Open(), "narrow: the column over the page opens, the drawer closes");
        ShowSettings(); Pump(700);
        Expect(!sidebarHover.open && settingsDrawer.Open(), "narrow: a drawer opens, the column over the page closes");
        CheckDocked("narrow, Réglages", settingsDrawer.Window(), NativeChrome::SettingsUI::Layout::width, false);
        CloseAll(); SetWindowPos(window, nullptr, 0, 0, before.right - before.left, before.bottom - before.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE); Relayout(); }

    // ---- 5. The tooltip never over its own open menu ----
    {   namespace TT = NativeChrome::Tooltip;
        TT::MenuMute m;   // the state machine
        Expect(m.Opened('D') && !m.Opened('D'), "mute: a new menu is reported once");
        Expect(m.Muted('D', true) && !m.Muted('S', true) && m.Muted('D', true), "mute: its button muted while open, another one not");
        Expect(m.Muted('D', false), "mute: closed, the pointer never left: still muted");
        Expect(!m.Muted(0, false) && !m.Muted('D', false) && m.id == 0, "mute: left then back: its tip again");
        m.Opened('V'); m.Muted(0, true); Expect(m.Muted('V', true), "mute: left and back while still open: muted");
        Expect(m.Muted('V', false), "mute: closed while on it: muted until it leaves");
        m.Muted('Y', false); Expect(!m.Muted('V', false), "mute: re-entered after closing: shown");
        for (auto layout : {BrowserSettings::TabsPosition::Top, BrowserSettings::TabsPosition::Compact}) {
            settings.tabsPosition = layout; ApplyLayout(); Relayout(); chromeTip.HideNow(); chromeTipMute.Reset();
            const std::string name = layout == BrowserSettings::TabsPosition::Top ? "top bar" : "compact column";
            HoverOver('D'); Expect(TipComing(), name + ": « Téléchargements » tooltip on the button, menu closed");
            HoverNowhere(); chromeTip.HideNow();
            ShowDownloads(); Pump(100);
            Expect(downloadPanel.Visible() && chrome.latched == 'D', name + ": the downloads menu open");
            Expect(!TipComing(), name + ": its tooltip gone at once");
            for (int i = 0; i < 3; ++i) { HoverOver('D'); Pump(30); }
            Pump(800);
            Expect(!TipComing(), name + ": the pointer moving on the button: no tooltip over its open menu (owner's capture)");
            HoverOver('S'); Expect(TipComing(), name + ": another button's tooltip still shows");
            HoverOver('D'); Pump(700); Expect(!TipComing(), name + ": back on « Téléchargements » while its menu is open: none");
            downloadPanel.Hide(false); Pump(100); SyncLatch();
            HoverOver('D'); Pump(700); Expect(!TipComing(), name + ": menu closed, the pointer still on the button: none until it leaves");
            HoverNowhere(); HoverOver('D'); Expect(TipComing(), name + ": the pointer left and came back: the tooltip again (usual delay)");
            HoverNowhere(); chromeTip.HideNow();
            // Leaving the window (into the popover) counts as leaving the button.
            ShowDownloads(); Pump(100); HoverOver('D'); ChromeTipLeft(); downloadPanel.Hide(false); SyncLatch(); HoverOver('D');
            Expect(TipComing(), name + ": left into the popover, back after it closed: the tooltip again");
            HoverNowhere(); chromeTip.HideNow();
        }
        // The keyboard (compact column: the focused control's tooltip): not while its menu is open.
        settings.tabsPosition = BrowserSettings::TabsPosition::Compact; ApplyLayout(); Relayout(); chromeTipMute.Reset();
        ChromeTipFocus('D'); Expect(chromeTip.Visible(), "compact, keyboard focus on Téléchargements: its tooltip");
        ShowDownloads(); Pump(100); ChromeTipFocus('D'); Expect(!TipComing(), "compact, keyboard: its menu open, no tooltip");
        downloadPanel.Hide(false); SyncLatch(); ChromeTipFocus('Y'); chromeTip.HideNow(); ChromeTipFocus('D'); Expect(chromeTip.Visible(), "compact, keyboard: focus moved away and back after it closed: the tooltip again");
        chromeTip.HideNow();
        // Every other button with a menu.
        chrome.latched = 'V'; Expect(ChromeTipMenuOpen('V'), "Son: muted while its popover / drawer is open"); chrome.latched = 'S'; Expect(ChromeTipMenuOpen('S'), "Réglages: muted while its drawer is open");
        chrome.latched = 'Y'; Expect(ChromeTipMenuOpen('Y') && !ChromeTipMenuOpen('D'), "Historique: muted while its window or drawer is open, not the others"); chrome.latched = 0;
        chrome.bandOpen = 'O'; Expect(ChromeTipMenuOpen('O'), "« » » / a band folder: muted while its menu is open"); chrome.bandOpen = 0;
        chrome.profileButton.open = true; Expect(ChromeTipMenuOpen(900), "profile: muted while its menu is open"); chrome.profileButton.open = false;
        chrome.sidebarPopover = true; Expect(ChromeTipMenuOpen(NativeChrome::Chrome::SidebarMoreId), "compact « » »: muted while its popover is open"); chrome.sidebarPopover = false;
        ShowBookmarksDrawer(false); Pump(300); Expect(ChromeTipMenuOpen(NativeChrome::Chrome::SidebarManageId), "« Gérer les favoris »: muted while the Favoris drawer is open"); CloseAll();
        Expect(!ChromeTipMenuOpen('D') && !ChromeTipMenuOpen(900) && !ChromeTipMenuOpen('B'), "nothing open: nothing muted");
    }
    // ---- 7. Infobulle B (#143): the side column's tabs and favourites ----
    {   namespace ST = NativeChrome::SideTip;
        sideTip.Create(instance, window, base); sideTip.SetReducedMotion(false);
        bookmarks.Add(BM::BarRoot, 0, L"Le Monde", L"https://www.lemonde.fr/planete/", 0); auto b2 = MakeTab(L"Notes"); pages.push_back(b2); b2->uri = L"https://notes.example.org/x";
        const float s = GetDpiForWindow(window) / 96.f; POINT origin{0, 0}; ClientToScreen(window, &origin);
        auto regionOf = [](int id) { for (auto& r : chrome.regions) if (r.id == id) return r; return NativeChrome::Region{0, {}, nullptr}; };
        for (auto layout : {BrowserSettings::TabsPosition::Compact, BrowserSettings::TabsPosition::Side}) {
            settings.tabsPosition = layout; ApplyLayout(); BookmarksChanged(); Relayout(); sideTip.HideNow(); chromeTip.HideNow(); chromeTipMute.Reset();
            const bool compact = layout == BrowserSettings::TabsPosition::Compact; const std::string name = compact ? "Infobulle B, compact" : "Infobulle B, complete";
            const int tab0 = NativeChrome::TabBase, tab1 = NativeChrome::TabBase + 1, tile = NativeChrome::BookmarkBase;
            const auto r0 = regionOf(tab0);
            HoverOver(tab0);
            if (compact) Expect(sideTip.Shown() && sideTip.Item() == tab0, name + ": a tab's tip at once (owner, 2026-11-26)");
            else { Expect(!sideTip.Shown() && sideTip.Waiting(), name + ": nothing before 500 ms of rest"); Pump(350); Expect(!sideTip.Shown(), name + ": still nothing at 350 ms"); Pump(300); Expect(sideTip.Shown() && sideTip.Item() == tab0, name + ": the tip after 500 ms"); }
            Expect(!TipComing(), name + ": not the toolbar's tooltip");
            const auto box = sideTip.Target();
            Expect(Near(box.left, r0.rect.right + 8, .01f) && Near((box.top + box.bottom) / 2, (r0.rect.top + r0.rect.bottom) / 2, .51f), name + ": 8 DIP right of the hovered " + (compact ? "plate" : "row") + ", centred on it (" + std::to_string(box.left) + ")");
            Expect(Near(box.Height(), 56, .01f) && sideTip.Current().title == L"Planete" && sideTip.Current().address == L"planete.test", name + ": title, then icon + address, 56 high: two lines only (Val, 2026-12-19) (" + std::to_string(box.Height()) + ")");
            Pump(500);
            {   const RECT pl = sideTip.Placed(); const float m = ST::Window::Margin();
                Expect(sideTip.WindowShown() && sideTip.Presents() > 0 && pl.left == origin.x + (LONG)std::lround((box.left - m) * s) && pl.top == origin.y + (LONG)std::lround((box.top - m) * s),
                       name + ": on screen at the box's place in pixels (" + std::to_string(GetDpiForWindow(window)) + " dpi) " + Text(pl)); }
            sideTip.SaveForTest((out + (compact ? L"\\side-tip-compact.png" : L"\\side-tip-complete.png")).c_str());
            HoverOver(tab1);
            Expect(sideTip.Shown() && sideTip.Item() == tab1 && sideTip.Current().title == L"Notes", name + ": the next tab at once, the box gliding there");
            Expect(sideTip.MotionForTest().At(NativeChrome::Motion::Now()).opacity > .99f, name + ": no frame without the tip between two tabs");
            Pump(400);
            const auto rt = regionOf(tile);
            if (rt.id) { HoverOver(tile); Expect(sideTip.Shown() && sideTip.Item() == tile && sideTip.Current().title == L"Le Monde" && sideTip.Current().address == L"lemonde.fr", name + ": a favourite's tip (title, then its address)");
                         Expect(Near(sideTip.Target().left, rt.rect.right + 8, .01f), name + ": 8 DIP right of the favourite's tile"); }
            else Expect(false, name + ": the favourite's tile is laid out");
            ChromeTipHide();   // a click
            Expect(!sideTip.Shown(), name + ": a click: it goes");
            HoverOver(tile); Expect(!sideTip.Shown(), name + ": not again on the clicked item");
            HoverOver(tab0); Expect(compact ? sideTip.Shown() : sideTip.Waiting() || sideTip.Shown(), name + ": another item brings it back");
            Pump(600); chrome.bandOpen = tile; InvalidateChrome();
            Expect(!sideTip.Shown(), name + ": a menu opening: it goes");
            HoverOver(tile); Pump(600); Expect(!sideTip.Shown(), name + ": not over the item whose menu is open"); chrome.bandOpen = 0; InvalidateChrome();
            HoverOver(tab0); Pump(600); HoverNowhere(); Expect(!sideTip.Shown(), name + ": the pointer leaves the column: it fades");
            Pump(250); Expect(!sideTip.WindowShown(), name + ": gone after its 100 ms fade");
            HoverOver(NativeChrome::Chrome::SidebarToggleId); Expect(!sideTip.Shown(), name + ": another control keeps its own tooltip");
            HoverNowhere(); chromeTip.HideNow();
        }
        // The keyboard in the compact column: at once.
        settings.tabsPosition = BrowserSettings::TabsPosition::Compact; ApplyLayout(); Relayout(); sideTip.HideNow(); chromeTip.HideNow();
        ChromeTipFocus(NativeChrome::TabBase + 1); Expect(sideTip.Shown() && sideTip.Item() == NativeChrome::TabBase + 1 && !chromeTip.Visible(), "Infobulle B, compact, keyboard focus on a tab: its tip at once");
        Expect(Near(sideTip.Target().Height(), 56, .01f), "Infobulle B, compact, keyboard focus: title and address, 56 high");
        ChromeTipFocus(0); Expect(!sideTip.Shown(), "Infobulle B, keyboard focus gone: it goes");
        // Reduced motion: a fade only (no slide, no scale).
        sideTip.HideNow(); sideTip.SetReducedMotion(true); HoverOver(NativeChrome::TabBase);
        { const auto f = sideTip.MotionForTest().At(NativeChrome::Motion::Now()); Expect(sideTip.Shown() && Near(f.dx, 0) && Near(f.scale, 1), "Infobulle B, reduced motion: no slide, no scale"); }
        sideTip.SetReducedMotion(false); HoverNowhere(); Pump(300); sideTip.HideNow();
        // ---- « Onglets » 16 (valeurs-onglets-panneau.md): the title on up to 3 lines; the tip has two parts only, the
        // title and the site (Val, 2026-12-19: the compact column's third line is gone, FR and EN). A middle click and
        // the right click's « Fermer l’onglet » still close the POINTED tab. ----
        {   const int tab0 = NativeChrome::TabBase;
            const std::wstring longTitle = L"Le guide complet pour bien choisir son vélo électrique en 2026 : autonomie, poids, prix, entretien et accessoires expliqués simplement à tous";
            auto showTip = [&](int id, int ms) { sideTip.HideNow(); chromeTip.HideNow(); chromeTipMute.Reset(); HoverNowhere(); Pump(50); HoverOver(id); Pump(ms); };
            settings.tabsPosition = BrowserSettings::TabsPosition::Compact; ApplyLayout(); Relayout();
            for (auto locale : {I18n::Locale::Fr, I18n::Locale::En}) {
                I18n::SetForProcess(locale); const std::wstring lang = locale == I18n::Locale::Fr ? L"fr" : L"en"; const std::string name = std::string("17 A ") + (locale == I18n::Locale::Fr ? "FR" : "EN");
                a->title = L"Planete"; a->home = false; Relayout(); showTip(tab0, 400);
                {   const auto& c = sideTip.Current(); const auto box = sideTip.Target();
                    Expect(c.lines == 1 && Near(box.Height(), 56, .01f), name + ": one-line title and address, no third line: 56 high (" + std::to_string(box.Height()) + ")"); }
                sideTip.SaveForTest((out + L"\\side-tip-17a-one-line-" + lang + L".png").c_str());
                // Val (2026-12-19): it opens straight at the two lines' height. Every frame of the appear (the motion's
                // box, then each frame put on screen) is 56 high: no frame at the old 78, none growing or shrinking.
                {   sideTip.HideNow(); chromeTip.HideNow(); chromeTipMute.Reset(); HoverNowhere(); Pump(50); const int before = sideTip.Presents(); HoverOver(tab0);
                    const float m = ST::Window::Margin(); const LONG want = (LONG)std::ceil((56 + 2 * m) * s); const auto t0 = NativeChrome::Motion::Now();
                    bool boxes = true; for (int ms = 0; ms <= 300; ms += 4) boxes = boxes && Near(sideTip.MotionForTest().At(t0 + std::chrono::milliseconds(ms)).box.Height(), 56, .01f);
                    Expect(sideTip.Shown() && boxes, name + ": the appear's box is 56 high from its first instant to 300 ms");
                    std::string heights; bool frames = true; int seen = 0;
                    for (int i = 0; i < 30; ++i) { Pump(8); const int n = sideTip.Presents(); if (n == seen) continue; seen = n; const RECT pl = sideTip.Placed(); heights += std::to_string(pl.bottom - pl.top) + " "; frames = frames && pl.bottom - pl.top == want; }
                    Expect(sideTip.Presents() > before && frames, name + ": every frame on screen " + std::to_string(want) + " px high, the first one too (" + heights + ")"); }
                a->title = longTitle; Relayout(); showTip(tab0, 400);
                {   const auto& c = sideTip.Current(); const auto box = sideTip.Target();
                    Expect(c.lines == 3 && !c.shown.empty() && c.shown.back() == L'\u2026' && c.shown.size() < longTitle.size(), "16 / " + name + ": a long title on 3 lines, the 3rd ending with « … »");
                    Expect(Near(box.Height(), 96, .01f) && Near(box.Width(), 300, .01f), "16 / " + name + ": 3 lines + address: 96 high, 300 wide (" + std::to_string(box.Height()) + " x " + std::to_string(box.Width()) + ")"); }
                sideTip.SaveForTest((out + L"\\side-tip-16-long-title-" + lang + L".png").c_str());
                a->title = L"Planete"; a->home = true; Relayout(); showTip(tab0, 400);
                {   const auto& c = sideTip.Current(); const auto box = sideTip.Target();
                    Expect(c.address.empty() && c.title == TR(tab_new) && Near(box.Height(), 34, .01f), name + ": a tab without an address: the title alone, 34 high (" + std::to_string(box.Height()) + ")"); }
                sideTip.SaveForTest((out + L"\\side-tip-17a-no-address-" + lang + L".png").c_str());
                a->home = false; Relayout();
            }
            I18n::SetForProcess(I18n::Locale::Fr);
            // The complete column: the title wraps too, the same box as the compact one.
            settings.tabsPosition = BrowserSettings::TabsPosition::Side; ApplyLayout(); a->title = longTitle; Relayout(); showTip(tab0, 700);
            Expect(sideTip.Shown() && sideTip.Current().lines == 3 && Near(sideTip.Target().Height(), 96, .01f), "16: complete column, a long title on 3 lines: 96 high (" + std::to_string(sideTip.Target().Height()) + ")");
            sideTip.SaveForTest((out + L"\\side-tip-16-long-title-complete-fr.png").c_str());
            a->title = L"Planete"; sideTip.HideNow(); HoverNowhere();
            // In the compact column, a middle click / the right click's « Fermer l’onglet » close the pointed tab, active or not.
            settings.tabsPosition = BrowserSettings::TabsPosition::Compact; ApplyLayout(); Relayout();
            auto centre = [](int id) { const RECT r = RegionRect(id); return MAKELPARAM((r.left + r.right) / 2, (r.top + r.bottom) / 2); };
            auto has = [](const std::shared_ptr<Tab>& t) { return std::find(pages.begin(), pages.end(), t) != pages.end(); };
            // Three fresh tabs, `active` selected; `button` up over tab `pointed`; the pointed one must be the one closed.
            auto trial = [&](int active, int pointed, UINT button, const std::string& what) {
                std::shared_ptr<Tab> t[3] = {MakeTab(L"Un"), MakeTab(L"Deux"), MakeTab(L"Trois")};
                pages = {t[0], t[1], t[2]}; current = active; Relayout();
                const RECT r = RegionRect(tab0 + pointed);
                Expect(r.right > r.left && r.bottom > r.top, what + ": the pointed plate is laid out");
                SendMessageW(window, button, 0, centre(tab0 + pointed)); Pump(100);
                bool rest = pages.size() == 2 && !has(t[pointed]); for (int k = 0; k < 3; ++k) if (k != pointed) rest = rest && has(t[k]);
                Expect(rest, what + ": the pointed tab closed, the two others still open");
                if (active != pointed) Expect(Active() == t[active], what + ": the active tab stays active");
            };
            trial(0, 1, WM_MBUTTONUP, "17 A, middle click on an inactive tab");
            trial(1, 1, WM_MBUTTONUP, "17 A, middle click on the active tab");
            std::wstring seen; int menus = 0;
            menuChoiceForTest = [&](const std::vector<CM::Item>& items) { ++menus; for (auto& i : items) if (!i.separator && i.label == TR(cmd_close_tab)) { seen = i.label; return i.enabled ? i.id : 0; } return 0; };
            trial(0, 2, WM_RBUTTONUP, "17 A, right click › « Fermer l’onglet » on an inactive tab");
            Expect(menus == 1 && seen == TR(cmd_close_tab), "17 A: the right click opened the tab's menu, « Fermer l’onglet » in it");
            trial(2, 2, WM_RBUTTONUP, "17 A, right click › « Fermer l’onglet » on the active tab");
            menuChoiceForTest = nullptr;
            pages = {a, MakeTab(L"Notes")}; current = 0; Relayout();
        }
        // ---- « Onglets » 18 (valeurs-onglets-panneau.md): a short window folds the favourites first ----
        {   constexpr int Row = NativeChrome::Chrome::SidebarGridToggleId; std::vector<decltype(bookmarks.Add(BM::BarRoot, 0, L"", L"", 0))> added;
            for (int i = 0; i < 39; ++i) added.push_back(bookmarks.Add(BM::BarRoot, 0, L"Favori " + std::to_wstring(i), L"https://f" + std::to_wstring(i) + L".test/", 0));
            settings.tabsPosition = BrowserSettings::TabsPosition::Side; ApplyLayout(); BookmarksChanged(); Relayout(); sideTip.HideNow(); chromeTip.HideNow();
            const RECT start = Win(window);
            auto heightTo = [&](float dip, bool pump) { RECT c{}; GetClientRect(window, &c); const RECT w = Win(window); const int extra = (w.bottom - w.top) - c.bottom;
                SetWindowPos(window, nullptr, 0, 0, w.right - w.left, Px(dip) + extra, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE); if (pump) Relayout(); };
            heightTo(738, true);
            Expect(chrome.side.foldRows == 2 && !chrome.side.toggleOpens && !chrome.side.line.Empty(), "18: a tall window: 2 rows of tiles, the line (" + std::to_string(chrome.bandItems.size()) + " bookmarks)");
            // Unfolded, then the window short: it folds by itself, and does not unfold again by itself.
            Command(Row); Pump(50); Expect(chrome.sidebarGridOpen, "18: « Tous les favoris » unfolds in place in a tall window");
            heightTo(380, true); Expect(chrome.side.foldRows == 1 && !chrome.sidebarGridOpen && chrome.side.toggleOpens, "18: 380 high: 1 row, the grid folded by itself");
            heightTo(738, true); Expect(chrome.side.foldRows == 2 && !chrome.sidebarGridOpen, "18: tall again: 2 rows, not unfolded by itself");
            // The fold: what leaves fades out in 80 ms, the list glides up from where it was shown (.22 s), nothing jumps.
            motion.SetReducedMotion(false); chrome.SetTabsReducedMotion(false);
            {   const float tallTop = chrome.side.tabsView.top; heightTo(380, false); const auto now = NativeChrome::Motion::Now();
                const float shown = chrome.side.tabsView.top + chrome.gridFold.listShift.Value(now);
                Expect(chrome.gridFold.active && chrome.gridFold.from.grid.tiles.size() == 10 && chrome.gridFold.keep == 5, "18: a row leaving: its 5 tiles kept to fade out");
                Expect(std::fabs(shown - tallTop) < 1.5f && chrome.GridFoldOut(now) > .8f, "18: the list shown where it was the frame before (" + std::to_string(shown) + " / " + std::to_string(tallTop) + ")");
                Pump(60); { const auto t = NativeChrome::Motion::Now(); const float mid = chrome.side.tabsView.top + chrome.gridFold.listShift.Value(t);
                    Expect(mid < tallTop - .5f && mid > chrome.side.tabsView.top + .5f && chrome.GridFoldOut(t) < .5f, "18: 60 ms in: the list on its way up, the row mostly faded (" + std::to_string(mid) + ")"); }
                Pump(400); Expect(!chrome.GridFoldMoving(NativeChrome::Motion::Now()) && std::fabs(chrome.gridFold.listShift.Value(NativeChrome::Motion::Now())) < .05f, "18: settled after the rows' spring"); }
            // Back up 8 DIP above the threshold only (hysteresis), the row fading in over 120 ms, the list gliding down.
            heightTo(418, true); Expect(chrome.side.foldRows == 1, "18: 418 (above 414, under 422): still 1 row");
            {   const float shortTop = chrome.side.tabsView.top; heightTo(424, false); const auto now = NativeChrome::Motion::Now();
                Expect(chrome.side.foldRows == 2 && chrome.gridFold.freshFrom == 5 && chrome.GridFoldIn(now) < .3f, "18: 424: the second row back, fading in");
                Expect(std::fabs(chrome.side.tabsView.top + chrome.gridFold.listShift.Value(now) - shortTop) < 1.5f, "18: the list starts from where it was shown");
                Pump(450); }
            // Interrupted half way: from where it is shown, never a jump.
            {   heightTo(380, false); Pump(70); const auto t0 = NativeChrome::Motion::Now(); const float at = chrome.side.tabsView.top + chrome.gridFold.listShift.Value(t0);
                heightTo(430, false); const auto t1 = NativeChrome::Motion::Now(); const float from = chrome.side.tabsView.top + chrome.gridFold.listShift.Value(t1);
                Expect(std::fabs(from - at) < 3.f, "18: turned back half way: the list goes on from where it was (" + std::to_string(at) + " -> " + std::to_string(from) + ")"); Pump(450); }
            // The popover from the row (under 2 rows): open, its motion, keyboard, Échap, a click elsewhere.
            heightTo(380, true);
            {   const auto row = chrome.side.gridToggle; Command(Row); const auto now = NativeChrome::Motion::Now();
                Expect(chrome.sidebarPopover && !chrome.sidePop.box.Empty() && std::fabs(chrome.sidePop.box.left - (chrome.side.column + 4)) < .01f && (std::fabs(chrome.sidePop.box.top - row.top) < .01f || std::fabs(chrome.sidePop.box.bottom - (chrome.height - 4)) < .01f) && chrome.sidePop.box.bottom <= chrome.height - 4 + .01f, "18: « Tous les favoris » opens the popover, 4 right of the column, its top on the row's or kept 4 from the window's edge");
                Expect(chrome.SidePopMoving(now) && chrome.sidePopShow.Value(now) < .5f, "18: the popover appears on its spring (opacity, 4 DIP)");
                Pump(300); Expect(!chrome.SidePopMoving(NativeChrome::Motion::Now()) && chrome.sidePopShow.Value(NativeChrome::Motion::Now()) > .99f, "18: settled after .18 s");
                Command(Row); Expect(!chrome.sidebarPopover && !chrome.PopoverOnScreen().Empty(), "18: the row again: it closes, fading out");
                Pump(200); Expect(chrome.PopoverOnScreen().Empty(), "18: gone after its 100 ms fade (the page's hole too)"); }
            {   keyboardModality = true; keyboardFocus = Row; Command(Row); Pump(30);
                Expect(chrome.sidebarPopover && keyboardFocus == NativeChrome::BookmarkBase, "18: Entrée on the row: the popover, the focus on its first tile");
                SendMessageW(window, WM_KEYDOWN, VK_ESCAPE, 0); Pump(30);
                Expect(!chrome.sidebarPopover && keyboardFocus == Row, "18: Échap: closed, the focus back on the row"); Pump(200); keyboardFocus = 0; keyboardModality = false; }
            {   Command(Row); Pump(250); const float x = chrome.side.column / 2, y = chrome.side.tabsView.bottom - 4;
                SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(Px(x), Px(y))); SendMessageW(window, WM_LBUTTONUP, 0, MAKELPARAM(Px(x), Px(y))); Pump(200);
                Expect(!chrome.sidebarPopover, "18: a click elsewhere closes it"); }
            // Reduced motion: no glide, 100 ms fades.
            motion.SetReducedMotion(true); chrome.SetTabsReducedMotion(true);
            {   heightTo(738, true); heightTo(380, false); const auto now = NativeChrome::Motion::Now();
                Expect(std::fabs(chrome.gridFold.listShift.Value(now)) < .01f && chrome.gridFold.active && std::fabs(chrome.gridFold.outMs - 100) < .01f, "18: reduced motion: the list in place at once, a 100 ms fade");
                Command(Row); Expect(chrome.sidebarPopover && chrome.SidePopMoving(NativeChrome::Motion::Now()), "18: reduced motion: the popover fades in"); Pump(200); Command(Row); Pump(200); }
            SetWindowPos(window, nullptr, 0, 0, start.right - start.left, start.bottom - start.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE); Relayout();
            for (auto id : added) bookmarks.Remove(id); BookmarksChanged();
            settings.tabsPosition = BrowserSettings::TabsPosition::Compact; ApplyLayout(); Relayout();
        }
        pages.pop_back(); settings.tabsPosition = BrowserSettings::TabsPosition::Top; ApplyLayout(); Relayout();
    }
    // ---- 8. Side Mode Focus: the toolbar menus opened by their shortcut come from the column (owner, 2026-11-26: Ctrl+J
    //      opened the Downloads menu top-right) ----
    {   CreateAudioPanel();
        auto hideColumn = [] { CloseAll(); keyboardFocus = 0; editing = false; SideFocusReset(); Relayout(); };
        for (auto layout : {BrowserSettings::TabsPosition::Compact, BrowserSettings::TabsPosition::Side}) {
            settings.tabsPosition = layout; settings.focusMode = true; ApplyLayout(); Relayout(); hideColumn();
            const std::string name = layout == BrowserSettings::TabsPosition::Compact ? "Focus compact" : "Focus complete";
            const RECT c = ClientScreen(); const LONG middle = (c.left + c.right) / 2;
            Expect(chrome.sideHidden && !sideReveal.open && !sideLive, name + ": the column hidden");
            // Téléchargements: Ctrl+J, as the page's accelerator handler sends it (Key, then the Shortcut message)
            { BYTE state[256]{}; state[VK_CONTROL] = 0x80; SetKeyboardState(state); const int cmd = Key('J'); state[VK_CONTROL] = 0; SetKeyboardState(state);
              Expect(cmd == 'D', name + ", Ctrl+J: the browser's Downloads command (not left to the engine's flyout)"); keyboardModality = true; Command(cmd); }
            Pump(300);
            Expect(downloadPanel.Visible() && sideReveal.open && sideLive, name + ", Ctrl+J: the column back at rest, the Downloads menu open");
            {   POINT at{}; const bool column = ColumnPopoverAt('D', NativeChrome::Downloads::Panel::anchorGap, at); const RECT p = Win(downloadPanel.Window());
                Expect(column && p.left == at.x && p.bottom == at.y, name + ", Ctrl+J: the menu hangs from the column's Downloads button " + Text(p));
                Expect(p.right < middle && p.top > c.top + Px(60), name + ", Ctrl+J: on the panel's side, not top-right " + Text(p)); }
            SideFocusEvaluate(); Pump(100);
            Expect(sideReveal.open, name + ", Ctrl+J: the column stays while the menu is open");
            downloadPanel.Hide(false); SyncLatch(); keyboardFocus = 0; Pump(100); SideFocusEvaluate(); Pump(500);
            Expect(!sideReveal.open, name + ", Ctrl+J: the menu closed and the pointer away, the column leaves");
            ShowDownloads(); Pump(300); ShowDownloadDrawer(); Pump(900);
            CheckDocked(name + ", Ctrl+J then « Voir tout »", downloadDrawer.Window(), NativeChrome::Downloads::DrawerLayout::width, true);
            hideColumn();
            // Son (its shortcut / F6 then Entrée on the button)
            chrome.audioShown = true; Relayout(); hideColumn(); chrome.audioShown = true; Relayout();
            ShowAudio(true); Pump(300);
            {   const RECT a = Win(audioPanel.Window());
                Expect(audioPanel.Visible() && sideReveal.open && chrome.latched == 'V', name + ", Son by the keyboard: the column back, the menu open (it did not open at all)");
                Expect(a.right < middle, name + ", Son: on the panel's side " + Text(a)); }
            SideFocusEvaluate(); Pump(100); Expect(sideReveal.open, name + ", Son: the column stays while the menu is open");
            audioPanel.Close(false); Pump(300); chrome.audioShown = false; hideColumn();
            // The profile menu (Ctrl+Maj+M): anchored at the column's profile button
            {   const RECT pr = ProfileButtonScreen(); RECT reg{}; for (auto& r : chrome.regions) if (r.id == 900) { reg = ChromePx(r.rect); MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(&reg), 2); }
                Expect(sideReveal.open && EqualRect(&pr, &reg) && pr.left < c.left + Px(chrome.side.column), name + ", profile menu: the column back, anchored at its profile button " + Text(pr)); }
            hideColumn();
            // The star (Ctrl+D): the bookmark popover on the panel's side (complete: from the column's star, the column back)
            keyboardModality = true; Command('K'); Pump(400);
            {   RECT bp{}; GetWindowRect(bookmarkPopover.Window(), &bp);
                Expect(bookmarkPopover.Visible() && bp.right < middle && sideReveal.open, name + ", Ctrl+D: the column back, the bookmark popover on the panel's side " + Text(bp));
                if (layout == BrowserSettings::TabsPosition::Compact) Expect(bp.top >= c.top && bp.left >= c.left + Px(chrome.SideColumn().column), name + ", Ctrl+D: inside the window, beside the column (compact: no star; it went above the window) " + Text(bp));
                else { RECT k{}; for (auto& r : chrome.regions) if (r.id == 'K') { k = ChromePx(r.rect); MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(&k), 2); }
                       Expect(k.right > k.left && bp.top > k.bottom, name + ", Ctrl+D: under the column's star, as outside Focus " + Text(bp)); } }
            bookmarkPopover.Hide(); Pump(200); for (auto id : bookmarks.Matching(pages[current]->uri)) bookmarks.Remove(id); BookmarksChanged(); hideColumn();
            // Historique / Réglages by the keyboard (drawers, rule 2): the column back with them
            ShowHistory(true); Pump(600); Expect(sideReveal.open && historyDrawer.Open(), name + ", Ctrl+H: the column back with the drawer"); hideColumn();
            ShowSettings(); Pump(600); Expect(sideReveal.open && settingsDrawer.Open(), name + ", Réglages: the column back with the drawer"); hideColumn();
        }
        // The top bar's Focus is unchanged: its floating panel, the menu under it on the right.
        settings.tabsPosition = BrowserSettings::TabsPosition::Top; ApplyLayout(); Relayout();
        Expect(chrome.floating, "top bar Focus on");
        ShowDownloads(); Pump(300);
        {   const RECT p = Win(downloadPanel.Window()), c = ClientScreen(); Expect(downloadPanel.Visible() && p.right > (c.left + c.right) / 2, "top bar Focus, Ctrl+J: the menu on the right, as before " + Text(p)); }
        CloseAll(); settings.focusMode = false; Relayout();
    }
    // ---- 9. Ctrl+J written where Ctrl+H is (Designer, 2026-11-26: board 04's format, name then the key) ----
    for (auto locale : {I18n::Locale::Fr, I18n::Locale::En}) {
        I18n::SetForProcess(locale); const bool fr = locale == I18n::Locale::Fr; const std::string lang = fr ? "FR" : "EN";
        const auto tip = TipContent(TR(chrome_tip_downloads)), history = TipContent(TR(chrome_tip_history));
        Expect(tip.label == (fr ? L"Téléchargements" : L"Downloads") && tip.shortcut == L"Ctrl+J" && history.shortcut == L"Ctrl+H",
               lang + ": the Downloads tooltip is its name then the « Ctrl+J » key, as Historique's « Ctrl+H »");
        const auto label = AccessibleButton('D');
        Expect(label.name == (fr ? L"Téléchargements" : L"Downloads") && label.accelerator == L"Ctrl+J", lang + ": its accessible name stays the bare name, Ctrl+J as its accelerator");
        const NativeChrome::ShortcutsPanel::Shortcut* h = nullptr; const NativeChrome::ShortcutsPanel::Shortcut* next = nullptr;
        for (const auto& s : NativeChrome::ShortcutsPanel::Sections()) for (size_t i = 0; i < s.rows.size(); ++i) if (std::wstring(s.rows[i].label) == TR(history_title)) { h = &s.rows[i]; next = i + 1 < s.rows.size() ? &s.rows[i + 1] : nullptr; }
        Expect(h && next && std::wstring(next->label) == (fr ? L"Téléchargements" : L"Downloads") && next->keys.size() == 2 && std::wstring(next->keys[0]) == L"Ctrl" && std::wstring(next->keys[1]) == L"J",
               lang + ": Ctrl+/ panel: « " + (fr ? std::string("Téléchargements") : std::string("Downloads")) + " » Ctrl J right after « Historique » Ctrl H");
        // The tooltip as drawn (offscreen, the desktop's DPI): evidence for the Designer.
        RECT target{100, 100, 132, 132}; chromeTip.Show(tip, target);
        Expect(chromeTip.RenderForTest(base, (out + (fr ? L"\\tip-downloads-fr.png" : L"\\tip-downloads-en.png")).c_str(), GetDpiForWindow(window)), lang + ": the Downloads tooltip rendered");
        chromeTip.HideNow();
    }
    I18n::SetForProcess(I18n::Locale::Fr);
    // ---- 10. Ticket 251: Échap and the Downloads popover open at hover; a drag Windows refuses ----
    {   CloseAll(); SetForegroundWindow(window); SetFocus(window); const HWND focus = GetFocus();
        ShowDownloads(true); Expect(downloadPanel.AtHover() && GetFocus() == focus, "at hover: the Downloads popover open, the keyboard where it was");
        const bool other = IconHoverEscape('A', false), first = IconHoverEscape(VK_ESCAPE, false), held = IconHoverEscape(VK_ESCAPE, true); Pump(100);
        Expect(!other && first && held && !downloadPanel.Visible() && GetFocus() == focus, "at hover: one Échap closes the popover, nobody else reads it, the keyboard stays where it was");
        Expect(IconHoverEscape(VK_ESCAPE, true) && !IconHoverEscape(VK_ESCAPE, false) && !IconHoverEscape(VK_ESCAPE, true), "closed: still taken while held down, then Échap is left to what it did before");
        ShowDownloads(); Pump(100); Expect(downloadPanel.Visible() && !downloadPanel.AtHover() && !IconHoverEscape(VK_ESCAPE, false), "opened by a click: its own Échap, as before"); downloadPanel.Hide(false); Pump(100);

        Expect(contextToast.Create(instance, window, base, [] {}), "the toasts created");
        DL::Item file; file.id = 9251; file.state = DL::State::Completed; file.path = out + L"\\never there 251.pdf"; downloads.insert(downloads.begin(), file);
        for (auto locale : {I18n::Locale::En, I18n::Locale::Fr}) {
            I18n::SetForProcess(locale); const bool fr = locale == I18n::Locale::Fr; const std::string lang = fr ? "FR" : "EN";
            DownloadDragRefused(file.id, file.path, HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED)); Pump(300); const auto spec = contextToast.Current();
            Expect(contextToast.Visible(L"DownloadDragRefusedToast") && spec.error && spec.message == (fr ? L"Glisser impossible" : L"Couldn\u2019t drag the file") && spec.action == (fr ? L"Afficher dans le dossier" : L"Show in folder"),
                   lang + ": a refused drag: the failure's toast (an alert for a screen reader) with « Show in folder »");
            Expect(!spec.detail.empty() && spec.detail == NativeChrome::FileDrag::Reason(HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED), fr ? MAKELANGID(LANG_FRENCH, SUBLANG_FRENCH) : MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US))
                   && spec.help.find(L"never there 251.pdf") != std::wstring::npos && spec.help.find(spec.detail) != std::wstring::npos, lang + ": it gives Windows' reason, and the file's name and what to do to a screen reader");
            Expect(contextToast.Showing(L"DownloadDragRefusedToast")->RenderForTest(base, (out + (fr ? L"\\drag-refused-fr.png" : L"\\drag-refused-en.png")).c_str(), 96), lang + ": rendered");
            {   // « Access is denied », as Windows says it in each language (this Windows may not have the French words): whole.
                auto real = spec; real.detail = fr ? L"Acc\u00e8s refus\u00e9." : L"Access is denied."; contextToast.Show(real, PageScreenRect(), [](bool) {}); Pump(300);
                auto* card = contextToast.Showing(L"DownloadDragRefusedToast");
                Expect(card && !card->CutForTest() && !card->TitleCutForTest() && (card->WideForTest() || card->DetailWidthForTest() <= card->StatusLaneWidthForTest() + .5f), lang + ": the title and Windows' reason fit whole, nothing cut");
                Expect(card && card->RenderForTest(base, (out + (fr ? L"\\drag-refused-real-fr.png" : L"\\drag-refused-real-en.png")).c_str(), 96), lang + ": rendered with Windows' own sentence"); }
            Expect(DownloadDragRefusedSpec(file.path, E_FAIL).detail == (fr ? L"Windows n\u2019a pas donn\u00e9 la raison." : L"Windows didn\u2019t say why."), lang + ": no reason from Windows: said so"); }
        DownloadDragRefused(file.id, file.path, HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED)); Pump(300);
        // Its button, as a screen reader presses it (ContextToast's Invoke), on a file that went meanwhile: said, its row too.
        SendMessageW(contextToast.WindowOf(L"DownloadDragRefusedToast"), WM_APP + 1, NativeChrome::ContextToast::Toast::ActionHit, 0); Pump(400);
        Expect(contextToast.Current().message == L"Fichier supprim\u00e9" && !contextToast.Current().detail.empty() && contextToast.Current().action.empty() && FindDownload(file.id)->missing, "« Afficher dans le dossier », the file gone meanwhile: said with what to do, its row too");
        contextToast.HideNow(); downloads.erase(downloads.begin()); DownloadsChanged(); CloseAll(); }
    // ---- 11. Ticket 252: the History icon's small window, at the Downloads one's place, one at a time ----
    {   CloseAll(); const bool wasFocus = settings.focusMode; settings.focusMode = false; const std::int64_t at = NativeChrome::DownloadsUI::UnixNowMs();
        history.Clear(); for (int i = 0; i < 6; ++i) history.Record(L"https://page" + std::to_wstring(i) + L".example/", L"Page " + std::to_wstring(i), at - (6 - i) * 60000LL);
        for (auto layout : {BrowserSettings::TabsPosition::Top, BrowserSettings::TabsPosition::Side, BrowserSettings::TabsPosition::Compact}) {
            const std::string name = layout == BrowserSettings::TabsPosition::Top ? "top bar" : layout == BrowserSettings::TabsPosition::Side ? "side column" : "compact column";
            settings.tabsPosition = layout; ApplyLayout(); Relayout(); Pump(400); SetForegroundWindow(window); SetFocus(window); const HWND focus = GetFocus();
            ShowDownloads(true); Pump(60); const RECT d = Win(downloadPanel.Window()); Expect(downloadPanel.AtHover(), name + ": Downloads open at hover");
            ShowLatestPages(true); const RECT y = historyPopover.PlaceForTest(), carried = Win(historyPopover.Window());
            Expect(historyPopover.AtHover() && !downloadPanel.Visible() && !IsWindowVisible(downloadPanel.Window()) && chrome.latched == 'Y' && GetFocus() == focus, name + ": the History one in its place, one window at a time, the keyboard where it was");
            Expect(y.right - y.left == Px(268) && y.bottom - y.top == Px(240) && carried.left <= y.left && carried.top <= y.top && carried.right >= y.right && carried.bottom >= y.bottom, name + ": 268 x 240, all of it in the window " + Text(y));
            if (layout == BrowserSettings::TabsPosition::Top) Expect(y.right == d.right && y.top == d.top, name + ": exactly where the Downloads one is " + Text(d));
            else if (chrome.SideColumn().mode == NativeChrome::Sidebar::Mode::Complete) Expect(y.left == d.left && y.bottom == d.bottom, name + ": exactly where the Downloads one is " + Text(d));
            else { const RECT icon = RegionScreen('Y'); Expect(y.left == d.left && y.bottom == icon.bottom && d.bottom - y.bottom == RegionScreen('D').bottom - icon.bottom, name + ": level with its own icon's bottom (" + std::to_string(d.bottom - y.bottom) + " px higher)"); }
            ShowDownloads(true); Expect(downloadPanel.AtHover() && !historyPopover.Visible() && !IsWindowVisible(historyPopover.Window()) && chrome.latched == 'D', name + ": and back");
            { const RECT back = downloadPanel.PlaceForTest(); Expect(EqualRect(&back, &d) != FALSE, name + ": Downloads where it was"); }
            ShowLatestPages(true); Pump(60); const bool taken = IconHoverEscape(VK_ESCAPE, false); Pump(100);
            Expect(taken && !historyPopover.Visible() && chrome.latched == 0 && GetFocus() == focus, name + ": one \u00c9chap closes it, the keyboard stays"); (void)IconHoverEscape('A', false);
        }
        settings.tabsPosition = BrowserSettings::TabsPosition::Top; ApplyLayout(); Relayout(); Pump(300);
        // The icon, Ctrl+H, « Voir tout »
        ShowLatestPages(true); Command('Y'); Pump(60); Expect(historyPopover.Visible() && !historyPopover.AtHover() && !historyDrawer.Visible(), "a click on the icon of the window open at hover: it stays open"); historyPopover.Hide(false); Pump(60);
        Command('Y'); Pump(60); Expect(historyPopover.Visible() && !historyPopover.AtHover() && chrome.latched == 'Y', "a click on the icon alone: the small window"); Command('Y'); Pump(60); Expect(!historyPopover.Visible() && chrome.latched == 0, "a second one closes it");
        BYTE keys[256]{}; GetKeyboardState(keys); keys[VK_CONTROL] = 0x80; SetKeyboardState(keys); const int ctrlH = Key('H'); keys[VK_CONTROL] = 0; SetKeyboardState(keys);
        Expect(ctrlH == HistoryCommand, "Ctrl+H: the full history's command"); Command(ctrlH); Pump(300); Expect(historyDrawer.Open() && !historyPopover.Visible() && chrome.latched == 'Y', "Ctrl+H: the full history, as before");
        Command('Y'); Pump(500); Expect(!historyDrawer.Open() && !historyPopover.Visible(), "the icon closes the full history");
        ShowLatestPages(false); Pump(60); historyPopover.KeyForTest(VK_UP); historyPopover.KeyForTest(VK_RETURN); Pump(300); Expect(historyDrawer.Open() && !historyPopover.Visible(), "« Voir tout »: the full history, the small window gone"); CloseAll();
        // « x » and its « Annuler »; a page visited meanwhile
        ShowLatestPages(false); Pump(60); auto pagesShown = [] { std::vector<std::wstring> out; for (const auto& p : historyPopover.PiecesForTest()) if (p.kind == NativeChrome::HistoryUI::PieceKind::Page && !p.leaving) out.push_back(p.entry.title); return out; };
        Expect(pagesShown() == std::vector<std::wstring>({L"Page 5", L"Page 4", L"Page 3", L"Page 2"}), "the four latest pages, newest on top");
        historyPopover.KeyForTest(VK_DOWN); historyPopover.KeyForTest(VK_DELETE); Pump(60); Expect(pagesShown() == std::vector<std::wstring>({L"Page 4", L"Page 3", L"Page 2", L"Page 1"}) && history.Items().size() == 5, "« x »: gone from the history, the next page comes");
        Expect(contextToast.Visible(L"HistoryUndoToast") && contextToast.Current().action == TR(common_undo), "« Annuler » offered, as in the full history");
        history.Record(L"https://page9.example/", L"Page 9", at); HistoryChanged(); Expect(!pagesShown().empty() && pagesShown()[0] == L"Page 9", "a page visited meanwhile comes on top"); historyPopover.Hide(false); contextToast.HideNow(); Pump(60);
        history.Clear(); ShowLatestPages(true); Pump(60); { const RECT e = Win(historyPopover.Window()); Expect(pagesShown().empty() && e.bottom - e.top == Px(64), "no page yet: the empty window"); }
        settings.focusMode = wasFocus; CloseAll(); }
    // ---- 6. Morph rule of « Voir tout » (pure) ----
    {   namespace DU = NativeChrome::DownloadsUI;
        Expect(DU::MorphFits({6, 0, 274, 300}, 274), "the top bar's popover over the drawer's window: it morphs");
        Expect(DU::MorphFits({8, 500, 276, 700}, 274), "the compact column's popover beside the left dock (2 px over): it morphs");
        Expect(!DU::MorphFits({-240, 400, 28, 700}, 274), "the complete column's popover over the column: the drawer slides in");
        Expect(!DU::MorphFits({900, 0, 1168, 300}, 274) && !DU::MorphFits({0, 0, 0, 0}, 274), "a popover elsewhere (side Focus's top-right one) or none: no morph");
    }
    std::printf("%s: %d checks, %d failures\n", failures ? "FAIL" : "PASS", checks, failures);
    std::fflush(stdout); TerminateProcess(GetCurrentProcess(), failures ? 1 : 0); return failures ? 1 : 0;
}
