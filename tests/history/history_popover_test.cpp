// The small « Historique » window of the toolbar icon (src/history-popover.h, ticket 252): its four pages and their texts,
// the window itself (off screen, never activated) with the pointer, the keyboard and what a screen reader reads, then its
// states drawn off screen.
// Usage: history_popover_test.exe <repo root> <output folder>
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <chrono>
#include <cstdio>
#include "../../src/history-popover.h"

using namespace NativeChrome;
using namespace NativeChrome::HistoryView;
namespace UI = NativeChrome::HistoryUI;
namespace Panel = NativeChrome::Downloads::Panel;
namespace DrawerMotion = NativeChrome::Downloads::DrawerMotion;
static int failures = 0, checks = 0;
static void Expect(bool ok, const char* what) { ++checks; std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++failures; }

static const std::int64_t day = 86400000LL, hour = 3600000LL, minute = 60000LL;
static const std::int64_t noon = 20000 * day + 11 * hour;   // local 12:00 with a +1h offset

static void ModelChecks() {
    AddressBar::History h;
    for (int i = 0; i < 9; ++i) h.Record(L"https://site" + std::to_wstring(i) + L".example/", L"Page " + std::to_wstring(i), noon - (9 - i) * minute);
    auto four = Latest(h, 4);
    Expect(four.size() == 4 && four[0].title == L"Page 8" && four[1].title == L"Page 7" && four[2].title == L"Page 6" && four[3].title == L"Page 5", "the four latest pages, newest on top");
    h.Record(L"https://site2.example/", L"Page 2", noon);
    four = Latest(h, 4); const auto all = Entries(h);
    Expect(four[0].title == L"Page 2" && four[1].title == L"Page 8" && all.size() == 9, "a page seen again comes back on top, once");
    bool same = true; for (size_t i = 0; i < four.size(); ++i) same = same && four[i].url == all[i].url && four[i].title == all[i].title && four[i].host == all[i].host && four[i].last == all[i].last;
    Expect(same, "the same pages, in the same order, as the full history's first four");
    AddressBar::History equal; for (int i = 0; i < 6; ++i) equal.Record(L"https://e" + std::to_wstring(i) + L".example/", L"", noon);
    const auto e = Latest(equal, 4), eAll = Entries(equal); same = e.size() == 4; for (size_t i = 0; same && i < 4; ++i) same = e[i].url == eAll[i].url;
    Expect(same, "same time: the full history's order too");
    Expect(Latest(AddressBar::History{}, 4).empty() && Latest(h, 20).size() == 9 && Latest(h, 0).empty(), "none, fewer than asked, none asked");

    for (auto locale : {I18n::Locale::Fr, I18n::Locale::En}) {
        I18n::SetForProcess(locale); const bool fr = locale == I18n::Locale::Fr; const std::wstring yesterday = fr ? L"hier" : L"yesterday";
        Expect(RecentWhen(noon - 2 * hour, noon, hour) == L"10:00", "today: the time");
        Expect(RecentWhen(noon - 13 * hour, noon, hour) == yesterday && RecentWhen(noon - 12 * hour, noon, hour) == L"00:00", "yesterday: « hier » / « yesterday » without the time, from midnight on");
        Expect(RecentWhen(noon - 3 * day, noon, hour) == WhenText(noon - 3 * day, noon, hour) && RecentWhen(noon - 400 * day, noon, hour) == WhenText(noon - 400 * day, noon, hour), "before: the full history's date");
        Expect(RecentWhen(0, noon, hour).empty(), "no time known: none shown");
        Expect(std::wstring(TR(history_view_all)) == (fr ? L"Voir tout" : L"View all"), "« Voir tout » / « View all »");
    }
    I18n::SetForProcess(I18n::Locale::Fr);
    auto width = [](const std::wstring& t) { return static_cast<float>(t.size()); };
    Expect(FitDetail(L"github.com", L"14:05", 18, width) == L"github.com \u00b7 14:05", "it fits: whole");
    Expect(FitDetail(L"a-very-long-name.example", L"14:05", 18, width) == L"a-very-lo\u2026 \u00b7 14:05", "too long: the site cut with « … », the time whole");
    Expect(FitDetail(L"a-very-long-name.example", L"14:05", 3, width) == L"\u2026 \u00b7 14:05", "no room at all: the time is still whole");
    Expect(FitDetail(L"ab\U0001F600cdefgh", L"hier", 11, width) == L"ab\u2026 \u00b7 hier", "never half a character");
    Expect(FitDetail(L"", L"hier", 11, width) == L"hier" && FitDetail(L"x.example", L"", 11, width) == L"x.example", "one of the two missing: no dot alone");
    Expect(UntilMidnight(noon, hour) == 12 * hour && UntilMidnight(noon + 12 * hour, hour) == day && UntilMidnight(noon + 12 * hour - 1, hour) == 1, "until the local day changes");
}

