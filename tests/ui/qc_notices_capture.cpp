// Captures of the Réglages / profiles notices for the pull request review (QC Réglages, Designer 17/12), FR and EN:
// a long error notice (3 lines, then « … » and the whole reason as tooltip), « Réessayer » with the keyboard focus,
// the ✕'s own tooltip (closeName) on pointer hover and on keyboard focus, « Autorisations retirées » then « Annuler »,
// the e-mail notices (removed, restored, damaged file), « Nouveau profil » with a refused name.
// 100 %: real windows on the desktop (the components as the browser shows them, the chrome's tooltip included), screen
// pixels copied to BMP. 200 %: the same components rendered offscreen at 192 DPI (PNG): the test server has one 96 DPI
// screen. Needs an unlocked desktop: run under the server's « screen » lock. No browser, no profile, nothing written but
// the captures. Usage: qc_notices_capture.exe <repo root> <output folder>
#include "../../src/context-toast.h"
#include "../../src/tooltip.h"
#include "../../src/profile-dialog.h"
#include <cstdio>

using namespace NativeChrome;
static LRESULT CALLBACK OwnerProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); HBRUSH b = CreateSolidBrush(RGB(0x10, 0x10, 0x10)); FillRect(dc, &ps.rcPaint, b); DeleteObject(b); EndPaint(h, &ps); return 0; }
    return DefWindowProcW(h, m, w, l);
}
static void Pump(int ms) { const ULONGLONG end = GetTickCount64() + ms; MSG m; while (GetTickCount64() < end) { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(5); } }
static bool SaveBmp(const RECT& r, const std::wstring& file) {
    const int w = r.right - r.left, h = r.bottom - r.top; if (w <= 0 || h <= 0) return false;
    HDC screen = GetDC(nullptr), mem = CreateCompatibleDC(screen);
    BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr; HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0); HGDIOBJ old = SelectObject(mem, bmp);
    BitBlt(mem, 0, 0, w, h, screen, r.left, r.top, SRCCOPY | CAPTUREBLT);
    BITMAPFILEHEADER fh{}; fh.bfType = 0x4D42; fh.bfOffBits = sizeof(fh) + sizeof(bi.bmiHeader); fh.bfSize = fh.bfOffBits + w * h * 4;
    FILE* f = _wfopen(file.c_str(), L"wb"); bool ok = f != nullptr;
    if (f) { BITMAPINFOHEADER ih = bi.bmiHeader; ih.biHeight = h; fwrite(&fh, sizeof(fh), 1, f); fwrite(&ih, sizeof(ih), 1, f);
        for (int y = h - 1; y >= 0; --y) fwrite(static_cast<char*>(bits) + static_cast<size_t>(y) * w * 4, 4, w, f); fclose(f); }
    SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem); ReleaseDC(nullptr, screen); return ok;
}
static int shots = 0, failures = 0;
static void Note(bool ok, const std::wstring& what) { if (ok) ++shots; else { ++failures; std::printf("FAIL %ls\n", what.c_str()); } }
static LPARAM At(const D2D1_RECT_F& b) { return MAKELPARAM(static_cast<int>((b.left + b.right) / 2), static_cast<int>((b.top + b.bottom) / 2)); }   // 96 DPI: DIP = px

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) { std::printf("usage: qc_notices_capture <repo root> <output folder>\n"); return 2; }
    const std::wstring root = argv[1], out = argv[2];
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{}; wc.lpfnWndProc = OwnerProc; wc.hInstance = instance; wc.lpszClassName = L"QcNoticesOwner"; RegisterClassW(&wc);
    HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"qc notices", WS_POPUP, 40, 40, 1000, 600, nullptr, nullptr, instance, nullptr);
    ShowWindow(owner, SW_SHOWNOACTIVATE); UpdateWindow(owner);
    const RECT page{40, 40, 1040, 640};
    CreateDirectoryW(out.c_str(), nullptr);
    std::printf("DPI of the screen: %u\n", GetDpiForWindow(owner));
    Tooltip::Tip tip; if (!tip.Create(instance, owner, root)) { std::printf("FAIL tooltip not created\n"); return 1; }
    ContextToast::Toast t; if (!t.Create(instance, owner, root)) { std::printf("FAIL toast not created\n"); return 1; }
    std::wstring tipText;
    // As the browser wires it (src/elements-integration.h): keyboard focus in the toast shows at once, the pointer after the delay.
    t.onTip = [&](RECT r, const std::wstring& text) {
        tipText = text; if (text.empty()) { tip.Hide(); return; }
        if (GetFocus() == t.Window()) tip.Show(Tooltip::Content{text, L"", L""}, r, &page); else tip.Hover(Tooltip::Content{text, L"", L""}, r, &page);
    };
    auto capture = [&](const std::wstring& name, bool withTip) {
        RECT r{}; GetWindowRect(t.Window(), &r);
        if (withTip && tip.Window() && IsWindowVisible(tip.Window())) { RECT tr{}; GetWindowRect(tip.Window(), &tr); UnionRect(&r, &r, &tr); }
        InflateRect(&r, 12, 12);
        Note(SaveBmp(r, out + L"/" + name + L"-100.bmp"), name + L" (100 %)");
        Note(t.RenderForTest(root, (out + L"/" + name + L"-200.png").c_str(), 192), name + L" (200 %, toast)");
        if (withTip && !tipText.empty()) Note(tip.RenderContentForTest(root, Tooltip::Content{tipText, L"", L""}, (out + L"/" + name + L"-tooltip-200.png").c_str(), 192), name + L" (200 %, tooltip)");
        const auto z = t.SizeDip(); std::printf("%ls: %ld x %ld DIP, %d line(s)%s%s%ls\n", name.c_str(), z.cx, z.cy, t.LinesForTest(), t.CutForTest() ? ", cut" : "",
            tipText.empty() ? "" : ", tooltip: ", tipText.c_str());
    };
    // The pointer really over the box (TrackMouseEvent sends WM_MOUSELEAVE at once to a pointer elsewhere), then away.
    POINT home{}; GetCursorPos(&home);
    auto hover = [&](const D2D1_RECT_F& b) { RECT w{}; GetWindowRect(t.Window(), &w); SetCursorPos(w.left + static_cast<int>((b.left + b.right) / 2), w.top + static_cast<int>((b.top + b.bottom) / 2)); PostMessageW(t.Window(), WM_MOUSEMOVE, 0, At(b)); };
    auto away = [&] { SetCursorPos(page.right - 20, page.bottom - 20); };
    auto show = [&](const ContextToast::Spec& s) { tip.HideNow(); tipText.clear(); SetFocus(owner); t.HideNow(); t.Show(s, page, [](bool) {}); Pump(900); };
    auto error = [](const std::wstring& message, const std::wstring& detail, const std::wstring& action, const wchar_t* id) {
        ContextToast::Spec s; s.automationId = id; s.icon = ContextToast::Icon::Error; s.error = true; s.message = message; s.detail = detail; s.action = action; s.durationMs = 0; s.closable = true; return s; };
    for (int en = 0; en < 2; ++en) {
        I18n::SetForProcess(en ? I18n::Locale::En : I18n::Locale::Fr);
        const std::wstring lang = en ? L"en-" : L"fr-";
        // 1. Long error notices: our longest reason (whole, 3 lines at most), then a reason past 3 lines (never one of ours):
        //    3 lines, « … », the whole text as tooltip when the pointer is over it.
        show(error(TR(settings_emails_remove_failed), TR(settings_emails_file_damaged), L"", L"EmailsRemoveFailedToast")); capture(lang + L"1-long-error-our-longest-reason", false);
        const std::wstring longer = en ? L"The list could not be written: another program keeps the file open, the disk does not answer, or the folder is read-only. Close the other windows of the browser, check the disk and the folder's rights, then try again. If it goes on, restart the computer."
                                       : L"La liste n’a pas pu être écrite : un autre programme garde le fichier ouvert, le disque ne répond pas ou le dossier est en lecture seule. Fermez les autres fenêtres du navigateur, vérifiez le disque et les droits du dossier, puis réessayez. Si cela continue, redémarrez l’ordinateur.";
        show(error(TR(settings_emails_remove_failed), longer, TR(downloads_action_retry), L"LongErrorToast"));
        capture(lang + L"2-long-error-cut", false);
        hover(t.LaneForTest()); Pump(1600); capture(lang + L"3-long-error-cut-tooltip-hover", true);
        away(); Pump(300);
        // 2. « Réessayer » (restore failed, the file busy) with the keyboard focus on it.
        show(error(TR(settings_emails_restore_failed), TR(settings_emails_busy_short), TR(downloads_action_retry), L"EmailsRestoreFailedToast"));
        capture(lang + L"4-retry", false);
        t.Focus(); Pump(500); capture(lang + L"5-retry-keyboard-focus", true);
        // 3. The ✕'s own tooltip (profile undo failed, « Réessayer » parked): pointer over the ✕, then Tab to it.
        auto undo = error(TR(profile_undo_failed), TR(profile_undo_failed_in_use), TR(profile_undo_retry), L"ProfileUndoFailedToast"); undo.closeName = TR(profile_undo_close);
        show(undo);
        hover(t.CloseBoxForTest()); Pump(1600); capture(lang + L"6-close-tooltip-hover", true);
        away(); Pump(400);
        t.Focus(); Pump(300); SendMessageW(t.Window(), WM_KEYDOWN, VK_TAB, 0); Pump(600); capture(lang + L"7-close-tooltip-keyboard-focus", true);
        // 4. Autorisations retirées (silent: the drawer says it with Ctrl+Z), then « Annuler »: « Autorisations rétablies ».
        ContextToast::Spec perm; perm.automationId = L"PermissionsRemovedToast"; perm.icon = ContextToast::Icon::Success; perm.message = TR(toast_permissions_removed);
        perm.detail = L"example.com"; perm.action = TR(common_undo); perm.durationMs = 10000; perm.silent = true;
        show(perm); capture(lang + L"8-permissions-removed", false);
        t.ActivateForTest(ContextToast::Toast::ActionHit); Pump(400);
        t.Show(ContextToast::BriefSpec(TR(toast_permissions_restored), ContextToast::Icon::Success), page, [](bool) {}); Pump(900); capture(lang + L"9-permissions-undone", false);
        // 5. E-mail notices: removed (silent, « Annuler »), restored, the damaged file (remove refused; start empty refused).
        ContextToast::Spec mail; mail.automationId = L"EmailsRemovedToast"; mail.icon = ContextToast::Icon::Success; mail.action = TR(common_undo); mail.durationMs = 10000; mail.silent = true;
        mail.message = TR(toast_email_removed); mail.detail = L"marie@example.com";
        show(mail); capture(lang + L"10-email-removed", false);
        t.ActivateForTest(ContextToast::Toast::ActionHit); Pump(400);
        t.Show(ContextToast::BriefSpec(TR(toast_email_restored), ContextToast::Icon::Success), page, [](bool) {}); Pump(900); capture(lang + L"11-email-restored", false);
        show(error(TR(settings_emails_remove_failed), TR(settings_emails_file_damaged), L"", L"EmailsRemoveFailedToast")); capture(lang + L"12-email-damaged-file", false);
        show(error(TR(settings_emails_start_empty_failed), TR(settings_emails_backup_failed), L"", L"EmailsStartEmptyFailedToast")); capture(lang + L"13-email-start-empty-failed", false);
        tip.HideNow(); SetFocus(owner); t.HideNow(); Pump(200);
        // 6. « Nouveau profil » with a refused name (« Travail » already exists): the reason under the field. 100 % only
        //    (the dialog has no offscreen render).
        static ProfileDialog::Dialog* dlg = nullptr; static std::wstring file; static bool saved = false;
        ProfileDialog::Dialog dialog; dialog.Init(instance, owner, root); dlg = &dialog; file = out + L"/" + lang + L"14-new-profile-refused-name-100.bmp"; saved = false;
        ProfileDialog::Spec spec; spec.seed.name = L"Essai"; spec.reduced = true;
        spec.validateName = [](const std::wstring& n) { return n.empty() ? Profiles::NameError::Empty : n == L"Travail" ? Profiles::NameError::Duplicate : Profiles::NameError::None; };
        spec.submit = [](const Profiles::Profile&, Profiles::NameError&) { return std::wstring(); };
        SetTimer(nullptr, 0, 600, [](HWND, UINT, UINT_PTR id, DWORD) {
            KillTimer(nullptr, id);
            dlg->SetNameForTest(L"Travail"); dlg->SubmitForTest(); Pump(700);
            RECT r = dlg->WindowForTest(); InflateRect(&r, 12, 12); saved = SaveBmp(r, file);
            std::printf("new profile, refused name: %ls\n", dlg->ErrorTextForTest().c_str());
            dlg->Cancel();
        });
        dialog.Run(spec); Note(saved, file);
    }
    SetCursorPos(home.x, home.y);
    tip.Dispose(); t.Dispose(); DestroyWindow(owner);
    std::printf("%d captures, %d failures\n", shots, failures);
    return failures ? 1 : 0;
}
