// Item 447: a full history (src/address.h, 1 000 pages) lets go of the page whose last visit is the oldest. Before, the
// page with the fewest visits left first and the date only settled ties: a page seen today once left before a page seen
// twice months ago, so a full history kept one of today's new pages. Every figure is printed, on the code before as on the
// code after; the program ends in error when one is wrong. No window, no WebView2.
//   history_oldest_first_test.exe
#include "../src/address.h"
#include "../src/profile-store.h"
#include "../src/trace-erase.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <sstream>
using namespace AddressBar;

static int failures = 0;
static void Expect(bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str()); if (!ok) ++failures; }
static std::string N(long long n) { return std::to_string(n); }

constexpr std::int64_t Day = 86400000, Now = 1766500000000;   // a fixed date: the result never depends on the day it runs
static std::wstring Page(const wchar_t* set, int i) { return std::wstring(L"https://") + set + L".example/p" + std::to_wstring(i); }
static int Count(const History& h, const std::wstring& host) { return static_cast<int>(std::count_if(h.Items().begin(), h.Items().end(), [&](const Visit& v) { return SiteOf(v.url) == host; })); }
static const Visit* At(const History& h, const std::wstring& url) { for (const auto& v : h.Items()) if (v.url == url) return &v; return nullptr; }
static std::string Bytes(const History& h) { std::ostringstream o; h.Write(o); return o.str(); }
static std::vector<std::wstring> Pages(const History& h) { std::vector<std::wstring> out; for (const auto& v : h.Items()) out.push_back(v.url); std::sort(out.begin(), out.end()); return out; }
constexpr int Limit = static_cast<int>(History::Limit);
// 1 000 pages of three months ago, two visits each; the first one is the oldest.
static History FullOfOldPages() {
    History h;
    for (int i = 0; i < Limit; ++i) for (int visit = 0; visit < 2; ++visit) h.Record(Page(L"old", i), L"Old", Now - 90 * Day + i * 1000 + visit);
    return h;
}

static void Today() {
    History h = FullOfOldPages();
    for (int i = 0; i < 40; ++i) h.Record(Page(L"today", i), L"Today", Now + i * 1000);
    const int today = Count(h, L"today.example"), old = Count(h, L"old.example");
    Expect(today == 40 && old == Limit - 40, "full of old pages with 2 visits, then 40 new pages seen once: " + N(today) + " of 40 left, " + N(old) + " old ones");
    Expect(!At(h, Page(L"old", 39)) && At(h, Page(L"old", 40)), "the 40 oldest are the ones that left");
    // The same date: the page with the fewest visits leaves.
    History tie; for (int i = 0; i < Limit; ++i) for (int visit = 0; visit < (i == 700 ? 1 : 2); ++visit) tie.Record(Page(L"same", i), L"", Now);
    tie.Record(Page(L"today", 0), L"", Now + 1);
    Expect(!At(tie, Page(L"same", 700)) && Count(tie, L"same.example") == Limit - 1, "same date everywhere: the page with the fewest visits left");
}

// A history filled by an import (its own dates and visits), then a day of browsing. The import itself never evicts.
static void AfterAnImport() {
    History h; int added = 0;
    for (int i = 0; i < Limit; ++i) added += h.Import(Page(L"imported", i), L"I", 2 + i % 5, Now - 30 * Day - i * 1000) == History::Imported::Added;
    const std::string before = Bytes(h);
    const bool full = h.Import(Page(L"imported", Limit), L"I", 500, Now) == History::Imported::Full;
    Expect(added == Limit && full && Bytes(h) == before, "import: 1 000 pages in, the next one refused, nothing evicted");
    for (int i = 0; i < 300; ++i) h.Record(Page(L"today", i), L"", Now + i * 1000);
    Expect(Count(h, L"today.example") == 300, "after a full import, 300 new pages: " + N(Count(h, L"today.example")) + " left");
}

