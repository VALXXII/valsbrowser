#pragma once
// « Supprimer » on a download (src/main.cpp DownloadAction Discard; src/elements-integration.h, a blocked download): the
// file goes even when another program (an antivirus, an indexer, a preview) holds it at that moment. Tried on a thread of
// its own, every StepMs for LimitMs, never on the window's.
//  - Only that very file: who it is was read at the click (Identity), and each try checks it and removes it through one
//    same handle, so nothing can take the name between the check and the removal. Any other file of that name stays,
//    except the empty one the engine may leave at the path after a cancel (src/downloads.h Keep::EngineStub), and not even
//    that one once another download of the list has the name (Job::nameTaken).
//  - The window closing waits for nothing: the tries go on while the browser ends (Job::Hurry: the first one at once) and
//    stop with it. A file still held then stays in its folder.
// No HWND, no WebView2, no global of the browser: tests/downloads/discard_file_test.cpp runs it windowless.
#include <windows.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace DiscardFile {
inline constexpr int StepMs = 100;
// Measured holds: 16 ms as a rule, but 10.6 s (an icon read while an antivirus scans a new program) and 11 s (an antivirus
// on a kept file). Beyond, the program that holds it is using it.
inline constexpr int LimitMs = 15000;
inline constexpr DWORD ShareAll = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

// Who a file is. Its write time is not part of it: the engine writes the zone mark in the held file at any moment, and that
// changes the time. A file system without file numbers (0) is told by the two dates and the size.
struct Identity { DWORD volume = 0, high = 0, low = 0; long long size = -1; FILETIME created{}, written{}; bool Known() const { return size >= 0; } };
inline Identity From(const BY_HANDLE_FILE_INFORMATION& i) {
    Identity f; if (i.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) return f;
    f.volume = i.dwVolumeSerialNumber; f.high = i.nFileIndexHigh; f.low = i.nFileIndexLow; f.created = i.ftCreationTime; f.written = i.ftLastWriteTime;
    f.size = (long long)i.nFileSizeHigh << 32 | i.nFileSizeLow; return f;
}
inline HANDLE OpenIt(const std::wstring& path, DWORD access) {   // (a link or a folder is opened as such, never followed)
    return CreateFileW(path.c_str(), access, ShareAll, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
}
// Its attributes only: never refused because a program holds it, never waits for an antivirus.
inline Identity Of(const std::wstring& path) {
    HANDLE h = OpenIt(path, FILE_READ_ATTRIBUTES); if (h == INVALID_HANDLE_VALUE) return {};
    BY_HANDLE_FILE_INFORMATION i{}; const bool ok = GetFileInformationByHandle(h, &i) != FALSE; CloseHandle(h); return ok ? From(i) : Identity{};
}
inline bool Same(const Identity& a, const Identity& b) {
    if (!a.Known() || !b.Known() || a.size != b.size || a.volume != b.volume || a.high != b.high || a.low != b.low || CompareFileTime(&a.created, &b.created)) return false;
    return a.high || a.low || !CompareFileTime(&a.written, &b.written);
}

// emptyToo: the engine's empty file is ours to remove as well.
inline bool Ours(const Identity& now, const Identity& file, bool emptyToo) { return Same(now, file) || (emptyToo && now.size == 0 && file.size > 0); }

enum class End { Trying, Removed, Gone, Another, Held };
// One try. Trying: it is still there (`error` says why).
inline End Try(const std::wstring& path, const Identity& file, bool emptyToo, DWORD& error) {
    HANDLE h = OpenIt(path, DELETE | FILE_READ_ATTRIBUTES);
    if (h == INVALID_HANDLE_VALUE) {
        error = GetLastError(); if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return End::Gone;
        const Identity now = Of(path); return now.Known() && !Ours(now, file, emptyToo) ? End::Another : End::Trying;   // held by a program: but is it still our file?
    }
    BY_HANDLE_FILE_INFORMATION i{}; End end = End::Trying;
    if (!GetFileInformationByHandle(h, &i)) error = GetLastError();
    else if (!Ours(From(i), file, emptyToo)) end = End::Another;
    else {
        DWORD now = 0x1 | 0x2;   // FileDispositionInfoEx, delete + POSIX: the name goes at once, even while a program reads the file
        FILE_DISPOSITION_INFO later{TRUE};
        if (SetFileInformationByHandle(h, (FILE_INFO_BY_HANDLE_CLASS)21, &now, sizeof now) || SetFileInformationByHandle(h, FileDispositionInfo, &later, sizeof later)) end = End::Removed;
        else error = GetLastError();
    }
    CloseHandle(h); return end;
}

struct Job {
    std::wstring path; Identity file;
    std::atomic<bool> nameTaken{false}; std::atomic<int> tries{0}; std::atomic<DWORD> error{0}; std::atomic<End> end{End::Trying};
    std::mutex lock; std::condition_variable wake; bool hurry = false;
    void Hurry() { { std::lock_guard<std::mutex> g(lock); hurry = true; } wake.notify_all(); }
};
inline void Run(Job& j, int afterMs, int limitMs) {
    { std::unique_lock<std::mutex> g(j.lock); j.wake.wait_for(g, std::chrono::milliseconds(afterMs), [&j] { return j.hurry; }); }
    const ULONGLONG start = GetTickCount64(); End end; DWORD error = 0;
    for (;; Sleep(StepMs)) {
        ++j.tries; end = Try(j.path, j.file, !j.nameTaken, error); j.error = error;
        if (end != End::Trying) break;
        if (GetTickCount64() - start >= (ULONGLONG)limitMs) { end = End::Held; break; }
    }
    j.end = end;
}
// Returns at once; `end` leaves Trying when it is over. Null: `file` is unknown (nothing was at the path), nothing is touched.
inline std::shared_ptr<Job> Start(const std::wstring& path, const Identity& file, int afterMs, int limitMs = LimitMs, bool nameTaken = false) {
    if (!file.Known()) return nullptr;
    auto j = std::make_shared<Job>(); j->path = path; j->file = file; j->nameTaken = nameTaken;
    try { std::thread([j, afterMs, limitMs] { Run(*j, afterMs, limitMs); }).detach(); }
    catch (...) { Run(*j, 0, 0); }   // no thread to be had: one try, here
    return j;
}
}
