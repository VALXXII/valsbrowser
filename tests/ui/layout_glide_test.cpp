// Quality review 16/12, zone « Onglets », point 20: « En haut » <-> « Panneau latéral » glides (src/tabs-integration.h,
// « Point 20 (lot 2) »; Paper « Proposition — QC Onglets 20 »). With motion on, on a window that is shown (on a Windows
// desktop of its own that is never displayed: nothing reaches the user's screen, mouse, keyboard or foreground):
//  - 0-80 ms only the texts fade out, the page does not move; then the layout switches with the page where it was;
//  - one spring carries the page's left and top edges (no jump between two frames, no overshoot), the window buttons, the
//    leaving layout's picture; the incoming texts come at the end; announced; the keyboard stays on the active tab;
//  - a new choice mid-way turns back from where the page is; before the switch, the texts come back;
//  - reduced motion: the layout at once under a 100 ms cross-fade;
//  - the time per frame (the host's tick + the window's paint, Direct2D on this machine: no graphics card on the test
//    server, so smoothness on a real graphics card is not measured here; the page is a stand-in WebView2, so the
//    engine's own resize cost is not either).
// Frames at 0, 40, 80, 120, 200, 300, 430, 550 ms in both directions and around the interruption, drawn off screen
// with the page's box filled in grey: <out>\glide-*.png, and their numbers in <out>\glide.json.
// Usage: layout_glide_test.exe <repo root> <out folder>
#ifndef BROWSER_MAIN_HOST_TESTS   // tests/main-host/main_host_tests.cpp includes src/main.cpp once for several tests
#include "../../src/main.cpp"
#endif
#include <algorithm>
#include <cstdio>
#include <fstream>

static int failures = 0, checks = 0;
static void Expect(bool ok, const std::string& what) { ++checks; std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str()); if (!ok) ++failures; }

