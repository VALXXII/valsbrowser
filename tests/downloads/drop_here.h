#pragma once
// Something dragged and let go on a window, without a hand: for the tests of what the browser's small windows do with it
// (tickets 251 and 252). Windows' own drag loop; the real pointer never moves.
#include <windows.h>
#include <atomic>
#include <cstdio>
#include <functional>
#include <thread>
#include <utility>
#include "../../src/file-drag.h"

// The end of a drag without a hand: Windows' own drag loop, the button let go at once where the real pointer is (never moved
// here: the windows come under it). The button is this thread's own idea of it, never the real one.
inline void Button(bool down) { BYTE keys[256]{}; GetKeyboardState(keys); keys[VK_LBUTTON] = down ? 0x80 : 0; SetKeyboardState(keys); }
struct LetGo final : IDropSource {
    HWND on; POINT at; LetGo(HWND window, POINT point) : on(window), at(point) {}
    std::function<HWND()> goOn;   // each time Windows shows the effect: null goes on with the drag, a window lets go on it
    std::atomic<bool> over{false};
    DWORD shown = 99; std::atomic<int> told{0};   // the last effect Windows showed at the pointer (no operation is « not allowed »), how many times
    STDMETHODIMP QueryInterface(REFIID id, void** out) override { *out = id == IID_IUnknown || id == IID_IDropSource ? this : nullptr; return *out ? S_OK : E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP QueryContinueDrag(BOOL, DWORD keys) override { return keys & MK_LBUTTON ? S_OK : WindowFromPoint(at) == on ? DRAGDROP_S_DROP : DRAGDROP_S_CANCEL; }
    STDMETHODIMP GiveFeedback(DWORD effect) override {
        shown = effect; if (++told < 2 || over) return DRAGDROP_S_USEDEFAULTCURSORS;
        if (goOn) { const HWND now = goOn(); if (!now) return DRAGDROP_S_USEDEFAULTCURSORS; on = now; }
        over = true; Button(false); return DRAGDROP_S_USEDEFAULTCURSORS; }
};
// Something dropped at `at` (screen pixels). `on`: the window that must be there, now and all along; never a drop on a window
// that is not this test's. `goOn`: see LetGo, for a window that takes another one's place under the drag.
inline HRESULT DropAt(HWND on, POINT at, IDataObject* data, DWORD effects, DWORD* effect, DWORD* shown, std::function<HWND()> goOn = {}) {
    *effect = *shown = 99; if (const HWND under = WindowFromPoint(at); under != on) { wchar_t name[80]{}; GetClassNameW(under, name, 80); std::printf("     another window under the pointer: %ls\n", name); return E_ABORT; }
    if (!data || FAILED(NativeChrome::FileDrag::Ole())) return E_FAIL;
    // Windows' loop waits for the mouse: moves on the spot, sent to the window that holds it. It drops where the move says, not
    // where the pointer is: without the place it is the screen's corner, another program's window.
    LetGo source(on, at); source.goOn = std::move(goOn); std::atomic<bool> over{false}; const DWORD thread = GetCurrentThreadId();
    const HDESK desk = GetThreadDesktop(thread);
    std::thread hand([&] { SetThreadDesktop(desk); const ULONGLONG limit = GetTickCount64() + 10000; HWND holds = nullptr;
        while (!over) {
            GUITHREADINFO info{}; info.cbSize = sizeof(info); if (GetGUIThreadInfo(thread, &info) && info.hwndCapture) holds = info.hwndCapture;
            POINT p = at; if (holds && ScreenToClient(holds, &p)) PostMessageW(holds, WM_MOUSEMOVE, source.over ? 0 : MK_LBUTTON, MAKELPARAM(p.x, p.y));
            if (GetTickCount64() > limit) { std::printf("FAIL drag: Windows' drag loop never ended (told %d times, capture %p)\n", source.told.load(), static_cast<void*>(info.hwndCapture)); std::fflush(stdout); ExitProcess(3); }   // never a run stopped for good
            Sleep(5); } });
    Button(true); const HRESULT hr = DoDragDrop(data, &source, effects, effect);
    Button(false); over = true; hand.join(); *shown = source.shown; for (DWORD* e : {effect, shown}) *e &= ~static_cast<DWORD>(DROPEFFECT_SCROLL);
    return hr;
}
// One file, where the pointer is.
inline HRESULT DropHere(HWND on, PCIDLIST_ABSOLUTE pidl, DWORD* effect, DWORD* shown) {
    *effect = *shown = 99; IDataObject* data = nullptr; if (FAILED(NativeChrome::FileDrag::Ole()) || FAILED(NativeChrome::FileDrag::DataObject(pidl, &data))) return E_FAIL;
    POINT at{}; GetCursorPos(&at); const HRESULT hr = DropAt(on, at, data, NativeChrome::FileDrag::Effects, effect, shown); data->Release(); return hr;
}
