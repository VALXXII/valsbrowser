#pragma once
// A file dragged out of one of our windows, as from Explorer (ticket 251): the Shell's own data object for the file, its
// own drag image, Windows' distance before a press becomes a drag, Échap to cancel. Always a copy: the only effect offered
// is DROPEFFECT_COPY, whatever the keys held, so the file stays where it is; the copy is made by the target from the file
// itself, its « comes from the Internet » mark with it.
#include <windows.h>
#include <ole2.h>
#include <oleidl.h>
#include <shlobj.h>
#include <shlguid.h>
#include <shobjidl.h>
#include <atomic>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>

namespace NativeChrome { namespace FileDrag {
inline constexpr DWORD Effects = DROPEFFECT_COPY;
// Past Windows' own distance (SM_CXDRAG / SM_CYDRAG around the press) the press is a drag.
inline bool PastThreshold(POINT from, POINT to, int cx, int cy) { return std::abs(to.x - from.x) > cx || std::abs(to.y - from.y) > cy; }
inline bool PastThreshold(POINT from, POINT to, UINT dpi) { return PastThreshold(from, to, GetSystemMetricsForDpi(SM_CXDRAG, dpi), GetSystemMetricsForDpi(SM_CYDRAG, dpi)); }

// Is the file still there, asked at the press on a thread of its own (a sleeping disk or a network drive may take seconds),
// with the Shell's identifier of it. `notify` receives `message` (wParam: the probe's number) when it is known.
struct Probe {
    enum State { Asking, There, Gone };
    std::atomic<int> state{Asking};
    PIDLIST_ABSOLUTE pidl = nullptr;   // There only; set before `state`
    ~Probe() { if (pidl) ILFree(pidl); }
};
inline std::shared_ptr<Probe> Ask(const std::wstring& path, HWND notify, UINT message, WPARAM number) {
    auto probe = std::make_shared<Probe>();
    std::thread([probe, path, notify, message, number] {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        const DWORD attributes = GetFileAttributesW(path.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY)) probe->pidl = ILCreateFromPathW(path.c_str());
        probe->state = probe->pidl ? Probe::There : Probe::Gone;
        if (SUCCEEDED(com)) CoUninitialize();
        PostMessageW(notify, message, number, 0);   // the window gone meanwhile: the post fails, nothing else
    }).detach();
    return probe;
}
// Explorer's data object for one file (CF_HDROP, the Shell's id list...), told that a copy is what we want.
inline HRESULT DataObject(PCIDLIST_ABSOLUTE pidl, IDataObject** out) {
    *out = nullptr; IShellItem* item = nullptr;
    HRESULT hr = SHCreateItemFromIDList(pidl, IID_PPV_ARGS(&item)); if (FAILED(hr)) return hr;
    hr = item->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(out)); item->Release();
    if (FAILED(hr)) return hr;
    if (HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD))) {
        if (auto* effect = static_cast<DWORD*>(GlobalLock(memory))) { *effect = Effects; GlobalUnlock(memory); }
        FORMATETC format{static_cast<CLIPFORMAT>(RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT)), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        STGMEDIUM medium{}; medium.tymed = TYMED_HGLOBAL; medium.hGlobal = memory;
        if (FAILED((*out)->SetData(&format, &medium, TRUE))) GlobalFree(memory);   // TRUE: the object owns it once taken
    }
    return S_OK;
}
// Once, for the life of the process, on the thread of the windows: a target may still read the file's data later.
inline HRESULT Ole() { static const HRESULT ole = OleInitialize(nullptr); return ole; }
// A window where nothing can be dropped, whatever is dragged and wherever it comes from: the pointer says « not allowed »
// and letting go does nothing. Without a target of its own, Windows asks the window's owner: the browser, which opens the
// files dropped on it (WM_DROPFILES). It asks the owner too after a target that answers DROPEFFECT_NONE: this one answers
// DROPEFFECT_SCROLL alone, no operation but not nothing, and Windows stops at it, with the same « not allowed » pointer.
class NoDrop final : public IDropTarget {
    std::atomic<ULONG> refs_{1};
    static HRESULT None(DWORD* effect) { if (!effect) return E_INVALIDARG; *effect = DROPEFFECT_SCROLL; return S_OK; }
    NoDrop() { ++alive; }
    ~NoDrop() { --alive; }
public:
    inline static std::atomic<int> alive{0};   // the tests: none left once its window is gone
    // One per window: Refuse once it exists, RevokeDragDrop at its WM_DESTROY.
    static HRESULT Refuse(HWND h) { if (FAILED(Ole())) return Ole(); auto* target = new NoDrop; const HRESULT hr = RegisterDragDrop(h, target); target->Release(); return hr; }
    STDMETHODIMP QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr; if (id != IID_IUnknown && id != IID_IDropTarget) return E_NOINTERFACE;
        *out = static_cast<IDropTarget*>(this); AddRef(); return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
    STDMETHODIMP_(ULONG) Release() override { const ULONG left = --refs_; if (!left) delete this; return left; }
    STDMETHODIMP DragEnter(IDataObject*, DWORD, POINTL, DWORD* effect) override { return None(effect); }
    STDMETHODIMP DragOver(DWORD, POINTL, DWORD* effect) override { return None(effect); }
    STDMETHODIMP DragLeave() override { return S_OK; }
    STDMETHODIMP Drop(IDataObject*, DWORD, POINTL, DWORD* effect) override { return None(effect); }
};
// The two small windows opened from the toolbar icons, Downloads and History: refused from the first time one opens, either
// way it opens, until it is destroyed. While one takes the other's place (src/popover-morph.h) both refuse.
class DropsRefused {
    bool on_ = false;
public:
    void Opens(HWND h) { if (!on_) on_ = SUCCEEDED(NoDrop::Refuse(h)); }
    void Destroyed(HWND h) { if (on_) { RevokeDragDrop(h); on_ = false; } }
};
// The drag itself: returns when it is dropped (DRAGDROP_S_DROP) or cancelled (DRAGDROP_S_CANCEL); a failure is Windows' own
// refusal to drag the file. A target that fails with the file once the button is let go did not take it: dropped, no effect.
// Windows' own loop: timers and posted messages go on, so the downloads and the motion do too.
inline HRESULT Run(HWND source, PCIDLIST_ABSOLUTE pidl, DWORD* effect) {
    *effect = DROPEFFECT_NONE;
    if (FAILED(Ole())) return Ole();
    IDataObject* data = nullptr; HRESULT hr = DataObject(pidl, &data); if (FAILED(hr)) return hr;
    hr = SHDoDragDrop(source, data, nullptr, Effects, effect); *effect &= ~static_cast<DWORD>(DROPEFFECT_SCROLL);   // NoDrop: not taken
    if (FAILED(hr) && GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) >= 0) { hr = DRAGDROP_S_DROP; *effect = DROPEFFECT_NONE; }
    data->Release(); return hr;
}
// Windows' own words for a refusal, in `language` when it has them, else in its own; empty when it gives no reason.
inline std::wstring Reason(HRESULT hr, LANGID language) {
    if (hr == E_FAIL || hr == E_UNEXPECTED) return {};   // « unspecified error »
    wchar_t* text = nullptr; DWORD n = 0;
    for (const DWORD lang : {static_cast<DWORD>(language), 0ul}) if (!n) n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, static_cast<DWORD>(hr), lang, reinterpret_cast<wchar_t*>(&text), 0, nullptr);
    std::wstring words = n && text ? std::wstring(text, n) : std::wstring(); if (text) LocalFree(text);
    while (!words.empty() && (words.back() == L'\r' || words.back() == L'\n' || words.back() == L' ')) words.pop_back();
    return words;
}
}} // namespace NativeChrome::FileDrag
