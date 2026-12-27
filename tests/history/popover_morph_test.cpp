// From one toolbar icon's small window to the next one's (src/popover-morph.h, ticket 252): where the frame is at each
// instant, its pictures drawn off screen in the three layouts at 100 and 150 %, then the two real windows on a desktop that
// is never displayed: a change, a change of mind on the way, a row that arrives meanwhile, reduced motion; and what is let go
// on them, a file, a link or text, before, during and after a change.
// Usage: popover_morph_test.exe <repo root> <output folder>
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
// The real windows at 125 and 150 % too, whatever the screen: every window here is told this scale.
static UINT testDpi = 96;
static UINT DpiForTest(HWND) { return testDpi; }
#define GetDpiForWindow(window) DpiForTest(window)
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <thread>
#include <type_traits>
#include "../../src/download-panel.h"
#include "../../src/history-popover.h"

using namespace NativeChrome;
namespace Panel = NativeChrome::Downloads::Panel;
namespace PM = NativeChrome::PopoverMorph;
static int failures = 0, checks = 0;
static void Expect(bool ok, const std::string& what) { ++checks; std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str()); if (!ok) ++failures; }
static const auto fold = Downloads::DrawerMotion::fold;
static int H(const RECT& r) { return r.bottom - r.top; }
static bool Same(const RECT& a, const RECT& b) { return EqualRect(&a, &b) != FALSE; }

// The two windows' own places, in pixels: Downloads (one file less than History has pages) and History.
struct Layout { const char* name; bool bottom; float dBottom, hBottom, left = 300; };   // bottoms when the bottom is fixed; tops otherwise
static const Layout layouts[] = {{"top", false, 94, 94}, {"side", true, 662, 662}, {"compact", true, 670, 634}};
// Where src/main.cpp opens them in a browser window of 1044 x 788, all that the release runner's screen (1024 x 768) allows.
static const Layout narrow[] = {{"top, window of 1044", false, 84, 84, 770}, {"side, window of 1044", true, 740, 740, 8}, {"compact, window of 1044", true, 748, 712, 48}};
static const RECT narrowWindow{0, 0, 1044, 788};
static RECT Place(const Layout& l, bool history, float height, float k) {
    const LONG x = std::lround(l.left * k), w = std::lround(Panel::width * k), h = std::lround(height * k), y = std::lround((history ? l.hBottom : l.dBottom) * k);
    return l.bottom ? RECT{x, y - h, x + w, y} : RECT{x, y, x + w, y + h};
}

static void TrackChecks() {
    const auto t0 = Motion::Time{} + std::chrono::seconds(50); const auto ms = [&](int n) { return t0 + Motion::Milliseconds(n); };
    for (const auto& l : layouts) for (const float k : {1.f, 1.5f}) for (const bool toHistory : {true, false}) {
        const std::string name = std::string(l.name) + (k > 1 ? " 150 %" : " 100 %") + (toHistory ? ", to History: " : ", to Downloads: ");
        const RECT from = Place(l, !toHistory, toHistory ? 96.f : 240.f, k), to = Place(l, toHistory, toHistory ? 240.f : 96.f, k);
        PM::Track track; track.Hold(from, false); Expect(Same(track.Frame(to, ms(0)), from) && track.At(ms(500)) == 0, name + "held on the leaving frame until the start");
        track.Go(t0); RECT last = track.Frame(to, t0); bool smooth = Same(last, from), oneWay = true, fixed = true; int largest = 0;
        for (int i = 1; i <= static_cast<int>(fold.count()) + 20; ++i) {
            const RECT f = track.Frame(to, ms(i)); const int step = std::max(std::abs(static_cast<int>(f.top - last.top)), std::abs(static_cast<int>(f.bottom - last.bottom))); largest = std::max(largest, step);
            oneWay = oneWay && (H(to) > H(from) ? H(f) >= H(last) - 1 : H(f) <= H(last) + 1) && f.right - f.left == from.right - from.left;
            fixed = fixed && (from.bottom != to.bottom || f.bottom == to.bottom) && (from.top != to.top || f.top == to.top); last = f;
        }
        Expect(smooth && oneWay && fixed && largest <= std::lround(3 * k), name + "no jump, one way, the common edge never moves (largest step in 1 ms: " + std::to_string(largest) + " px)");
        Expect(Same(last, to) && track.At(ms(static_cast<int>(fold.count()))) == 1, name + "it ends exactly at the other window's place");
        const RECT half = track.Frame(to, ms(90)); const float t = track.At(ms(90)); auto part = [&](LONG a, LONG b, LONG v) { return std::abs(a + (b - a) * t - v) <= .51f; };
        Expect(t > .2f && t < .9f && part(from.top, to.top, half.top) && part(from.bottom, to.bottom, half.bottom), name + "on the way, place and height advance together");
        // A change of mind, again and again: each new way starts where the frame is.
        RECT at = from; bool back = false, joined = true; auto now = t0;
        for (int i = 0; i < 12; ++i) { PM::Track turn; turn.Hold(at, false); const RECT& goal = back ? from : to; joined = joined && Same(turn.Frame(goal, now), at); turn.Go(now); joined = joined && Same(turn.Frame(goal, now), at); now += Motion::Milliseconds(20 + 13 * i); at = turn.Frame(goal, now); back = !back; }
        Expect(joined, name + "twelve changes of mind: no jump at any of them");
        // The place it goes to grows on the way (a row arrives).
        PM::Track grow; grow.Hold(from, false); grow.Go(t0); RECT taller = to; if (l.bottom) taller.top -= 1; else taller.bottom += 1;
        Expect(std::abs(H(grow.Frame(taller, ms(90))) - H(grow.Frame(to, ms(90)))) <= 1, name + "its goal moving by a pixel never moves it by more");
        PM::Track reduced; reduced.Hold(from, true); Expect(Same(reduced.Frame(to, t0), to), name + "reduced motion: at its place at once");
        reduced.Go(t0); Expect(reduced.At(ms(50)) > 0 && reduced.At(ms(50)) < 1 && reduced.At(ms(100)) == 1 && Same(reduced.Frame(to, ms(50)), to), name + "reduced motion: only a 100 ms fade");
    }
    PM::Morph plain; const RECT rest{10, 20, 278, 116}; Expect(!plain.Staged() && !plain.Due() && plain.Seen() && plain.Takes(-5, 900, rest, t0, 96) && Same(plain.Bounds(rest, t0), rest), "a window opened as usual: nothing of this applies");
}

