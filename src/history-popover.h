#pragma once
// The small « Historique » window of the toolbar History icon (ticket 252): the four latest pages and « Voir tout », at the
// Downloads popover's place and size (Downloads::Panel), opened at hover by the same rules (src/icon-hover.h) or by a click
// on the icon. Its rows are the full history's (HistoryUI::View::Row), so are what a click, « + » and « x » do: the host's
// hooks are the drawer's. It shows the pages in memory, as the drawer does: no file is read to open it, and what comes meanwhile glides in
// (Changed).
// From the Downloads one (and back) the frame changes from one to the other: src/popover-morph.h.
//  - LatestView: paints one frame from pieces (also used by tests/history).
//  - Popover: window, geometry, motion, pointer, keyboard, tooltips, UI Automation.
#include "history-panel.h"
#include "accessibility.h"
#include "file-drag.h"        // nothing can be dropped on it
#include "popover-morph.h"

namespace NativeChrome {
namespace HistoryUI {
// Hits next to the rows' (RowHit / ActionHit, on the piece's id).
constexpr int LatestViewAllHit = 4, LatestListKey = 5, LatestEmptyKey = 6;

enum class PieceKind { Page, ViewAll, Empty };
// One thing of the window, where it shows now: it glides to its place, unfolds when it comes, folds away when it leaves (the
// Downloads popover's motion: DrawerMotion::fold, 8 DIP tuck, clipped to the room it still takes).
struct Piece {
    PieceKind kind = PieceKind::Page;
    int id = 0;                       // Page: stable for its address while the window is open
    Entry entry; std::wstring when, detail;   // Page: `detail` as drawn, fitted
    Lane top, open;
    bool leaving = false;             // only its picture is left: never hit, focused nor read
    float Top(Motion::Time now) const { return top.Value(now) - (1 - Open(now)) * DrawerMotion::foldTravel; }
    float Open(Motion::Time now) const { return Motion::Clamp(open.Value(now)); }
    bool Moving(Motion::Time now) const { return top.Moving(now) || open.Moving(now); }
    bool Same(const Piece& o) const { return kind == o.kind && id == o.id; }
};
// The settled window for these pages: its pieces' places, and its height.
inline std::vector<Piece> LatestPieces(std::vector<Piece> pages, float* height = nullptr) {
    std::vector<Piece> out; const int rows = static_cast<int>(pages.size());
    auto add = [&](PieceKind kind, float top) { Piece p; p.kind = kind; p.top.Snap(top); p.open.Snap(1); out.push_back(std::move(p)); };
    for (int i = 0; i < rows; ++i) { pages[i].top.Snap(Panel::RowTop(i)); pages[i].open.Snap(1); out.push_back(std::move(pages[i])); }
    if (rows) add(PieceKind::ViewAll, Panel::ViewAllTop(rows)); else add(PieceKind::Empty, Panel::RowTop(0));
    if (height) *height = Panel::Height(rows, rows > 0);
    return out;
}
struct LatestScene {
    Scene rows;                       // reveals, motion, icons, focus and time, as for the drawer's rows
    const std::vector<Piece>* pieces = nullptr;
    float height = Panel::Height(4, true), entrance = 1;
    float originX = 0, originY = 0;   // where the content sits in the window (PopoverMorph)
    bool own = true;                  // its canvas and hairline are painted here; false: by PopoverMorph, around this content
};
class LatestView {
    Chrome& chrome_; View rows_{chrome_};
    void Layer(float opacity) { chrome_.RenderTarget()->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), opacity), nullptr); }
    // « Voir tout »: brightens under the pointer, dims while pressed.
    void ViewAll(float top, const Scene& s) {
        const auto v = rows_.Interaction(s, LatestViewAllHit); const float w = ViewAllWidth();
        const float opacity = (Design::Text::muted + (.78f - Design::Text::muted) * v.hover) * (1 - .25f * v.press);
        chrome_.Text(TR(history_view_all), {Panel::padding, top, Panel::padding + w + 2, top + Panel::line}, Panel::line, opacity, false, false, -.16f);
        if (s.focus == LatestViewAllHit) chrome_.FocusRing(View::R(Panel::ViewAll(top, w)), Design::Radius::inset);
    }
