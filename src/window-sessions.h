#pragma once
// One session file per normal window (decision 2): <data>\sessions\<window id>. Each window
// process is the only writer of its own file and holds, for its whole life, a named mutex
// Local\browser-window-<profile hash>-<id> that says « this window is open ».
//  - A session whose window is not open is an orphan: the window crashed, or it was the last
//    one when the browser closed. At start, under the profile lock, the new process adopts the
//    most recent orphan as its own window and relaunches one process per other orphan
//    (--restore-window <id>), so every window comes back with its own tabs.
//  - Closing one window while others stay open removes its file (that window is closed, not
//    the browser); the last window keeps it for the next start.
//  - « Nouvelle fenêtre » (tab limit, partial restore) hands its URLs over as a new session file
//    and starts a process that adopts it; if the launch fails the file stays and comes back as an
//    orphan at the next start: nothing is lost silently.
// The pre-sessions file <data>\session is migrated once into the folder. Pure Win32 + C++17.
#include <windows.h>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include "fs-safe.h"
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>
#include "profile-store.h"
#include "session.h"

namespace WindowSessions {

inline std::wstring Dir(const std::wstring& dataDir) { return dataDir + L"\\sessions"; }
inline std::wstring File(const std::wstring& dataDir, const std::wstring& id) { return Dir(dataDir) + L"\\" + id; }
inline std::wstring LiveName(const std::wstring& dataDir, const std::wstring& id) {
    std::wstring profile = ProfileStore::MutexName(dataDir); profile = profile.substr(profile.rfind(L'-') + 1);
    return L"Local\\browser-window-" + profile + L"-" + id;
}
inline bool ValidId(const std::wstring& id) {
    if (id.empty() || id.size() > 40) return false;
    for (wchar_t c : id) if (!(iswalnum(c) || c == L'-')) return false;
    return true;
}
inline std::wstring NewId() {
    FILETIME ft; GetSystemTimeAsFileTime(&ft); static unsigned counter = 0;
    wchar_t text[48]; swprintf(text, 48, L"w%08lx%08lx-%lx-%x", ft.dwHighDateTime, ft.dwLowDateTime, GetCurrentProcessId(), ++counter);
    return text;
}
inline bool Live(const std::wstring& dataDir, const std::wstring& id) {
    HANDLE h = OpenMutexW(SYNCHRONIZE, FALSE, LiveName(dataDir, id).c_str());
    if (!h) return false;
    CloseHandle(h); return true;
}
// Marks `id` open for this process's lifetime. Null when another process already has it.
inline HANDLE Claim(const std::wstring& dataDir, const std::wstring& id) {
    HANDLE h = CreateMutexW(nullptr, FALSE, LiveName(dataDir, id).c_str());
    if (h && GetLastError() == ERROR_ALREADY_EXISTS) { CloseHandle(h); return nullptr; }
    return h;
}
struct Entry { std::wstring id; std::filesystem::file_time_type written; };
// Session files of the folder (temp files skipped), most recently written first.
inline std::vector<Entry> List(const std::wstring& dataDir) {
    std::vector<Entry> out; std::error_code ec;
    for (const auto& e : FsSafe::Entries(Dir(dataDir), ec)) {
        const std::wstring id = e.path().filename().wstring();
        if (!e.is_regular_file(ec) || !ValidId(id) || id.rfind(L"closed-", 0) == 0) continue;   // closed windows are not sessions
        out.push_back({id, e.last_write_time(ec)});
    }
    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return a.written > b.written; });
    return out;
}
// A session being relaunched by another starting process: reserved by that process (held for its
// lifetime) until the relaunched window claims it, so no simultaneous start can take it twice.
inline std::wstring ReserveName(const std::wstring& dataDir, const std::wstring& id) { return LiveName(dataDir, id) + L"-reserved"; }
inline bool Reserved(const std::wstring& dataDir, const std::wstring& id) {
    HANDLE h = OpenMutexW(SYNCHRONIZE, FALSE, ReserveName(dataDir, id).c_str()); if (!h) return false; CloseHandle(h); return true;
}
// Leftovers of an earlier build that set closed windows aside as « closed-<id> »: never restored.
inline void DropClosedLeftovers(const std::wstring& dataDir) {
    std::error_code ec;
    for (const auto& e : FsSafe::Entries(Dir(dataDir), ec))
        if (e.path().filename().wstring().rfind(L"closed-", 0) == 0) DeleteFileW(e.path().c_str());
}
inline std::vector<std::wstring> Orphans(const std::wstring& dataDir) {
    std::vector<std::wstring> out; for (const auto& e : List(dataDir)) if (!Live(dataDir, e.id) && !Reserved(dataDir, e.id)) out.push_back(e.id);
    return out;
}
inline bool OthersOpen(const std::wstring& dataDir, const std::wstring& self) {
    for (const auto& e : List(dataDir)) if (e.id != self && Live(dataDir, e.id)) return true;
    return false;
}
// Moves the single pre-sessions file into the folder (call under the profile lock).
inline void MigrateLegacy(const std::wstring& dataDir, const std::wstring& legacyFile) {
    std::error_code ec; std::filesystem::create_directories(Dir(dataDir), ec);
    if (legacyFile.empty() || !std::filesystem::exists(legacyFile, ec)) return;
    MoveFileExW(legacyFile.c_str(), File(dataDir, L"legacy-" + NewId()).c_str(), MOVEFILE_WRITE_THROUGH);
}