struct FakeController final : ICoreWebView2Controller {
    LONG refs = 1; RECT bounds{}; BOOL visible = FALSE; int moves = 0;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override { if (!out) return E_POINTER; if (id == IID_IUnknown) { *out = static_cast<IUnknown*>(this); AddRef(); return S_OK; } *out = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override { const LONG n = InterlockedDecrement(&refs); if (!n) delete this; return (ULONG)n; }
    HRESULT STDMETHODCALLTYPE get_IsVisible(BOOL* v) override { if (v) *v = visible; return S_OK; }
    HRESULT STDMETHODCALLTYPE put_IsVisible(BOOL v) override { visible = v; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_Bounds(RECT* r) override { if (r) *r = bounds; return S_OK; }
    HRESULT STDMETHODCALLTYPE put_Bounds(RECT r) override { if (!EqualRect(&r, &bounds)) ++moves; bounds = r; return S_OK; }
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
using SteadyClock = std::chrono::steady_clock;
static double GlideSince(SteadyClock::time_point t0) { return std::chrono::duration<double, std::milli>(SteadyClock::now() - t0).count(); }
static void GlideWait(SteadyClock::time_point t0, double ms) { for (double t = GlideSince(t0); t < ms; t = GlideSince(t0)) { if (ms - t > 2) Sleep(1); else YieldProcessor(); } }
static std::wstring glideOut;
static std::ofstream glideJson; static bool glideFirst = true;

// The window as it is now, drawn off screen (the chrome's own resources, a bitmap target), the page's box filled grey.
static bool GlideFrame(const std::string& name, double t) {
    ID2D1RenderTarget* main = chrome.RenderTarget(); if (!main) return false;
    const float s = GetDpiForWindow(window) / 96.f; const UINT w = (UINT)std::lround(chrome.ClientWidth() * s), h = (UINT)std::lround(chrome.height * s);
    std::vector<std::wstring> titles; for (auto& tab : pages) titles.push_back(tab->title);
    ID2D1BitmapRenderTarget* bt = nullptr; bool ok = false; std::vector<uint32_t> px;
    if (SUCCEEDED(main->CreateCompatibleRenderTarget(D2D1::SizeF(w / s, h / s), D2D1::SizeU(w, h), D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), D2D1_COMPATIBLE_RENDER_TARGET_OPTIONS_NONE, &bt)) && bt) {
        auto* keep = chrome.SwapTarget(bt); chrome.Paint(titles, current, L"", false, 0, 0, nullptr, NativeChrome::Motion::Now()); chrome.SwapTarget(keep);
        ID2D1Bitmap* bitmap = nullptr; ID2D1DeviceContext* dc = nullptr; ID2D1Bitmap1* cpu = nullptr;
        if (SUCCEEDED(bt->GetBitmap(&bitmap)) && bitmap && SUCCEEDED(bt->QueryInterface(__uuidof(ID2D1DeviceContext), reinterpret_cast<void**>(&dc))) && dc) {
            const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.f * s, 96.f * s);
            if (SUCCEEDED(dc->CreateBitmap(D2D1::SizeU(w, h), nullptr, 0, &props, &cpu)) && cpu && SUCCEEDED(cpu->CopyFromBitmap(nullptr, bitmap, nullptr))) {
                D2D1_MAPPED_RECT m{}; if (SUCCEEDED(cpu->Map(D2D1_MAP_OPTIONS_READ, &m))) { px.resize((size_t)w * h); for (UINT y = 0; y < h; ++y) memcpy(&px[(size_t)y * w], m.bits + (size_t)y * m.pitch, (size_t)w * 4); cpu->Unmap(); ok = true; } }
        }
        if (cpu) cpu->Release(); if (dc) dc->Release(); if (bitmap) bitmap->Release(); bt->Release();
    }
    if (!ok) { std::printf("     frame %s: not drawn\n", name.c_str()); return false; }
    const auto page = ContentBox(); const RECT r = PixelRect(page);
    for (LONG y = std::max<LONG>(0, r.top); y < std::min<LONG>((LONG)h, r.bottom); ++y) for (LONG x = std::max<LONG>(0, r.left); x < std::min<LONG>((LONG)w, r.right); ++x) px[(size_t)y * w + x] = 0xFF3A3F47;
    IWICImagingFactory* wic = chrome.Imaging(); IWICBitmap* bmp = nullptr; IWICStream* stream = nullptr; IWICBitmapEncoder* enc = nullptr; IWICBitmapFrameEncode* frame = nullptr; bool saved = false;
    const std::wstring path = glideOut + L"\\glide-" + std::wstring(name.begin(), name.end()) + L".png";
    if (wic && SUCCEEDED(wic->CreateBitmapFromMemory(w, h, GUID_WICPixelFormat32bppPBGRA, w * 4, (UINT)(px.size() * 4), reinterpret_cast<BYTE*>(px.data()), &bmp)) && SUCCEEDED(wic->CreateStream(&stream)) &&
        SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) && SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) && SUCCEEDED(enc->Initialize(stream, WICBitmapEncoderNoCache)) &&
        SUCCEEDED(enc->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->WriteSource(bmp, nullptr)) && SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit())) saved = true;
    if (frame) frame->Release(); if (enc) enc->Release(); if (stream) stream->Release(); if (bmp) bmp->Release();
    char line[400]; std::snprintf(line, sizeof line, "%s  {\"frame\": \"%s\", \"ms\": %.1f, \"phase\": %d, \"side\": %s, \"p\": %.3f, \"texts\": %.2f, \"buttons\": %.3f, \"page\": [%.1f, %.1f, %.1f, %.1f]}",
                                 glideFirst ? "" : ",\n", name.c_str(), t, layoutGlide.phase, chrome.sidebar ? "true" : "false", layoutGlide.phase == 2 ? LayoutGlideP() : -1.f, chrome.layoutTexts, chrome.glideButtons, page.left, page.top, page.right, page.bottom);
    glideJson << line; glideFirst = false;
    std::printf("     frame %s at %.1f ms: phase %d, %s, page (%.1f, %.1f), texts %.2f%s\n", name.c_str(), t, layoutGlide.phase, chrome.sidebar ? "side" : "top", page.left, page.top, chrome.layoutTexts, saved ? "" : " (png not written)");
    return saved;
}