public:
    explicit LatestView(Chrome& chrome) : chrome_(chrome) {}
    void Release() { rows_.Release(); }
    float ViewAllWidth() { return chrome_.TextWidth(TR(history_view_all), Panel::line, false, false, -.16f); }
    void Paint(const LatestScene& scene) {
        auto* target = chrome_.RenderTarget(); auto* brush = chrome_.SolidBrush(); if (!target || !brush || !scene.pieces) return;
        rows_.Prepare();
        const Scene& s = scene.rows; const float c = Design::Surface::canvas, e = Motion::Clamp(scene.entrance);
        if (scene.own) target->Clear(D2D1::ColorF(c, c, c, 1));
        chrome_.keyboardModality = s.keyboard;
        target->SetTransform(D2D1::Matrix3x2F::Translation(scene.originX, scene.originY - (1 - e) * Downloads::Entrance::travel));
        if (e < .999f) Layer(e);
        target->PushAxisAlignedClip(D2D1::RectF(0, Panel::ViewTop(), Panel::width, scene.height - Panel::padding / 2), D2D1_ANTIALIAS_MODE_ALIASED);
        // What leaves is painted over what takes its place, as in the Downloads popover.
        for (const bool leaving : {false, true}) for (const Piece& p : *scene.pieces) {
            const float o = p.Open(s.now), top = p.Top(s.now); if (p.leaving != leaving || o <= .002f) continue;
            const bool folding = o < .998f;
            if (folding) { const float from = p.top.Value(s.now); target->PushAxisAlignedClip(D2D1::RectF(0, from, Panel::width, from + o * pitch), D2D1_ANTIALIAS_MODE_ALIASED); Layer(o); }
            switch (p.kind) {
            case PieceKind::Page: rows_.Row(p.entry, p.detail, top, p.id, s); break;
            case PieceKind::ViewAll: ViewAll(top, s); break;
            case PieceKind::Empty: chrome_.Text(TR(history_empty), {Panel::padding, top, Panel::width - Panel::padding, top + Panel::tile}, Panel::line, Design::Text::muted, false, false, -.16f); break;
            }
            if (folding) { target->PopLayer(); target->PopAxisAlignedClip(); }
        }
        target->PopAxisAlignedClip();
        if (e < .999f) target->PopLayer();
        target->SetTransform(D2D1::IdentityMatrix()); if (!scene.own) return;
        // The hairline, on the region's rounded outline.
        const float px = target->GetSize().width / std::max(1.f, static_cast<float>(target->GetPixelSize().width));
        chrome_.Color(1, DownloadsUI::Popup::border);
        target->DrawRoundedRectangle(D2D1::RoundedRect({px / 2, px / 2, Panel::width - px / 2, scene.height - px / 2}, Panel::radius, Panel::radius), brush, px);
    }
};

class Popover {
public:
    struct Hooks {
        std::function<void(Motion::Time)> schedule;                       // display-paced frames
        std::function<void(const std::wstring&, bool)> open;              // url, new tab
        std::function<void(const std::wstring&)> remove;                  // url: the host updates the history, says it, then calls Changed()
        std::function<void()> viewAll;                                    // the full history
        std::function<void(bool)> closed;                                 // true when closed from the keyboard
        std::function<std::shared_ptr<const FaviconImage>(const std::wstring&)> icon;
        std::function<void(const std::wstring&)> announce;                // screen reader: « Historique vide », after what is being said
    };
private:
    HWND hwnd_ = nullptr, owner_ = nullptr;
    Tooltip::Tools tip_; Chrome chrome_; LatestView view_{chrome_}; Motion::State motion_; Hooks hooks_;
    const AddressBar::History* history_ = nullptr;
    std::vector<Piece> pieces_; std::map<std::wstring, int> ids_; int nextId_ = 0;
    std::map<int, RowReveal> reveals_; Motion::Tween entrance_; Lane height_; Motion::Time paintedAt_{};
    float anchorRight_ = 0, anchorTop_ = 0, anchorLeft_ = -1, anchorBottom_ = 0;
    int hover_ = 0, pressed_ = 0, focus_ = 0, hoverPage_ = -1, tapPage_ = -1;   // pages: a piece's id
    bool keyboard_ = false, visible_ = false, atHover_ = false, tracking_ = false, animatingPainted_ = false, removing_ = false;
    std::int64_t clock_ = 0;   // tests: the time it is (Unix ms), 0 = the real one
    FileDrag::DropsRefused drops_;   // what is let go here goes nowhere
    PopoverMorph::Morph morph_;   // it took the place of another icon's window: the frame changes from one to the other
    Accessibility::Bridge uia_;
    static constexpr UINT InvokeMessage = WM_APP + 61;
    static constexpr UINT_PTR DayTimer = 2;

