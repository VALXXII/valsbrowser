#pragma once
#include "i18n.h"
// Download history: engine-independent model, text formatting, persistence,
// panel geometry and the row hover reveal. No HWND, Direct2D or WebView2 here.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <istream>
#include <map>
#include <ostream>
#include <string>
#include <vector>
#include "motion.h"
#include "design-system.h"
#include "download-file-kind.h"

namespace NativeChrome { namespace Downloads {
enum class State { InProgress, Paused, Completed, Failed, Cancelled };
// Why the engine holds a download for the user's decision (HeldReason): its pass over and the zone mark there (Microsoft
// Defender SmartScreen), an insecure source, or no mark possible past the fallback; each has its own sentence on the card.
enum class HeldBy { None, Mark, Insecure, Fallback };
struct Item {
    int id = 0;
    std::wstring path, uri, reason;  // reason: short failure text (Failed only)
    std::wstring mime;               // the server's MIME type, CleanMime'd ("" unknown): with the extension, the row's icon (KindOf)
    State state = State::InProgress;
    std::int64_t received = 0, total = 0; // total <= 0: unknown size, never simulated
    std::int64_t endTime = 0;             // estimated end, Unix ms; 0 = unknown
    std::int64_t started = 0;             // when the download began, Unix ms; 0 = unknown (oldest group)
    bool canResume = false, missing = false;
    // InProgress only: every byte is in, but the engine holds the file for the user's decision (Microsoft Defender
    // SmartScreen: a rarely downloaded file it could not confirm as safe). WebView2 reports nothing else (state
    // IN_PROGRESS, no interrupt reason) and keeps it so until Keep or Discard; it deletes the file when it exits.
    bool held = false;
    HeldBy heldBy = HeldBy::None;   // held only: why (the card's sentence)
    // InProgress only, not held: every byte is in and the engine's own check of the file still runs (« Vérification… »,
    // no Pause): it completes by itself, or becomes held.
    bool checking = false;
    // Screen readers: the last state category said or seen (src/download-announce.h); never saved, 0 = not seen yet.
    unsigned char spoken = 0;
    // InProgress only: « Réessayer » clicked, the site not answered yet (QA 16/12 Téléchargements 1): the in-progress look
    // at 0, only ×. Saved as « Coupé à la fermeture » (Saved), never as anything else.
    bool retrying = false;
    // Failed only, QA 16/12 Téléchargements N1: a « Conserver » whose file could not be placed (KEEP_NAME_TAKEN,
    // KEEP_REMOVED): the hidden copy that holds its bytes (the profile's kept-downloads\aside), « Enregistrer sous… »
    // moves it where the person wants. Saved in the list file.
    std::wstring kept;
    // That move failed (not saved): the folder's own name, said first in the tooltip.
    std::wstring keptSaveFailed;
};
// Row actions, left to right. None marks an empty slot.
enum class Action { None, Pause, Resume, Cancel, Retry, Remove, ShowInFolder, Open, Discard, Keep, RetryElsewhere, SaveAs, DeleteCopy };   // DeleteCopy: the row's menu only
struct Actions { Action first = Action::None, second = Action::None; };
// QA 16/12 Téléchargements 1: a new download from the address it came from, only an http or https one.
inline bool RetryableUri(const std::wstring& uri) {
    auto starts = [&](const wchar_t* scheme) { const size_t n = std::wcslen(scheme); if (uri.size() <= n) return false; for (size_t i = 0; i < n; ++i) if (std::towlower(uri[i]) != scheme[i]) return false; return true; };
    return starts(L"https://") || starts(L"http://");
}
inline const I18n::Id* GeneratedReason(const std::wstring& storedReason);
// What « Réessayer » offers a failure or a cancel (Téléchargements 1 and 3): the engine's own resume when it can; else a
// new download from the saved address, but never for a safety block, a file removed during the scan, an invalid link or
// a row without an address (« Retirer » only); a folder that refused the file, a name too long or a drive too small:
// « Réessayer ailleurs… » (the save dialog first).
inline bool KeptAside(const Item& item);
inline Action RetryFor(const Item& item) {
    if (KeptAside(item)) return Action::None;   // its bytes are here: « Enregistrer sous… », never a new download
    if (item.state == State::Failed) {   // the place refused the file: the engine's own resume would write there again
        const I18n::Id* id = GeneratedReason(item.reason);
        if (id && (*id == I18n::Id::download_error_access_denied || *id == I18n::Id::download_error_name_too_long || *id == I18n::Id::download_error_too_large))
            return RetryableUri(item.uri) ? Action::RetryElsewhere : Action::None;
    }
    if (item.state == State::Failed && item.canResume) return Action::Retry;
    if (item.state != State::Failed && item.state != State::Cancelled) return Action::None;
    if (!RetryableUri(item.uri)) return Action::None;
    if (item.state == State::Cancelled) return Action::Retry;
    const I18n::Id* id = GeneratedReason(item.reason);
    if (!id) return Action::Retry;   // text stored by an old version: its address decides
    switch (*id) {
    case I18n::Id::download_blocked_dangerous: case I18n::Id::download_blocked_check_failed: case I18n::Id::download_blocked_policy:
    case I18n::Id::download_removed_during_check: case I18n::Id::download_error_invalid_link: case I18n::Id::downloads_unavailable: return Action::None;
    case I18n::Id::download_error_access_denied: case I18n::Id::download_error_name_too_long: case I18n::Id::download_error_too_large: return Action::RetryElsewhere;
    default: return Action::Retry;
    }
}
inline Actions ActionsFor(const Item& item) {
    switch (item.state) {
    case State::InProgress: return item.held ? Actions{Action::Discard, Action::Keep} : item.checking || item.retrying ? Actions{Action::None, Action::Cancel} : Actions{Action::Pause, Action::Cancel};
    case State::Paused: return {Action::Resume, Action::Cancel};
    case State::Completed: return item.missing ? Actions{Action::None, Action::Remove} : Actions{Action::ShowInFolder, Action::Open};
    case State::Failed: case State::Cancelled: return KeptAside(item) ? Actions{Action::None, Action::SaveAs} : Actions{RetryFor(item), Action::Remove};
    }
    return {};
}
inline const wchar_t* IconFor(Action action) {
    switch (action) {
    case Action::Pause: return L"pause";
    case Action::Resume: return L"resume";
    case Action::Cancel: case Action::Remove: return L"close";
    case Action::Discard: return L"trash";
    case Action::Keep: return L"check";
    case Action::Retry: case Action::RetryElsewhere: return L"retry";
    case Action::ShowInFolder: return L"folder";
    case Action::Open: return L"open";
    case Action::SaveAs: return L"floppy-disk";   // Phosphor (MIT), drawn as a vector (src/download-panel.h View::FloppyDisk)
    default: return nullptr;
    }
}
inline const wchar_t* TipFor(Action action) {
    switch (action) {
    case Action::Pause: return TR(downloads_action_pause);
    case Action::Resume: return TR(downloads_action_resume);
    case Action::Cancel: return TR(downloads_action_cancel);
    case Action::Retry: return TR(downloads_action_retry);
    case Action::RetryElsewhere: return TR(downloads_action_retry_elsewhere);
    case Action::Remove: return TR(downloads_action_remove);
    case Action::ShowInFolder: return TR(downloads_action_show_in_folder);
    case Action::Open: return TR(downloads_action_open);
    case Action::Discard: return TR(downloads_action_discard);
    case Action::Keep: return TR(downloads_action_keep);
    case Action::SaveAs: return TR(downloads_action_save_as);
    case Action::DeleteCopy: return TR(downloads_menu_delete_copy);
    default: return L"";
    }
}

// ---- Engine state → row state (WebView2 values, kept numeric: no SDK header here) ---------------------
// COREWEBVIEW2_DOWNLOAD_STATE: 0 in progress, 1 interrupted, 2 completed. Interrupt reasons used here:
// USER_CANCELED 26, USER_SHUTDOWN 27, USER_PAUSED 28 (static_assert in main.cpp).
namespace Engine {
inline constexpr int InProgress = 0, Interrupted = 1, Completed = 2;
inline constexpr int ReasonUserCanceled = 26, ReasonUserShutdown = 27, ReasonUserPaused = 28;
inline constexpr int ReasonFileMalicious = 6, ReasonFileBlockedByPolicy = 8, ReasonFileSecurityCheckFailed = 9;
// The engine's own security verdict on a file (an interrupt reason): it always wins over what the browser concludes.
inline bool Verdict(int reason) { return reason == ReasonFileMalicious || reason == ReasonFileBlockedByPolicy || reason == ReasonFileSecurityCheckFailed; }
// When every byte is in, the engine runs its own pass on the file (attachment services, antivirus, SmartScreen's
// reputation) and writes the zone mark at its end; a download it then keeps in progress is held for the user's decision.
// Measured (WebView2 158, tests/downloads/download_engine_probe.py --timeline, loaded machine): a finished download
// completes within 15 ms of its mark; a SmartScreen hold gets its mark 1.5 s (small .exe) to 9.9 s (300 MB) after the
// last byte and stays in progress; with SmartScreen's service never answering an .exe gets NO mark and completes by itself
// 16 s after the last byte, ~24 s on a loaded machine (the old 2 s rule showed the card there: the bug); an insecure-download hold (an http file
// from an https page) never gets a mark and stays in progress.
inline constexpr std::int64_t HoldGraceMs = 2000;            // an insecure-source download still in progress this long
inline constexpr std::int64_t MarkGraceMs = 1000;            // the zone mark there and still in progress this long
inline constexpr std::int64_t UnmarkedFallbackMs = 30000;    // no mark can come there (no streams, policy): past the reputation timeout (16 s, ~24 s loaded)
inline constexpr std::int64_t MarkedFallbackMs = 60000;      // a mark can come but none came: the engine's pass never ended
}
inline State MapEngineState(int state, int reason, bool userPaused) {
    if (state == Engine::Completed) return State::Completed;
    if (state == Engine::InProgress) return userPaused ? State::Paused : State::InProgress;
    if (reason == Engine::ReasonUserPaused) return State::Paused;
    if (reason == Engine::ReasonUserCanceled) return State::Cancelled;
    return State::Failed;
}
// Why a download is held for the user's decision, or None: the « À confirmer » card only on a real hold; until then (the
// engine's own pass still runs) the checking row (« Vérification… », Item::checking). fullSinceMs: how long every byte has been in (negative:
// not all in, or the size is unknown); markedSinceMs: how long the file has carried its zone mark (negative: no mark);
// insecure: an insecure source (Keep::InsecureSource); markable: a zone mark can exist where the file is (a volume with
// named streams, zone information kept by policy).
inline HeldBy HeldReason(int state, std::int64_t received, std::int64_t total, bool userPaused, std::int64_t fullSinceMs, std::int64_t markedSinceMs, bool insecure, bool markable) {
    if (state != Engine::InProgress || userPaused || total <= 0 || received < total || fullSinceMs < 0) return HeldBy::None;
    if (markedSinceMs >= Engine::MarkGraceMs) return HeldBy::Mark;
    if (insecure && fullSinceMs >= Engine::HoldGraceMs) return HeldBy::Insecure;
    if (markedSinceMs < 0 && fullSinceMs >= (markable ? Engine::MarkedFallbackMs : Engine::UnmarkedFallbackMs)) return HeldBy::Fallback;
    return HeldBy::None;
}
inline bool HeldForDecision(int state, std::int64_t received, std::int64_t total, bool userPaused, std::int64_t fullSinceMs, std::int64_t markedSinceMs, bool insecure, bool markable) {
    return HeldReason(state, received, total, userPaused, fullSinceMs, markedSinceMs, insecure, markable) != HeldBy::None;
}
// The card's sentence for a held download: SmartScreen's (the zone mark), the insecure connection's, or a neutral one
// where Windows could not check the file (the fallback).
inline I18n::Id HeldBodyId(HeldBy by) {
    return by == HeldBy::Insecure ? I18n::Id::downloads_held_body_insecure : by == HeldBy::Fallback ? I18n::Id::downloads_held_body_unchecked : I18n::Id::downloads_held_body;
}
inline const wchar_t* HeldBody(const Item& item) { return I18n::T(HeldBodyId(item.heldBy)); }
// « Conserver » on a held download (src/main.cpp KeepHeldDownload, WaitEnginePass, WatchKept): the decisions. Measured
// on WebView2 158 (tests/downloads/download_engine_probe.py --observe): after a cancel the engine removes its file by
// name when its own pass on the file ends (the pass that writes the zone mark): at once when it was over, seconds later
// when it still ran, and a removal can come again. So the engine is let go only once that pass is over (the zone mark)
// or after PassCapMs, and the path is then watched: every removal is undone from our own name for GuardMs after the
// last one; our name goes only then, with the file at its path proven ours. A file the engine marked needs no second
// attachment services pass; when one runs, our name stays alive across it (measured: its Save() removed the file once).
namespace Keep {
inline constexpr int StepMs = 100;
inline constexpr std::int64_t PassCapMs = 20000;        // the engine's own pass on the held file, waited for at most
inline constexpr std::int64_t GuardMarkedMs = 60000;    // watch after a file given back, its pass over at the cancel
inline constexpr std::int64_t GuardForcedMs = 300000;   // the same when the cap forced the cancel
enum class At { Gone, Pending, Left };
// From GetFileAttributesW (attributesRead, error) and an attempt to open the path: gone only on « not found »
// (2 ERROR_FILE_NOT_FOUND, 3 ERROR_PATH_NOT_FOUND); a name whose removal is pending cannot be opened.
inline At PathState(bool attributesRead, unsigned long error, bool opens) {
    if (!attributesRead && (error == 2 || error == 3)) return At::Gone;
    return attributesRead && opens ? At::Left : At::Pending;
}
// Before the cancel. engineState / reason: the operation's (Engine values); marked: the held file carries its zone mark;
// waitedMs: since « Conserver ». LetGo: the engine let go without a verdict (a closed tab, its shutdown); Ended: it
// finished the download or blocked it by itself, its outcome stands.
enum class Before { Wait, Cancel, LetGo, Ended };
inline Before BeforeCancel(int engineState, int reason, bool marked, std::int64_t waitedMs, std::int64_t capMs = PassCapMs) {
    if (engineState == Engine::InProgress) return marked || waitedMs >= capMs ? Before::Cancel : Before::Wait;
    if (engineState == Engine::Interrupted && (reason == Engine::ReasonUserCanceled || reason == Engine::ReasonUserShutdown)) return Before::LetGo;
    return Before::Ended;
}
inline std::int64_t GuardMs(bool markedAtCancel) { return markedAtCancel ? GuardMarkedMs : GuardForcedMs; }
// After the cancel, at each look at the path. seen: a removal seen since the cancel; sinceGivenMs: since the file was
// last given back. No short limit before the first removal: only a removal seen ends the wait (or the window's exit).
enum class Next { Wait, GiveBack, Guard, Settle };
inline Next Look(bool seen, At at, std::int64_t sinceGivenMs, std::int64_t guardMs) {
    if (at == At::Gone) return Next::GiveBack;
    if (!seen) return Next::Wait;
    return sinceGivenMs >= guardMs ? Next::Settle : Next::Guard;
}
inline int LookAfterMs(int looks) { return looks < 600 ? StepMs : 1000; }   // once a second after the first minute
// At exit (src/main.cpp KeepsAfterEngine), a keep whose removal by the engine may still come waits for the end of the
// engine's browser process, ExitWaitMs at most and only then (an ordinary exit never waits). endedCleanly: it exited
// with code 0, its shutdown cancelled what it still held (measured: it removes such a file at its end, and a cancelled
// download is never cleaned by its next start). Then nothing removes the file any more: a file it removed (or an empty
// file it left) is given back from our name, and the keep is settled. The engine still up (another window of this
// profile uses it), ended otherwise (a crash: its next start cleans its unfinished downloads, measured ~1 s after its
// start) or a path that cannot be read: our name stays for the next start's sweep, which gives the file back and watches.
inline constexpr unsigned long ExitWaitMs = 5000;
enum class Exit { Settle, GiveBackThenSettle, NextStart };
inline Exit AtExit(bool endedCleanly, At at, bool engineStub) {
    if (!endedCleanly || at == At::Pending) return Exit::NextStart;
    return at == At::Gone || engineStub ? Exit::GiveBackThenSettle : Exit::Settle;
}
// An empty file at the path that is not ours while our bytes are not empty: what the engine leaves after a cancel during
// its own pass (measured: removal, then a 0-byte file written at the path within 140 ms, left there). The kept file takes
// its place; a non-empty file that is not ours is never replaced.
inline bool EngineStub(std::int64_t pathSize, std::int64_t keptSize) { return pathSize == 0 && keptSize > 0; }
// An insecure-download hold: a plain http:// file from a host that is not this computer (held by Chromium's insecure-
// download warning when the page is https). Measured: the engine runs no pass on it (never a zone mark) and removes it
// at once and once after the cancel: nothing to wait for, its pass counts as over.
inline bool InsecureSource(const std::wstring& uri) {
    static const wchar_t scheme[] = L"http://";
    if (uri.size() <= 7) return false;
    for (size_t i = 0; i < 7; ++i) if (std::towlower(uri[i]) != scheme[i]) return false;
    std::wstring host = uri.substr(7, uri.find_first_of(L"/?#", 7) == std::wstring::npos ? std::wstring::npos : uri.find_first_of(L"/?#", 7) - 7);
    const auto at = host.rfind(L'@'); if (at != std::wstring::npos) host = host.substr(at + 1);
    if (!host.empty() && host[0] == L'[') host = host.substr(0, host.find(L']') + 1); else host = host.substr(0, host.find(L':'));
    for (auto& c : host) c = static_cast<wchar_t>(std::towlower(c));
    return !host.empty() && host != L"localhost" && host.rfind(L"127.", 0) != 0 && host != L"[::1]";
}
}

// ---- Text ---------------------------------------------------------------
inline std::wstring FileName(const std::wstring& path) {
    const auto slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}
// "In …/Downloads": the containing folder only, the rest elided.
inline std::wstring FolderLabel(const std::wstring& path) {
    auto end = path.find_last_of(L"\\/");
    if (end == std::wstring::npos || end == 0) return TR(downloads_done);
    auto start = path.find_last_of(L"\\/", end - 1);
    std::wstring folder = path.substr(start == std::wstring::npos ? 0 : start + 1, end - (start == std::wstring::npos ? 0 : start + 1));
    if (folder.empty()) return TR(downloads_done);
    if (folder.back() == L':') return TRF(downloads_in_drive, folder);  // drive root, e.g. "In D:"
    return TRF(downloads_in_folder, folder);
}
// Up to three significant figures, trailing ".0" dropped: 50.4, 200, 1.2.
inline std::wstring Number(double value) {
    wchar_t text[32];
    const double tenths = std::round(value * 10) / 10;
    if (tenths >= 100) std::swprintf(text, 32, L"%.0f", std::round(value));
    else std::swprintf(text, 32, L"%.1f", tenths);
    std::wstring s = text;
    if (s.size() > 2 && s.compare(s.size() - 2, 2, L".0") == 0) s.resize(s.size() - 2);
    if (I18n::Current() == I18n::Locale::Fr) for (auto& ch : s) if (ch == L'.') ch = L',';   // « 50,4 »
    return s;
}
// Binary units, as Windows Explorer shows them. Both sides share the total's
// unit ("50.4/200MB"); an unknown total shows the received amount alone.
inline std::wstring Bytes(std::int64_t received, std::int64_t total) {
    const wchar_t* units[] = {TR(size_unit_b), TR(size_unit_kb), TR(size_unit_mb), TR(size_unit_gb), TR(size_unit_tb)};
    const double reference = static_cast<double>(std::max<std::int64_t>(total > 0 ? total : received, 0));
    int unit = 0; double scale = 1;
    while (unit < 4 && reference >= scale * 1024) { scale *= 1024; ++unit; }
    const double r = std::max<std::int64_t>(received, 0) / scale;
    if (total <= 0) return TRF(size_with_unit, Number(r), units[unit]);
    return TRF(size_with_unit, Number(std::min(r, total / scale)) + L"/" + Number(total / scale), units[unit]);
}
// "00:14", "12:03", "1:02:03". Negative/unknown is empty.
inline std::wstring Remaining(std::int64_t seconds) {
    if (seconds < 0) return L"";
    wchar_t text[32];
    const long long h = seconds / 3600, m = (seconds / 60) % 60, s = seconds % 60;
    if (h > 0) std::swprintf(text, 32, L"%lld:%02lld:%02lld", h, m, s);
    else std::swprintf(text, 32, L"%02lld:%02lld", m, s);
    return text;
}
// Days since 1970-01-01 for a proleptic Gregorian date (Howard Hinnant).
inline std::int64_t DaysFromCivil(std::int64_t y, unsigned m, unsigned d) {
    y -= m <= 2;
    const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<std::int64_t>(doe) - 719468;
}
// WebView2 reports the estimate as ISO 8601 ("2024-05-01T12:00:00.123Z",
// optional offset). Returns Unix ms, or 0 when absent/unparseable.
inline std::int64_t ParseIsoTime(const std::wstring& text) {
    int y = 0, mo = 0, d = 0, h = 0, mi = 0, s = 0, consumed = 0;
    if (std::swscanf(text.c_str(), L"%4d-%2d-%2dT%2d:%2d:%2d%n", &y, &mo, &d, &h, &mi, &s, &consumed) < 6 || consumed <= 0) return 0;
    if (mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || s > 60) return 0;
    std::int64_t ms = ((DaysFromCivil(y, mo, d) * 24 + h) * 60 + mi) * 60000LL + s * 1000LL;
    size_t i = static_cast<size_t>(consumed);
    if (i < text.size() && text[i] == L'.') {
        int digits = 0, fraction = 0; ++i;
        while (i < text.size() && iswdigit(text[i])) { if (digits < 3) { fraction = fraction * 10 + (text[i] - L'0'); ++digits; } ++i; }
        while (digits < 3) { fraction *= 10; ++digits; }
        ms += fraction;
    }
    if (i < text.size() && (text[i] == L'+' || text[i] == L'-')) {
        int oh = 0, om = 0;
        if (std::swscanf(text.c_str() + i + 1, L"%2d:%2d", &oh, &om) >= 1) ms -= (text[i] == L'+' ? 1 : -1) * (oh * 60LL + om) * 60000LL;
    }
    return ms;
}
// A file removed while the engine still checks or holds it (src/main.cpp WatchRemovedDuringCheck). Measured with the EICAR
// test file (engine alone, night run 2026-11-26): the antivirus removes it within a second, and the engine then keeps the
// download « in progress, every byte in » with no file at its path and no reason, for good: the « Vérification… » row,
// then the card, for a file that no longer exists. Removed: the file was first seen at its path (a download whose file
// is not written yet is not removed), then found gone at two looks RemovedConfirmMs apart (a rename or a slow disk is not
// a removal), and no « Conserver » of ours is on it (our own keep moves names). The row then says so (« Retiré pendant l’analyse »,
// the dimmed grey of the « Bloqué · … » rows, their warning icon, only Remove); the engine is let go; its own verdict, before or after, wins.
inline constexpr std::int64_t RemovedConfirmMs = 500;
inline bool RemovedDuringCheck(bool seenAtPath, bool goneNow, std::int64_t goneForMs, bool keptByUs) {
    return seenAtPath && goneNow && goneForMs >= RemovedConfirmMs && !keptByUs;
}
// Failure reasons the browser generates are stored as a stable code, « @<catalog id> » (the downloads file
// keeps its format), then « #<engine code> » when the engine gave one (« @download_error_disk_full#FILE_NO_SPACE »,
// QA 16/12 Téléchargements 3: its tooltip shows it), and rendered in the interface language here. Rows saved before
// the codes (generated text in French or English) are recognised too; any other text is shown as it was stored.
inline constexpr I18n::Id GeneratedReasons[] = {
    I18n::Id::download_error_access_denied, I18n::Id::download_error_disk_full, I18n::Id::download_error_name_too_long,
    I18n::Id::download_error_too_large, I18n::Id::download_error_offline, I18n::Id::download_error_network,
    I18n::Id::download_error_interrupted, I18n::Id::download_error_server, I18n::Id::download_error_file,
    I18n::Id::download_blocked_dangerous, I18n::Id::download_blocked_check_failed, I18n::Id::download_blocked_policy,
    I18n::Id::downloads_unavailable, I18n::Id::download_removed_during_check,
    I18n::Id::download_error_invalid_link, I18n::Id::download_error_stopped_on_close, I18n::Id::download_error_incomplete,
    I18n::Id::download_error_not_sent, I18n::Id::download_kept_name_taken, I18n::Id::download_kept_removed, I18n::Id::download_not_kept,
    I18n::Id::download_kept_copy_gone,
};
// COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON values (static_assert in main.cpp), as the engine names them.
namespace Engine {
inline constexpr const wchar_t* Codes[] = {
    L"NONE", L"FILE_FAILED", L"FILE_ACCESS_DENIED", L"FILE_NO_SPACE", L"FILE_NAME_TOO_LONG", L"FILE_TOO_LARGE", L"FILE_MALICIOUS",
    L"FILE_TRANSIENT_ERROR", L"FILE_BLOCKED_BY_POLICY", L"FILE_SECURITY_CHECK_FAILED", L"FILE_TOO_SHORT", L"FILE_HASH_MISMATCH",
    L"NETWORK_FAILED", L"NETWORK_TIMEOUT", L"NETWORK_DISCONNECTED", L"NETWORK_SERVER_DOWN", L"NETWORK_INVALID_REQUEST",
    L"SERVER_FAILED", L"SERVER_NO_RANGE", L"SERVER_BAD_CONTENT", L"SERVER_UNAUTHORIZED", L"SERVER_CERTIFICATE_PROBLEM",
    L"SERVER_FORBIDDEN", L"SERVER_UNEXPECTED_RESPONSE", L"SERVER_CONTENT_LENGTH_MISMATCH", L"SERVER_CROSS_ORIGIN_REDIRECT",
    L"USER_CANCELED", L"USER_SHUTDOWN", L"USER_PAUSED", L"DOWNLOAD_PROCESS_CRASHED",
};
inline constexpr int CodeCount = static_cast<int>(sizeof(Codes) / sizeof(Codes[0]));
inline constexpr int FileFailed = 1, FileAccessDenied = 2, FileNoSpace = 3, FileNameTooLong = 4, FileTooLarge = 5, FileTooShort = 10,
    FileHashMismatch = 11, NetworkFailed = 12, NetworkTimeout = 13, NetworkDisconnected = 14, NetworkServerDown = 15,
    NetworkInvalidRequest = 16, ServerFailed = 17, ServerCrossOriginRedirect = 25, ProcessCrashed = 29;
}
inline std::wstring ReasonCode(I18n::Id id);
// The stored reason for an engine interrupt reason: the short reason the row shows (table of QA 16/12 Téléchargements 3), then its code.
inline std::wstring ReasonFor(int engine) {
    using namespace Engine; I18n::Id id = I18n::Id::download_error_file;   // FILE_FAILED, FILE_TRANSIENT_ERROR and any code not listed
    switch (engine) {
    case FileNoSpace: id = I18n::Id::download_error_disk_full; break;
    case FileAccessDenied: id = I18n::Id::download_error_access_denied; break;
    case FileNameTooLong: id = I18n::Id::download_error_name_too_long; break;
    case FileTooLarge: id = I18n::Id::download_error_too_large; break;
    case ReasonFileMalicious: id = I18n::Id::download_blocked_dangerous; break;   // E6: three distinct reasons, shown alone
    case ReasonFileSecurityCheckFailed: id = I18n::Id::download_blocked_check_failed; break;
    case ReasonFileBlockedByPolicy: id = I18n::Id::download_blocked_policy; break;
    case NetworkDisconnected: id = I18n::Id::download_error_offline; break;
    case NetworkFailed: case NetworkTimeout: case NetworkServerDown: id = I18n::Id::download_error_network; break;
    case NetworkInvalidRequest: id = I18n::Id::download_error_invalid_link; break;
    case ReasonUserShutdown: id = I18n::Id::download_error_stopped_on_close; break;
    case ProcessCrashed: id = I18n::Id::download_error_interrupted; break;
    case FileTooShort: case FileHashMismatch: id = I18n::Id::download_error_incomplete; break;
    default: if (engine >= ServerFailed && engine <= ServerCrossOriginRedirect) id = I18n::Id::download_error_server; break;
    }
    return engine > 0 && engine < CodeCount ? ReasonCode(id) + L"#" + Codes[engine] : ReasonCode(id);
}
// The engine's code kept with a stored reason (« FILE_NO_SPACE »), empty when there is none.
inline std::wstring EngineCodeOf(const std::wstring& stored) {
    const auto hash = stored.rfind(L'#');
    return !stored.empty() && stored[0] == L'@' && hash != std::wstring::npos ? stored.substr(hash + 1) : std::wstring();
}
inline bool BlockedReason(I18n::Id id) {
    return id == I18n::Id::download_blocked_dangerous || id == I18n::Id::download_blocked_check_failed || id == I18n::Id::download_blocked_policy;
}
inline std::wstring ReasonCode(I18n::Id id) { const char* n = I18n::EntryOf(id).name; return L"@" + std::wstring(n, n + std::strlen(n)); }
inline const I18n::Id* GeneratedReason(const std::wstring& storedReason) {   // declared with RetryFor
    const auto hash = !storedReason.empty() && storedReason[0] == L'@' ? storedReason.rfind(L'#') : std::wstring::npos;
    const std::wstring stored = hash == std::wstring::npos ? storedReason : storedReason.substr(0, hash);
    for (const auto& id : GeneratedReasons) {
        const auto& e = I18n::EntryOf(id);
        if (stored == ReasonCode(id) || stored == e.fr || stored == e.en) return &id;
    }
    return nullptr;
}
// QA 16/12 Téléchargements N1: a « Conserver » whose file could not be placed, kept aside (its hidden copy known), with
// its cause and code: « @download_kept_name_taken#KEEP_NAME_TAKEN ».
inline bool KeptAside(const Item& item) {
    const I18n::Id* id = item.state == State::Failed && !item.kept.empty() ? GeneratedReason(item.reason) : nullptr;
    return id && (*id == I18n::Id::download_kept_name_taken || *id == I18n::Id::download_kept_removed);
}
// N1 review 5: a hidden copy's path read back from the list file is accepted only as a plain file name directly inside this
// profile's kept-downloads (keptRoot): its « aside » folder, or its own level when the move aside failed. Anything else (another
// folder, « .. », a stream « name:x », a note « .path », a name Windows would change) is never moved nor deleted.
inline bool KeptCopyPlace(const std::wstring& copy, const std::wstring& keptRoot) {
    auto same = [](const std::wstring& a, const std::wstring& b) { if (a.size() != b.size()) return false; for (size_t i = 0; i < a.size(); ++i) if (std::towlower(a[i]) != std::towlower(b[i])) return false; return true; };
    const auto slash = copy.find_last_of(L'\\');
    if (keptRoot.empty() || slash == std::wstring::npos || copy.find(L'/') != std::wstring::npos) return false;
    const std::wstring folder = copy.substr(0, slash), name = copy.substr(slash + 1);
    if (name.empty() || name == L"." || name == L".." || name.find_first_of(L":*?\"<>|") != std::wstring::npos || name.back() == L'.' || name.back() == L' ') return false;
    if (name.size() >= 5 && same(name.substr(name.size() - 5), L".path")) return false;   // a note, never a copy
    for (wchar_t c : name) if (c < 32) return false;
    return same(folder, keptRoot) || same(folder, keptRoot + L"\\aside");
}
// N1 review: a kept-aside row acted on after a wait (the delete question, the save dialog, the notice's « Réessayer », the
// attachment services' answer) is the row it was asked for only in the same profile (row ids are per profile: a switch in
// the same window reads another list) and with the same hidden copy; otherwise nothing is done.
struct KeptTarget { int id = 0; std::wstring dataDir, copy; };
inline bool SamePathNoCase(const std::wstring& a, const std::wstring& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) if (std::towlower(a[i]) != std::towlower(b[i])) return false;
    return true;
}
inline Item* FindKeptTarget(std::vector<Item>& rows, const std::wstring& dataDir, const KeptTarget& t) {
    if (t.dataDir.empty() || !SamePathNoCase(dataDir, t.dataDir)) return nullptr;
    for (auto& row : rows) if (row.id == t.id) return KeptAside(row) && SamePathNoCase(row.kept, t.copy) ? &row : nullptr;
    return nullptr;
}
// The hidden copy is gone (removed by an antivirus or by hand) or cannot be accepted: no copy to save any more, an ordinary
// failure « Copie disparue » (KEEP_COPY_GONE, Designer 17/12), « Réessayer » from its address when it has one, « Retirer ».
inline void CopyGone(Item& item) { item.state = State::Failed; item.canResume = false; item.kept.clear(); item.keptSaveFailed.clear(); item.reason = ReasonCode(I18n::Id::download_kept_copy_gone) + L"#KEEP_COPY_GONE"; }
inline std::wstring KeptReason(bool removed) { return removed ? ReasonCode(I18n::Id::download_kept_removed) + L"#KEEP_REMOVED" : ReasonCode(I18n::Id::download_kept_name_taken) + L"#KEEP_NAME_TAKEN"; }
// The copy itself could not be made: an ordinary failure, with the Windows error (« KEEP_COPY_FAILED (112) »).
inline std::wstring NotKeptReason(unsigned long windowsError) { return ReasonCode(I18n::Id::download_not_kept) + L"#KEEP_COPY_FAILED" + (windowsError ? L" (" + std::to_wstring(windowsError) + L")" : std::wstring()); }
// The cause alone, for the row's accessible name (« nom pris »).
inline std::wstring KeptCause(const Item& item) {
    const I18n::Id* id = GeneratedReason(item.reason);
    return id && *id == I18n::Id::download_kept_removed ? TR(download_kept_cause_removed) : TR(download_kept_cause_name_taken);
}
inline bool RemovedDuringCheckRow(const Item& item) {
    const I18n::Id* id = item.state == State::Failed ? GeneratedReason(item.reason) : nullptr;
    return id && *id == I18n::Id::download_removed_during_check;
}
// The row's second line: the short reason alone, no « Échec · » (the warning glyph says it already; QA 16/12
// Téléchargements 3); its sentence and the engine's code go to the tooltip (FailureTip).
inline std::wstring FailureText(const std::wstring& reason) {
    if (const I18n::Id* id = GeneratedReason(reason)) return I18n::T(*id);
    if (!reason.empty() && reason[0] == L'@') return TR(downloads_failed);   // a code from a newer version: never shown raw
    return reason.empty() ? std::wstring(TR(downloads_failed)) : reason;   // text stored by an old version: as stored
}
// The folder a file was saved to, by its own name (a drive root: « D: »), empty when the path has none.
inline std::wstring FolderOf(const std::wstring& path) {
    const auto end = path.find_last_of(L"\\/"); if (end == std::wstring::npos || end == 0) return L"";
    const auto start = path.find_last_of(L"\\/", end - 1);
    return path.substr(start == std::wstring::npos ? 0 : start + 1, end - (start == std::wstring::npos ? 0 : start + 1));
}
// The drive letter of the real destination, alone (« C » : « sur le disque C. », never « C:. »), empty for a network path.
inline std::wstring DriveOf(const std::wstring& path) {
    return path.size() >= 2 && path[1] == L':' && std::iswalpha(path[0]) ? std::wstring(1, static_cast<wchar_t>(std::towupper(path[0]))) : std::wstring();
}
// N1 review 3: what a refused « Supprimer la copie… » says under its title (Designer 17/12): a program holds the copy (sharing
// or lock violation: the notice offers « Réessayer »), or Windows refused; never a code.
inline bool DeleteCopyHeld(unsigned long windowsError) { return windowsError == 32 || windowsError == 33; }   // ERROR_SHARING_VIOLATION, ERROR_LOCK_VIOLATION
inline std::wstring DeleteCopyFailedDetail(unsigned long windowsError) {
    return DeleteCopyHeld(windowsError) ? TR(download_delete_copy_in_use) : TR(download_delete_copy_refused);
}
// The same for a file that « Supprimer » could not remove (src/discard-file.h): a program holds it only on the same two errors.
inline std::wstring DeleteFailedDetail(unsigned long windowsError) {
    return DeleteCopyHeld(windowsError) ? TR(download_delete_in_use) : TR(download_delete_refused);
}
// What a failed « Enregistrer sous… » says aloud: the tooltip's sentence (Designer's values), then its cause when Windows gave
// a known one (the drive full, the folder refused), with the existing sentences.
inline std::wstring SaveKeptFailedSaid(const std::wstring& path, unsigned long windowsError) {
    const auto folder = FolderOf(path); std::wstring said = TRF(download_tip_save_failed, folder);
    if (windowsError == 112 || windowsError == 39) { const auto drive = DriveOf(path); if (!drive.empty()) said += L" " + TRF(download_tip_disk_full, drive); }   // ERROR_DISK_FULL, ERROR_HANDLE_DISK_FULL
    else if (windowsError == 5 && !folder.empty()) said += L" " + TRF(download_tip_access_denied, folder);   // ERROR_ACCESS_DENIED
    return said;
}
// A failed or canceled row's tooltip (C5, over its reason): the sentence, what happened and what to do next, then
// « Code : <engine code> » when the engine gave one. Empty sentence: no tooltip (text stored by an old version).
struct FailureHelp { std::wstring sentence, code; };
// The sentences that send to « Réessayer » (or « Réessayez »): a row that offers none (no http or https address) says
// instead that its address was not kept.
inline bool PromisesRetry(I18n::Id id) {
    switch (id) {
    case I18n::Id::download_error_offline: case I18n::Id::download_error_network: case I18n::Id::download_error_server:
    case I18n::Id::download_error_disk_full: case I18n::Id::download_error_access_denied: case I18n::Id::download_error_name_too_long:
    case I18n::Id::download_error_too_large: case I18n::Id::download_error_stopped_on_close: case I18n::Id::download_error_interrupted:
    case I18n::Id::download_error_incomplete: case I18n::Id::download_error_file: case I18n::Id::download_not_kept: case I18n::Id::download_kept_copy_gone: return true;
    default: return false;
    }
}
inline FailureHelp FailureTip(const Item& item) {
    if (item.state == State::Cancelled) return {RetryFor(item) == Action::None ? TR(download_tip_no_address) : TR(download_tip_canceled), TRF(download_tip_code, Engine::Codes[Engine::ReasonUserCanceled])};
    if (item.state != State::Failed) return {};
    const I18n::Id* id = GeneratedReason(item.reason); if (!id) return {};
    std::wstring sentence;
    switch (*id) {
    case I18n::Id::download_error_offline: sentence = TR(download_tip_offline); break;
    case I18n::Id::download_error_network: sentence = TR(download_tip_network); break;
    case I18n::Id::download_error_invalid_link: sentence = TR(download_tip_invalid_link); break;
    case I18n::Id::download_error_server: sentence = TR(download_tip_server); break;
    case I18n::Id::download_error_disk_full: { const auto drive = DriveOf(item.path); sentence = drive.empty() ? std::wstring() : TRF(download_tip_disk_full, drive); break; }
    case I18n::Id::download_error_access_denied: { const auto folder = FolderOf(item.path); sentence = folder.empty() ? std::wstring() : TRF(download_tip_access_denied, folder); break; }
    case I18n::Id::download_error_name_too_long: sentence = TR(download_tip_name_too_long); break;
    case I18n::Id::download_error_too_large: sentence = TR(download_tip_too_large); break;
    case I18n::Id::download_error_stopped_on_close: sentence = TR(download_tip_stopped_on_close); break;
    case I18n::Id::download_error_interrupted: sentence = TR(download_tip_interrupted); break;
    case I18n::Id::download_error_incomplete: sentence = TR(download_tip_incomplete); break;
    case I18n::Id::download_error_file: sentence = TR(download_tip_file); break;
    case I18n::Id::downloads_unavailable: sentence = TR(download_tip_no_address); break;
    case I18n::Id::download_error_not_sent: sentence = TR(download_tip_not_sent); break;
    case I18n::Id::download_blocked_dangerous: sentence = TR(download_blocked_reason_dangerous); break;   // the B07 card's sentences
    case I18n::Id::download_blocked_check_failed: sentence = TR(download_blocked_reason_check); break;
    case I18n::Id::download_blocked_policy: sentence = std::wstring(TR(download_blocked_reason_policy)) + L" " + TR(download_tip_ask_admin); break;
    case I18n::Id::download_removed_during_check: sentence = TR(download_tip_antivirus); break;
    case I18n::Id::download_kept_name_taken: case I18n::Id::download_kept_removed: {   // N1: the folder by its own name
        if (!KeptAside(item)) break;
        const auto folder = FolderOf(item.path); if (folder.empty()) break;
        sentence = *id == I18n::Id::download_kept_removed ? TRF(download_tip_kept_removed, folder) : TRF(download_tip_kept_name_taken, folder);
        if (!item.keptSaveFailed.empty()) sentence = TRF(download_tip_save_failed, item.keptSaveFailed) + L" " + sentence;   // « Enregistrer sous… » failed
        break;
    }
    case I18n::Id::download_not_kept: sentence = TR(download_tip_not_kept); break;
    case I18n::Id::download_kept_copy_gone: sentence = TR(download_tip_kept_gone); break;
    default: break;
    }
    if (sentence.empty()) return {};
    if (PromisesRetry(*id) && RetryFor(item) == Action::None) sentence = TR(download_tip_no_address);   // no « Réessayer » here: never promised
    const auto code = EngineCodeOf(item.reason);
    return {sentence, code.empty() ? std::wstring() : TRF(download_tip_code, code)};
}


// ---- Periods (drawer sections) --------------------------------------------
// Local calendar days ago, newest first: today (0), yesterday (1), the last 7 days (2 to 7), the last 30 days (8 to 30),
// then everything older (31 and more, no year limit). The labels say these limits (QA 16/12 Téléchargements 15); the
// History drawer groups by the same function.
enum class Period { Today, Yesterday, LastWeek, LastMonth, LastYear };
constexpr int PeriodCount = 5;
inline const wchar_t* PeriodLabel(Period period) {
    switch (period) {
    case Period::Today: return TR(period_today);
    case Period::Yesterday: return TR(period_yesterday);
    case Period::LastWeek: return TR(period_last_week);
    case Period::LastMonth: return TR(period_last_month);
    default: return TR(period_last_year);
    }
}
inline std::int64_t FloorDiv(std::int64_t a, std::int64_t b) { return a / b - ((a % b != 0) && ((a < 0) != (b < 0))); }
// offset: local time minus UTC, in ms (the caller reads it from the OS).
inline Period PeriodOf(std::int64_t started, std::int64_t now, std::int64_t offset) {
    if (started <= 0) return Period::LastYear;
    const std::int64_t day = 86400000LL;
    const std::int64_t ago = FloorDiv(now + offset, day) - FloorDiv(started + offset, day);
    if (ago <= 0) return Period::Today;
    if (ago == 1) return Period::Yesterday;
    if (ago <= 7) return Period::LastWeek;
    if (ago <= 30) return Period::LastMonth;
    return Period::LastYear;
}

// ---- History persistence -------------------------------------------------
// Finished downloads only (completed / failed / cancelled), newest first,
// one UTF-8 line each: state<TAB>bytes<TAB>path<TAB>uri. In-progress
// operations belong to the engine and are not restored.
constexpr size_t HistoryLimit = 50;
inline std::string ToUtf8(const std::wstring& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        std::uint32_t c = s[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] <= 0xDFFF) { c = 0x10000 + ((c - 0xD800) << 10) + (s[i + 1] - 0xDC00); ++i; }
        else if (c >= 0xD800 && c <= 0xDFFF) c = 0xFFFD;   // review F2: a lone surrogate (any page title) is never written as bytes the reader rejects
        if (c == L'\t' || c == L'\n' || c == L'\r') c = L' ';
        if (c < 0x80) out += static_cast<char>(c);
        else if (c < 0x800) { out += static_cast<char>(0xC0 | (c >> 6)); out += static_cast<char>(0x80 | (c & 0x3F)); }
        else if (c < 0x10000) { out += static_cast<char>(0xE0 | (c >> 12)); out += static_cast<char>(0x80 | ((c >> 6) & 0x3F)); out += static_cast<char>(0x80 | (c & 0x3F)); }
        else { out += static_cast<char>(0xF0 | (c >> 18)); out += static_cast<char>(0x80 | ((c >> 12) & 0x3F)); out += static_cast<char>(0x80 | ((c >> 6) & 0x3F)); out += static_cast<char>(0x80 | (c & 0x3F)); }
    }
    return out;
}
// Strict decoder: any malformed sequence rejects the line.
inline bool FromUtf8(const std::string& s, std::wstring& out) {
    out.clear();
    for (size_t i = 0; i < s.size();) {
        const unsigned char b = static_cast<unsigned char>(s[i]);
        std::uint32_t c; int extra;
        if (b < 0x80) { c = b; extra = 0; }
        else if ((b & 0xE0) == 0xC0) { c = b & 0x1F; extra = 1; }
        else if ((b & 0xF0) == 0xE0) { c = b & 0x0F; extra = 2; }
        else if ((b & 0xF8) == 0xF0) { c = b & 0x07; extra = 3; }
        else return false;
        if (i + static_cast<size_t>(extra) >= s.size()) return false;
        for (int k = 1; k <= extra; ++k) { const unsigned char n = static_cast<unsigned char>(s[i + k]); if ((n & 0xC0) != 0x80) return false; c = (c << 6) | (n & 0x3F); }
        if ((extra == 1 && c < 0x80) || (extra == 2 && c < 0x800) || (extra == 3 && (c < 0x10000 || c > 0x10FFFF)) || (c >= 0xD800 && c <= 0xDFFF)) return false;
        if (c >= 0x10000) { c -= 0x10000; out += static_cast<wchar_t>(0xD800 + (c >> 10)); out += static_cast<wchar_t>(0xDC00 + (c & 0x3FF)); }
        else out += static_cast<wchar_t>(c);
        i += 1 + extra;
    }
    return true;
}
inline bool Persistent(const Item& item) { return item.state == State::Completed || item.state == State::Failed || item.state == State::Cancelled || item.retrying; }
// Closing the window cancels these, so the close question names them: running (held included) or paused by the user.
inline bool LostOnClose(const Item& item) { return item.state == State::InProgress || item.state == State::Paused; }
inline std::wstring ReasonFor(int engine);
// After the close: « Coupé à la fermeture » (USER_SHUTDOWN), a failure the list keeps.
inline void StopOnClose(Item& item) { item.state = State::Failed; item.canResume = false; item.held = false; item.checking = false; item.retrying = false; item.endTime = 0; item.reason = ReasonFor(Engine::ReasonUserShutdown); }
// What the list file keeps of a row: a retry still waiting for the site is « Coupé à la fermeture » (what a close or a
// crash would leave), never its temporary in-progress look.
inline Item Saved(const Item& item) { Item out = item; if (item.retrying) StopOnClose(out); return out; }
// N1 review 1b (Val's decision): « Effacer les données » leaves a kept-aside row and its hidden copy until the person saves
// it or deletes the copy, for any period; every other finished row in the period goes. Its source address goes (browsing
// data; saving the copy does not need it: attachment services then take it as from the internet).
inline bool InErasePeriod(const Item& d, std::int64_t since) { return since <= 0 || d.started >= since || d.started == 0; }
inline bool ErasedBy(const Item& d, std::int64_t since) { return Persistent(d) && !KeptAside(d) && InErasePeriod(d, since); }
inline void ForgetKeptSources(std::vector<Item>& rows, std::int64_t since) { for (auto& d : rows) if (KeptAside(d) && InErasePeriod(d, since)) d.uri.clear(); }
inline void EraseFinished(std::vector<Item>& rows, std::int64_t since) {
    rows.erase(std::remove_if(rows.begin(), rows.end(), [since](const Item& d) { return ErasedBy(d, since); }), rows.end());
    ForgetKeptSources(rows, since);
}
// N1 review: a kept-aside row is the only way to its hidden copy: the 50-row limit never drops it (written, merged, read).
inline bool Limited(const Item& row, size_t& counted) { if (KeptAside(row)) return false; return counted++ >= HistoryLimit; }
inline void WriteHistory(std::ostream& out, const std::vector<Item>& items) {
    out << "browser-downloads 2\n";
    size_t written = 0;
    for (const auto& row : items) {
        if (!Persistent(row) || row.path.empty() || Limited(row, written)) continue;
        const Item item = Saved(row);
        const char state = item.state == State::Completed ? 'C' : item.state == State::Failed ? 'F' : 'X';
        // The MIME type is a trailing field (2026-11-26): still version 2, older builds read the five before it.
        out << state << '\t' << (item.total > 0 ? item.total : item.received) << '\t' << item.started << '\t' << ToUtf8(item.path) << '\t' << ToUtf8(item.uri) << '\t' << ToUtf8(item.reason);
        if (!item.mime.empty() || !item.kept.empty()) out << '\t' << ToUtf8(CleanMime(item.mime));
        if (!item.kept.empty()) out << '\t' << ToUtf8(item.kept);   // N1: a kept-aside row's hidden copy (trailing, 2026-12-17)
        out << '\n';
    }
}
// Interprocess three-way merge of the finished-downloads list (decision 2). A row is the same row
// with the same file, start time and source. Rows this window removed are removed from the file,
// rows another window removed are never brought back, rows finished or changed here replace or
// join the file's. In-progress rows (not persisted) of this window stay as they are; rows coming
// from the file get fresh ids. Result: this window's live rows, then the finished ones, newest first.
inline std::string HistoryKey(const Item& i) { return ToUtf8(i.path) + "\t" + std::to_string(i.started) + "\t" + ToUtf8(i.uri); }
inline bool SameRow(const Item& x, const Item& y) {
    const Item a = Saved(x), b = Saved(y);
    return a.state == b.state && a.reason == b.reason && a.kept == b.kept && (a.total > 0 ? a.total : a.received) == (b.total > 0 ? b.total : b.received);
}
inline std::vector<Item> MergeHistory(const std::vector<Item>& base, const std::vector<Item>& mine, const std::vector<Item>& theirs, int& nextId) {
    std::map<std::string, const Item*> b, m;
    for (const auto& i : base) if (Persistent(i)) b[HistoryKey(i)] = &i;
    for (const auto& i : mine) if (Persistent(i)) m[HistoryKey(i)] = &i;
    std::vector<Item> live, done;
    for (const auto& i : mine) if (!Persistent(i)) live.push_back(i);
    std::map<std::string, bool> taken;
    for (const auto& t : theirs) {
        const std::string k = HistoryKey(t);
        if (b.count(k) && !m.count(k)) continue;                       // removed here
        const auto mi = m.find(k);
        if (mi != m.end() && (!b.count(k) || !SameRow(*b[k], *mi->second))) { done.push_back(*mi->second); taken[k] = true; continue; }   // changed here
        if (mi != m.end()) { Item keep = mi->second->retrying ? *mi->second : t; keep.id = mi->second->id; keep.missing = mi->second->missing; done.push_back(keep); taken[k] = true; continue; }
        Item other = t; other.id = nextId++; done.push_back(other);     // another window's row
    }
    for (const auto& [k, i] : m) if (!taken.count(k) && !b.count(k)) done.push_back(*i);   // new here
    std::stable_sort(done.begin(), done.end(), [](const Item& x, const Item& y) { return x.started > y.started; });
    size_t counted = 0;
    for (auto& row : done) if (!Limited(row, counted)) live.push_back(std::move(row));
    return live;
}
// Unknown versions or malformed lines are skipped, never fatal. Version 1
// (no start time) still loads; its rows land in the oldest group.
inline std::vector<Item> ReadHistory(std::istream& in, int& nextId) {
    std::vector<Item> items; std::string line;
    if (!std::getline(in, line)) return items;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const int version = line == "browser-downloads 2" ? 2 : line == "browser-downloads 1" ? 1 : 0;
    if (!version) return items;
    size_t counted = 0;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<std::string> fields; size_t start = 0;
        for (;;) { auto tab = line.find('\t', start); fields.push_back(line.substr(start, tab == std::string::npos ? std::string::npos : tab - start)); if (tab == std::string::npos) break; start = tab + 1; }
        std::int64_t started = 0;
        if (version == 2) {
            if (fields.size() < 5) continue;
            char* stop = nullptr; started = std::strtoll(fields[2].c_str(), &stop, 10);
            if (fields[2].empty() || !stop || *stop || started < 0) continue;
            fields.erase(fields.begin() + 2);
        }
        if (fields.size() < 4 || fields[0].size() != 1) continue;
        Item item;
        switch (fields[0][0]) { case 'C': item.state = State::Completed; break; case 'F': item.state = State::Failed; break; case 'X': item.state = State::Cancelled; break; default: continue; }
        char* end = nullptr; const long long bytes = std::strtoll(fields[1].c_str(), &end, 10);
        if (fields[1].empty() || !end || *end || bytes < 0) continue;
        if (!FromUtf8(fields[2], item.path) || item.path.empty() || !FromUtf8(fields[3], item.uri)) continue;
        if (fields.size() > 4 && !FromUtf8(fields[4], item.reason)) continue;
        if (version == 2 && fields.size() > 5) { std::wstring mime; if (FromUtf8(fields[5], mime) && !mime.empty()) item.mime = CleanMime(mime); }
        if (version == 2 && fields.size() > 6) { std::wstring kept; if (FromUtf8(fields[6], kept)) item.kept = kept; }
        if (Limited(item, counted)) continue;
        item.received = item.total = bytes; item.started = started; item.id = nextId++;
        items.push_back(std::move(item));
    }
    return items;
}

