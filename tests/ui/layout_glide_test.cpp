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
// Frames at 0, 40, 80, 120, 200, 300, 430, 550 ms in both directions and around a turn at 250 ms (each from a glide of
// its own, so that drawing them never delays the frames they show), drawn off screen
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
// Time since the glide started (the choice), on the glide's own clock.
static double GlideAt() { return SidebarNowMs() - layoutGlide.at; }
static void GlideSpin(double untilAt) { while (GlideAt() < untilAt) { if (untilAt - GlideAt() > 2) Sleep(1); else YieldProcessor(); } }
// A layout at once, without the glide (the test's own reset between two runs).
static void GlideReset(BrowserSettings::TabsPosition p) { LayoutGlideEnd(); settings.tabsPosition = p; ApplyLayout(); Layout(); Pump(60); }
static void GlideFinish() { for (int guard = 0; layoutGlide.phase && guard < 600; ++guard) { const double next = GlideAt() + 15; GlideStep(); GlideSpin(next); } }
static std::string GlideCosts(std::vector<double> c) {
    if (c.empty()) return "no frame"; std::sort(c.begin(), c.end()); double sum = 0; for (double x : c) sum += x;
    char b[160]; std::snprintf(b, sizeof b, "%d frames, mean %.1f ms, median %.1f, 95th %.1f, worst %.1f", (int)c.size(), sum / c.size(), c[c.size() / 2], c[std::min(c.size() - 1, c.size() * 95 / 100)], c.back()); return b;
}
static double GlideMedian(std::vector<double> c) { if (c.empty()) return 0; std::sort(c.begin(), c.end()); return c[c.size() / 2]; }