// ---- Drawn off screen ----
static AddressBar::History Pages(int count, std::int64_t now) {
    AddressBar::History h; const wchar_t* titles[] = {L"Plan\u00e8te \u2014 Le Monde", L"browser \u00b7 GitHub", L"Browser Design \u2014 Paper", L"M\u00e9t\u00e9o Paris \u2014 12\u00b0, nuageux", L"Cinqui\u00e8me"};
    const wchar_t* urls[] = {L"https://www.lemonde.fr/planete/", L"https://github.com/", L"https://paper.design/", L"https://meteofrance.com/", L"https://five.example/"};
    for (int i = count - 1; i >= 0; --i) h.Record(urls[i], titles[i], now - (i + 1) * 60000LL);
    return h;
}
static std::vector<Downloads::Item> Files(int count) {
    std::vector<Downloads::Item> out; const wchar_t* names[] = {L"C:\\Files\\rapport.pdf", L"C:\\Files\\archive.zip", L"C:\\Files\\notes.txt"};
    for (int i = 0; i < count; ++i) { Downloads::Item d; d.id = i + 1; d.path = names[i % 3]; d.uri = L"https://files.example/f"; d.state = Downloads::State::Completed; d.received = d.total = 1200000 + i; d.started = DownloadsUI::UnixNowMs() - 60000; out.push_back(d); }
    return out;
}
struct Pixels { int w = 0, h = 0; std::vector<UINT32> p; UINT32 At(int x, int y) const { return x < 0 || y < 0 || x >= w || y >= h ? 0xFF171717u : p[static_cast<size_t>(y) * w + x] | 0xFF000000u; } };
static Pixels Copy(Chrome& c) { Pixels out; const auto s = c.RenderTarget()->GetPixelSize(); out.w = static_cast<int>(s.width); out.h = static_cast<int>(s.height); out.p.resize(static_cast<size_t>(out.w) * out.h); if (!c.CopySurface(0, 0, s.width, s.height, out.p.data())) out.p.clear(); return out; }
static int Far(UINT32 a, UINT32 b) { int d = 0; for (int s = 0; s < 24; s += 8) d = std::max(d, std::abs(static_cast<int>(a >> s & 255) - static_cast<int>(b >> s & 255))); return d; }

// One of the two windows' content, painted as its window does.
struct Content {
    bool history; std::vector<Downloads::Item> files = Files(1); std::vector<HistoryUI::Piece> pieces; float height = 0; std::map<int, Downloads::RowReveal> reveals; Motion::State motion{true};
    explicit Content(bool h) : history(h) {
        if (!history) { height = DownloadsUI::PopoverHeight(DownloadsUI::PopoverSlots(files)); return; }
        std::vector<HistoryUI::Piece> pages; const auto four = HistoryView::Latest(Pages(4, 1700000000000LL), 4);
        for (size_t i = 0; i < four.size(); ++i) { HistoryUI::Piece p; p.id = static_cast<int>(i); p.entry = four[i]; p.when = L"14:0" + std::to_wstring(i); p.detail = p.entry.host + L" \u00b7 " + p.when; pages.push_back(p); }
        pieces = HistoryUI::LatestPieces(std::move(pages), &height);
    }
    template <class View> void Paint(View& view, Motion::Time now, D2D1_POINT_2F at, bool own) {
        if constexpr (std::is_same_v<View, HistoryUI::LatestView>) { HistoryUI::LatestScene s; s.rows.reveals = &reveals; s.rows.motion = &motion; s.rows.now = now; s.pieces = &pieces; s.height = height; s.originX = at.x; s.originY = at.y; s.own = own; view.Paint(s); }
        else { DownloadsUI::Scene s; s.items = &files; s.reveals = &reveals; s.motion = &motion; s.now = now; s.nowMs = DownloadsUI::UnixNowMs(); s.viewBottom = height - Panel::padding / 2; s.frame = {0, 0, Panel::width, height}; s.frameRadius = Panel::radius; s.frameOpacity = 1; s.originX = at.x; s.originY = at.y; s.own = own; view.Paint(s, DownloadsUI::PopoverSlots(files), height); }
    }
};
template <class View> static Pixels Alone(const std::wstring& root, Content& c, UINT dpi, bool own) {
    Chrome chrome; if (FAILED(chrome.InitOffscreen(root, dpi, Panel::width, c.height))) return {};
    View view(chrome); auto* t = chrome.RenderTarget(); t->BeginDraw(); if (!own) t->Clear(D2D1::ColorF(Design::Surface::canvas, Design::Surface::canvas, Design::Surface::canvas, 1)); c.Paint(view, Motion::Time{}, {0, 0}, own); t->EndDraw(); auto out = Copy(chrome); view.Release(); return out;
}
template <class To, class From> static void Drawn(const std::wstring& root, const std::wstring& out, const Layout& l, UINT dpi, bool refused = false) {
    const bool toHistory = std::is_same_v<To, HistoryUI::LatestView>; const float k = dpi / 96.f; const std::string name = std::string(l.name) + " " + std::to_string(dpi * 100 / 96) + " %" + (refused ? ", copy refused" : "") + (toHistory ? ", Downloads to History: " : ", History to Downloads: ");
    Content old(!toHistory), next(toHistory); const RECT from = Place(l, !toHistory, old.height, k), rest = Place(l, toHistory, next.height, k);
    const Pixels oldBare = Alone<From>(root, old, dpi, false), oldOwn = Alone<From>(root, old, dpi, true), newBare = Alone<To>(root, next, dpi, false), newOwn = Alone<To>(root, next, dpi, true);
    if (oldBare.p.empty() || oldOwn.p.empty() || newBare.p.empty() || newOwn.p.empty()) { Expect(false, name + "drawn"); return; }
    PM::Leaving leaving; leaving.frame = from; leaving.picture.width = oldBare.w; leaving.picture.height = oldBare.h; leaving.picture.pixels = oldBare.p;
    PM::Morph morph; if (refused) morph.RefuseCopyForTest();
    const RECT stage = morph.Hold(std::move(leaving), rest, l.bottom, false); PM::Track track; track.Hold(from, false);
    Chrome chrome; if (FAILED(chrome.InitOffscreen(root, dpi, (stage.right - stage.left) / k + .01f, (stage.bottom - stage.top) / k + .01f))) { Expect(false, name + "drawn"); return; }
    To view(chrome); const auto start = Motion::Time{} + std::chrono::seconds(100); bool frames = true, mixed = true, keyed = true, first = false, last = false, seen = true; int worst = 0;
    const int moments[] = {0, 40, 90, 160, static_cast<int>(fold.count())};
    for (int i = 0; i < 5; ++i) {
        const auto now = start + Motion::Milliseconds(moments[i]); if (i == 1) { morph.Go(start); track.Go(start); }
        auto* target = chrome.RenderTarget(); target->BeginDraw();
        morph.Compose(chrome, rest, now, DownloadsUI::Popup::border, [&](bool own, D2D1_POINT_2F at) { next.Paint(view, now, at, own); });
        if (FAILED(target->EndDraw())) { Expect(false, name + "drawn"); break; }
        morph.Painted(now); const float t = track.At(now); RECT f = track.Frame(rest, now); frames = frames && Same(f, morph.Frame(rest, now)); seen = seen && morph.Seen() == (t >= .5f) && morph.Due() == (i < 4);
        const float px = (rest.left + 60 * k - stage.left) / k, inside = ((l.bottom ? f.bottom - 20 * k : f.top + 20 * k) - stage.top) / k; seen = seen && morph.Takes(px, inside, rest, now, static_cast<float>(dpi)) == (t >= .5f);
        OffsetRect(&f, -stage.left, -stage.top); const Pixels shot = Copy(chrome); const int edge = static_cast<int>(std::ceil(Panel::radius * k)) + 1; first = i == 0 || first; last = i == 4 || last;
        for (int y = 0; y < shot.h; ++y) for (int x = 0; x < shot.w; ++x) {
            const bool in = x >= f.left && x < f.right && y >= f.top && y < f.bottom; const UINT32 p = shot.At(x, y);
            if (!in) { keyed = keyed && p == 0xFFFF00FFu; continue; }
            const int oy = l.bottom ? y - (f.bottom - oldBare.h) : y - f.top, ny = l.bottom ? y - (f.bottom - newBare.h) : y - f.top; const int cx = x - f.left;
            const bool corner = (cx < edge || cx >= newBare.w - edge) && (y < f.top + edge || y >= f.bottom - edge);
            if (i == 0) { if (!corner) first = first && Far(p, oldOwn.At(cx, oy)) <= 1; continue; }
            if (i == 4) { if (!corner) last = last && Far(p, newOwn.At(cx, ny)) <= 1; continue; }
            if (corner || cx < 2 || cx >= newBare.w - 2 || y < f.top + 2 || y >= f.bottom - 2) continue;   // the hairline
            const UINT32 o = oldBare.At(cx, oy), n = newBare.At(cx, ny); int d = 0;
            for (int s = 0; s < 24; s += 8) d = std::max(d, static_cast<int>(std::abs((o >> s & 255) * (1 - t) + (n >> s & 255) * t - (p >> s & 255))));
            worst = std::max(worst, d); mixed = mixed && d <= 3;
        }
        const std::wstring file = out + L"\\morph-" + std::wstring(l.name, l.name + std::strlen(l.name)) + (toHistory ? L"-history-" : L"-downloads-") + std::to_wstring(dpi) + L"-" + std::to_wstring(i + 1) + L".png"; frames = frames && SUCCEEDED(chrome.SavePng(file.c_str()));
    }
    view.Release(); morph.Drop();
    Expect(first, name + "the first picture is the window that leaves, to the pixel"); Expect(last, name + "the last one is the window that arrives, to the pixel");
    Expect(frames && keyed, name + "the frame where it should be, nothing outside it"); Expect(mixed, name + "each content at its size against the fixed edge, their sum always full (off by " + std::to_string(worst) + " of 255 at most)");
    Expect(seen, name + "a click counts once the new content is half there");
}

