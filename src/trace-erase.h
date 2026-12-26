#pragma once
// « Effacer les données » (A5) for a period and categories, across windows (review S5, coordinator):
// the erase is a DELETION DELTA applied under the profile lock to the CURRENT file, not to this
// window's memory: entries another window added after this window loaded (and that this window never
// saw) are erased too when they fall in the period; nothing outside the period or the categories is
// touched; this window's own pending changes are merged first so none is lost or resurrected.
// Outcomes are honest: Busy (lock), UnknownFormat (not a file this build can filter: nothing written),
// Failed (read/write); only Done means the selection is gone from disk.
#include <cstdint>
#include <filesystem>
#include "fs-safe.h"
#include <sstream>
#include <string>
#include <vector>
#include "address.h"
#include "downloads.h"
#include "history-file.h"
#include "profile-store.h"

namespace TraceErase {

enum class Outcome { Done, Busy, Failed, UnknownFormat };

// History: visits whose last time is >= since (since <= 0: all) are erased.
// Review F7: an explicit erase also removes the exact backups of damaged copies of that file (they hold
// the same browsing traces); the S3 backups exist to protect data, never to outlive the user's « Effacer ».
inline void DropDamagedBackups(const std::wstring& path) {
    std::error_code ec; const std::filesystem::path p(path); const std::wstring stem = p.filename().wstring() + L".damaged-";
    for (const auto& e : FsSafe::Entries(p.parent_path(), ec)) if (e.path().filename().wstring().rfind(stem, 0) == 0) std::filesystem::remove(e.path(), ec);
}
inline Outcome History(const std::wstring& dataDir, const std::wstring& path, std::int64_t since, AddressBar::History& mine, AddressBar::History& base, DWORD timeoutMs = 5000, std::vector<std::wstring>* erased = nullptr, const std::vector<HistoryStore::Removal>* removals = nullptr) {
    ProfileStore::Lock lock(dataDir, timeoutMs);
    if (!lock.Held()) return Outcome::Busy;
    // Ticket 255: a damaged file is erased as well: what can be read is kept outside the period, nothing is set aside.
    HistoryStore::Look look(path, &base);
    if (look.state != HistoryStore::State::Fine) return look.state == HistoryStore::State::Newer ? Outcome::UnknownFormat : Outcome::Failed;
    HistoryStore::Waiting waiting(path);   // pages kept beside the file while it was held
    if (!waiting.Ready()) return Outcome::Failed;
    waiting.Apply(look.pages);
    AddressBar::History from = base;
    if (removals) for (const auto& r : *removals) { HistoryStore::Remove(from, r); HistoryStore::Remove(look.pages, r); }
    AddressBar::History merged = AddressBar::History::Merge(from, mine, look.pages);
    std::vector<std::wstring> gone; for (const auto& v : merged.Items()) if (since <= 0 || v.last >= since) gone.push_back(v.url);
    for (const auto& u : gone) merged.Remove(u);
    std::ostringstream out; merged.Write(out);
    if (!ProfileStore::WriteAtomic(path, out.str())) return Outcome::Failed;
    if (erased) *erased = gone;
    mine = merged; base = merged;
    // The copies set aside, whole (nobody can sort out what cannot be read), and what a killed write left.
    const bool dropped = waiting.Drop(); return HistoryStore::DropCopies(path) && dropped ? Outcome::Done : Outcome::Failed;
}

// Finished downloads started at or after `since` (or with an unknown start; since <= 0: all) are erased;
// this window's live rows stay, and so do kept-aside rows (any window's), without their address (DL::EraseFinished).
inline Outcome Downloads(const std::wstring& dataDir, const std::wstring& path, std::int64_t since, std::vector<NativeChrome::Downloads::Item>& mine, std::vector<NativeChrome::Downloads::Item>& base, int& nextId, DWORD timeoutMs = 5000) {
    namespace DL = NativeChrome::Downloads;
    ProfileStore::Lock lock(dataDir, timeoutMs);
    if (!lock.Held()) return Outcome::Busy;
    std::string bytes; if (!ProfileStore::ReadAll(path, bytes)) return Outcome::Failed;
    const std::string head = ProfileStore::FirstLine(bytes);
    if (!bytes.empty() && head != "browser-downloads 2" && head != "browser-downloads 1") return Outcome::UnknownFormat;
    int ignored = 0; std::istringstream in(bytes); const auto theirs = DL::ReadHistory(in, ignored);
    if (!bytes.empty() && ProfileStore::RecordLines(bytes) != theirs.size()) return Outcome::Failed;   // damaged: never rewritten from a partial read
    auto merged = DL::MergeHistory(base, mine, theirs, nextId);
    DL::EraseFinished(merged, since);
    std::ostringstream out; DL::WriteHistory(out, merged);
    if (!ProfileStore::WriteAtomic(path, out.str())) return Outcome::Failed;
    DropDamagedBackups(path);
    mine = merged; base.clear(); for (const auto& d : merged) if (DL::Persistent(d)) base.push_back(d);
    return Outcome::Done;
}

} // namespace TraceErase
