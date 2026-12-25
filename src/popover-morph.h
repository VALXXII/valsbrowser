#pragma once
// From one toolbar icon's small window to the next one's (Val, 2026-12-25, ticket 252): one frame on screen that changes
// into the other, in place of a window that closes and another that opens. Nothing here knows what the windows show; each
// small window opened at hover (src/icon-hover.h) has one Morph, used while it is the one that arrives:
//  - Track (pure): where the frame is at one instant. From the place and size it had on screen to the arriving window's
//    own, position and height in one movement (DrawerMotion::fold, the small windows' own height glide); a change of mind
//    starts a new Track from where the frame is. Reduced motion: at its place at once, only the cross-fade stays.
//  - The picture of what leaves (Picture), taken from the window that shows it at the moment it leaves: never stretched, it
//    stays against the fixed edge (the top with the tabs on top, the bottom in the columns) while the arriving content,
//    live and opaque, comes over it: the sum of both is always full, so nothing is ever empty, and what already showed of
//    it when the pointer turns back never gets fainter on its way.
//  - A turn on the way never stands still: the window that leaves goes on along its own way while the other one gets ready,
//    veiled under it (Leaving::next), and the change starts from the place, the size and the picture it has then.
//  - The window: moving or resizing it reaches the screen a composition away from its picture (see NativeUI::KeyedDrawer),
//    so it stays still over both places, like the drawers, and each step is one present: the frame drawn where it is, the
//    rest in the key colour, transparent and click-through. It keeps that place until it closes: Bounds is the frame.
// Only what shows answers (Takes): the arriving content, once it was painted at half its opacity, inside the frame.
#include <windows.h>
#include <dwmapi.h>
#include <d2d1_1.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <vector>
#include "chrome.h"
#include "native-ui.h"
#include "downloads.h"

