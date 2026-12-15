// « Dupliquer l'onglet » (Paper « 27 · Dupliquer l'onglet » A; src/main.cpp PlanDuplicate / SettleDuplicate /
// DuplicateTab) through the host's own state, on a never-shown window. Tabs carry no WebView2 controller (no runtime, no
// network): CreateTab is stood in for by what it does with a plan (insert at the planned index, then Select), and
// DuplicateTab itself is checked where no engine is needed (the 128-tab limit, no engine: nothing opened).
#ifndef BROWSER_MAIN_HOST_TESTS   // tests/main-host/main_host_tests.cpp includes src/main.cpp once for several tests
#include "../../src/main.cpp"
#endif
#include <cstdio>
#include <cstdlib>

static void DupCheckAt(bool ok, int line) { if (!ok) { std::fprintf(stderr, "Duplicate tab assertion failed (line %d)\n", line); std::exit(1); } }
#define DupCheck(x) DupCheckAt((x), __LINE__)

static std::shared_ptr<Tab> DupTab(const wchar_t* name) { auto t = std::make_shared<Tab>(); t->title = name; t->home = false; t->uri = std::wstring(L"https://") + name + L".test/"; t->revealed = true; return t; }
// What CreateTab does with the plan (its index, then Select inside the tab-opening transition), then the settle step.
static std::shared_ptr<Tab> Duplicate(const std::shared_ptr<Tab>& original) {
    const auto p = PlanDuplicate(original); DupCheck(p.index >= 0 && p.index <= (int)pages.size());
    auto copy = std::make_shared<Tab>(); copy->uri = p.uri; copy->home = p.uri.empty(); copy->title = p.title; copy->revealed = true;   // as once its page has loaded
    pages.insert(pages.begin() + p.index, copy); { KeepContentTransition keep; Select(p.index); }
    SettleDuplicate(original, copy, p); return copy;
}
static int Shown() { int n = 0; for (auto& t : pages) n += t->shown; return n; }

