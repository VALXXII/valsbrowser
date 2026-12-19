#pragma once
#include "i18n.h"
// A7 + C8 + C9 · Toasts contextuels (Paper « Browser Design », p-D-0).
//   A7 « Toast — limite atteinte » FD6-0 (+ états FGV/FH8/FHK/FHW-0): card layout, 269 DIP.
//   C8 « Toasts · 360 px » FLE-0 (réussite FLK, échec FLY, en cours FMD, bref FMS, focus FN7-0)
//   C9 « Zone toasts — 14 px bas-gauche » GCG-0: anchored 14 DIP from the page's bottom-left.
// One toast at a time: Show() replaces the previous one (its callback gets `false`). Non-
// activating: showing never steals focus; main may move keyboard focus here with Focus() (F6).
// The callback runs exactly once: true when the action button was used, false for ✕, Échap,
// time-out, replacement, Hide(), Dispose() or the owner going away.
//
// Paper values (get_jsx / get_computed_styles):
//   Card (A7): width 269, #171717, border 1 px #FFFFFF0D, radius 10, padding 16, gap 16
//     header: info glyph 16 @50 %, gap 6, title 16/20 medium -0.01em #FFFFFFE6
//     body 16/20 regular +0.01em #FFFFFFB3 ; button full width h 32 radius 6 #292929,
//     14/18 medium -0.01em #FFFFFFCC (hover #333333 + white text, focus inset #FFFFFF80 + white)
//   Status (C8): width 360, #292929, border 1 px #FFFFFF0D, radius 10, padding 8 / 12 left / 8
//     right, gap 10; glyph 16 (réussite check-circle #7D98FF, échec warning-circle #FF7B6E,
//     en cours ring 1.5 #FFFFFF26 + white arc); title 14/20 medium #FFFFFFE6, detail 14/20
//     #FFFFFF80 one line; action h 32 padding 10 radius 6 #FFFFFF14 14 medium #FFFFFFE6;
//     close 24x24 radius 3, glyph 14 #FFFFFF80, hover #333333; focus inset 1 px #FFFFFF80
//   Brief (C8 « Lien copié »): fit width, h 40, padding 8 / 12 / 16, gap 10, glyph #FFFFFFB3,
//     text 14/20 regular #FFFFFFE6
//   Long error (Designer 17/12, QA Adresse 4 / 17): a reason that does not fit its line at 360
//     widens the toast up to 420 (never past the page less 2 x 14); beyond, the reason wraps under
//     the title (14/20 #FFFFFF80, 3 lines at most, then « … » with the whole text as tooltip), the
//     icon (top 11) and ✕ (top 7) stay on the title's line, text from icon + 10 to ✕ - 10, the
//     action under the text, right on the lane's edge, 8 above and 8 below; height
//     2 + 8 + 20 + 20 x lines + 8 (+ 8 + 32). It never closes by itself.
//   Content change while shown (Fenêtres 12): the frame follows the new size on
//     DrawerMotion::foldSpring from the size on screen, bottom-left fixed; the old content fades
//     out in 100 ms, the new one (laid out at its final size, cut by the frame) appears over the
//     spring's last 75 %; same size or reduced motion: 100 ms cross-fade.
//   Timing: brief 3 s, success 6 s (A7 6 s), failure and in-progress stay; hover/focus pause the
//   timer. Entry: status 8 DIP slide + 160 ms fade (C8 FVX-0), card 12 DIP + 240 ms like the
//   update toast (A7 FIS-0); exit 150 ms fade; reduced motion: 100 ms fades only.
#include <windows.h>
#include <windowsx.h>
#include <functional>
#include <string>
#include <string_view>
#include <vector>
#include "tooltip.h"

