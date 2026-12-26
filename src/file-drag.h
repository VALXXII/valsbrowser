#pragma once
// A file dragged out of one of our windows, as from Explorer (ticket 251): the Shell's own data object for the file, its
// own drag image, Windows' distance before a press becomes a drag, Échap to cancel. Always a copy: the only effect offered
// is DROPEFFECT_COPY, whatever the keys held, so the file stays where it is; the copy is made by the target from the file
// itself, its « comes from the Internet » mark with it.
#include <windows.h>
#include <ole2.h>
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
// The drag itself: returns when it is dropped (DRAGDROP_S_DROP) or cancelled (DRAGDROP_S_CANCEL); a failure is Windows' own
// refusal to drag the file. A target that fails with the file once the button is let go did not take it: dropped, no effect.
// Windows' own loop: timers and posted messages go on, so the downloads and the motion do too.
inline HRESULT Run(HWND source, PCIDLIST_ABSOLUTE pidl, DWORD* effect) {
    *effect = DROPEFFECT_NONE;
    static const HRESULT ole = OleInitialize(nullptr);   // once, for the life of the process: a target may still read the file's data later
    if (FAILED(ole)) return ole;
    IDataObject* data = nullptr; HRESULT hr = DataObject(pidl, &data); if (FAILED(hr)) return hr;
    hr = SHDoDragDrop(source, data, nullptr, Effects, effect);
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