// A very large history: opening reads the pages in memory, a small part of a frame.
static void LargeChecks() {
    AddressBar::History h; size_t added = 0;
    for (int i = 0; i < 20000; ++i) { h.Record(L"https://large.example/" + std::to_wstring(i), L"Page " + std::to_wstring(i), noon + i); ++added; }
    double best = 1e9; std::vector<Entry> four;
    for (int k = 0; k < 5; ++k) { const auto from = std::chrono::steady_clock::now(); four = Latest(h, 4); best = std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count()); }
    std::printf("     %zu pages kept of %zu: the four latest in %.2f ms\n", h.Items().size(), added, best);
    Expect(four.size() == 4 && four[0].title == L"Page 19999" && best < 16, "a very large history: the four latest within one frame");
}

static AddressBar::History Pages(int count, std::int64_t now) {
    AddressBar::History h; const wchar_t* titles[] = {L"Plan\u00e8te \u2014 Le Monde", L"browser \u00b7 GitHub", L"Browser Design \u2014 Paper", L"M\u00e9t\u00e9o Paris \u2014 12\u00b0, nuageux", L"Cinqui\u00e8me", L"Sixi\u00e8me"};
    const wchar_t* urls[] = {L"https://www.lemonde.fr/planete/", L"https://github.com/", L"https://paper.design/", L"https://meteofrance.com/", L"https://five.example/", L"https://six.example/"};
    for (int i = count - 1; i >= 0; --i) h.Record(urls[i], titles[i], now - (i + 1) * minute);
    return h;
}

