#pragma once
#include "i18n.h"
// Fenêtres 5 · Pile de notifications (Designer 17/12, Paper p-V-0 « Proposition — QC Fenêtres 5 »).
// One stack for every toast of a window, bottom-left of the page, 14 DIP in:
//   - two sorts: « waits for an action » (durationMs == 0: a failure with Réessayer, an operation with Annuler) and
//     « passing » (success, info 6 s; brief 3 s);
//   - replace only the same subject (same automationId, or the same Spec::subject: « Réessayer » → « Impression en
//     cours… ») or a passing card by a passing card, drawn as Fenêtres 12 (ContextToast::Toast::Show on that card);
//   - otherwise the new card goes on top, 8 DIP above; the cards waiting for an action stay at the bottom (their buttons
//     never move under the pointer), the passing ones above them;
//   - 3 cards at most: a 4th makes the oldest passing card leave; a card waiting for an action never leaves for room;
//     when all 3 wait for an action, the 4th waits its turn (its timer starts when it is shown) and a « +n » pill above
//     the stack says so (h 24, padding 8, radius 6, #292929, border #FFFFFF0D, 13/20 Medium #FFFFFFB3, tabular,
//     never clickable; 100 ms fade); it comes in as soon as a place is free;
//   - a card that stays in the stack never gets done(false) because another one arrived.
// Motion: one entrance for all (C8: 8 DIP slide + 160 ms fade); the cards already there glide to their new place on
// DrawerMotion::foldSpring; when a card changes size (Fenêtres 12) the ones above follow it frame by frame (their
// bottom stays 8 above its top); a card leaves with a 150 ms fade, then the ones above come down on the same spring.
// Reduced motion: 100 ms fades, places set without gliding.
// Keyboard: F6 gives the focus to the bottom card, Tab goes through its buttons then to the next card, Échap closes the
// focused card. Screen readers: each card is announced when it arrives (alert for a failure); a waiting card is
// announced « 1 notification en attente », then normally when it comes in.
#include <windows.h>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "context-toast.h"

namespace NativeChrome {
namespace ToastStack {
namespace Layout {
inline constexpr float gap = 8, maxCards = 3;
inline constexpr float pillHeight = 24, pillPad = 8, pillRadius = 6, pillGap = 8;
}
// The « +n » pill: never focused, never clicked (WS_EX_TRANSPARENT); fades in and out in 100 ms.
class Pill {
    HWND hwnd_ = nullptr, owner_ = nullptr; Chrome chrome_; std::wstring text_; float width_ = 0, alpha_ = 0, from_ = 0, to_ = 0; Motion::Time at_{};
    int Px(float dip) const { return PopupKit::Px(owner_, dip); }
    static LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
        auto* self = reinterpret_cast<Pill*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (msg == WM_NCCREATE) { self = static_cast<Pill*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams); SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self)); self->hwnd_ = h; }
        if (self && msg == WM_PAINT) { PAINTSTRUCT ps; BeginPaint(h, &ps); self->Paint(); EndPaint(h, &ps); return 0; }
        if (msg == WM_ERASEBKGND) return 1;
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (msg == WM_NCHITTEST) return HTTRANSPARENT;
        return DefWindowProcW(h, msg, w, l);
    }
    void Paint() {
        if (!chrome_.RenderTarget()) chrome_.Resize();
        auto* t = chrome_.RenderTarget(); if (!t || !chrome_.SolidBrush()) return;
        t->BeginDraw(); t->Clear(PopupKit::Gray(0x17));
        PopupKit::Fill(chrome_, {0, 0, width_, Layout::pillHeight}, Layout::pillRadius, PopupKit::Gray(0x29));
        PopupKit::DrawText(chrome_, text_, {Layout::pillPad, 2, width_, Layout::pillHeight}, {13, 20, 0, true, true}, PopupKit::White(0xB3 / 255.f));
        PopupKit::Outline(chrome_, width_, Layout::pillHeight, Layout::pillRadius, PopupKit::White(ContextToast::Layout::border));
        if (t->EndDraw() == D2DERR_RECREATE_TARGET) chrome_.RecreateTarget();
    }
