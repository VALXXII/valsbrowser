// The moving sound icon is drawn by the browser window at each of its ~14 steps a second, and by nothing else. Its own
// surface (src/audio-icon-layer.h, 22 Dec 2026) is off (AudioLayerUsed): each time it took over, the icon was missing for one
// picture. On src/main.cpp's own window procedure, shown on a Windows desktop of its own that is never displayed:
//   1. a tab plays sound: the window paints the icon at its usual rhythm, in the top bar, the side column and the compact
//      column; the surface never exists, and no other window is touched (the closed dialogs got their opacity again at each
//      step: most of the cost);
//   2. the icon rests while nobody can see it (minimised, hidden, session locked) and moves again after; covered by
//      another window it goes on, because nothing announces the return (it came back on an old step, then jumped);
//      silence and reduced motion leave a still icon;
//   3. the button keeps its place;
//   4. every step (intro, 72 of the loop, outro) at 100, 125, 150 and 200 %, in both layouts, at rest, under the pointer
//      and pressed: the window's own picture always holds the glyph; <out>\step-*.png;
//   5. the dialogs, tooltip and toasts, whose opacity is no longer sent when it does not change, still open, fade and go.
// Usage: icon_layer_test <repo root> <out folder>
// Linked with the browser's manifest (icon_layer_test.rc): without it Windows refuses a layered child window.
#include <windows.h>
#include <cstdio>
// Every call that makes Windows draw, move or blend a window again is counted, unless it asks the browser window for the
// icon's own rectangle: the closed dialogs got their opacity again at each step (14 % of a core on the test server, and a
// new composition each time).
static int otherWindows = 0, iconAsked = 0; static const char* lastOther = ""; static bool (*isIcon)(HWND, const RECT*) = nullptr;
static void Touch(HWND, const char* call) { ++otherWindows; lastOther = call; }
static BOOL WINAPI CountedAlpha(HWND h, COLORREF k, BYTE a, DWORD f) { Touch(h, "SetLayeredWindowAttributes"); return SetLayeredWindowAttributes(h, k, a, f); }
static BOOL WINAPI CountedPos(HWND h, HWND z, int x, int y, int w, int t, UINT f) { Touch(h, "SetWindowPos"); return SetWindowPos(h, z, x, y, w, t, f); }
static BOOL WINAPI CountedShow(HWND h, int c) { Touch(h, "ShowWindow"); return ShowWindow(h, c); }
static bool tellPaints = false;
static BOOL WINAPI CountedInvalidate(HWND h, const RECT* r, BOOL e) { if (isIcon && isIcon(h, r)) { ++iconAsked; return InvalidateRect(h, r, e); } Touch(h, "InvalidateRect"); if (tellPaints) { if (r) std::printf("     asked to paint: %ld,%ld %ld,%ld\n", r->left, r->top, r->right, r->bottom); else std::puts("     asked to paint: all"); } return InvalidateRect(h, r, e); }
static BOOL WINAPI CountedRedraw(HWND h, const RECT* r, HRGN g, UINT f) { Touch(h, "RedrawWindow"); return RedrawWindow(h, r, g, f); }
static BOOL WINAPI CountedLayer(HWND h, HDC d, POINT* p, SIZE* s, HDC m, POINT* q, COLORREF k, BLENDFUNCTION* b, DWORD f) { Touch(h, "UpdateLayeredWindow"); return UpdateLayeredWindow(h, d, p, s, m, q, k, b, f); }
#define SetLayeredWindowAttributes CountedAlpha
#define SetWindowPos CountedPos
#define ShowWindow CountedShow
#define InvalidateRect CountedInvalidate
#define RedrawWindow CountedRedraw
#define UpdateLayeredWindow CountedLayer
#include "../../src/main.cpp"
#include <cstdio>
#if __has_include("../../src/audio-icon-layer.h")
#define ICON_HAS_LAYER 1
#endif