// ---- Panel geometry (DIP) ------------------------------------------------
// Measured from the Paper "Download history" frame: 16 DIP padding, rows of a
// 32 DIP tile + two 16 DIP lines on a 48 DIP pitch. The downloads surfaces have
// no header any more (no title, no close button: Échap, a click outside or the
// toolbar button close them): the rows start at the top padding. headerTop,
// headerHeight, Title() and Close() stay: the history and bookmarks drawers
// keep that header, and the section carets stay on Close()'s column.
namespace Panel {
using Design::Box;
inline constexpr float width = 268, padding = Design::Space::lg, headerHeight = Design::Size::compact;
inline constexpr float tile = Design::Size::control, rowGap = Design::Space::lg, pitch = tile + rowGap;
inline constexpr float fileIcon = 24;   // in the tile: the shell icon, or an image's thumbnail / glyph in its place
inline constexpr float textLeft = padding + tile + Design::Space::md;           // 56
inline constexpr float line = 16, detailText = 14, detailIcon = 14, iconGap = Design::Space::xs, groupGap = Design::Space::sm;
inline constexpr float button = Design::Size::compact, buttonGap = Design::Space::sm;
inline constexpr float actionsRight = width - padding - Design::Space::sm;     // 246
inline constexpr float maskFade = 88;  // gradient over the name before the actions
inline constexpr float radius = 8;     // Windows 11 popup corner (DWM)
inline constexpr int popoverRows = 4;  // latest downloads; "View all" opens the drawer
inline constexpr float anchorGap = 8;  // below the toolbar button: top on the page edge (81), like the drawer
inline constexpr float headerTop = padding - (headerHeight - line) / 2;        // 12: header row centred on the first text line
inline constexpr float firstRow = padding;                                     // 16: no header, rows start at the top padding
inline constexpr float RowsBottom(int rows) { return firstRow + (rows < 1 ? 1 : rows) * pitch - rowGap; }
// "View all": one text line, 16 DIP under the last row.
inline constexpr float ViewAllTop(int rows) { return RowsBottom(rows) + rowGap; }
inline constexpr float Height(int rows, bool viewAll = false) {
    const int shown = rows < 1 ? 1 : (rows > popoverRows ? popoverRows : rows);
    return (viewAll ? ViewAllTop(shown) + line : RowsBottom(shown)) + padding;
}
inline constexpr Box Title() { return {padding, padding, width - padding - button, padding + line}; }
inline constexpr Box Close() { return {width - padding + (button - Design::Size::icon) / 2 - button, headerTop, width - padding + (button - Design::Size::icon) / 2, headerTop + button}; }
inline constexpr float RowTop(int index, float scroll = 0) { return firstRow + index * pitch - scroll; }
inline constexpr Box Tile(float top) { return {padding, top, padding + tile, top + tile}; }
// The name's line box sits 1.5 DIP high so its x-height centres like the Paper text.
inline constexpr float nameRaise = 1.5f;
inline constexpr Box Name(float top) { return {textLeft, top - nameRaise, width - padding, top + line - nameRaise}; }
inline constexpr Box Detail(float top) { return {textLeft, top + line, width - padding, top + 2 * line}; }
// Hover band: half the gap above and below so the pointer never falls between rows.
inline constexpr Box Hover(float top) { return {0, top - rowGap / 2, width, top + tile + rowGap / 2}; }
inline constexpr Box ActionBox(float top, int slot) { // slot 0 = left, 1 = right
    const float right = actionsRight - (1 - slot) * (button + buttonGap);
    return {right - button, top + (tile - button) / 2, right, top + (tile + button) / 2};
}
inline constexpr float MaskSolid() { return ActionBox(0, 0).left - Design::Space::sm; } // 186
// QA 16/12 Téléchargements N1: a kept-aside row's text, 158 DIP left of its one button (always shown, no mask).
inline constexpr float KeptTextRight() { return ActionBox(0, 1).left - Design::Space::md; } // 214: 236 − 6 − 32 − 8 − 8 − 24 = 158 from textLeft
inline constexpr float MaskStart() { return MaskSolid() - maskFade; }                    // 98
inline constexpr float ViewTop() { return firstRow - rowGap / 2; }
// Text-link hit area: the label plus 4 DIP around it.
inline constexpr Box ViewAll(float top, float labelWidth) { return {padding - 4, top - 4, padding + labelWidth + 4, top + line + 4}; }
}
// ---- Held download card (DIP), Paper B07b « A · Ambre — à confirmer » ------------------------------------
// The popover shows a download held for the user's decision as a card in its row's place: amber tint (#E6AC3D14,
// 1 px inset #E6AC3D33, radius 6), 12 inside; a 32 tile (#E6AC3D26, radius 6, warning glyph 16 in #E6AC3D) 10 before
// the name (16 medium, line 20) and the status (14, line 18, amber) 2 under it; 12 below, the body (14, line 18,
// #FFFFFFB3); 12 below, two equal 32 buttons 8 apart: « Supprimer » (filled #FFFFFF1A, white) and « Conserver »
// (ghost, #FFFFFF99), 14 medium. Neighbouring rows' tiles sit 20 from the card (12 gap + the row's 8 inset).
namespace HeldCard {
using Design::Box;
inline constexpr float inset = 12, tile = 32, glyph = 16, radius = 6, headGap = 10, nameLine = 20, statusLine = 18, textGap = 2;
inline constexpr float head = nameLine + textGap + statusLine;   // 40: the text column sets the head's height
inline constexpr float gap = 12, bodyLine = 18, button = 32, buttonGap = 8, around = 20;
inline constexpr float left = Panel::padding, right = Panel::width - Panel::padding;
inline constexpr float innerWidth = right - left - 2 * inset;     // 212 in the 268 DIP popover
inline constexpr float textLeft = left + inset + tile + headGap;
inline constexpr float Height(float bodyHeight) { return inset + head + gap + bodyHeight + gap + button + inset; }
inline constexpr Box Card(float top, float height) { return {left, top, right, top + height}; }
inline constexpr Box Tile(float top) { return {left + inset, top + inset + (head - tile) / 2, left + inset + tile, top + inset + (head + tile) / 2}; }
inline constexpr Box Name(float top) { return {textLeft, top + inset, right - inset, top + inset + nameLine}; }
inline constexpr Box Status(float top) { return {textLeft, top + inset + nameLine + textGap, right - inset, top + inset + head}; }
inline constexpr float BodyTop(float top) { return top + inset + head + gap; }
// slot 0 = « Supprimer » (left), 1 = « Conserver » (right).
inline constexpr Box Button(float top, float height, int slot) {
    const float w = (innerWidth - buttonGap) / 2, x = left + inset + slot * (w + buttonGap), y = top + height - inset - button;
    return {x, y, x + w, y + button};
}
}
static_assert(HeldCard::innerWidth == 212 && HeldCard::Height(0) == 120, "held card: 12 inside, 40 head, 12, body, 12, 32 buttons, 12");