public:
    ~Pill() { Dispose(); }
    bool Create(HINSTANCE instance, HWND owner, const std::wstring& root) {
        owner_ = owner; PopupKit::Register(instance, L"LisiereToastPill", Proc);
        if (!PopupKit::CreatePopup(instance, owner, L"LisiereToastPill", L"", WS_EX_NOACTIVATE | WS_EX_TRANSPARENT, this, Layout::pillRadius)) return false;
        return SUCCEEDED(chrome_.Init(hwnd_, root));
    }
    void Dispose() { chrome_.Dispose(); if (hwnd_ && IsWindow(hwnd_)) DestroyWindow(hwnd_); hwnd_ = nullptr; }
    // `count` waiting (0: the pill fades out); its bottom-left at `bottomLeft` (screen px).
    void Set(int count, POINT bottomLeft, bool reduced, Motion::Time now) {
        if (!hwnd_) return;
        if (count <= 0 && to_ <= 0 && !IsWindowVisible(hwnd_)) return;   // never shown, nothing waiting: nothing to size or paint
        const float target = count > 0 ? 1.f : 0.f;
        if (count > 0) { text_ = TRF(toast_waiting_pill, std::to_wstring(count)); width_ = std::ceil(2 * Layout::pillPad + PopupKit::Measure(chrome_, text_, 8192, {13, 20, 0, true, true}, false).width); }
        if (target != to_) { from_ = Alpha(now); to_ = target; at_ = now; }
        (void)reduced;                                    // reduced motion: the same 100 ms fade
        SetWindowPos(hwnd_, HWND_TOP, bottomLeft.x, bottomLeft.y - Px(Layout::pillHeight), Px(width_), Px(Layout::pillHeight), SWP_NOACTIVATE | (count > 0 ? SWP_SHOWWINDOW : 0));
        chrome_.Resize(); Paint(); ValidateRect(hwnd_, nullptr); Frame(now);
    }
    float Alpha(Motion::Time now) const {
        const float e = static_cast<float>(std::chrono::duration<double, std::milli>(now - at_).count()), u = Motion::Clamp(e / static_cast<float>(Downloads::Reveal::fade.count()));
        return from_ + (to_ - from_) * u;
    }
    bool Moving(Motion::Time now) const { return Alpha(now) != to_; }
    void Frame(Motion::Time now) { if (!hwnd_) return; alpha_ = Alpha(now); PopupKit::SetAlpha(hwnd_, alpha_); if (alpha_ <= 0 && to_ <= 0 && IsWindowVisible(hwnd_)) ShowWindow(hwnd_, SW_HIDE); }
    HWND Window() const { return hwnd_; }
    const std::wstring& Text() const { return text_; }
    bool Visible() const { return to_ > 0; }
};

class Stack {
    struct Card { std::unique_ptr<ContextToast::Toast> toast; bool gone = true; };
    struct Waiting { ContextToast::Spec spec; std::function<void(bool)> done; };
    HINSTANCE instance_ = nullptr; HWND owner_ = nullptr; std::wstring root_; std::function<void()> wake_;
    std::vector<Card> cards_;                 // windows, reused; order_ says which are on screen, bottom first
    std::vector<ContextToast::Toast*> order_;
    std::deque<Waiting> waiting_; Pill pill_;
    RECT page_{}; float reserve_ = 0; bool reduced_ = false;
    std::function<void(RECT, const std::wstring&)> tip_;
    bool replacing_ = false;   // inside a done(false): a new content takes that card's place (Replacing)
    struct Replaced { bool& flag; bool was; explicit Replaced(bool& f) : flag(f), was(f) { flag = true; } ~Replaced() { flag = was; } };