    float Dpi() const { return static_cast<float>(GetDpiForWindow(hwnd_ ? hwnd_ : owner_)); }
    int Px(float dip) const { return static_cast<int>(std::lround(dip * Dpi() / 96.f)); }
    float Height(Motion::Time now) const { return height_.Value(now); }
    std::int64_t NowMs() const { return clock_ ? clock_ : DownloadsUI::UnixNowMs(); }
    static bool Touched() { return (GetMessageExtraInfo() & 0xFFFFFF00) == 0xFF515700; }   // a mouse message Windows made from a finger or a pen
    const Piece* Page(int id) const { for (const auto& p : pieces_) if (p.kind == PieceKind::Page && p.id == id && !p.leaving) return &p; return nullptr; }
    int PageIndex(int id) const { int i = 0; for (const auto& p : pieces_) if (p.kind == PieceKind::Page && !p.leaving) { if (p.id == id) return i; ++i; } return -1; }
    std::vector<Piece> Pages() {
        std::vector<Piece> out; if (!history_) return out;
        const auto now = NowMs(), offset = DownloadsUI::LocalOffsetMs();
        for (auto& entry : Latest(*history_, static_cast<std::size_t>(Panel::popoverRows))) {
            Piece p; const auto known = ids_.try_emplace(entry.url, nextId_); if (known.second) ++nextId_;
            p.id = known.first->second; p.entry = std::move(entry); p.when = RecentWhen(p.entry.last, now, offset);
            const auto d = Panel::Detail(0);
            p.detail = FitDetail(p.entry.host, p.when, d.right - d.left - .5f, [this](const std::wstring& t) { return chrome_.TextWidth(t, Panel::detailText, false, true, -.14f); });
            out.push_back(std::move(p));
        }
        return out;
    }
    // The pages changed: each piece goes on from where it shows. True when something moves.
    bool Settle(Motion::Time now, bool animate) {
        float height = 0; auto next = LatestPieces(Pages(), &height);
        if (!animate || motion_.ReducedMotion()) { pieces_ = std::move(next); height_.Snap(height); return false; }
        const auto still = Motion::Milliseconds(0);
        for (auto& p : next) {
            const auto was = std::find_if(pieces_.begin(), pieces_.end(), [&](const Piece& o) { return o.Same(p) && !o.leaving; });
            if (was == pieces_.end()) { p.open.Snap(0); p.open.Set(1, now, still, DrawerMotion::fold, DrawerMotion::foldSpring); continue; }
            const float to = p.top.Target(); p.top = was->top; p.open = was->open;
            p.top.Set(to, now, still, DrawerMotion::fold, DrawerMotion::foldSpring);
        }
        for (auto& o : pieces_) {
            if (!o.leaving && std::any_of(next.begin(), next.end(), [&](const Piece& p) { return p.Same(o); })) continue;
            if (!o.leaving) { o.leaving = true; o.top.Snap(o.top.Value(now)); o.open.Set(0, now, still, DrawerMotion::fold, DrawerMotion::foldSpring); }
            if (o.open.Moving(now)) next.push_back(std::move(o));
        }
        pieces_ = std::move(next); height_.Set(height, now, still, DrawerMotion::fold, DrawerMotion::foldSpring);
        return Gliding(now);
    }
    bool Gliding(Motion::Time now) const { return height_.Moving(now) || std::any_of(pieces_.begin(), pieces_.end(), [now](const Piece& p) { return p.Moving(now); }); }
    // The window's own place at a height (screen pixels), and now: what it covers unless it takes another one's place.
    RECT Rest(float height) const {
        const int w = Px(Panel::width), h = Px(height);
        const int x = anchorLeft_ >= 0 ? static_cast<int>(std::lround(anchorLeft_)) : static_cast<int>(std::lround(anchorRight_)) - w;
        const int y = anchorLeft_ >= 0 ? static_cast<int>(std::lround(anchorBottom_)) - h : static_cast<int>(std::lround(anchorTop_));
        return {x, y, x + w, y + h};
    }
    RECT Rest(Motion::Time now) const { if (morph_.Staged()) return Rest(Height(now)); RECT r{}; if (hwnd_) GetWindowRect(hwnd_, &r); return r; }
    D2D1_POINT_2F Origin(Motion::Time now) const { return morph_.Staged() ? morph_.Origin(Rest(now), now, Dpi()) : D2D1_POINT_2F{0, 0}; }
    void Place(Motion::Time now, bool again = false) {
        const RECT r = Rest(Height(now));
        if (morph_.Staged()) { if (morph_.Cover(hwnd_, r, Rest(height_.Target()), now, again)) { PaintNow(now); ValidateRect(hwnd_, nullptr); } } else SetWindowPos(hwnd_, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE);
    }
    // ---- Pointer ---------------------------------------------------------------
    int Hit(float x, float y, int& page) const {
        page = -1; const auto now = Motion::Now();
        if (morph_.Staged()) { const RECT rest = Rest(now); if (!morph_.Takes(x, y, rest, now, Dpi())) return 0; const auto at = morph_.Origin(rest, now, Dpi()); x -= at.x; y -= at.y; }
        auto inside = [&](Design::Box b) { return x >= b.left && x < b.right && y >= b.top && y < b.bottom; };
        if (y < Panel::ViewTop() || y >= Height(now) - Panel::padding / 2) return 0;
        for (const auto& p : pieces_) {
            if (p.leaving || p.Open(now) <= .5f) continue;
            const float top = p.Top(now);
            if (p.kind == PieceKind::ViewAll) { if (inside(Panel::ViewAll(top, const_cast<LatestView&>(view_).ViewAllWidth()))) return LatestViewAllHit; }
            else if (p.kind == PieceKind::Page && inside(Panel::Hover(top))) {
                page = p.id;
                for (int s = 0; s < 2; ++s) if (inside(Panel::ActionBox(top, s))) return ActionHit(p.id, s);
                return RowHit(p.id);
            }
        }
        return 0;
    }
    int HitAt(LPARAM l, int& page) const { const float s = 96.f / Dpi(); return Hit(GET_X_LPARAM(l) * s, GET_Y_LPARAM(l) * s, page); }
    // A press on « + » or « x » counts once the button was seen, as in the Downloads popover: before that it only shows them.
    bool SeenAt(int hit) const {
        if (!IsRowPart(hit) || HitPart(hit) == 0) return true;
        const auto it = reveals_.find(HitIndex(hit)); return it != reveals_.end() && it->second.Seen(HitPart(hit) - 1, paintedAt_, Motion::Now());
    }
    // A row shows its buttons under the pointer or while it holds the keyboard.
    void UpdateReveals(Motion::Time now) {
        const int focused = IsRowPart(focus_) ? HitIndex(focus_) : -1;
        for (const int id : {hoverPage_, focused}) if (id >= 0) reveals_.try_emplace(id);
        for (auto it = reveals_.begin(); it != reveals_.end();) {
            const bool shown = it->first == hoverPage_ || it->first == focused || it->first == tapPage_;
            it->second.Set(shown, now, motion_.ReducedMotion());
            if (!shown && it->second.Idle(now)) it = reveals_.erase(it); else ++it;
        }
    }
    void Interact(int hover, int pressed) {
        hover_ = hover; pressed_ = pressed; const auto now = Motion::Now();
        motion_.SetInteraction(hover_, pressed_ == hover_ ? pressed_ : 0, now);
        UpdateReveals(now); Invalidate(); if (hooks_.schedule) hooks_.schedule(now);
    }
    void Repoint() {
        if (!hwnd_ || !visible_) return;
        POINT p; GetCursorPos(&p); ScreenToClient(hwnd_, &p); RECT client; GetClientRect(hwnd_, &client);
        const float s = 96.f / Dpi(); int page = -1, hit = 0;
        if (PtInRect(&client, p)) hit = Hit(p.x * s, p.y * s, page);
        hoverPage_ = page; Interact(hit, pressed_);
    }
    void ClearPointer() { tapPage_ = -1; if (GetCapture() == hwnd_) ReleaseCapture(); reveals_.clear(); motion_.ClearInteractions(); hoverPage_ = -1; hover_ = pressed_ = 0; tracking_ = false; }
    // ---- Keyboard --------------------------------------------------------------
    // In reading order, a row then its two buttons, as in the Downloads popover.
    std::vector<int> FocusOrder() const {
        std::vector<int> order;
        for (const auto& p : pieces_) {
            if (p.leaving) continue;
            if (p.kind == PieceKind::Page) for (const int hit : {RowHit(p.id), ActionHit(p.id, 0), ActionHit(p.id, 1)}) order.push_back(hit);
            else if (p.kind == PieceKind::ViewAll) order.push_back(LatestViewAllHit);
        }
        return order;
    }
    void SetFocusHit(int hit) { focus_ = hit; Interact(hover_, pressed_); if (hit && uia_.Listening()) uia_.Raise(hit, UIA_AutomationFocusChangedEventId); }
    void Key(WPARAM w) {
        const bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
        if (w == VK_ESCAPE) { Hide(true); return; }
        if (w == VK_TAB || w == VK_DOWN || w == VK_UP) {
            const auto order = FocusOrder(); if (order.empty()) return;
            keyboard_ = true; const bool back = w == VK_UP || (w == VK_TAB && shift); const int n = static_cast<int>(order.size());
            const auto it = std::find(order.begin(), order.end(), focus_);
            const int index = it == order.end() ? (back ? n - 1 : 0) : static_cast<int>(it - order.begin()) + (back ? -1 : 1);
            SetFocusHit(order[(index + n) % n]); return;
        }
        if (IsRowPart(focus_) && (w == VK_RIGHT || w == VK_LEFT)) { keyboard_ = true; SetFocusHit(RowHit(HitIndex(focus_)) + std::clamp(HitPart(focus_) + (w == VK_RIGHT ? 1 : -1), 0, 2)); return; }
        if (IsRowPart(focus_) && w == VK_DELETE) { keyboard_ = true; Activate(ActionHit(HitIndex(focus_), 1), true, false); return; }
        if (focus_ && (w == VK_RETURN || w == VK_SPACE)) { keyboard_ = true; Activate(focus_, true, ctrl || (shift && w == VK_RETURN)); }
    }
    void Activate(int hit, bool keyboard, bool newTab) {
        if (hit == LatestViewAllHit) { if (hooks_.viewAll) hooks_.viewAll(); return; }
        if (!IsRowPart(hit)) return;
        const Piece* page = Page(HitIndex(hit)); if (!page) return;
        const std::wstring url = page->entry.url; const int part = HitPart(hit), index = PageIndex(page->id);
        if (part < 2) { if (hooks_.open) hooks_.open(url, newTab || part == 1); return; }
        if (!hooks_.remove) return;
        removing_ = true; hooks_.remove(url); removing_ = false;
        if (keyboard && visible_) {   // the keyboard stays on the row that took its place
            std::vector<int> rows; for (const auto& p : pieces_) if (p.kind == PieceKind::Page && !p.leaving) rows.push_back(p.id);
            SetFocusHit(rows.empty() ? 0 : RowHit(rows[std::min<std::size_t>(static_cast<std::size_t>(std::max(0, index)), rows.size() - 1)]));
        }
    }
    // The buttons' names, and a title that is cut or runs under the buttons (as a file's name in the Downloads popover).
    void RefreshTips() {
        if (!tip_) return;
        tip_.Clear(); const auto at = Origin(Motion::Now());
        for (const auto& p : pieces_) {
            if (p.kind != PieceKind::Page || p.leaving) continue;
            const float top = p.top.Target();
            auto add = [&](int hit, Design::Box b, const std::wstring& text) { tip_.Add(static_cast<UINT_PTR>(hit), {Px(b.left + at.x), Px(b.top + at.y), Px(b.right + at.x), Px(b.bottom + at.y)}, text); };
            for (int s = 0; s < 2; ++s) add(ActionHit(p.id, s), Panel::ActionBox(top, s), ActionTip(s));
            auto n = Panel::Name(top); n.right = Panel::MaskSolid();
            if (chrome_.TextWidth(p.entry.title, Panel::line, true, false, -.16f) > n.right - n.left) add(RowHit(p.id), n, p.entry.title);
        }
    }
    void PaintNow(Motion::Time now) {
        if (!chrome_.RenderTarget()) chrome_.Resize();
        auto* target = chrome_.RenderTarget(); if (!target) return;
        LatestScene scene; Scene& s = scene.rows; s.reveals = &reveals_; s.motion = &motion_; s.icon = hooks_.icon; s.now = now;
        s.focus = GetFocus() == hwnd_ ? focus_ : 0; s.keyboard = keyboard_;
        scene.pieces = &pieces_; scene.height = Height(now); scene.entrance = entrance_.Value(now);
        target->BeginDraw(); morph_.Compose(chrome_, Rest(now), now, DownloadsUI::Popup::border, [&](bool own, D2D1_POINT_2F at) { scene.own = own; scene.originX = at.x; scene.originY = at.y; view_.Paint(scene); });
        if (target->EndDraw() == D2DERR_RECREATE_TARGET) { morph_.Drop(); view_.Release(); chrome_.RecreateTarget(); } else { paintedAt_ = now; morph_.Painted(now); }
    }
    // At the next local midnight the times read again; looked at every hour at most, for a clock or a time zone that changes.
    void ArmDay() { SetTimer(hwnd_, DayTimer, static_cast<UINT>(std::min<std::int64_t>(3600000, UntilMidnight(NowMs(), DownloadsUI::LocalOffsetMs()) + 50)), nullptr); }
    void Activated() { ShowWindow(hwnd_, SW_SHOW); SetForegroundWindow(hwnd_); SetFocus(hwnd_); }
    bool NoPage() const { return std::none_of(pieces_.begin(), pieces_.end(), [](const Piece& p) { return p.kind == PieceKind::Page && !p.leaving; }); }
    void Open(PopoverMorph::Leaving* from) {
        drops_.Opens(hwnd_);
        motion_.SetReducedMotion(Motion::PreferredReducedMotion());
        focus_ = 0; keyboard_ = false; ClearPointer(); ids_.clear(); nextId_ = 0;
        const auto now = Motion::Now();
        entrance_.Snap(from ? 1.f : 0.f); if (!from) entrance_.Set(1, now, Downloads::Entrance::duration, motion_.ReducedMotion(), Motion::Curve::Icon);
        Settle(now, false); const bool morph = from && from->picture; morph_.End(hwnd_, Panel::radius);
        if (morph) { tip_.Clear(); morph_.Begin(hwnd_, std::move(*from), Rest(Height(now)), anchorLeft_ >= 0, motion_.ReducedMotion()); } else { Place(now); RefreshTips(); }
        visible_ = true;
        // Shown first without activation, painted, then activated (never at hover): never a blank frame.
        if (!morph) SetWindowPos(hwnd_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        PaintNow(now); ValidateRect(hwnd_, nullptr); if (morph) morph_.Ready(hwnd_, [&] { PaintNow(Motion::Now()); ValidateRect(hwnd_, nullptr); });
        if (!atHover_) { Activated(); if (NoPage() && hooks_.announce) hooks_.announce(TR(history_announce_empty)); }
        if (morph) { const auto start = Motion::Now(); morph_.Go(start); if (hooks_.schedule) hooks_.schedule(start); }
        Repoint(); ArmDay();
    }
    static LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
        auto* self = reinterpret_cast<Popover*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (msg == WM_NCCREATE) { self = static_cast<Popover*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams); SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self)); self->hwnd_ = h; }
        { LRESULT border = 0; if (NativeChrome::ResizeBorder::Claim(h, msg, w, l, border)) return border; }
        return self ? self->Handle(h, msg, w, l) : DefWindowProcW(h, msg, w, l);
    }
    LRESULT Handle(HWND h, UINT msg, WPARAM w, LPARAM l) {
        switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(h, &ps); PaintNow(Motion::Now()); EndPaint(h, &ps); return 0; }
        case WM_SIZE: chrome_.Resize(); Invalidate(); return 0;
        case WM_DPICHANGED: if (visible_) { Place(Motion::Now(), true); RefreshTips(); Invalidate(); } return 0;
        case WM_MOUSEACTIVATE: return atHover_ ? MA_NOACTIVATE : MA_ACTIVATE;   // at hover the click keeps it open, at its release
        case WM_ACTIVATE: if (LOWORD(w) == WA_INACTIVE) Hide(false); else atHover_ = false; return 0;
        case WM_SETFOCUS: case WM_KILLFOCUS: Invalidate(); return 0;
        case WM_MOUSEMOVE: {
            if (!tracking_) { TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, h, 0}; TrackMouseEvent(&track); tracking_ = true; }
            int page = -1; const int hit = HitAt(l, page);
            if (page != hoverPage_ || hit != hover_) { hoverPage_ = page; if (page != tapPage_) tapPage_ = -1; Interact(hit, pressed_); }
            return 0; }
        case WM_MOUSELEAVE: tracking_ = false; hoverPage_ = -1; Interact(0, 0); return 0;
        case WM_LBUTTONDOWN: { int page; const int hit = HitAt(l, page); keyboard_ = false;
            if (!SeenAt(hit)) { hoverPage_ = page; tapPage_ = Touched() ? page : -1; Interact(hit, 0); return 0; }   // it shows the buttons, the next one acts
            tapPage_ = -1; if (hit) { SetCapture(h); Interact(hit, hit); } return 0; }
        case WM_LBUTTONUP: { int page; const int hit = HitAt(l, page), was = pressed_;
            if (GetCapture() == h) ReleaseCapture();
            hoverPage_ = page; Interact(hit, 0);
            if (was && was == hit) Activate(hit, false, (w & MK_CONTROL) != 0);
            Stay(); return 0; }
        case WM_MBUTTONUP: { int page; const int hit = HitAt(l, page); if (IsRowPart(hit) && HitPart(hit) == 0) Activate(hit, false, true); return 0; }
        case WM_CAPTURECHANGED: if (pressed_) Interact(hover_, 0); return 0;
        case WM_KEYDOWN: Key(w); return 0;
        case WM_TIMECHANGE: if (visible_) Changed(); return 0;
        case WM_TIMER: if (w == DayTimer) Changed(); return 0;
        case WM_GETOBJECT: { LRESULT result; if (uia_.OnGetObject(h, w, l, result)) return result; break; }
        case InvokeMessage: {   // UIA Invoke (lParam 0) or SetFocus (1): the same paths as Entrée / Tab
            const int hit = static_cast<int>(w); const auto order = FocusOrder();
            if (std::find(order.begin(), order.end(), hit) == order.end()) return 0;
            Stay(); keyboard_ = true; focus_ = hit; Interact(hover_, pressed_);
            if (l == 0) Activate(hit, true, false);
            return 0; }
        case WM_DESTROY: KillTimer(h, DayTimer); drops_.Destroyed(h); return 0;
        }
        return DefWindowProcW(h, msg, w, l);
    }
    void AttachAccessibility() {
        Accessibility::Host host; host.window = hwnd_;
        host.nodes = [this] { return AccessibleNodes(); };
        host.focused = [this]() -> long long { return visible_ && GetFocus() == hwnd_ && keyboard_ ? focus_ : 0; };
        host.invoke = [this](long long key) { PostMessageW(hwnd_, InvokeMessage, static_cast<WPARAM>(key), 0); };
        host.focus = [this](long long key) { PostMessageW(hwnd_, InvokeMessage, static_cast<WPARAM>(key), 1); };
        uia_.Attach(std::move(host));
    }
