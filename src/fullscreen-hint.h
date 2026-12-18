#pragma once
#include "i18n.h"
// C6/C7 · Indication plein écran (Paper « Browser Design », p-D-0: contexte C6 F40-0 / pastille
// F7E-0; séquence C7 F9K-0: entrée FBJ-0, visible FBV-0, sortie FC8-0, clavier verrouillé FCL-0;
// fenêtre F11 FF4-0; bouton « Quitter le plein écran » : planche « QC Fenêtres 1 », p-V-0).
// A non-activating, click-through pill centred 24 DIP under the top of the monitor that says who
// took the screen and how to leave. main owns the full-screen window and the WebView2 events
// (ContainsFullScreenElementChanged, F11); this only shows and times the hint.
//
// Paper values (get_jsx / get_computed_styles):
//   pill h 40, #292929 at 92 % (#292929EB), border 1 px #FFFFFF14, radius 6, padding 16 / 8, gap 8
//   text 14/20 #FFFFFFB3, origin medium #FFFFFFE6; separator 1x16 #FFFFFF1F; key cap h 24,
//   radius 3, #FFFFFF1F, padding 8, 13/16 medium white; « pour quitter » + 8 right padding.
//   Locked keyboard (games, calls): « jeu.exemple.fr contrôle le clavier | Maintenez [Échap] pour
//   quitter », the cap filling with the accent #3E67FF over 1.5 s of hold.
//   Timing (C7 notes FIX-0..FJ0-0): slide 8 DIP + fade 160 ms in, 3 s visible, 200 ms fade out;
//   reappears when the pointer touches the top edge (Watch(), below). Reduced motion: fades only.
//   Every change starts from what is on screen (QA Fenêtres 11): shown again while it fades out, it
//   comes back from its opacity there; hidden while it enters, it fades from where it is.
// Pointer at the top (QA Fenêtres 1, Paper « QC Fenêtres 1 · Sortie du plein écran F11 », p-V-0):
//   while main is full screen the hint watches the pointer. 300 ms anywhere in the invisible 4 DIP
//   band at the top of the monitor (no mouse button held, the browser in front) bring it back, as
//   it came; it stays while the pointer is within 88 DIP of the top or over it (the 3 s timer
//   waits), and leaves 600 ms after the pointer went away. No new announcement, the page keeps
//   the keyboard (the window never activates).
// Assumed deviations (design/missing-elements-B.md): the pill is drawn opaque #292929 (a layered
// window fades as a whole; per-pixel 92 % would need UpdateLayeredWindow, rejected for every
// popup by lot A); the F11 variant reuses the pill (« Plein écran | [F11] pour quitter »), Paper
// only drawing the revealed chrome for F11.
#include <windows.h>
#include <windowsx.h>
#include <functional>
#include <string>
#include "tooltip.h"

