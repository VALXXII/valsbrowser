#pragma once
// The moving sound icon's own surface (owner's bug, 22 Dec 2026: a YouTube video froze while the icon moved).
//
// The icon steps about 14 times a second as long as a video plays with sound. Drawn by the browser window, each step was
// a WM_PAINT whose Direct2D target presents the WHOLE window again, page area included, on the graphics card. While it
// moves, the icon is therefore a small layered child window of its own: only its few pixels change, handed to Windows as
// a picture made by the processor (no Direct3D device, no swap chain, no further Direct2D factory). The drawing itself is
// the same code (Chrome::RenderAudioGlyph), at the same place to the pixel, with the same steps.
//
// The surface shows the glyph only: the button's fill and focus ring stay the window's. It takes no input (every hit
// goes to the browser window under it) and is empty of any name: the button's click, tooltip and accessible name are
// the window's. When the icon is at rest, or while the toolbar itself moves, the window draws it as before.
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <vector>

namespace NativeChrome { namespace Audio {
class IconLayer {
    HWND hwnd_ = nullptr; HDC mem_ = nullptr; HBITMAP bmp_ = nullptr; HGDIOBJ old_ = nullptr; uint32_t* bits_ = nullptr;
    RECT at_{}; int w_ = 0, h_ = 0; bool shown_ = false;
    static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (m == WM_NCHITTEST) return HTTRANSPARENT;
        if (m == WM_ERASEBKGND) return 1;
        if (m == WM_PAINT) { PAINTSTRUCT ps; BeginPaint(h, &ps); EndPaint(h, &ps); return 0; }
        return DefWindowProcW(h, m, w, l);
    }
    void Free() { if (mem_ && old_) SelectObject(mem_, old_); if (bmp_) DeleteObject(bmp_); if (mem_) DeleteDC(mem_); mem_ = nullptr; bmp_ = nullptr; old_ = nullptr; bits_ = nullptr; w_ = h_ = 0; }
    bool Surface(int w, int h) {
        if (bits_ && w == w_ && h == h_) return true;
        Free();
        BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
        mem_ = CreateCompatibleDC(nullptr); void* bits = nullptr; if (mem_) bmp_ = CreateDIBSection(mem_, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!bmp_ || !bits) { Free(); return false; }
        old_ = SelectObject(mem_, bmp_); bits_ = static_cast<uint32_t*>(bits); w_ = w; h_ = h; return true;
    }
    bool Refused(const wchar_t* call, DWORD why) { failed = call; error = why; return false; }
public:
    static constexpr const wchar_t* ClassName = L"BrowserSoundIcon";
    unsigned long long updates = 0;   // pictures handed to Windows (tests)
    const wchar_t* failed = L""; DWORD error = 0;   // the last refusal: which call, and why (GetLastError), for the log
    ~IconLayer() { Free(); }
    HWND Window() const { return hwnd_; }
    bool Shown() const { return shown_; }
    const RECT& At() const { return at_; }
    // `px`: (right - left) x (bottom - top) premultiplied BGRA pixels. `at`: client pixels of `parent`.
    bool Put(HWND parent, const RECT& at, const std::vector<uint32_t>& px) {
        const int w = at.right - at.left, h = at.bottom - at.top; if (w <= 0 || h <= 0 || px.size() != static_cast<size_t>(w) * h) return Refused(L"size", 0);
        if (!Surface(w, h)) return Refused(L"picture", GetLastError());
        if (!hwnd_) {
            HINSTANCE inst = GetModuleHandleW(nullptr); WNDCLASSW wc{}; wc.lpfnWndProc = Proc; wc.hInstance = inst; wc.lpszClassName = ClassName; RegisterClassW(&wc);
            hwnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE, ClassName, L"", WS_CHILD, at.left, at.top, w, h, parent, nullptr, inst, nullptr); if (!hwnd_) return Refused(L"window", GetLastError());
        }
        memcpy(bits_, px.data(), px.size() * 4);
        POINT src{0, 0}; SIZE size{w, h}; BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        if (!UpdateLayeredWindow(hwnd_, nullptr, nullptr, &size, mem_, &src, 0, &blend, ULW_ALPHA)) { const DWORD why = GetLastError(); Hide(); return Refused(L"update", why); }
        ++updates;
        if (!shown_ || !EqualRect(&at, &at_)) { SetWindowPos(hwnd_, HWND_TOP, at.left, at.top, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW); at_ = at; shown_ = true; }
        return true;
    }
    void Hide() { if (shown_ && hwnd_) ShowWindow(hwnd_, SW_HIDE); shown_ = false; }
    void Raise() { if (shown_ && hwnd_) SetWindowPos(hwnd_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); }
};
}} // namespace NativeChrome::Audio
