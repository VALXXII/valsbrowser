// QA Fenêtres 14 (Paper « Nom long dans un menu, infobulle »): a favourite's name cut in a menu shows whole in the C5
// tooltip, beside the menu. The menu asks for it only on an opted-in row whose name is really cut (never a command), with
// the row's address under the name (a folder: the name alone, « Déplacer vers »'s indent dropped), at once from the
// keyboard, and hides it when the row changes or the menu closes. The tip: 6 right of the menu with its top on the row's
// (left when the right has less than 320 + 6 + 8), 8 inside the screen; the name on 3 lines at most then « … », the address
// broken anywhere on 2 lines at most with « … » in its middle; no fade under reduced motion. Isolated owner window, demo
// rows, no browser / WebView2; the real cursor never takes part. Renders the tip at 96 and 144 DPI.
// Usage: menu_name_tip_test.exe <repo root> <evidence folder>
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <thread>
#include <vector>
#include "../../src/context-menu.h"
#include "../../src/tooltip.h"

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
struct Call { RECT row; std::wstring name, detail; bool keyboard; };
static std::vector<Call> calls;
static size_t Calls() { size_t n = 0; OnUi([&] { n = calls.size(); }); return n; }
static Call Last() { Call c{}; OnUi([&] { if (!calls.empty()) c = calls.back(); }); return c; }

static void Run(const std::vector<CM::Item>& items, POINT at, std::function<void()> steps) {
    std::thread client([&] { WaitFor([] { return Depth() == 1; }); WaitFor([] { bool e = true; OnUi([&] { e = menu.TestEntering(0); }); return !e; }); steps(); OnUi([] { menu.TestKey(VK_ESCAPE); }); });
    menu.Track(items, at, nullptr, false, false);
    client.join();
}

static const std::wstring longName = L"Réforme des retraites : ce que change le texte adopté pour les salariés du privé, les fonctionnaires, "
                                     L"les indépendants et les régimes spéciaux, avec les dates d'entrée en vigueur et les simulateurs";
static const std::wstring longAddress = L"lemonde.fr/economie/article/2026/12/02/reforme-des-retraites-ce-que-change-le-texte-adopte-pour-les-salaries-"
                                        L"du-prive-et-les-fonctionnaires_6612345_3234.html";