namespace NativeChrome { namespace PopoverMorph {
struct Picture { int width = 0, height = 0; std::vector<UINT32> pixels; explicit operator bool() const { return !pixels.empty(); } };   // BGRA, opaque
// The window that leaves: its frame on screen, and what it shows, without its hairline.
struct Leaving {
    HWND window = nullptr; RECT frame{}; Picture picture;
    RECT way{};                            // all it may still cover on its own way
    std::function<bool(Leaving&)> next;    // it was moving: its next picture now, on screen and in the argument; false once it has landed
};

inline RECT Union(const RECT& a, const RECT& b) { return IsRectEmpty(&a) ? b : IsRectEmpty(&b) ? a : RECT{std::min(a.left, b.left), std::min(a.top, b.top), std::max(a.right, b.right), std::max(a.bottom, b.bottom)}; }
inline bool Inside(const RECT& outer, const RECT& r) { return r.left >= outer.left && r.top >= outer.top && r.right <= outer.right && r.bottom <= outer.bottom; }

class Track {
    Downloads::Lane way_; RECT from_{}; bool reduced_ = false;
public:
    Track() { way_.Snap(1); }
    // Held where it is until Go: the first picture is on screen before the clock starts.
    void Hold(const RECT& from, bool reduced) { from_ = from; reduced_ = reduced; way_.Snap(0); }
    void Go(Motion::Time now) {
        if (reduced_) way_.Set(1, now, Motion::Milliseconds(0), Downloads::Reveal::fade);
        else way_.Set(1, now, Motion::Milliseconds(0), Downloads::DrawerMotion::fold, Downloads::DrawerMotion::foldSpring);
    }
    void Rest() { way_.Snap(1); }
    bool Reduced() const { return reduced_; }
    float At(Motion::Time now) const { return Motion::Clamp(way_.Value(now)); }   // also the arriving content's opacity
    // The frame, `rest` being the arriving window's own place now (it may still change on the way).
    RECT Frame(const RECT& rest, Motion::Time now) const {
        const float t = At(now); if (reduced_ || t >= 1) return rest;
        auto edge = [t](LONG a, LONG b) { return static_cast<LONG>(std::lround(a + (b - a) * t)); };
        return {edge(from_.left, rest.left), edge(from_.top, rest.top), edge(from_.right, rest.right), edge(from_.bottom, rest.bottom)};
    }
};

class Morph {
    Track track_; Picture old_; ID2D1Bitmap *bitmap_ = nullptr, *next_ = nullptr; Picture *taking_ = nullptr, *whole_ = nullptr;   // whole_: tests
    std::function<bool(Leaving&)> ahead_;   // the leaving window's next pictures, until this one takes over
    RECT stage_{}; bool warm_ = false, refuse_ = false, staged_ = false, bottom_ = false; float shown_ = 1;   // stage_: the window; shown_: the arriving content's opacity in the picture on screen
    static void Canvas(ID2D1RenderTarget* target) { const float c = Design::Surface::canvas; target->Clear(D2D1::ColorF(c, c, c, 1)); }   // inside the clip that is pushed
    // The target's own pixels, between BeginDraw and EndDraw. Empty when they cannot be read.
    static Picture Read(Chrome& chrome, RECT r) {
        Picture out; auto* target = chrome.RenderTarget(); if (!target) return out;
        const auto size = target->GetPixelSize(); float dx = 96, dy = 96; target->GetDpi(&dx, &dy);
        r = {std::max(0L, r.left), std::max(0L, r.top), std::min<LONG>(r.right, static_cast<LONG>(size.width)), std::min<LONG>(r.bottom, static_cast<LONG>(size.height))}; if (IsRectEmpty(&r)) return out;
        const D2D1_SIZE_U s = D2D1::SizeU(r.right - r.left, r.bottom - r.top); const D2D1_RECT_U from = D2D1::RectU(r.left, r.top, r.right, r.bottom); const auto format = target->GetPixelFormat();
        ID2D1Bitmap* copy = nullptr; ID2D1DeviceContext* dc = nullptr; ID2D1Bitmap1* cpu = nullptr; D2D1_MAPPED_RECT map{};
        const D2D1_BITMAP_PROPERTIES1 read = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, format, dx, dy);
        if (SUCCEEDED(target->Flush()) && SUCCEEDED(target->CreateBitmap(s, nullptr, 0, D2D1::BitmapProperties(format, dx, dy), &copy)) && SUCCEEDED(copy->CopyFromRenderTarget(nullptr, target, &from)) &&
            SUCCEEDED(target->QueryInterface(__uuidof(ID2D1DeviceContext), reinterpret_cast<void**>(&dc))) && SUCCEEDED(dc->CreateBitmap(s, nullptr, 0, &read, &cpu)) && SUCCEEDED(cpu->CopyFromBitmap(nullptr, copy, nullptr)) && SUCCEEDED(cpu->Map(D2D1_MAP_OPTIONS_READ, &map))) {
            out.width = static_cast<int>(s.width); out.height = static_cast<int>(s.height); out.pixels.resize(static_cast<std::size_t>(s.width) * s.height);
            for (UINT32 y = 0; y < s.height; ++y) std::copy_n(reinterpret_cast<const UINT32*>(map.bits + static_cast<std::size_t>(y) * map.pitch), s.width, out.pixels.begin() + static_cast<std::ptrdiff_t>(y) * s.width);
            for (auto& p : out.pixels) p |= 0xFF000000u;   // the window's own target keeps no alpha
            cpu->Unmap();
        }
        if (cpu) { cpu->Release(); }
        if (dc) { dc->Release(); }
        if (copy) { copy->Release(); }
        return out;
    }
    void Forget() { if (bitmap_) bitmap_->Release(); bitmap_ = nullptr; }
    // The leaving window takes one more step, and this one holds on that picture instead. False when it stands.
    bool Follow() {
        Leaving step; if (!ahead_ || !ahead_(step) || !step.picture || !Inside(stage_, step.frame)) { ahead_ = nullptr; return false; }
        Forget(); old_ = std::move(step.picture); track_.Hold(step.frame, track_.Reduced()); return true;
    }
    static void Veil(HWND window, bool veiled) { SetLayeredWindowAttributes(window, NativeUI::drawerKey, 0, veiled ? LWA_COLORKEY | LWA_ALPHA : LWA_COLORKEY); }
public:
    ~Morph() { Drop(); }
    // The window's target is gone, or goes: the picture is uploaded again if it still shows.
    void Drop() { Forget(); if (next_) next_->Release(); next_ = nullptr; }
    // From the leaving window's frame to `rest`, the arriving one's own place. `bottom`: its fixed edge is the bottom one.
    // Held on the leaving picture until Go. Returns the place of the window that carries it all.
    RECT Hold(Leaving&& from, const RECT& rest, bool bottom, bool reduced) {
        staged_ = true; bottom_ = bottom; shown_ = 0; warm_ = false; Drop(); old_ = std::move(from.picture); track_.Hold(from.frame, reduced);
        return stage_ = Union(Union(track_.Frame(rest, Motion::Now()), from.way), rest);
    }
    // The arriving window, hidden so far, under the one that leaves, veiled until its first picture (the leaving one's,
    // to the pixel) is painted: then Ready, and Go once nothing is left to do.
    void Begin(HWND window, Leaving&& from, const RECT& rest, bool bottom, bool reduced) {
        const HWND leaving = from.window; ahead_ = std::move(from.next); Hold(std::move(from), rest, bottom, reduced);
        NativeUI::ConfigureShadowlessPopup(window, NativeUI::keepRegion); SetWindowRgn(window, nullptr, FALSE);   // the key colour rounds it
        NativeUI::KeyedDrawer(window); Veil(window, true);
        SetWindowPos(window, leaving, stage_.left, stage_.top, stage_.right - stage_.left, stage_.bottom - stage_.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        Follow();
    }
    // Its first picture is painted (`paint`: one more), with all it needs for the next ones: a step or two of the window that
    // still moves, each painted by both, then it is over it, on the same picture. The caller hides the other one at once.
    template <class Paint> void Ready(HWND window, Paint&& paint) {
        warm_ = true; int steps = 0; while (steps < 2 && Follow()) { paint(); DwmFlush(); ++steps; }
        ahead_ = nullptr; if (!steps) DwmFlush();
        Veil(window, false); SetWindowPos(window, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    void Go(Motion::Time now) { warm_ = false; track_.Go(now); }
    // Hidden: an ordinary window again, rounded by its region, for its next opening.
    void End(HWND window, float radius) {
        if (!staged_) return;
        staged_ = false; shown_ = 1; stage_ = {}; ahead_ = nullptr; warm_ = false; track_.Rest(); Drop(); old_ = {};
        SetWindowLongPtrW(window, GWL_EXSTYLE, GetWindowLongPtrW(window, GWL_EXSTYLE) & ~static_cast<LONG_PTR>(WS_EX_LAYERED));
        NativeUI::ConfigureShadowlessPopup(window, radius);
    }
    bool Staged() const { return staged_; }
    bool Due() const { return staged_ && shown_ < 1; }        // a frame is still to be painted (the one that lands included)
    bool Seen() const { return !staged_ || shown_ >= Downloads::Reveal::seenOpacity; }
    // The frame on screen; while it moves, with the place it goes to (the pointer that aims at either is on it).
    RECT Frame(const RECT& rest, Motion::Time now) const { return staged_ ? track_.Frame(rest, now) : rest; }
    RECT Bounds(const RECT& rest, Motion::Time now) const { return Due() ? Union(Frame(rest, now), rest) : rest; }
    // Its place changed while it shows (a row more, another scale): the window still covers it. `settled`: where it goes to.
    // True when the window had to change: it is to be painted at once.
    bool Cover(HWND window, const RECT& rest, const RECT& settled, Motion::Time now, bool again = false) {
        const RECT need = Union(Union(Frame(rest, now), rest), settled);
        if (again) { track_.Rest(); stage_ = {}; }
        if (!IsRectEmpty(&stage_) && Inside(stage_, need)) return false;
        stage_ = again ? Union(rest, settled) : Union(stage_, need);
        SetWindowPos(window, nullptr, stage_.left, stage_.top, stage_.right - stage_.left, stage_.bottom - stage_.top, SWP_NOACTIVATE | SWP_NOZORDER);
        return true;
    }
    // Where the arriving content sits in the window (DIP): its own size, against the fixed edge.
    D2D1_POINT_2F Origin(const RECT& rest, Motion::Time now, float dpi) const {
        if (!staged_) return {0, 0};
        const RECT f = track_.Frame(rest, now); const float k = 96 / dpi;
        return {(f.left - stage_.left) * k, ((bottom_ ? f.bottom - (rest.bottom - rest.top) : f.top) - stage_.top) * k};
    }
    // The pointer at (x, y) of the window (DIP) is on something that shows.
    bool Takes(float x, float y, const RECT& rest, Motion::Time now, float dpi) const {
        if (!staged_) return true;
        const RECT f = track_.Frame(rest, now); const float px = stage_.left + x * dpi / 96, py = stage_.top + y * dpi / 96;
        return Seen() && px >= f.left && px < f.right && py >= f.top && py < f.bottom;
    }
    // One picture of the window, between BeginDraw and EndDraw. content(own, at): the window's own content at `at` (DIP); `own`:
    // with its canvas and its hairline, as it always draws them. Changed or changing, the window draws it there too, then
    // carries that picture to Origin by whole pixels: its lines never round another way than in a window opened as usual.
    // Without that picture (Windows refused it), it is drawn straight at Origin: a line may be a pixel off, never missing.
    template <class Content> void Compose(Chrome& chrome, const RECT& rest, Motion::Time now, float hairline, Content&& content) {
        auto* target = chrome.RenderTarget(); auto* brush = chrome.SolidBrush(); if (!target || !brush) return;
        if (!staged_) {
            if (taking_) { target->SetTransform(D2D1::IdentityMatrix()); Canvas(target); content(false, D2D1::Point2F()); *taking_ = Read(chrome, {0, 0, rest.right - rest.left, rest.bottom - rest.top}); }
            content(true, D2D1::Point2F()); if (whole_) *whole_ = Read(chrome, {0, 0, rest.right - rest.left, rest.bottom - rest.top}); return;
        }
        float dx = 96, dy = 96; target->GetDpi(&dx, &dy); const float k = 96 / dx, t = track_.At(now);
        RECT f = track_.Frame(rest, now); OffsetRect(&f, -stage_.left, -stage_.top); const D2D1_RECT_F frame = D2D1::RectF(f.left * k, f.top * k, f.right * k, f.bottom * k);
        const auto size = target->GetPixelSize(); const int w = rest.right - rest.left, h = rest.bottom - rest.top;
        target->SetTransform(D2D1::IdentityMatrix());
        const bool alone = warm_ && old_ && t <= 0;   // held on the leaving picture, its own content already drawn once: not yet to be seen
        if (!alone) { target->PushAxisAlignedClip(D2D1::RectF(0, 0, w * k, h * k), D2D1_ANTIALIAS_MODE_ALIASED); Canvas(target); content(false, D2D1::Point2F()); target->SetTransform(D2D1::IdentityMatrix()); target->PopAxisAlignedClip(); }
        if (next_) { const auto had = next_->GetPixelSize(); if (had.width != static_cast<UINT32>(w) || had.height != static_cast<UINT32>(h)) { next_->Release(); next_ = nullptr; } }
        if (!next_) target->CreateBitmap(D2D1::SizeU(w, h), nullptr, 0, D2D1::BitmapProperties(target->GetPixelFormat(), dx, dy), &next_);
        const D2D1_RECT_U drawn = D2D1::RectU(0, 0, std::min<UINT32>(w, size.width), std::min<UINT32>(h, size.height));
        const bool carried = !alone && !refuse_ && next_ && SUCCEEDED(target->Flush()) && SUCCEEDED(next_->CopyFromRenderTarget(nullptr, target, &drawn));
        target->PushAxisAlignedClip(frame, D2D1_ANTIALIAS_MODE_ALIASED); Canvas(target);
        const bool mixing = t < 1 && old_;
        if (mixing) {
            if (!bitmap_) target->CreateBitmap(D2D1::SizeU(old_.width, old_.height), old_.pixels.data(), old_.width * 4, D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), dx, dy), &bitmap_);
            const float top = (bottom_ ? f.bottom - old_.height : f.top) * k;
            if (bitmap_) target->DrawBitmap(bitmap_, D2D1::RectF(frame.left, top, frame.left + old_.width * k, top + old_.height * k), 1, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        }
        // Opaque, at its own opacity over the old one: the two never add up nor leave a gap. Beyond its height, its canvas.
        const float newTop = (bottom_ ? f.bottom - h : f.top) * k, newBottom = newTop + h * k;
        if (carried) target->DrawBitmap(next_, D2D1::RectF(frame.left, newTop, frame.left + w * k, newBottom), mixing ? t : 1, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        else if (!alone) {
            if (mixing) { target->PushLayer(D2D1::LayerParameters(frame, nullptr, D2D1_ANTIALIAS_MODE_ALIASED, D2D1::IdentityMatrix(), t), nullptr); chrome.Color(Design::Surface::canvas); target->FillRectangle(frame, brush); }
            content(false, D2D1::Point2F(frame.left, newTop)); target->SetTransform(D2D1::IdentityMatrix());
            if (mixing) target->PopLayer();
        }
        if (carried && mixing && f.bottom - f.top > h) { chrome.Color(Design::Surface::canvas, t); target->FillRectangle(bottom_ ? D2D1::RectF(frame.left, frame.top, frame.right, newTop) : D2D1::RectF(frame.left, newBottom, frame.right, frame.bottom), brush); }
        target->PopAxisAlignedClip();
        if (taking_) *taking_ = Read(chrome, f);
        chrome.Color(1, hairline);
        const float px = k, radius = Downloads::Panel::radius;
        target->DrawRoundedRectangle(D2D1::RoundedRect({frame.left + px / 2, frame.top + px / 2, frame.right - px / 2, frame.bottom - px / 2}, radius, radius), brush, px);
        // Everything outside the frame, cut exactly as a window's region cuts it (NativeUI::ConfigureShadowlessPopup).
        const int d = 2 * NativeUI::ShadowDetail::RadiusPx(radius, static_cast<UINT>(std::lround(dx)));
        HRGN outside = CreateRectRgn(0, 0, static_cast<int>(size.width), static_cast<int>(size.height)), inside = CreateRoundRectRgn(f.left, f.top, f.right + 1, f.bottom + 1, d, d);
        CombineRgn(outside, outside, inside, RGN_DIFF); chrome.KeyOutRegion(outside); DeleteObject(inside); DeleteObject(outside);
        if (whole_) *whole_ = Read(chrome, {0, 0, static_cast<LONG>(size.width), static_cast<LONG>(size.height)});
    }
    // The picture composed at `now` is on screen.
    void Painted(Motion::Time now) { if (!staged_) return; shown_ = track_.At(now); if (shown_ >= 1) { Forget(); old_ = {}; } }
    // The window leaves: `paint` paints it once more, as it is, and its picture is kept. None when it cannot be read: the
    // other window then takes its place at once. While it moves, it can go on doing so (Leaving::next). `place(now)`: its own
    // place; `paint(now)`: one picture of it.
    template <class Place, class Paint> Leaving Leave(HWND window, Place place, Paint paint) {
        auto step = [this, window, place, paint](Leaving& out) { const auto now = Motion::Now(); out.window = window; out.frame = Frame(place(now), now); taking_ = &out.picture; paint(now); taking_ = nullptr; };
        const auto now = Motion::Now(); Leaving out; out.way = Bounds(place(now), now); step(out);
        if (Due()) out.next = [this, step](Leaving& more) { if (!Due()) return false; step(more); return true; };
        return out;
    }
    RECT StageForTest() const { return stage_; }
    void RefuseCopyForTest() { refuse_ = true; }
    float ShownForTest() const { return shown_; }
    template <class Paint> Picture WholeForTest(Paint&& paint) { Picture out; whole_ = &out; paint(); whole_ = nullptr; return out; }
};
}} // namespace NativeChrome::PopoverMorph