// ---- Drawer geometry (DIP) -------------------------------------------------
// Measured from the Paper "Download history" drawer: the popover's width,
// docked to the window's right edge under the toolbar, without a header: the
// first section's label sits on the 16 DIP top padding. Sections: a 24 DIP
// header (label + caret on the history drawer's close-button column), 12 DIP,
// the rows, 12 DIP; four rows give the 240 DIP stride of the frame.
namespace DrawerLayout {
using Design::Box;
inline constexpr float width = Panel::width, top = Design::Vertical::top; // window client DIP: right under the chrome (81, no top padding)
// Where the docked drawers (downloads, history, settings, bookmarks) start now: `top`, or in Mode Focus 4 DIP under the
// floating panel (src/focus-mode.h DrawerTop). Set by the host before it places them; UI thread only.
inline float liveTop = top;
// Mode Focus also lines the drawers' right edge up with the floating panel's (4 DIP in from the window's, `liveRight`)
// and rounds their two top corners (`liveRadius`, 6 DIP, src/drawer-corners.h). 0 / 0 outside focus mode.
inline float liveRight = 0, liveRadius = 0;
// Mode Focus also keeps them 4 DIP above the window's bottom edge (Paper « Annotation + Focus · barre du haut · tiroir
// ouvert »: 612 high from 124 in a 740 window), their bottom corners square. 0 outside focus mode.
inline float liveBottom = 0;
// The side the drawers dock on (#143, owner 2026-11-25): the tab panel's. `liveLeft` in the side panel's layouts (complete,
// compact, their Mode Focus): docked on the LEFT, their left edge `liveDock` DIP from the window's left edge (the panel's
// right edge, 0 = the window's own edge), everything mirrored (the slide enters from that edge, the hairline on the page
// side, the bottom corner rounded only on the window's corner). The top bar keeps them on the right (`liveRight`).
inline bool liveLeft = false;
inline float liveDock = 0;
// The four choices Paper does not settle for the left dock (no left-docked board; coordinator 2026-11-25: (a) for each
// until Designer answers), one switch each.
namespace Side {
// Q1: docked against the panel, the drawer touches no window corner: all four corners square (false), or its bottom-left
// rounded anyway like the window's corner (true). Docked on the window's own left edge it always follows that corner.
inline constexpr bool roundAgainstPanel = false;
// Q2: side Focus, a drawer opened while the column is hidden: the column comes at rest at once and stays while the drawer
// is open, the drawer docked against it (true); or the drawer alone on the window's left edge (false).
inline constexpr bool focusBringsColumn = true;
// Q3: the column shown in side Focus has a 1 DIP border outside its right edge: the drawer docks after it or over it,
// flush with the column: src/sidebar.h FocusSide::drawerAfterBorder (the side layout computes the dock, Layout::drawerDock).
// Q4: a window narrower than the complete column shows it OVER the page (the fold button): one at a time, opening a
// drawer closes that column and opening it closes the drawer (true); or the drawer follows its edge (false).
inline constexpr bool overlayOneAtATime = true;
}
// The popover floats 6 DIP in from the window edge; the drawer window keeps that
// strip (clipped by its region) so the popover rectangle can morph into it.
inline constexpr float margin = Design::Space::sm;
inline constexpr float sectionHeight = Design::Size::compact, toRows = 12, after = 12;
inline constexpr float firstSection = Panel::padding - (sectionHeight - Panel::line) / 2; // 12: the label's line on the top padding
inline constexpr float viewTop = 0;                                                  // no header: content scrolls to the top edge
inline constexpr float topFade = 16, bottomFade = 128;
inline constexpr float Block(int rows, float open) { return sectionHeight + open * (toRows + rows * Panel::pitch) + after; }
inline constexpr Box Label(float y) { return {Panel::padding, y + (sectionHeight - Panel::line) / 2, Panel::width - Panel::padding - Panel::button, y + (sectionHeight + Panel::line) / 2}; }
inline constexpr Box Caret(float y) { return {Panel::Close().left, y, Panel::Close().right, y + sectionHeight}; }
inline constexpr Box Header(float y) { return {0, y, width, y + sectionHeight}; }
}
static_assert(DrawerLayout::Block(4, 1) == 240, "four rows: the 240 DIP section stride of the Paper drawer");
static_assert(Panel::Height(4, true) == 240, "four rows + View all: the Paper popover height (276) without its 36 DIP header");
static_assert(Panel::firstRow == 16 && DrawerLayout::firstSection == 12 && DrawerLayout::viewTop == 0, "no header: content starts at the top padding");
static_assert(Panel::textLeft == 56, "row text 8 DIP after the 32 DIP tile");
static_assert(Panel::Height(4) == 208, "four rows: the first Paper frame height (244) without its 36 DIP header");
static_assert(Panel::ActionBox(0, 1).right == 246 && Panel::ActionBox(0, 0).right == 216, "actions: 24 DIP buttons, 6 DIP gap");