// ---- The two windows ----
struct Duo {
    HWND owner = nullptr; std::vector<Downloads::Item> files; AddressBar::History pages; DownloadsUI::Popover d; HistoryUI::Popover h; Layout l; int scheduled = 0; std::vector<double> ms;
    Duo(const std::wstring& root, const Layout& layout, int fileCount, int pageCount) : files(Files(fileCount)), pages(Pages(pageCount, DownloadsUI::UnixNowMs())), l(layout) {
        WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"PopoverMorphOwner"; RegisterClassW(&wc);
        owner = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, wc.hInstance, nullptr);
        DownloadsUI::Host::Hooks hooks; hooks.schedule = [this](Motion::Time) { ++scheduled; }; Expect(d.Create(wc.hInstance, owner, root, &files, hooks), "Downloads window created");
        HistoryUI::Popover::Hooks latest; latest.schedule = [this](Motion::Time) { ++scheduled; }; Expect(h.Create(wc.hInstance, owner, root, &pages, latest), "History window created");
    }
    ~Duo() { const HWND a = d.Window(), b = h.Window(); d.Dispose(); h.Dispose(); if (a) DestroyWindow(a); if (b) DestroyWindow(b); DestroyWindow(owner); }
    // As ShowDownloads / ShowLatestPages, opened at hover.
    void Show(bool history, PM::Leaving* from) {
        const float at = history ? l.hBottom : l.dBottom; const LONG x = static_cast<LONG>(l.left); const RECT anchor{x, 0, x + 268, static_cast<LONG>(at) - static_cast<LONG>(Panel::anchorGap)};
        if (history) { if (l.bottom) h.ShowFrom(l.left, at, true, from); else h.Show(anchor, true, from); } else { if (l.bottom) d.ShowFrom(l.left, at, true, from); else d.Show(anchor, true, from); }
    }
    void Close(bool history) { if (history) h.Hide(false); else d.Hide(false); }
    PM::Leaving Change(bool toHistory) { PM::Leaving from = toHistory ? d.Leave() : h.Leave(), kept = from; Show(toHistory, &from); Close(!toHistory); return kept; }
    HWND Of(bool history) const { return history ? h.Window() : d.Window(); }
    const PM::Morph& MorphOf(bool history) const { return history ? h.MorphForTest() : d.MorphForTest(); }
    RECT Frame(bool history, Motion::Time now) const { return history ? h.FrameForTest(now) : d.FrameForTest(now); }
    void Step(bool history) { const auto now = Motion::Now(); if (history) h.Frame(now); else d.Frame(now); ms.push_back(std::chrono::duration<double, std::milli>(Motion::Now() - now).count()); }
    void For(bool history, int ms_) { const auto until = Motion::Now() + Motion::Milliseconds(ms_); while (Motion::Now() < until) { Step(history); Sleep(4); } }
    void Run(bool history, int for_ = 2000) { const auto until = Motion::Now() + Motion::Milliseconds(for_); while (MorphOf(history).Due() && Motion::Now() < until) { Step(history); Sleep(4); } }
};
// Two pictures of the same window, one drawn inside a larger one at (x, y): the same pixels, the hairline included; where the
// window's region cuts the corners of the ordinary one, the larger one shows the transparent colour.
static bool Alike(const PM::Picture& drawn, int x, int y, const PM::Picture& plain, int& worst) {
    worst = 255; if (!drawn || !plain) return false;
    worst = 0; bool cut = true; HRGN shape = CreateRoundRectRgn(0, 0, plain.width + 1, plain.height + 1, MulDiv(16, testDpi, 96), MulDiv(16, testDpi, 96));   // 8 DIP
    for (int j = 0; j < drawn.height; ++j) for (int i = 0; i < drawn.width; ++i) {
        const UINT32 p = drawn.pixels[static_cast<size_t>(j) * drawn.width + i]; const int u = i - x, v = j - y;
        if (u < 0 || v < 0 || u >= plain.width || v >= plain.height || !PtInRegion(shape, u, v)) { cut = cut && p == 0xFFFF00FFu; continue; }
        worst = std::max(worst, Far(p, plain.pixels[static_cast<size_t>(v) * plain.width + u]));
    }
    DeleteObject(shape); return cut && worst <= 1;
}
static bool Shown(HWND h) { return IsWindowVisible(h) != FALSE; }
static bool Layered(HWND h) { return (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_LAYERED) != 0; }

