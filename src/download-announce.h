#pragma once
#include "i18n.h"
// Screen readers (QA 16/12 Téléchargements 6): a download that finishes, fails (a block included) or waits for a decision
// (« À confirmer ») is said once, politely, with its file name and the words its row shows; never a progress step, never
// a state the person caused (pause, cancel), never a row read back from the history. Several changes close together are
// said as one message (at most three names, then how many more): finishing ten files never floods the reader.
// Pure: main.cpp observes the list (DownloadsChanged), queues what Observe returns and speaks Batch a moment later.
#include <string>
#include <vector>
#include "downloads.h"

namespace NativeChrome { namespace Downloads { namespace Announce {
// Item::spoken holds the last category seen (0 = never seen: a row from the history or another window's list).
enum Category : unsigned char { Unseen = 0, Active, Held, Completed, Failed, Cancelled };
inline Category CategoryOf(const Item& item) {
    switch (item.state) {
    case State::InProgress: return item.held ? Held : Active;
    case State::Paused: return Active;
    case State::Completed: return Completed;   // a file found gone later stays « Completed »: not said again
    case State::Failed: return Failed;          // blocks are failures whose reason reads « Bloqué · … »
    case State::Cancelled: return Cancelled;
    }
    return Active;
}
// A failure always says it failed: « Échec · <reason> ». A block (« Bloqué · … ») and the removal during the scan read as
// their row does, and a text that already says « Échec » is never doubled. Decided from the item's reason, not the text.
inline std::wstring FailureSpoken(const Item& item) {
    if (const I18n::Id* id = GeneratedReason(item.reason))
        if (*id == I18n::Id::download_blocked_dangerous || *id == I18n::Id::download_blocked_check_failed || *id == I18n::Id::download_blocked_policy ||
            *id == I18n::Id::download_removed_during_check)
            return FailureText(item.reason);
    const std::wstring shown = FailureText(item.reason);
    const auto& failed = I18n::EntryOf(I18n::Id::downloads_failed);
    if (shown.rfind(failed.fr, 0) == 0 || shown.rfind(failed.en, 0) == 0) return shown;
    return TRF(downloads_announce_failed, shown);
}
// What a row says, as it reads on screen: « rapport.pdf, Terminé », « setup.exe, Bloqué · fichier dangereux »,
// « data.zip, Échec · Disque plein », « outil.exe, À confirmer ».
inline std::wstring Spoken(const Item& item) {
    const std::wstring name = FileName(item.path);
    switch (CategoryOf(item)) {
    case Completed: return TRF(a11y_status_and_prefix, name, TR(downloads_state_completed));
    case Failed: return TRF(a11y_status_and_prefix, name, FailureSpoken(item));
    case Held: return TRF(a11y_status_and_prefix, name, TR(downloads_state_held));
    default: return {};
    }
}
// A row this session creates (the engine's download, a page saved as PDF) starts « seen running »: its first end is said
// even when it is already over before the list is first observed (a tiny file, a block at the start, the PDF written).
inline void Started(Item& item) { item.spoken = Active; }
// Records the item's category; the words to say when it just reached one that is said (empty otherwise).
inline std::wstring Observe(Item& item) {
    const Category now = CategoryOf(item), before = static_cast<Category>(item.spoken);
    item.spoken = now;
    if (before == Unseen || before == now) return {};
    if (KeptAside(item)) return {};   // QA N1: a keep kept aside is said in its own words (download_kept_announce, src/download-kept.h)
    return now == Completed || now == Failed || now == Held ? Spoken(item) : std::wstring();
}
// One message for the changes queued together: up to three, each a sentence; past three, the first two then the count.
inline std::wstring Batch(const std::vector<std::wstring>& lines) {
    std::wstring out; const size_t shown = lines.size() > 3 ? 2 : lines.size();
    for (size_t i = 0; i < shown; ++i) { if (!out.empty()) out += L" "; out += lines[i] + L"."; }
    if (lines.size() > shown) { out += L" "; out += TRP(downloads_announce_more, lines.size() - shown); }
    return out;
}
}}} // namespace NativeChrome::Downloads::Announce
