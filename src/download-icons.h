#pragma once
// Download rows: the icon Windows gives a file (FileKind::Other rows, src/download-panel.h FileIcon).
//  - By type: asked with an extension only (« .exe »), never with a file's path, so it cannot touch the download.
//  - The file's own (a finished .exe, .lnk or .msi): Windows opens the file for it, and that opening can last as long as an
//    antivirus holds a file it has never seen. Measured on main (tests/downloads/kept_file_gap_e2e.py): up to 10 s, the
//    whole window stopped, a kept file not put back meanwhile. So it is only ever asked from the worker below; the row
//    shows its type's icon until the answer is there.
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <commctrl.h>
#include <commoncontrols.h>
#include <objbase.h>
#include <shellapi.h>
#include <wincodec.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace NativeChrome {
namespace Downloads {
namespace Icons {
struct Icon { bool ok = false; UINT width = 0, height = 0; std::vector<std::uint8_t> bgra; };   // premultiplied
// name: an extension (byType: no file is looked at) or a file's path. large: the 256 px list, else the 48 px one.
inline bool Read(IWICImagingFactory* wic, const std::wstring& name, bool byType, bool large, Icon& out) {
    out = {}; SHFILEINFOW info{};
    if (!wic || !SHGetFileInfoW(name.c_str(), FILE_ATTRIBUTE_NORMAL, &info, sizeof(info), SHGFI_SYSICONINDEX | (byType ? SHGFI_USEFILEATTRIBUTES : 0))) return false;
    static const IID imageList = {0x46eb5926, 0x582e, 0x4017, {0x9f, 0xdf, 0xe8, 0x99, 0x8d, 0xaa, 0x09, 0x50}};
    IImageList* list = nullptr; HICON icon = nullptr;
    if (SUCCEEDED(SHGetImageList(large ? SHIL_JUMBO : SHIL_EXTRALARGE, imageList, reinterpret_cast<void**>(&list))) && list) { list->GetIcon(info.iIcon, ILD_TRANSPARENT, &icon); list->Release(); }
    if (!icon) return false;
    IWICBitmap* source = nullptr; IWICFormatConverter* converter = nullptr;
    HRESULT hr = wic->CreateBitmapFromHICON(icon, &source); DestroyIcon(icon);
    if (SUCCEEDED(hr)) hr = wic->CreateFormatConverter(&converter);
    if (SUCCEEDED(hr)) hr = converter->Initialize(source, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom);
    if (SUCCEEDED(hr)) hr = converter->GetSize(&out.width, &out.height);
    if (SUCCEEDED(hr)) { out.bgra.resize(static_cast<size_t>(out.width) * out.height * 4); hr = converter->CopyPixels(nullptr, out.width * 4, static_cast<UINT>(out.bgra.size()), out.bgra.data()); }
    if (converter) converter->Release();
    if (source) source->Release();
    out.ok = SUCCEEDED(hr) && out.width && out.height; return out.ok;
}

using Key = std::pair<std::wstring, bool>;   // file, large
inline constexpr size_t keptBytes = 16u << 20;   // answers kept: 64 at 256 px, 1800 at 48 px
inline constexpr int tries = 3, againMs = 500;   // a file not there yet (a kept one, put back a moment later) is asked again

class Service {
    // waiters: the surfaces that still want the answer (the popover and the drawer may both ask). None left: it is dropped.
    struct Entry { std::shared_ptr<const Icon> icon; bool pending = false; std::uint64_t used = 0; std::vector<std::pair<HWND, UINT>> waiters; };
    struct Job { Key key; int tried = 0; std::chrono::steady_clock::time_point due{}; };
    std::mutex lock_; std::condition_variable wake_, idle_;
    std::map<Key, Entry> cache_; std::deque<Job> jobs_; bool started_ = false; int busy_ = 0; std::uint64_t clock_ = 0, reads_ = 0, dropped_ = 0;
    std::function<bool(const std::wstring&, bool, Icon&)> read_;   // tests: stands for Windows
    void Evict() {   // the oldest answers beyond keptBytes
        for (;;) {
            size_t bytes = 0; auto oldest = cache_.end();
            for (auto it = cache_.begin(); it != cache_.end(); ++it) if (it->second.icon) { bytes += it->second.icon->bgra.size(); if (oldest == cache_.end() || it->second.used < oldest->second.used) oldest = it; }
            if (bytes <= keptBytes || oldest == cache_.end()) return;
            cache_.erase(oldest);
        }
    }
    void Run() {   // for the life of the process: nothing ever waits for it, the exit neither
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);   // the shell's own icon handlers ask for it
        IWICImagingFactory* wic = nullptr;
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), reinterpret_cast<void**>(&wic));
        std::unique_lock<std::mutex> hold(lock_);
        for (;;) {
            if (jobs_.empty()) { wake_.wait(hold); continue; }
            auto next = std::min_element(jobs_.begin(), jobs_.end(), [](const Job& a, const Job& b) { return a.due < b.due; });
            if (next->due > std::chrono::steady_clock::now()) { const auto due = next->due; wake_.wait_until(hold, due); continue; }
            Job job = *next; jobs_.erase(next);
            if (cache_[job.key].waiters.empty()) { cache_.erase(job.key); idle_.notify_all(); continue; }   // nobody wants it any more: the file is not touched
            const auto read = read_; ++busy_; ++reads_; hold.unlock();
            auto icon = std::make_shared<Icon>();
            if (!(read ? read(job.key.first, job.key.second, *icon) : Read(wic, job.key.first, false, job.key.second, *icon))) *icon = {};
            hold.lock(); --busy_;
            auto& entry = cache_[job.key];
            if (entry.waiters.empty()) { cache_.erase(job.key); ++dropped_; }   // the row, or every panel, went meanwhile
            else if (!icon->ok && ++job.tried < tries) { job.due = std::chrono::steady_clock::now() + std::chrono::milliseconds(againMs); jobs_.push_back(job); }
            else {
                entry.icon = icon; entry.pending = false; entry.used = ++clock_;
                if (icon->ok) for (auto& w : entry.waiters) if (w.first) PostMessageW(w.first, w.second, 0, 0);   // a window gone meanwhile: the post fails, nothing else
                entry.waiters.clear(); Evict();
            }
            idle_.notify_all();
        }
    }