static const std::wstring longCommand = L"Une commande au nom très long qui ne tient pas dans la ligne du menu, jamais d'infobulle pour elle";
static const std::wstring longFolder = L"Dossier des articles à lire plus tard sur l'économie, la politique et la culture, rangés par semaine";

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 3) { std::fputs("usage: menu_name_tip_test <root> <evidence folder>\n", stderr); return 2; }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW hc{}; hc.lpfnWndProc = HelperProc; hc.hInstance = instance; hc.lpszClassName = L"MenuNameTipTestHelper"; RegisterClassW(&hc);
    helper = CreateWindowW(hc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, nullptr);
    WNDCLASSW oc{}; oc.lpfnWndProc = DefWindowProcW; oc.hInstance = instance; oc.lpszClassName = L"MenuNameTipTestOwner"; RegisterClassW(&oc);
    HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW, oc.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, nullptr);
    const std::wstring root = argv[1], out = argv[2];
    MONITORINFO mi{sizeof(mi)}; GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi); const RECT work = mi.rcWork;
    const float k = GetDpiForWindow(owner) / 96.f; auto px = [&](float dip) { return static_cast<int>(std::lround(dip * k)); };

    // 1. Placement (pure): right of the menu, top on the row; left when the right is short; 8 inside the area.
    {
        const RECT area{0, 0, 1280, 976}; const SIZE size{320, 116}; const int room = 320 + 6 + 8;
        auto at = TooltipPlacement::Beside({100, 200, 400, 232}, size, area, 6, 8, room).at;
        Expect(at.x == 406 && at.y == 200, "beside: 6 right of the menu, top on the row's top");
        at = TooltipPlacement::Beside({600, 200, 1280 - room, 232}, size, area, 6, 8, room).at;
        Expect(at.x == 1280 - room + 6, "beside: exactly 320 + 6 + 8 of room on the right: still right");
        at = TooltipPlacement::Beside({600, 200, 1280 - room + 1, 232}, size, area, 6, 8, room).at;
        Expect(at.x == 600 - 6 - 320 && at.y == 200, "beside: less room on the right: 6 left of the menu, same height");
        at = TooltipPlacement::Beside({100, 940, 400, 972}, size, area, 6, 8, room).at;
        Expect(at.y == 976 - 8 - 116, "beside: a row near the bottom: the tip stays 8 inside the screen");
        at = TooltipPlacement::Beside({4, 200, 1200, 232}, size, area, 6, 8, room).at;
        Expect(at.x == 8, "beside: no room on either side: 8 inside the screen's left edge");
    }

    // 2. The menu: only an opted-in row whose name is cut asks for the tip.
    menu.Init(instance, owner, root);
    menu.ignorePointer = true;
    menu.onNameTip = [](RECT row, const std::wstring& name, const std::wstring& detail, bool keyboard) { calls.push_back({row, name, detail, keyboard}); };
    std::vector<CM::Item> items;
    { auto all = CM::Command(1, L"Ouvrir les 4 favoris"); all.icon = L"open-out"; items.push_back(all); items.push_back(CM::Separator()); }
    { auto a = CM::Command(2, longName); a.icon = L"favicon"; a.help = longAddress; a.nameTip = true; items.push_back(a); }
    { auto a = CM::Command(3, L"Paper"); a.icon = L"favicon"; a.help = L"paper.design"; a.nameTip = true; items.push_back(a); }
    { auto c = CM::Command(4, longCommand); c.icon = L"star"; items.push_back(c); }
    { auto f = CM::Command(5, L"    " + longFolder); f.icon = L"folder-closed"; f.folderName = true; f.help = L"12 favoris"; f.nameTip = true; items.push_back(f); }
    const POINT at{work.left + 100, work.top + 100};
    Run(items, at, [&] {
        RECT w{}; OnUi([&] { GetWindowRect(menu.LevelWindow(0), &w); });
        OnUi([] { menu.TestPointerMove(0, longName); });
        Call c = Last();
        Expect(Calls() == 1 && c.name == longName && c.detail == longAddress && !c.keyboard, "pointer on a favourite whose name is cut: the tip asked, whole name, its address, after the delay");
        Expect(c.row.left == w.left && c.row.right == w.right && c.row.top == w.top + px(46) && c.row.bottom == w.top + px(46 + 32), "the tip's target: the menu's width at the row's height");
        OnUi([] { menu.TestPointerMove(0, L"Paper"); });
        Expect(Calls() == 2 && Last().name.empty(), "a favourite whose name fits: no tip (the shown one goes)");
        const size_t before = Calls();
        OnUi([] { menu.TestPointerMove(0, longCommand); });
        bool commandTip = false; OnUi([&] { for (size_t i = before; i < calls.size(); ++i) commandTip = commandTip || !calls[i].name.empty(); });
        Expect(!commandTip, "a command whose label is cut: never a tip");
        OnUi([] { menu.TestHover(0, longName, true); });
        Expect(Last().name == longName && Last().keyboard, "the keyboard on a cut name: the tip at once");
        OnUi([] { menu.TestPointerMove(0, L"    " + longFolder); });
        Expect(Last().name == longFolder && Last().detail.empty(), "a folder row (« Déplacer vers »): its name alone, without the indent");
    });
    Expect(Depth() == 0 && Last().name.empty(), "Échap closes the menu and its tip");
    menu.onNameTip = nullptr; menu.Dispose();

    // 3. The tip itself (C5, menu-name variant).
    Tooltip::Tip tip; Expect(tip.Create(instance, owner, root), "tooltip created");
    Tooltip::Content c{longName, L"", longAddress}; c.menuName = true;
    Expect(tip.RenderContentForTest(root, c, (out + L"\\menu-name-tip-96.png").c_str(), 96), "render at 96 DPI");
    Expect(tip.RenderContentForTest(root, c, (out + L"\\menu-name-tip-144.png").c_str(), 144), "render at 144 DPI");
    const SIZE s = tip.SizeDip(); const std::wstring shownName = tip.ShownLabelForTest(), shownAddress = tip.ShownDetailForTest();
    std::printf("   tip %ldx%ld DIP\n   name: %ls\n   address: %ls\n", s.cx, s.cy, shownName.c_str(), shownAddress.c_str());
    Expect(s.cx <= 320 && s.cy == 2 + 12 + 3 * 20 + 2 + 2 * 20, "a long name and address: 320 wide at most, 3 name lines + 2 address lines, padding 6");
    Expect(shownName.size() > 1 && shownName.back() == L'…' && longName.compare(0, shownName.size() - 1, shownName, 0, shownName.size() - 1) == 0, "the name: its start, then « … »");
    const size_t dots = shownAddress.find(L'…');
    Expect(dots != std::wstring::npos && dots > 0 && dots + 1 < shownAddress.size() && longAddress.compare(0, dots, shownAddress, 0, dots) == 0 &&
           longAddress.size() >= shownAddress.size() - dots - 1 && longAddress.compare(longAddress.size() - (shownAddress.size() - dots - 1), std::wstring::npos, shownAddress, dots + 1) == 0,
           "the address: its start and its end, « … » in the middle");
    Tooltip::Content shortTip{L"Paper : le design au service du code", L"", L"paper.design"}; shortTip.menuName = true;
    tip.RenderContentForTest(root, shortTip, (out + L"\\menu-name-tip-short-96.png").c_str(), 96);
    Expect(tip.SizeDip().cy == 2 + 12 + 20 + 2 + 20 && tip.ShownLabelForTest() == shortTip.label && tip.ShownDetailForTest() == shortTip.detail, "a name and an address that fit: whole, one line each");
    // Beside the menu, on screen.
    const RECT row{work.left + 100, work.top + 200, work.left + 400, work.top + 200 + px(32)};
    tip.Show(c, row); RECT r{}; GetWindowRect(tip.Window(), &r);
    Expect(r.left == row.right + px(6) && r.top == row.top, "shown: 6 right of the menu, top on the row's top");
    tip.Hide(); Expect(IsWindowVisible(tip.Window()) != FALSE, "hidden with motion: it fades (still on screen at once)");
    tip.HideNow();
    tip.SetReducedMotion(true); tip.Show(c, row);
    BYTE alpha = 0; DWORD flags = 0; GetLayeredWindowAttributes(tip.Window(), nullptr, &alpha, &flags);
    Expect(alpha == 255, "reduced motion: shown at once, no fade in");
    tip.Hide(); Expect(IsWindowVisible(tip.Window()) == FALSE, "reduced motion: gone at once, no fade out");
    tip.Dispose();

    DestroyWindow(owner); DestroyWindow(helper); CoUninitialize();
    if (failures) { std::fprintf(stderr, "%d menu name tooltip check(s) failed\n", failures); return 1; }
    std::puts("PASS: a favourite's name cut in a menu shows whole beside it");
    return 0;
}