// ---- Row reveal motion ----------------------------------------------------
// Hovering a row slides the name mask and its two actions in from the right
// while they un-blur and fade in, staggered so the mask leads. Leaving reverses
// faster and together. Each lane retargets from its current value, so quick
// pointer sweeps never jump. Reduced motion keeps only a short cross-fade.
struct LayerVisual { float opacity = 0, offset = 0, blur = 0; };
// CSS-style cubic-bezier(x1, y1, x2, y2): bounded bisection on x, no overshoot.
struct Bezier {
    float x1, y1, x2, y2;
    float At(float x) const noexcept {
        x = Motion::Clamp(x);
        if (x == 0 || x == 1) return x;
        float lo = 0, hi = 1;
        for (int n = 0; n < 24; ++n) {
            const float t = (lo + hi) * .5f, u = 1 - t;
            if (3 * u * u * t * x1 + 3 * u * t * t * x2 + t * t * t < x) lo = t; else hi = t;
        }
        const float t = (lo + hi) * .5f, u = 1 - t;
        return 3 * u * u * t * y1 + 3 * u * t * t * y2 + t * t * t;
    }
};
// Critically damped spring from rest (Apple's damping 1.0): zero initial
// velocity, so the first frame never jumps, then a smooth settle with no
// overshoot. `response` is the spring's period (s); the duration it is driven
// over is Settle(response), where it is within 0.1% of its target.
struct Spring {
    float response;
    static constexpr float settle = 9.2334f; // omega * t where (1 + x) e^-x = 0.001
    float At(float x) const noexcept {
        x = Motion::Clamp(x);
        if (x >= 1) return 1;
        const float w = settle * x;
        return (1 - (1 + w) * std::exp(-w)) / .999f;
    }
};
constexpr Motion::Milliseconds Settle(float response) { return Motion::Milliseconds(static_cast<long long>(response * Spring::settle / 6.2831853f * 1000 + .5f)); }
// Lanes run either a cubic-bezier or a spring.
struct Easing {
    bool spring = false; Bezier bezier{.2f, 0, 0, 1}; Spring physics{.3f};
    constexpr Easing(Bezier b) : bezier(b) {}
    constexpr Easing(Spring p) : spring(true), physics(p) {}
    float At(float x) const noexcept { return spring ? physics.At(x) : bezier.At(x); }
};
namespace Curves {
inline constexpr Bezier emphasized{.2f, 0, 0, 1};   // Motion::Curve::Icon
inline constexpr Bezier drawer{.32f, .72f, 0, 1};   // iOS sheet curve: fast start, long settle
}
class Lane {
    float from_ = 0, to_ = 0;
    Motion::Time begin_{}, end_{};
    Easing curve_ = Curves::emphasized;
public:
    float Value(Motion::Time now) const noexcept {
        if (now >= end_) return to_;
        if (now <= begin_) return from_;
        return from_ + (to_ - from_) * curve_.At(Motion::Fraction(now, begin_, end_));
    }
    // Retargets from the value on screen now, so interruptions never jump.
    void Set(float target, Motion::Time now, Motion::Milliseconds delay, Motion::Milliseconds duration, Easing curve = Curves::emphasized) noexcept {
        if (target == to_) return;
        from_ = Value(now); to_ = target; curve_ = curve;
        if (duration.count() <= 0) { from_ = to_; begin_ = end_ = now; return; }
        begin_ = now + delay; end_ = begin_ + duration;
    }
    void Snap(float value) noexcept { from_ = to_ = value; begin_ = end_ = Motion::Time{}; }
    bool Moving(Motion::Time now) const noexcept { return from_ != to_ && now < end_; }
    float Target() const noexcept { return to_; }
};
namespace Reveal {
inline constexpr Motion::Milliseconds enter{240}, exit{140}, stagger{35}, fade{100};
inline constexpr float maskTravel = 24, buttonTravel = 12, maxBlur = 4;
// A button is seen, so pressable, once its row has shown its buttons for `seenAfter` and it was painted at half its opacity:
// about 100 ms after the pointer reached the row for the left one, 120 for the right one, 100 for both with reduced motion.
// A hand that aims at a button takes longer than that; a tap, or a press decided before the row was reached, does not.
inline constexpr Motion::Milliseconds seenAfter{100};
inline constexpr float seenOpacity = .5f;
}
class RowReveal {
    Lane lanes_[3]; // 0 = mask, 1 = left action, 2 = right action
    bool reduced_ = false;
    Motion::Time since_{};   // shown since
public:
    // `painted`: the time of the last picture on screen. slot: 0 = left action, 1 = right action.
    bool Seen(int slot, Motion::Time painted, Motion::Time now) const noexcept {
        return Shown() && now - since_ >= Reveal::seenAfter && Layer(slot + 1, painted).opacity >= Reveal::seenOpacity;
    }
    void Set(bool shown, Motion::Time now, bool reduced) noexcept {
        if (shown && !Shown()) since_ = now;
        reduced_ = reduced;
        for (int i = 0; i < 3; ++i) {
            if (reduced) lanes_[i].Set(shown ? 1.f : 0.f, now, Motion::Milliseconds(0), Reveal::fade);
            else if (shown) lanes_[i].Set(1, now, Reveal::stagger * i, Reveal::enter);
            else lanes_[i].Set(0, now, Motion::Milliseconds(0), Reveal::exit);
        }
    }
    void Snap(bool shown) noexcept { for (auto& lane : lanes_) lane.Snap(shown ? 1.f : 0.f); }
    LayerVisual Layer(int index, Motion::Time now) const noexcept {
        const float p = lanes_[index].Value(now);
        if (reduced_) return {p, 0, 0};
        const float travel = index == 0 ? Reveal::maskTravel : Reveal::buttonTravel;
        return {p, (1 - p) * travel, (1 - p) * Reveal::maxBlur};
    }
    bool Shown() const noexcept { return lanes_[0].Target() > 0; }
    bool Idle(Motion::Time now) const noexcept { for (auto& lane : lanes_) if (lane.Moving(now) || lane.Value(now) > 0) return false; return true; }
    Motion::Wake NextWake(Motion::Time now) const noexcept { for (auto& lane : lanes_) if (lane.Moving(now)) return Motion::Frame(); return {}; }
};
// Drawer: slides in from the window's right edge and leaves the same way
// (spatial consistency); sections fold on the same curve; wheel steps glide.
namespace DrawerMotion {
// Every drawer motion starts from rest on a critically damped spring (no click
// carries velocity, so nothing should leave at speed): enter, exit (snappier),
// section fold. Wheel steps keep the short emphasized curve.
// #127 motion spec §3 (Designer): drawers open on 1.0 / .30 s and close on 1.0 / .25 s, the same path both ways.
inline constexpr Spring enterSpring{.30f}, exitSpring{.25f}, foldSpring{.26f};
inline constexpr Motion::Milliseconds enter = Settle(.30f), exit = Settle(.25f), fold = Settle(.26f), scroll{160};
// The morph rides a critically damped spring (response 0.32 s): it leaves the
// popover from rest, so the hand-off frame is identical to the popover.
inline constexpr Spring morphSpring{.32f};
inline constexpr Motion::Milliseconds morph = Settle(.32f);
// Morph: the drawer list glides from the popover's rows into place; content the
// popover did not show fades in over the last 75%; "View all" leaves in the first 30%.
inline constexpr float morphLead = .25f, morphLinkOut = .3f;
inline constexpr float foldTravel = 8; // rows tuck up under their header as they fold
}
// Panel entrance: content settles down 6 DIP while fading in.
namespace Entrance { inline constexpr Motion::Milliseconds duration{180}; inline constexpr float travel = 6; }
}} // namespace NativeChrome::Downloads