struct Window {
    AddressBar::History history; UI::Popover pop; HWND owner = nullptr; std::int64_t now = 0;
    std::vector<std::pair<std::wstring, bool>> opened; std::vector<std::wstring> removed, said; int viewAll = 0, closed = 0, closedByKey = 0;
    Window(const std::wstring& root, int pages) {
        WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"HistoryPopoverOwner"; RegisterClassW(&wc);
        owner = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"", WS_POPUP, -12000, -12000, 10, 10, nullptr, nullptr, wc.hInstance, nullptr);
        // Noon of a local day, whatever the machine's time zone: the texts do not change under the test.
        const auto offset = DownloadsUI::LocalOffsetMs(); now = 20000 * day + 12 * hour - offset; pop.ClockForTest(now); history = Pages(pages, now);
        UI::Popover::Hooks hooks; hooks.schedule = [](Motion::Time) {}; hooks.open = [this](const std::wstring& url, bool tab) { opened.push_back({url, tab}); };
        hooks.remove = [this](const std::wstring& url) { removed.push_back(url); history.Remove(url); pop.Changed(); };
        hooks.viewAll = [this] { ++viewAll; }; hooks.closed = [this](bool key) { ++closed; closedByKey += key; }; hooks.announce = [this](const std::wstring& t) { said.push_back(t); };
        Expect(pop.Create(wc.hInstance, owner, root, &history, hooks), "window created");
    }
    ~Window() { const HWND h = pop.Window(); pop.Dispose(); if (h) DestroyWindow(h); DestroyWindow(owner); }
    std::vector<const UI::Piece*> Rows() const { std::vector<const UI::Piece*> out; for (const auto& p : pop.PiecesForTest()) if (p.kind == UI::PieceKind::Page && !p.leaving) out.push_back(&p); return out; }
    bool Has(UI::PieceKind kind) const { for (const auto& p : pop.PiecesForTest()) if (p.kind == kind && !p.leaving) return true; return false; }
    void Settle(int ms = 420) { const ULONGLONG until = GetTickCount64() + static_cast<ULONGLONG>(ms); while (GetTickCount64() < until) { pop.Frame(Motion::Now()); pop.PaintForTest(Motion::Now()); Sleep(8); } }
    LPARAM At(Design::Box b) const { const float k = GetDpiForWindow(pop.Window()) / 96.f; return MAKELPARAM(static_cast<int>((b.left + b.right) / 2 * k), static_cast<int>((b.top + b.bottom) / 2 * k)); }
    // Painted only until the press: a frame would look for the real pointer, which is elsewhere.
    void Click(LPARAM at, WPARAM keys = 0) { SendMessageW(pop.Window(), WM_MOUSEMOVE, 0, at); for (int i = 0; i < 40; ++i) { Sleep(8); pop.PaintForTest(Motion::Now()); } SendMessageW(pop.Window(), WM_LBUTTONDOWN, MK_LBUTTON | keys, at); SendMessageW(pop.Window(), WM_LBUTTONUP, keys, at); }
    float RowTop(size_t i) const { return Rows()[i]->top.Target(); }
};

