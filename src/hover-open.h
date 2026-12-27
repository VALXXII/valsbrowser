#pragma once
// A small window that opens when the pointer rests on its icon, and closes when the pointer has left both (ticket 251).
// Nothing here knows what the window shows: an icon, a window, and the rules of time. The host gives where both are, what
// forbids opening now, and how to open and close (HoverOpen::Driver, one per icon + window pair).
//
// The rules (HoverOpen::Machine, pure: the caller's clock, tests/hover_open_test.cpp):
//  - Opening looks immediate but never follows a pointer that only passes: the pointer has been on the icon for `intentMs`
//    AND has slowed down (it stayed within `settleDip` for `settleMs`); one that keeps moving on the icon opens at `capMs`.
//    100 ms is the usual limit under which an answer is felt as instantaneous, and a pointer crossing a 24 to 32 DIP button
//    to go elsewhere leaves it sooner than that, or never slows down on it.
//  - From the icon to the window (and back): the straight strip between the two counts as long as the pointer gets nearer
//    to where it goes, at any speed, in diagonal too, over the neighbouring icons too. Stopped or turned away: the grace.
//  - Out of both for `graceMs`: it closes. A press elsewhere closes it at once.
//  - One opening per visit: after a press, a closing or a moment when opening was forbidden, the pointer has to leave the
//    icon and come back. So the click that closes the window never sees it come back under a still pointer.
//  - Échap (EscapeKey): one press closes the window open at hover and does nothing else, held down or not.
//  - Only a window opened here is closed here: one opened by a click, by the keyboard or by itself is left alone.
//  - Several icons side by side, each with its window: a pointer on its way to the window that is open crosses the others
//    without waiting on them (Input::passing); it stops on one of them, and that one's delay starts.
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <functional>