static int failures = 0, checks = 0;
static void Expect(bool ok, const std::string& what) { ++checks; std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str()); if (!ok) ++failures; }
static void Pump(int ms) {
    const ULONGLONG end = GetTickCount64() + ms; MSG m;
    do { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(2); } while (GetTickCount64() < end);
}
static HWND IconSurface() { return FindWindowExW(window, nullptr, L"BrowserSoundIcon", nullptr); }   // shown or not: it must never exist
#ifdef ICON_HAS_LAYER
static long long IconSteps() { return (long long)audioLayer.updates; }
#else
static long long IconSteps() { return 0; }
#endif
static void Sound(Tab& t, bool on) {
    const auto now = NativeChrome::Motion::Now(); t.audio.site = L"video.test"; t.audio.report.playing = on ? 1 : 0; t.audio.report.video = on ? 1 : 0; t.audio.report.longest = on ? 600 : 0;
    t.audio.SetAudible(on, now); RefreshAudio();
}
struct Count { int paints; long long steps; int others, asked; };   // steps: pictures handed to the surface (none while it is off)
static Count During(int ms) { const int p = chromePaints, o = otherWindows, a = iconAsked; const long long s = IconSteps(); Pump(ms); return {chromePaints - p, IconSteps() - s, otherWindows - o, iconAsked - a}; }
static std::string Say(const Count& c) { return std::to_string(c.paints) + " window paints, " + std::to_string(c.asked) + " asked for the icon alone, " + std::to_string(c.steps) + " pictures on a surface, " + std::to_string(c.others) + " other calls" + (c.others ? std::string(" (last: ") + lastOther + ")" : ""); }

