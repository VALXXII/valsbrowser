// Section 6 (jump audit, banner and mode transitions): the mode's entry and exit frame by frame (the band and the page
// glued, one clock, no snap, one render per frame), the band leaving inert with its visuals kept, reduced motion's fade.
// The « Mode Annotation » banner's rectangle in the browser itself (bug of 2026-12-14: « in the compact column the
// banner is broken: wrong place, wrong size, clipped or overlapping »). src/main.cpp's window procedure, Layout, the
// side column (complete, compact, its fold, the narrow window's column over the page, Mode Focus) and the banner window
// the annotation mode shows (Ann::banner, its child layered window), in the three tab layouts. Checked in client pixels
// at the desktop's DPI (and at 96 with --dpi-unaware):
//   * at rest: over the page's width, right on top of it (its bottom = the page's top, 32 DIP high); top bar: the
//     client's width; side layouts: from the page's left edge (the column's edge, Paper « 5 · Compact · survol + bulle »)
//     to 4 DIP before the window's right edge (#127 answer 6); never over the column or any of the chrome's buttons;
//   * the column over the page (a narrow window's fold button): the banner never paints over it;
//   * the column folding / unfolding (side <-> compact, its spring) and a layout switch: the banner follows the page's
//     left edge at every frame (no jump, never over the column);
//   * Mode Focus in the side layouts: at the very top, 4 DIP from both edges (Paper 2091-0 / 20EJ-0).
// Each case also writes a schematic capture (<out>/*.png): the column, the page, the regions and the banner's
// visible part, in client pixels.
// Screen-free: a desktop of its own (CreateDesktop), never displayed. No WebView2 (a stand-in controller), no network, no
// agent (the banner window only: the mode's page script, its chat and its agents are not started), no profile.
#include "../../src/main.cpp"
#include <cstdio>

static int failures = 0, checks = 0;
static void Expect(bool ok, const std::string& what) { ++checks; std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str()); if (!ok) ++failures; }
static std::string Text(const RECT& r) { char b[80]; std::snprintf(b, sizeof b, "(%ld,%ld %ldx%ld)", r.left, r.top, r.right - r.left, r.bottom - r.top); return b; }

struct FakeController final : ICoreWebView2Controller {
    LONG refs = 1; RECT bounds{}; BOOL visible = FALSE; HWND host = nullptr;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override { if (!out) return E_POINTER; if (id == IID_IUnknown) { *out = static_cast<IUnknown*>(this); AddRef(); return S_OK; } *out = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override { const LONG n = InterlockedDecrement(&refs); if (!n) delete this; return (ULONG)n; }
    HRESULT STDMETHODCALLTYPE get_IsVisible(BOOL* v) override { if (v) *v = visible; return S_OK; }
    HRESULT STDMETHODCALLTYPE put_IsVisible(BOOL v) override { visible = v; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_Bounds(RECT* r) override { if (r) *r = bounds; return S_OK; }
    HRESULT STDMETHODCALLTYPE put_Bounds(RECT r) override { bounds = r; if (host) MoveWindow(host, r.left, r.top, r.right - r.left, r.bottom - r.top, FALSE); return S_OK; }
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
    do { while (GetTickCount64() < end && PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(5); } while (GetTickCount64() < end);
}
static void Relayout() { Layout(); Pump(); }
static std::wstring out;

// The banner window as the user sees it: its rectangle in client pixels, minus what its window region cuts away.
static HWND BannerHwnd() { return Ann::banner.Window(); }
static RECT BandClient() { RECT r{}; GetWindowRect(BannerHwnd(), &r); MapWindowPoints(nullptr, window, reinterpret_cast<POINT*>(&r), 2); return r; }
// Client pixels. The band's left end under the column over the page is painted transparent and click-through
// (Banner::SetCover): it is not part of what the user sees.
static HRGN BandVisible() {
    const RECT b = BandClient(); HRGN v = CreateRectRgn(std::min<LONG>(Ann::banner.CutForTest(), b.right - b.left), 0, b.right - b.left, b.bottom - b.top);
    HRGN w = CreateRectRgn(0, 0, 0, 0); if (GetWindowRgn(BannerHwnd(), w) != ERROR) CombineRgn(v, v, w, RGN_AND);
    DeleteObject(w); OffsetRgn(v, b.left, b.top); return v;
}
static bool BandCovers(const RECT& r) { HRGN v = BandVisible(); const bool hit = RectInRegion(v, &r) != FALSE; DeleteObject(v); return hit; }
static bool BannerShownT() { return BannerHwnd() && IsWindowVisible(BannerHwnd()) && Ann::banner.Visible(); }

static void ModeOn() {
    Ann::s.active = true; Ann::s.paused = false; chrome.annotationBand = NativeChrome::Annotations::BannerSpec::height;
    Ann::SyncChrome(); Layout(); Ann::banner.Show(Ann::CoveredBand(), true); Relayout();
}
static void ModeOff() { Ann::banner.Hide(false); Ann::s.active = false; chrome.annotationBand = 0; Ann::SyncChrome(); Relayout(); }

// What covers the window's left (client DIP): the column (or the column over the page), nothing on the top bar.
static RECT ColumnPx() {
    if (!chrome.sidebar || InFullscreen()) return {};
    if (chrome.sideHidden) return chrome.sideShown ? RECT{0, S(chrome.side.top), S(chrome.side.column + SBar::FocusSide::border), S(chrome.height)} : RECT{};
    if (chrome.sidebarOverlay) return {0, 0, S(chrome.sideOver.column + SBar::Overlay::border), S(chrome.height)};
    return {0, 0, S(chrome.sidebarColumn), S(chrome.height)};
}

// A schematic capture in client pixels: canvas, column, page, regions (outlined), the banner's visible part.
static void Capture(const std::wstring& name) {
    RECT c{}; GetClientRect(window, &c); const int w = c.right, h = c.bottom;
    BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    void* bits = nullptr; HDC dc = CreateCompatibleDC(nullptr); HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0); HGDIOBJ old = SelectObject(dc, bmp);
    auto fill = [&](RECT r, COLORREF col) { HBRUSH b = CreateSolidBrush(col); FillRect(dc, &r, b); DeleteObject(b); };
    auto frame = [&](RECT r, COLORREF col) { HBRUSH b = CreateSolidBrush(col); FrameRect(dc, &r, b); DeleteObject(b); };
    fill(c, RGB(0x17, 0x17, 0x17));
    const auto box = ContentBox(); fill({S(box.left), S(box.top), S(box.right), S(box.bottom)}, RGB(0xF4, 0xF4, 0xF2));
    const RECT col = ColumnPx(); if (!IsRectEmpty(&col)) fill(col, RGB(0x2A, 0x2A, 0x2A));   // over the page when it is the column over the page
    for (auto& r : chrome.regions) frame(ChromePx(r.rect), RGB(0x80, 0x80, 0x80));
    if (BannerShownT()) { HRGN v = BandVisible(); HBRUSH b = CreateSolidBrush(RGB(0x23, 0x3F, 0xD6)); FillRgn(dc, v, b); DeleteObject(b); DeleteObject(v); frame(BandClient(), RGB(0x5B, 0x84, 0xFF)); }
    GdiFlush();
    for (int i = 0; i < w * h; ++i) static_cast<UINT32*>(bits)[i] |= 0xFF000000u;   // opaque (GDI leaves alpha 0)
    IWICImagingFactory* wic = nullptr; IWICStream* stream = nullptr; IWICBitmapEncoder* enc = nullptr; IWICBitmapFrameEncode* f = nullptr;
    const std::wstring path = out + L"\\" + name + L".png";
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) && SUCCEEDED(wic->CreateStream(&stream)) &&
        SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) && SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) &&
        SUCCEEDED(enc->Initialize(stream, WICBitmapEncoderNoCache)) && SUCCEEDED(enc->CreateNewFrame(&f, nullptr)) && SUCCEEDED(f->Initialize(nullptr))) {
        WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA; f->SetSize(w, h); f->SetPixelFormat(&fmt);
        f->WritePixels(h, w * 4, w * h * 4, static_cast<BYTE*>(bits)); f->Commit(); enc->Commit();
    }
    if (f) f->Release(); if (enc) enc->Release(); if (stream) stream->Release(); if (wic) wic->Release();
    SelectObject(dc, old); DeleteObject(bmp); DeleteDC(dc);
}