static void WindowChecks(const std::wstring& root) {
    {   // Geometry and rows
        Window w(root, 6); w.pop.ShowForTest(); const auto rows = w.Rows(); RECT r{}; GetWindowRect(w.pop.Window(), &r); const float k = GetDpiForWindow(w.pop.Window()) / 96.f;
        Expect(rows.size() == 4 && rows[0]->entry.host == L"lemonde.fr" && rows[3]->entry.host == L"meteofrance.com" && w.Has(UI::PieceKind::ViewAll) && !w.Has(UI::PieceKind::Empty), "four rows and « Voir tout »");
        Expect(r.right - r.left == std::lround(268 * k) && r.bottom - r.top == std::lround(240 * k), "268 x 240, the Downloads window's size");
        Expect(rows[0]->detail == L"lemonde.fr \u00b7 11:59" && rows[3]->detail == L"meteofrance.com \u00b7 11:56", "« site · heure »");
        bool places = true; for (size_t i = 0; i < 4; ++i) places = places && rows[i]->top.Target() == Panel::RowTop(static_cast<int>(i));
        Expect(places, "the rows at the Downloads rows' places");
    }
    {   // The pointer. With motion, whatever Windows asks for (the release machine has its animations off); without, just below.
        Window w(root, 6); w.pop.ShowForTest(); w.pop.SetReducedMotion(false); const float top = w.RowTop(1);
        w.Click(w.At({Panel::textLeft, top, Panel::textLeft + 40, top + Panel::tile})); Expect(w.opened.size() == 1 && w.opened[0].first == L"https://github.com/" && !w.opened[0].second, "a click on a row reopens its page, in this tab");
        w.Click(w.At({Panel::textLeft, top, Panel::textLeft + 40, top + Panel::tile}), MK_CONTROL); Expect(w.opened.size() == 2 && w.opened[1].second, "Ctrl+click: in a new tab");
        SendMessageW(w.pop.Window(), WM_MBUTTONUP, 0, w.At({Panel::textLeft, top, Panel::textLeft + 40, top + Panel::tile})); Expect(w.opened.size() == 3 && w.opened[2].second, "middle click: in a new tab");
        w.Click(w.At(Panel::ActionBox(top, 0))); Expect(w.opened.size() == 4 && w.opened[3].first == L"https://github.com/" && w.opened[3].second && w.removed.empty(), "« + »: a new tab");
        Expect(w.RowTop(1) == top, "the row did not move under its buttons");
        w.Click(w.At(Panel::ActionBox(top, 1)));
        Expect(w.removed.size() == 1 && w.removed[0] == L"https://github.com/" && w.opened.size() == 4, "« x »: removed from the history, nothing opened");
        Expect(w.said.empty(), "« x » clicked: nothing said here, the host's message with « Annuler » is the only one");
        auto rows = w.Rows(); Expect(rows.size() == 4 && rows[1]->entry.host == L"paper.design" && rows[3]->entry.host == L"five.example", "the next page takes the last place");
        int leaving = 0; for (const auto& p : w.pop.PiecesForTest()) leaving += p.leaving; Expect(leaving == 1 && rows[1]->top.Moving(Motion::Now()), "the removed row folds away, the others glide");
        w.Settle(900); leaving = 0; for (const auto& p : w.pop.PiecesForTest()) leaving += p.leaving; rows = w.Rows();
        Expect(leaving == 0 && rows[1]->Top(Motion::Now()) == Panel::RowTop(1) && !w.pop.NextWake(Motion::Now()).delay, "settled: nothing left behind, nothing drawn any more");
        const float view = Panel::ViewAllTop(4); w.Click(w.At(Panel::ViewAll(view, 40))); Expect(w.viewAll == 1, "« Voir tout »: the full history");
        const float t0 = w.RowTop(0); w.pop.Hide(false); w.pop.ShowForTest();
        SendMessageW(w.pop.Window(), WM_LBUTTONDOWN, MK_LBUTTON, w.At(Panel::ActionBox(t0, 1))); SendMessageW(w.pop.Window(), WM_LBUTTONUP, 0, w.At(Panel::ActionBox(t0, 1)));
        Expect(w.removed.size() == 1, "a press where « x » was not seen yet removes nothing");
    }
    {   // Without motion, whatever Windows asks for
        Window w(root, 6); w.pop.ShowForTest(); w.pop.SetReducedMotion(true); w.Click(w.At(Panel::ActionBox(w.RowTop(1), 1))); const auto now = Motion::Now(); const auto rows = w.Rows(); int leaving = 0; for (const auto& p : w.pop.PiecesForTest()) leaving += p.leaving;
        bool placed = rows.size() == 4 && rows[1]->entry.host == L"paper.design" && rows[3]->entry.host == L"five.example"; for (size_t i = 0; i < rows.size(); ++i) placed = placed && !rows[i]->Moving(now) && rows[i]->Open(now) == 1 && rows[i]->Top(now) == Panel::RowTop(static_cast<int>(i));
        Expect(w.removed.size() == 1 && w.removed[0] == L"https://github.com/" && !leaving && placed, "without motion: the removed row goes at once, the others are at their place");
    }
    {   // Fewer pages, down to none
        Window w(root, 2); w.pop.ShowForTest(); w.pop.SetReducedMotion(true); const float k = GetDpiForWindow(w.pop.Window()) / 96.f; auto height = [&] { RECT r{}; GetWindowRect(w.pop.Window(), &r); return r.bottom - r.top; };
        Expect(w.Rows().size() == 2 && height() == std::lround(Panel::Height(2, true) * k), "two pages: two rows, the window as high as they need");
        w.history.Remove(L"https://www.lemonde.fr/planete/"); w.pop.Changed(); w.history.Remove(L"https://github.com/"); w.pop.Changed();
        Expect(w.Rows().empty() && w.Has(UI::PieceKind::Empty) && !w.Has(UI::PieceKind::ViewAll) && height() == std::lround(64 * k), "the last page gone: « Aucun historique pour l'instant », 268 x 64, at once with reduced motion");
        Expect(w.pop.FocusOrderForTest().empty() && !w.said.empty() && w.said.back() == TR(history_announce_empty), "empty: nothing to reach with the keyboard, said to a screen reader");
        bool text = false; for (const auto& n : w.pop.AccessibleNodes()) text = text || (n.automationId == L"HistoryEmpty" && n.name == L"Aucun historique pour l'instant" && !n.focusable); Expect(text, "empty: its text is read");
        w.history.Record(L"https://new.example/", L"Nouvelle", w.now); w.pop.Changed(); Expect(w.Rows().size() == 1 && w.Has(UI::PieceKind::ViewAll) && !w.Has(UI::PieceKind::Empty), "a page comes while it is open: shown");
    }
    {   // The keyboard
        Window w(root, 6); w.pop.ShowForTest(); auto key = [&](WPARAM k) { SendMessageW(w.pop.Window(), WM_KEYDOWN, k, 0); }; const auto order = w.pop.FocusOrderForTest(); const auto rows = w.Rows();
        Expect(order.size() == 13 && order[0] == UI::RowHit(rows[0]->id) && order[1] == UI::ActionHit(rows[0]->id, 0) && order[2] == UI::ActionHit(rows[0]->id, 1) && order.back() == UI::LatestViewAllHit, "Tab: each row, its « + », its « x », then « Voir tout »");
        key(VK_TAB); Expect(w.pop.FocusForTest() == order[0], "Tab: the first row"); key(VK_RETURN); Expect(w.opened.size() == 1 && !w.opened[0].second, "Entrée on a row: its page, in this tab");
        key(VK_RIGHT); Expect(w.pop.FocusForTest() == order[1], "Right: « + »"); key(VK_RETURN); Expect(w.opened.size() == 2 && w.opened[1].second, "Entrée on « + »: a new tab");
        key(VK_RIGHT); key(VK_RIGHT); Expect(w.pop.FocusForTest() == order[2], "Right: « x », and no further"); key(VK_SPACE);
        Expect(w.removed.size() == 1 && w.removed[0] == L"https://www.lemonde.fr/planete/" && w.pop.FocusForTest() == UI::RowHit(w.Rows()[0]->id) && w.Rows()[0]->entry.host == L"github.com", "Espace on « x »: removed, the keyboard on the row that took its place");
        Expect(w.said.empty(), "« x » from the keyboard: nothing said here either");
        key(VK_DELETE); Expect(w.removed.size() == 2 && w.removed[1] == L"https://github.com/", "Suppr on a row: removed");
        key(VK_UP); Expect(w.pop.FocusForTest() == UI::LatestViewAllHit, "Up from the first: « Voir tout »"); key(VK_RETURN); Expect(w.viewAll == 1, "Entrée on « Voir tout »: the full history");
        key(VK_ESCAPE); Expect(!w.pop.Visible() && w.closed == 1 && w.closedByKey == 1, "Échap closes, from the keyboard");
    }
    {   // The last page removed: « Historique vide » is said too, open at hover as well
        for (const bool hover : {false, true}) { Window w(root, 1); w.pop.ShowForTest(hover); w.Click(w.At(Panel::ActionBox(w.RowTop(0), 1))); Expect(w.removed.size() == 1 && w.said == std::vector<std::wstring>({TR(history_announce_empty)}), hover ? "the last page removed, open at hover: « Historique vide » said once" : "the last page removed: « Historique vide » said once"); }
    }
    {   // The full history: the same single message, by a click and from the keyboard
        AddressBar::History history = Pages(4, DownloadsUI::UnixNowMs()); std::vector<std::wstring> said; int removed = 0; UI::Drawer drawer; WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"HistoryDrawerOwner"; RegisterClassW(&wc);
        HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"", WS_POPUP, 0, 0, 1180, 740, nullptr, nullptr, wc.hInstance, nullptr); UI::Drawer::Hooks hooks;
        hooks.remove = [&](const std::wstring& url) { ++removed; history.Remove(url); drawer.Changed(); }; hooks.announce = [&](const std::wstring& t) { said.push_back(t); };
        Expect(drawer.Create(wc.hInstance, owner, root, &history, hooks), "full history created"); drawer.Show(); drawer.SetReducedMotion(true); for (int i = 0; i < 100; ++i) { drawer.Frame(Motion::Now()); Sleep(8); }
        const float k = GetDpiForWindow(drawer.Window()) / 96.f, top = Layout::firstSection + Downloads::DrawerLayout::sectionHeight + Downloads::DrawerLayout::toRows; const auto box = Panel::ActionBox(top, 1); said.clear();
        for (const float lead : {0.f, Downloads::DrawerLayout::margin}) {   // the strip beside the page, when it has one
            if (removed) break;
            const LPARAM at = MAKELPARAM(static_cast<int>(((box.left + box.right) / 2 + lead) * k), static_cast<int>((box.top + box.bottom) / 2 * k)); SendMessageW(drawer.Window(), WM_MOUSEMOVE, 0, at); SendMessageW(drawer.Window(), WM_LBUTTONDOWN, MK_LBUTTON, at); SendMessageW(drawer.Window(), WM_LBUTTONUP, 0, at); }
        Expect(removed == 1 && said.empty(), "full history, « x » clicked: nothing said here, the host's message is the only one");
        for (int i = 0; i < 5 && removed == 1; ++i) { drawer.KeyForTest(VK_DOWN); said.clear(); drawer.KeyForTest(VK_DELETE); }
        Expect(removed == 2 && said.empty(), "full history, from the keyboard: the same"); const HWND h = drawer.Window(); drawer.Dispose(); DestroyWindow(h); DestroyWindow(owner);
    }
    {   // UI Automation
        Window w(root, 6); w.pop.ShowForTest(); const auto nodes = w.pop.AccessibleNodes(); int items = 0, plus = 0, cross = 0, all = 0; bool list = false, first = false;
        for (const auto& n : nodes) {
            list = list || (n.role == Accessibility::Role::List && n.name == L"Historique");
            if (n.role == Accessibility::Role::ListItem) { ++items; if (n.position == 1) first = n.name == L"Plan\u00e8te \u2014 Le Monde" && n.status == L"lemonde.fr \u00b7 11:59" && n.count == 4; }
            plus += n.automationId == L"HistoryOpenNewTab" && n.name == L"Ouvrir dans un nouvel onglet" && !n.help.empty(); cross += n.automationId == L"HistoryRemove" && n.name == UI::ActionTip(1) && !n.help.empty();
            all += n.automationId == L"HistoryViewAll" && n.name == L"Voir tout";
        }
        Expect(list && items == 4 && first && plus == 4 && cross == 4 && all == 1, "a list of four items « title, site · heure », each with its two named buttons, then « Voir tout »");
        const int target = UI::ActionHit(w.Rows()[2]->id, 0); SendMessageW(w.pop.Window(), UI::Popover::InvokeMessageForTest(), static_cast<WPARAM>(target), 0);
        Expect(w.opened.size() == 1 && w.opened[0].first == L"https://paper.design/" && w.opened[0].second && w.pop.FocusForTest() == target, "« + » pressed by a screen reader");
        const auto* tip = w.pop.TipsForTest().ToolForTest(static_cast<UINT_PTR>(target)); Expect(tip && tip->text == L"Ouvrir dans un nouvel onglet", "« + » has its tooltip");
    }
    {   // Long texts, and midnight under the open window
        Window w(root, 0); w.history.Record(L"https://a-really-long-subdomain-name.of-a-long-site.example/", L"Un titre bien trop long pour tenir dans la petite fen\u00eatre de l'historique", w.now); w.pop.ShowForTest(); const auto rows = w.Rows();
        const std::wstring d = rows.empty() ? L"" : rows[0]->detail; const std::wstring tail = L"\u2026 \u00b7 12:00";
        Expect(d.size() > tail.size() && d.compare(d.size() - tail.size(), tail.size(), tail) == 0, "a long site is cut with « … », the time whole");
        const auto* tip = rows.empty() ? nullptr : w.pop.TipsForTest().ToolForTest(static_cast<UINT_PTR>(UI::RowHit(rows[0]->id))); Expect(tip && tip->text == rows[0]->entry.title, "a title that is cut: whole in its tooltip");
        bool whole = false; for (const auto& n : w.pop.AccessibleNodes()) whole = whole || n.status == L"a-really-long-subdomain-name.of-a-long-site.example \u00b7 12:00"; Expect(whole, "the whole site for a screen reader");
        w.pop.ClockForTest(w.now + 12 * hour); SendMessageW(w.pop.Window(), WM_TIMER, 2, 0); Expect(!w.Rows().empty() && w.Rows()[0]->when == L"hier", "midnight passes while it is open: « 12:00 » becomes « hier »");
    }
    {   // Open at hover
        Window w(root, 6); const HWND focus = GetFocus(); w.pop.ShowForTest(true); Expect(w.pop.AtHover() && GetFocus() == focus && SendMessageW(w.pop.Window(), WM_MOUSEACTIVATE, 0, 0) == MA_NOACTIVATE, "at hover: the keyboard stays where it was");
        w.pop.Hide(false); Expect(w.pop.hiddenAt == 0 && w.closed == 1 && w.closedByKey == 0, "closed by the hover: the next click opens");
    }
}