// The address bar: the ranking (visits, then date) is the same; a full history must still hold what it ranks.
static void Suggestions_() {
    const std::wstring often = L"https://atelier.example/", once = L"https://atelier-neuf.example/", longAgo = L"https://atelier-ancien.example/";
    History h = FullOfOldPages(), brief; int visits = 0; std::int64_t t = Now;
    for (int i = 0; i < 80; ++i) h.Record(longAgo, L"Ancien", Now - Day + i);
    for (int i = 0; i < 3000; ++i) {
        h.Record(Page(L"today", i), L"", t += 1000);
        if (i % 50 == 0) { h.Record(often, L"Atelier", t += 1); brief.Record(often, L"Atelier", t); ++visits; }
    }
    h.Record(once, L"Neuf", t += 1000); brief.Record(once, L"Neuf", t);
    const auto* v = At(h, often);
    Expect(v && v->visits == visits, "3 000 new pages on a full history, one site opened every 50 pages: " + N(v ? v->visits : 0) + " visits kept of " + N(visits));
    const auto full = Suggest(L"atel", h), few = Suggest(L"atel", brief);
    Expect(!full.rows.empty() && full.rows[0].text == L"atelier.example" && full.completion == L"ier.example", "« atel »: the site seen often and lately comes first and completes the field");
    bool same = full.rows.size() == few.rows.size() && full.completion == few.completion;
    for (size_t i = 0; same && i < few.rows.size(); ++i) same = full.rows[i].text == few.rows[i].text && full.rows[i].url == few.rows[i].url;
    Expect(same, "the same rows in the same order as from a short history with the same two sites");
    // 60 visits come before one later visit: the number of visits ranks first, as before.
    Expect(few.rows.size() > 1 && few.rows[1].text == L"atelier-neuf.example", "then the site seen once, the last one opened");
    // What the rule means: a site opened 80 times, then never again in the 1 000 pages that follow, is forgotten.
    Expect(!At(h, longAgo), "a site opened 80 times, not once in the last 1 000 pages, has left");
}

// Two windows (two processes) on the same full history file, 30 new pages each.
static void TwoWindows() {
    const History base = FullOfOldPages(); History a = base, b = base;
    for (int i = 0; i < 30; ++i) { a.Record(Page(L"first", i), L"", Now + 2 * i); b.Record(Page(L"second", i), L"", Now + 2 * i + 1); }
    const History ab = History::Merge(base, a, b), ba = History::Merge(base, b, a);
    Expect(Count(ab, L"first.example") == 30 && Count(ab, L"second.example") == 30 && Count(ab, L"old.example") == Limit - 60,
        "two windows, 30 new pages each: " + N(Count(ab, L"first.example")) + " and " + N(Count(ab, L"second.example")) + " left in the file");
    Expect(Pages(ab) == Pages(ba), "the same pages whichever window saves last");
    // A window that comes with an old page the file never had: it does not push a newer one out.
    History full; for (int i = 0; i < Limit; ++i) full.Record(Page(L"today", i), L"", Now + i);
    History late; late.Record(Page(L"old", 1), L"", Now - 90 * Day);
    const History merged = History::Merge(History{}, late, full);
    Expect(Count(merged, L"today.example") == Limit && merged.Items().size() == History::Limit, "an old page brought by a window never takes the place of a newer one");
}

// « Annuler » after a removal: the page is back even when it is the oldest of a full history.
static void Undo() {
    History h = FullOfOldPages(); const auto taken = h.TakePage(Page(L"old", 5));
    h.Record(Page(L"today", 0), L"", Now); for (const auto& v : taken) h.Restore(v);
    const auto* v = At(h, Page(L"old", 5));
    Expect(taken.size() == 1 && v && v->visits == 2 && v->last == taken[0].last && h.Items().size() == History::Limit && At(h, Page(L"today", 0)), "a removed page comes back as it was, today's page stays");
}

// Titles written apart (src/history-save.h, point 7): the write's result, then what this window did meanwhile on top.
static void Titles() {
    History start = FullOfOldPages(); start.Record(Page(L"today", 0), L"First title", Now);
    start.SetTitle(Page(L"today", 0), L"Second title"); start.SetTitle(Page(L"old", 1), L"Leaves");   // old 1 is now the oldest
    const History written = start; History here = start;
    for (int i = 1; i <= 20; ++i) here.Record(Page(L"today", i), L"", Now + i);
    here.SetTitle(Page(L"today", 0), L"Third title");
    const History after = History::Merge(start, here, written);
    const auto* v = At(after, Page(L"today", 0));
    Expect(Pages(after) == Pages(here) && Count(after, L"today.example") == 21 && !At(after, Page(L"old", 1)), "20 pages opened during a title's write: all kept, the pages that left do not come back");
    Expect(v && v->title == L"Third title" && v->visits == 1, "the title changed meanwhile is the one kept, no visit counted twice");
    Expect(!here.SetTitle(Page(L"old", 1), L"Again") && !At(here, Page(L"old", 1)), "a title for a page that left brings nothing back");
}