// The banner at rest over the page: right on top of it, over its width, never over the column or a chrome button.
static void CheckAtRest(const std::string& name) {
    Expect(BannerShownT(), name + ": the banner is shown");
    const RECT b = BandClient(); RECT c{}; GetClientRect(window, &c); const auto box = ContentBox();
    RECT want{};
    if (chrome.floating) { const auto f = NativeChrome::FocusMode::Banner(chrome.ClientWidth(), chrome.annotationBand); want = {S(f.left), S(f.top), S(f.right), S(f.bottom)}; }
    else if (!chrome.sidebar) want = {0, S(box.top) - S(32), c.right, S(box.top)};
    else want = {S(box.left), S(box.top - 32), c.right - S(SBar::Zone::inset), S(box.top)};
    if (chrome.sidebar && chrome.sideHidden) want = {S(SBar::Zone::inset), 0, c.right - S(SBar::Zone::inset), S(32)};
    Expect(EqualRect(&b, &want), name + ": the banner " + Text(b) + " where it belongs " + Text(want) + " (page " + Text(RECT{S(box.left), S(box.top), S(box.right), S(box.bottom)}) + ")");
    Expect(b.bottom - b.top == S(32), name + ": 32 DIP high");
    if (chrome.sidebar && !chrome.sideHidden) Expect(b.left == S(box.left) && b.bottom == S(box.top), name + ": its left edge on the page's, its bottom on the page's top");
    const RECT col = ColumnPx();
    Expect(IsRectEmpty(&col) || !BandCovers(col), name + ": never over the column " + Text(col));
    if (chrome.sidebarOverlay) Expect(b.left + Ann::banner.CutForTest() == col.right, name + ": the band shows from the column's edge on (" + std::to_string(b.left + Ann::banner.CutForTest()) + " px), no gap, no overlap");
    else Expect(Ann::banner.CutForTest() == 0, name + ": nothing of the band cut away");
    // Its hit test: transparent under the column (the column's buttons get the clicks), its own items elsewhere.
    if (Ann::banner.CutForTest() > 0) {
        POINT under{b.left + Ann::banner.CutForTest() - 1, (b.top + b.bottom) / 2}, after{b.left + Ann::banner.CutForTest() + 1, under.y};
        ClientToScreen(window, &under); ClientToScreen(window, &after);
        const LRESULT h1 = SendMessageW(BannerHwnd(), WM_NCHITTEST, 0, MAKELPARAM(under.x, under.y)), h2 = SendMessageW(BannerHwnd(), WM_NCHITTEST, 0, MAKELPARAM(after.x, after.y));
        Expect(h1 == HTTRANSPARENT && h2 != HTTRANSPARENT, name + ": clicks under the column go through to it, not past its edge");
    }
    std::string hit;
    for (const auto& r : chrome.regions) { const RECT p = ChromePx(r.rect); if (!IsRectEmpty(&p) && BandCovers(p)) { hit = "region " + std::to_string(r.id) + " " + Text(p); break; } }
    if (!(chrome.sidebar && chrome.sideHidden)) Expect(hit.empty(), name + ": over none of the chrome's buttons" + (hit.empty() ? std::string() : " (covers " + hit + ")"));
}