namespace NativeChrome { namespace HoverOpen {
struct Timing {
    static constexpr double intentMs = 100;   // on the icon, at least
    static constexpr double settleMs = 50;    // nearly still for this long...
    static constexpr double settleDip = 6;    // ...within this distance
    static constexpr double capMs = 250;      // on the icon, still or not
    static constexpr double graceMs = 300;    // out of the icon and of the window
    static constexpr double travelMs = 60;    // getting nearer to the window (or the icon) this recently: on its way there
    static constexpr unsigned pollMs = 15;    // while the pointer is on the icon or the window is open at hover: over a page the browser gets no mouse message
};
struct Point { double x = 0, y = 0; };
struct Rect {
    double left = 0, top = 0, right = 0, bottom = 0;
    bool Empty() const { return right <= left || bottom <= top; }
    bool Has(Point p) const { return p.x >= left && p.x < right && p.y >= top && p.y < bottom; }
    double Distance(Point p) const { return std::hypot(std::max({left - p.x, p.x - right, 0.0}), std::max({top - p.y, p.y - bottom, 0.0})); }
};
// The strip swept by a straight move from any point of `a` to any point of `b`: their convex hull.
inline bool InStrip(const Rect& a, const Rect& b, Point p) {
    if (a.Empty() || b.Empty()) return false;
    // p is in the hull unless a line separates it from both rectangles: the candidates are the sides of the bounding box and
    // the lines through one corner of each rectangle.
    const Point ca[4] = {{a.left, a.top}, {a.right, a.top}, {a.right, a.bottom}, {a.left, a.bottom}}, cb[4] = {{b.left, b.top}, {b.right, b.top}, {b.right, b.bottom}, {b.left, b.bottom}};
    if (p.x < std::min(a.left, b.left) || p.x > std::max(a.right, b.right) || p.y < std::min(a.top, b.top) || p.y > std::max(a.bottom, b.bottom)) return false;
    for (const Point& u : ca) for (const Point& v : cb) {
        const double dx = v.x - u.x, dy = v.y - u.y; if (dx == 0 && dy == 0) continue;
        auto side = [&](Point q) { return dx * (q.y - u.y) - dy * (q.x - u.x); };
        double low = 0, high = 0;
        for (const Point& q : ca) { low = std::min(low, side(q)); high = std::max(high, side(q)); }
        for (const Point& q : cb) { low = std::min(low, side(q)); high = std::max(high, side(q)); }
        const double at = side(p), slack = 1e-6 * (std::abs(low) + std::abs(high));
        if (low >= -slack && at < -slack) return false;   // everything on one side, p on the other
        if (high <= slack && at > slack) return false;
    }
    return true;
}

// What the pointer, the icon and the window are at one instant (screen pixels; `scale`: pixels per DIP).
struct Input {
    Point pointer; double scale = 1;
    bool onIcon = false;          // the pointer is on the icon, nothing over it
    Rect icon, window;            // window: empty while it is closed
    bool open = false;            // the window is shown, whoever opened it
    bool atHover = false;         // shown, opened by the hover, and still so
    bool allowed = true;          // the host lets it open, or stay open, at hover now
    bool hold = false;            // something started from the window goes on (a drag, a menu): it stays
    bool button = false;          // a mouse button is down
    bool passing = false;         // on the icon, but on its way to another icon's window (Travelling)
};
enum class Step { None, Open, Close };
class Machine {
    static constexpr double never = -1e9;
    double entered_ = -1, still_ = 0, inside_ = 0, travelled_ = never;
    Point rest_{}; double toIcon_ = 0, toWindow_ = 0;
    bool used_ = false;
    void Near(const Input& in) { toIcon_ = in.icon.Distance(in.pointer); toWindow_ = in.window.Distance(in.pointer); }
public:
    // The icon was pressed: this visit belongs to the click.
    void Pressed() { used_ = true; entered_ = -1; }
    // Closed by the host while open at hover (Échap): the visit is over, a still pointer never brings it back.
    void Dismissed() { Pressed(); }
    // The pointer is on the icon and may still open the window.
    bool Waiting() const { return entered_ >= 0; }
    // Open at hover, the pointer out of both and on its way from one to the other.
    bool Travelling(double now) const { return now - travelled_ < Timing::travelMs; }
    Step Update(double now, const Input& in) {
        if (in.atHover) {
            entered_ = -1; used_ = in.onIcon;
            if (in.hold) { inside_ = now; Near(in); return Step::None; }
            if (!in.allowed) return Step::Close;
            if (in.onIcon || in.window.Has(in.pointer)) { inside_ = now; Near(in); return Step::None; }
            if (in.button) return Step::Close;
            if (InStrip(in.icon, in.window, in.pointer)) {   // on its way: nearer to the window, or back to the icon
                const double icon = in.icon.Distance(in.pointer), window = in.window.Distance(in.pointer);
                if (window <= toWindow_ - in.scale || icon <= toIcon_ - in.scale) { inside_ = travelled_ = now; Near(in); }
            }
            return now - inside_ >= Timing::graceMs ? Step::Close : Step::None;
        }
        travelled_ = never;
        if (!in.onIcon) { entered_ = -1; used_ = false; return Step::None; }
        if (in.open || in.button || !in.allowed) used_ = true;
        if (used_) { entered_ = -1; return Step::None; }
        if (entered_ < 0 || in.passing) { entered_ = still_ = now; rest_ = in.pointer; return Step::None; }
        if (std::hypot(in.pointer.x - rest_.x, in.pointer.y - rest_.y) > Timing::settleDip * in.scale) { rest_ = in.pointer; still_ = now; }
        const double on = now - entered_;
        if (on < Timing::intentMs || (now - still_ < Timing::settleMs && on < Timing::capMs)) return Step::None;
        entered_ = -1; used_ = true; inside_ = now; Near(in);
        return Step::Open;
    }
};

// Échap while the window is open at hover: the keyboard is elsewhere (the page, a field), the host asks here before anyone
// else reads the key. One press closes the window and nothing more: its repeats while it stays down are taken too, so what
// Échap does next (full screen, the annotation mode...) waits for a press of its own. Otherwise the key is left alone.
class EscapeKey {
    bool held_ = false;   // the press that was taken is still down
public:
    enum class Answer { Leave, Take, Close };   // Take: nobody reads it, nothing closes
    Answer Down(bool repeat, bool atHover) {
        if (!repeat) held_ = false;
        if (held_) return Answer::Take;
        if (!atHover) return Answer::Leave;
        held_ = true; return repeat ? Answer::Take : Answer::Close;   // a repeat: held since before (a drag it cancelled)
    }
};

// One icon and its window on a host window: reads the pointer and polls it with a timer of the host while it matters.
class Driver {
public:
    struct Hooks {
        std::function<bool(POINT, RECT&)> icon;   // the pointer (screen) is on the icon; its rectangle on screen
        std::function<bool(RECT&)> window;        // the window is shown; its rectangle on screen
        std::function<bool()> atHover;            // shown since a hover, not kept open since
        std::function<bool()> allowed;            // nothing forbids opening (or staying open) at hover
        std::function<bool()> hold;               // a drag or a menu of the window goes on
        std::function<void()> open, close;
        std::function<bool()> passing;            // optional: the pointer is on its way to another icon's window
    };
private:
    HWND host_ = nullptr; UINT_PTR timer_ = 0; Hooks hooks_; Machine machine_; bool polling_ = false, busy_ = false;
    static double Now() { LARGE_INTEGER t, f; QueryPerformanceCounter(&t); QueryPerformanceFrequency(&f); return 1000.0 * static_cast<double>(t.QuadPart) / static_cast<double>(f.QuadPart); }
    static Rect Of(const RECT& r) { return {static_cast<double>(r.left), static_cast<double>(r.top), static_cast<double>(r.right), static_cast<double>(r.bottom)}; }
    void Poll(bool on) {
        if (on == polling_ || !host_) return;
        if (on) polling_ = SetTimer(host_, timer_, Timing::pollMs, nullptr) != 0; else { KillTimer(host_, timer_); polling_ = false; }
    }
public:
    void Attach(HWND host, UINT_PTR timer, Hooks hooks) { host_ = host; timer_ = timer; hooks_ = std::move(hooks); }
    void Detach() { Poll(false); host_ = nullptr; hooks_ = {}; }
    void Pressed() { machine_.Pressed(); }
    void Dismissed() { machine_.Dismissed(); }
    bool Travelling() const { return machine_.Travelling(Now()); }
    bool Waiting() const { return machine_.Waiting(); }   // the window may open in a moment: no tooltip on the icon
    // The host's mouse moves and leaves, and this driver's timer.
    void Update() {
        if (!host_ || busy_) return;
        Input in; POINT p{}; const bool pointer = GetCursorPos(&p) != FALSE; RECT icon{}, window{};
        in.pointer = {static_cast<double>(p.x), static_cast<double>(p.y)}; in.scale = GetDpiForWindow(host_) / 96.0;
        in.onIcon = hooks_.icon(p, icon) && pointer; in.icon = Of(icon);
        in.open = hooks_.window(window); in.window = Of(window); in.atHover = in.open && hooks_.atHover();
        if (!in.onIcon && !in.atHover && !polling_) { machine_.Update(Now(), in); return; }   // every other mouse move: nothing more to read
        in.button = GetAsyncKeyState(VK_LBUTTON) < 0 || GetAsyncKeyState(VK_RBUTTON) < 0 || GetAsyncKeyState(VK_MBUTTON) < 0;
        in.hold = in.atHover && hooks_.hold(); in.allowed = hooks_.allowed(); in.passing = hooks_.passing && hooks_.passing();
        const Step step = machine_.Update(Now(), in);
        busy_ = true;   // opening and closing send messages that come back here
        if (step == Step::Open) hooks_.open(); else if (step == Step::Close) hooks_.close();
        busy_ = false;
        RECT shown{}; Poll(machine_.Waiting() || (hooks_.window(shown) && hooks_.atHover()));
    }
    bool Timer(WPARAM id) { if (!host_ || id != timer_) return false; Update(); return true; }
};
}} // namespace NativeChrome::HoverOpen
