// Real-window captures of the long error toasts (Designer 17/12) at 100 %: one line, widened, 2 lines, 3 lines cut,
// with and without « Réessayer », FR and EN. A visible owner window, the toast shown and settled, then the screen
// pixels under the toast copied (BitBlt) to BMP. Needs an unlocked desktop: run under the server's « screen » lock.
// Usage: toast_lines_capture.exe <repo root> <output folder>
#include "../../src/context-toast.h"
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
int wmain(int argc, wchar_t** argv) {
    if (argc < 3) { std::printf("usage: toast_lines_capture <repo root> <output folder>\n"); return 2; }
    const std::wstring root = argv[1], out = argv[2];
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{}; wc.lpfnWndProc = OwnerProc; wc.hInstance = instance; wc.lpszClassName = L"ToastLinesOwner"; RegisterClassW(&wc);
    HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"toast lines", WS_POPUP, 40, 40, 1000, 600, nullptr, nullptr, instance, nullptr);
    ShowWindow(owner, SW_SHOWNOACTIVATE); UpdateWindow(owner);
    RECT page{40, 40, 1040, 640}, narrow{40, 40, 400, 640};
    CreateDirectoryW(out.c_str(), nullptr);
    ContextToast::Toast t; if (!t.Create(instance, owner, root)) { std::printf("FAIL toast not created\n"); return 1; }
    int shots = 0, failures = 0;
    const std::wstring reasons[2][4] = {
        {L"Disque plein", L"Disque plein : libérez de la place sur C:", L"L’imprimante est hors ligne. Allumez-la, vérifiez le câble et le papier, puis réessayez.",
         L"L’imprimante est hors ligne ou ne répond plus. Allumez-la, vérifiez le câble et le papier, puis réessayez dans un instant. Si elle reste hors ligne, redémarrez-la et vérifiez qu’elle est bien choisie dans Windows."},
        {L"Disk full", L"Disk full: free up some space on drive C:", L"The printer is offline. Turn it on, check the cable and the paper, then try again.",
         L"The printer is offline or no longer answers. Turn it on, check the cable and the paper, then try again in a moment. If it stays offline, restart it and check that it is the one chosen in Windows."}};
    const wchar_t* names[4] = {L"1-one-line", L"2-widened", L"3-two-lines", L"4-cut"};
    for (int en = 0; en < 2; ++en) {
        I18n::SetForProcess(en ? I18n::Locale::En : I18n::Locale::Fr);
        for (int i = 0; i < 4; ++i) for (int button = 0; button < 2; ++button) for (int slim = 0; slim < (i == 3 ? 2 : 1); ++slim) {
            ContextToast::Spec s; s.automationId = L"LongErrorToast"; s.icon = ContextToast::Icon::Error; s.error = true; s.durationMs = 0;
            s.message = TR(toast_save_failed); s.detail = reasons[en][i]; if (button) s.action = TR(downloads_action_retry);
            t.HideNow(); t.Show(s, slim ? narrow : page, [](bool) {}); Pump(700);
            RECT r{}; GetWindowRect(t.Window(), &r); InflateRect(&r, 8, 8);
            const std::wstring file = out + L"/" + (en ? L"en-" : L"fr-") + names[i] + (button ? L"-button" : L"") + (slim ? L"-narrow-page" : L"") + L".bmp";
            if (SaveBmp(r, file)) ++shots; else { ++failures; std::printf("FAIL capture %ls\n", file.c_str()); }
            const auto z = t.SizeDip(); std::printf("%ls: %ld x %ld, %d line(s)%s\n", file.c_str(), z.cx, z.cy, t.LinesForTest(), t.CutForTest() ? ", cut" : "");
        }
    }
    t.HideNow(); t.Dispose(); DestroyWindow(owner);
    std::printf("%d captures, %d failures\n", shots, failures);
    return failures ? 1 : 0;
}
