// « Onglets » 3 (quality review 16/12, Designer's board « Onglet rouvert, historique et vue partagée », coordinator's four
// precisions): the app's own list of a tab's pages, so that a tab reopened with Ctrl+Maj+T gets its Back / Forward again.
// WebView2 cannot copy a history into a new engine: the app keeps, per tab and in memory only, its pages (address and
// title, 50 at most) and the position in them, updated at every committed navigation and every change of address in the
// page (Commit). A reopened tab starts a new engine on the page it showed; its engine then holds its own new pages.
//
// The engine's entries the app can trust are pages[floor .. ceil] (contiguous, its own Back / Forward between them).
// Back: the engine's Back while it has one of its own (at > floor); then the list goes on from there by an address-only
// navigation (never a form sent again) to pages[at - 1], which becomes the engine's new floor (its older entries are not
// ours any more: `stale`). Forward the same way past `ceil`. No page skipped or seen twice; a redirect keeps the place it
// ended at; a same-page change (fragment, pushState) is a page like any other, as the engine counts it.
//
// Pure (no WebView2): src/tabs-integration.h feeds it the engine's events and acts on its answers;
// tests/tab_journal_test.cpp drives sequences of them.
#pragma once
#include <algorithm>
#include <string>
#include <vector>

namespace TabJournal {

inline constexpr int keep = 50;   // pages kept per tab (the oldest go first)

struct Page { std::wstring uri, title; };

// A closed tab's split view (or a reopened tab's, waiting for its neighbour): the neighbour (its serial, its title for
// the announcement), whether the tab came before it, both shares, the orientation (Split::Orientation as an int).
struct SplitWish { unsigned neighbour = 0; std::wstring title; bool before = false; float weight = 1, neighbourWeight = 1; int orientation = 0; };

// What the engine reported for the navigation that just committed.
enum class Kind { New, BackForward, Reload };

struct Journal {
    std::vector<Page> pages; int at = -1;
    int floor = 0, ceil = -1;   // pages[floor .. ceil]: the engine's own entries
    bool stale = false;         // the engine has entries before `floor` that are not ours (after a jump back past it)
    int want = -1;              // an address-only navigation the app asked to pages[want], until it commits
    int step = 0;               // a Back (-1) / Forward (+1) the app asked of the engine, until it commits
    bool Empty() const { return at < 0 || pages.empty(); }
    bool CanBack() const { return !Empty() && at > 0; }
    bool CanForward() const { return !Empty() && at + 1 < static_cast<int>(pages.size()); }
    bool EngineBack() const { return !Empty() && at > floor; }
    bool EngineForward() const { return !Empty() && at < ceil; }
    const Page* Shown() const { return Empty() ? nullptr : &pages[at]; }
};

// Keeps the newest `keep` pages.
inline void Trim(Journal& j) {
    const int extra = static_cast<int>(j.pages.size()) - keep; if (extra <= 0) return;
    j.pages.erase(j.pages.begin(), j.pages.begin() + extra);
    j.at = std::max(0, j.at - extra); j.ceil = std::max(0, j.ceil - extra);
    if (j.floor < extra) j.stale = true;   // the engine keeps entries the list no longer has
    j.floor = std::max(0, j.floor - extra);
    if (j.want >= 0) j.want = j.want >= extra ? j.want - extra : -1;
}

// A new entry after the shown one (the engine drops its forward entries the same way).
inline void Push(Journal& j, const std::wstring& uri) {
    if (!j.Empty() && j.pages[j.at].uri == uri) return;   // the same address again: the engine replaces its entry
    j.pages.resize(static_cast<size_t>(j.at + 1)); j.pages.push_back({uri, L""}); ++j.at; j.ceil = j.at;
    if (j.floor > j.at) j.floor = j.at;
    Trim(j);
}

// The engine committed `uri` (SourceChanged: a new document of `kind`, or a change of address in the page).
inline void Commit(Journal& j, const std::wstring& uri, Kind kind, bool sameDocument) {
    if (uri.empty()) return;
    const int n = static_cast<int>(j.pages.size());
    if (j.want >= 0 && j.want < n) {   // the app's address-only navigation: one new engine entry after its current one
        const int k = j.want; j.want = -1; j.step = 0;
        if (k < j.at) { j.floor = j.ceil = k; j.stale = true; }   // back past the floor: the engine's older entries are not ours
        else if (k > j.at) j.ceil = k;                            // forward past the ceiling: one more of its own
        else j.floor = j.ceil = k;                                // a new engine on the shown page
        j.at = k; j.pages[k].uri = uri; return;
    }
    if (j.step != 0 && !j.Empty()) {   // the engine's own Back / Forward, asked by the app
        j.at = std::clamp(j.at + j.step, 0, n - 1); j.step = 0; j.pages[j.at].uri = uri; return;
    }
    if (kind == Kind::BackForward && !sameDocument && !j.Empty()) {   // the engine moved by itself (a script, its own keys)
        const bool back = j.at - 1 >= j.floor && j.pages[j.at - 1].uri == uri, forward = j.at + 1 <= j.ceil && j.pages[j.at + 1].uri == uri;
        if (back || (!forward && j.at - 1 >= j.floor)) --j.at; else if (forward || j.at + 1 <= j.ceil) ++j.at; else { Push(j, uri); return; }
        j.pages[j.at].uri = uri; return;
    }
    if (kind == Kind::Reload && !sameDocument && !j.Empty()) { j.pages[j.at].uri = uri; return; }
    Push(j, uri);
}

inline void Title(Journal& j, const std::wstring& uri, const std::wstring& title) {
    if (!j.Empty() && j.pages[j.at].uri == uri) j.pages[j.at].title = title;
}

// What Back / Forward does: the engine's own step, an address-only navigation to pages[index], or nothing.
struct Move { enum Kind { None, Engine, Navigate } kind = None; int index = -1; };
inline Move Back(Journal& j) {
    if (!j.CanBack()) return {};
    if (j.EngineBack()) { j.step = -1; j.want = -1; return {Move::Engine, j.at - 1}; }
    j.want = j.at - 1; j.step = 0; return {Move::Navigate, j.at - 1};
}
inline Move Forward(Journal& j) {
    if (!j.CanForward()) return {};
    if (j.EngineForward()) { j.step = 1; j.want = -1; return {Move::Engine, j.at + 1}; }
    j.want = j.at + 1; j.step = 0; return {Move::Navigate, j.at + 1};
}
// The engine refused or failed the step it was asked: nothing moved.
inline void Cancel(Journal& j) { j.want = -1; j.step = 0; }

// A new engine for this tab (a reopened tab, a tab woken from sleep): it holds the shown page only, loaded by the app.
inline void NewEngine(Journal& j) {
    if (j.Empty()) return;
    j.floor = j.ceil = j.at; j.stale = false; j.step = 0; j.want = j.at;
}

// History cleared (by hand, for a period, « Effacer en quittant »): the list goes, the shown page stays alone.
inline void Clear(Journal& j) {
    if (j.Empty()) { j = {}; return; }
    const Page shown = j.pages[j.at]; j = {}; j.pages.push_back(shown); j.at = 0; j.ceil = 0; j.stale = true;
}
// One address deleted from the history: it leaves the list (never the shown page, whose engine still holds it). The
// engine's entries no longer match the list: from here Back / Forward go by the list.
template <class Match> void ForgetIf(Journal& j, Match match) {
    if (j.Empty()) return;
    bool gone = false;
    for (int i = static_cast<int>(j.pages.size()) - 1; i >= 0; --i) {
        if (i == j.at || !match(j.pages[i].uri)) continue;
        j.pages.erase(j.pages.begin() + i); gone = true;
        if (i < j.at) --j.at;
        if (j.want == i) j.want = -1; else if (j.want > i) --j.want;
    }
    if (gone) { j.floor = j.ceil = j.at; j.stale = true; }
}
inline void Forget(Journal& j, const std::wstring& uri) { ForgetIf(j, [&](const std::wstring& u) { return u == uri; }); }

// The engine starts a Back / Forward of its own (a page's script, the mouse's side buttons over the page) where its
// entries are not ours (before the floor after a jump back): the host cancels it and moves by the list instead.
inline bool StrayEngineStep(const Journal& j) { return !j.Empty() && j.step == 0 && j.want < 0 && j.stale && j.at == j.floor; }

}  // namespace TabJournal