namespace NativeChrome {
namespace FullscreenHint {
namespace Layout {
inline constexpr float top = 24, height = 40, radius = 6, padLeft = 16, padRight = 8, gap = 8, separator = 16;
inline constexpr float keyHeight = 24, keyPad = 8, keyRadius = 3, trailing = 8;
inline constexpr float slide = 8, enterMs = 160, visibleMs = 3000, exitMs = 200, holdMs = 1500;
inline constexpr float revealBand = 4, keepBand = 88;            // DIP from the top of the monitor, invisible
inline constexpr int revealDelayMs = 300, foldDelayMs = 600, watchMs = 50;
inline constexpr unsigned surface = 0x292929;
inline constexpr float border = 0x14 / 255.f, text = 0xB3 / 255.f, strong = 0xE6 / 255.f, line = 0x1F / 255.f, keyPlate = 0x1F / 255.f;
}
// « Quitter le plein écran » (QA Fenêtres 1, Paper p-V-0 « QC Fenêtres 1 »): an icon button at the
// end of the F11 pill only (the video « Échap » pill keeps its look), in place of the text's 8 px
// end and the 8 px right padding: gap 8, separator 1x16 #FFFFFF1F, 4, button 32 x 32, padding 4.
// Corners-in glyph 16, radius 4. Rest: no fill, glyph #FFFFFFB3; hover #333333 (120 ms), pressed
// #3E3E3E (150 ms), ease-out (Motion::Interaction polished), glyph white; leaves full screen on
// release. Keyboard focus: the browser's 1 DIP white 50 % ring inside. Tooltip C5 « Quitter le
// plein écran » + « F11 », centred 8 DIP under it (600 ms on hover, at once on keyboard focus).
// Only the button takes the mouse: a non-activating window over it, all but invisible (alpha
// 1/255), the pill itself staying click-through; the pill draws the button.
namespace ExitButton {
inline constexpr float size = 32, radius = 4, glyph = 16, lead = 4, padRight = 4, tipGap = 8;
inline constexpr float rest = 0xB3 / 255.f;
inline const wchar_t* label() { return TR(fullscreen_exit); }
inline constexpr const char* icon = PopupKit::Glyphs::cornersIn;
}
// What the pill reads: `strong` is emphasised (the origin), `key` sits in the cap.
struct Copy { std::wstring strong, lead, prefix, key, trailing; };
inline Copy CopyFor(bool page, const std::wstring& origin, bool keyboardLocked) {
    // The origin comes first in both languages (it is the emphasised part): lead follows it.
    if (!page) return {TR(fullscreen_title), L"", L"", L"F11", TR(fullscreen_to_exit)};
    const std::wstring who = origin.empty() ? std::wstring(TR(this_page)) : origin;
    if (keyboardLocked) return {who, TR(fullscreen_lead_keyboard), TR(fullscreen_hold), TR(key_escape), TR(fullscreen_to_exit)};
    return {who, TR(fullscreen_lead_page), L"", TR(key_escape), TR(fullscreen_to_exit)};
}
inline std::wstring Spoken(const Copy& c) { return c.strong + c.lead + L", " + (c.prefix.empty() ? L"" : c.prefix + L" ") + c.key + L" " + c.trailing; }

class Hint {
    HWND hwnd_ = nullptr, owner_ = nullptr; Chrome chrome_; Chrome* surface_ = &chrome_; PopupKit::Pump pump_; Accessibility::Bridge uia_;
    Copy copy_; std::wstring origin_; RECT monitor_{}; bool page_ = true, locked_ = false, visible_ = false, leaving_ = false, reduced_ = false;
    Motion::Time phase_{}, until_{}; float width_ = 0, hold_ = 0;
    // What is on screen (opacity 0..1, slide DIP) and where the running entry / exit started from.
    float alpha_ = 0, slide_ = 0, fromAlpha_ = 0, fromSlide_ = 0;
    bool watching_ = false, dwelling_ = false; Motion::Time dwellFrom_{};
    static constexpr UINT_PTR WatchTimer = 0xB6;
    // The exit button (F11 pill): its mouse window, screen reader node, tooltip and states.
    HWND exit_ = nullptr; Accessibility::Bridge exitUia_; Tooltip::Tip tip_; PopupKit::GlyphCache glyphs_; Motion::Interaction press_;
    bool exitHover_ = false, exitPressed_ = false, tracking_ = false, keyboard_ = false, painting_ = false;
    std::function<void()> onExit_, onPage_, wake_;
    bool Button() const { return !page_; }
    // In the pill (DIP): 4 from its right padding, centred in its 40.
    D2D1_RECT_F ExitBox() const { const float r = width_ - 1 - ExitButton::padRight, t = (Layout::height - ExitButton::size) / 2; return {r - ExitButton::size, t, r, t + ExitButton::size}; }
    // On screen at rest (no entry slide), px.
    RECT ExitRect() const {
        const int w = Px(width_), x = (monitor_.left + monitor_.right - w) / 2, y = monitor_.top + Px(Layout::top); const auto b = ExitBox();
        return {x + Px(b.left), y + Px(b.top), x + Px(b.left) + Px(ExitButton::size), y + Px(b.top) + Px(ExitButton::size)};
    }
    bool ExitFocused() const { return exit_ && GetFocus() == exit_; }
    bool Holding() const { return exitPressed_ || ExitFocused(); }   // pressed or focused: the hint stays
    Tooltip::Content TipContent() const { return {ExitButton::label(), L"F11", L""}; }
    void Interact() { press_.Set(exitHover_, exitPressed_ && exitHover_, Motion::Now(), reduced_); Paint(); ValidateRect(hwnd_, nullptr); Wake(); }
    void GiveBack() { if (onPage_) onPage_(); else if (owner_) SetFocus(owner_); }
    void Exit() { tip_.HideNow(); if (onExit_) onExit_(); }
    // Mouse window off (the hint leaves): focus back to the page, no press, no tooltip.
    void ExitOff() {
        tip_.Hide(); exitHover_ = exitPressed_ = tracking_ = false; press_.Set(false, false, Motion::Now(), true);
        if (!exit_) return; if (GetCapture() == exit_) ReleaseCapture(); const bool focused = ExitFocused();
        if (IsWindowVisible(exit_)) ShowWindow(exit_, SW_HIDE); if (focused) GiveBack();
    }
    int Px(float dip) const { return PopupKit::Px(owner_, dip); }
    PopupKit::Type Body() const { return {14, 20}; }
    float W(const std::wstring& s, const PopupKit::Type& t) { return s.empty() ? 0 : std::ceil(PopupKit::Measure(chrome_, s, 8192, t, false).width); }
    float KeyWidth() { return W(copy_.key, {13, 16, 0, true}) + 2 * Layout::keyPad; }
    float LeadWidth() { PopupKit::Type strong = Body(); strong.medium = true; return W(copy_.strong, strong) + W(copy_.lead, Body()) + 1; }
    void Measure() {
        using namespace Layout;
        const float end = Button() ? gap + 1 + ExitButton::lead + ExitButton::size + ExitButton::padRight : trailing + padRight;
        width_ = 2 + padLeft + LeadWidth() + gap + 1 + gap + (copy_.prefix.empty() ? 0 : W(copy_.prefix, Body()) + gap) + KeyWidth() + gap + W(copy_.trailing, Body()) + end;
        width_ = std::ceil(width_);
    }
    void Paint() {
        Chrome& chrome_ = *surface_; // offscreen in RenderForTest
        using namespace Layout;
        if (!chrome_.RenderTarget()) chrome_.Resize();
        auto* t = chrome_.RenderTarget(); if (!t || !chrome_.SolidBrush()) return;
        t->BeginDraw(); t->Clear(PopupKit::Gray(0x17));
        PopupKit::Fill(chrome_, {0, 0, width_, height}, radius, PopupKit::Hex(surface));
        float x = 1 + padLeft; const float y = 10;
        const std::wstring all = copy_.strong + copy_.lead; const float lead = LeadWidth();
        PopupKit::DrawRich(chrome_, all, 0, copy_.strong.size(), {x, y, x + lead + 4, y + 20}, Body(), PopupKit::White(text), PopupKit::White(strong));
        x += lead + gap; PopupKit::Fill(chrome_, {x, 12, x + 1, 28}, 0, PopupKit::White(line)); x += 1 + gap;
        if (!copy_.prefix.empty()) { const float w = W(copy_.prefix, Body()); PopupKit::DrawText(chrome_, copy_.prefix, {x, y, x + w + 1, y + 20}, Body(), PopupKit::White(text)); x += w + gap; }
        const float kw = KeyWidth(); const D2D1_RECT_F cap{x, 8, x + kw, 32};
        PopupKit::Fill(chrome_, cap, keyRadius, PopupKit::White(keyPlate));
        if (locked_ && hold_ > 0) {
            auto* b = chrome_.SolidBrush(); b->SetColor(PopupKit::Accent());
            t->PushAxisAlignedClip({cap.left, cap.top, cap.left + kw * Motion::Clamp(hold_), cap.bottom}, D2D1_ANTIALIAS_MODE_ALIASED);
            t->FillRoundedRectangle(D2D1::RoundedRect(cap, keyRadius, keyRadius), b); t->PopAxisAlignedClip();
        }
        PopupKit::DrawText(chrome_, copy_.key, {cap.left + keyPad, 12, cap.right, 28}, {13, 16, 0, true}, PopupKit::White(1));
        x += kw + gap; PopupKit::DrawText(chrome_, copy_.trailing, {x, y, width_, y + 20}, Body(), PopupKit::White(text));
        if (Button()) {
            const auto b = ExitBox(); const auto v = press_.Visual(Motion::Now()); const float lit = std::max(v.hover, v.press);
            PopupKit::Fill(chrome_, {b.left - ExitButton::lead - 1, 12, b.left - ExitButton::lead, 28}, 0, PopupKit::White(line));
            if (lit > 0) PopupKit::Fill(chrome_, b, ExitButton::radius, PopupKit::Gray(static_cast<int>(std::lround(0x29 + (0x33 - 0x29) * lit + (0x3E - 0x33) * v.press))));
            glyphs_.Draw(chrome_, ExitButton::icon, b, ExitButton::glyph, PopupKit::White(ExitButton::rest + (1 - ExitButton::rest) * lit));
            if (keyboard_ && ExitFocused()) PopupKit::InsetRing(chrome_, b, ExitButton::radius);
        }
        PopupKit::Outline(chrome_, width_, height, radius, PopupKit::White(border));
        if (t->EndDraw() == D2DERR_RECREATE_TARGET) chrome_.RecreateTarget();
    }
    float Elapsed(Motion::Time now) const { return static_cast<float>(std::chrono::duration<double, std::milli>(now - phase_).count()); }
    void Place(float progress, float slide) {
        alpha_ = Motion::Clamp(progress); slide_ = std::max(0.f, slide);
        const int w = Px(width_), x = (monitor_.left + monitor_.right - w) / 2, y = monitor_.top + Px(Layout::top) - Px(slide_);
        SetWindowPos(hwnd_, HWND_TOP, x, y, w, Px(Layout::height), SWP_NOACTIVATE);
        PopupKit::SetAlpha(hwnd_, alpha_);
        if (!exit_) return;
        if (Button() && visible_ && !leaving_) {
            const RECT r = ExitRect(); const int dy = y - (monitor_.top + Px(Layout::top));
            SetWindowPos(exit_, HWND_TOP, r.left, r.top + dy, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        } else ExitOff();
    }
    void Wake() { pump_.Request(NextWake(Motion::Now())); }
    // Entry from what is on screen: nothing shown → 0 and the 8 DIP slide; fading out → its opacity
    // and offset there (no second slide); already entering → the running entry goes on.
    void Enter(bool announce, int stayMs) {
        const bool fresh = !visible_ || !IsWindowVisible(hwnd_), entering = visible_ && !leaving_ && Elapsed(Motion::Now()) < Layout::enterMs;
        const bool was = visible_ && !leaving_; visible_ = true; leaving_ = false;
        Measure(); chrome_.Resize();
        if (fresh) { fromAlpha_ = 0; fromSlide_ = reduced_ ? 0 : Layout::slide; phase_ = Motion::Now(); Place(0, fromSlide_); ShowWindow(hwnd_, SW_SHOWNOACTIVATE); }
        else if (!was) { fromAlpha_ = alpha_; fromSlide_ = slide_; phase_ = Motion::Now(); Place(alpha_, slide_); }
        else if (!entering) Place(1, 0);
        else Place(alpha_, slide_);
        chrome_.Resize(); Paint(); ValidateRect(hwnd_, nullptr);
        until_ = Motion::Now() + Motion::Milliseconds(static_cast<int>(Layout::enterMs) + stayMs);
        if (announce && uia_.Listening()) { uia_.ChildrenChanged(1); const auto said = Spoken(copy_); uia_.Notify(1, said.c_str(), L"FullscreenHint"); }
        Wake();
    }
    void Leave(Motion::Time now) { if (!visible_ || leaving_) return; leaving_ = true; phase_ = now; fromAlpha_ = alpha_; fromSlide_ = slide_; ExitOff(); }
    void Keep(Motion::Time now) { const auto keep = now + Motion::Milliseconds(Layout::foldDelayMs); if (keep > until_) until_ = keep; }
    void WatchTick() {
        POINT p{}; if (!GetCursorPos(&p)) return;
        const bool held = (GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON) | GetAsyncKeyState(VK_MBUTTON)) & 0x8000;
        HWND front = GetForegroundWindow();
        const bool ours = front && owner_ && GetAncestor(front, GA_ROOTOWNER) == GetAncestor(owner_, GA_ROOTOWNER);
        Pointer(p, held, ours, Motion::Now());
    }
    static LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
        auto* self = reinterpret_cast<Hint*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (msg == WM_NCCREATE) { self = static_cast<Hint*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams); SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self)); self->hwnd_ = h; }
        if (!self) return DefWindowProcW(h, msg, w, l);
        switch (msg) {
        case WM_GETOBJECT: { LRESULT r; if (self->uia_.OnGetObject(h, w, l, r)) return r; break; }
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(h, &ps); self->Paint(); EndPaint(h, &ps); return 0; }
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_NCHITTEST: return HTTRANSPARENT;
        case WM_TIMER:
            if (w == PopupKit::Pump::TimerId) { KillTimer(h, w); const auto now = Motion::Now(); self->Frame(now); self->pump_.Request(self->NextWake(now)); }
            else if (w == WatchTimer) self->WatchTick();
            return 0;
        case WM_NCDESTROY: KillTimer(h, WatchTimer); self->uia_.Detach(); self->hwnd_ = nullptr; self->visible_ = false; self->watching_ = false; break;
        }
        return DefWindowProcW(h, msg, w, l);
    }
    static LRESULT CALLBACK ExitProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
        auto* self = reinterpret_cast<Hint*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (msg == WM_NCCREATE) { self = static_cast<Hint*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams); SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self)); }
        return self ? self->ExitHandle(h, msg, w, l) : DefWindowProcW(h, msg, w, l);
    }
    LRESULT ExitHandle(HWND h, UINT msg, WPARAM w, LPARAM l) {
        switch (msg) {
        case WM_GETOBJECT: { LRESULT r; if (exitUia_.OnGetObject(h, w, l, r)) return r; break; }
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(h, &ps); EndPaint(h, &ps); return 0; }   // the pill under it draws the button
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;                                         // a click leaves the focus to the page
        case WM_MOUSEMOVE: {
            RECT c{}; GetClientRect(h, &c); const POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)}; const bool in = PtInRect(&c, p) != FALSE;
            if (in && !tracking_) { tracking_ = true; TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, h, 0}; TrackMouseEvent(&t); }
            if (in != exitHover_) { exitHover_ = in; Interact(); if (in && !exitPressed_) tip_.Hover(TipContent(), ExitRect()); else if (!in) tip_.Hide(); }
            return 0;
        }
        case WM_MOUSELEAVE: tracking_ = false; if (!exitPressed_ && exitHover_) { exitHover_ = false; Interact(); } tip_.Hide(); return 0;
        case WM_LBUTTONDOWN: keyboard_ = false; exitPressed_ = true; SetCapture(h); tip_.Hide(); Interact(); return 0;
        case WM_LBUTTONUP: { const bool go = exitPressed_ && exitHover_; exitPressed_ = false; if (GetCapture() == h) ReleaseCapture(); Interact(); Keep(Motion::Now()); if (go) Exit(); return 0; }
        case WM_CAPTURECHANGED: if (exitPressed_) { exitPressed_ = false; Interact(); Keep(Motion::Now()); } return 0;
        case WM_KEYDOWN:
            if (w == VK_RETURN || w == VK_SPACE || w == VK_F11) { Exit(); return 0; }
            if (w == VK_ESCAPE || w == VK_F6) { tip_.Hide(); GiveBack(); return 0; }   // the page again; the hint leaves 600 ms later
            break;
        case WM_SETFOCUS: Paint(); ValidateRect(hwnd_, nullptr); if (keyboard_) tip_.Show(TipContent(), ExitRect()); if (exitUia_.Listening()) exitUia_.Raise(1, UIA_AutomationFocusChangedEventId); return 0;
        case WM_KILLFOCUS: tip_.Hide(); Paint(); ValidateRect(hwnd_, nullptr); Keep(Motion::Now()); Wake(); return 0;
        case WM_APP + 1: Exit(); return 0;
        case WM_NCDESTROY: exitUia_.Detach(); exit_ = nullptr; break;
        }
        return DefWindowProcW(h, msg, w, l);
    }