struct GlideProbe { double t; decltype(ContentBox()) page; int phase; bool side; float texts; };
// One glide, frame by frame as the timer makes it (a tick every 15 ms, or as soon as the previous frame is drawn when
// drawing takes longer: the glide follows the clock, not the frame count). `turnAt` >= 0: a new choice (`back`) then.
static std::vector<GlideProbe> GlideRun(const std::string& tag, BrowserSettings::TabsPosition to, double turnAt = -1, BrowserSettings::TabsPosition back = BrowserSettings::TabsPosition::Top) {
    std::vector<GlideProbe> probes; glideCosts.clear();
    SetTabsPosition(to); probes.push_back({0, ContentBox(), layoutGlide.phase, chrome.sidebar, chrome.layoutTexts}); bool turned = turnAt < 0;
    for (int guard = 0; layoutGlide.phase && guard < 600; ++guard) {
        const double next = probes.back().t + 15;
        if (!turned && next >= turnAt) {
            GlideSpin(turnAt); Layout(); const auto before = ContentBox(); const double t0 = GlideAt();
            SetTabsPosition(back); const auto after = ContentBox(); const double dt = GlideAt() - t0; turned = true;
            const float limit = (float)(1.9 * dt + 1);
            char b[260]; std::snprintf(b, sizeof b, "%s: a new choice at %.0f ms turns back from where the page is (left %.1f -> %.1f, top %.1f -> %.1f, in %.1f ms)", tag.c_str(), t0, before.left, after.left, before.top, after.top, dt);
            Expect(std::fabs(before.left - after.left) <= limit && std::fabs(before.top - after.top) <= limit, b);
            probes.push_back({GlideAt(), after, layoutGlide.phase, chrome.sidebar, chrome.layoutTexts}); continue;
        }
        GlideSpin(next); const double t = GlideAt(); GlideStep();
        probes.push_back({t, ContentBox(), layoutGlide.phase, chrome.sidebar, chrome.layoutTexts});
    }
    Expect(!layoutGlide.phase, tag + ": the glide ends (" + std::to_string((int)probes.back().t) + " ms, " + std::to_string(probes.size()) + " frames)");
    std::printf("     %s: time per frame (tick + paint): %s\n", tag.c_str(), GlideCosts(glideCosts).c_str());
    return probes;
}
// The frame at `mark` ms: a glide of its own from `from` to `to`, ticked every 15 ms up to the mark, ticked exactly at
// it, drawn, then finished (capturing never delays the frames it shows).
static void GlideMark(const std::string& tag, BrowserSettings::TabsPosition from, BrowserSettings::TabsPosition to, double mark) {
    GlideReset(from); SetTabsPosition(to);
    if (mark > 0) { while (GlideAt() + 15 < mark && layoutGlide.phase) { const double next = GlideAt() + 15; GlideStep(); GlideSpin(next); } GlideSpin(mark); }
    const double t = GlideAt(); if (mark > 0) GlideStep();
    char n[16]; std::snprintf(n, sizeof n, "-%03d", (int)std::lround(mark)); GlideFrame(tag + n, t);
    GlideFinish();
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
// The layout switches at the first tick at or after 80 ms (never before), the page where it was then.
static void GlideSwitch(const std::string& tag, const std::vector<GlideProbe>& p, const decltype(ContentBox())& rest) {
    bool still = true; int at = -1;
    for (size_t i = 1; i < p.size(); ++i) {
        if (p[i].phase == 1 && (std::fabs(p[i].page.left - rest.left) > .01f || std::fabs(p[i].page.top - rest.top) > .01f)) still = false;
        if (at < 0 && p[i].side != p[0].side) at = (int)i;
    }
    Expect(still, tag + ", before the switch: only the texts fade, the page does not move");
    const bool timed = at > 0 && p[at].t >= 79 && p[at - 1].t < 81;
    Expect(timed, tag + ": the layout switches at the first frame after the texts' 80 ms (" + (at > 0 ? std::to_string((int)p[at - 1].t) + " -> " + std::to_string((int)p[at].t) : std::string("never")) + " ms)");
    if (at > 0) { const double dt = std::max(1.0, p[at].t - p[at - 1].t); const float limit = (float)(1.9 * dt + 1);
        Expect(std::fabs(p[at].page.left - p[at - 1].page.left) <= limit && std::fabs(p[at].page.top - p[at - 1].page.top) <= limit, tag + ": at the switch the page starts from where it was"); }
    bool fading = true; for (size_t i = 1; i < p.size(); ++i) if (p[i].phase == 1 && p[i].texts > p[i - 1].texts + .001f) fading = false;
    Expect(fading, tag + ": the texts only fade out during the first 80 ms");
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
    GlideFrame("rest-top", 0);   // also warms the drawing up (first fonts, first bitmaps) before anything is timed
    GlideReset(TabsPosition::Side); const auto sideBox = ContentBox(); GlideFrame("rest-side", 0);
    Expect(chrome.sidebar && Near(sideBox.left, chrome.SidebarZoneLeft()) && Near(sideBox.top, chrome.side.bar + band), "at rest in the side panel: the page at (" + std::to_string((int)sideBox.left) + ", " + std::to_string((int)sideBox.top) + ")");
    GlideReset(TabsPosition::Top);
    SetFocus(window); keyboardFocus = NativeChrome::TabBase + current; const bool keyboardOnTab = GetFocus() == window;

    // ---- Top bar -> side panel, side panel -> top bar: the behaviour, frame by frame ----------------------------------
    std::vector<double> glideTimes;
    {   std::vector<GlideProbe> p = GlideRun("to the side", TabsPosition::Side); glideTimes.insert(glideTimes.end(), glideCosts.begin(), glideCosts.end());
        Expect(tabsSaid.text == TR(tabs_position_announce_side) && tabsSaid.activity == L"TabsPosition", "to the side: « Onglets dans le panneau latéral » said");
        GlideSwitch("to the side", p, topBox); GlideNoJump("to the side", p);
        bool monotonic = true; for (size_t i = 1; i < p.size(); ++i) if (p[i].page.left < p[i - 1].page.left - .01f || p[i].page.top > p[i - 1].page.top + .01f) monotonic = false;
        Expect(monotonic, "to the side: the page's left only grows and its top only rises (no overshoot)");
        const auto box = ContentBox();
        Expect(chrome.sidebar && Near(box.left, sideBox.left) && Near(box.top, sideBox.top) && chrome.layoutTexts == 1 && chrome.glideTop < 0 && chrome.glideButtons < 0 && chrome.glideLeft < 0 && !chrome.glidePicture && chrome.liveSide.empty(),
               "to the side, settled: the page at the column (" + std::to_string((int)box.left) + ", " + std::to_string((int)box.top) + "), every override gone");
        if (keyboardOnTab) Expect(keyboardFocus == NativeChrome::TabBase + current, "to the side: the keyboard stays on the active tab");
        else std::printf("     (the keyboard check needs the window's focus on its desktop: skipped)\n");
    }
    {   GlideReset(TabsPosition::Side); std::vector<GlideProbe> p = GlideRun("to the top", TabsPosition::Top); glideTimes.insert(glideTimes.end(), glideCosts.begin(), glideCosts.end());
        Expect(tabsSaid.text == TR(tabs_position_announce_top), "to the top: « Onglets en haut » said");
        GlideSwitch("to the top", p, sideBox); GlideNoJump("to the top", p);
        bool monotonic = true; for (size_t i = 1; i < p.size(); ++i) if (p[i].page.left > p[i - 1].page.left + .01f || p[i].page.top < p[i - 1].page.top - .01f) monotonic = false;
        Expect(monotonic, "to the top: the page's left only shrinks and its top only goes down (no overshoot)");
        const auto box = ContentBox();
        Expect(!chrome.sidebar && Near(box.left, topBox.left) && Near(box.top, topBox.top) && chrome.layoutTexts == 1 && chrome.liveAlpha == 1 && chrome.liveClip < 0 && chrome.glideLeft < 0 && !chrome.glidePicture && chrome.glideOver.empty(),
               "to the top, settled: the page back at (4, " + std::to_string((int)box.top) + "), every override gone");
    }
    // ---- A new choice half way, and one during the texts' 80 ms -------------------------------------------------------
    {   GlideReset(TabsPosition::Top); std::vector<GlideProbe> p = GlideRun("turned half way", TabsPosition::Side, 250, TabsPosition::Top);
        GlideNoJump("turned half way", p);
        const auto box = ContentBox();
        Expect(!chrome.sidebar && Near(box.left, topBox.left) && Near(box.top, topBox.top) && !chrome.glidePicture, "turned half way: back in the top bar, the page at (4, " + std::to_string((int)box.top) + ")");
    }
    {   GlideReset(TabsPosition::Top); SetTabsPosition(TabsPosition::Side); bool switched = false;
        while (GlideAt() < 30) { const double next = GlideAt() + 15; GlideStep(); GlideSpin(next); }
        const float texts = chrome.layoutTexts; SetTabsPosition(TabsPosition::Top);
        for (int guard = 0; layoutGlide.phase && guard < 600; ++guard) { const double next = GlideAt() + 15; GlideStep(); if (chrome.sidebar) switched = true; GlideSpin(next); }
        Expect(texts > .02f && texts < .98f && !switched && !layoutGlide.phase && chrome.layoutTexts == 1 && Near(ContentBox().top, topBox.top),
               "turned during the texts' 80 ms (texts at " + std::to_string(texts).substr(0, 4) + "): they come back, the layout never switches");
    }
    // ---- Frames at 0, 40, 80, 120, 200, 300, 430, 550 ms, both ways, and around a turn at 250 ms ---------------------
    for (double mark : {0.0, 40.0, 80.0, 120.0, 200.0, 300.0, 430.0, 550.0}) GlideMark("to-side", TabsPosition::Top, TabsPosition::Side, mark);
    for (double mark : {0.0, 40.0, 80.0, 120.0, 200.0, 300.0, 430.0, 550.0}) GlideMark("to-top", TabsPosition::Side, TabsPosition::Top, mark);
    for (double mark : {240.0, 260.0, 300.0, 430.0, 550.0}) {
        GlideReset(TabsPosition::Top); SetTabsPosition(TabsPosition::Side);
        while (GlideAt() + 15 < std::min(mark, 250.0)) { const double next = GlideAt() + 15; GlideStep(); GlideSpin(next); }
        if (mark > 250) { GlideSpin(250); SetTabsPosition(TabsPosition::Top); while (GlideAt() + 15 < mark && layoutGlide.phase) { const double next = GlideAt() + 15; GlideStep(); GlideSpin(next); } }
        GlideSpin(mark); const double t = GlideAt(); GlideStep();
        char n[24]; std::snprintf(n, sizeof n, "turn-%03d", (int)mark); GlideFrame(n, t); GlideFinish();
    }
    // ---- The existing panel fold on the same window, for comparison of the time per frame -----------------------------
    std::vector<double> foldTimes;
    for (auto to : {TabsPosition::Compact, TabsPosition::Side}) {
        if (to == TabsPosition::Compact) GlideReset(TabsPosition::Side);
        SetTabsPosition(to); const double start = SidebarNowMs();
        while (sidebarFold.Moving(SidebarNowMs()) && SidebarNowMs() - start < 3000) {
            const double next = SidebarNowMs() + 15; const auto a = SteadyClock::now();
            SendMessageW(window, WM_TIMER, SidebarFoldTimerId, 0); RedrawWindow(window, nullptr, nullptr, RDW_UPDATENOW); foldTimes.push_back(GlideSince(a));
            while (SidebarNowMs() < next) Sleep(1);
        }
    }
    std::printf("     time per frame, this machine (no graphics card on the test server: smoothness on a real one is not measured here):\n");
    std::printf("       glide (both ways): %s\n       the panel's fold, same window: %s\n", GlideCosts(glideTimes).c_str(), GlideCosts(foldTimes).c_str());
    Expect(!glideTimes.empty() && !foldTimes.empty() && GlideMedian(glideTimes) <= 3 * GlideMedian(foldTimes) + 5, "the glide's frames cost at most about what the panel's fold costs (median, x3 + 5 ms)");
    // ---- Reduced motion: the layout at once, a 100 ms cross-fade ------------------------------------------------------
    {   GlideReset(TabsPosition::Top); motion.SetReducedMotion(true); SetTabsPosition(TabsPosition::Side);
        const auto box = ContentBox();
        Expect(chrome.sidebar && layoutGlide.phase == 3 && chrome.glidePicture && Near(box.left, sideBox.left) && Near(box.top, sideBox.top), "reduced motion: the side panel at once, the top bar's picture over it");
        GlideFrame("reduced-000", GlideAt());
        GlideSpin(50); const double before = GlideAt(); GlideStep(); const double after = GlideAt();
        const float alpha = chrome.glideOver.empty() ? -1 : chrome.glideOver[0].alpha;
        const float hi = 1 - (float)std::clamp(before / 100, 0.0, 1.0), lo = 1 - (float)std::clamp(after / 100, 0.0, 1.0);
        Expect(alpha >= lo - .02f && alpha <= hi + .02f, "reduced motion: the picture fades linearly over 100 ms (" + std::to_string(alpha).substr(0, 4) + " at " + std::to_string((int)before) + " ms)");
        GlideFrame("reduced-050", before);
        bool late = false; double endedAt = -1;
        for (int guard = 0; layoutGlide.phase && guard < 200; ++guard) { const double next = GlideAt() + 15; const double t = GlideAt(); GlideStep(); if (!layoutGlide.phase) endedAt = t; else if (t >= 100.5) late = true; GlideSpin(next); }
        Expect(!layoutGlide.phase && !late && endedAt >= 99.5, "reduced motion: the cross-fade ends at the first frame after 100 ms (" + std::to_string((int)endedAt) + " ms)");
        GlideFrame("reduced-end", GlideAt());
        SetTabsPosition(TabsPosition::Top); GlideFinish(); motion.SetReducedMotion(false);
        Expect(!chrome.sidebar && !layoutGlide.phase, "reduced motion: back to the top bar");
    }
    glideJson << "\n]\n"; glideJson.close();
    std::printf("%s: %d checks, %d failures\n", failures ? "FAIL" : "PASS", checks, failures);
    std::fflush(stdout); TerminateProcess(GetCurrentProcess(), failures ? 1 : 0); return failures ? 1 : 0;
}