// The file: same format, a full one read as it was; then « Effacer les données » for a period on it.
static void FileAndPeriod() {
    std::string text = "browser-history 1\n";
    for (int i = 0; i < Limit; ++i) text += N(1 + i % 7) + "\t" + N(Now - 90 * Day + (i * 7919 % Limit) * 1000) + "\thttps://saved.example/p" + N(i) + "\tPage " + N(i) + "\n";
    std::istringstream in(text); const History read = History::Read(in);
    Expect(read.Items().size() == History::Limit && Bytes(read) == text, "a full history already saved: read whole and written back byte for byte");

    wchar_t tmp[MAX_PATH]; GetTempPathW(MAX_PATH, tmp);
    const std::wstring dir = std::wstring(tmp) + L"history-oldest-first-test-" + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(dir.c_str(), nullptr); const std::wstring path = dir + L"\\history";
    History mine = read, base = read; for (int i = 0; i < 40; ++i) mine.Record(Page(L"today", i), L"", Now + i);
    mine.Record(L"https://saved.example/p3", L"", Now + 50);   // an old page seen again today
    const bool saved = ProfileStore::WriteAtomic(path, text); std::vector<std::wstring> gone; std::string left;
    const auto outcome = TraceErase::History(dir, path, Now, mine, base, 5000, &gone);
    ProfileStore::ReadAll(path, left);
    const bool none = std::none_of(mine.Items().begin(), mine.Items().end(), [](const Visit& v) { return v.last >= Now; });
    Expect(saved && outcome == TraceErase::Outcome::Done && gone.size() == 41 && none && left == Bytes(mine) && left.find("today.example") == std::string::npos,
        "clear « since today » on a full history: " + N(static_cast<long long>(gone.size())) + " pages erased of 41, none of today left on disk");
    Expect(static_cast<int>(mine.Items().size()) == Limit - 41, "the older pages stay: " + N(static_cast<long long>(mine.Items().size())));
    WIN32_FIND_DATAW fd{}; const HANDLE find = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (find != INVALID_HANDLE_VALUE) { do { DeleteFileW((dir + L"\\" + fd.cFileName).c_str()); } while (FindNextFileW(find, &fd)); FindClose(find); }
    RemoveDirectoryW(dir.c_str());
}

// Each new page on a full history looks for the oldest and closes the gap (EraseAt walks the whole index).
template <class F> static double Us(F f) { const auto t0 = std::chrono::steady_clock::now(); f(); return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count(); }
static void Time() {
    constexpr int New = 3000; std::vector<std::wstring> urls; for (int i = 0; i < New; ++i) urls.push_back(Page(L"today", i));
    double full = 1e18, room = 1e18, save = 1e18, merge = 1e18;
    for (int round = 0; round < 5; ++round) {
        History h = FullOfOldPages(); full = std::min(full, Us([&] { for (int i = 0; i < New; ++i) h.Record(urls[i], L"", Now + i); }) / New);
        History e; room = std::min(room, Us([&] { for (int i = 0; i < 900; ++i) e.Record(urls[i], L"", Now + i); }) / 900);
        save = std::min(save, Us([&] { std::istringstream in(Bytes(h)); const auto r = History::Read(in); if (r.Items().size() != History::Limit) ++failures; }));
        const History theirs = FullOfOldPages(); merge = std::min(merge, Us([&] { const auto r = History::Merge(History{}, h, theirs); if (r.Items().size() != History::Limit) ++failures; }));
    }
    std::printf("     time of one new page: %.1f us on a full history, %.1f us with room; writing and reading the whole text once: %.0f us; worst merge (1 000 pages onto 1 000 others): %.0f us\n", full, room, save, merge);
    Expect(full < 2000, "a new page on a full history stays far under a frame (limit 2 ms)");
}

int main() {
    Today(); AfterAnImport(); Suggestions_(); TwoWindows(); Undo(); Titles(); FileAndPeriod(); Time();
    std::printf("history_oldest_first_test: %s\n", failures ? ("FAILED (" + N(failures) + ")").c_str() : "OK");
    return failures ? 1 : 0;
}