namespace NativeChrome {
namespace ContextToast {
enum class Kind { Status, Card, Brief };
enum class Icon { None, Info, Success, Error, Progress, Link, Trash };   // Trash: a removal (Adresse 17), the bookmarks' glyph at 50 %
struct Spec {
    std::wstring automationId, message, detail, action; // message = title (Card/Status) or text (Brief)
    std::wstring help;                                   // the whole sentence when `detail` is short: read by screen readers, the text's tooltip
    std::wstring subject;                                // stack (src/toast-stack.h): cards of one subject replace each other (« Réessayer » → « Impression en cours… »)
    Icon icon = Icon::None; bool error = false;          // error: announced as an alert
    int durationMs = 4000;                               // 0 = stays until acted on
    Kind kind = Kind::Status; bool closable = true;      // ✕ (Status only)
    float progress = -1;                                 // Icon::Progress: 0..1
    std::wstring closeName;                              // the ✕'s name when closing means more than « Fermer » (empty: « Fermer »)
    // Profiles (Paper p-I-0 P04 Y8Y-0 / Y9A-0): 320 wide, radius 16; header check-circle at 50 % + title;
    // `inlineAction`: the detail and the action share one row (« Effacement définitif dans 7 s. » | Annuler),
    // else the body wraps and the action sits right-aligned under it at its own width.
    bool profileCard = false, inlineAction = false;
    // Adresse 17 (Designer 17/12): `line`, a Status of one line at its text's width, 40 high (the brief toast's height), the C8
    // button 4 from the top and bottom; `wrap`, a reason too long for its line wraps like a failure's (an information).
    bool line = false, wrap = false;
    bool silent = false;                                 // its owner announces it (once, in its own words): no Notify
    // QA Fenêtres 17 (« Document non ouvert »): the C8 ✕ on a card, 14 from its top and 12 from its right, on the title's
    // line; `tip`: a tooltip only (the raw detail), over the card's text or on focus, never read nor drawn.
    bool cardClose = false; std::wstring tip;
};
namespace Layout {
inline constexpr float inset = 14, radius = 10, statusWidth = 360, cardWidth = 269;
inline constexpr float cardPad = 16, cardGap = 16, headerGap = 6, cardButton = 32, buttonRadius = 6;
inline constexpr float padY = 8, padLeft = 12, padRight = 8, briefRight = 16, gap = 10, action = 32, actionPad = 10, close = 24, closeRadius = 3, closeGlyph = 14;
inline constexpr float cardCloseTop = 14, cardCloseRight = 12;
inline constexpr float longWidth = 420, narrowest = 160; inline constexpr int maxLines = 3;
inline constexpr float lineHeight = 40, lineText = 420;   // Adresse 17: the one-line toast, its text at most 420 (then « … » and the tooltip)
inline constexpr float statusRise = 8, cardRise = 12, statusEnterMs = 160, cardEnterMs = 240, exitMs = 150, reducedMs = 100;
inline constexpr float border = 0x0D / 255.f;
}
// Presets (Paper copy).
inline Spec TabLimitSpec(int limit) {
    Spec s; s.kind = Kind::Card; s.automationId = L"TabLimitToast"; s.icon = Icon::Info; s.durationMs = 6000;
    s.message = TRP(a11y_open_tabs, limit);
    s.detail = TR(toast_tab_limit_detail);
    s.action = TR(toast_new_window); return s;
}
inline Spec PartialRestoreSpec(int notOpened, int limit) {
    Spec s = TabLimitSpec(limit); s.automationId = L"TabLimitRestoreToast";
    s.message = TRP(toast_tabs_not_opened, notOpened);
    s.detail = TRF(toast_restore_limit_detail, std::to_wstring(limit));
    s.action = TR(toast_open_in_new_window); return s;
}
inline Spec PageSavedSpec(const std::wstring& fileName) { Spec s; s.automationId = L"PageSavedToast"; s.subject = L"page-save"; s.icon = Icon::Success; s.message = TR(toast_page_saved); s.detail = fileName; s.action = TR(toast_show); s.durationMs = 6000; return s; }
inline Spec SaveFailedSpec(const std::wstring& reason) { Spec s; s.automationId = L"PageSaveFailedToast"; s.subject = L"page-save"; s.icon = Icon::Error; s.error = true; s.message = TR(toast_save_failed); s.detail = reason; s.action = TR(downloads_action_retry); s.durationMs = 0; return s; }
inline Spec SavingSpec(float progress, const std::wstring& what = TR(toast_complete_page)) {
    Spec s; s.automationId = L"PageSavingToast"; s.subject = L"page-save"; s.icon = Icon::Progress; s.progress = progress; s.message = TR(toast_saving_page);
    s.detail = what + L" · " + I18n::Percent(static_cast<int>(std::lround(std::clamp(progress, 0.f, 1.f) * 100))); s.action = TR(common_cancel); s.durationMs = 0; s.closable = false; return s;
}
inline Spec BriefSpec(const std::wstring& text, Icon icon = Icon::None) { Spec s; s.kind = Kind::Brief; s.automationId = L"BriefToast"; s.message = text; s.icon = icon; s.durationMs = 3000; s.closable = false; return s; }

// Before « … »: no space and no punctuation (« instant.… » reads « instant… »).
inline std::wstring Ellipsis(std::wstring t) { while (!t.empty() && std::wstring_view(L" \u00A0\u202F.,;:!?").find(t.back()) != std::wstring_view::npos) t.pop_back(); return t + L"\u2026"; }
class Toast {
public:
    enum Hit { None = 0, ActionHit = 1, CloseHit = 2 };
private:
    HWND hwnd_ = nullptr, owner_ = nullptr, restore_ = nullptr; Chrome chrome_; Chrome* surface_ = &chrome_; Motion::State motion_; PopupKit::Pump pump_; PopupKit::GlyphCache glyphs_; Accessibility::Bridge uia_;
    Spec spec_; std::function<void(bool)> done_; RECT page_{}; float bottomReserve_ = 0;
    bool visible_ = false, leaving_ = false, reduced_ = false, hovered_ = false, keyboard_ = false, helpTip_ = false;
    int tipKind_ = 0;                                    // the tooltip up: 0 none, 1 the text lane, 2 the ✕ (closeName)
    RECT tipAbove_{};                                    // the ✕'s tooltip: the card on screen, to go above it (TipAbove)
    POINT cursorForTest_{}; bool cursorSet_ = false;     // tests: the pointer in the window (client px) instead of the real one
    int hover_ = 0, pressed_ = 0, focus_ = 0; Motion::Time phase_{}; float width_ = 0, height_ = 0;
    ULONGLONG remaining_ = 0, resumed_ = 0; Motion::Time deadline_{}; bool timing_ = false;
    // Long error: the reason under the title (wide_), `lines_` lines, `shown_` = the reason as drawn (cut with « … »).
    // long_: wider than 360 or wrapped (never closes by itself); titleCut_: the title ends in « … » (its whole text: tooltip).
    bool wide_ = false, cut_ = false, long_ = false, titleCut_ = false; int lines_ = 1; std::wstring shown_;
    // Fenêtres 12: the content before the change and the frame on screen (frameW_ x frameH_ while morphing_).
    // The contents leaving: each fades out from the opacity it had on screen when the change began (`start`), over 100 ms.
    struct Look { Spec spec; float width = 0, height = 0; bool wide = false, cut = false, longer = false, titleCut = false; int lines = 1; std::wstring shown; };
    struct Fading { Look look; float start = 1; };
    std::vector<Fading> fades_; bool morphing_ = false, crossfade_ = false; float fromW_ = 0, fromH_ = 0, frameW_ = 0, frameH_ = 0; Motion::Time morphAt_{};
    // Stack (Fenêtres 5, src/toast-stack.h): the card sits Lift() DIP above its rest: what is under it, live (below_), plus
    // a glide on DrawerMotion::foldSpring from where it was when the stack changed (glideFrom_ at glideAt_).
    std::function<float()> below_; std::function<bool()> follow_; float glideFrom_ = 0; Motion::Time glideAt_{}; bool gliding_ = false;
    float Lift(Motion::Time now) const {
        const float base = below_ ? below_() : 0;
        if (!gliding_) return base;
        const float e = Elapsed(now, glideAt_);
        return e >= static_cast<float>(Downloads::DrawerMotion::fold.count()) ? base : base + glideFrom_ * (1 - MorphSpring(e));
    }
    Motion::Time clock_{};   // tests: a fixed clock for the change's start
    Motion::Time Clock() const { return clock_ == Motion::Time{} ? Motion::Now() : clock_; }
    Look Copy() const { return {spec_, width_, height_, wide_, cut_, long_, titleCut_, lines_, shown_}; }
    Look Take() { Look l{std::move(spec_), width_, height_, wide_, cut_, long_, titleCut_, lines_, std::move(shown_)}; return l; }
    void Put(Look&& l) { spec_ = std::move(l.spec); width_ = l.width; height_ = l.height; wide_ = l.wide; cut_ = l.cut; long_ = l.longer; titleCut_ = l.titleCut; lines_ = l.lines; shown_ = std::move(l.shown); }
    float FrameW() const { return morphing_ ? frameW_ : width_; }
    float FrameH() const { return morphing_ ? frameH_ : height_; }
    float PageWidthDip() const { return page_.right > page_.left ? (page_.right - page_.left) * 96.f / PopupKit::Dpi(owner_) : 1e6f; }
    // The longest start of `text` that, with « … », keeps to maxLines lines of `width` (never between a surrogate pair).
    std::wstring Cut(const std::wstring& text, float width) {
        size_t lo = 0, hi = text.size();
        auto at = [&](size_t n) { while (n > 0 && n < text.size() && IS_LOW_SURROGATE(text[n])) --n; return Ellipsis(text.substr(0, n)); };
        while (lo < hi) { const size_t mid = (lo + hi + 1) / 2; if (PopupKit::Measure(chrome_, at(mid), width, {14, 20}, true).lines <= Layout::maxLines) lo = mid; else hi = mid - 1; }
        return at(lo);
    }

