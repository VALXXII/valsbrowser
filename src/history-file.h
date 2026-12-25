#pragma once
// The history file on disk (ticket 255): « <profile>\history », read, repaired, saved. Pure Win32 + C++17.
//  - Fine: read whole. Held: it cannot be read now (another program, access refused); that is no damage, nothing is touched.
//  - Newer: « browser-history <a greater number> »: never touched. Failed: damaged, and it could not be repaired.
//  - Damaged is everything else (an empty file, another first line, a line that is no page, a zero byte): the exact copy
//    « history.damaged-<date> » first, then a healthy file with every page that can be read and those this window knew.
//    Each file is whole before it takes its name: killed at any point, the next start finds the old file or the repaired
//    one. The repair never deletes a copy; what the person erases takes the copies too (DropCopies).
//  - « history.waiting »: the pages and removals of a window closed while the file was held (Keep). The next one that can
//    read the file joins them, then deletes it.
// Everything that writes runs under the profile's lock (src/profile-store.h).
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>
#include "address.h"
#include "fs-safe.h"
#include "profile-store.h"

namespace HistoryStore {
using AddressBar::History;
enum class State { Fine, Held, Newer, Failed };

// What the person took out: a page, a site, everything, up to that moment (a page seen again later stays). gen: « Annuler ».
struct Removal { enum class Kind { Page, Host, All } kind = Kind::Page; std::wstring what; std::int64_t time = 0; unsigned gen = 0; };
inline void Remove(History& h, const Removal& r) {
    if (r.kind == Removal::Kind::Page) { const auto* v = h.At(r.what); if (v && v->last <= r.time) h.Remove(r.what); return; }
    h.RemoveWhere([&](const AddressBar::Visit& v) {
        if (v.last > r.time) return false;
        if (r.kind == Removal::Kind::All) return true;
        AddressBar::Parts p; return AddressBar::Split(v.url, p) && AddressBar::ReadableHost(p.host) == r.what;
    });
}
inline std::string Text(const History& h) { std::ostringstream out; h.Write(out); return out.str(); }
inline bool NewerHeader(const std::string& line) {
    const std::string family = "browser-history ";
    if (line.rfind(family, 0) != 0) return false;
    const std::string n = line.substr(family.size());
    return !n.empty() && n.size() < 10 && n[0] != '0' && n.find_first_not_of("0123456789") == std::string::npos && n != "1";
}

// Reads the file, changes nothing. `known`: what this window last read there; a damaged file does not lose it.
struct Look {
    State state = State::Fine; History pages; std::string bytes; bool damaged = false; DWORD error = 0;
    explicit Look(const std::wstring& path, const History* known = nullptr) {
        if (!ProfileStore::ReadAll(path, bytes)) { error = GetLastError(); state = State::Held; return; }
        if (bytes.empty()) damaged = GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
        else {
            const std::string head = ProfileStore::FirstLine(bytes);
            if (NewerHeader(head)) { state = State::Newer; return; }
            damaged = head != "browser-history 1" || bytes.find('\0') != std::string::npos;
            if (!damaged) { std::istringstream in(bytes); pages = History::Read(in); damaged = ProfileStore::RecordLines(bytes) != pages.Items().size(); }
            if (damaged) pages = History::Recover(bytes);
        }
        if (damaged && known) {
            History missing; for (const auto& v : known->Items()) if (!pages.At(v.url)) missing.Restore(v);
            if (!missing.Items().empty()) pages = History::Merge(History{}, missing, pages);
        }
    }
};

// ---- The copies set aside, and what a killed write left ----
inline std::vector<std::filesystem::path> Beside(const std::wstring& path, const std::vector<std::wstring>& ends) {
    std::vector<std::filesystem::path> out; std::error_code ec; const std::filesystem::path p(path); const std::wstring name = p.filename().wstring();
    for (const auto& e : FsSafe::Entries(p.parent_path(), ec)) for (const auto& end : ends) if (e.path().filename().wstring().rfind(name + end, 0) == 0) { out.push_back(e.path()); break; }
    return out;
}
inline bool Delete(const std::wstring& file) {
    if (DeleteFileW(file.c_str())) return true;
    DWORD e = GetLastError(); if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) return true;
    if (const DWORD a = GetFileAttributesW(file.c_str()); a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_READONLY)) { SetFileAttributesW(file.c_str(), a & ~static_cast<DWORD>(FILE_ATTRIBUTE_READONLY)); if (DeleteFileW(file.c_str())) return true; e = GetLastError(); }
    SetLastError(e); return false;
}
// False: one of them is still there.
inline bool DropCopies(const std::wstring& path) { bool ok = true; for (const auto& f : Beside(path, {L".damaged-", L".tmp", L".waiting.tmp"})) ok = Delete(f.wstring()) && ok; return ok; }
inline bool DropAll(const std::wstring& path) { const bool ok = Delete(path + L".waiting"); return DropCopies(path) && ok; }
inline void SweepTemps(const std::wstring& path) { for (const auto& f : Beside(path, {L".damaged-", L".tmp", L".waiting.tmp"})) if (f.filename().wstring().find(L".tmp") != std::wstring::npos) Delete(f.wstring()); }
// The exact copy, read back. The same bytes already set aside (a repair that was cut, an older build): that copy serves.
inline bool SetAside(const std::wstring& path, const std::string& bytes) {
    std::string there; std::error_code ec;
    for (const auto& f : Beside(path, {L".damaged-"})) if (f.filename().wstring().find(L".tmp") == std::wstring::npos && std::filesystem::file_size(f, ec) == bytes.size() && ProfileStore::ReadAll(f.wstring(), there) && there == bytes) return true;
    SYSTEMTIME t; GetLocalTime(&t); wchar_t stamp[32]; swprintf(stamp, 32, L"%04u%02u%02u-%02u%02u%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    std::wstring aside = path + L".damaged-" + stamp;
    for (int n = 2; GetFileAttributesW(aside.c_str()) != INVALID_FILE_ATTRIBUTES; ++n) aside = path + L".damaged-" + stamp + L"-" + std::to_wstring(n);
    return ProfileStore::WriteAtomic(aside, bytes) && ProfileStore::ReadAll(aside, there) && there == bytes;
}

// ---- history.waiting: one line per change, in order ----
//   + visits last url title      - time url      = time host      * time
// The joining may run twice (killed between the write and the delete): the dates make the second one change nothing.
class Waiting {
public:
    explicit Waiting(const std::wstring& path) {
        file_ = CreateFileW((path + L".waiting").c_str(), GENERIC_READ | DELETE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file_ == INVALID_HANDLE_VALUE) { error = GetLastError(); ready_ = error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND; return; }
        LARGE_INTEGER size{}; DWORD got = 0;
        if (GetFileSizeEx(file_, &size) && size.QuadPart < (1ll << 28)) { bytes_.resize(static_cast<std::size_t>(size.QuadPart)); ready_ = bytes_.empty() || (ReadFile(file_, bytes_.data(), static_cast<DWORD>(bytes_.size()), &got, nullptr) && got == bytes_.size()); }
        if (!ready_) error = GetLastError();
    }
    ~Waiting() { if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_); }
    Waiting(const Waiting&) = delete; Waiting& operator=(const Waiting&) = delete;
    bool Exists() const { return file_ != INVALID_HANDLE_VALUE; }
    bool Ready() const { return ready_; }   // absent, or read and ours to delete
    // A line that cannot be read is skipped. True: the person had removed something.
    bool Apply(History& h) const {
        bool removed = false; std::istringstream in(bytes_);
        for (std::string line; std::getline(in, line);) {
            const bool whole = !in.eof(); if (line.size() < 3 || line[1] != '\t') continue;
            const char op = line[0]; std::string rest = line.substr(2);
            if (op == '+') {
                const History one = History::Recover(rest); if (one.Items().empty()) continue;
                const auto& v = one.Items()[0]; const auto* there = h.At(v.url); if (!there || there->last < v.last) h.Restore(v);
                continue;
            }
            if (!whole || line.find('\0') != std::string::npos) continue;
            Removal r; const auto tab = rest.find('\t'); try { r.time = std::stoll(rest.substr(0, tab)); } catch (...) { continue; }
            if (op == '*' && tab == std::string::npos) r.kind = Removal::Kind::All;
            else if ((op == '-' || op == '=') && tab != std::string::npos && NativeChrome::Downloads::FromUtf8(rest.substr(tab + 1), r.what)) r.kind = op == '-' ? Removal::Kind::Page : Removal::Kind::Host;
            else continue;
            Remove(h, r); removed = true;
        }
        return removed;
    }
    bool Drop() { if (!Exists()) return true; FILE_DISPOSITION_INFO d{TRUE}; return SetFileInformationByHandle(file_, FileDispositionInfo, &d, sizeof d) != FALSE; }
    DWORD error = 0;
private:
    HANDLE file_ = INVALID_HANDLE_VALUE; bool ready_ = false; std::string bytes_;
};
// The caller holds the profile's lock. What this window changed since `base` joins what already waits there.
inline bool Keep(const std::wstring& path, const History& base, const History& mine, const std::vector<Removal>& removals) {
    using NativeChrome::Downloads::ToUtf8;
    History from = base; std::ostringstream add; bool all = false;
    for (const auto& r : removals) {
        Remove(from, r);
        if (r.kind == Removal::Kind::All) { all = true; add.str(""); add << "*\t" << r.time << '\n'; }   // nothing from before it stays, here either
        else add << (r.kind == Removal::Kind::Page ? '-' : '=') << '\t' << r.time << '\t' << ToUtf8(r.what) << '\n';
    }
    for (const auto& v : mine.Items()) {
        const auto* b = from.At(v.url); const int fresh = v.visits - (b ? b->visits : 0);
        if (fresh > 0) { History one; one.Restore({v.url, v.title, fresh, v.last}); const std::string line = Text(one); add << "+\t" << line.substr(line.find('\n') + 1); }
    }
    if (add.str().empty()) return true;
    const std::wstring file = path + L".waiting"; std::string text;
    if (!all && !ProfileStore::ReadAll(file, text)) return false;
    if (!text.empty() && text.back() != '\n') text += '\n';
    text += add.str();
    // A file held for weeks: the oldest pages leave, never a removal.
    std::size_t lines = static_cast<std::size_t>(std::count(text.begin(), text.end(), '\n'));
    if (lines > 3 * History::Limit) { std::istringstream in(text); std::string kept; for (std::string line; std::getline(in, line);) { if (lines > 3 * History::Limit && line.rfind("+\t", 0) == 0) { --lines; continue; } kept += line + '\n'; } text = std::move(kept); }
    return ProfileStore::WriteAtomic(file, text);
}

