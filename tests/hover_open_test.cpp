// A small window opened by the pointer resting on its icon (src/hover-open.h, ticket 251): the rules of time, on a simulated
// clock and a simulated pointer. No window, no real time.
#include "../src/hover-open.h"
#include <cstdio>

using namespace NativeChrome::HoverOpen;
static int failures = 0;
static void Expect(bool ok, const char* what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++failures; }

// The host as the driver sees it: the icon, the window it opens, and a pointer moved in straight lines.
struct World {
    Machine machine; Input in; double now = 1000; int opened = 0, closed = 0; double openedAt = -1, closedAt = -1;
    Rect where;   // the window's place once open
    explicit World(double scale = 1) {
        in.scale = scale; in.icon = {600 * scale, 40 * scale, 628 * scale, 68 * scale}; where = {400 * scale, 84 * scale, 668 * scale, 324 * scale};
        in.pointer = {100 * scale, 500 * scale};
    }
    void Look() {
        in.onIcon = in.icon.Has(in.pointer); in.window = in.open ? where : Rect{};
        const Step step = machine.Update(now, in);
        if (step == Step::Open) { ++opened; openedAt = now; in.open = in.atHover = true; }
        if (step == Step::Close) { ++closed; closedAt = now; in.open = in.atHover = false; }
    }
    void Rest(double ms) { for (double t = 0; t < ms; t += 15) { now += 15; Look(); } }
    void Move(double x, double y, double ms) {   // DIP
        const Point from = in.pointer, to{x * in.scale, y * in.scale}; const double start = now;
        while (now < start + ms) { now += 15; const double f = std::min(1.0, (now - start) / ms); in.pointer = {from.x + (to.x - from.x) * f, from.y + (to.y - from.y) * f}; Look(); }
    }
    void Jump(double x, double y) { in.pointer = {x * in.scale, y * in.scale}; now += 1; Look(); }
};

