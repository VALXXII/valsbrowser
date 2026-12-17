// QA Fenêtres 2: a native menu taller than the screen stays inside the work area (8 DIP from its edge, on the side of
// its anchor with more room, never over it) and scrolls: the wheel (160 ms glide, at once with reduced motion), the
// keyboard (arrows keep the row inside the fades, Page préc. / suiv., Début / Fin, a typed letter), the bar shown after
// a scroll and gone after its hold, UI Automation Scroll / ScrollItem and each row's place. Isolated owner window, demo
// rows, no browser / WebView2; the real cursor never takes part. Renders the board's two « Après » states.
// Usage: context_menu_scroll_test.exe <repo root> <evidence folder>
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <thread>
#include "../../src/context-menu.h"

using namespace NativeChrome;
namespace CM = NativeChrome::ContextMenu;
static int failures = 0;
static void Expect(bool ok, const char* what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++failures; }

constexpr UINT RunMessage = WM_APP + 60;
static HWND helper = nullptr;
static LRESULT CALLBACK HelperProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == RunMessage) { (*reinterpret_cast<std::function<void()>*>(l))(); return 0; }
    return DefWindowProcW(h, msg, w, l);
}
static void OnUi(std::function<void()> f) { SendMessageW(helper, RunMessage, 0, reinterpret_cast<LPARAM>(&f)); }
template <class F> static bool WaitFor(F condition, int ms = 2000) { for (int t = 0; t < ms; t += 5) { if (condition()) return true; Sleep(5); } return condition(); }

static CM::Menu menu;
static int Depth() { int d = 0; OnUi([&] { d = menu.Depth(); }); return d; }
static float View() { float v = 0; OnUi([&] { v = menu.TestView(0); }); return v; }
static float Height() { float v = 0; OnUi([&] { v = menu.TestHeight(0); }); return v; }
static float Target() { float v = 0; OnUi([&] { v = menu.TestScroll(0); }); return v; }
static float Offset() { float v = 0; OnUi([&] { v = menu.TestOffset(0); }); return v; }
static float Bar() { float v = 0; OnUi([&] { v = menu.TestBar(0, Motion::Now()); }); return v; }
static float RowTop(int row) { float v = 0; OnUi([&] { v = menu.TestRowTop(0, row); }); return v; }
static int Hover() { int v = 0; OnUi([&] { v = menu.TestHoverRow(0); }); return v; }
static void Key(WPARAM key) { OnUi([&] { menu.TestKey(key); }); }
// Where the level rests: after its 180 ms entrance (it slides 6 DIP toward its place).
static RECT Window() { WaitFor([] { bool e = true; OnUi([&] { e = menu.TestEntering(0); }); return !e; }); RECT r{}; OnUi([&] { GetWindowRect(menu.LevelWindow(0), &r); }); return r; }
static bool Near(float a, float b, float tolerance = .51f) { return std::fabs(a - b) <= tolerance; }
// The row stays whole inside the fades (the first and last rows may reach the edges).
static bool Inside(int row) {
    const float s = Target(), top = RowTop(row), bottom = top + CM::Layout::row, view = View(), max = Height() - view;
    const bool topOk = top >= s + CM::Layout::scrollFade - .5f || s <= .5f, bottomOk = bottom <= s + view - CM::Layout::scrollFade + .5f || s >= max - .5f;
    return topOk && bottomOk && top >= s - .5f && bottom <= s + view + .5f;
}

static std::vector<CM::Item> Rows(int count, int paperAt) {
    std::vector<CM::Item> items;
    for (int i = 0; i < count; ++i) {
        CM::Item item; item.id = i + 1;
        wchar_t name[32]; std::swprintf(name, 32, L"Article %02d", i + 1);
        item.label = i == paperAt ? L"Paper" : name; items.push_back(item);
    }
    return items;
}