template <size_t N> static void WindowChecks(const std::wstring& root, const Layout (&places)[N]) {
    const float k = testDpi / 96.f; const std::string scale = " " + std::to_string(testDpi * 100 / 96) + " %"; const bool still = Motion::PreferredReducedMotion(); if (still) std::printf("     Windows asks for less motion here: the moving frames are not seen by this run\n");
    for (const auto& l : places) {
        const std::string name = std::string(l.name) + scale + ": "; Duo w(root, l, 1, 4); RECT own[2]{};
        for (const bool history : {false, true}) { w.Show(history, nullptr); GetWindowRect(w.Of(history), &own[history]); Expect(!Layered(w.Of(history)) && !w.MorphOf(history).Staged(), name + "opened as usual: an ordinary window"); w.Close(history); }
        w.Show(false, nullptr); w.For(false, 500);
        for (const bool toHistory : {true, false, true}) {
            const std::string way = name + (toHistory ? "to History, " : "to Downloads, "); const auto left = w.Change(toHistory); const HWND hwnd = w.Of(toHistory); const auto& morph = w.MorphOf(toHistory); const RECT stage = morph.StageForTest();
            Expect(left.picture && left.picture.width == left.frame.right - left.frame.left && left.picture.height == H(left.frame), way + "the leaving window's picture read, at its size");
            Expect(Shown(hwnd) && !Shown(w.Of(!toHistory)) && Layered(hwnd) && morph.Staged(), way + "one window only");
            RECT window{}; GetWindowRect(hwnd, &window); Expect(Same(window, stage) && PM::Inside(stage, left.frame) && PM::Inside(stage, own[toHistory]), way + "it covers both places and does not move");
            const float x = (own[toHistory].left - stage.left) / k + 120, y = (own[toHistory].top - stage.top) / k + Panel::RowTop(0) + 10; auto hit = [&] { return toHistory ? w.h.HitForTest(x, y) : w.d.HitForTest(x, y); };
            if (!still) Expect(hit() == 0, way + "nothing to click in what fades away");
            RECT last = left.frame; int frames = 0, jump = 0; bool moved = false, oneWay = true, whole = true;
            while (morph.Due() && frames < 1000) { w.Step(toHistory); const RECT f = w.Frame(toHistory, Motion::Now()); jump = std::max({jump, std::abs(static_cast<int>(f.top - last.top)), std::abs(static_cast<int>(f.bottom - last.bottom))}); oneWay = oneWay && f.right == last.right; moved = moved || !Same(f, last); whole = whole && PM::Inside(narrowWindow, f) && PM::Inside(stage, f); last = f; ++frames; Sleep(4); }
            GetWindowRect(hwnd, &window); Expect(!morph.Due() && Same(w.Frame(toHistory, Motion::Now()), own[toHistory]) && Same(window, stage) && oneWay && (still || moved), way + "it lands on the usual place (" + std::to_string(frames) + " pictures, largest step " + std::to_string(jump) + " px)");
            if (l.left != 300) Expect(whole && PM::Inside(narrowWindow, stage), way + "never out of the browser's window");
            Expect(hit() != 0, way + "landed: what shows can be clicked, where it shows"); const RECT b = toHistory ? w.h.Bounds() : w.d.Bounds(); Expect(Same(b, own[toHistory]), way + "the pointer and the screen reader are given the frame, not the window");
            const auto nodes = toHistory ? w.h.AccessibleNodes() : w.d.AccessibleNodes(); bool placed = !nodes.empty(); for (const auto& n : nodes) placed = placed && PM::Inside(own[toHistory], n.bounds); Expect(placed, way + "everything a screen reader reads is inside it");
        }
        // Changes of mind on the way.
        if (!still) {
            bool on = true, joined = true, single = true, pictures = true; int went = 0; for (int i = 0; i < 12; ++i) {
                on = !on; const auto left = w.Change(on);
                const RECT start = w.Frame(on, Motion::Time{}); const RECT& goal = own[!on]; auto between = [](LONG v, LONG a, LONG b) { return v >= std::min(a, b) && v <= std::max(a, b); };   // at the clock's origin: where it starts from
                joined = joined && between(start.top, left.frame.top, goal.top) && between(start.bottom, left.frame.bottom, goal.bottom) && start.left == left.frame.left && start.right == left.frame.right; went += !Same(start, left.frame);
                pictures = pictures && left.picture; single = single && Shown(w.Of(on)) && !Shown(w.Of(!on));
                const auto until = Motion::Now() + Motion::Milliseconds(15 + 11 * i); while (Motion::Now() < until) { w.Step(on); Sleep(4); }
            }
            Expect(joined && single && pictures, name + "twelve changes of mind on the way: each starts from the frame that shows, one window"); Expect(went >= 6, name + "the window that leaves went on while the other got ready (" + std::to_string(went) + " times of 12)");
            w.Run(on); Expect(Same(w.Frame(on, Motion::Now()), own[on]), name + "then it lands"); if (!on) { w.Change(true); w.Run(true); }
            // Turned on the way: what the arriving window holds is what the other one had on screen when it went.
            for (const int after : {40, 90, 160}) {
                w.Change(false); const auto until = Motion::Now() + Motion::Milliseconds(after); while (Motion::Now() < until) { w.Step(false); Sleep(4); }
                PM::Leaving turn = w.d.Leave(); w.Show(true, &turn); const auto last = w.d.PaintedAtForTest(); const RECT f = w.Frame(false, last), start = w.Frame(true, Motion::Time{}), sd = w.MorphOf(false).StageForTest(), sh = w.MorphOf(true).StageForTest();
                const auto showed = w.d.PictureForTest(last), holds = w.h.PictureForTest(Motion::Time{}); w.Close(false); int off = showed && holds ? 0 : 255; const int in = static_cast<int>(std::ceil(9 * k));
                for (int y = in; showed && holds && y < H(f) - in; ++y) for (int x = in; x < f.right - f.left - in; ++x)
                    off = std::max(off, Far(showed.pixels[static_cast<size_t>(y + f.top - sd.top) * showed.width + x + f.left - sd.left], holds.pixels[static_cast<size_t>(y + f.top - sh.top) * holds.width + x + f.left - sh.left]));
                Expect(Same(f, start) && off <= 2, name + "turned after " + std::to_string(after) + " ms: from the very picture on screen, place and opacity (off by " + std::to_string(off) + ")"); w.Run(true);
            }
            // The first picture of a change is the last one of the window that leaves.
            const auto now = Motion::Now(); const RECT sa = w.MorphOf(true).StageForTest(), fa = w.Frame(true, now); const auto a = w.h.PictureForTest(now); PM::Leaving from = w.h.Leave(); const auto kept = from; w.Show(false, &from); const RECT sb = w.MorphOf(false).StageForTest();
            const auto held = w.d.PictureForTest(Motion::Time{}); w.Close(true); int worst = 0; const int edge = static_cast<int>(std::ceil(10 * k));   // at the clock's origin: before the start
            for (int y = 0; y < H(fa) && a && held; ++y) for (int x = 0; x < fa.right - fa.left; ++x) { if ((x < edge || x >= fa.right - fa.left - edge) && (y < edge || y >= H(fa) - edge)) continue;
                const int ax = x + fa.left - sa.left, ay = y + fa.top - sa.top, bx = x + fa.left - sb.left, by = y + fa.top - sb.top; worst = std::max(worst, Far(a.pixels[static_cast<size_t>(ay) * a.width + ax], held.pixels[static_cast<size_t>(by) * held.width + bx])); }
            Expect(a && held && kept.picture && worst <= 1, name + "the hand-off shows the same picture (off by " + std::to_string(worst) + ")"); w.Run(false);
        }
        // A page arrives on the way: the frame goes on to its new height.
        { Duo v(root, l, 1, 1); v.Show(false, nullptr); v.Change(true); for (int i = 0; i < 8; ++i) { v.Step(true); Sleep(4); } const auto then = Motion::Now(); const RECT before = v.Frame(true, then);
          for (const wchar_t* url : {L"https://a.example/", L"https://b.example/", L"https://c.example/"}) v.pages.Record(url, L"Nouvelle", DownloadsUI::UnixNowMs());
          v.h.Changed(); const auto now = Motion::Now(); const RECT after = v.Frame(true, now); const double fastest = 6.2832 / .26 / 2.7183 * H(own[1]) * std::chrono::duration<double>(now - then).count();   // no faster than the frame's spring goes, however long the machine took
          Expect(still || std::abs(H(after) - H(before)) <= fastest + 4 * k, name + "a page arrives on the way: no jump (" + std::to_string(std::abs(H(after) - H(before))) + " px, " + std::to_string(fastest) + " at most)"); v.For(true, 800);
          Expect(Same(v.Frame(true, Motion::Now()), own[1]) && PM::Inside(v.MorphOf(true).StageForTest(), own[1]) && Shown(v.Of(true)), name + "and it lands at its new height"); }
        // After a change the window is the same as one opened as usual, whatever happens in it.
        if (l.left == 300 && testDpi != 120) { Duo v(root, l, 2, 5); int worst = 0; auto run = [&](bool history) { v.For(history, 800); };
          auto same = [&](bool history, const std::string& what) {   // against a window opened now, as usual, with the same content
            run(history); const auto now = Motion::Now(); const RECT f = v.Frame(history, now), stage = v.MorphOf(history).StageForTest(); const bool staged = v.MorphOf(history).Staged(); const auto drawn = history ? v.h.PictureForTest(now) : v.d.PictureForTest(now);
            v.Close(history); v.Show(history, nullptr); run(history); RECT usual{}; GetWindowRect(v.Of(history), &usual); const auto plain = history ? v.h.PictureForTest(Motion::Now()) : v.d.PictureForTest(Motion::Now());
            const bool alike = Alike(drawn, f.left - stage.left, f.top - stage.top, plain, worst); Expect(staged && Same(f, usual) && alike, name + what + ": the same place and picture as one opened as usual (off by " + std::to_string(worst) + ")"); };
          v.Show(false, nullptr); v.Change(true); same(true, "after a change, History");
          v.Change(false); same(false, "after a change, Downloads");
          v.Change(true); run(true); v.pages.Remove(L"https://github.com/"); v.h.Changed(); same(true, "then a page removed");
          v.Change(false); run(false); { auto more = Files(3); v.files.insert(v.files.begin(), more[2]); } v.d.Changed(); same(false, "then a download arrives");
          v.Change(true); run(true); while (!v.pages.Items().empty()) { const std::wstring url = v.pages.Items().front().url; v.pages.Remove(url); } v.h.Changed(); same(true, "then the last page removed");
          for (const wchar_t* url : {L"https://a.example/", L"https://b.example/", L"https://c.example/", L"https://d.example/"}) v.pages.Record(url, L"Nouvelle", DownloadsUI::UnixNowMs());
          v.h.Changed();
          v.Change(false); v.Step(false); v.files.clear(); v.d.Changed(); same(false, "the list emptied on the way");
          v.Change(true); RECT at{}; GetWindowRect(v.Of(true), &at); SendMessageW(v.Of(true), WM_DPICHANGED, MAKEWPARAM(testDpi, testDpi), reinterpret_cast<LPARAM>(&at)); same(true, "Windows announces a scale on the way"); }
        // Closed on the way (Échap), kept on the way, opened again.
        w.Show(false, nullptr); w.Change(true); w.Step(true); w.Close(true); Expect(!Shown(w.Of(true)) && !Layered(w.Of(true)) && !w.MorphOf(true).Staged(), name + "closed on the way: nothing left");
        w.Show(true, nullptr); RECT r{}; GetWindowRect(w.Of(true), &r); Expect(Same(r, own[1]), name + "opened again: the usual window"); w.Close(true);
        w.Show(false, nullptr); w.Change(true); w.Step(true); w.h.Stay(); w.Run(true); Expect(Shown(w.Of(true)) && !w.h.AtHover() && Same(w.Frame(true, Motion::Now()), own[1]), name + "kept by a click on the way: it stays and lands");
        std::sort(w.ms.begin(), w.ms.end()); if (!w.ms.empty()) { const double mid = w.ms[w.ms.size() / 2], high = w.ms[w.ms.size() * 95 / 100], low = w.ms[w.ms.size() / 10]; std::printf("     %s%zu pictures: half under %.2f ms, 95 %% under %.2f ms, longest %.2f ms\n", name.c_str(), w.ms.size(), mid, high, w.ms.back()); Expect(low < 8, name + "a picture takes less than half a frame, when the machine is free to draw it"); }   // one in ten: another program at work slows the rest
    }
    {   // Less motion asked for
        Motion::SetAppReducedMotion(true);
        for (const auto& l : places) {   // turned on the way too: each at its place at once, never in between, one window
            Duo v(root, l, 1, 4); RECT own[2]{}; for (const bool history : {true, false}) { v.Show(history, nullptr); GetWindowRect(v.Of(history), &own[history]); if (history) v.Close(true); }
            bool on = false, placed = true, single = true; for (int i = 0; i < 6; ++i) { on = !on; v.Change(on); single = single && Shown(v.Of(on)) && !Shown(v.Of(!on)); const auto until = Motion::Now() + Motion::Milliseconds(20 + 20 * i); while (Motion::Now() < until) { placed = placed && Same(v.Frame(on, Motion::Now()), own[on]); v.Step(on); Sleep(4); } }
            v.Run(on); Expect(placed && single && Same(v.Frame(on, Motion::Now()), own[on]), std::string(l.name) + scale + ": reduced motion, turned six times on the way: always at its own place, one window");
        }
        Duo w(root, places[2], 1, 4); RECT own{}; w.Show(true, nullptr); GetWindowRect(w.Of(true), &own); w.Close(true);
        w.Show(false, nullptr); w.Change(true); Expect(Same(w.Frame(true, Motion::Now()), own) && w.MorphOf(true).Due(), "reduced motion: at its place at once, the content fades"); const auto from = Motion::Now(); w.Run(true);
        const double took = std::chrono::duration<double, std::milli>(Motion::Now() - from).count(); Expect(took < 400 && !w.MorphOf(true).Due(), "reduced motion: a short fade (" + std::to_string(static_cast<int>(took)) + " ms)"); Motion::SetAppReducedMotion(false);
    }
}