// Quality review 16/12, « Onglets » 13: a window closed while another window of the profile stays open is set aside
// instead of lost, so Ctrl+Maj+T and « Rouvrir la fenêtre fermée » bring it back: <data>\sessions\closed\<id> (a folder:
// List and DropClosedLeftovers never read it) holds its tabs, active tab and split views (the session text), their
// titles (the profile menu's preview) and its place on screen. The newest Closed::Keep only, until the browser closes:
// the profile's last window to close, or its first window to start after a crash, drops them. A private window has no
// session and is never set aside. « Effacer les données › Historique » removes them (Closed::Clear).
namespace Closed {
inline constexpr size_t Keep = 5;
inline std::wstring Dir(const std::wstring& dataDir) { return WindowSessions::Dir(dataDir) + L"\\closed"; }
inline unsigned long long NowMs() { FILETIME f; GetSystemTimeAsFileTime(&f); return ((static_cast<unsigned long long>(f.dwHighDateTime) << 32) | f.dwLowDateTime) / 10000 - 11644473600000ULL; }   // Unix ms, as the history's
struct Entry { std::wstring id; unsigned long long closedAt = 0; RECT place{}; bool maximized = false; std::vector<std::wstring> titles; BrowserSession::State state; };
inline std::wstring FromUtf8(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(n > 0 ? n : 0, L'\0'); if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
// browser-closed-window-1 / closed-at left top right bottom maximized / title count / quoted UTF-8 titles / session text.
inline std::string Text(unsigned long long closedAt, RECT place, bool maximized, const std::vector<std::string>& titles, const BrowserSession::State& state) {
    std::ostringstream o;
    o << "browser-closed-window-1\n" << closedAt << ' ' << place.left << ' ' << place.top << ' ' << place.right << ' ' << place.bottom << ' ' << (maximized ? 1 : 0) << '\n' << titles.size() << '\n';
    for (const auto& t : titles) o << std::quoted(t) << '\n';
    BrowserSession::Write(o, state);
    return o.str();
}
inline bool Parse(const std::string& text, Entry& e) {
    std::istringstream in(text); std::string version; int maximized = 0; size_t n = 0;
    if (!std::getline(in, version) || version != "browser-closed-window-1") return false;
    if (!(in >> e.closedAt >> e.place.left >> e.place.top >> e.place.right >> e.place.bottom >> maximized >> n) || n > 128) return false;
    e.maximized = maximized != 0;
    for (size_t i = 0; i < n; ++i) { std::string t; if (!(in >> std::quoted(t))) return false; e.titles.push_back(FromUtf8(t)); }
    in.ignore(1 << 20, '\n');
    e.state = BrowserSession::Read(in);
    return !e.state.urls.empty();
}
// Newest first.
inline std::vector<Entry> List(const std::wstring& dataDir) {
    std::vector<Entry> out; std::error_code ec;
    for (const auto& f : FsSafe::Entries(Dir(dataDir), ec)) {
        const std::wstring id = f.path().filename().wstring(); std::string text; Entry e;
        if (!f.is_regular_file(ec) || !ValidId(id) || !ProfileStore::ReadAll(f.path().wstring(), text) || !Parse(text, e)) continue;
        e.id = id; out.push_back(std::move(e));
    }
    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return a.closedAt > b.closedAt; });
    return out;
}
inline void Remove(const std::wstring& dataDir, const std::wstring& id) { DeleteFileW((Dir(dataDir) + L"\\" + id).c_str()); }
// Under the profile lock (Release).
inline bool Put(const std::wstring& dataDir, const std::wstring& id, const std::string& text) {
    std::error_code ec; std::filesystem::create_directories(Dir(dataDir), ec);
    const bool ok = ProfileStore::WriteAtomic(Dir(dataDir) + L"\\" + id, text);
    const auto all = List(dataDir); for (size_t i = Keep; i < all.size(); ++i) Remove(dataDir, all[i].id);
    return ok;
}
inline void DropAll(const std::wstring& dataDir) {
    std::error_code ec; for (const auto& f : FsSafe::Entries(Dir(dataDir), ec)) DeleteFileW(f.path().c_str());
}
// Reopening: taken out under the profile lock, so two windows never reopen the same one.
inline bool Take(const std::wstring& dataDir, const std::wstring& id, Entry& out) {
    ProfileStore::Lock lock(dataDir, 10000); if (!lock.Held() || !ValidId(id)) return false;
    std::string text; const std::wstring path = Dir(dataDir) + L"\\" + id;
    if (!ProfileStore::ReadAll(path, text) || !Parse(text, out)) return false;
    out.id = id; return DeleteFileW(path.c_str()) != FALSE;
}
// « Effacer les données › Historique »: the windows closed since `sinceMs` (0: all of them).
inline void Clear(const std::wstring& dataDir, unsigned long long sinceMs) {
    ProfileStore::Lock lock(dataDir, 10000);
    if (!sinceMs) { DropAll(dataDir); return; }
    for (const auto& e : List(dataDir)) if (e.closedAt >= sinceMs) Remove(dataDir, e.id);
}
} // namespace Closed