public:
    ~Popover() { Dispose(); }
    // Recently closed by deactivation: the click that caused it must not reopen it.
    ULONGLONG hiddenAt = 0;
    bool Create(HINSTANCE instance, HWND owner, const std::wstring& root, const AddressBar::History* history, Hooks hooks) {
        owner_ = owner; history_ = history; hooks_ = std::move(hooks); motion_.EnablePolish(); chrome_.SetMotion(&motion_); height_.Snap(Panel::Height(4, true));
        WNDCLASSW wc{}; wc.lpfnWndProc = Proc; wc.hInstance = instance; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = L"LisiereHistory";
        RegisterClassW(&wc);
        CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, TR(history_title), WS_POPUP, 0, 0, Px(Panel::width), Px(Panel::Height(4, true)), owner, nullptr, instance, this);
        if (!hwnd_) return false;
        tip_.Create(instance, hwnd_, root);
        NativeUI::ConfigureShadowlessPopup(hwnd_, Panel::radius);   // the region rounds it; the hairline is painted
        AttachAccessibility();
        return SUCCEEDED(chrome_.Init(hwnd_, root));
    }
    // Release Direct2D/WIC before CoUninitialize; the owner destroys the window.
    void Dispose() { uia_.Detach(); morph_.Drop(); view_.Release(); chrome_.Dispose(); tip_.Dispose(); hwnd_ = nullptr; visible_ = false; }
    HWND Window() const { return hwnd_; }
    bool Visible() const { return visible_; }
    void Invalidate() { if (hwnd_ && visible_) InvalidateRect(hwnd_, nullptr, FALSE); }
    void SetReducedMotion(bool reduced) { motion_.SetReducedMotion(reduced); Invalidate(); }
    // The Downloads popover's two places: under the toolbar on the right (`anchor`, screen), or from the side column (its left
    // and bottom edges). atHover, from: as there.
    void Show(RECT anchor, bool atHover, PopoverMorph::Leaving* from = nullptr) {
        if (!hwnd_) return;
        atHover_ = atHover; anchorRight_ = static_cast<float>(anchor.right); anchorTop_ = anchor.bottom + static_cast<float>(Px(Panel::anchorGap)); anchorLeft_ = -1; Open(from);
    }
    void ShowFrom(float left, float bottom, bool atHover, PopoverMorph::Leaving* from = nullptr) { if (!hwnd_) return; atHover_ = atHover; anchorLeft_ = left; anchorBottom_ = bottom; Open(from); }
    // As the Downloads popover: what it shows and where, for the window that takes its place; its frame on screen.
    PopoverMorph::Leaving Leave() { return morph_.Leave(hwnd_, [this](Motion::Time now) { return Rest(now); }, [this](Motion::Time now) { PaintNow(now); ValidateRect(hwnd_, nullptr); }); }
    Motion::Time PaintedAtForTest() const { return paintedAt_; }
    RECT Bounds() const { const auto now = Motion::Now(); return morph_.Bounds(Rest(now), now); }
    RECT PlaceForTest() const { return Rest(Motion::Now()); }   // where its frame settles, even while it still comes from the other icon's
    // Shown by the hover, and not kept open since (Stay: the icon or the window clicked).
    bool AtHover() const { return visible_ && atHover_; }
    void Stay() { if (!AtHover()) return; atHover_ = false; Activated(); }
    void Hide(bool keyboard) {
        if (!visible_) return;
        visible_ = false; hiddenAt = atHover_ ? 0 : GetTickCount64();   // closed by the hover: no click did it, the next one opens
        atHover_ = false; KillTimer(hwnd_, DayTimer); ClearPointer(); ShowWindow(hwnd_, SW_HIDE); morph_.End(hwnd_, Panel::radius); pieces_.clear();
        if (hooks_.closed) hooks_.closed(keyboard);
    }
    // The history changed (a visit, a title, a removal, midnight).
    void Changed() {
        if (!hwnd_ || !visible_) return;
        const auto now = Motion::Now(); const bool pages = !NoPage();
        const bool moving = Settle(now, true);
        const auto order = FocusOrder(); if (focus_ && std::find(order.begin(), order.end(), focus_) == order.end()) focus_ = 0;
        RECT r; GetWindowRect(hwnd_, &r); if (morph_.Staged() || r.bottom - r.top != Px(Height(now))) Place(now);
        RefreshTips(); Repoint(); ArmDay(); if (moving && hooks_.schedule) hooks_.schedule(now);
        if ((!atHover_ || removing_) && pages && NoPage() && hooks_.announce) hooks_.announce(TR(history_announce_empty));
    }
    Motion::Wake NextWake(Motion::Time now) const {
        if (!visible_) return {};
        auto wake = Motion::Earlier(motion_.NextWake(now), entrance_.Moving(now) || Gliding(now) || morph_.Due() ? Motion::Frame() : Motion::Wake{});
        for (const auto& r : reveals_) wake = Motion::Earlier(wake, r.second.NextWake(now));
        return wake;
    }
    // Display-paced frame from the host clock; also paints the frame after motion ends.
    void Frame(Motion::Time now) {
        if (!hwnd_ || !visible_) return;
        pieces_.erase(std::remove_if(pieces_.begin(), pieces_.end(), [now](const Piece& p) { return p.leaving && !p.open.Moving(now); }), pieces_.end());
        const bool moving = NextWake(now).delay.has_value();
        if (moving || animatingPainted_) Invalidate();
        if (!moving && animatingPainted_) Repoint();   // the row now under a still pointer
        animatingPainted_ = moving;
        if (!moving) for (auto it = reveals_.begin(); it != reveals_.end();) { if (!it->second.Shown() && it->second.Idle(now)) it = reveals_.erase(it); else ++it; }
        if (morph_.Staged()) {   // the window stays still: a step is one present. What comes to show answers the pointer, resting or not
            if (!morph_.Due()) return;
            const bool seen = morph_.Seen(); PaintNow(now); ValidateRect(hwnd_, nullptr);
            if (!morph_.Due()) RefreshTips();
            if (!morph_.Due() || seen != morph_.Seen()) Repoint();
            return;
        }
        // The height glides: the window resized and its picture presented at once, never a bare strip.
        RECT r; GetWindowRect(hwnd_, &r);
        if (r.bottom - r.top != Px(Height(now))) { Place(now); PaintNow(now); ValidateRect(hwnd_, nullptr); }
    }
    // The accessible tree (screen pixels), in reading order.
    std::vector<Accessibility::Node> AccessibleNodes() const {
        std::vector<Accessibility::Node> out; if (!hwnd_) return out;
        RECT w{}; GetWindowRect(hwnd_, &w); const float k = Dpi() / 96.f; const auto at = Origin(Motion::Now());
        auto screen = [&](Design::Box b) { return RECT{w.left + static_cast<LONG>((b.left + at.x) * k), w.top + static_cast<LONG>((b.top + at.y) * k), w.left + static_cast<LONG>((b.right + at.x) * k), w.top + static_cast<LONG>((b.bottom + at.y) * k)}; };
        const int count = static_cast<int>(std::count_if(pieces_.begin(), pieces_.end(), [](const Piece& p) { return p.kind == PieceKind::Page && !p.leaving; })); int position = 0;
        Accessibility::Node list; list.key = LatestListKey; list.role = Accessibility::Role::List; list.name = TR(history_title); list.automationId = L"HistoryList"; list.focusable = false; list.bounds = Bounds(); out.push_back(list);
        for (const auto& p : pieces_) {
            if (p.leaving) continue;
            const float top = p.top.Target(); Accessibility::Node n;
            if (p.kind == PieceKind::Page) {
                n.key = RowHit(p.id); n.parent = LatestListKey; n.role = Accessibility::Role::ListItem; n.name = p.entry.title;
                n.status = p.when.empty() ? p.entry.host : p.entry.host + L" \u00b7 " + p.when;   // the whole site, though the row may cut it
                n.automationId = L"HistoryItem"; n.position = ++position; n.count = count; n.bounds = screen(Panel::Hover(top)); out.push_back(n);
                for (int s = 0; s < 2; ++s) { Accessibility::Node b; b.key = ActionHit(p.id, s); b.parent = n.key; b.name = ActionTip(s); b.help = p.entry.title; b.automationId = s == 0 ? L"HistoryOpenNewTab" : L"HistoryRemove"; b.bounds = screen(Panel::ActionBox(top, s)); out.push_back(b); }
            } else if (p.kind == PieceKind::ViewAll) {
                n.key = LatestViewAllHit; n.name = TR(history_view_all); n.automationId = L"HistoryViewAll"; n.bounds = screen(Panel::ViewAll(top, const_cast<LatestView&>(view_).ViewAllWidth())); out.push_back(n);
            } else {
                n.key = LatestEmptyKey; n.role = Accessibility::Role::Text; n.name = TR(history_empty); n.automationId = L"HistoryEmpty"; n.focusable = false; n.bounds = screen({Panel::padding, top, Panel::width - Panel::padding, top + Panel::tile}); out.push_back(n);
            }
        }
        return out;
    }
    // ---- Tests -----------------------------------------------------------------
    // Shown far off screen without activation, settled.
    void ShowForTest(bool atHover = false) {
        if (!hwnd_) return;
        visible_ = true; atHover_ = atHover; anchorLeft_ = -1; anchorRight_ = -12000; anchorTop_ = -12000; entrance_.Snap(1); ids_.clear(); nextId_ = 0;
        Settle(Motion::Now(), false); Place(Motion::Now()); ShowWindow(hwnd_, SW_SHOWNOACTIVATE); chrome_.Resize(); RefreshTips();
    }
    void ClockForTest(std::int64_t unixMs) { clock_ = unixMs; }
    void KeyForTest(WPARAM key) { Key(key); }
    void PaintForTest(Motion::Time now) { PaintNow(now); }
    const std::vector<Piece>& PiecesForTest() const { return pieces_; }
    std::vector<int> FocusOrderForTest() const { return FocusOrder(); }
    int FocusForTest() const { return focus_; }
    float HeightForTest(Motion::Time now) const { return Height(now); }
    const PopoverMorph::Morph& MorphForTest() const { return morph_; }
    PopoverMorph::Picture PictureForTest(Motion::Time now) { return morph_.WholeForTest([&] { PaintNow(now); }); }
    int HitForTest(float x, float y) const { int page = -1; return Hit(x, y, page); }
    RECT FrameForTest(Motion::Time now) const { return morph_.Frame(Rest(now), now); }
    const Tooltip::Tools& TipsForTest() const { return tip_; }
    static constexpr UINT InvokeMessageForTest() { return InvokeMessage; }
};
} // namespace HistoryUI
} // namespace NativeChrome
