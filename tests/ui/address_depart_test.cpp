// QA Adresse 3 (Designer 17/12): a suggestion row taken out of history leaves without a jump. It fades in 100 ms
// (Reveal::fade) while its height goes 32 -> 0 in 160 ms on Curves::emphasized (DrawerMotion::scroll); the rows under it
// and the window's bottom follow it; « Réduire les animations »: at once. On a fixed clock (no timing luck), plus its tooltip
// and detail: « gitlab.com · 12 pages », « Retirer les 12 pages de gitlab.com (Maj+Suppr) ».
// A real (never activated) popup window off screen. Usage: address_depart_test.exe <repo root>
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <string>
#include "../../src/chrome.h"
#include "../../src/address-popup.h"

using namespace NativeChrome;
static int failures = 0;
static void Check(bool ok, const std::string& what) { if (!ok) ++failures; std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str()); }

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) { std::printf("usage: address_depart_test <repo root>\n"); return 2; }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    I18n::SetForProcess(I18n::Locale::Fr);
    HINSTANCE hi = GetModuleHandleW(nullptr);
    WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = hi; wc.lpszClassName = L"AddressDepartOwner"; RegisterClassW(&wc);
    HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"owner", WS_POPUP, -6000, -6000, 10, 10, nullptr, nullptr, hi, nullptr);
    AddressUI::Suggestions s;
    Check(s.Create(hi, owner, argv[1], {}), "suggestions popup created");
    const UINT dpi = GetDpiForWindow(owner); const float scale = dpi / 96.f;

    AddressBar::Suggestion search; search.kind = AddressBar::Kind::Search; search.text = L"git";
    AddressBar::Suggestion site; site.kind = AddressBar::Kind::Site; site.text = L"gitlab.com"; site.url = L"https://gitlab.com/"; site.host = true; site.pages = 12; site.site = L"gitlab.com";
    AddressBar::Suggestion gist; gist.kind = AddressBar::Kind::Site; gist.text = L"gist.github.com"; gist.url = L"https://gist.github.com/"; gist.site = L"github.com";
    Check(s.Note(site) == L"12 pages", "a site row's detail: « 12 pages »");
    Check(TRP(suggest_remove_site_tip, 12, std::wstring(L"gitlab.com")) == L"Retirer les 12 pages de gitlab.com (Maj+Suppr)", "a site row's ×: « Retirer les 12 pages de gitlab.com (Maj+Suppr) »");

    AddressBar::Suggestions three; three.rows = {search, site, gist};
    AddressBar::Suggestions two; two.rows = {search, gist};
    const int left = -5000, top = -5000, right = left + static_cast<int>(600 * scale);
    auto height = [&] { RECT r{}; GetWindowRect(s.Window(), &r); return (r.bottom - r.top) / scale; };

    s.Show(three, 1, L"Google", left, top, right, dpi);
    const auto t0 = Motion::Now(); s.ClockForTest(t0);
    s.Depart(1, site, false); s.Show(two, 1, L"Google", left, top, right, dpi);
    Check(s.DepartingForTest() && std::abs(s.GoneForTest(t0) - 32) < .01f && std::abs(height() - AddressUI::Layout::Height(3)) < 1.01f, "the row starts leaving at its full 32: the window has not jumped");
    float last = 32, worst = 0, at50 = -1, at100 = -1; bool down = true;
    for (int ms = 8; ms <= 160; ms += 8) {
        // The fade read while the row is still leaving: after 160 ms it is gone and its opacity reads 0 at any time.
        if (ms == 48) { at50 = s.LeavingAlphaForTest(t0 + Motion::Milliseconds(50)); at100 = s.LeavingAlphaForTest(t0 + Motion::Milliseconds(100)); }
        const auto now = t0 + Motion::Milliseconds(ms); s.ClockForTest(now); s.StepForTest();
        const float g = s.GoneForTest(now); worst = std::max(worst, last - g); down = down && g <= last + .001f; last = g;
        if (ms < 160 && std::abs(height() - (AddressUI::Layout::Height(2) + g)) > 1.01f) { down = false; std::printf("frame %d ms: window %.1f, expected %.1f\n", ms, height(), AddressUI::Layout::Height(2) + g); }
        if (ms == 48 || ms == 96) std::printf("%d ms: height left %.2f, opacity %.2f\n", ms, g, s.LeavingAlphaForTest(now));
    }
    Check(down, "the height only goes down, the window's bottom follows it frame by frame");
    Check(worst <= 12, "no jump: at most 12 DIP per 8 ms frame (" + std::to_string(worst) + ")");
    std::printf("opacity at 50 ms %.2f, at 100 ms %.2f\n", at50, at100);
    Check(at100 == 0 && at50 > .45f, "the row fades out in 100 ms");
    Check(!s.DepartingForTest() && std::abs(height() - AddressUI::Layout::Height(2)) < 1.01f, "after 160 ms: gone, the window at its two rows");
    s.ClockForTest({});

    // Reduced motion: the rows left at once.
    s.Show(three, 1, L"Google", left, top, right, dpi); s.Depart(1, site, true); s.Show(two, 1, L"Google", left, top, right, dpi);
    Check(!s.DepartingForTest() && std::abs(height() - AddressUI::Layout::Height(2)) < 1.01f, "reduced motion: removed at once");
    s.Hide(); s.Dispose(); DestroyWindow(owner); CoUninitialize();
    std::printf("%s (%d failure%s)\n", failures ? "FAIL" : "PASS", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