// ---- Off-screen pictures ----
struct Shot { const wchar_t* name; int pages; int hovered = -1, focus = 0; double removing = -1; I18n::Locale locale = I18n::Locale::Fr; int revealMs = -1; float entrance = 1; bool longTexts = false; };
static bool Render(const std::wstring& root, const std::wstring& out, const Shot& shot, UINT dpi) {
    I18n::SetForProcess(shot.locale);
    // The mockup's pages and times.
    std::vector<UI::Piece> pages; const wchar_t* rows[][3] = {{L"Plan\u00e8te \u2014 Le Monde", L"lemonde.fr", L"14:32"}, {L"VALXXII/browser \u00b7 GitHub", L"github.com", L"14:05"}, {L"Browser Design \u2014 Paper", L"paper.design", L"11:48"}, {L"M\u00e9t\u00e9o Paris \u2014 12\u00b0, nuageux", L"meteofrance.com", L"10:21"}};
    for (int i = 0; i < shot.pages; ++i) { UI::Piece p; p.id = i; p.entry.title = rows[i][0]; p.entry.host = rows[i][1]; p.when = rows[i][2]; p.detail = p.entry.host + L" \u00b7 " + p.when; p.entry.site = p.entry.host; pages.push_back(p); }
    if (shot.longTexts) { pages[0].entry.title = L"Un titre bien trop long pour tenir dans la petite fen\u00eatre";
        Chrome measure; if (FAILED(measure.InitOffscreen(root, dpi, Panel::width, 64))) return false;   // cut by the window's own rule, never by the painting
        const auto room = Panel::Detail(0); pages[0].detail = FitDetail(L"a-really-long-subdomain-name.of-a-long-site.example", L"14:32", room.right - room.left - .5f, [&](const std::wstring& s) { return measure.TextWidth(s, Panel::detailText, false, true, -.14f); });
        pages[1].detail = L"github.com \u00b7 " + std::wstring(TR(ago_yesterday)); }
    float height = 0; const auto now = Motion::Time{} + std::chrono::seconds(100);
    auto pieces = UI::LatestPieces(std::move(pages), &height);
    if (shot.removing >= 0) {   // the second row leaving, `removing` ms after the click
        const auto from = now - std::chrono::duration_cast<Motion::Milliseconds>(std::chrono::duration<double, std::milli>(shot.removing)); const auto still = Motion::Milliseconds(0);
        for (size_t i = 0; i < pieces.size(); ++i) { auto& p = pieces[i]; if (i == 1) { p.leaving = true; p.open.Set(0, from, still, DrawerMotion::fold, DrawerMotion::foldSpring); } else if (i > 1 && p.kind == UI::PieceKind::Page) p.top.Set(p.top.Target() - Panel::pitch, from, still, DrawerMotion::fold, DrawerMotion::foldSpring); }
        UI::Piece next; next.id = 9; next.entry.title = L"Cinqui\u00e8me page"; next.entry.host = L"five.example"; next.detail = L"five.example \u00b7 09:12"; next.top.Snap(Panel::RowTop(3)); next.open.Snap(0); next.open.Set(1, from, still, DrawerMotion::fold, DrawerMotion::foldSpring); pieces.push_back(next);
    }
    Chrome chrome; if (FAILED(chrome.InitOffscreen(root, dpi, Panel::width, height))) return false;
    UI::LatestView view(chrome); std::map<int, Downloads::RowReveal> reveals;
    if (shot.hovered >= 0) { auto& r = reveals[shot.hovered]; if (shot.revealMs < 0) r.Snap(true); else r.Set(true, now - Motion::Milliseconds(shot.revealMs), false); }
    UI::LatestScene s; s.rows.reveals = &reveals; s.rows.focus = shot.focus; s.rows.keyboard = shot.focus != 0; s.rows.now = now; s.pieces = &pieces; s.height = height; s.entrance = shot.entrance;
    auto* target = chrome.RenderTarget(); target->BeginDraw(); view.Paint(s); const HRESULT hr = target->EndDraw(); view.Release();
    const std::wstring file = out + L"\\latest-" + shot.name + L"-" + std::to_wstring(dpi) + L".png"; I18n::SetForProcess(I18n::Locale::Fr);
    return SUCCEEDED(hr) && SUCCEEDED(chrome.SavePng(file.c_str()));
}

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 3) { std::fputs("usage: history_popover_test <repo root> <output folder>\n", stderr); return 2; }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    // A desktop of its own, never displayed: nothing reaches the screen or the foreground.
    HDESK desk = CreateDesktopW((L"HistoryPopover" + std::to_wstring(GetCurrentProcessId())).c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk || !SetThreadDesktop(desk)) { std::fprintf(stderr, "FAIL: own desktop (%lu)\n", GetLastError()); return 1; }
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 2;
    const std::wstring root = argv[1], out = argv[2];
    I18n::SetForProcess(I18n::Locale::Fr);
    ModelChecks(); LargeChecks(); WindowChecks(root);
    const Shot shots[] = {
        {L"rest", 4}, {L"hover", 4, 1}, {L"focus-row", 4, 1, UI::RowHit(1)}, {L"focus-remove", 4, 1, UI::ActionHit(1, 1)}, {L"focus-view-all", 4, -1, UI::LatestViewAllHit},
        {L"two", 2}, {L"empty", 0}, {L"english", 4, -1, 0, -1, I18n::Locale::En}, {L"empty-english", 0, -1, 0, -1, I18n::Locale::En}, {L"long", 4, -1, 0, -1, I18n::Locale::Fr, -1, 1, true},
        {L"reveal-060", 4, 1, 0, -1, I18n::Locale::Fr, 60}, {L"reveal-120", 4, 1, 0, -1, I18n::Locale::Fr, 120}, {L"opening", 4, -1, 0, -1, I18n::Locale::Fr, -1, .5f},
        {L"remove-040", 4, -1, 0, 40}, {L"remove-120", 4, -1, 0, 120}, {L"remove-400", 4, -1, 0, 400}};
    for (const auto& shot : shots) for (UINT dpi : {96u, 120u, 144u, 192u}) if (!Render(root, out, shot, dpi)) { std::printf("%ls %u\n", shot.name, dpi); Expect(false, "rendered"); }
    CoUninitialize();
    std::printf("%s: %d checks, %d failures\n", failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