public:
    ~Hint() { Dispose(); }
    bool Create(HINSTANCE instance, HWND owner, const std::wstring& root, std::function<void()> wake = nullptr) {
        owner_ = owner; wake_ = wake; PopupKit::Register(instance, L"LisiereFullscreenHint", Proc);
        if (!PopupKit::CreatePopup(instance, owner, L"LisiereFullscreenHint", TR(fullscreen_title), WS_EX_NOACTIVATE | WS_EX_TRANSPARENT, this, Layout::radius)) return false;
        pump_.Bind(hwnd_, std::move(wake));
        Accessibility::Host host; host.window = hwnd_;
        host.nodes = [this] { std::vector<Accessibility::Node> nodes; if (!visible_) return nodes; Accessibility::Node n; n.key = 1; n.role = Accessibility::Role::Group; n.name = Spoken(copy_); n.automationId = L"FullscreenHint"; n.focusable = false; GetWindowRect(hwnd_, &n.bounds); nodes.push_back(n); return nodes; };
        host.focused = []() -> long long { return 0; };
        uia_.Attach(std::move(host));
        press_.EnablePolish();
        PopupKit::Register(instance, L"LisiereFullscreenExit", ExitProc);
        exit_ = PopupKit::CreatePopup(instance, owner, L"LisiereFullscreenExit", ExitButton::label(), WS_EX_NOACTIVATE, this, 0);
        if (exit_) {
            PopupKit::SetAlpha(exit_, 1 / 255.f);
            Accessibility::Host button; button.window = exit_;
            button.nodes = [this] { std::vector<Accessibility::Node> nodes; if (exit_ && IsWindowVisible(exit_)) nodes.push_back(ExitNode()); return nodes; };
            button.focused = [this]() -> long long { return ExitFocused() ? 1 : 0; };
            button.invoke = [this](long long) { if (exit_) PostMessageW(exit_, WM_APP + 1, 0, 0); };
            exitUia_.Attach(std::move(button));
        }
        Tooltip::Hooks th; th.wake = wake_;
        if (tip_.Create(instance, owner, root, std::move(th))) tip_.SetOffset(ExitButton::tipGap);
        return SUCCEEDED(chrome_.Init(hwnd_, root));
    }
    void Dispose() {
        Watch(false); pump_.Stop(); tip_.Dispose(); exitUia_.Detach(); if (exit_ && IsWindow(exit_)) DestroyWindow(exit_); exit_ = nullptr; glyphs_.Clear();
        uia_.Detach(); chrome_.Dispose(); if (hwnd_ && IsWindow(hwnd_)) DestroyWindow(hwnd_); hwnd_ = nullptr; visible_ = false;
    }
    // What the exit button does: `exit` leaves F11 (main's ToggleBrowserFullscreen), `page` gives the keyboard back to the page.
    void SetActions(std::function<void()> exit, std::function<void()> page) { onExit_ = std::move(exit); onPage_ = std::move(page); }
    // F6 in F11: the hint comes back (if gone) with the keyboard on its exit button. False when there is none.
    bool FocusExit() {
        if (!exit_ || !hwnd_ || !watching_ || !Button()) return false;
        if (!Visible()) Enter(false, Layout::foldDelayMs);
        keyboard_ = true; SetFocus(exit_); if (!ExitFocused()) { keyboard_ = false; return false; }
        Paint(); ValidateRect(hwnd_, nullptr); return true;
    }
    bool ExitHasFocus() const { return ExitFocused(); }
    Accessibility::Node ExitNode() const {
        Accessibility::Node n; n.key = 1; n.role = Accessibility::Role::Button; n.name = ExitButton::label(); n.accelerator = L"F11";
        n.automationId = L"FullscreenExit"; n.focusable = true; if (exit_) GetWindowRect(exit_, &n.bounds); return n;
    }
    // `monitorScreen`: the full-screen monitor rectangle (px). `page`: element full screen
    // (requestFullscreen → « Échap ») vs browser F11. `origin`: host that asked (never the page
    // title). `keyboardLocked`: the site holds Échap (hold 1.5 s, see SetHoldProgress).
    void Show(RECT monitorScreen, bool page, const std::wstring& origin = L"", bool keyboardLocked = false) {
        if (!hwnd_) return;
        monitor_ = monitorScreen; page_ = page; origin_ = origin; locked_ = page && keyboardLocked; hold_ = 0; copy_ = CopyFor(page, origin, locked_);
        Enter(true, static_cast<int>(Layout::visibleMs));
    }
    // A site's fullscreen ended while F11 stays: the hint (shown, or coming back at the top) is F11's again, in place.
    void Retarget(bool page, const std::wstring& origin = L"") {
        if (!hwnd_) return;
        page_ = page; origin_ = origin; locked_ = false; hold_ = 0; copy_ = CopyFor(page, origin, false);
        if (!visible_) return;
        Measure(); chrome_.Resize(); Place(alpha_, slide_); chrome_.Resize(); Paint(); ValidateRect(hwnd_, nullptr);
    }
    // The same hint again, silently (the pointer came to the top): it stays as long as Pointer() keeps it.
    void Reveal() { if (!hwnd_ || copy_.key.empty()) return; Enter(false, Layout::foldDelayMs); }
    // While main is full screen (after Show): the pointer is read every 50 ms (Pointer()).
    void Watch(bool on) {
        if (!hwnd_) return; dwelling_ = false;
        if (on && !watching_) SetTimer(hwnd_, WatchTimer, Layout::watchMs, nullptr); else if (!on && watching_) KillTimer(hwnd_, WatchTimer);
        watching_ = on;
    }
    bool Watching() const { return watching_; }
    // One pointer reading (screen px): `held` a mouse button is down (a click or a drag goes on),
    // `ours` the browser is in front. 300 ms in the top band bring the hint back; within 88 DIP
    // of the top (the pill itself lies inside: 24 + 40 + 24) it stays; coming back while it fades
    // out picks it up where it is.
    void Pointer(POINT p, bool held, bool ours, Motion::Time now) {
        if (!hwnd_ || !watching_ || copy_.key.empty()) return;
        const bool on = ours && PtInRect(&monitor_, p) != FALSE; const LONG y = p.y - monitor_.top;
        const bool inZone = on && y < Px(Layout::keepBand), band = on && !held && y < Px(Layout::revealBand);
        if (!band) dwelling_ = false; else if (!dwelling_) { dwelling_ = true; dwellFrom_ = now; }
        if (visible_ && !leaving_) { if (inZone) Keep(now); return; }
        if (visible_ && leaving_ && inZone && !held) { Enter(false, Layout::foldDelayMs); Keep(now); return; }
        if (dwelling_ && now - dwellFrom_ >= Motion::Milliseconds(Layout::revealDelayMs)) { dwelling_ = false; Enter(false, Layout::foldDelayMs); Keep(now); }
    }
    // Hold-to-exit progress 0..1 (main measures how long Échap is held; 1 = leave).
    void SetHoldProgress(float progress) { hold_ = Motion::Clamp(progress); if (visible_) { until_ = std::max(until_, Motion::Now() + Motion::Milliseconds(static_cast<int>(Layout::exitMs))); Paint(); ValidateRect(hwnd_, nullptr); } }
    void Hide() { if (!visible_ || leaving_) return; Leave(Motion::Now()); Wake(); }
    void HideNow() { if (!hwnd_) return; visible_ = leaving_ = false; alpha_ = slide_ = 0; ExitOff(); tip_.HideNow(); ShowWindow(hwnd_, SW_HIDE); }
    bool Visible() const { return visible_ && !leaving_; }
    HWND Window() const { return hwnd_; }
    const Copy& CurrentCopy() const { return copy_; }
    float WidthDip() const { return width_; }
    void SetReducedMotion(bool reduced) { reduced_ = reduced; }
    Motion::Wake NextWake(Motion::Time now) const {
        const auto w = Motion::Earlier(tip_.NextWake(now), press_.NextWake(now));
        if (!visible_) return w;
        if (leaving_ || Elapsed(now) < Layout::enterMs) return Motion::Earlier(w, Motion::Frame());
        if (Holding()) return w;   // the button pressed or focused: no deadline, it starts again on release
        auto d = Motion::Deadline(now, until_); return Motion::Earlier(w, d.delay ? d : Motion::Frame());
    }
    void Frame(Motion::Time now) {
        tip_.Frame(now);
        if (!hwnd_ || !visible_) return;
        const bool moving = press_.NextWake(now).delay.has_value();
        if (moving || painting_) { Paint(); ValidateRect(hwnd_, nullptr); } painting_ = moving;   // hover / press colours, last step included
        // Out: linear from the opacity shown, at the 200 ms pace (a half-entered hint takes half), the offset held.
        if (leaving_) { const float span = Layout::exitMs * fromAlpha_, u = span > 0 ? Motion::Clamp(Elapsed(now) / span) : 1; Place(fromAlpha_ * (1 - u), fromSlide_); if (u >= 1) HideNow(); return; }
        if (now >= until_ && !(locked_ && hold_ > 0) && !Holding()) { Leave(now); return; }
        const float u = Motion::Clamp(Elapsed(now) / Layout::enterMs), e = 1 - (1 - u) * (1 - u) * (1 - u);
        Place(fromAlpha_ + (1 - fromAlpha_) * e, fromSlide_ * (1 - e));
    }
    void PaintForTest() { Paint(); }
    bool RenderForTest(const std::wstring& root, const wchar_t* png, UINT dpi = 96) { return PopupKit::RenderPng(root, width_, Layout::height, dpi, png, surface_, [this] { Paint(); }); }
    float AlphaForTest() const { return alpha_; }
    float SlideForTest() const { return slide_; }
    bool LeavingForTest() const { return visible_ && leaving_; }
    HWND ExitWindowForTest() const { return exit_; }
    D2D1_RECT_F ExitBoxForTest() const { return ExitBox(); }
    RECT ExitRectForTest() const { return ExitRect(); }
    Tooltip::Tip& TipForTest() { return tip_; }
    void ExitHoverForTest(bool on) { exitHover_ = on; Interact(); }
};
} // namespace FullscreenHint
} // namespace NativeChrome