    static bool Waits(const ContextToast::Spec& s) { return s.durationMs == 0; }
    static bool SameSubject(const ContextToast::Spec& a, const ContextToast::Spec& b) {
        return (!a.automationId.empty() && a.automationId == b.automationId) || (!a.subject.empty() && a.subject == b.subject);
    }
    ContextToast::Toast* Free() {
        for (auto& c : cards_) if (c.gone) return c.toast.get();
        Card c; c.toast = std::make_unique<ContextToast::Toast>();
        if (!c.toast->Create(instance_, owner_, root_, wake_)) return nullptr;
        c.toast->SetReducedMotion(reduced_);
        auto* t = c.toast.get(); cards_.push_back(std::move(c));
        t->onTip = [this](RECT r, const std::wstring& text) { if (tip_) tip_(r, text); };
        t->onGone = [this, t] { Gone(t); };
        t->onTabOut = [this, t] { Next(t); };
        t->SetBelow([this, t] { return Below(t); }, [this, t] { return BelowMoves(t); });
        return t;
    }
    Card* CardOf(ContextToast::Toast* t) { for (auto& c : cards_) if (c.toast.get() == t) return &c; return nullptr; }
    // What is under `t` (DIP): the frames below it, each with its 8 DIP gap, live while they change size.
    float Below(const ContextToast::Toast* t) const {
        float sum = 0; for (auto* c : order_) { if (c == t) break; sum += c->FrameHeightDip() + Layout::gap; } return sum;
    }
    bool BelowMoves(const ContextToast::Toast* t) const { for (auto* c : order_) { if (c == t) break; if (c->Moving()) return true; } return false; }
    // The stack is about to change: every card keeps where it is, then glides to its new place.
    std::vector<std::pair<ContextToast::Toast*, float>> Places() const { std::vector<std::pair<ContextToast::Toast*, float>> p; for (auto* c : order_) p.push_back({c, c->LiftDip()}); return p; }
    void Glide(const std::vector<std::pair<ContextToast::Toast*, float>>& before) { for (auto& [c, lift] : before) if (std::find(order_.begin(), order_.end(), c) != order_.end()) c->GlideFrom(lift); }
    // Bottom first: the cards waiting for an action, then the passing ones, each in arrival order.
    void Insert(ContextToast::Toast* t, bool waits) {
        if (!waits) { order_.push_back(t); return; }
        auto it = order_.begin(); while (it != order_.end() && Waits((*it)->Current())) ++it;
        order_.insert(it, t);
    }
    void Gone(ContextToast::Toast* t) {
        if (auto* c = CardOf(t)) c->gone = true;
        auto it = std::find(order_.begin(), order_.end(), t); if (it == order_.end()) return;
        const auto before = Places(); order_.erase(it); Glide(before);
        Admit(); Pill(); if (wake_) wake_();
    }
    // A place is free: the first waiting card comes in.
    void Admit() {
        while (!waiting_.empty() && Room() < Layout::maxCards) { auto w = std::move(waiting_.front()); waiting_.pop_front(); Place(std::move(w.spec), std::move(w.done)); }
    }
    // On screen and not leaving.
    float Room() const { float n = 0; for (auto* c : order_) if (c->Visible()) ++n; return n; }
    void Place(ContextToast::Spec spec, std::function<void(bool)> done) {
        auto* t = Free(); if (!t) { if (done) done(false); return; }
        CardOf(t)->gone = false;
        // The new card measured first (a reused window still has its old height): the others glide against its real size.
        const auto before = Places(); Insert(t, Waits(spec));
        t->SetBottomReserve(reserve_); t->Show(std::move(spec), page_, std::move(done)); Glide(before);
    }
    void Pill() {
        float lift = 0; if (!order_.empty()) lift = order_.back()->LiftDip() + order_.back()->FrameHeightDip() + Layout::gap;
        const POINT p{page_.left + PopupKit::Px(owner_, ContextToast::Layout::inset), page_.bottom - PopupKit::Px(owner_, ContextToast::Layout::inset + reserve_ + lift)};
        pill_.Set(static_cast<int>(waiting_.size()), p, reduced_, Motion::Now());
    }
    void Next(ContextToast::Toast* t) {
        auto it = std::find(order_.begin(), order_.end(), t); if (it == order_.end()) return;
        for (auto n = it + 1; n != order_.end(); ++n) if ((*n)->Visible() && (*n)->Focus()) return;
        for (auto n = order_.begin(); n != it; ++n) if ((*n)->Visible() && (*n)->Focus()) return;
    }
public:
    std::function<void(const std::wstring&)> onAnnounce;   // « 1 notification en attente »
    ~Stack() { Dispose(); }
    bool Create(HINSTANCE instance, HWND owner, const std::wstring& root, std::function<void()> wake = nullptr) {
        instance_ = instance; owner_ = owner; root_ = root; wake_ = std::move(wake);
        if (!Free()) return false;            // the first card's window: a stack that cannot show anything fails here
        pill_.Create(instance, owner, root);
        return true;
    }
    void Dispose() { auto w = std::move(waiting_); waiting_.clear(); for (auto& x : w) if (x.done) x.done(false);   // exactly once, queued ones too
        order_.clear(); for (auto& c : cards_) if (c.toast) c.toast->Dispose(); cards_.clear(); pill_.Dispose(); }
    // The tooltip of each card (Spec::help, a cut text): the owner's C5 tooltip; an empty text hides it.
    void SetTip(std::function<void(RECT, const std::wstring&)> tip) { tip_ = std::move(tip); }
    // Shows `spec` in the stack (see the rules above). Returns false without a window.
    // `inPlaceOf`: when no card has the same subject, the card of that automationId (if shown) takes the new content
    // (a bookmark failure in the place of the bookmark card that was passing).
    bool Show(ContextToast::Spec spec, RECT pageScreen, std::function<void(bool actioned)> done, const std::wstring& inPlaceOf = L"") {
        if (cards_.empty()) { if (done) done(false); return false; }
        page_ = pageScreen;
        auto morph = [&](ContextToast::Toast* c) {
            const bool waits = Waits(spec), was = Waits(c->Current());
            { Replaced r(replacing_); c->Show(std::move(spec), page_, std::move(done), true); }
            if (waits != was) { const auto before = Places(); order_.erase(std::find(order_.begin(), order_.end(), c)); Insert(c, waits); Glide(before); }
            Pill(); return true;
        };
        // The same subject, even leaving after its action: that card becomes the new content (Fenêtres 12).
        for (auto* c : order_) if (c->Shown() && SameSubject(c->Current(), spec)) return morph(c);
        if (!inPlaceOf.empty()) for (auto* c : order_) if (c->Visible() && c->Current().automationId == inPlaceOf) return morph(c);
        // In the queue too: the same subject replaces in place, a passing card replaces a passing one; the old one done(false) once.
        for (auto& w : waiting_) if (SameSubject(w.spec, spec) || (!Waits(spec) && !Waits(w.spec))) {
            auto old = std::move(w.done); w.spec = std::move(spec); w.done = std::move(done); if (old) { Replaced r(replacing_); old(false); } return true;
        }
        // A passing card replaces a passing card.
        if (!Waits(spec)) for (auto it = order_.rbegin(); it != order_.rend(); ++it) if ((*it)->Visible() && !Waits((*it)->Current())) { { Replaced r(replacing_); (*it)->Show(std::move(spec), page_, std::move(done)); } Pill(); return true; }
        if (Room() >= Layout::maxCards) {
            ContextToast::Toast* oldest = nullptr; for (auto* c : order_) if (c->Visible() && !Waits(c->Current())) { oldest = c; break; }
            if (oldest) oldest->Hide();
            else {
                waiting_.push_back({std::move(spec), std::move(done)}); Pill();
                if (onAnnounce) onAnnounce(TRP(toast_waiting, static_cast<long long>(waiting_.size())));
                return true;
            }
        }
        Place(std::move(spec), std::move(done)); Pill(); return true;
    }
    // New content for the card of the same subject (progress, « en cours » → réussite); nothing if none.
    void Update(ContextToast::Spec spec) {
        for (auto* c : order_) if (c->Visible() && SameSubject(c->Current(), spec)) { c->Update(std::move(spec)); return; }
        for (auto& w : waiting_) if (SameSubject(w.spec, spec)) { w.spec = std::move(spec); return; }
    }
    // Closes the card of `automationId` (or the newest card when empty); a waiting one leaves the queue (done(false)).
    void Hide(const std::wstring& automationId = L"") {
        for (auto it = order_.rbegin(); it != order_.rend(); ++it) if ((*it)->Visible() && (automationId.empty() || (*it)->Current().automationId == automationId)) { (*it)->Hide(); return; }
        for (auto it = waiting_.begin(); it != waiting_.end(); ++it) if (it->spec.automationId == automationId) { auto done = std::move(it->done); waiting_.erase(it); Pill(); if (done) done(false); return; }
    }
    // At once, no fade (the window minimised: no frame would finish a fade); a queued one leaves the queue. done(false) once.
    void HideNow(const std::wstring& automationId) {
        Replaced r(replacing_);   // as ContextToast::Toast::HideNow: reads as replaced
        for (auto* c : std::vector<ContextToast::Toast*>(order_)) if (c->Shown() && c->Current().automationId == automationId) c->HideNow();
        for (auto it = waiting_.begin(); it != waiting_.end(); ++it) if (it->spec.automationId == automationId) { auto done = std::move(it->done); waiting_.erase(it); if (done) done(false); break; }
        Pill();
    }
    void HideNow() { Replaced r(replacing_); auto w = std::move(waiting_); waiting_.clear(); for (auto& x : w) if (x.done) x.done(false); for (auto* c : std::vector<ContextToast::Toast*>(order_)) c->HideNow(); Pill(); }
    bool Visible() const { for (auto* c : order_) if (c->Visible()) return true; return false; }
    bool Visible(const std::wstring& automationId) const { for (auto* c : order_) if (c->Visible() && c->Current().automationId == automationId) return true; return false; }
    // The newest card's spec (the one shown last), or an empty spec.
    const ContextToast::Spec& Current() const { static const ContextToast::Spec none; for (auto it = order_.rbegin(); it != order_.rend(); ++it) if ((*it)->Visible()) return (*it)->Current(); return none; }
    // F6: the bottom card.
    bool Focus() { for (auto* c : order_) if (c->Visible() && c->Focus()) return true; return false; }
    bool Focus(const std::wstring& automationId) { for (auto* c : order_) if (c->Visible() && c->Current().automationId == automationId && c->Focus()) return true; return false; }
    bool HasFocus() const { for (auto* c : order_) if (c->HasFocus()) return true; return false; }
    HWND Window() const { for (auto* c : order_) if (c->Visible()) return c->Window(); return cards_.empty() ? nullptr : cards_.front().toast->Window(); }
    std::wstring Fit(const std::function<std::wstring(const std::wstring&)>& sentence, const std::wstring& name) { return cards_.empty() ? sentence(name) : cards_.front().toast->Fit(sentence, name); }
    ContextToast::Toast* Showing(const std::wstring& automationId) const { for (auto* c : order_) if (c->Visible() && c->Current().automationId == automationId) return c; return nullptr; }
    // Inside a card's done(false): true when a new content takes its place (same subject, a passing one, HideNow), false
    // when it ends by itself (✕ / Échap, its timer, Hide, the stack going). ContextToast::Toast::Replacing for the stack.
    bool Replacing() const { return replacing_; }
    // Inside the tooltip callback: the card on screen whose ✕ tooltip is up (to go above it), else an empty rect.
    RECT TipAbove() const { for (auto& c : cards_) if (c.toast) { const RECT r = c.toast->TipAbove(); if (!IsRectEmpty(&r)) return r; } return RECT{}; }
    bool Queued(const std::wstring& automationId) const { for (auto& w : waiting_) if (w.spec.automationId == automationId) return true; return false; }
    HWND WindowOf(const std::wstring& automationId) const { for (auto* c : order_) if (c->Visible() && c->Current().automationId == automationId) return c->Window(); return nullptr; }
    bool Owns(HWND h) const { for (auto& c : cards_) if (c.toast && c.toast->Window() == h) return true; return h && h == pill_.Window(); }
    void Reposition(RECT pageScreen) { page_ = pageScreen; for (auto* c : order_) c->Reposition(page_); Pill(); }
    void SetBottomReserve(float dip) { reserve_ = dip; for (auto* c : order_) c->SetBottomReserve(dip); Pill(); }
    void SetReducedMotion(bool reduced) { reduced_ = reduced; for (auto& c : cards_) c.toast->SetReducedMotion(reduced); }
    Motion::Wake NextWake(Motion::Time now) const {
        Motion::Wake w;
        for (auto* c : order_) w = Motion::Earlier(w, c->NextWake(now));
        if (pill_.Moving(now)) w = Motion::Earlier(w, Motion::Frame());
        return w;
    }
    void Frame(Motion::Time now) {
        for (auto* c : std::vector<ContextToast::Toast*>(order_)) c->Frame(now);
        if (pill_.Visible()) Pill();                       // the pill rides on the top card
        pill_.Frame(now);
    }
    // Tests.
    size_t CountForTest() const { return order_.size(); }
    size_t WaitingForTest() const { return waiting_.size(); }
    ContextToast::Toast* CardForTest(size_t i) const { return i < order_.size() ? order_[i] : nullptr; }
    const class Pill& PillForTest() const { return pill_; }
};
} // namespace ToastStack
} // namespace NativeChrome