// One frame as the timer makes it: the host's tick, then the window's paint; its cost.
static std::vector<double> glideCosts;
static void GlideStep() { const auto a = SteadyClock::now(); LayoutGlideTick(); RedrawWindow(window, nullptr, nullptr, RDW_UPDATENOW); glideCosts.push_back(GlideSince(a)); }

struct GlideProbe { double t; decltype(ContentBox()) page; int phase; bool side; };
// Drives one glide frame by frame (15 ms, as the timer; the marks exactly), frames at the marks. `turnAt` >= 0: a new
// choice (`back`) at that time. Returns every frame's page box.
static std::vector<GlideProbe> GlideDrive(const std::string& tag, BrowserSettings::TabsPosition to, double turnAt = -1, BrowserSettings::TabsPosition back = BrowserSettings::TabsPosition::Top,
                                std::vector<double> marks = {0, 40, 80, 120, 200, 300, 430, 550}) {
    std::vector<GlideProbe> probes; const auto t0 = SteadyClock::now(); glideCosts.clear();
    SetTabsPosition(to); probes.push_back({0, ContentBox(), layoutGlide.phase, chrome.sidebar});
    std::sort(marks.begin(), marks.end()); size_t next = 0; double last = 0; bool turned = turnAt < 0;
    if (!marks.empty() && marks[0] <= 0) { GlideFrame(tag + "-000", 0); ++next; }
    while (layoutGlide.phase && GlideSince(t0) < 3000) {
        double at = last + 15; if (next < marks.size()) at = std::min(at, marks[next]); if (!turned) at = std::min(at, turnAt);
        GlideWait(t0, at);
        if (!turned && GlideSince(t0) >= turnAt) {
            const auto before = ContentBox(); const double t = GlideSince(t0); SetTabsPosition(back); const auto after = ContentBox(); turned = true;
            char b[200]; std::snprintf(b, sizeof b, "%s: a new choice at %.0f ms turns back from where the page is (left %.1f -> %.1f, top %.1f -> %.1f)", tag.c_str(), t, before.left, after.left, before.top, after.top);
            Expect(std::fabs(before.left - after.left) <= 1.01f && std::fabs(before.top - after.top) <= 1.01f, b);
            GlideFrame(tag + "-turn", t); probes.push_back({t, after, layoutGlide.phase, chrome.sidebar}); continue;
        }
        GlideStep(); last = GlideSince(t0);
        probes.push_back({last, ContentBox(), layoutGlide.phase, chrome.sidebar});
        if (next < marks.size() && last >= marks[next] - .01) { char n[16]; std::snprintf(n, sizeof n, "-%03d", (int)std::lround(marks[next])); GlideFrame(tag + n, last); ++next; }
    }
    Expect(!layoutGlide.phase, tag + ": the glide ends (" + std::to_string((int)GlideSince(t0)) + " ms)");
    for (; next < marks.size(); ++next) { char n[16]; std::snprintf(n, sizeof n, "-%03d", (int)std::lround(marks[next])); GlideWait(t0, marks[next]); GlideFrame(tag + n, GlideSince(t0)); }
    if (!glideCosts.empty()) {
        auto sorted = glideCosts; std::sort(sorted.begin(), sorted.end()); double sum = 0; for (double c : glideCosts) sum += c;
        std::printf("     %s: %d frames, time per frame (tick + paint) mean %.2f ms, median %.2f, 95th %.2f, worst %.2f\n", tag.c_str(), (int)glideCosts.size(), sum / glideCosts.size(), sorted[sorted.size() / 2], sorted[sorted.size() * 95 / 100], sorted.back());
        Expect(sorted[sorted.size() * 95 / 100] < 16, tag + ": 95 % of the frames take less than 16 ms here");
    }
    return probes;
}
// No jump: between two frames the page's edges move at most as fast as the spring can (248 DIP, .35 s: about 1.65 DIP
// per ms at its fastest), plus a pixel.
static void GlideNoJump(const std::string& tag, const std::vector<GlideProbe>& probes) {
    int bad = 0;
    for (size_t i = 1; i < probes.size(); ++i) {
        const double dt = std::max(1.0, probes[i].t - probes[i - 1].t); const float limit = (float)(1.9 * dt + 1);
        const float dl = std::fabs(probes[i].page.left - probes[i - 1].page.left), dtp = std::fabs(probes[i].page.top - probes[i - 1].page.top);
        if ((dl > limit || dtp > limit) && ++bad <= 4) std::printf("     %s: frame %d (%.1f ms): left moved %.1f, top %.1f in %.1f ms\n", tag.c_str(), (int)i, probes[i].t, dl, dtp, dt);
    }
    Expect(!bad, tag + ": no jump of the page between two frames (" + std::to_string(probes.size()) + " frames)");
}
static bool Near(float a, float b, float e = .51f) { return std::fabs(a - b) <= e; }

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 3) { std::fputs("usage: layout_glide_test <repo root> <out folder>\n", stderr); return 2; }
    base = argv[1]; glideOut = argv[2]; const std::wstring& out = glideOut; std::filesystem::create_directories(out);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const std::wstring deskName = L"BrowserLayoutGlide" + std::to_wstring(GetCurrentProcessId());
    HDESK desk = CreateDesktopW(deskName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk || !SetThreadDesktop(desk)) { std::fprintf(stderr, "FAIL: own desktop (%lu)\n", GetLastError()); return 1; }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); instance = GetModuleHandleW(nullptr);
    dataDir = out + L"\\data"; std::filesystem::create_directories(dataDir); logFile = out + L"\\layout-glide.log"; std::filesystem::remove(logFile);
    for (auto name : NativeChrome::FontFiles) AddFontResourceExW((base + L"\\assets\\fonts\\" + name).c_str(), FR_PRIVATE, nullptr);
    paper = CreateSolidBrush(BG);
    WNDCLASSW wc{}; wc.lpfnWndProc = WndProc; wc.hInstance = instance; wc.lpszClassName = L"LayoutGlideTest"; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); RegisterClassW(&wc);
    const UINT sys = GetDpiForSystem();
    CreateWindowW(wc.lpszClassName, L"browser", WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN,
                  MulDiv(120, sys, 96), MulDiv(120, sys, 96), MulDiv(1180, sys, 96), MulDiv(740, sys, 96), nullptr, nullptr, instance, nullptr);
    if (!window) { std::fputs("FAIL: window\n", stderr); return 1; }
    NativeUI::ConfigureFullClientFrame(window); NativeUI::RoundNatively(window);
    if (FAILED(chrome.Init(window, base))) { std::fputs("FAIL: chrome\n", stderr); return 1; }
    motion.SetReducedMotion(false); chrome.SetMotion(&motion); UpdateFont();
    CreateDownloadPanel(); CreateSettingsPanel(); CreateHistoryPanel(); CreateBookmarkSurfaces();
    const wchar_t* names[][2] = {{L"Planète — les nouvelles du système solaire", L"https://planete.test/"}, {L"Maquettes Paper", L"https://paper.test/"}, {L"Notes de réunion", L"https://notes.test/"}};
    for (auto& n : names) { auto t = std::make_shared<Tab>(); t->title = n[0]; t->home = false; t->uri = n[1]; t->revealed = true; t->controller.p = new FakeController(); t->usedAt = ++useClock; pages.push_back(t); }
    current = 1;
    settings.tabsPosition = BrowserSettings::TabsPosition::Top; ApplyLayout();
    ShowWindow(window, SW_SHOWNORMAL); Layout(); Pump(300);
    std::printf("     window %ldx%ld dip, dpi %u (its own desktop's)\n", (long)chrome.ClientWidth(), (long)chrome.height, GetDpiForWindow(window));
    glideJson.open((out + L"\\glide.json").c_str()); glideJson << "[\n";
    using BrowserSettings::TabsPosition; namespace V = NativeChrome::Design::Vertical; namespace Z = NativeChrome::Sidebar::Zone;
    const float band = chrome.annotationBand;
    const auto topBox = ContentBox();
    Expect(!chrome.sidebar && Near(topBox.left, Z::inset) && Near(topBox.top, V::ContentTop(chrome.bandShown) + band), "at rest in the top bar: the page at (4, " + std::to_string((int)topBox.top) + ")");
    SetFocus(window); keyboardFocus = NativeChrome::TabBase + current; const bool keyboardOnTab = GetFocus() == window;

    // ---- Top bar -> side panel ---------------------------------------------------------------------------------------
    {   std::vector<GlideProbe> p = GlideDrive("to-side", TabsPosition::Side);
        Expect(tabsSaid.text == TR(tabs_position_announce_side) && tabsSaid.activity == L"TabsPosition", "to the side: « Onglets dans le panneau latéral » said");
        bool still = true, monotonic = true, switchedAt80 = false; double switchT = -1; decltype(ContentBox()) beforeSwitch{}, atSwitch{};
        for (size_t i = 1; i < p.size(); ++i) {
            if (p[i].phase == 1 && (!Near(p[i].page.left, topBox.left, .01f) || !Near(p[i].page.top, topBox.top, .01f))) still = false;
            if (p[i].side && !p[i - 1].side && switchT < 0) { switchT = p[i].t; beforeSwitch = p[i - 1].page; atSwitch = p[i].page; switchedAt80 = p[i].t >= 79 && p[i].t <= 100; }
            if (p[i].page.left < p[i - 1].page.left - .01f || p[i].page.top > p[i - 1].page.top + .01f) monotonic = false;
        }
        Expect(still, "to the side, 0-80 ms: only the texts fade, the page does not move");
        Expect(switchedAt80, "to the side: the layout switches after the texts' 80 ms (at " + std::to_string((int)switchT) + " ms)");
        Expect(Near(beforeSwitch.left, atSwitch.left, 6) && Near(beforeSwitch.top, atSwitch.top, 6), "to the side: at the switch the page stays where it was (the spring starts from it)");
        Expect(monotonic, "to the side: the page's left only grows and its top only rises (no overshoot)");
        GlideNoJump("to the side", p);
        const auto box = ContentBox();
        Expect(chrome.sidebar && Near(box.left, chrome.SidebarZoneLeft()) && Near(box.top, chrome.side.bar + band) && chrome.layoutTexts == 1 && chrome.glideTop < 0 && chrome.glideButtons < 0 && !chrome.glidePicture,
               "to the side, settled: the page at the column (" + std::to_string((int)box.left) + ", " + std::to_string((int)box.top) + "), every override gone");
        if (keyboardOnTab) Expect(keyboardFocus == NativeChrome::TabBase + current, "to the side: the keyboard stays on the active tab");
        else std::printf("     (the keyboard check needs the window's focus on its desktop: skipped)\n");
    }
    Pump(200);
    // ---- Side panel -> top bar ---------------------------------------------------------------------------------------
    {   const auto sideBox = ContentBox(); std::vector<GlideProbe> p = GlideDrive("to-top", TabsPosition::Top);
        Expect(tabsSaid.text == TR(tabs_position_announce_top), "to the top: « Onglets en haut » said");
        bool still = true, monotonic = true; double switchT = -1;
        for (size_t i = 1; i < p.size(); ++i) {
            if (p[i].phase == 1 && (!Near(p[i].page.left, sideBox.left, .01f) || !Near(p[i].page.top, sideBox.top, .01f))) still = false;
            if (!p[i].side && p[i - 1].side && switchT < 0) switchT = p[i].t;
            if (p[i].page.left > p[i - 1].page.left + .01f || p[i].page.top < p[i - 1].page.top - .01f) monotonic = false;
        }
        Expect(still, "to the top, 0-80 ms: only the texts fade, the page does not move");
        Expect(switchT >= 79 && switchT <= 100, "to the top: the layout switches after the texts' 80 ms (at " + std::to_string((int)switchT) + " ms)");
        Expect(monotonic, "to the top: the page's left only shrinks and its top only goes down (no overshoot)");
        GlideNoJump("to the top", p);
        const auto box = ContentBox();
        Expect(!chrome.sidebar && Near(box.left, topBox.left) && Near(box.top, topBox.top) && chrome.layoutTexts == 1 && chrome.liveAlpha == 1 && chrome.liveClip < 0 && chrome.glideLeft < 0 && !chrome.glidePicture,
               "to the top, settled: the page back at (4, " + std::to_string((int)box.top) + "), every override gone");
    }
    Pump(200);
    // ---- A new choice half way ---------------------------------------------------------------------------------------
    {   std::vector<GlideProbe> p = GlideDrive("turn", TabsPosition::Side, 250, TabsPosition::Top, {0, 120, 200, 300, 430, 550});
        GlideNoJump("turned half way", p);
        bool reversed = false; for (auto& q : p) if (q.t > 250 && !q.side) reversed = true;
        const auto box = ContentBox();
        Expect(reversed && !chrome.sidebar && Near(box.left, topBox.left) && Near(box.top, topBox.top), "turned half way: back in the top bar, the page at (4, " + std::to_string((int)box.top) + ")");
    }
    Pump(200);
    {   // Before the switch: the texts come back, the layout never changes.
        const auto t0 = SteadyClock::now(); SetTabsPosition(TabsPosition::Side); bool switched = false;
        while (GlideSince(t0) < 40) { GlideWait(t0, std::min(40.0, GlideSince(t0) + 15)); GlideStep(); }
        const float texts = chrome.layoutTexts; SetTabsPosition(TabsPosition::Top);
        while (layoutGlide.phase && GlideSince(t0) < 1500) { GlideWait(t0, GlideSince(t0) + 15); GlideStep(); if (chrome.sidebar) switched = true; }
        Expect(texts > .2f && texts < .8f && !switched && !layoutGlide.phase && chrome.layoutTexts == 1 && Near(ContentBox().top, topBox.top),
               "turned during the texts' 80 ms (texts at " + std::to_string(texts).substr(0, 4) + "): they come back, the layout never switches");
    }
    Pump(200);
    // ---- Reduced motion: the layout at once, a 100 ms cross-fade ------------------------------------------------------
    {   motion.SetReducedMotion(true); const auto t0 = SteadyClock::now(); SetTabsPosition(TabsPosition::Side);
        const auto box = ContentBox();
        Expect(chrome.sidebar && layoutGlide.phase == 3 && chrome.glidePicture && Near(box.left, chrome.SidebarZoneLeft()) && Near(box.top, chrome.side.bar + band), "reduced motion: the side panel at once, the top bar's picture over it");
        GlideFrame("reduced-000", GlideSince(t0));
        GlideWait(t0, 50); GlideStep(); const float half = chrome.glideOver.empty() ? -1 : chrome.glideOver[0].alpha; GlideFrame("reduced-050", GlideSince(t0));
        while (layoutGlide.phase && GlideSince(t0) < 1000) { GlideWait(t0, GlideSince(t0) + 15); GlideStep(); }
        Expect(half > .3f && half < .7f && !layoutGlide.phase && GlideSince(t0) < 160, "reduced motion: a 100 ms cross-fade (half way at 50 ms: " + std::to_string(half).substr(0, 4) + ")");
        GlideFrame("reduced-end", GlideSince(t0));
        SetTabsPosition(TabsPosition::Top); Pump(300); motion.SetReducedMotion(false);
        Expect(!chrome.sidebar && !layoutGlide.phase, "reduced motion: back to the top bar");
    }
    glideJson << "\n]\n"; glideJson.close();
    std::printf("%s: %d checks, %d failures\n", failures ? "FAIL" : "PASS", checks, failures);
    std::fflush(stdout); TerminateProcess(GetCurrentProcess(), failures ? 1 : 0); return failures ? 1 : 0;
}