    int Px(float dip) const { return PopupKit::Px(owner_, dip); }
    bool Stays() const { return long_ && spec_.error; }   // a long failure never closes by itself; a long information keeps its time
    bool HasAction() const { return !spec_.action.empty() && spec_.kind != Kind::Brief; }
    bool HasClose() const { return (spec_.kind == Kind::Status || (spec_.kind == Kind::Card && spec_.cardClose && !spec_.profileCard)) && spec_.closable; }
    PopupKit::Type Title() const { return spec_.kind == Kind::Card ? PopupKit::Type{16, 20, -.16f, true} : PopupKit::Type{14, 20, 0, spec_.kind == Kind::Status}; }
    float ActionWidth() { return std::ceil(PopupKit::Measure(chrome_, spec_.action, 8192, {14, 20, 0, true}, false).width) + 2 * Layout::actionPad; }
    float BodyHeight() { return PopupKit::Measure(chrome_, spec_.detail, Layout::cardWidth - 2 - 2 * Layout::cardPad, {16, 20, .16f}, true).height; }
    // P04 profile card geometry.
    static constexpr float profileWidth = 320, profileRadius = 16;
    float Radius() const { return spec_.profileCard ? profileRadius : Layout::radius; }
    float ProfileBodyHeight() { return PopupKit::Measure(chrome_, spec_.detail, profileWidth - 2 - 2 * Layout::cardPad, {14, 20}, true).height; }
    float ProfileActionWidth() { return std::max(64.f, std::ceil(PopupKit::Measure(chrome_, spec_.action, 8192, {14, 18, -.14f, true}, false).width) + 24); }
    void Measure() {
        using namespace Layout;
        wide_ = cut_ = long_ = titleCut_ = false; lines_ = 1; shown_ = spec_.detail;
        if (spec_.profileCard) {
            width_ = profileWidth; const float head = 2 + 2 * cardPad + 20;
            if (spec_.inlineAction) { height_ = head + cardGap + cardButton; return; }
            height_ = head + (spec_.detail.empty() ? 0 : cardGap + ProfileBodyHeight()) + (HasAction() ? cardGap + cardButton : 0); return;
        }
        if (spec_.kind == Kind::Card) { width_ = cardWidth; height_ = 2 + 2 * cardPad + 20 + (spec_.detail.empty() ? 0 : cardGap + BodyHeight()) + (HasAction() ? cardGap + cardButton : 0); return; }
        if (spec_.kind == Kind::Brief) { width_ = std::ceil(2 + padLeft + (spec_.icon != Icon::None ? 16 + gap : 0) + PopupKit::Measure(chrome_, spec_.message, 8192, Title(), false).width + briefRight); height_ = 40; return; }
        if (spec_.line && spec_.detail.empty()) {
            const float titleW = std::ceil(PopupKit::Measure(chrome_, spec_.message, 8192, Title(), false).width);
            const float rest = 2 + padLeft + (spec_.icon != Icon::None ? 16 + gap : 0) + (HasAction() ? gap + ActionWidth() : 0) + (HasClose() ? gap + close : 0) + padRight;
            const float most = std::max(narrowest, std::floor(PageWidthDip() - 2 * inset));
            width_ = std::min(most, std::ceil(rest + std::min(titleW, lineText))); height_ = lineHeight;
            const auto l = StatusLane(); titleCut_ = titleW > l.right - l.left + .5f; return;
        }
        width_ = statusWidth; height_ = 2 + 2 * padY + std::max(spec_.detail.empty() ? 20.f : 40.f, HasAction() ? action : 24.f);
        const float titleW = PopupKit::Measure(chrome_, spec_.message, 8192, Title(), false).width;
        auto titleFits = [&] { const auto l = StatusLane(); titleCut_ = titleW > l.right - l.left; };
        if (!(spec_.error || spec_.wrap) || spec_.detail.empty()) { titleFits(); return; }   // not an error, or one line: as always
        const auto one = StatusLane(); const float lane = one.right - one.left;
        const float need = std::max(titleW, PopupKit::Measure(chrome_, spec_.detail, 8192, {14, 20}, false).width);
        if (need <= lane) return;                                        // fits its line at 360
        long_ = true;
        const float most = std::max(narrowest, std::floor(std::min(longWidth, PageWidthDip() - 2 * inset)));
        if (statusWidth + need - lane <= most) { width_ = std::ceil(statusWidth + need - lane); titleFits(); return; }   // one line, wider
        wide_ = true; width_ = most;
        const auto l = StatusLane(); const float w = l.right - l.left;
        const int all = std::max(1, PopupKit::Measure(chrome_, spec_.detail, w, {14, 20}, true).lines);
        lines_ = std::min(all, maxLines); cut_ = all > maxLines; if (cut_) shown_ = Cut(spec_.detail, w);
        height_ = 2 + padY + 20 + 20.f * lines_ + padY + (HasAction() ? padY + action : 0);
        titleFits();
    }
    D2D1_RECT_F ActionBox() {
        using namespace Layout;
        if (!HasAction()) return {};
        if (spec_.profileCard) { const float y = height_ - 1 - cardPad - cardButton, r = width_ - 1 - cardPad; return {r - ProfileActionWidth(), y, r, y + cardButton}; }
        if (spec_.kind == Kind::Card) { const float y = height_ - 1 - cardPad - cardButton; return {1 + cardPad, y, width_ - 1 - cardPad, y + cardButton}; }
        if (wide_) { const float left = StatusLane().left, y = 1 + padY + 20 + 20.f * lines_ + padY; return {left, y, left + ActionWidth(), y + action}; }   // under the text, aligned on it (Adresse 4 / 17)
        const float right = width_ - 1 - padRight - (HasClose() ? close + gap : 0), cy = height_ / 2;
        return {right - ActionWidth(), cy - action / 2, right, cy + action / 2};
    }
    // Status toast: the message / detail lane, after the icon, before the action (or ✕), one line each.
    // Long error: from the icon + 10 to the ✕ - 10, the title's line and the reason's lines.
    D2D1_RECT_F StatusLane() {
        using namespace Layout; const float x = 1 + padLeft + (spec_.icon != Icon::None ? 16 + gap : 0);
        if (wide_) return {x, 1 + padY, HasClose() ? CloseBox().left - gap : width_ - 1 - padRight, 1 + padY + 20 + 20.f * lines_};
        const float right = (HasAction() ? ActionBox().left : HasClose() ? CloseBox().left : width_ - 1 - padRight) - (HasAction() || HasClose() ? gap : 0);
        return {x, 0, right, height_};
    }
    D2D1_RECT_F CloseBox() const {
        if (!HasClose()) return {};
        if (spec_.kind == Kind::Card) { const float r = width_ - 1 - Layout::cardCloseRight, y = 1 + Layout::cardCloseTop; return {r - Layout::close, y, r, y + Layout::close}; }
        const float r = width_ - 1 - Layout::padRight, cy = wide_ ? 1 + Layout::padY + 10 : height_ / 2; return {r - Layout::close, cy - Layout::close / 2, r, cy + Layout::close / 2};
    }
    // The card's title and body (QA Fenêtres 17): where `tip` shows.
    D2D1_RECT_F CardText() { const float y = 1 + Layout::cardPad; return {1 + Layout::cardPad, y, width_ - 1 - Layout::cardPad, y + 20 + (spec_.detail.empty() ? 0 : Layout::cardGap + BodyHeight())}; }
    // The pointer at (x, y) shows the text's tooltip: anywhere off the buttons on a status toast, over the text on a card.
    bool OnText(float x, float y) { return spec_.kind != Kind::Card || PopupKit::Contains(CardText(), x, y); }
    // While the content changes (Fenêtres 12), a button takes a press only once the arriving content is the one the person
    // sees (its opacity at least `pressFrom`) and the button, where it is drawn now, is inside the frame on screen. Before
    // that a press was aimed at the old content: it never triggers the new content's action. Mouse, keyboard and the
    // screen reader's press alike.
    static constexpr float pressFrom = .5f;
    bool Takes(int hit, Motion::Time now) {
        if (hit == ActionHit ? !HasAction() : hit == CloseHit ? !HasClose() : true) return false;
        if (!morphing_) return true;
        if (FadeIn(now) < pressFrom) return false;
        const auto b = hit == ActionHit ? ActionBox() : CloseBox();
        return b.left >= -.01f && b.top >= -.01f && b.right <= FrameW() + .01f && b.bottom <= FrameH() + .01f;
    }
    int HitAt(float x, float y, Motion::Time now) {
        if (HasAction() && PopupKit::Contains(ActionBox(), x, y)) return Takes(ActionHit, now) ? ActionHit : None;
        if (HasClose() && PopupKit::Contains(CloseBox(), x, y)) return Takes(CloseHit, now) ? CloseHit : None;
        return None;
    }
    int HitAt(float x, float y) { return HitAt(x, y, Clock()); }
    // A press begun on the content that is going (its size, title, icon or kind change): dropped, capture released, so
    // it never completes on the new one. A progress update alone keeps it.
    void DropPress() { pressed_ = 0; hover_ = 0; if (hwnd_ && GetCapture() == hwnd_) ReleaseCapture(); motion_.SetInteraction(0, 0, Motion::Now()); }
    // The pointer resting on the toast while its content changes: the button under it lights up as soon as it takes a
    // press, and when the change ends, without waiting for the pointer to move.
    void RefreshHover(Motion::Time now) {
        if (!hovered_ || !hwnd_) return;
        POINT p = cursorForTest_;
        if (!cursorSet_) { if (!GetCursorPos(&p)) return; ScreenToClient(hwnd_, &p); }
        const float s = 96.f / PopupKit::Dpi(hwnd_); const int hit = HitAt(p.x * s, p.y * s, now);
        if (hit != hover_) { hover_ = hit; motion_.SetInteraction(hover_, pressed_ == hover_ ? pressed_ : 0, Motion::Now()); HelpTip(!hit && OnText(p.x * s, p.y * s)); }
    }
    void DrawIcon(D2D1_RECT_F box) {
        Chrome& chrome_ = *surface_;
        switch (spec_.icon) {
        case Icon::Info: glyphs_.Draw(chrome_, PopupKit::Glyphs::info, box, 16, PopupKit::White(.5f)); break;
        case Icon::Success: { const auto k = Design::Accent::Ink(); glyphs_.Draw(chrome_, PopupKit::Glyphs::checkCircle, box, 16, D2D1::ColorF(k.r, k.g, k.b, 1)); break; }   // the window's profile ink (was the legacy #7D98FF)
        case Icon::Error: glyphs_.Draw(chrome_, PopupKit::Glyphs::warningCircle, box, 16, PopupKit::Danger()); break;
        case Icon::Link: glyphs_.Draw(chrome_, PopupKit::Glyphs::link, box, 16, PopupKit::White(0xB3 / 255.f)); break;
        case Icon::Trash: chrome_.Icon(L"trash", box, 16, 1); break;   // as the bookmarks' toast drew it (white 50 %)
        case Icon::Progress: {
            auto* t = chrome_.RenderTarget(); auto* b = chrome_.SolidBrush(); const float cx = (box.left + box.right) / 2, cy = (box.top + box.bottom) / 2, r = 6.25f;
            b->SetColor(PopupKit::White(0x26 / 255.f)); t->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), b, 1.5f);
            const float p = std::clamp(spec_.progress < 0 ? .25f : spec_.progress, 0.f, 1.f); if (p <= 0) break;
            ID2D1PathGeometry* g = nullptr; if (FAILED(chrome_.Factory()->CreatePathGeometry(&g))) break; ID2D1GeometrySink* s = nullptr;
            if (SUCCEEDED(g->Open(&s))) {
                const float a = p * 6.2831853f - 1.5707963f;
                s->BeginFigure(D2D1::Point2F(cx, cy - r), D2D1_FIGURE_BEGIN_HOLLOW);
                if (p >= .999f) { s->AddArc(D2D1::ArcSegment(D2D1::Point2F(cx, cy + r), D2D1::SizeF(r, r), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL)); s->AddArc(D2D1::ArcSegment(D2D1::Point2F(cx, cy - r), D2D1::SizeF(r, r), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL)); }
                else s->AddArc(D2D1::ArcSegment(D2D1::Point2F(cx + r * std::cos(a), cy + r * std::sin(a)), D2D1::SizeF(r, r), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, p > .5f ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
                s->EndFigure(D2D1_FIGURE_END_OPEN); s->Close(); s->Release();
                ID2D1StrokeStyle* round = nullptr; chrome_.Factory()->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND), nullptr, 0, &round);
                b->SetColor(PopupKit::White(1)); t->DrawGeometry(g, b, 1.5f, round); if (round) round->Release();
            }
            g->Release(); break;
        }
        default: break;
        }
    }
    // Fenêtres 12: the old content's and the new content's opacity `elapsed` ms into the change.
    float MorphSpring(float elapsed) const { return Downloads::DrawerMotion::foldSpring.At(elapsed / static_cast<float>(Downloads::DrawerMotion::fold.count())); }
    float FadeOut(const Fading& f, Motion::Time now) const { return f.start * Motion::Clamp(1 - Elapsed(now, morphAt_) / static_cast<float>(Downloads::Reveal::fade.count())); }
    float FadeIn(Motion::Time now) const {
        const float e = Elapsed(now, morphAt_);
        if (crossfade_) return Motion::Clamp(e / static_cast<float>(Downloads::Reveal::fade.count()));
        const float lead = Downloads::DrawerMotion::morphLead;
        return Motion::Clamp((MorphSpring(e) - lead) / (1 - lead));
    }
    // The last content leaving and the arriving one.
    std::pair<float, float> MorphAlphas(Motion::Time now) const { return {fades_.empty() ? 0.f : FadeOut(fades_.back(), now), FadeIn(now)}; }
    void Paint() {
        Chrome& chrome_ = *surface_; // offscreen in RenderForTest
        if (!chrome_.RenderTarget()) chrome_.Resize();
        auto* t = chrome_.RenderTarget(); if (!t || !chrome_.SolidBrush()) return;
        const auto now = Motion::Now(); chrome_.keyboardModality = keyboard_;
        const float fw = FrameW(), fh = FrameH();
        t->BeginDraw(); t->Clear(PopupKit::Gray(0x17));
        PopupKit::Fill(chrome_, {0, 0, fw, fh}, Radius(), spec_.kind == Kind::Card ? PopupKit::Gray(0x17) : PopupKit::Gray(0x29));
        if (morphing_) {
            for (auto& f : fades_) { const float a = FadeOut(f, now); if (a <= 0) continue; Look keep = Take(); Put(std::move(f.look)); Content(now, a, fw, fh); f.look = Take(); Put(std::move(keep)); }
            const float in = FadeIn(now); if (in > 0) Content(now, in, fw, fh);
        } else Content(now, 1, fw, fh);
        PopupKit::Outline(chrome_, fw, fh, Radius(), PopupKit::White(Layout::border));
        if (t->EndDraw() == D2DERR_RECREATE_TARGET) chrome_.RecreateTarget();
    }
    // One content (spec_ at its own size), at `alpha`, cut by the frame while it changes size.
    void Content(Motion::Time now, float alpha, float fw, float fh) {
        Chrome& chrome_ = *surface_;
        using namespace Layout;
        auto* t = chrome_.RenderTarget();
        ID2D1Layer* layer = nullptr;
        if ((alpha < .999f || morphing_) && SUCCEEDED(t->CreateLayer(nullptr, &layer))) t->PushLayer(D2D1::LayerParameters(D2D1::RectF(0, 0, fw, fh), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), Motion::Clamp(alpha)), layer);
        const bool focusShown = GetFocus() == hwnd_;
        if (spec_.profileCard) {
            // Header: check-circle (bold) white 50 %, gap 6, title 16/20 Medium #FFFFFFE6.
            const float x = 1 + cardPad, y = 1 + cardPad;
            glyphs_.Draw(chrome_, PopupKit::Glyphs::checkCircle, {x, y + 2, x + 16, y + 18}, 16, PopupKit::White(.5f));
            PopupKit::DrawText(chrome_, spec_.message, {x + 22, y, width_ - x, y + 20}, {16, 20, -.16f, true}, PopupKit::White(.9f));
            if (spec_.inlineAction) {
                const auto b = ActionBox(); const float cy = (b.top + b.bottom) / 2;
                PopupKit::DrawText(chrome_, spec_.detail, {x, cy - 10, b.left - 8, cy + 10}, {14, 20, 0, false, true}, PopupKit::White(0xB3 / 255.f));
            } else if (!spec_.detail.empty()) PopupKit::DrawText(chrome_, spec_.detail, {x, y + 20 + cardGap, width_ - x, height_}, {14, 20}, PopupKit::White(0xB3 / 255.f), true);
            if (HasAction()) {   // raised #292929, radius 8, 14/18 Medium white; focus: inset #FFFFFF80 (keyboard)
                const auto b = ActionBox(); const auto v = motion_.Visual(ActionHit, now); const bool focused = focusShown && focus_ == ActionHit && keyboard_;
                const float lit = std::max(v.hover, v.press);
                PopupKit::Fill(chrome_, b, 8, PopupKit::Gray(static_cast<int>(std::lround(0x29 + (0x33 - 0x29) * lit + (0x3E - 0x33) * v.press))));
                PopupKit::DrawText(chrome_, spec_.action, {b.left, b.top + 7, b.right, b.bottom}, {14, 18, -.14f, true}, PopupKit::White(1), false, DWRITE_TEXT_ALIGNMENT_CENTER);
                if (focused) PopupKit::InsetRing(chrome_, b, 8);
            }
        } else if (spec_.kind == Kind::Card) {
            const float x = 1 + cardPad, y = 1 + cardPad;
            float textX = x; if (spec_.icon != Icon::None) { DrawIcon({x, y + 2, x + 16, y + 18}); textX += 16 + headerGap; }
            PopupKit::DrawText(chrome_, spec_.message, {textX, y, HasClose() ? CloseBox().left - headerGap : width_ - x, y + 20}, Title(), PopupKit::White(.9f));
            if (!spec_.detail.empty()) PopupKit::DrawText(chrome_, spec_.detail, {x, y + 20 + cardGap, width_ - x, height_}, {16, 20, .16f}, PopupKit::White(0xB3 / 255.f), true);
            if (HasAction()) {
                const auto b = ActionBox(); const auto v = motion_.Visual(ActionHit, now); const bool focused = focusShown && focus_ == ActionHit;
                const float lit = std::max(v.hover, v.press);
                PopupKit::Fill(chrome_, b, buttonRadius, PopupKit::Gray(static_cast<int>(std::lround(0x29 + (0x33 - 0x29) * lit + (0x3E - 0x33) * v.press))));
                const PopupKit::Type type{14, 18, -.14f, true}; const float w = PopupKit::Measure(chrome_, spec_.action, 8192, type, false).width;
                PopupKit::DrawText(chrome_, spec_.action, {(b.left + b.right - w) / 2, b.top + 7, (b.left + b.right + w) / 2 + 1, b.bottom}, type, PopupKit::White(focused || lit > .5f ? 1.f : 0xCC / 255.f));
                if (focused) PopupKit::InsetRing(chrome_, b, buttonRadius);
            }
            CloseControl(now, focusShown);
        } else if (spec_.kind == Kind::Brief) {
            float x = 1 + padLeft; if (spec_.icon != Icon::None) { DrawIcon({x, 12, x + 16, 28}); x += 16 + gap; }
            PopupKit::DrawText(chrome_, spec_.message, {x, 10, width_, 30}, Title(), PopupKit::White(.9f));
        } else if (wide_) {
            const float top = 1 + padY;
            if (spec_.icon != Icon::None) DrawIcon({1 + padLeft, top + 2, 1 + padLeft + 16, top + 18});
            const auto lane = StatusLane();
            PopupKit::DrawText(chrome_, spec_.message, {lane.left, top, lane.right, top + 20}, Title(), PopupKit::White(.9f));
            PopupKit::DrawText(chrome_, shown_, {lane.left, top + 20, lane.right, lane.bottom}, {14, 20}, PopupKit::White(.5f), true);
            StatusControls(now, focusShown);
        } else {
            const float cy = height_ / 2;
            if (spec_.icon != Icon::None) DrawIcon({1 + padLeft, cy - 8, 1 + padLeft + 16, cy + 8});
            const auto lane = StatusLane(); const float x = lane.left, right = lane.right;
            const float top = spec_.detail.empty() ? cy - 10 : cy - 20;
            PopupKit::DrawText(chrome_, spec_.message, {x, top, right, top + 20}, Title(), PopupKit::White(.9f));
            if (!spec_.detail.empty()) PopupKit::DrawText(chrome_, spec_.detail, {x, top + 20, right, top + 40}, {14, 20}, PopupKit::White(.5f));
            StatusControls(now, focusShown);
        }
        if (layer) { t->PopLayer(); layer->Release(); }
    }
    // The status toast's action and ✕ (both layouts).
    void StatusControls(Motion::Time now, bool focusShown) {
        Chrome& chrome_ = *surface_;
        using namespace Layout;
        {
            if (HasAction()) {
                const auto b = ActionBox(); const auto v = motion_.Visual(ActionHit, now);
                PopupKit::Fill(chrome_, b, buttonRadius, PopupKit::White(0x14 / 255.f + .06f * v.hover + .06f * v.press));
                PopupKit::DrawText(chrome_, spec_.action, {b.left + actionPad, b.top + 6, b.right, b.bottom}, {14, 20, 0, true}, PopupKit::White(.9f));
                if (focusShown && focus_ == ActionHit) PopupKit::InsetRing(chrome_, b, buttonRadius);
            }
            CloseControl(now, focusShown);
        }
    }
    // The ✕ (C8): status toasts, and the card that asks for it (cardClose).
    void CloseControl(Motion::Time now, bool focusShown) {
        Chrome& chrome_ = *surface_;
        using namespace Layout;
        if (!HasClose()) return;
        const auto b = CloseBox(); const auto v = motion_.Visual(CloseHit, now); const float lit = std::max(v.hover, v.press);
        if (lit > 0) PopupKit::Fill(chrome_, b, closeRadius, PopupKit::Gray(v.press > v.hover ? 0x3E : 0x33, lit));
        glyphs_.Draw(chrome_, PopupKit::Glyphs::close, b, closeGlyph * Motion::PressScale(v.press, reduced_, true), PopupKit::White(.5f));
        if (focusShown && focus_ == CloseHit) PopupKit::InsetRing(chrome_, b, closeRadius);
    }
    POINT Rest() const { return {page_.left + Px(Layout::inset), page_.bottom - Px(Layout::inset + bottomReserve_ + Lift(Clock())) - Px(FrameH())}; }
    float EnterMs() const { return reduced_ ? Layout::reducedMs : spec_.kind == Kind::Card ? Layout::cardEnterMs : Layout::statusEnterMs; }
    float Rise() const { return reduced_ ? 0 : spec_.kind == Kind::Card ? Layout::cardRise : Layout::statusRise; }
    float Elapsed(Motion::Time now) const { return Elapsed(now, phase_); }
    static float Elapsed(Motion::Time now, Motion::Time since) { return static_cast<float>(std::chrono::duration<double, std::milli>(now - since).count()); }
    void Place(float progress, bool entering) {
        const POINT p = Rest(); const int rise = entering ? Px(Rise() * (1 - progress)) : 0;
        SetWindowPos(hwnd_, HWND_TOP, p.x, p.y + rise, Px(FrameW()), Px(FrameH()), SWP_NOACTIVATE);
        PopupKit::SetAlpha(hwnd_, progress);
    }
    void Wake() { pump_.Request(NextWake(Motion::Now())); }
    // Life timer: runs only while neither hovered nor focused.
    void Pause() { if (!timing_) return; const auto now = Motion::Now(); remaining_ = deadline_ > now ? static_cast<ULONGLONG>(std::chrono::duration_cast<Motion::Milliseconds>(deadline_ - now).count()) + 1 : 1; timing_ = false; }
    void Resume() { if (!visible_ || leaving_ || timing_ || !remaining_ || hovered_ || GetFocus() == hwnd_) return; deadline_ = Motion::Now() + Motion::Milliseconds(remaining_); timing_ = true; Wake(); }
    // `help` (or a reason cut with « … ») as the tooltip of the status toast's text lane: the pointer over it (not over a
    // button), or the keyboard focus in the toast.
    std::wstring TipText() const {
        if (!spec_.tip.empty()) return spec_.tip;
        if (!spec_.help.empty()) return spec_.help;
        if (titleCut_) return spec_.message + (spec_.detail.empty() ? L"" : L". " + spec_.detail);
        return cut_ ? spec_.detail : std::wstring();
    }
    // The ✕'s `closeName` (when closing means more than « Fermer ») as its own tooltip: the pointer over the ✕, or the
    // keyboard focus on it. It wins over the text lane's tooltip. The card's ✕ (QA Fenêtres 17): « Fermer (Échap) ».
    bool CloseTipWanted() const { return visible_ && !leaving_ && HasClose() && (!spec_.closeName.empty() || spec_.kind == Kind::Card) && (hover_ == CloseHit || (keyboard_ && focus_ == CloseHit)); }
    std::wstring CloseTip() const { return !spec_.closeName.empty() ? spec_.closeName : std::wstring(TR(common_close_tip)); }
    void HelpTip(bool over) {
        const int kind = CloseTipWanted() ? 2 : (over && visible_ && !leaving_ && !TipText().empty() && (spec_.kind == Kind::Status || (spec_.kind == Kind::Card && !spec_.tip.empty()))) ? 1 : 0;
        if (kind == tipKind_ || !onTip) { tipKind_ = onTip ? kind : 0; helpTip_ = tipKind_ == 1; return; }
        tipKind_ = kind; helpTip_ = kind == 1;
        if (!kind) { onTip(RECT{}, L""); return; }
        const auto box = kind == 2 ? CloseBox() : spec_.kind == Kind::Card ? CardText() : StatusLane(); RECT r{Px(box.left), Px(box.top), Px(box.right), Px(box.bottom)}; MapWindowPoints(hwnd_, nullptr, reinterpret_cast<POINT*>(&r), 2);
        tipAbove_ = {}; if (kind == 2) GetWindowRect(hwnd_, &tipAbove_);   // the ✕'s tip goes above the card: under the ✕ it covers the lines
        onTip(r, kind == 2 ? CloseTip() : TipText());
    }
    // Hides whichever tooltip is up (the toast leaves or changes content).
    void HideTip() { if (tipKind_ && onTip) onTip(RECT{}, L""); tipKind_ = 0; helpTip_ = false; tipAbove_ = {}; }
    const std::wstring& Said() const { return spec_.help.empty() ? spec_.detail : spec_.help; }
    void Finish(bool actioned) {
        HideTip();
        visible_ = leaving_ = timing_ = morphing_ = gliding_ = false; fades_.clear(); remaining_ = 0; ShowWindow(hwnd_, SW_HIDE);
        auto done = std::move(done_); done_ = nullptr; if (done) done(actioned);
        if (onGone) onGone();
    }
    void Leave(bool actioned) {
        if (!visible_ || leaving_) return;
        HideTip();
        const bool focused = GetFocus() == hwnd_;
        timing_ = false; remaining_ = 0; leaving_ = true; phase_ = Motion::Now();
        auto done = std::move(done_); done_ = nullptr;      // exactly once, at the decision
        if (focused) { if (restore_ && IsWindow(restore_)) SetFocus(restore_); else if (owner_) SetFocus(owner_); }
        if (done) done(actioned);
        Wake();
    }
    void Activate(int hit) { if (!Takes(hit, Clock())) return; if (hit == ActionHit) Leave(true); else Leave(false); }   // a button gone after an Update: nothing
    void Interact() { motion_.SetInteraction(hover_, pressed_ == hover_ ? pressed_ : 0, Motion::Now()); Paint(); ValidateRect(hwnd_, nullptr); Wake(); }
    std::vector<int> Order() const { std::vector<int> o; if (HasAction()) o.push_back(ActionHit); if (HasClose()) o.push_back(CloseHit); return o; }
    static LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
        auto* self = reinterpret_cast<Toast*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (msg == WM_NCCREATE) { self = static_cast<Toast*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams); SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self)); self->hwnd_ = h; }
        return self ? self->Handle(h, msg, w, l) : DefWindowProcW(h, msg, w, l);
    }
    LRESULT Handle(HWND h, UINT msg, WPARAM w, LPARAM l) {
        const float s = 96.f / PopupKit::Dpi(h);
        switch (msg) {
        case WM_GETOBJECT: { LRESULT r; if (uia_.OnGetObject(h, w, l, r)) return r; break; }
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(h, &ps); Paint(); EndPaint(h, &ps); return 0; }
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_TIMER: if (w == PopupKit::Pump::TimerId) { KillTimer(h, w); const auto now = Motion::Now(); Frame(now); pump_.Request(NextWake(now)); } return 0;
        case WM_MOUSEMOVE: { if (!hovered_) { hovered_ = true; Pause(); TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, h, 0}; TrackMouseEvent(&t); } const int hit = HitAt(GET_X_LPARAM(l) * s, GET_Y_LPARAM(l) * s); if (hit != hover_) { hover_ = hit; Interact(); } HelpTip(!hit && OnText(GET_X_LPARAM(l) * s, GET_Y_LPARAM(l) * s)); return 0; }
        case WM_MOUSELEAVE: hovered_ = false; hover_ = 0; HelpTip(false); Interact(); Resume(); return 0;
        case WM_LBUTTONDOWN: { keyboard_ = false; pressed_ = HitAt(GET_X_LPARAM(l) * s, GET_Y_LPARAM(l) * s); if (pressed_) SetCapture(h); Interact(); return 0; }
        case WM_LBUTTONUP: { const int hit = HitAt(GET_X_LPARAM(l) * s, GET_Y_LPARAM(l) * s), was = pressed_; pressed_ = 0; if (GetCapture() == h) ReleaseCapture(); Interact(); if (was && was == hit) Activate(hit); return 0; }
        case WM_KEYDOWN: {
            const auto o = Order();
            if (w == VK_TAB && onTabOut && !o.empty() && focus_ == o.back()) { onTabOut(); return 0; }   // past the last button: the next card
            if ((w == VK_TAB || w == VK_LEFT || w == VK_RIGHT) && !o.empty()) { keyboard_ = true; auto it = std::find(o.begin(), o.end(), focus_); size_t i = it == o.end() ? 0 : (static_cast<size_t>(it - o.begin()) + 1) % o.size(); focus_ = o[i]; HelpTip(true); Paint(); ValidateRect(h, nullptr); if (uia_.Listening()) uia_.Raise(focus_, UIA_AutomationFocusChangedEventId); return 0; }
            if ((w == VK_RETURN || w == VK_SPACE) && focus_) { Activate(focus_); return 0; }
            if (w == VK_ESCAPE) { Leave(false); return 0; }                                  // Paper: Échap ferme le toast focalisé
            if (w == VK_F6) { if (restore_ && IsWindow(restore_)) SetFocus(restore_); else if (owner_) SetFocus(owner_); return 0; }
            break;
        }
        case WM_SETFOCUS: Pause(); { const auto o = Order(); if (!focus_ && !o.empty()) focus_ = o.front(); } HelpTip(keyboard_); Paint(); ValidateRect(h, nullptr); return 0;
        case WM_KILLFOCUS: focus_ = 0; HelpTip(false); Paint(); ValidateRect(h, nullptr); Resume(); return 0;
        case WM_APP + 1: keyboard_ = true; Activate(static_cast<int>(w)); return 0;
        case WM_DPICHANGED: if (visible_ && !leaving_) Place(1, false); return 0;
        case WM_NCDESTROY: { uia_.Detach(); hwnd_ = nullptr; auto done = std::move(done_); done_ = nullptr; visible_ = false; if (done) done(false); break; }
        }
        return DefWindowProcW(h, msg, w, l);
    }
