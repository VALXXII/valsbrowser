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
        {   World w(scale); w.where = {48 * scale, 200 * scale, 316 * scale, 440 * scale}; w.in.icon = {8 * scale, 412 * scale, 40 * scale, 440 * scale};   // the compact column
            w.Jump(24, 426); w.Rest(200); w.Move(300, 210, 500); w.Rest(500);
            Expect(w.opened == 1 && w.closed == 0, "compact column: from the icon to the window's far corner"); }
        {   World w(scale); w.where = {8 * scale, 300 * scale, 276 * scale, 540 * scale}; w.in.icon = {200 * scale, 548 * scale, 224 * scale, 572 * scale};   // the complete column, above the tools
            w.Jump(212, 560); w.Rest(200); w.Move(20, 320, 600); w.Move(212, 560, 600); w.Rest(500);
            Expect(w.opened == 1 && w.closed == 0, "complete column: to the window and back to the icon"); }
        {   World w(scale); w.Jump(614, 54); w.Rest(200); w.Jump(500, 200); w.Rest(200); w.Jump(300, 700); const double out = w.now; w.Rest(1000);
            Expect(w.closed == 1 && w.closedAt - out >= Timing::graceMs - 2 && w.closedAt - out <= Timing::graceMs + 2 * Timing::pollMs, "out of both: closed after the grace, about 300 ms"); }
        {   World w(scale); w.Jump(614, 54); w.Rest(200); w.Jump(500, 200); w.Rest(100); w.Jump(300, 700); w.Rest(200); w.Jump(500, 200); w.Rest(1000);
            Expect(w.closed == 0, "out and back within the grace: it stays open"); }
        {   World w(scale); w.Jump(614, 54); w.Rest(200); w.Jump(610, 76); w.Rest(1000);
            Expect(w.closed == 1, "stopped between the icon and the window: closed after the grace"); }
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
    std::printf("-- the strip between the two\n");
    {   const Rect icon{600, 40, 628, 68}, window{400, 84, 668, 324};
        Expect(InStrip(icon, window, {610, 76}) && InStrip(icon, window, {560, 72}) && InStrip(icon, window, {500, 200}), "the straight ways from one to the other are in it");
        Expect(!InStrip(icon, window, {420, 60}) && !InStrip(icon, window, {300, 200}) && !InStrip(icon, window, {667, 45}) && !InStrip(icon, {}, {610, 76}), "the rest is not"); }
    std::printf(failures ? "%d FAILED\n" : "ALL OK\n", failures);
    return failures ? 1 : 0;
}