inline bool AnyLive(const std::wstring& dataDir) {
    for (const auto& e : List(dataDir)) if (Live(dataDir, e.id)) return true;
    return false;
}

// Start of a normal window: decides, atomically under the profile lock, which session this
// process owns. `requested` (--restore-window): that handed-over or relaunched session, adopted
// only if no other process has it (else a fresh window: never two windows on one file). Otherwise
// the most recent orphan is adopted and the other orphans are returned to be relaunched; with
// restoration off they are not relaunched, they are dropped (the adopted id keeps the last
// session for when restoration is turned back on).
struct Adoption { std::wstring id; HANDLE live = nullptr; bool requested = false, adopted = false; std::vector<std::wstring> relaunch; std::vector<HANDLE> reservations; };
inline Adoption Adopt(const std::wstring& dataDir, const std::wstring& legacyFile, const std::wstring& requested, bool restoreTabs) {
    Adoption a; ProfileStore::Lock lock(dataDir, 10000);
    if (!lock.Held()) { while (!a.live) { a.id = NewId(); a.live = Claim(dataDir, a.id); } return a; }   // review S4: never adopt without the lock
    MigrateLegacy(dataDir, legacyFile);
    DropClosedLeftovers(dataDir);
    if (!AnyLive(dataDir)) Closed::DropAll(dataDir);   // the profile's first window: the browser was closed (or crashed)
    if (!requested.empty()) {
        if (ValidId(requested) && (a.live = Claim(dataDir, requested))) { a.id = requested; a.requested = true; }
    } else {
        for (const auto& id : Orphans(dataDir)) {
            if (!a.live) { if ((a.live = Claim(dataDir, id))) { a.id = id; a.adopted = true; } continue; }
            if (!restoreTabs) { DeleteFileW(File(dataDir, id).c_str()); continue; }
            if (HANDLE r = CreateMutexW(nullptr, FALSE, ReserveName(dataDir, id).c_str())) { a.reservations.push_back(r); a.relaunch.push_back(id); }
        }
    }
    while (!a.live) { a.id = NewId(); a.live = Claim(dataDir, a.id); }
    return a;
}
// Hands URLs to a new window: written durably before any launch, so a failed or crashed launch
// leaves them as an orphan session (restored at the next start), never lost. `busy`: set when the
// profile lock was not had (another window writing): the failure says so (QA Fenêtres 9).
inline bool WriteHandover(const std::wstring& dataDir, const std::wstring& id, const std::string& sessionText, bool* busy = nullptr) {
    ProfileStore::Lock lock(dataDir, 10000); if (!lock.Held()) { if (busy) *busy = true; return false; }
    std::error_code ec; std::filesystem::create_directories(Dir(dataDir), ec);
    return ProfileStore::WriteAtomic(File(dataDir, id), sessionText);
}
// A window closing (decision S2, deterministic): under the profile lock it decides with an exact count
// of the windows still open, then gives up its own « open » marker before releasing the lock. So of
// windows closing at the same moment exactly one, the last to take the lock, keeps its session; every
// window explicitly closed while another was open loses it, however short the gap. `keep` (#60 update
// handoff) keeps the session. A crash never reaches this: its session stays an orphan, restored.
// `setAside` (« Onglets » 13, Closed::Text): the removed session goes to the closed windows; the last window drops them.
inline bool Release(const std::wstring& dataDir, const std::wstring& id, bool keep, HANDLE& live, const std::string& setAside = std::string()) {
    ProfileStore::Lock lock(dataDir, 10000);
    bool removed = false;
    const bool others = lock.Held() && OthersOpen(dataDir, id);
    if (others && !keep) { removed = DeleteFileW(File(dataDir, id).c_str()) != FALSE; if (removed && !setAside.empty()) Closed::Put(dataDir, id, setAside); }
    else if (lock.Held() && !others) Closed::DropAll(dataDir);
    if (live) { CloseHandle(live); live = nullptr; }   // inside the lock: the next window to close sees it gone
    return removed;
}

} // namespace WindowSessions
