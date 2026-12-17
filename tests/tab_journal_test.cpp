// « Onglets » 3: the app's own list of a tab's pages (src/tab-journal.h), driven against a stand-in engine that keeps its
// entries the way WebView2 does (a navigation drops the entries after the current one, Back / Forward move in them, a
// redirect commits where it ends). The coordinator's sequence: a tab with pages, redirects and same-page changes,
// closed and reopened (a new engine on the shown page), new pages of the engine's own, then Back to the very first page
// and Forward to the last: the engine's Back first, then the list from where the tab was reopened, no page skipped or
// seen twice; the buttons' state; the 50-page cap; history cleared / one page deleted; a stray engine step.
// Pure: no window, no engine.
#include "../src/tab-journal.h"
#include <cstdio>
#include <map>
#include <string>

namespace TJ = TabJournal;
static int checks = 0, failures = 0;
static void Check(bool ok, const std::string& what) { ++checks; if (!ok) { std::printf("FAIL %s\n", what.c_str()); ++failures; } }

// The engine: its entries, its place; every commit reported to the journal as the host does (SourceChanged).
struct Engine {
    std::vector<std::wstring> e; int i = -1; std::map<std::wstring, std::wstring> redirects;
    std::wstring Shown() const { return i >= 0 ? e[i] : L""; }
    bool CanBack() const { return i > 0; }
    bool CanForward() const { return i + 1 < static_cast<int>(e.size()); }
    void Navigate(TJ::Journal& j, const std::wstring& uri, bool sameDocument = false) {
        const auto r = redirects.count(uri) ? redirects.at(uri) : uri;
        if (i >= 0 && e[i] == r) { TJ::Commit(j, r, TJ::Kind::Reload, sameDocument); return; }   // the same address: replaced
        e.resize(static_cast<size_t>(i + 1)); e.push_back(r); ++i; TJ::Commit(j, r, TJ::Kind::New, sameDocument);
    }
    void Step(TJ::Journal& j, int d) { i += d; TJ::Commit(j, e[i], TJ::Kind::BackForward, false); }
};
// The host's Back / Forward (src/tabs-integration.h JournalStep): the engine's own step, or an address-only navigation.
static bool Go(TJ::Journal& j, Engine& g, int d) {
    const auto m = d < 0 ? TJ::Back(j) : TJ::Forward(j);
    if (m.kind == TJ::Move::None) return false;
    if (m.kind == TJ::Move::Engine) { if (d < 0 ? g.CanBack() : g.CanForward()) { g.Step(j, d); return true; } TJ::Cancel(j); return false; }
    g.Navigate(j, j.pages[m.index].uri); return true;
}