// One Track() at `at` with `steps` running on a client thread while the modal loop pumps.
static void Run(const std::vector<CM::Item>& items, POINT at, bool reduced, std::function<void()> steps) {
    std::thread client([&] { WaitFor([] { return Depth() == 1; }); steps(); OnUi([] { menu.TestKey(VK_ESCAPE); }); });
    menu.Track(items, at, nullptr, false, reduced);
    client.join();
}

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 3) { std::fputs("usage: context_menu_scroll_test <root> <evidence folder>\n", stderr); return 2; }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW hc{}; hc.lpfnWndProc = HelperProc; hc.hInstance = instance; hc.lpszClassName = L"MenuScrollTestHelper"; RegisterClassW(&hc);
    helper = CreateWindowW(hc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, nullptr);
    WNDCLASSW oc{}; oc.lpfnWndProc = DefWindowProcW; oc.hInstance = instance; oc.lpszClassName = L"MenuScrollTestOwner"; RegisterClassW(&oc);
    HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW, oc.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, nullptr);
    const std::wstring root = argv[1], out = argv[2];
    menu.Init(instance, owner, root);
    menu.ignorePointer = true;   // the real cursor, wherever it is, must not take part

    MONITORINFO mi{sizeof(mi)}; GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi); const RECT work = mi.rcWork;
    const float k = GetDpiForWindow(owner) / 96.f; const int margin = static_cast<int>(std::lround(CM::Layout::screenMargin * k));
    std::printf("work area %ldx%ld at %.0f%%\n", work.right - work.left, work.bottom - work.top, k * 100);
    const auto tall = Rows(80, 57);   // 2570 DIP: taller than any screen here

    // 1. Anchor near the top: the menu opens under it, stops 8 DIP above the work area's bottom, and scrolls.
    const POINT high{work.left + 100, work.top + 100};
    Run(tall, high, false, [&] {
        const RECT r = Window();
        std::printf("   window %ld..%ld, view %.1f of %.1f DIP\n", r.top, r.bottom, View(), Height());
        Expect(r.bottom <= work.bottom && r.top >= work.top, "a menu taller than the screen stays inside the work area");
        Expect(std::abs(r.bottom - (work.bottom - margin)) <= 1 && r.top == high.y, "under its anchor, 8 DIP from the work area's bottom, never over the anchor");
        Expect(View() < Height() - 1, "it shows part of its rows: it scrolls");
        Expect(Target() == 0 && Bar() == 0, "at the opening: first row at the top, no bar");
        // The pointer hits rows where they are drawn.
        OnUi([] { menu.TestPointerMove(0, L"Article 03"); });
        Expect(Hover() == 2, "pointer on a row at the opening: that row");
        // The wheel: the system's lines per notch, a row each, gliding 160 ms; the bar shows.
        UINT lines = 3; SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
        const float step = lines == WHEEL_PAGESCROLL ? View() : lines * CM::Layout::row;
        OnUi([] { menu.TestWheel(0, -WHEEL_DELTA); });
        Sleep(40); const float mid = Offset();
        Expect(Near(Target(), step), "one notch down: the content goes the system's lines (one row each)");
        Expect(mid > 0 && mid < step, "it glides (not there yet 40 ms later)");
        Sleep(200);
        Expect(Near(Offset(), step) && Bar() > .99f, "after 160 ms: arrived, the bar shown");
        OnUi([] { menu.TestPointerMove(0, L"Article 10"); });
        Expect(Hover() == 9, "pointer on a row after scrolling: that row (hit test follows the offset)");
        OnUi([] { menu.TestBarTimer(0); }); Sleep(260);
        Expect(Bar() == 0, "after its hold the bar leaves (200 ms fade)");
        OnUi([] { menu.TestWheel(0, WHEEL_DELTA * 5); }); Sleep(220);
        Expect(Target() == 0 && Offset() == 0, "wheel up past the top: stops at the first row");
        // Keyboard.
        Key(VK_END); Sleep(220);
        Expect(Hover() == 79 && Near(Target(), Height() - View()), "End: the last row, at the bottom");
        Key(VK_HOME); Sleep(220);
        Expect(Hover() == 0 && Target() == 0, "Home: the first row, at the top");
        int down = 0; while (RowTop(down + 1) + CM::Layout::row <= View() - CM::Layout::scrollFade) ++down;   // the last row shown whole above the bottom fade
        for (int i = 0; i < down + 3; ++i) Key(VK_DOWN);
        Sleep(220);
        Expect(Hover() == down + 3 && Inside(down + 3) && Target() > 0, "Down past the bottom fade: the row stays whole inside the fades, the menu scrolled with it");
        const int before = Hover(); Key(VK_NEXT); Sleep(220); const int paged = Hover();
        std::printf("   Page suiv.: row %d -> %d (view %.0f DIP)\n", before, paged, View());
        Expect(paged > before && RowTop(paged) - RowTop(before) <= View() + .5f && RowTop(paged) - RowTop(before) > View() - 2 * CM::Layout::row && Inside(paged), "Page suiv.: a menu's height down, in view");
        Key(VK_PRIOR); Sleep(220);
        Expect(Hover() == before && Inside(before), "Page préc.: back a menu's height");
        Key('P'); Sleep(220);
        Expect(Hover() == 57 && Inside(57), "a typed letter: the next row starting with it (« Paper »), in view");
        // UI Automation: Scroll on the menu, ScrollItem and the place of each row.
        std::vector<Accessibility::Node> nodes; OnUi([&] { nodes = menu.AccessibleNodes(0); });
        const auto& m = nodes.at(0); const float max = Height() - View();
        Expect(m.scrollPercent >= 0 && Near(static_cast<float>(m.scrollPercent), 100 * Target() / max, .6f) && Near(static_cast<float>(m.scrollView), 100 * View() / Height(), .6f), "UIA: the menu exposes Scroll (percent and view size)");
        const Accessibility::Node* paper = nullptr; for (const auto& n : nodes) if (n.name == L"Paper") paper = &n;
        Expect(paper && paper->scrollItem && paper->position == 58 && paper->count == 80 && !paper->offscreen, "UIA: « Paper, 58 sur 80 », ScrollItem, on screen");
        Expect(nodes.size() > 1 && nodes[1].offscreen, "UIA: a row scrolled out of view is offscreen");
    });
    Expect(Depth() == 0, "Escape closes it");

    // 2. Anchor near the bottom: the side with more room is above; the menu ends at its anchor and stops 8 DIP from the top.
    const POINT low{work.left + 100, work.bottom - 100};
    Run(tall, low, false, [&] {
        const RECT r = Window();
        Expect(r.bottom == low.y && std::abs(r.top - (work.top + margin)) <= 1, "anchor near the bottom: above it, 8 DIP from the work area's top");
    });

    // 3. Reduced motion: the wheel moves at once (the fades and the bar stay).
    Run(tall, high, true, [&] {
        OnUi([] { menu.TestWheel(0, -WHEEL_DELTA); });
        Expect(Target() > 0 && Offset() == Target(), "reduced motion: the wheel moves at once");
    });

    // 4. A menu that fits keeps its former placement: flipped over a low anchor, no scrolling.
    const auto shortMenu = Rows(5, -1); const POINT low2{work.left + 100, work.bottom - 40};
    Run(shortMenu, low2, false, [&] {
        const RECT r = Window();
        Expect(r.bottom == low2.y && Near(View(), Height()), "a menu that fits above its anchor: flipped as before, no scrolling");
    });

    // 5. The board's two « Après » states (Paper « Menu plus haut que l'écran, défilement »): 40 favorites, view 616.
    const auto board = Rows(40, 17);
    for (UINT dpi : {96u, 144u}) {
        const std::wstring rest = out + L"\\menu-scroll-rest-" + std::to_wstring(dpi) + L".png", moved = out + L"\\menu-scroll-scrolled-" + std::to_wstring(dpi) + L".png";
        Expect(menu.RenderScrolledForTest(board, root, dpi, rest.c_str(), 616, 0, -1, false), "render: at the opening (bottom fade, no bar)");
        Expect(menu.RenderScrolledForTest(board, root, dpi, moved.c_str(), 616, 8 * CM::Layout::row, 17, true), "render: 8 rows down, both fades, the bar, « Paper » focused");
    }

    menu.Dispose(); DestroyWindow(owner); DestroyWindow(helper); CoUninitialize();
    if (failures) { std::fprintf(stderr, "%d context menu scroll check(s) failed\n", failures); return 1; }
    std::puts("PASS: a menu taller than the screen stays inside it and scrolls (wheel, keys, bar, UIA)");
    return 0;
}