// The page window's hole (src/main.cpp SidebarHoles): its left edge in client pixels, mid-height (no region: the window's left).
static int HoleEdge() {
    HWND h = pages[current]->host; RECT w{}; GetWindowRect(h, &w); MapWindowPoints(nullptr, window, reinterpret_cast<POINT*>(&w), 2);
    int edge = w.left; HRGN r = CreateRectRgn(0, 0, 0, 0);
    if (GetWindowRgn(h, r) != ERROR) { const int y = (w.bottom - w.top) / 2; int x = 0; while (x < w.right - w.left && !PtInRegion(r, x, y)) ++x; edge = w.left + x; }
    DeleteObject(r); return edge;
}
static int connects = 0, quits = 0;
static void SetLayout(BrowserSettings::TabsPosition p) { settings.tabsPosition = p; ApplyLayout(); Relayout(); }
static void Resize(int dipW) { RECT r{}; GetWindowRect(window, &r); SetWindowPos(window, nullptr, 0, 0, S(dipW), r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE); Relayout(); }

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 3) { std::fputs("usage: banner_layout_host_test <repo root> <out folder> [--dpi-unaware]\n", stderr); return 2; }
    base = argv[1]; out = argv[2]; std::filesystem::create_directories(out);
    const bool unaware = argc > 3 && std::wstring(argv[3]) == L"--dpi-unaware";
    SetProcessDpiAwarenessContext(unaware ? DPI_AWARENESS_CONTEXT_UNAWARE : DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const std::wstring deskName = L"BrowserBannerLayout" + std::to_wstring(GetCurrentProcessId());
    HDESK desk = CreateDesktopW(deskName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk || !SetThreadDesktop(desk)) { std::fprintf(stderr, "FAIL: own desktop (%lu)\n", GetLastError()); return 1; }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); instance = GetModuleHandleW(nullptr);
    dataDir = out + L"\\data"; std::filesystem::create_directories(dataDir); logFile = out + L"\\banner-layout.log"; std::filesystem::remove(logFile);
    for (auto name : NativeChrome::FontFiles) AddFontResourceExW((base + L"\\assets\\fonts\\" + name).c_str(), FR_PRIVATE, nullptr);
    paper = CreateSolidBrush(BG);
    WNDCLASSW wc{}; wc.lpfnWndProc = WndProc; wc.hInstance = instance; wc.lpszClassName = L"BannerLayoutTest"; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); RegisterClassW(&wc);
    const UINT sys = unaware ? 96 : GetDpiForSystem();
    CreateWindowW(wc.lpszClassName, L"browser", WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN,
                  MulDiv(40, sys, 96), MulDiv(40, sys, 96), MulDiv(1180, sys, 96), MulDiv(740, sys, 96), nullptr, nullptr, instance, nullptr);
    if (!window) { std::fputs("FAIL: window\n", stderr); return 1; }
    NativeUI::ConfigureFullClientFrame(window); NativeUI::RoundNatively(window);
    if (FAILED(chrome.Init(window, base))) { std::fputs("FAIL: chrome\n", stderr); return 1; }
    motion.SetReducedMotion(true); chrome.SetMotion(&motion); UpdateFont();
    CreateDownloadPanel(); CreateSettingsPanel(); CreateHistoryPanel(); CreateBookmarkSurfaces();
    auto a = std::make_shared<Tab>(); a->title = L"Boutique"; a->home = false; a->uri = L"http://localhost:5173/checkout"; a->revealed = true;
    { auto* fake = new FakeController(); fake->host = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 1, 1, window, nullptr, instance, nullptr);
      a->controller.p = fake; a->host = fake->host; }
    pages = {a}; current = 0; a->usedAt = ++useClock;
    ShowWindow(window, SW_SHOWNORMAL); Relayout();
    { NativeChrome::Annotations::BannerHooks bh; bh.exit = [] { ++quits; }; bh.escape = [] {}; bh.connect = [] { ++connects; }; bh.announce = [](const std::wstring&) {}; bh.chat = [] {}; bh.comment = [] {};
      Ann::banner.Init(instance, window, base, bh); Ann::uiReady = true; }
    std::printf("     window %s, dpi %u\n", Text(RECT{0, 0, (LONG)S(chrome.width), (LONG)S(chrome.height)}).c_str(), GetDpiForWindow(window));

    using TP = BrowserSettings::TabsPosition;
    const std::pair<TP, const char*> layouts[] = {{TP::Top, "top"}, {TP::Side, "side"}, {TP::Compact, "compact"}};
    // ---- 1. At rest, wide and narrow, in the three layouts ----
    for (int width : {1180, 700}) {
        Resize(width);
        for (auto [p, label] : layouts) {
            SetLayout(p); ModeOn();
            const std::string name = std::string(label) + (width == 1180 ? ", wide" : ", narrow");
            CheckAtRest(name); Capture(std::wstring(L"rest-") + std::wstring(label, label + strlen(label)) + (width == 1180 ? L"-wide" : L"-narrow"));
            ModeOff();
        }
    }
    // ---- 2. The narrow window's column over the page (compact's fold button) ----
    for (auto [p, label] : {layouts[1], layouts[2]}) {
        Resize(700); SetLayout(p); ModeOn();
        const std::string name = std::string("narrow ") + label + ", the column over the page";
        ToggleSidebar(); Pump();
        Expect(chrome.sidebarOverlay, name + ": open");
        Capture(std::wstring(L"overlay-") + std::wstring(label, label + strlen(label)));
        CheckAtRest(name);
        ToggleSidebar(); Pump(); Expect(!chrome.sidebarOverlay, name + ": closed again"); CheckAtRest(name + ", closed");
        ModeOff();
    }
    // ---- 2c. Lead's review 1: the column over the page opens and closes AT ONCE (sidebarHover.Open / Close then one
    //      Layout: no slide); at every frame from the toggle on, the band's cut edge == the page window's hole edge ==
    //      the column's edge (open), and nothing cut, no hole (closed). With and without reduced motion.
    for (bool reduced : {true, false}) {
        motion.SetReducedMotion(reduced); Resize(700); SetLayout(TP::Compact); ModeOn();
        const std::string rm = reduced ? " (reduced motion)" : " (full motion)";
        for (bool open : {true, false}) {
            ToggleSidebar();   // the fold button in a narrow window
            int frames = 0, wrong = 0; std::string first;
            for (int f = 0; f <= 25; ++f) {
                if (f) Pump(16);
                ++frames; const RECT b = BandClient(); const int cutEdge = b.left + Ann::banner.CutForTest(), hole = HoleEdge(); const RECT col = ColumnPx();
                const bool ok = chrome.sidebarOverlay == open && (open ? cutEdge == hole && hole == col.right && Ann::banner.CutForTest() > 0
                                                                       : Ann::banner.CutForTest() == 0 && hole == pages[current]->placed.left && col.right <= b.left);
                if (!ok && !wrong++) first = "frame " + std::to_string(f) + ": band cut edge " + std::to_string(cutEdge) + ", page hole edge " + std::to_string(hole) + ", column edge " + std::to_string(col.right);
                if (f == 0) std::printf("     %s frame 0: band %s cut %d, page hole edge %d, column edge %ld\n", open ? "open" : "close", Text(b).c_str(), Ann::banner.CutForTest(), hole, col.right);
            }
            Expect(wrong == 0, std::string(open ? "column over the page opening" : "column over the page closing") + rm + ": from the toggle's own frame on, band cut edge == page hole edge == column edge at every frame (" + std::to_string(frames) + " frames" + (first.empty() ? std::string() : ", first wrong: " + first) + ")");
        }
        ModeOff();
    }
    motion.SetReducedMotion(true);
    // ---- 2d. Lead's review 2: at the narrowest window (560 DIP, Réglages' minimum), the reminder and the chat switch
    //      shown: what lies under the cut is not reachable (keyboard, screen reader, mouse, a press under way).
    for (auto locale : {I18n::Locale::Fr, I18n::Locale::En}) {
        I18n::SetForProcess(locale); const std::string lang = locale == I18n::Locale::Fr ? "FR" : "EN";
        Resize(561); Resize(560); SetLayout(TP::Compact); ModeOn();
        Ann::banner.SetReminder(true, false); Ann::banner.SetChat(true, false); Relayout();
        const float k = GetDpiForWindow(window) / 96.f;
        // A press on the reminder before the column opens over it: released after, it must not connect.
        auto l = Ann::banner.LayoutForTest();
        auto send = [&](UINT msg, float xDip, float yDip) { SendMessageW(BannerHwnd(), msg, msg == WM_LBUTTONDOWN ? MK_LBUTTON : 0, MAKELPARAM(int(xDip * k), int(yDip * k))); };
        const float rx = (l.remind.left + l.remind.right) / 2, ry = (l.remind.top + l.remind.bottom) / 2;
        send(WM_MOUSEMOVE, rx, ry); send(WM_LBUTTONDOWN, rx, ry);
        ToggleSidebar(); Pump();
        Expect(chrome.sidebarOverlay, lang + " narrowest: the column over the page open");
        l = Ann::banner.LayoutForTest(); const int cut = Ann::banner.CutForTest(); const float cutDip = cut / k;
        auto under = [&](const D2D1_RECT_F& r) { return r.right > r.left && r.left * k < cut; };
        auto row = [&](const char* what, const D2D1_RECT_F& r) { std::printf("     %s narrowest (band %.0f DIP, cut %.1f DIP): %-16s %6.1f .. %6.1f  %s\n", lang.c_str(), (BandClient().right - BandClient().left) / k, cutDip, what, r.left, r.right, r.right <= cutDip ? "under the column" : under(r) ? "partly under the column" : "visible"); };
        row("mark", l.logo); row("Mode Annotation", l.label); row("BETA", l.beta); row("reminder", l.remind); row("switch", l.sw); row("Quitter", l.quit);
        send(WM_LBUTTONUP, rx, ry);
        Expect(connects == 0, lang + " narrowest: a press on the reminder, the column opened over it, released: nothing happens");
        const auto nodes = Ann::banner.NodesForTest();
        auto has = [&](const wchar_t* id) { for (auto& n : nodes) if (n.automationId == id) return true; return false; };
        Expect(has(L"AnnotationConnectReminder") == !under(l.remind), lang + " narrowest: the reminder " + (under(l.remind) ? "not announced (under the column)" : "announced (visible)"));
        Expect(has(L"AnnotationLayoutComment") == !under(l.sw) && has(L"AnnotationAskAgent") == !under(l.sw), lang + " narrowest: the chat switch " + (under(l.sw) ? "not announced" : "announced (visible)"));
        std::vector<int> stops; for (int i = 0; i < 8; ++i) { Ann::banner.KeyForTest(VK_TAB); stops.push_back(Ann::banner.FocusItemForTest()); }
        bool tabOk = true; for (int it : stops) if ((it == NativeChrome::Annotations::BannerRemind && under(l.remind)) || ((it == NativeChrome::Annotations::BannerChat || it == NativeChrome::Annotations::BannerComment) && under(l.sw))) tabOk = false;
        std::string order; for (int it : stops) order += std::to_string(it) + " ";
        Expect(tabOk, lang + " narrowest: Tab never stops under the column (stops: " + order + ")");
        if (under(l.remind) && l.remind.right > cutDip + 2) {   // what still shows of it: inert
            const float vx = std::max(cutDip + 2, l.remind.left + 2);
            send(WM_MOUSEMOVE, vx, ry); send(WM_LBUTTONDOWN, vx, ry); send(WM_LBUTTONUP, vx, ry);
            Expect(connects == 0, lang + " narrowest: a click on what shows of the half-covered reminder does nothing");
        }
        Ann::banner.KeyForTest(VK_RETURN);   // the keyboard's item (never a covered one): Quitter at worst
        ToggleSidebar(); Pump();
        const auto back = Ann::banner.NodesForTest(); bool remindBack = false; for (auto& n : back) remindBack = remindBack || n.automationId == L"AnnotationConnectReminder";
        Expect(!chrome.sidebarOverlay && Ann::banner.CutForTest() == 0 && remindBack, lang + " narrowest: the column closed, the reminder announced again");
        bool reached = false; for (int i = 0; i < 6; ++i) { Ann::banner.KeyForTest(VK_TAB); reached = reached || Ann::banner.FocusItemForTest() == NativeChrome::Annotations::BannerRemind; }
        Expect(reached, lang + " narrowest: the column closed, Tab reaches the reminder again");
        Ann::banner.SetReminder(false, false); Ann::banner.SetChat(false, false); ModeOff(); connects = 0; quits = 0;
    }
    I18n::SetForProcess(I18n::Locale::Fr);
    Resize(1180);
    // ---- 2b. The compact column's « » » popover (all the bookmarks, over the page): the band never over it ----
    {   for (int i = 0; i < 9; ++i) bookmarks.Add(BM::BarRoot, 0, L"Favori " + std::to_wstring(i), L"https://f" + std::to_wstring(i) + L".test/", 0);
        BookmarksChanged(); SetLayout(TP::Compact); ModeOn(); SidebarPopover(true); Relayout();
        if (chrome.sidebarPopover && !chrome.sidePop.box.Empty()) {
            const RECT pop = ChromePx(chrome.R(chrome.sidePop.box));
            Expect(!BandCovers(pop), "compact « » » popover " + Text(pop) + ": the band never over it"); Capture(L"compact-popover");
        } else Expect(false, "compact « » » popover: open");
        SidebarPopover(false); ModeOff();
    }
    // ---- 3. The column folding / unfolding (its spring) with the mode on: the banner follows at every frame ----
    {   motion.SetReducedMotion(false);
        SetLayout(TP::Side); ModeOn();
        for (int pass = 0; pass < 2; ++pass) {
            const std::string name = pass == 0 ? "fold side -> compact" : "unfold compact -> side";
            ToggleSidebar();
            int frames = 0, off = 0, overColumn = 0; std::string first;
            const ULONGLONG end = GetTickCount64() + 1500;
            while (GetTickCount64() < end) {
                Pump(16); ++frames; const RECT b = BandClient(); const RECT pg = pages[current]->placed; const RECT col = ColumnPx();
                if (b.left != pg.left || b.bottom != pg.top) { if (!off++) first = "frame " + std::to_string(frames) + ": banner " + Text(b) + ", page window " + Text(pg); }
                // never over the column, as the page window it sits on (the chrome is drawn after a Layout: the column
                // of that Layout ends at the page's left edge)
                if (pg.left > col.left && BandCovers(RECT{col.left, col.top, pg.left, col.bottom})) ++overColumn;
                if (frames == 6) Capture(pass == 0 ? L"fold-mid" : L"unfold-mid");
            }
            Expect(off == 0, name + ": the banner right on top of the page window, on its left edge, at every frame (" + std::to_string(frames) + " frames" + (first.empty() ? std::string() : ", first off: " + first) + ")");
            Expect(overColumn == 0, name + ": never over the column (" + std::to_string(overColumn) + " frames over it)");
            CheckAtRest(name + ", landed");
        }
        ModeOff(); motion.SetReducedMotion(true);
    }
    // ---- 4. A layout switch with the mode on: the banner goes straight to the new page area ----
    {   SetLayout(TP::Top); ModeOn();
        for (auto [p, label] : {layouts[2], layouts[1], layouts[2], layouts[0]}) { SetLayout(p); CheckAtRest(std::string("switched to ") + label + " with the mode on"); }
        ModeOff();
    }
    // ---- 5. Side Mode Focus: the banner at the very top, the column back under it ----
    for (auto [p, label] : {layouts[1], layouts[2]}) {
        SetLayout(p); settings.focusMode = true; Relayout(); ModeOn();
        CheckAtRest(std::string("Focus ") + label);
        Capture(std::wstring(L"focus-") + std::wstring(label, label + strlen(label)));
        ModeOff(); settings.focusMode = false; Relayout();
    }
    // ---- 6. Jump audit (zone banner and mode transitions, phase 2): the mode's entry and exit, « sélection » on / off ----
    //      One clock: the band's visible height and the page under it move together at every frame, from the value on
    //      screen; no snap at the start or the end (items 1-4); one render per frame (21); the band leaving keeps what it
    //      shows (7, 8); the band shown by the slide has no lift of its own (3); the toolbar button follows the slide (10);
    //      Mode Focus: the page moves from the first frame (16); the entry veil on the page at every frame (18); reduced
    //      motion: the band fades at its place, no half state (12). Frames are driven by hand, 16 ms apart.
    {   namespace MO = NativeChrome::Motion;
        Ann::veil.Init(instance, window, base);
        const int px4 = S(4), px8 = S(8);
        // band = its window (while the slide drives it: the full rectangle where it will rest); vis = the visible band's bottom
        // edge as presented (client px): the band is drawn down to it, transparent below.
        struct Frame { RECT band{}, page{}; int vis = 0; bool shown = false, zeroShown = false, veil = false; float on = 0; unsigned long long presents = 0; bool bottomRowInk = true; };
        auto edgeInk = [](int visRow) {   // the row above the visible edge is painted (the band's bottom border), the row at it is clear
            auto& layer = Ann::banner.LayerForTest(); const RECT r = layer.Rect(); const int w = r.right - r.left, h = r.bottom - r.top; if (w <= 0 || h <= 0 || visRow <= 0) return true;
            const auto px = layer.Pixels(); if (px.size() < size_t(w) * h) return true;
            auto count = [&](int y, bool opaque) { int n = 0; for (int x = w / 2; x < w; ++x) n += opaque ? (px[size_t(y) * w + x] >> 24) == 255 : (px[size_t(y) * w + x] >> 24) == 0; return n; };   // the right half: past any cut
            const int half = w - w / 2;
            return count(std::min(visRow, h) - 1, true) > half * 9 / 10 && (visRow >= h || count(visRow, false) > half * 9 / 10);
        };
        auto take = [&] { Frame f; f.band = BandClient(); f.vis = Ann::banner.VisibleBottomForTest();
                          f.zeroShown = BannerShownT() && IsWindowVisible(BannerHwnd()); f.shown = f.zeroShown && f.vis > f.band.top;   // something of the band is visible
                          f.page = pages[current]->placed; f.on = Ann::ToolbarOn(); f.veil = Ann::veil.Running();
            f.presents = Ann::banner.LayerForTest().Presents(); f.bottomRowInk = !f.shown || edgeInk(f.vis - f.band.top); return f; };
        // Drives the band's slide by hand until it lands; returns every frame (frame 0 = right after the call that started it).
        auto drive = [&](std::vector<Frame>& frames, int maxFrames = 60) {
            frames.push_back(take()); const auto t0 = MO::Now();
            for (int f = 1; f <= maxFrames && Ann::bandSliding; ++f) { Ann::bandSlideClient.Frame(t0 + std::chrono::milliseconds(16 * f)); frames.push_back(take()); }
            Pump(30);
        };
        auto height = [](const RECT& r) { return r.bottom - r.top; };
        auto report = [&](const std::string& name, const std::vector<Frame>& fr) {   // what each frame reads: page top / band bottom edge (- = no band)
            std::string line = "     " + name + ": per frame, page top / band bottom edge:";
            for (auto& f : fr) line += " " + std::to_string(f.page.top) + "/" + (f.shown ? std::to_string(f.vis) : std::string("-"));
            std::printf("%s\n", line.c_str());
        };
        auto checkSlide = [&](const std::string& name, const std::vector<Frame>& fr, const RECT& from, const RECT& to, bool in) {
            report(name, fr);
            Expect(fr.size() >= 8, name + ": slides over several frames (" + std::to_string(fr.size()) + ")");
            Expect(std::abs(fr.front().page.top - from.top) <= px4, name + ": frame 0, the page where it was (top " + std::to_string(fr.front().page.top) + ", was " + std::to_string(from.top) + "): no snap at the start");
            int worstStep = 0, glueOff = 0, sizeOff = 0, back = 0, renders = 0, lifted = 0, onBack = 0, bare = 0; std::string firstGlue, firstBare;
            const int size = height(in ? from : to);   // the page keeps the size of the band-less layout while it moves
            for (size_t i = 1; i < fr.size(); ++i) {
                const auto& a = fr[i - 1]; const auto& b = fr[i];
                worstStep = std::max(worstStep, int(std::abs(b.page.top - a.page.top)));
                if (in ? b.page.top < a.page.top : b.page.top > a.page.top) ++back;
                if (in ? b.on < a.on - 1e-4f : b.on > a.on + 1e-4f) ++onBack;
                if (b.presents - a.presents > 1) ++renders;
                if (!b.bottomRowInk) ++lifted;
                if (i + 1 < fr.size() && std::abs(height(b.page) - size) > 1) ++sizeOff;   // (1 px: the two edges rounded apart)
                // The page is not at its band-less place (coming in: it has left it; going out: it has not reached it yet): the band
                // must be there, on its top. Going out, a frame with the page already on its band-less pixel row while the slide
                // has a sub-pixel left is not that (the band's visible height rounds to 0 rows there, rightly: nothing to cover);
                // which frame falls on it depends on the frames' phase (the slow server's run showed it once in two).
                const bool bandless = in ? b.page.top == fr.front().page.top : b.page.top == to.top;
                if (i + 1 < fr.size() && !bandless && !b.shown && !bare++) firstBare = "frame " + std::to_string(i) + ": page top " + std::to_string(b.page.top) + ", no band";
                if (b.shown) {   // growing: the edge exactly on the page's top; shrinking: on it or one step below it (never a gap above the page)
                    const bool grew = b.page.top >= a.page.top;
                    const bool glued = chrome.floating ? (b.page.top - b.vis <= px4 && b.vis - b.page.top <= px8)
                                                       : grew ? b.vis == b.page.top : (b.vis >= b.page.top && b.vis - b.page.top <= px8);
                    if (!glued && !glueOff++) firstGlue = "frame " + std::to_string(i) + ": band bottom edge " + std::to_string(b.vis) + ", page top " + std::to_string(b.page.top);
                }
            }
            Expect(worstStep <= px8, name + ": the page moves by at most 8 DIP a frame (worst " + std::to_string(worstStep) + " px)");
            Expect(back == 0, name + ": the page never goes back");
            Expect(bare == 0, name + ": no frame with the page moved and no band (" + std::to_string(bare) + (firstBare.empty() ? std::string() : ", first: " + firstBare) + ")");
            Expect(glueOff == 0, name + (in ? ": the band's bottom edge on the page's top at every frame" : ": the band's bottom edge on the page's top or one step over it at every frame, never a gap") + (firstGlue.empty() ? std::string() : " (first off: " + firstGlue + ")"));
            Expect(sizeOff == 0, name + ": the page keeps its size while it moves (" + std::to_string(sizeOff) + " frames resized)");
            Expect(renders == 0, name + ": one render of the band per frame at most (" + std::to_string(renders) + " frames with more)");
            Expect(lifted == 0, name + ": the band drawn exactly down to its bottom edge at every frame (painted above it, clear below), no lift of its own (" + std::to_string(lifted) + " frames off)");
            Expect(onBack == 0 && std::fabs(fr.back().on - (in ? 1.f : 0.f)) < 1e-4f, name + ": the toolbar button's « on » follows the slide to " + (in ? "1" : "0"));
            const RECT end = fr.back().page; Expect(EqualRect(&end, &to), name + ": landed where the layout puts the page " + Text(to) + " (" + Text(end) + ")");
        };
        using TP2 = BrowserSettings::TabsPosition;
        const std::pair<std::pair<TP2, bool>, const char*> cases[] = {{{TP2::Top, false}, "top"}, {{TP2::Side, false}, "side"}, {{TP2::Compact, false}, "compact"}, {{TP2::Top, true}, "Focus top"}};
        motion.SetReducedMotion(false); Resize(1180);
        for (const auto& [lay, label] : cases) {
            SetLayout(lay.first); settings.focusMode = lay.second; Relayout(); Pump(1500);   // the column's fold spring (side -> compact) settled first
            const RECT restOff = pages[current]->placed;
            // entry
            Ann::s = Ann::Session{}; Ann::s.active = true; Ann::SyncChrome();
            std::vector<Frame> in; Ann::BandIn(false); Ann::veilOwed = true;   // as Activate: the veil owed until the ramp starts
            Expect(Ann::banner.Driven() && Ann::banner.PresenceForTest().Progress(MO::Now()) >= 1.f, std::string(label) + " entry: the band open at once, the slide is its motion (item 3)");
            Expect(IsWindowVisible(BannerHwnd()), std::string(label) + " entry: the band's window shown from the slide's first frame (a transparent strip at height 0), so the first visible frame needs no show");
            const bool veilBefore = Ann::veil.Running(); const RECT firstPage = pages[current]->placed;
            Expect(!veilBefore && Ann::bandArmed && EqualRect(&firstPage, &restOff), std::string(label) + " entry: the band presented first (window shown, all hidden), the page not moved, the ramp and the veil not started yet");
            drive(in); const RECT restOn = pages[current]->placed;
            // read on that frame (after the drive the veil may have ended: its 500 ms run on its own clock, longer than the
            // whole drive on the slow server)
            Expect(in.size() > 2 && EqualRect(&in[1].page, &restOff) && !in[0].veil && in[1].veil, std::string(label) + " entry: the frame after the band's first present starts the ramp and the veil, the page moves from the next frame on");
            Ann::veil.Destroy();
            checkSlide(std::string(label) + " entry", in, restOff, restOn, true);
            Expect(!Ann::banner.Driven(), std::string(label) + " entry: landed, the band back on its own clock");
            CheckAtRest(std::string(label) + " entry landed");
            // exit (the real one), the layout switch shown, the pointer on « Quitter »
            Ann::banner.SetChat(true, false); Relayout();
            { const auto l = Ann::banner.LayoutForTest(); const float k = GetDpiForWindow(window) / 96.f;
              SendMessageW(BannerHwnd(), WM_MOUSEMOVE, 0, MAKELPARAM(int((l.quit.left + l.quit.right) / 2 * k), int(16 * k))); }
            Expect(Ann::banner.HoverForTest() == NativeChrome::Annotations::BannerQuit, std::string(label) + ": the pointer on « Quitter »");
            const int quitsBefore = quits;
            Ann::Exit(L"jump audit test");
            std::vector<Frame> out; out.push_back(take());
            const bool keptSwitch = Ann::banner.ChatShown(), keptHover = Ann::banner.HoverForTest() == NativeChrome::Annotations::BannerQuit, closing = Ann::banner.Closing();
            { const auto l = Ann::banner.LayoutForTest(); const float k = GetDpiForWindow(window) / 96.f; const LPARAM at = MAKELPARAM(int((l.quit.left + l.quit.right) / 2 * k), int(16 * k));
              SendMessageW(BannerHwnd(), WM_LBUTTONDOWN, MK_LBUTTON, at); SendMessageW(BannerHwnd(), WM_LBUTTONUP, 0, at); }
            Expect(keptSwitch && keptHover && closing, std::string(label) + " exit: the leaving band keeps its layout switch and its hover plate (items 7, 8)");
            Expect(quits == quitsBefore, std::string(label) + " exit: a click on the leaving band does nothing");
            out.pop_back(); drive(out);
            checkSlide(std::string(label) + " exit", out, restOn, restOff, false);
            Expect(!BannerShownT() && chrome.annotationBand == 0 && !Ann::banner.Closing() && !Ann::banner.ChatShown(), std::string(label) + " exit: gone, no half state, the switch's change applied once hidden");
            settings.focusMode = false; Relayout();
        }
        // « sélection » off then on again before the band is up: it turns round where it is (item 4)
        {   SetLayout(TP2::Top); Ann::s = Ann::Session{}; Ann::s.active = true; Ann::SyncChrome();
            std::vector<Frame> in; Ann::BandIn(false); drive(in); const RECT restOn = pages[current]->placed;
            // On the frames' own clock (BandOut / BandIn read the slide at the time they are given, as each frame does): the
            // turn at frame 5's time must leave the page exactly where frame 5 put it.
            const auto t0 = MO::Now(); Ann::s.paused = true; Ann::BandOut(false, t0);
            std::vector<Frame> fr; fr.push_back(take());
            for (int f = 1; f <= 5; ++f) { Ann::bandSlideClient.Frame(t0 + std::chrono::milliseconds(16 * f)); fr.push_back(take()); }
            const int midTop = fr.back().page.top; const size_t turn = fr.size(); const auto t1 = t0 + std::chrono::milliseconds(80);
            Ann::s.paused = false; Ann::BandIn(false, t1); fr.push_back(take());
            for (int f = 1; f <= 60 && Ann::bandSliding; ++f) { Ann::bandSlideClient.Frame(t1 + std::chrono::milliseconds(16 * f)); fr.push_back(take()); }
            report("turn round", fr);
            int worst = 0; for (size_t i = 1; i < fr.size(); ++i) worst = std::max(worst, int(std::abs(fr[i].page.top - fr[i - 1].page.top)));
            Expect(std::abs(fr[turn].page.top - midTop) <= px4 && worst <= px8, "« sélection » on again while the band goes up: it turns round where it is (item 4; worst step " + std::to_string(worst) + " px)");
            Expect(EqualRect(&fr.back().page, &restOn), "turn round: landed in place");
            Ann::Exit(L"jump audit test"); std::vector<Frame> out; drive(out);
        }
        // the entry veil on the page at every frame, its bottom where the page will rest (item 18)
        {   SetLayout(TP2::Top); Ann::s = Ann::Session{}; Ann::s.active = true; Ann::SyncChrome();
            Ann::BandIn(false); Expect(Ann::veil.Start(Ann::VeilRect(Active()), false), "veil: started");
            int off = 0, bottomMoved = 0, painted = 0; LONG bottom = -1; const auto t0 = MO::Now();
            for (int f = 1; f <= 60 && Ann::bandSliding; ++f) {
                Ann::bandSlideClient.Frame(t0 + std::chrono::milliseconds(16 * f));
                const RECT v = Ann::veil.LayerForTest().Rect(), pg = pages[current]->placed;
                if (IsRectEmpty(&v)) continue;   // not painted yet: the arming frame moves nothing (its own frame clock paints it; not driven here)
                ++painted;
                if (v.top != pg.top || v.left != pg.left || v.right != pg.right) { if (!off++) std::printf("     veil off at frame %d of %d: veil %s, page %s, veil target %s, sliding %d\n", f, painted, Text(v).c_str(), Text(pg).c_str(), Text(Ann::VeilRect(Active())).c_str(), int(Ann::bandSliding)); }
                if (bottom < 0) bottom = v.bottom; else if (v.bottom != bottom) ++bottomMoved;
            }
            Expect(painted > 8 && off == 0, "veil: on the page at every frame of the entry once painted (" + std::to_string(painted) + " frames painted, " + std::to_string(off) + " off)");
            Expect(bottomMoved == 0, "veil: its bottom stays where the page rests (no rim jump when the slide lands)");
            Ann::veil.Destroy(); Ann::Exit(L"jump audit test"); std::vector<Frame> out; drive(out);
        }
        // Reduced motion, no half state (group check 2026-12-15, real window: the exit and Ctrl+Tab left the page 32 DIP down
        // under an empty strip for 105-155 ms). The rule, as at the entry and in the R25 slide: at once, the band and the page
        // together. Every frame is read: page top / band (its bottom edge, or « - » when it is absent or not opaque). A half
        // state = the page at its band-on place with no opaque band on its top. Top, side, compact, Mode Focus (top): the entry,
        // the exit (the frame of the step, then the next one), « sélection » off then on (the band part of SetSelecting).
        {   motion.SetReducedMotion(true);
            struct RF { LONG page = 0; int vis = -1; bool band = false; };
            auto rtake = [&] { RF f; f.page = pages[current]->placed.top; const RECT w = BandClient(); f.vis = Ann::banner.VisibleBottomForTest();
                f.band = Ann::banner.OnScreen() && IsWindowVisible(BannerHwnd()) && Ann::banner.PresenceForTest().Progress(MO::Now()) >= 1.f && f.vis > w.top; return f; };
            auto rline = [](const std::vector<RF>& fr) { std::string s; for (auto& f : fr) s += " " + std::to_string(f.page) + "/" + (f.band ? std::to_string(f.vis) : std::string("-")); return s; };
            auto half = [](const std::vector<RF>& fr, LONG onTop) { int n = 0; for (auto& f : fr) if (f.page == onTop && !(f.band && f.vis >= f.page)) ++n; return n; };
            for (const auto& [lay, label] : cases) {
                SetLayout(lay.first); settings.focusMode = lay.second; Relayout(); Pump(1500);
                const RECT restOff = pages[current]->placed;
                Ann::s = Ann::Session{}; Ann::s.active = true; Ann::SyncChrome();
                std::vector<RF> in; Ann::BandIn(true); in.push_back(rtake()); Pump(200); in.push_back(rtake());
                const LONG onTop = pages[current]->placed.top;
                // « sélection » off: the band part of SetSelecting(false), then on again
                std::vector<RF> off; Ann::s.paused = true; Ann::BandOut(true); off.push_back(rtake()); Ann::bandSlideClient.Frame(MO::Now()); off.push_back(rtake());
                std::vector<RF> on; Ann::s.paused = false; Ann::BandIn(true); on.push_back(rtake()); Pump(200); on.push_back(rtake());
                // the mode's exit
                std::vector<RF> out; Ann::Exit(L"jump audit test"); out.push_back(rtake()); Ann::bandSlideClient.Frame(MO::Now()); out.push_back(rtake()); Pump(200); out.push_back(rtake());
                std::printf("     reduced %s, per frame page top / band bottom edge: entry%s | selection off%s | on%s | exit%s\n", label, rline(in).c_str(), rline(off).c_str(), rline(on).c_str(), rline(out).c_str());
                const int h = half(in, onTop) + half(off, onTop) + half(on, onTop) + half(out, onTop);
                Expect(h == 0, std::string("reduced ") + label + ": no frame with the page at its band-on place and no opaque band on its top (" + std::to_string(h) + ")");
                Expect(in.front().page == onTop && on.front().page == onTop && off.front().page == restOff.top && out.front().page == restOff.top,
                       std::string("reduced ") + label + ": the page steps at once, in the call's own frame, both ways");
                Expect(!Ann::banner.OnScreen() && !Ann::bandDropOwed && chrome.annotationBand == 0 && pages[current]->placed.top == restOff.top && !Ann::banner.Closing(),
                       std::string("reduced ") + label + ": at the end, the band gone, the page in its band-less place: no half state left");
                settings.focusMode = false; Relayout();
            }
            // Ctrl+Tab to a tab without the mode: the new tab is first laid out where the mode put the page (ApplyPages), then the
            // mode's exit steps it up; a second tab with the stand-in controller.
            {   SetLayout(TP2::Top); Relayout(); Pump(300);
                auto two = std::make_shared<Tab>(); two->title = L"Deux"; two->home = false; two->uri = L"http://localhost:5173/two"; two->revealed = true;
                { auto* fake = new FakeController(); fake->host = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 1, 1, window, nullptr, instance, nullptr);
                  two->controller.p = fake; two->host = fake->host; }
                pages.push_back(two); two->usedAt = ++useClock; Relayout();
                const RECT restOff = pages[current]->placed;
                Ann::s = Ann::Session{}; Ann::s.active = true; Ann::SyncChrome(); Ann::BandIn(true); Pump(200);
                const LONG onTop = pages[current]->placed.top;
                std::vector<RF> sw; current = 1; ApplyPages(); sw.push_back(rtake());   // the tab in front, laid out before the mode's exit
                Ann::Exit(L"tab change"); sw.push_back(rtake()); Ann::bandSlideClient.Frame(MO::Now()); sw.push_back(rtake()); Pump(200); sw.push_back(rtake());
                std::printf("     reduced Ctrl+Tab to a tab without the mode, per frame page top / band bottom edge:%s\n", rline(sw).c_str());
                Expect(half(sw, onTop) == 0 && sw.back().page == restOff.top && !Ann::banner.OnScreen(), "reduced Ctrl+Tab: no frame with the new tab at the band-on place and no band; at the end the tab in its band-less place");
                current = 0; pages.pop_back(); Relayout();
            }
        }
        // Item 6 (confirmed on the test server's real window, then fixed): fullscreen with the mode on: the band is gone in the
        // switch's own frame (never over the fullscreen page), the mode ends; leaving fullscreen, the page under the chrome.
        for (bool reduced : {true, false}) {
            motion.SetReducedMotion(reduced); SetLayout(TP2::Top); Relayout(); const RECT restOff = pages[current]->placed;
            Ann::s = Ann::Session{}; Ann::s.active = true; Ann::SyncChrome(); Ann::BandIn(reduced); Pump(500);
            fullscreen.browser = true; ApplyFullscreen(false);
            const RECT b = BandClient(), pg = pages[current]->placed; RECT both{}; const bool over = Ann::banner.OnScreen() && IsWindowVisible(BannerHwnd()) && IntersectRect(&both, &b, &pg);
            std::printf("     item 6: fullscreen with the mode on (%s): banner %s %s, page %s\n", reduced ? "reduced" : "full motion", Ann::banner.OnScreen() ? "on screen" : "gone", Text(b).c_str(), Text(pg).c_str());
            Expect(!over, std::string("item 6: F11 with the mode on: no band over the fullscreen page, from the switch's frame on") + (reduced ? " (reduced motion)" : ""));
            Pump(200);
            Expect(!Ann::s.active && !Ann::banner.OnScreen() && chrome.annotationBand == 0, "item 6: the mode ended with the switch, nothing of the band left");
            fullscreen.browser = false; ApplyFullscreen(true); Pump(300);
            Expect(EqualRect(&pages[current]->placed, &restOff), "item 6: out of fullscreen, the page in its place without the band " + Text(pages[current]->placed));
        }
        motion.SetReducedMotion(true);
    }
    // ---- 7. « Réduire les animations » changed while the browser runs (lead's item, 2026-12-15): the change injected through
    //      src/main.cpp ApplyReducedMotion (the app's own setting, as Réglages does; WM_SETTINGCHANGE calls the same): the band,
    //      the page script and the chat page (its hello again) take the new value, both ways; an unrelated call sends nothing.
    {   motion.SetReducedMotion(false); settings.reduceMotion = false; ApplyReducedMotion();
        const bool systemReduced = ReducedMotionPreferred();   // Windows' own switch off on this machine: the « off » half cannot be shown
        SetLayout(BrowserSettings::TabsPosition::Top); Ann::s = Ann::Session{}; Ann::s.active = true; Ann::SyncChrome();
        Ann::BandIn(systemReduced); Pump(400);
        Chat::panelReady = true; Chat::helloReduced = int(ReducedMotionPreferred());   // a chat page that heard the hello (no WebView here: Post sends nothing)
        const unsigned before = Chat::helloResends;
        settings.reduceMotion = true; ApplyReducedMotion();
        Expect(Ann::banner.ReducedForTest() && Ann::s.pageReduced, "reduced motion on while running: the band and the page script take it");
        Expect(Chat::helloResends == before + (systemReduced ? 0u : 1u), "reduced motion on while running: the chat page told again (hello) once");
        ApplyReducedMotion();   // another WM_SETTINGCHANGE, nothing changed
        Expect(Chat::helloResends == before + (systemReduced ? 0u : 1u), "an unrelated settings change: nothing sent");
        settings.reduceMotion = false; ApplyReducedMotion();
        if (!systemReduced) {
            Expect(!Ann::banner.ReducedForTest() && !Ann::s.pageReduced, "reduced motion off while running: the band and the page script take it");
            Expect(Chat::helloResends == before + 2, "reduced motion off while running: the chat page told again (hello)");
        } else std::printf("     reduced motion off: not shown here (Windows' animation switch is off on this machine)\n");
        Chat::panelReady = false; Ann::Exit(L"jump audit test"); Pump(400); motion.SetReducedMotion(true);
    }
    // ---- 8. « Dupliquer l'onglet » with the mode on its tab: the copy becomes active, the existing « changing tab leaves
    // the mode » rule ends it on the original (banner gone, page box back), the copy never inherits it, no half state ----
    {   SetLayout(TP::Top); Relayout(); const SV::Box rest = ContentBox();
        Ann::s.tab = a; ModeOn(); Expect(AnnotationModeActive() && Ann::ModeTab() == a && BannerShownT(), "duplicate: the mode on the original");
        const auto p = PlanDuplicate(a); Expect(p.index == 1 && p.uri == a->uri && p.insert < 0, "duplicate: planned right of the original, same address");
        auto copy = std::make_shared<Tab>(); copy->uri = p.uri; copy->home = false; copy->title = p.title;   // what CreateTab does with the plan
        pages.insert(pages.begin() + p.index, copy); { KeepContentTransition keep; Select(p.index); } SettleDuplicate(a, copy, p); Relayout();
        Expect(Active() == copy && pages[0] == a && pages[1] == copy, "duplicate: the copy right of the original, active");
        Expect(!AnnotationModeActive() && !Ann::ModeTab() && !BannerShownT() && chrome.annotationBand == 0, "duplicate: the mode left with the original, not on the copy (no banner)");
        const SV::Box now = ContentBox(); Expect(now.top == rest.top && now.left == rest.left && now.right == rest.right && now.bottom == rest.bottom, "duplicate: the page box as without the mode (no half state)");
        Select(0); Relayout(); Expect(!AnnotationModeActive() && !BannerShownT(), "duplicate: back on the original, the mode stays off");
        pages.erase(pages.begin() + 1); current = 0; Relayout();
    }
    std::printf("%s: %d checks, %d failures\n", failures ? "FAIL" : "PASS", checks, failures);
    std::fflush(stdout); TerminateProcess(GetCurrentProcess(), failures ? 1 : 0); return failures ? 1 : 0;
}