int main() {
    for (double scale : {1.0, 1.25, 1.5}) {
        std::printf("-- %.0f %%\n", scale * 100);
        {   World w(scale); w.Jump(614, 54); const double on = w.now; w.Rest(400);
            Expect(w.opened == 1 && w.openedAt - on >= Timing::intentMs && w.openedAt - on <= Timing::intentMs + 2 * Timing::pollMs, "a pointer that stops on the icon opens it, about 100 ms later"); }
        {   World w(scale); w.Move(560, 54, 100); w.Move(700, 54, 140); w.Rest(500);   // 1000 DIP/s across it
            Expect(w.opened == 0, "a pointer that crosses the icon quickly opens nothing"); }
        {   World w(scale); w.Jump(560, 54); w.Move(700, 54, 700); w.Rest(500);   // 200 DIP/s: 140 ms on it, never slowing down
            Expect(w.opened == 0, "crossed slowly without stopping: still nothing"); }
        {   World w(scale); w.Jump(590, 54); w.Move(614, 54, 60); const double stop = w.now; w.Rest(300);
            Expect(w.opened == 1 && w.openedAt - stop <= Timing::intentMs + Timing::pollMs, "arriving and stopping: open within about 100 ms of the stop"); }
        {   World w(scale); w.Jump(602, 54); for (int i = 0; i < 8 && !w.opened; ++i) w.Move(i % 2 ? 602 : 626, 54, 45);
            Expect(w.opened == 1, "a pointer that stays on the icon opens it in the end, even moving"); }
        {   World w(scale); w.Jump(614, 54); w.Rest(200); w.Move(420, 200, 300); w.Rest(2000);
            Expect(w.opened == 1 && w.closed == 0, "from the icon to the window in diagonal: it stays open"); }
        {   World w(scale); w.Jump(602, 42); w.Rest(200); w.Move(604, 90, 1500);   // very slow, through the gap
            Expect(w.opened == 1 && w.closed == 0, "very slowly through the gap: it stays open"); }
        // The Downloads popover's real places in the three layouts, a 1180 x 815 DIP window (4 rows: 268 x 240): from every
        // corner of the icon to every corner of the popover, at three speeds, and back.
        struct Place { const char* what; Rect icon, window; };
        for (const Place& place : {Place{"tabs on top: from the icon to anywhere in the popover and back, it stays open", {1113, 48, 1137, 72}, {906, 84, 1174, 324}},
                                   Place{"normal side column: from the icon to anywhere in the popover and back, it stays open", {86, 775, 162, 807}, {8, 527, 276, 767}},
                                   Place{"compact side column: from the icon to anywhere in the popover and back, it stays open", {0, 735, 40, 767}, {48, 527, 316, 767}}}) {
            int broken = 0;
            for (double ms : {120.0, 400.0, 1500.0}) for (int from = 0; from < 4; ++from) for (int to = 0; to < 4; ++to) {
                World w(scale); auto at = [&](const Rect& r) { return Rect{r.left * scale, r.top * scale, r.right * scale, r.bottom * scale}; }; w.in.icon = at(place.icon); w.where = at(place.window);
                auto corner = [](const Rect& r, int n) { return Point{n & 1 ? r.right - 3 : r.left + 3, n & 2 ? r.bottom - 3 : r.top + 3}; };
                const Point a = corner(place.icon, from), b = corner(place.window, to);
                w.Jump(a.x, a.y); w.Rest(200); w.Move(b.x, b.y, ms); w.Rest(400); w.Move(a.x, a.y, ms); w.Rest(400);
                if (w.opened != 1 || w.closed) ++broken;
            }
            Expect(broken == 0, place.what);
        }
        {   World w(scale); w.Jump(614, 54); w.Rest(200); w.Jump(500, 200); w.Rest(200); w.Jump(300, 700); const double out = w.now; w.Rest(1000);
            Expect(w.closed == 1 && w.closedAt - out >= Timing::graceMs - 2 && w.closedAt - out <= Timing::graceMs + 2 * Timing::pollMs, "out of both: closed after the grace, about 300 ms"); }
        {   World w(scale); w.Jump(614, 54); w.Rest(200); w.Jump(500, 200); w.Rest(100); w.Jump(300, 700); w.Rest(200); w.Jump(500, 200); w.Rest(1000);
            Expect(w.closed == 0, "out and back within the grace: it stays open"); }
        {   World w(scale); w.Jump(614, 54); w.Rest(200); w.Jump(610, 76); w.Rest(1000);
            Expect(w.closed == 1, "stopped between the icon and the window: closed after the grace"); }
    }
    std::printf("-- two icons side by side, each with its window\n");
    {   // The second icon lies on the way from the first one to its window (side column): crossed on the way there, it opens
        // nothing; stopped on, it opens, and its delay starts at the stop. What the host does: `passing` from the other one.
        struct Pair { World a, b; void Tick() { b.in.pointer = a.in.pointer; b.now = a.now; b.in.passing = a.in.atHover && a.machine.Travelling(a.now); b.Look(); } };
        auto start = [](Pair& p) { p.a.in.icon = {162, 775, 238, 807}; p.a.where = {8, 527, 276, 767}; p.b.in.icon = {84, 775, 160, 807}; p.b.where = p.a.where; p.b.in.pointer = p.a.in.pointer;
            p.a.Jump(200, 791); for (int i = 0; i < 20; ++i) { p.a.Rest(15); p.Tick(); } };
        auto move = [](Pair& p, double x, double y, double ms) { const Point from = p.a.in.pointer; const int n = static_cast<int>(ms / 15); for (int i = 1; i <= n; ++i) { p.a.in.pointer = {from.x + (x - from.x) * i / n, from.y + (y - from.y) * i / n}; p.a.now += 15; p.a.Look(); p.Tick(); } };
        for (const double ms : {300.0, 1200.0}) { Pair p; start(p); move(p, 60, 700, ms); move(p, 60, 700, 600);
            Expect(p.a.opened == 1 && p.a.closed == 0 && p.b.opened == 0, "to the window over the neighbouring icon, quickly or slowly: the neighbour opens nothing"); }
        Pair p; start(p); move(p, 120, 791, 150); const double stop = p.a.now; move(p, 120, 791, 450);
        Expect(p.b.opened == 1 && p.b.openedAt - stop <= Timing::intentMs + Timing::travelMs + 2 * Timing::pollMs, "stopped on the neighbour: its own window opens, in its usual time");
        Expect(p.a.closedAt < 0 || p.a.closedAt >= p.b.openedAt, "the first window is still there when the second one opens: never a gap between the two");
        Expect(!p.b.machine.Travelling(p.b.now), "a pointer still on its icon is not on its way");
    }
    std::printf("-- clicks and what forbids it\n");
    {   World w; w.Jump(614, 54); w.Rest(200); w.in.button = true; w.Rest(60); w.in.button = false; w.in.atHover = false; w.Rest(300);   // the host's Stay()
        w.Jump(300, 700); w.Rest(2000);
        Expect(w.opened == 1 && w.closed == 0 && w.in.open, "clicked after the hover: it stays, wherever the pointer goes"); }
    {   World w; w.Jump(614, 54); w.Rest(45); w.in.button = true; w.machine.Pressed(); w.Rest(30); w.in.button = false; w.in.open = true; w.Rest(1000);
        w.in.open = false; w.Rest(1000);   // the second click closed it
        Expect(w.opened == 0, "a click before the delay, then the click that closes: the hover adds nothing under a still pointer");
        w.Jump(300, 300); w.Rest(30); w.Jump(614, 54); w.Rest(300); Expect(w.opened == 1, "gone and back: the hover opens again"); }
    {   World w; w.Jump(614, 54); w.machine.Pressed(); w.Rest(500); Expect(w.opened == 0, "a press shorter than a tick still belongs to the click"); }
    {   World w; w.in.button = true; w.Jump(614, 54); w.Rest(500); w.in.button = false; w.Rest(500);
        Expect(w.opened == 0, "a button held (a tab dragged over the icon), then let go there: nothing opens"); }
    {   World w; w.in.allowed = false; w.Jump(614, 54); w.Rest(500); w.in.allowed = true; w.Rest(500);
        Expect(w.opened == 0, "forbidden (another menu, another program in front): nothing, not even once it is over, until the pointer comes back"); }
    {   World w; w.Jump(614, 54); w.Rest(200); w.in.allowed = false; w.Rest(30);
        Expect(w.closed == 1, "open at hover, then another surface or another program comes: closed at once"); }
    {   World w; w.Jump(614, 54); w.Rest(200); w.Jump(300, 700); w.in.button = true; w.Rest(15);
        Expect(w.closed == 1, "a press elsewhere closes it at once"); }
    {   World w; w.in.open = true; w.Jump(614, 54); w.Rest(300); w.Jump(300, 700); w.Rest(3000);
        Expect(w.closed == 0, "a window that opened by itself is never closed because the pointer is elsewhere"); }
    {   World w; w.Jump(614, 54); w.Rest(200); w.Jump(500, 200); w.in.hold = w.in.button = true; w.in.allowed = false; w.Jump(3000, 900); w.Rest(5000);
        const bool kept = w.closed == 0; w.in.hold = w.in.button = false; w.in.allowed = true; const double end = w.now; w.Rest(1000);
        Expect(kept && w.closed == 1 && w.closedAt - end >= Timing::graceMs - 2 * Timing::pollMs, "a drag out of it: open the whole time, then the usual grace"); }
    std::printf("-- Échap\n");
    for (const bool onIcon : {true, false}) {
        World w; w.Jump(614, 54); w.Rest(200); if (!onIcon) { w.Move(500, 200, 200); w.Rest(100); }
        w.machine.Dismissed(); w.in.open = w.in.atHover = false; w.Rest(3000);   // the host closed it
        Expect(w.opened == 1 && w.closed == 0, onIcon ? "closed by Échap under a pointer still on the icon: it does not come back" : "closed by Échap, the pointer in the window: it does not come back");
        w.Jump(300, 300); w.Rest(30); w.Jump(614, 54); w.Rest(300); Expect(w.opened == 2, "gone and back on the icon: it opens again"); }
    {   using Answer = EscapeKey::Answer; EscapeKey key;
        Expect(key.Down(false, false) == Answer::Leave && key.Down(true, false) == Answer::Leave, "window closed: Échap is left alone, held down too");
        Expect(key.Down(false, true) == Answer::Close && key.Down(true, true) == Answer::Take && key.Down(true, false) == Answer::Take, "open at hover: one press closes it, and its repeats do nothing else (full screen, annotation)");
        Expect(key.Down(false, false) == Answer::Leave, "the next press does what Échap did before");
        Expect(key.Down(true, true) == Answer::Take && key.Down(true, false) == Answer::Take && key.Down(false, true) == Answer::Close, "held since a drag it cancelled: nothing closes until a new press"); }
    std::printf("-- the strip between the two\n");
    {   const Rect icon{600, 40, 628, 68}, window{400, 84, 668, 324};
        Expect(InStrip(icon, window, {610, 76}) && InStrip(icon, window, {560, 72}) && InStrip(icon, window, {500, 200}), "the straight ways from one to the other are in it");
        Expect(!InStrip(icon, window, {420, 60}) && !InStrip(icon, window, {300, 200}) && !InStrip(icon, window, {667, 45}) && !InStrip(icon, {}, {610, 76}), "the rest is not"); }
    std::printf(failures ? "%d FAILED\n" : "ALL OK\n", failures);
    return failures ? 1 : 0;
}