// ---- Read, repair, join ----
struct Opened {
    State state = State::Fine; History pages; DWORD error = 0;
    bool repaired = false, left = false;   // left: something still waits beside the file, or a copy the person erased
};
inline Opened Open(const std::wstring& path, const History* known, bool locked) {
    Opened o; Look look(path, known); o.state = look.state; o.error = look.error; o.pages = std::move(look.pages);
    if (o.state != State::Fine) return o;
    if (!locked) { if (look.damaged) { o.state = State::Held; o.error = ERROR_BUSY; } return o; }
    if (look.damaged) {
        if ((!look.bytes.empty() && !SetAside(path, look.bytes)) || !ProfileStore::WriteAtomic(path, Text(o.pages))) { o.error = GetLastError(); o.state = State::Failed; return o; }
        o.repaired = true; SweepTemps(path);
    }
    Waiting waiting(path);
    if (!waiting.Ready()) { o.left = true; o.error = waiting.error; return o; }
    if (waiting.Exists()) {
        History joined = o.pages; const bool removed = waiting.Apply(joined);
        if (!(joined == o.pages)) { if (!ProfileStore::WriteAtomic(path, Text(joined))) { o.error = GetLastError(); o.left = true; return o; } o.pages = std::move(joined); }
        if (removed && !DropCopies(path)) { o.error = GetLastError(); o.left = true; return o; }
        if (!waiting.Drop()) { o.error = GetLastError(); o.left = true; }
        SweepTemps(path);
    }
    return o;
}
// The profile store's transaction (src/profile-store.h CommitWith) with the rules above. Busy, Failed, UnknownFormat:
// `base` and `mine` are untouched.
template <class MergeF>
ProfileStore::Result Commit(const std::wstring& dataDir, const std::wstring& path, History& base, History& mine, const std::vector<Removal>& removals, MergeF merge, DWORD timeoutMs = 5000, Opened* report = nullptr) {
    using R = ProfileStore::Result;
    ProfileStore::Lock lock(dataDir, timeoutMs); if (!lock.Held()) { if (report) report->error = ERROR_BUSY; return R::Busy; }
    Opened o = Open(path, &base, true); const History theirs = o.pages; R result = R::Unchanged;
    if (o.state != State::Fine) result = o.state == State::Newer ? R::UnknownFormat : R::Failed;
    else {
        History merged;
        if (removals.empty()) merged = merge(base, mine, theirs);
        else { History from = base, now = theirs; for (const auto& r : removals) { Remove(from, r); Remove(now, r); } merged = merge(from, mine, now); }
        if (!(merged == theirs)) { result = ProfileStore::WriteAtomic(path, Text(merged)) ? R::Written : R::Failed; if (result == R::Failed) o.error = GetLastError(); }
        if (result != R::Failed) {
            base = merged; mine = std::move(merged);
            if (!removals.empty() && !DropCopies(path)) { o.error = GetLastError(); o.left = true; }
        }
    }
    if (report) { o.pages.Clear(); *report = std::move(o); }
    return result;
}
} // namespace HistoryStore