// ---- What is let go on them (ticket 252): it does not open, the page under them never hears of it, the window stays ----
// The end of a drag without a hand: Windows' own drag loop, the button let go where the test says; the real
// pointer never moves, and the button is this thread's own idea of it. As in tests/downloads/download_panel_test.cpp, on this
// test's own desktop: no other program is there.
static void Button(bool down) { BYTE keys[256]{}; GetKeyboardState(keys); keys[VK_LBUTTON] = down ? 0x80 : 0; SetKeyboardState(keys); }
// What of the machine keeps a drop from being played, as in tests/downloads/download_panel_test.cpp (Obstacle): another
// program's window at that point. Asked of the screen people see: this test has a desktop of its own, and Windows still gives
// its drops to what the real screen shows there. The bare desktop is no obstacle; a screen that cannot be read is none either.
static std::string Obstacle(POINT at) {
    std::string found; HDESK real = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS | DESKTOP_ENUMERATE); if (!real) return found;
    std::thread([&] {   // its own thread: this one's windows are on the other desktop
        if (SetThreadDesktop(real)) {
            const HWND under = GetAncestor(WindowFromPoint(at), GA_ROOT); DWORD pid = 0; char name[80]{}; if (under) { GetWindowThreadProcessId(under, &pid); GetClassNameA(under, name, 80); }
            if (under && pid != GetCurrentProcessId() && under != GetDesktopWindow() && std::strcmp(name, "Progman") && std::strcmp(name, "WorkerW")) found = std::string("window ") + name + " covers " + std::to_string(at.x) + "," + std::to_string(at.y);
        } }).join();
    CloseDesktop(real); return found;
}
static std::string obstacle;                             // the last drop's: not empty, it was not played
static std::map<std::string, int> notTried; static int skipped = 0;   // each window and point, how many drops
struct LetGo final : IDropSource {
    std::atomic<bool> strayed{false};   // a window came over the point during the drag: given up, never let go on it
    HWND on; POINT at; LetGo(HWND window, POINT point) : on(window), at(point) {}
    std::function<HWND()> goOn;   // each time Windows shows the effect: null goes on with the drag, a window lets go on it
    std::atomic<bool> over{false};
    DWORD shown = 99; std::atomic<int> told{0};   // the last effect Windows showed at the pointer (no operation is « not allowed »), how many times
    STDMETHODIMP QueryInterface(REFIID id, void** out) override { *out = id == IID_IUnknown || id == IID_IDropSource ? this : nullptr; return *out ? S_OK : E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP QueryContinueDrag(BOOL, DWORD keys) override { return keys & MK_LBUTTON ? S_OK : !strayed && WindowFromPoint(at) == on ? DRAGDROP_S_DROP : DRAGDROP_S_CANCEL; }
    STDMETHODIMP GiveFeedback(DWORD effect) override {
        shown = effect; if (++told < 2 || over) return DRAGDROP_S_USEDEFAULTCURSORS;
        if (goOn) { const HWND now = goOn(); if (!now) return DRAGDROP_S_USEDEFAULTCURSORS; on = now; }
        over = true; Button(false); return DRAGDROP_S_USEDEFAULTCURSORS; }
};
// Something dropped at `at` (screen pixels). `on`: the window that must be there, now and all along; never a drop on a window
// that is not this test's. `goOn`: see LetGo, for a window that takes another one's place under the drag.
static HRESULT DropAt(HWND on, POINT at, IDataObject* data, DWORD effects, DWORD* effect, DWORD* shown, std::function<HWND()> goOn = {}) {
    *effect = *shown = 99; if (const HWND under = WindowFromPoint(at); under != on) { wchar_t name[80]{}; GetClassNameW(under, name, 80); std::printf("     another window under the pointer: %ls\n", name); return E_ABORT; }
    if (!data || FAILED(FileDrag::Ole())) return E_FAIL;
    obstacle = Obstacle(at); if (!obstacle.empty()) return E_ABORT; std::string seen;
    // Windows' loop waits for the mouse: moves on the spot, sent to the window that holds it. It drops where the move says, not
    // where the pointer is: without the place it is the screen's corner, another program's window.
    LetGo source(on, at); source.goOn = std::move(goOn); std::atomic<bool> over{false}; const DWORD thread = GetCurrentThreadId();
    const HDESK desk = GetThreadDesktop(thread);
    std::thread hand([&] { SetThreadDesktop(desk); const ULONGLONG limit = GetTickCount64() + 60000; HWND holds = nullptr; int turn = 0;
        while (!over) {
            if (++turn % 4 == 0 && seen.empty() && !(seen = Obstacle(at)).empty()) source.strayed = true;
            GUITHREADINFO info{}; info.cbSize = sizeof(info); if (GetGUIThreadInfo(thread, &info) && info.hwndCapture) holds = info.hwndCapture;
            POINT p = at; if (holds && ScreenToClient(holds, &p)) PostMessageW(holds, WM_MOUSEMOVE, source.over ? 0 : MK_LBUTTON, MAKELPARAM(p.x, p.y));
            if (GetTickCount64() > limit) { std::printf("FAIL drag: Windows' drag loop never ended (told %d times, capture %p)\n", source.told.load(), static_cast<void*>(info.hwndCapture)); std::fflush(stdout); ExitProcess(3); }   // never a run stopped for good
            Sleep(5); } });
    Button(true); const HRESULT hr = DoDragDrop(data, &source, effects, effect);
    Button(false); over = true; hand.join(); obstacle = seen; *shown = source.shown; for (DWORD* e : {effect, shown}) *e &= ~static_cast<DWORD>(DROPEFFECT_SCROLL);
    return hr;
}
enum class Thing { File, Link, Text };
static const char* Name(Thing t) { return t == Thing::File ? "a file" : t == Thing::Link ? "a link" : "text"; }
static void Put(IDataObject* data, CLIPFORMAT format, const std::wstring& words) {
    const size_t bytes = (words.size() + 1) * sizeof(wchar_t); HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes); if (!memory) return;
    if (void* to = GlobalLock(memory)) { std::memcpy(to, words.c_str(), bytes); GlobalUnlock(memory); }
    FORMATETC wanted{format, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}; STGMEDIUM medium{}; medium.tymed = TYMED_HGLOBAL; medium.hGlobal = memory;
    if (FAILED(data->SetData(&wanted, &medium, TRUE))) GlobalFree(memory);
}
// As Explorer gives a file, as a page gives a link (its address, and as text) or a selection.
static IDataObject* Dragged(Thing thing, const std::wstring& file) {
    IDataObject* data = nullptr;
    if (thing == Thing::File) { if (PIDLIST_ABSOLUTE pidl = ILCreateFromPathW(file.c_str())) { FileDrag::DataObject(pidl, &data); ILFree(pidl); } return data; }
    if (FAILED(SHCreateDataObject(nullptr, 0, nullptr, nullptr, IID_PPV_ARGS(&data)))) return nullptr;
    if (thing == Thing::Link) Put(data, static_cast<CLIPFORMAT>(RegisterClipboardFormatW(CFSTR_INETURLW)), L"https://dropped.example/");
    Put(data, CF_UNICODETEXT, thing == Thing::Link ? L"https://dropped.example/" : L"Des mots tir\u00e9s d\u2019une page"); return data;
}
// The browser under them. It opens the files let go on it (WM_DROPFILES, as src/main.cpp); a page takes links and text too:
// it stands here for one that takes everything, and counts what is only shown to it.
static int opened = 0;
static WNDPROC plainOwner = nullptr;
static LRESULT CALLBACK BrowserProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_DROPFILES) { opened += static_cast<int>(DragQueryFileW(reinterpret_cast<HDROP>(w), 0xFFFFFFFF, nullptr, 0)); DragFinish(reinterpret_cast<HDROP>(w)); return 0; }
    return CallWindowProcW(plainOwner, h, msg, w, l);
}
struct PageUnder final : IDropTarget {
    int heard = 0, took = 0;
    STDMETHODIMP QueryInterface(REFIID id, void** out) override { *out = id == IID_IUnknown || id == IID_IDropTarget ? this : nullptr; return *out ? S_OK : E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP DragEnter(IDataObject*, DWORD, POINTL, DWORD* effect) override { ++heard; *effect = DROPEFFECT_COPY; return S_OK; }
    STDMETHODIMP DragOver(DWORD, POINTL, DWORD* effect) override { *effect = DROPEFFECT_COPY; return S_OK; }
    STDMETHODIMP DragLeave() override { return S_OK; }
    STDMETHODIMP Drop(IDataObject*, DWORD, POINTL, DWORD* effect) override { ++took; *effect = DROPEFFECT_COPY; return S_OK; }
};
template <size_t N> static void DropChecks(const std::wstring& root, const std::wstring& out, const Layout (&places)[N]) {
    const std::wstring file = out + L"\\l\u00e2ch\u00e9 252.txt"; if (std::FILE* f = _wfopen(file.c_str(), L"wb")) { std::fputs("ticket 252", f); std::fclose(f); }
    wchar_t full[1024]{}; GetFullPathNameW(file.c_str(), 1024, full, nullptr);
    const int before = FileDrag::NoDrop::alive;
    for (const auto& l : places) {
        const std::string name = std::string(l.name) + ": ";
        {
            Duo w(root, l, 1, 4); PageUnder page; RECT own[2]{}; const float k = GetDpiForWindow(w.owner) / 96.f;
            plainOwner = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(w.owner, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(BrowserProc))); DragAcceptFiles(w.owner, TRUE);
            SetWindowPos(w.owner, HWND_TOP, 0, 0, 1044, 788, SWP_NOACTIVATE | SWP_SHOWWINDOW);
            for (int turn = 0; turn < 2; ++turn) for (const bool history : {false, true}) { w.Show(history, nullptr); GetWindowRect(w.Of(history), &own[history]); w.Close(history); }
            Expect(FileDrag::NoDrop::alive == before + 2, name + "one drop target for each of the two windows, however often they opened");
            // A point inside both, whatever the change does with the frame: near the edge that keeps still.
            RECT both{}; IntersectRect(&both, &own[0], &own[1]); const POINT at{both.left + std::lround(60 * k), l.bottom ? both.bottom - std::lround(20 * k) : both.top + std::lround(20 * k)};
            auto settle = [] { MSG m; for (const ULONGLONG end = GetTickCount64() + 40; GetTickCount64() < end; Sleep(5)) while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) if (m.message != WM_MOUSELEAVE) DispatchMessageW(&m); };
            DWORD effect = 0, shown = 0; HRESULT hr = E_FAIL;
            auto let = [&](Thing thing, HWND on, POINT where, std::function<HWND()> goOn = {}) {   // the browser opens files itself; a page would take the rest
                opened = page.heard = page.took = 0; obstacle.clear(); const bool catches = thing != Thing::File && SUCCEEDED(FileDrag::Ole()) && SUCCEEDED(RegisterDragDrop(w.owner, &page));
                IDataObject* data = Dragged(thing, full); hr = data ? DropAt(on, where, data, DROPEFFECT_COPY | DROPEFFECT_LINK, &effect, &shown, std::move(goOn)) : E_FAIL; if (data) data->Release(); settle(); if (catches) RevokeDragDrop(w.owner); };
            auto refused = [&] { return hr == DRAGDROP_S_DROP && effect == DROPEFFECT_NONE && shown == DROPEFFECT_NONE && !opened && !page.heard && !page.took; };
            auto said = [&] { return " (result " + std::to_string(hr) + ", effect " + std::to_string(effect) + ", shown " + std::to_string(shown) + ", opened " + std::to_string(opened) + ", page " + std::to_string(page.heard) + "/" + std::to_string(page.took) + ")"; };
            auto stays = [&](bool history, bool hover) { return Shown(w.Of(history)) && !Shown(w.Of(!history)) && (history ? w.h.AtHover() : w.d.AtHover()) == hover; };
            // A drop on a point another program's window covers says nothing: neither green nor red, counted apart. At a free point, it is judged.
            auto played = [&](const std::string& what) { if (obstacle.empty()) return true; ++skipped; ++notTried[obstacle]; std::printf("     drop not tried: %s (%s)\n", obstacle.c_str(), what.c_str()); return false; };
            auto clear = [&] { w.Close(true); w.Close(false); };
            // Beside the frame the window is transparent: seen on a real desktop only (tests/history/latest_pages_e2e.py).
            const bool usual = l.left == 300;
            for (const Thing thing : {Thing::File, Thing::Link, Thing::Text}) {
                if (!usual && thing != Thing::File) continue;
                const std::string what = name + Name(thing);
                // Without a small window over it, the browser does take it: what follows is refused by them, not by the test.
                let(thing, w.owner, at); if (played(what + " let go on the browser itself")) Expect(hr == DRAGDROP_S_DROP && (thing == Thing::File ? opened == 1 : page.took == 1), what + " let go on the browser itself: taken" + said());
                for (const bool hover : {true, false}) {
                    w.Show(true, nullptr); if (!hover) w.h.Stay();
                    let(thing, w.h.Window(), at); if (played(what + " let go on History")) Expect(refused() && stays(true, hover), what + " let go on History " + (hover ? "at hover" : "kept by a click") + ": nothing opens, it stays" + said()); clear();
                }
                // Under the drag, the other window takes the place: let go before and after half of the way, then landed, or turned back.
                for (const bool less : {false, true}) for (const bool toHistory : {true, false}) for (const int after : {60, 170, 400, -90}) {
                    if (less && after == -90) continue;
                    if ((!usual || thing != Thing::File) && (less || after == 170 || after == 400)) continue;   // a file, in the usual places: all of them
                    Motion::SetAppReducedMotion(less); w.Show(!toHistory, nullptr); bool began = false, turned = false, onWay = false; Motion::Time start{}; const bool last = after < 0 ? !toHistory : toHistory;
                    let(thing, w.Of(!toHistory), at, [&]() -> HWND {
                        if (!began) { began = true; w.Change(toHistory); start = Motion::Now(); return nullptr; }
                        const bool now = turned ? !toHistory : toHistory; w.Step(now);
                        if (Motion::Now() - start < Motion::Milliseconds(std::abs(after))) return nullptr;
                        if (after < 0 && !turned) { turned = true; w.Change(!toHistory); start = Motion::Now(); return nullptr; }
                        onWay = w.MorphOf(now).Due(); return w.Of(now); });
                    const bool open = stays(last, true); const std::string answer = said(); const bool nothing = refused(); w.Run(last);
                    if (played(what + " let go on the way")) Expect(nothing && open && stays(last, true) && Same(w.Frame(last, Motion::Now()), own[last]), what + " while " + (toHistory ? "History" : "Downloads") + " takes the place" + (less ? ", reduced motion" : "") + ", let go " + (after < 0 ? "once turned back" : "after " + std::to_string(after) + " ms") + (onWay ? ", on the way" : ", landed") + ": nothing opens, it stays and lands" + answer);
                    clear(); Motion::SetAppReducedMotion(false);
                }
            }
        }
        Expect(FileDrag::NoDrop::alive == before, name + "the two windows gone: their drop targets too, no reference left");
    }
    DeleteFileW(file.c_str());
}

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0); const ULONGLONG began = GetTickCount64(); auto time = [&](const char* what) { std::printf("     %s: %llu s since the start\n", what, (GetTickCount64() - began) / 1000); };
    if (argc < 3) { std::fputs("usage: popover_morph_test <repo root> <output folder>\n", stderr); return 2; }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    // A desktop of its own, never displayed: nothing reaches the screen or the foreground.
    HDESK desk = CreateDesktopW((L"PopoverMorph" + std::to_wstring(GetCurrentProcessId())).c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk || !SetThreadDesktop(desk)) { std::fprintf(stderr, "FAIL: own desktop (%lu)\n", GetLastError()); return 1; }
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 2;
    const std::wstring root = argv[1], out = argv[2];
    I18n::SetForProcess(I18n::Locale::Fr);
    TrackChecks();
    for (const auto& l : layouts) { Drawn<HistoryUI::LatestView, DownloadsUI::View>(root, out, l, 96, true); Drawn<DownloadsUI::View, HistoryUI::LatestView>(root, out, l, 96, true); }
    for (const auto& l : layouts) for (const UINT dpi : {96u, 120u, 144u}) { Drawn<HistoryUI::LatestView, DownloadsUI::View>(root, out, l, dpi); Drawn<DownloadsUI::View, HistoryUI::LatestView>(root, out, l, dpi); }
    time("drawn"); for (const UINT dpi : {96u, 120u, 144u}) { testDpi = dpi; WindowChecks(root, layouts); }
    testDpi = 96; WindowChecks(root, narrow); time("windows");
    DropChecks(root, out, layouts); DropChecks(root, out, narrow); time("let go");
    CoUninitialize();
    std::string apart; for (const auto& [where, times] : notTried) apart += (apart.empty() ? ": " : "; ") + where + " (" + std::to_string(times) + ")";
    std::printf("%s: %d checks, %d failures, %d drops not tried%s\n", failures ? "FAIL" : "PASS", checks, failures, skipped, apart.c_str());
    return failures ? 1 : 0;
}
