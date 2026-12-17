// Renders the context toasts that are not long errors (C8 status one line, in progress, brief, A7 card, P04 profile
// card, a one-line error) at 100 / 125 / 150 % into a folder, with only the API main already had: compiled once
// against main and once against the branch, the PNGs must be identical (Designer 17/12: one-line toasts and toasts that
// are not errors unchanged to the pixel). Usage: toast_render_compare.exe <repo root> <output folder>
#include "../../src/context-toast.h"
#include <cstdio>

using namespace NativeChrome;
static LRESULT CALLBACK OwnerProc(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcW(h, m, w, l); }

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) { std::printf("usage: toast_render_compare <repo root> <output folder>\n"); return 2; }
    const std::wstring root = argv[1], out = argv[2];
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{}; wc.lpfnWndProc = OwnerProc; wc.hInstance = instance; wc.lpszClassName = L"ToastCompareOwner"; RegisterClassW(&wc);
    HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"owner", WS_POPUP, -6000, -6000, 1200, 800, nullptr, nullptr, instance, nullptr);
    ShowWindow(owner, SW_SHOWNOACTIVATE);
    const float scale = PopupKit::Dpi(owner) / 96.f;
    RECT page{-6000, -6000 + static_cast<LONG>(81 * scale), -6000 + 1200, -6000 + 800};
    CreateDirectoryW(out.c_str(), nullptr);
    ContextToast::Toast t; if (!t.Create(instance, owner, root)) { std::printf("FAIL toast not created\n"); return 1; }
    t.SetReducedMotion(true);
    int failures = 0, renders = 0;
    auto shot = [&](const ContextToast::Spec& s, const wchar_t* name) {
        t.HideNow(); t.Show(s, page, [](bool) {}); t.Frame(Motion::Now() + Motion::Milliseconds(1000));
        for (UINT dpi : {96u, 120u, 144u}) {
            const std::wstring file = out + L"/" + name + L"-" + std::to_wstring(dpi) + L".png";
            if (t.RenderForTest(root, file.c_str(), dpi)) ++renders; else { ++failures; std::printf("FAIL render %ls\n", file.c_str()); }
        }
    };
    for (auto lang : {I18n::Locale::Fr, I18n::Locale::En}) {
        I18n::SetForProcess(lang); const std::wstring l = lang == I18n::Locale::En ? L"en-" : L"fr-";
        shot(ContextToast::PageSavedSpec(L"Cuivre — Wikipédia.html"), (l + L"page-saved").c_str());
        shot(ContextToast::SavingSpec(.42f), (l + L"saving").c_str());
        shot(ContextToast::BriefSpec(TR(toast_page_saved), ContextToast::Icon::Link), (l + L"brief").c_str());
        shot(ContextToast::TabLimitSpec(128), (l + L"tab-limit-card").c_str());
        shot(ContextToast::PartialRestoreSpec(5, 128), (l + L"partial-restore-card").c_str());
        shot(ContextToast::SaveFailedSpec(L"Disque plein"), (l + L"save-failed-one-line").c_str());
        ContextToast::Spec e = ContextToast::SaveFailedSpec(L"Disque plein"); e.action.clear(); shot(e, (l + L"error-no-button").c_str());
        ContextToast::Spec p; p.kind = ContextToast::Kind::Card; p.profileCard = true; p.inlineAction = true; p.durationMs = 0; p.closable = false;
        p.message = L"Profil « Travail » supprimé"; p.detail = L"Effacement définitif dans 7 s."; p.action = TR(common_undo); shot(p, (l + L"profile-card").c_str());
        ContextToast::Spec i; i.icon = ContextToast::Icon::Info; i.message = L"Rien n’a été déplacé"; i.detail = L"Ce favori a changé."; i.durationMs = 6000; shot(i, (l + L"info").c_str());
    }
    t.Dispose(); DestroyWindow(owner);
    std::printf("%d renders, %d failures\n", renders, failures);
    return failures ? 1 : 0;
}