int main() {
    // ---- The sequence ----
    TJ::Journal j; Engine g; g.redirects[L"https://b.test/"] = L"https://b.test/home";
    g.Navigate(j, L"https://a.test/");
    g.Navigate(j, L"https://b.test/");                 // redirected: the list keeps where it ended
    g.Navigate(j, L"https://c.test/");
    g.Navigate(j, L"https://c.test/#part", true);      // a same-page change: a page of its own, as for the engine
    g.Navigate(j, L"https://d.test/");
    TJ::Title(j, L"https://d.test/", L"D");
    Check(j.pages.size() == 5 && j.at == 4 && j.pages[1].uri == L"https://b.test/home" && j.pages[3].uri == L"https://c.test/#part" && j.pages[4].title == L"D", "the list: 5 pages, the redirect where it ended, the fragment, the title");
    g.Navigate(j, L"https://d.test/");                 // the same address: no new page
    Check(j.pages.size() == 5 && j.at == 4, "the same address again: no new page");
    // Back twice by the engine, then Forward: the list follows it.
    Go(j, g, -1); Go(j, g, -1); Check(j.at == 2 && g.Shown() == L"https://c.test/" && j.EngineBack() && j.EngineForward(), "Back twice: the engine's own steps");
    Go(j, g, 1); Go(j, g, 1); Check(j.at == 4 && g.Shown() == L"https://d.test/", "Forward twice");
    // Closed, then reopened: a new engine on the shown page (what the closed tab keeps: the list and the place).
    TJ::Journal kept = j; TJ::NewEngine(kept); Engine r; r.Navigate(kept, kept.pages[kept.at].uri);
    Check(kept.at == 4 && kept.floor == 4 && kept.ceil == 4 && !kept.stale && kept.CanBack() && !kept.EngineBack(), "reopened: the place kept, Back from the list (the engine has none)");
    // The engine's own new pages after the reopening.
    r.Navigate(kept, L"https://e.test/"); r.Navigate(kept, L"https://e.test/?q=1", true);
    Check(kept.pages.size() == 7 && kept.at == 6 && kept.floor == 4 && kept.ceil == 6, "two new pages of the engine's own");
    // Back to the very first page: every page once, in order.
    std::vector<std::wstring> seen{r.Shown()}; while (Go(kept, r, -1)) seen.push_back(r.Shown());
    const std::vector<std::wstring> backward{L"https://e.test/?q=1", L"https://e.test/", L"https://d.test/", L"https://c.test/#part", L"https://c.test/", L"https://b.test/home", L"https://a.test/"};
    Check(seen == backward, "Back to the start: the engine's pages first, then the list from where it was reopened, none skipped or twice");
    Check(!kept.CanBack() && kept.CanForward() && kept.at == 0, "at the first page: Back greyed, Forward active");
    // Forward to the last: the same pages the other way.
    seen = {r.Shown()}; while (Go(kept, r, 1)) seen.push_back(r.Shown());
    Check(seen == std::vector<std::wstring>(backward.rbegin(), backward.rend()), "Forward to the end: the same pages, in order");
    Check(kept.CanBack() && !kept.CanForward(), "at the last page: Forward greyed");
    // Back again: now the engine holds the pages it walked through (its own Back first again).
    { const int before = kept.at; Go(kept, r, -1); Check(kept.at == before - 1 && kept.EngineBack(), "after walking forward, the engine's Back is used again"); }
    // A new page in the middle drops the pages after it.
    while (Go(kept, r, -1) && kept.at > 2) {}
    r.Navigate(kept, L"https://f.test/");
    Check(kept.at == 3 && kept.pages.size() == 4 && !kept.CanForward() && kept.pages[3].uri == L"https://f.test/", "another link: the pages after it go");
    // A reload: no new page.
    r.Navigate(kept, L"https://f.test/"); Check(kept.pages.size() == 4, "a reload: no new page");

    // ---- A stray engine step where its entries are not ours (after a jump back past the floor) ----
    {   TJ::Journal s; Engine e; for (auto u : {L"https://1.test/", L"https://2.test/", L"https://3.test/"}) e.Navigate(s, u);
        TJ::NewEngine(s); Engine n; n.Navigate(s, s.pages[s.at].uri);
        Go(s, n, -1);   // an address-only navigation to 2: the engine now holds 3, then 2
        Check(s.at == 1 && TJ::StrayEngineStep(s) && n.CanBack(), "after a jump back: the engine's own Back would be a stray step (to 3)");
        Go(s, n, -1); Check(s.at == 0 && n.Shown() == L"https://1.test/", "Back again goes by the list (1)"); }

    // ---- 50 pages at most ----
    {   TJ::Journal c; Engine e; for (int k = 0; k < 60; ++k) e.Navigate(c, L"https://p.test/" + std::to_wstring(k));
        Check(c.pages.size() == 50 && c.pages.front().uri == L"https://p.test/10" && c.at == 49 && c.stale, "60 pages: the newest 50 kept");
        int back = 0; while (Go(c, e, -1)) ++back; Check(back == 49 && c.pages[c.at].uri == L"https://p.test/10", "Back stops at the oldest page kept"); }

    // ---- History cleared, one page deleted ----
    {   TJ::Journal c; Engine e; for (auto u : {L"https://1.test/", L"https://2.test/", L"https://3.test/"}) e.Navigate(c, u);
        TJ::Clear(c); Check(c.pages.size() == 1 && c.at == 0 && !c.CanBack() && c.pages[0].uri == L"https://3.test/", "history cleared: the list empties, the shown page alone");
        TJ::Journal d; Engine f; for (auto u : {L"https://1.test/", L"https://2.test/", L"https://1.test/x", L"https://3.test/"}) f.Navigate(d, u);
        TJ::Forget(d, L"https://2.test/"); Check(d.pages.size() == 3 && d.at == 2 && d.floor == 2 && d.stale, "one page deleted: it leaves the list, the engine's Back no longer used");
        std::vector<std::wstring> seen2{f.Shown()}; while (Go(d, f, -1)) seen2.push_back(f.Shown());
        Check(seen2 == std::vector<std::wstring>{L"https://3.test/", L"https://1.test/x", L"https://1.test/"}, "Back never shows the deleted page");
        TJ::Journal e2; TJ::Forget(e2, L"x"); TJ::Clear(e2); Check(e2.Empty(), "an empty list stays empty"); }

    // ---- An engine step refused (no step of its own after all): nothing moves ----
    {   TJ::Journal c; Engine e; e.Navigate(c, L"https://1.test/"); e.Navigate(c, L"https://2.test/");
        auto m = TJ::Back(c); Check(m.kind == TJ::Move::Engine && c.step == -1, "Back: the engine's own"); TJ::Cancel(c); Check(c.step == 0 && c.at == 1, "refused: nothing moved"); }

    std::printf("%s %d checks, %d failures\n", failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