public:
    // One per process, never destroyed: its worker may still be inside Windows when the process ends.
    static Service& Get() { static Service* service = new Service; return *service; }
    // UI thread, no disk access: the file's icon once read (ok false: it has none, keep the type's); null until then (asked
    // now if new; `notify` receives `message` when it is there).
    std::shared_ptr<const Icon> Lookup(const std::wstring& file, bool large, HWND notify, UINT message) {
        std::lock_guard<std::mutex> hold(lock_);
        const Key key{file, large}; auto& entry = cache_[key]; entry.used = ++clock_;
        if (entry.icon) return entry.icon;
        const auto waiter = std::make_pair(notify, message);
        if (std::find(entry.waiters.begin(), entry.waiters.end(), waiter) == entry.waiters.end()) entry.waiters.push_back(waiter);
        if (!entry.pending) {
            entry.pending = true; jobs_.push_back({key, 0, {}});
            if (!started_) { started_ = true; std::thread([this] { Run(); }).detach(); }
            wake_.notify_one();
        }
        return nullptr;
    }
    // A surface closes: it waits for nothing any more.
    void Leave(HWND notify) {
        std::lock_guard<std::mutex> hold(lock_);
        for (auto& e : cache_) { auto& w = e.second.waiters; w.erase(std::remove_if(w.begin(), w.end(), [notify](const std::pair<HWND, UINT>& x) { return x.first == notify; }), w.end()); }
    }
    // The list as it is: whatever was read or asked for another file is dropped (its row removed, the file moved or deleted).
    // again: a file that gave no icon is asked again (a panel opens).
    void Retain(const std::set<std::wstring>& files, bool again) {
        std::lock_guard<std::mutex> hold(lock_);
        for (auto it = cache_.begin(); it != cache_.end();) {
            auto& entry = it->second; const bool listed = files.count(it->first.first) != 0;
            if (!listed) entry.waiters.clear();
            if (entry.icon && (!listed || (again && !entry.icon->ok))) it = cache_.erase(it); else ++it;
        }
    }
    // Tests.
    void ReadForTest(std::function<bool(const std::wstring&, bool, Icon&)> read) { std::lock_guard<std::mutex> hold(lock_); read_ = std::move(read); }
    bool WaitIdleForTest(DWORD ms) { std::unique_lock<std::mutex> hold(lock_); return idle_.wait_for(hold, std::chrono::milliseconds(ms), [this] { return jobs_.empty() && busy_ == 0; }); }
    std::uint64_t ReadsForTest() { std::lock_guard<std::mutex> hold(lock_); return reads_; }
    std::uint64_t DroppedForTest() { std::lock_guard<std::mutex> hold(lock_); return dropped_; }
    size_t KnownForTest() { std::lock_guard<std::mutex> hold(lock_); return cache_.size(); }
};
} // namespace Icons
} // namespace Downloads
} // namespace NativeChrome