int main() {
    window = CreateWindowExW(0, L"STATIC", L"duplicate tab test", WS_POPUP, 0, 0, 1180, 815, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    DupCheck(window != nullptr); chrome.width = 1180; chrome.height = 815;

    // 1. Right of the original, active; the original does not move; same address and title at once; again: right of the copy.
    auto a = DupTab(L"Alpha"), b = DupTab(L"Beta"), c = DupTab(L"Gamma");
    pages = {a, b, c}; current = 0; a->usedAt = ++useClock; ApplyPages();
    auto a2 = Duplicate(a);
    DupCheck(pages.size() == 4 && pages[0] == a && pages[1] == a2 && pages[2] == b && Active() == a2 && current == 1);
    DupCheck(a2->uri == a->uri && a2->title == L"Alpha" && !a2->home && !a2->group);
    auto a3 = Duplicate(Active());
    DupCheck(pages[1] == a2 && pages[2] == a3 && Active() == a3 && a3->uri == a->uri);
    // A background tab (its tab menu): its copy goes right of it, and is the one shown.
    auto c2 = Duplicate(c);
    DupCheck(pages.back() == c2 && pages[pages.size() - 2] == c && Active() == c2);
    std::printf("placement: right of the original, active\n");

    // 2. Edge cases of the plan: home tab -> a new home tab; the QA sandbox never copied; an error / HTTPS-only page and a
    // sleeping tab give their real address (tab->uri); the title is the original's.
    {   auto home = std::make_shared<Tab>(); home->home = true; home->uri.clear(); pages.push_back(home);
        auto p = PlanDuplicate(home); DupCheck(p.uri.empty() && p.title == TR(tab_new));
        auto sb = DupTab(L"Sandbox"); sb->uri = NativeChrome::DebugSandbox::Url; sb->sandbox = true; pages.push_back(sb);
        p = PlanDuplicate(sb); DupCheck(p.uri.empty() && p.title == TR(tab_new));
        auto err = DupTab(L"Offline"); err->errorPage.shown = err->uri; pages.push_back(err);
        p = PlanDuplicate(err); DupCheck(p.uri == L"https://Offline.test/");
        auto https = DupTab(L"Plain"); https->uri = L"http://plain.test/"; https->https.shown = https->uri; pages.push_back(https);
        p = PlanDuplicate(https); DupCheck(p.uri == L"http://plain.test/");
        auto asleep = DupTab(L"Sleepy"); asleep->sleeping = true; pages.push_back(asleep);
        p = PlanDuplicate(asleep); DupCheck(p.uri == L"https://Sleepy.test/" && p.title == L"Sleepy");
        auto gone = DupTab(L"Gone"); gone->closed = true; DupCheck(PlanDuplicate(gone).index < 0 && PlanDuplicate(nullptr).index < 0);
        std::printf("plan: home, sandbox, error, https-only, sleeping\n"); }

    // 3. Scroll (best effort): carried from the original's reported root position, never from an error page; restored once,
    // only when the copy's first navigation completes on the same address (no engine here: the pending state is checked).
    {   pages = {a, b}; current = 0; ApplyPages();
        a->scroll.valid = true; a->scroll.x = 0; a->scroll.y = 640;
        auto s = Duplicate(a); DupCheck(s->duplicateScroll.pending && s->duplicateScroll.y == 640 && s->duplicateScroll.uri == a->uri);
        DuplicateNavigationCompleted(s, true); DupCheck(!s->duplicateScroll.pending);   // once (no view: nothing run)
        auto s2 = Duplicate(a); s2->uri = L"https://elsewhere.test/"; DuplicateNavigationCompleted(s2, true); DupCheck(!s2->duplicateScroll.pending);
        a->errorPage.shown = a->uri; auto s3 = Duplicate(a); DupCheck(!s3->duplicateScroll.pending); a->errorPage.shown.clear();
        a->scroll.y = 0; auto s4 = Duplicate(a); DupCheck(!s4->duplicateScroll.pending);   // at the top: nothing to restore
        auto home = std::make_shared<Tab>(); home->home = true; home->uri.clear(); home->scroll = a->scroll; home->scroll.y = 300; pages.push_back(home);
        auto s5 = Duplicate(home); DupCheck(!s5->duplicateScroll.pending && s5->home);
        std::printf("scroll: carried once, guarded\n"); }

    // 4. Split view on screen with room: the copy joins it right after the original, active.
    {   auto yt = DupTab(L"Youtube"), paper = DupTab(L"Paper"), luma = DupTab(L"Luma");
        pages = {yt, paper, luma}; current = 0; yt->usedAt = ++useClock; ApplyPages();
        { SV::Target t; t.kind = SV::Kind::Split; t.side = SV::Side::Right; t.orientation = SV::Orientation::Row; ApplySplitTarget(paper, t, yt, CurrentSplit()); }
        DupCheck(splitGroups.size() == 1 && yt->group && yt->group == paper->group && pages[0] == yt && pages[1] == paper);
        Select(0); const int g = yt->group; DupCheck(VisibleGroup() == g && Shown() == 2);
        auto p = PlanDuplicate(yt); DupCheck(p.group == g && p.insert == 1 && p.index == 1);
        auto ytc = Duplicate(yt);
        DupCheck(ytc->group == g && Members(g).size() == 3 && pages[0] == yt && pages[1] == ytc && pages[2] == paper && pages[3] == luma);
        DupCheck(Active() == ytc && VisibleGroup() == g && Shown() == 3);
        std::printf("split: joined right after the original (%d panes)\n", Shown());

        // 5. No room for one more pane (4 x 360 CSS px > 1172 DIP): a tab right of the group, active, the group kept.
        DupCheck(!SV::Fits(SV::Extent(ContentBox(), CurrentSplit().a.orientation), CurrentSplit().min, 4));
        p = PlanDuplicate(paper); DupCheck(p.insert < 0 && p.index == 3);
        auto pc = Duplicate(paper);
        DupCheck(!pc->group && pages[3] == pc && pages[4] == luma && Active() == pc && Members(g).size() == 3 && VisibleGroup() == 0);
        // 6. The original's group not on screen (its tab menu from another tab): a tab right of that group, not a member.
        Select(TabIndexOf(luma)); DupCheck(VisibleGroup() == 0);
        p = PlanDuplicate(yt); DupCheck(p.insert < 0 && p.index == 3);
        auto yc2 = Duplicate(yt); DupCheck(!yc2->group && pages[3] == yc2 && Members(g).size() == 3 && Active() == yc2);
        std::printf("split: no room / not on screen -> tab right of the group\n");
        for (auto& t : pages) LeaveGroup(t); DissolveSmallGroups(); }

    // 7. Annotation mode on the original: only in stamped builds (BROWSER_ANNOTATIONS); checked with its real banner in
    // tests/annotation-banner/banner_layout_host_test.cpp (« 6. Dupliquer l'onglet »).

    // 8. DuplicateTab itself: the 128-tab limit refuses (the usual message; no toast window here) and nothing is added;
    // without an engine nothing opens; the keyboard command reaches it without a crash.
    {   pages.clear(); for (int i = 0; i < 128; ++i) pages.push_back(DupTab(L"Full")); current = 0; ApplyPages();
        DuplicateTab(pages[0]); DupCheck(pages.size() == 128);
        pages.resize(3); current = 0; ApplyPages();
        DuplicateTab(pages[0]); DupCheck(pages.size() == 3);   // no environment: CreateTab opens nothing
        Command(DuplicateTabCommand); DupCheck(pages.size() == 3 && current == 0);
        std::printf("DuplicateTab: 128 refused, no engine -> nothing\n"); }

    // 9. The tab menu row: under « Actualiser », above « Copier le lien », same group, no icon, « Ctrl+Maj+K ».
    {   const std::wstring label = TR(cmd_duplicate_tab), keys = TR(key_ctrl_shift_k);
        DupCheck(label.find(L'’') != std::wstring::npos || I18n::Current() == I18n::Locale::En);
        DupCheck(keys == L"Ctrl+Maj+K" || keys == L"Ctrl+Shift+K");
        for (bool home : {false, true}) {
            auto t = DupTab(L"Menu"); t->home = home; if (home) t->uri.clear();
            const auto top = TabMenuTop(t);
            DupCheck(top.size() == 5 && top[0].id == NewTabItem && top[1].id == ReloadItem && top[2].id == DuplicateItem && top[3].id == CopyItem && top[4].separator);
            DupCheck(top[2].label == label && top[2].shortcut == keys && top[2].enabled && top[2].icon.empty() && top[2].glyph == NativeChrome::ContextMenu::Glyph::None && top[2].icons.empty());
        }
        // Paper « 27 · Dupliquer l’onglet »: the tab menu's French labels use the typographic apostrophe (U+2019) only.
        if (I18n::Current() == I18n::Locale::Fr) for (const wchar_t* l : {TR(cmd_duplicate_tab), TR(cmd_reopen_tab), TR(cmd_close_tab), TR(cmd_close_other_tabs), TR(chrome_tip_copy_link), TR(cmd_print), TR(cmd_save_pdf), TR(split_menu_other_site), TR(split_cmd_quit)})
            DupCheck(std::wstring(l).find(L'\x27') == std::wstring::npos);
        std::printf("menu: the duplicate row under reload, above copy link, its keys, no icon\n"); }

    pages.clear(); current = -1; DestroyWindow(window); window = nullptr;
    std::puts("Duplicate tab checks passed");
    return 0;
}