public:
    // Stack hooks (src/toast-stack.h): what is under the card (DIP, live) and whether it moves; the card is hidden (after its
    // exit fade); Tab past its last button.
    void SetBelow(std::function<float()> below, std::function<bool()> follow) { below_ = std::move(below); follow_ = std::move(follow); }
    std::function<void()> onGone, onTabOut;
    float LiftDip() const { return Lift(Clock()); }
    float FrameHeightDip() const { return FrameH(); }
    bool Shown() const { return visible_; }                       // leaving included
    bool Moving() const { return visible_ && (morphing_ || gliding_ || leaving_); }
    // The stack changed under the card: from `lift` (where it was) to its new place on the fold spring (reduced motion: at once).
    void GlideFrom(float lift) {
        const float base = below_ ? below_() : 0;
        glideFrom_ = reduced_ ? 0 : lift - base; gliding_ = std::abs(glideFrom_) > .25f; glideAt_ = Clock();
        if (visible_ && !leaving_ && Elapsed(Clock()) >= EnterMs()) Place(1, false);
        Wake();
    }
    // Spec::help's tooltip: the owner's tooltip shows `text` at `anchor` (screen px); an empty text hides it.
    std::function<void(RECT anchor, const std::wstring& text)> onTip;
    // Inside onTip: for the ✕'s tooltip, the card on screen (px), which the tooltip goes above when there is room
    // (Tooltip::Tip's `above`); an empty rect for the text lane's tooltip, which stays where it is.
    RECT TipAbove() const { return tipKind_ == 2 ? tipAbove_ : RECT{}; }
    ~Toast() { Dispose(); }
    bool Create(HINSTANCE instance, HWND owner, const std::wstring& root, std::function<void()> wake = nullptr) {
        owner_ = owner; motion_.EnablePolish(); chrome_.SetMotion(&motion_);
        PopupKit::Register(instance, L"LisiereContextToast", Proc);
        if (!PopupKit::CreatePopup(instance, owner, L"LisiereContextToast", TR(toast_window_name), WS_EX_NOACTIVATE, this, Layout::radius)) return false;
        pump_.Bind(hwnd_, std::move(wake));
        Accessibility::Host host; host.window = hwnd_;
        host.nodes = [this] {
            std::vector<Accessibility::Node> nodes; if (!visible_ || leaving_) return nodes;
            auto screen = [&](D2D1_RECT_F r) { RECT p{Px(r.left), Px(r.top), Px(r.right), Px(r.bottom)}; MapWindowPoints(hwnd_, nullptr, reinterpret_cast<POINT*>(&p), 2); return p; };
            Accessibility::Node g; g.key = 10; g.role = Accessibility::Role::Group; g.name = spec_.message; g.help = Said(); g.status = spec_.error ? TR(common_error) : L"";
            g.automationId = spec_.automationId; g.focusable = false; GetWindowRect(hwnd_, &g.bounds); nodes.push_back(g);
            if (HasAction()) { Accessibility::Node a; a.key = ActionHit; a.parent = 10; a.name = spec_.action; a.automationId = spec_.automationId + L"Action"; a.bounds = screen(ActionBox()); nodes.push_back(a); }
            if (HasClose()) { Accessibility::Node c; c.key = CloseHit; c.parent = 10; c.name = spec_.closeName.empty() ? std::wstring(TR(common_close)) : spec_.closeName; c.accelerator = TR(key_escape); c.automationId = spec_.automationId + L"Close"; c.bounds = screen(CloseBox()); nodes.push_back(c); }
            return nodes; };
        host.focused = [this]() -> long long { return GetFocus() == hwnd_ ? focus_ : 0; };
        host.invoke = [this](long long key) { PostMessageW(hwnd_, WM_APP + 1, static_cast<WPARAM>(key), 0); };
        uia_.Attach(std::move(host));
        return SUCCEEDED(chrome_.Init(hwnd_, root));
    }
    void Dispose() {
        pump_.Stop(); auto done = std::move(done_); done_ = nullptr; visible_ = false;
        uia_.Detach(); chrome_.Dispose(); glyphs_.Clear();
        if (hwnd_ && IsWindow(hwnd_)) DestroyWindow(hwnd_); hwnd_ = nullptr;
        if (done) done(false);
    }
    // Shows `spec` 14 DIP inside the bottom-left corner of `pageScreen` (screen px). Replaces a
    // visible toast (its callback receives false first). Returns false without a window.
    // `keep`: a card leaving after its action becomes the new content in place (« Réessayer » → « Impression en cours… »).
    bool Show(Spec spec, RECT pageScreen, std::function<void(bool actioned)> done, bool keep = false) {
        if (!hwnd_) { if (done) done(false); return false; }
        HideTip();
        if (auto previous = std::move(done_)) { done_ = nullptr; previous(false); }
        const bool was = visible_ && (!leaving_ || keep);
        Look before; if (was) before = Copy();
        spec_ = std::move(spec); done_ = std::move(done); page_ = pageScreen; leaving_ = false; focus_ = 0; hover_ = pressed_ = 0; motion_.ClearInteractions();
        if (GetCapture() == hwnd_) ReleaseCapture();   // a press on the previous content never completes on this one
        visible_ = true; phase_ = Motion::Now(); Measure(); if (Stays()) spec_.durationMs = 0;
        if (was) Morph(std::move(before)); else morphing_ = false;
        NativeUI::ConfigureShadowlessPopup(hwnd_, Radius()); chrome_.Resize();
        if (was) Place(1, false); else Place(0, true);
        ShowWindow(hwnd_, SW_SHOWNOACTIVATE); chrome_.Resize(); Paint(); ValidateRect(hwnd_, nullptr);
        if (was) phase_ = Motion::Now() - Motion::Milliseconds(static_cast<int>(EnterMs())); // no second entrance
        if (spec_.silent) {   // its owner announces it (once, in its own words): no Notify
            timing_ = false; remaining_ = spec_.durationMs > 0 ? static_cast<ULONGLONG>(spec_.durationMs) : 0; Resume();
            if (uia_.Listening()) uia_.ChildrenChanged(10);
            Wake(); return true;
        }
        timing_ = false; remaining_ = spec_.durationMs > 0 ? static_cast<ULONGLONG>(spec_.durationMs) : 0; Resume();
        if (uia_.Listening()) { uia_.ChildrenChanged(10); const std::wstring said = spec_.message + (Said().empty() ? L"" : L". " + Said()); uia_.Notify(10, said.c_str(), spec_.error ? L"ToastAlert" : L"ToastStatus"); }
        Wake(); return true;
    }
    // Same toast, new content (progress, « en cours » → réussite): keeps the callback and timer state.
    // A change of size, title, icon or kind is drawn as Fenêtres 12 (Morph); the same look with a new detail (progress) is not.
    void Update(Spec spec) {
        if (!visible_ || leaving_) return; const int duration = spec_.durationMs;
        Look before = Copy();
        spec_ = std::move(spec); Measure(); if (Stays()) spec_.durationMs = 0;
        const bool restart = spec_.durationMs != duration;
        // A new detail alone (progress) replaces the arriving text: the change on its way keeps its time, frame and opacities.
        if (width_ != before.width || height_ != before.height || spec_.message != before.spec.message || spec_.icon != before.spec.icon || spec_.kind != before.spec.kind) { Morph(std::move(before)); DropPress(); }
        HideTip();
        NativeUI::ConfigureShadowlessPopup(hwnd_, Radius()); Place(1, false); chrome_.Resize(); Paint(); ValidateRect(hwnd_, nullptr);
        if (restart) { timing_ = false; remaining_ = spec_.durationMs > 0 ? static_cast<ULONGLONG>(spec_.durationMs) : 0; Resume(); }
        Wake();
    }
    // Starts (or restarts, from the frame on screen) the change from `before` to the current content.
    // Interrupted: every content on screen leaves from the opacity it has now (nothing flashes), the frame from its size now.
    void Morph(Look before) {
        const auto now = Clock();
        if (morphing_) {
            const float arriving = FadeIn(now);
            for (auto& f : fades_) f.start = FadeOut(f, now);
            fades_.erase(std::remove_if(fades_.begin(), fades_.end(), [](const Fading& f) { return f.start <= 0; }), fades_.end());
            if (arriving > 0) fades_.push_back({std::move(before), arriving});
        } else { fades_.clear(); fades_.push_back({std::move(before), 1.f}); }
        fromW_ = morphing_ ? frameW_ : fades_.empty() ? width_ : fades_.back().look.width; fromH_ = morphing_ ? frameH_ : fades_.empty() ? height_ : fades_.back().look.height;   // from the frame on screen
        crossfade_ = reduced_ || (std::abs(fromW_ - width_) < .5f && std::abs(fromH_ - height_) < .5f);
        frameW_ = crossfade_ ? width_ : fromW_; frameH_ = crossfade_ ? height_ : fromH_;
        morphAt_ = now; morphing_ = true;
    }
    void StepMorph(Motion::Time now) {
        const float e = Elapsed(now, morphAt_);
        const float total = crossfade_ ? static_cast<float>(Downloads::Reveal::fade.count()) : static_cast<float>(Downloads::DrawerMotion::fold.count());
        if (e >= total) { morphing_ = false; fades_.clear(); return; }
        if (!crossfade_) { const float k = MorphSpring(e); frameW_ = fromW_ + (width_ - fromW_) * k; frameH_ = fromH_ + (height_ - fromH_) * k; }
    }
    void Hide() { Leave(false); }
    void HideNow() { if (!visible_) return; if (!leaving_) { auto done = std::move(done_); done_ = nullptr; if (done) done(false); } Finish(false); }
    void Reposition(RECT pageScreen) {
        page_ = pageScreen; if (!visible_ || leaving_) return;
        if (spec_.error && spec_.kind == Kind::Status) {
            const float w = width_, h = height_; Measure();
            if (Stays() && spec_.durationMs) { spec_.durationMs = 0; timing_ = false; remaining_ = 0; }   // long now: its life timer stops
            if (w != width_ || h != height_) { morphing_ = false; fades_.clear(); HideTip(); }
        }
        Place(1, false); chrome_.Resize(); Paint(); ValidateRect(hwnd_, nullptr);
    }
    void SetBottomReserve(float dip) { bottomReserve_ = dip; if (visible_ && !leaving_) Place(1, false); }
    // F6 from the page: keyboard focus to the toast (timer paused); Échap / F6 give it back.
    bool Focus() { if (!visible_ || leaving_ || Order().empty()) return false; HWND f = GetFocus(); if (f != hwnd_) restore_ = f; keyboard_ = true; focus_ = Order().front(); SetFocus(hwnd_); Paint(); ValidateRect(hwnd_, nullptr); return true; }
    bool HasFocus() const { return hwnd_ && GetFocus() == hwnd_; }
    bool Visible() const { return visible_ && !leaving_; }
    HWND Window() const { return hwnd_; }
    // QA Adresse 18, kept on the C8 line toast (Adresse 17): a sentence built around a name (« Dossier « … » supprimé (24 favoris) »)
    // longer than the line's 420 shortens the name with « … », never the end of the sentence (what happened, how many).
    std::wstring Fit(const std::function<std::wstring(const std::wstring&)>& sentence, const std::wstring& name) {
        auto fits = [&](const std::wstring& s) { return std::ceil(PopupKit::Measure(chrome_, s, 8192, {14, 20, 0, true}, false).width) <= Layout::lineText; };
        auto cut = [&](size_t k) { if (k >= name.size()) return name; if (k > 0 && IS_HIGH_SURROGATE(name[k - 1])) --k; return Ellipsis(name.substr(0, k)); };
        const std::wstring whole = sentence(name); if (!hwnd_ || name.empty() || fits(whole)) return whole;
        size_t lo = 0, hi = name.size() - 1;   // the longest cut name whose sentence fits
        while (lo < hi) { const size_t mid = (lo + hi + 1) / 2; if (fits(sentence(cut(mid)))) lo = mid; else hi = mid - 1; }
        return sentence(cut(lo));
    }
    // Inside a done(false) callback: true when a new Show() takes its place (it is still on screen), false when it
    // ends by itself: ✕ / Échap, its timer, Hide(), its window going (HideNow() reads as replaced).
    bool Replacing() const { return visible_ && !leaving_; }
    const Spec& Current() const { return spec_; }
    SIZE SizeDip() const { return {static_cast<LONG>(width_), static_cast<LONG>(height_)}; }
    void SetReducedMotion(bool reduced) { reduced_ = reduced; motion_.SetReducedMotion(reduced); }
    Motion::Wake NextWake(Motion::Time now) const {
        auto w = motion_.NextWake(now);
        if (visible_ && (leaving_ || morphing_ || gliding_ || (follow_ && follow_()) || Elapsed(now) < EnterMs())) w = Motion::Earlier(w, Motion::Frame());
        if (visible_ && timing_ && !leaving_) { auto d = Motion::Deadline(now, deadline_); if (!d.delay) d = Motion::Frame(); w = Motion::Earlier(w, d); }
        return w;
    }
    void Frame(Motion::Time now) {
        if (!hwnd_ || !visible_) return;
        if (leaving_) { const float u = Motion::Clamp(Elapsed(now) / (reduced_ ? Layout::reducedMs : Layout::exitMs)); Place(1 - u, false); if (u >= 1) Finish(false); return; }
        if (timing_ && now >= deadline_) { timing_ = false; remaining_ = 0; Leave(false); return; }
        if (gliding_ && Elapsed(now, glideAt_) >= static_cast<float>(Downloads::DrawerMotion::fold.count())) gliding_ = false;
        const bool changing = morphing_; if (changing) { StepMorph(now); RefreshHover(now); }
        const float u = Motion::Clamp(Elapsed(now) / EnterMs());
        Place(1 - (1 - u) * (1 - u) * (1 - u), true); if (changing) chrome_.Resize();
        Paint(); ValidateRect(hwnd_, nullptr);
    }
    // Tests: drive paths without input injection.
    void ActivateForTest(int hit) { Activate(hit); }
    // Tests: the pointer pressed / released / resting at `hit`'s centre, through the window procedure (the clock: ClockForTest).
    LPARAM PointForTest(int hit) { const auto b = hit == ActionHit ? ActionBox() : CloseBox(); return MAKELPARAM(Px((b.left + b.right) / 2), Px((b.top + b.bottom) / 2)); }
    void PressForTest(int hit) { SendMessageW(hwnd_, WM_LBUTTONDOWN, MK_LBUTTON, PointForTest(hit)); }
    void ReleaseForTest(int hit) { SendMessageW(hwnd_, WM_LBUTTONUP, 0, PointForTest(hit)); }
    void PointerRestForTest(int hit) { const LPARAM l = PointForTest(hit); cursorForTest_ = {GET_X_LPARAM(l), GET_Y_LPARAM(l)}; cursorSet_ = true; SendMessageW(hwnd_, WM_MOUSEMOVE, 0, l); }
    void PointerAwayForTest() { cursorSet_ = false; SendMessageW(hwnd_, WM_MOUSELEAVE, 0, 0); }
    int HoverForTest() const { return hover_; }
    int PressedForTest() const { return pressed_; }
    bool TakesForTest(int hit, Motion::Time now) { return Takes(hit, now); }
    float FadeInForTest(Motion::Time now) const { return morphing_ ? FadeIn(now) : 1.f; }
    void KeyForTest(WPARAM key) { SendMessageW(hwnd_, WM_KEYDOWN, key, 0); }
    void PaintForTest() { Paint(); }
    bool RenderForTest(const std::wstring& root, const wchar_t* png, UINT dpi = 96) { return PopupKit::RenderPng(root, width_, height_, dpi, png, surface_, [this] { Paint(); }); }
    // Text fit: the status lane's width and the natural width of the message (its own type).
    float StatusLaneWidthForTest() { const auto l = StatusLane(); return l.right - l.left; }
    float MessageWidthForTest() { return PopupKit::Measure(chrome_, spec_.message, 8192, Title(), false).width; }
    float DetailWidthForTest() { return PopupKit::Measure(chrome_, spec_.detail, 8192, {14, 20}, false).width; }   // the status detail's one line
    void ExpireForTest() { if (visible_ && !leaving_) Leave(false); }
    // Long error: the reason's lines, whether it was cut, the text as drawn, the boxes (DIP).
    int LinesForTest() const { return wide_ ? lines_ : 1; }
    bool WideForTest() const { return wide_; }
    bool CutForTest() const { return cut_; }
    const std::wstring& ShownForTest() const { return shown_; }
    std::wstring TipForTest() const { return TipText(); }
    D2D1_RECT_F ActionBoxForTest() { return ActionBox(); }
    D2D1_RECT_F CloseBoxForTest() const { return CloseBox(); }
    D2D1_RECT_F LaneForTest() { return StatusLane(); }
    D2D1_RECT_F CardTextForTest() { return CardText(); }
    void PointerAtForTest(float x, float y) { SendMessageW(hwnd_, WM_MOUSEMOVE, 0, MAKELPARAM(Px(x), Px(y))); }
    // Fenêtres 12: the frame on screen at `now` (DIP), whether a change is running, its content opacities.
    SIZE FrameDipForTest() const { return {static_cast<LONG>(std::lround(FrameW())), static_cast<LONG>(std::lround(FrameH()))}; }
    bool MorphingForTest() const { return morphing_; }
    std::pair<float, float> MorphAlphasForTest(Motion::Time now) const { return morphing_ ? MorphAlphas(now) : std::pair<float, float>{0, 1}; }
    // Every content's opacity on screen at `now`: the leaving ones (oldest first), then the arriving one.
    std::vector<float> OpacitiesForTest(Motion::Time now) const { std::vector<float> v; if (!morphing_) return {1.f}; for (auto& f : fades_) v.push_back(FadeOut(f, now)); v.push_back(FadeIn(now)); return v; }
    bool LongForTest() const { return long_; }
    void ClockForTest(Motion::Time t) { clock_ = t; }
    bool TitleCutForTest() const { return titleCut_; }
    bool TimingForTest() const { return timing_ || remaining_ > 0; }
    Motion::Time MorphStartForTest() const { return morphAt_; }
    void HoverTextForTest(bool over) { hovered_ = over; HelpTip(over); }
    void HoverCloseForTest(bool over) { hovered_ = over; hover_ = over ? CloseHit : 0; HelpTip(false); }
    int TipKindForTest() const { return tipKind_; }
    void KeyboardFocusForTest() { keyboard_ = true; SendMessageW(hwnd_, WM_SETFOCUS, 0, 0); }
    void BlurForTest() { SendMessageW(hwnd_, WM_KILLFOCUS, 0, 0); }
};
} // namespace ContextToast
} // namespace NativeChrome