#ifdef ICON_HAS_LAYER
static bool SavePixels(IWICImagingFactory* wic, const std::wstring& path, std::vector<uint32_t>& px, UINT w, UINT h) {
    IWICBitmap* bmp = nullptr; IWICStream* stream = nullptr; IWICBitmapEncoder* enc = nullptr; IWICBitmapFrameEncode* frame = nullptr; bool saved = false;
    if (SUCCEEDED(wic->CreateBitmapFromMemory(w, h, GUID_WICPixelFormat32bppPBGRA, w * 4, (UINT)(px.size() * 4), reinterpret_cast<BYTE*>(px.data()), &bmp)) && SUCCEEDED(wic->CreateStream(&stream)) &&
        SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) && SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) && SUCCEEDED(enc->Initialize(stream, WICBitmapEncoderNoCache)) &&
        SUCCEEDED(enc->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->WriteSource(bmp, nullptr)) && SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit())) saved = true;
    if (frame) frame->Release(); if (enc) enc->Release(); if (stream) stream->Release(); if (bmp) bmp->Release(); return saved;
}
// Every step of the animation, the window's own picture against window + surface.
static void Steps(const std::wstring& out, UINT dpi, bool side, int pointer) {
    using namespace NativeChrome; Chrome c; const float W = 900, H = 520;
    if (FAILED(c.InitOffscreen(base, dpi, W, H))) { Expect(false, "offscreen chrome at " + std::to_string(dpi)); return; }
    Motion::State m; c.SetMotion(&m); c.sidebar = side; c.audioShown = true; const std::vector<std::wstring> titles{L"Un onglet"};
    const auto T = Motion::Now(); auto at = [&](double ms) { return T + std::chrono::duration_cast<Motion::Clock::duration>(std::chrono::duration<double, std::milli>(ms)); };
    if (pointer) m.SetInteraction('V', pointer > 1 ? 'V' : 0, T - std::chrono::seconds(2));
    c.audioIcon.Show(true, T - std::chrono::seconds(5)); c.audioIcon.Update(true, T, false);
    std::vector<double> when; for (int i = 0; i < 24; ++i) when.push_back(i * 400.0 / 24 + 4); for (int f = 0; f < Audio::Icon::Loop; ++f) when.push_back(400 + (f + .5) * Audio::Icon::LoopMs / Audio::Icon::Loop);
    int worst = 0, off = 0, steps = 0, moved = 0, least = 1 << 30; std::vector<uint32_t> sheet; UINT sw = 0, sh = 0; std::vector<uint32_t> before; const float s = dpi / 96.f;
    auto one = [&](double ms) {
        const auto now = at(ms); c.audioIcon.Settle(now); const auto pose = c.audioIcon.At(now); if (pose.frame < 0) return; ++steps;
        c.audioOnLayer = false; c.Paint(titles, 0, L"", false, pointer ? 'V' : 0, 0, nullptr, now); const auto box = c.RegionRect('V');
        const LONG l = (LONG)std::floor(box.left * s), t = (LONG)std::floor(box.top * s); const UINT w = (UINT)((LONG)std::ceil(box.right * s) - l), h = (UINT)((LONG)std::ceil(box.bottom * s) - t);
        std::vector<uint32_t> whole(w * h), bare(w * h), glyph; const bool a = c.CopySurface(l, t, w, h, whole.data());
        c.audioOnLayer = true; c.Paint(titles, 0, L"", false, pointer ? 'V' : 0, 0, nullptr, now); const bool b = c.CopySurface(l, t, w, h, bare.data()); c.audioOnLayer = false;
        const bool g = c.RenderAudioGlyph(pose, c.AudioLook(pose, c.audioState), box, {l, t}, w, h, glyph); if (!a || !b || !g) { worst = 999; return; }
        bool same = true; int lit = 0; for (size_t i = 0; i < whole.size(); ++i) { int d = 0; for (int k = 0; k < 24; k += 8) d = std::max(d, std::abs((int)((whole[i] >> k) & 255) - (int)((bare[i] >> k) & 255))); lit += d > 24; } least = std::min(least, lit);
        for (size_t i = 0; i < whole.size(); ++i) { uint32_t mix = 0; const uint32_t al = glyph[i] >> 24;
            for (int k = 0; k < 24; k += 8) { const int v = std::min(255, (int)((glyph[i] >> k) & 255) + (int)((((bare[i] >> k) & 255) * (255 - al) + 127) / 255)), d = std::abs(v - (int)((whole[i] >> k) & 255)); mix |= (uint32_t)v << k; if (d > 1) ++off; worst = std::max(worst, d); }
            bare[i] = mix | 0xFF000000u; whole[i] |= 0xFF000000u; if (!before.empty() && before[i] != whole[i]) same = false; }
        if (!before.empty() && !same) ++moved; before = whole; sw = w; sh = h; sheet.insert(sheet.end(), whole.begin(), whole.end()); sheet.insert(sheet.end(), bare.begin(), bare.end());
    };
    for (double ms : when) one(ms);
    c.audioIcon.Update(false, at(5410), false); for (int i = 0; i < 24; ++i) one(10400 + i * 400.0 / 24 + 4);
    const std::string name = std::to_string(dpi * 100 / 96) + " %, " + (side ? "side column" : "top bar") + (pointer == 0 ? ", at rest" : pointer == 1 ? ", under the pointer" : ", pressed");
    Expect(steps >= 110 && moved > 60 && least >= 30 * s * s, name + ": the window's own picture holds the icon at each of the " + std::to_string(steps) + " steps (at least " + std::to_string(least) + " pixels)");
    Expect(worst <= 1, name + ": " + std::to_string(steps) + " steps, largest difference " + std::to_string(worst) + " of 255 (" + std::to_string(off) + " channels over 1)");
    if (!sheet.empty() && sw) {   // one row a step: before | after
        const UINT rows = (UINT)(sheet.size() / (sw * sh * 2)); std::vector<uint32_t> img((size_t)sw * 2 * sh * rows);
        for (UINT r = 0; r < rows; ++r) for (UINT v = 0; v < 2; ++v) for (UINT y = 0; y < sh; ++y) memcpy(&img[((size_t)r * sh + y) * sw * 2 + v * sw], &sheet[((size_t)r * 2 + v) * sw * sh + (size_t)y * sw], sw * 4);
        SavePixels(c.Imaging(), out + L"\\step-" + std::to_wstring(dpi * 100 / 96) + (side ? L"-side" : L"-top") + (pointer == 0 ? L"" : pointer == 1 ? L"-hover" : L"-press") + L".png", img, sw * 2, sh * rows); }
    c.SetMotion(nullptr);
}
#endif

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 3) { std::fputs("usage: icon_layer_test <repo root> <out folder>\n", stderr); return 2; }
    base = argv[1]; const std::wstring out = argv[2]; std::filesystem::create_directories(out);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const std::wstring deskName = L"BrowserIconLayer" + std::to_wstring(GetCurrentProcessId());
    HDESK desk = CreateDesktopW(deskName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk || !SetThreadDesktop(desk)) { std::fprintf(stderr, "FAIL: own desktop (%lu)\n", GetLastError()); return 1; }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); instance = GetModuleHandleW(nullptr);
    dataDir = out + L"\\data"; std::filesystem::create_directories(dataDir); logFile = out + L"\\icon-layer.log"; std::filesystem::remove(logFile);
    for (auto name : NativeChrome::FontFiles) AddFontResourceExW((base + L"\\assets\\fonts\\" + name).c_str(), FR_PRIVATE, nullptr);
    paper = CreateSolidBrush(BG);
    WNDCLASSW wc{}; wc.lpfnWndProc = WndProc; wc.hInstance = instance; wc.lpszClassName = L"IconLayerTest"; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); RegisterClassW(&wc);
    const UINT sys = GetDpiForSystem();
    CreateWindowW(wc.lpszClassName, L"browser", WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN,
                  MulDiv(60, sys, 96), MulDiv(60, sys, 96), MulDiv(1100, sys, 96), MulDiv(700, sys, 96), nullptr, nullptr, instance, nullptr);
    if (!window) { std::fputs("FAIL: window\n", stderr); return 1; }
    NativeUI::ConfigureFullClientFrame(window); NativeUI::RoundNatively(window);
    if (FAILED(chrome.Init(window, base))) { std::fputs("FAIL: chrome\n", stderr); return 1; }
    motion.SetReducedMotion(false); chrome.SetMotion(&motion); UpdateFont();
    CreateDownloadPanel(); CreateSettingsPanel(); CreateHistoryPanel(); CreateBookmarkSurfaces(); CreateElementSurfaces();
    for (int i = 0; i < 3; ++i) { auto t = std::make_shared<Tab>(); t->title = L"Onglet " + std::to_wstring(i + 1); t->home = false; t->uri = L"https://video.test/"; t->revealed = true; t->usedAt = ++useClock; pages.push_back(t); }
    current = 1; using BrowserSettings::TabsPosition; settings.tabsPosition = TabsPosition::Top; ApplyLayout();
    isIcon = [](HWND h, const RECT* r) { if (h != window || !r || !chrome.audioShown) return false; const RECT icon = ChromePx(chrome.AudioIconDirty()); return EqualRect(r, &icon) != FALSE; };
    ShowWindow(window, SW_SHOWNORMAL); Layout(); Pump(1200);

    // ---- 1. A playing sound: the window draws each step, nothing else moves ----------------------------------------------
    // One paint for each step, asked for the icon's rectangle alone; the 72 steps last 5 s.
    auto drawn = [](const Count& c, int least, int most) { return !IconSurface() && c.steps == 0 && c.others == 0 && c.paints >= least && c.paints <= most && c.asked >= c.paints; };
    const Count quiet = During(1500); Expect(quiet.paints == 0, "no sound: nothing is painted (" + Say(quiet) + ")");
    const struct { TabsPosition p; const char* name; } layouts[] = {{TabsPosition::Top, "top bar"}, {TabsPosition::Side, "side column"}, {TabsPosition::Compact, "compact column"}};
    Sound(*pages[0], true);
    for (auto& l : layouts) {
        settings.tabsPosition = l.p; ApplyLayout(); Layout(); Pump(2200); const Count c = During(3000); const std::string what = std::string(l.name) + ": 3 s of sound, " + Say(c);
        const bool shown = chrome.RegionRect('V').right > chrome.RegionRect('V').left;
        std::printf("     %s, %s\n", what.c_str(), shown ? "button shown" : "no sound button in this layout");
        Expect(c.others == 0, what + ": no other window is touched for the icon");
        Expect(!IconSurface() && c.steps == 0, what + ": the icon has no surface of its own");
        if (shown) Expect(drawn(c, 38, 46), what + ": the window draws the icon at its rhythm (72 steps in 5 s)"); else Expect(c.paints == 0, what + ": no button, nothing is painted");
    }
    settings.tabsPosition = TabsPosition::Top; ApplyLayout(); Layout(); Pump(1200);

    // ---- 3. The button -----------------------------------------------------------------------------------------------------
    { const auto b = chrome.RegionRect('V'); Expect(b.right > b.left && chrome.Hit((b.left + b.right) / 2, (b.top + b.bottom) / 2) == 'V', "the button is where it was"); }

    // ---- 2. At rest while nobody can see it ------------------------------------------------------------------------------
    auto rests = [&](const std::string& what, int settle) { Pump(settle); const Count c = During(1500); Expect(c.steps == 0 && c.paints == 0, what + ": the icon rests (" + Say(c) + ")"); };
    auto moves = [&](const std::string& what) { Pump(1300); const Count c = During(1500); Expect(drawn(c, 18, 24), what + ": it moves again (" + Say(c) + ")"); };
    ShowWindow(window, SW_MINIMIZE); rests("minimised", 600); ShowWindow(window, SW_RESTORE); moves("restored");
    ShowWindow(window, SW_HIDE); rests("hidden", 600); ShowWindow(window, SW_SHOWNORMAL); moves("shown");
    SendMessageW(window, 0x02B1, 7, 0); rests("session locked", 200); SendMessageW(window, 0x02B1, 8, 0); moves("unlocked");
    {   RECT r{}; GetWindowRect(window, &r); WNDCLASSW oc{}; oc.lpfnWndProc = DefWindowProcW; oc.hInstance = instance; oc.lpszClassName = L"IconTestCover"; RegisterClassW(&oc);   // not STATIC: it lets hits through
        HWND over = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"IconTestCover", L"", WS_POPUP | WS_VISIBLE, r.left - 10, r.top - 10, r.right - r.left + 20, r.bottom - r.top + 20, nullptr, nullptr, instance, nullptr);
        Pump(700); const Count c = During(1500); Expect(drawn(c, 18, 24), "covered by another window: it goes on (" + Say(c) + ")"); DestroyWindow(over); moves("uncovered"); }
    fullscreen.browser = true; Layout(); Pump(300); fullscreen.browser = false; Layout(); moves("out of full screen");
    motion.SetReducedMotion(true); RefreshAudio(); Pump(300); { const Count c = During(1500); Expect(!IconSurface() && c.paints == 0 && c.steps == 0, "reduced motion: a still icon drawn by the window (" + Say(c) + ")"); }
    motion.SetReducedMotion(false); RefreshAudio(); moves("motion back");
    Sound(*pages[0], false); Pump(7800); { const Count c = During(1500); Expect(!IconSurface() && c.paints == 0 && c.steps == 0, "silence: the still icon, drawn by the window (" + Say(c) + ")"); }
    Sound(*pages[2], true); moves("another tab plays");

    // ---- 5. Dialogs, tooltip and toast fade as before (the icon moves meanwhile) -------------------------------------------
    struct Fade { std::vector<int> panel, veil; };
    auto alphaOf = [](HWND h) { BYTE a = 0; DWORD f = 0; if (!h || !(GetWindowLongW(h, GWL_STYLE) & WS_VISIBLE)) return -1; return GetLayeredWindowAttributes(h, nullptr, &a, &f) && (f & LWA_ALPHA) ? (int)a : 255; };   // -1: not on screen
    auto watch = [&](HWND panel, HWND veil, int ms) { Fade f; const ULONGLONG end = GetTickCount64() + ms; do { f.panel.push_back(alphaOf(panel)); f.veil.push_back(alphaOf(veil)); Pump(4); } while (GetTickCount64() < end); return f; };
    auto text = [](std::vector<int> v) { v.erase(std::unique(v.begin(), v.end()), v.end()); std::string s; for (int a : v) s += (s.empty() ? "" : " ") + std::to_string(a); return s; };
    auto rising = [](const std::vector<int>& v, int top) { return std::is_sorted(v.begin(), v.end()) && v.front() < top / 2 && v.back() == top && std::count_if(v.begin(), v.end(), [&](int a) { return a > 0 && a < top; }) > 0; };
    auto falling = [](const std::vector<int>& v, int top) { return std::is_sorted(v.rbegin(), v.rend()) && v.back() == -1 && std::count_if(v.begin(), v.end(), [&](int a) { return a > 0 && a < top; }) > 0; };
    for (int round = 1; round <= 3; ++round) {
        int answers = 0; const std::string what = "dialog, time " + std::to_string(round);
        Expect(modal.Show(NativeChrome::Modal::ConfirmSpec(L"video.test", L"Quitter ?"), PageScreenRect(), [&](const NativeChrome::Modal::Result&) { ++answers; }), what + ": opens");
        Fade in = watch(modal.Window(), modal.Scrim(), 420);
        Expect(rising(in.panel, 255), what + ": the panel fades in (" + text(in.panel) + ")"); Expect(rising(in.veil, 102), what + ": the veil fades in to 40 % (" + text(in.veil) + ")");
        modal.Finish(0); Fade go = watch(modal.Window(), modal.Scrim(), 420);
        Expect(falling(go.panel, 255) && falling(go.veil, 102) && answers == 1, what + ": both fade out, then go (" + text(go.panel) + " / " + text(go.veil) + ")");
        if (round == 2) Pump(600);   // reopened at once, then after a rest
    }
    {   RECT p = PageScreenRect(), at{p.left + 40, p.top + 40, p.left + 80, p.top + 70}; NativeChrome::Tooltip::Content c; c.label = L"Info-bulle";
        for (int round = 1; round <= 2; ++round) { chromeTip.Show(c, at, &p); Fade in = watch(chromeTip.Window(), nullptr, 1500); chromeTip.Hide(); Fade go = watch(chromeTip.Window(), nullptr, 500);
            Expect(in.panel.back() == 255 && go.panel.back() == -1, "tooltip, time " + std::to_string(round) + ": appears and goes (" + text(in.panel) + " / " + text(go.panel) + ")"); } }
    // The bar may still settle (the pointer's or the focus' own fade): it ends, and only the icon goes on.
    {   Count c{}; int tries = 0; tellPaints = true; do { c = During(1500); std::printf("     after the dialogs, %d: %s\n", ++tries, Say(c).c_str()); } while (tries < 6 && !drawn(c, 18, 24)); tellPaints = false;
        Expect(drawn(c, 18, 24), "after the dialogs: it moves again, nothing else does (" + Say(c) + ")"); }

#ifdef ICON_HAS_LAYER
    // ---- 4. The same picture, step by step -------------------------------------------------------------------------------
    for (UINT dpi : {96u, 120u, 144u, 192u}) for (int side = 0; side < 2; ++side) for (int pointer = 0; pointer < 3; ++pointer) Steps(out, dpi, side != 0, pointer);
    Expect(!audioLayer.Window() && !audioLayer.updates, "from start to end: the surface was never created");
#endif
    std::printf("%s: %d checks, %d failures\n", failures ? "FAIL" : "PASS", checks, failures);
    std::fflush(stdout); TerminateProcess(GetCurrentProcess(), failures ? 1 : 0); return failures ? 1 : 0;
}
