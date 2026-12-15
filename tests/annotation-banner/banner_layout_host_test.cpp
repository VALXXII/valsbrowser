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
    // ---- 6. « Dupliquer l'onglet » with the mode on its tab: the copy becomes active, the existing « changing tab leaves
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
