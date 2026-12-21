#pragma once
#include "i18n.h"
// First-run onboarding window (Paper p-R-0 « Onboarding — fenêtre de lancement », boards « 1 » … « 7 »,
// 720 × 580, radius 12, canvas #171717, 1 px #FFFFFF1A hairline; board 6 is black and has no hairline).
// Every position, size, colour and text below is the Paper value (design/onboarding-values.md lists them with
// their node); coordinates are DIP in the window, origin at its top-left corner.
//
//   1 Bienvenue           HalftoneDots logo (animated: the dot lattice slides, src/onboarding-shaders.h)
//   2 Créer votre profil  name · icon strip · Teinte / Intensité, over the zoomed browser mock (live profile chip)
//   3 Importer vos données  browser and profile selects, « Favoris et dossiers » / « Historique »
//   4 Import en cours…    source logo → 19 ticks → GemSmoke logo; the mock shows the bookmarks bar
//   5 Import terminé !    5.1 the error state (what failed, why, « Réessayer »)
//   6 Mode Annotation     GrainGradient + the annotation illustration (only when the mode is compiled in); #125 v2 E2
//                         (Paper p-Y-0 1SWL-0): « Plus tard » / « Essayer en 1 minute » opens the mode's tutorial at its trial
//   7 the logo alone      closing transition: the window fades and the browser opens
//
// The flow is src/onboarding-flow.h (pure, unit-tested); this window draws it and turns input into its events.
// The host (src/onboarding-integration.h) does the real work behind Hooks: save the profile, list and read the
// import sources, write the language preference.
//
// Motion (Paper is silent; design skills): screen changes 220 ms — the old content fades out, the browser mock
// travels between its two framings (ease-out), the new content fades in; reduced motion: 120 ms, opacity only,
// shaders still. Hover 120 ms. Frames come from the display's clock (src/frame-clock.h), only while something
// moves and the window is visible.
// Small screen (QC Fenêtres 23, Paper « Proposition — QC Fenêtres 23 · Accueil sur petit écran »): the window is drawn
// smaller to keep 16 DIP of margin in the work area, never with a text under 12 DIP; if it still does not fit it gets
// shorter: the header (language, title, close) and the footer (buttons) stay, the middle scrolls (wheel, its bar, Tab).
// The footer's text (a reason, board 5.1's help) sits between the buttons on 2 lines at most, else above them.
// Keyboard: Tab / Maj+Tab through the controls then the buttons, Entrée = the focused control, else the main
// button; Espace toggles; ← → on the icon strip and the sliders (Maj 10, Page 30, Début / Fin); Échap leaves (in the
// name field, a first Échap puts back the name it had when the field took the focus, the next one leaves).
#include <windows.h>
#include <windowsx.h>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "chrome.h"
#include "native-ui.h"
#include "accessibility.h"
#include "tooltip.h"
#include "context-menu.h"
#include "frame-clock.h"
#include "profile-icons.h"
#include "profiles.h"
#include "ui-language.h"
#include "onboarding-flow.h"
#include "onboarding-model.h"
#include "onboarding-shaders.h"
#include "shader-layer.h"
#include "onboarding-kit.h"
#include "onboarding-tuning.h"
#include "onboarding-debug.h"
#include "onboarding-handoff.h"
#include "onboarding-dither.h"
#include "onboarding-parts.h"   // header, footer buttons, board 6's gradient and illustration: shared with src/annotation-onboarding.h

namespace NativeChrome {
namespace OnboardingUI {

namespace K = OnboardingKit;
using Onboarding::Screen;

namespace Layout {
inline constexpr float width = 720, height = 580, radius = 12;
inline constexpr float barTop = 530, barLeft = 20, barRight = 700, button = 32, buttonPad = 12, buttonRadius = 6;   // boards 1 – 5.1
inline constexpr float headerTop = 11, langLeft = 13, closeLeft = 679, control = 28;
inline constexpr float titleCentre = 360, titleTop = 17.4f;
// Board 2 (1C5U-0: the row overflows its box by 17, centred: starts at 23.5).
inline constexpr float rowLeft = 23.5f, labelTop = 441, fieldTop = 465, fieldW = 83, fieldH = 32;
inline constexpr float stripLeft = 131.5f, stripW = 140, cell = ProfileIcons::Picker::cell, cellPitch = 36, stripFade = 53;
// PROVISIONAL (the card F · A draws Réglages' grid only, not this strip): a profile's old icon gets its own cell at the
// strip's start, then the card's rule (1 wide, white 10 %, 8 on each side) as high as the strip's one row; the new ones follow.
inline constexpr float oldLead = cell + ProfileIcons::Picker::oldGap + ProfileIcons::Picker::oldRule + ProfileIcons::Picker::oldGap;
inline constexpr float laneLabel = 296.5f, track = 370.5f, trackW = 282, trackH = 10, thumbW = 4, thumbH = 20, valueLeft = 660.5f, valueW = 36;
inline constexpr float hueRow = 445, intensityRow = 473, row = 24;
// Boards 3 – 5.1.
inline constexpr float selectsTop = 417, selectH = 32, browserW = 228, profileW = 160, selectGap = 12, checksTop = 489;
inline constexpr float flowTop = 456, flowH = 57, flowLeft = 166.5f, logoBox = 51, logo = 42, tick = 2, tickH = 16, tickPitch = 14, gemW = 58, gemH = 57;
inline constexpr int ticks = 19;
// Browser mock (1180-unit layout): board 2 at (72, 99) 2521 wide, boards 3 – 5.1 at (18, 48) 1383 wide.
inline constexpr float mockUnits = 1180, mockPlainUnits = 600, mockPlainH = 440, mockWideUnits = 1383, mockWideShown = 703, mockWideH = 516;
}

// BrowserSource, BrowserProfile, ImportPick, ImportOutcome: src/onboarding-model.h.

struct Hooks {
    std::function<Profiles::NameError(const Profiles::Profile&)> saveProfile;     // « Continuer » on board 2: None = saved
    std::function<SaveFailure()> saveFailure;   // after saveProfile answered None: why nothing was written (None: it was)
    // The import sources of board 3. Called on a WORKER thread (listing browsers, profiles and logos takes time and
    // must never hold the window): as soon as the window opens, and again after a language change.
    std::function<std::vector<BrowserSource>()> sources;
    // Starts the read of `pick` (worker thread); answers later with Window::ImportFinished(token, …) on the UI
    // thread. False: nothing started (file dialog cancelled, source gone).
    std::function<bool(unsigned token, const ImportPick& pick, bool bookmarks, bool history)> startImport;
    std::function<void(I18n::Locale)> language;                                   // persist the choice
    std::function<void(WPARAM, LPARAM)> message;                                  // Window::HostMessage posted by the host's worker
    std::function<void(HWND)> created;                                            // the window exists (where the worker posts)
    std::function<void(const std::wstring&)> log;                                 // a line for the browser's log
};
struct Options {
    Profiles::Profile seed;                       // the draft the profile board starts from
    bool annotation = true, reduced = false;
    bool debug = false;                           // « --onboarding-debug »: the tuning panel of the 2 → 3 transition
    std::wstring tuningFile;                      // debug only: where the panel keeps its values
    OnboardingHandoff::Stage* stage = nullptr;    // the host's stage for the hand-off to the browser (null: the window just fades)
    Hooks hooks;
};
struct Result { Onboarding::Ending ending = Onboarding::Ending::Skipped; bool annotate = false, profileSaved = false, handedOff = false; };   // handedOff: the stage is playing the window's exit, the browser takes its turn on it

// The strip shows the icons in the board's order (briefcase, house, heart; the graduation cap is no longer offered,
// a2TAL), then the others.
inline const std::vector<int>& IconOrder() {
    static const std::vector<int> order = [] {
        std::vector<int> v;
        for (const wchar_t* key : {L"briefcase", L"house", L"heart"}) v.push_back(ProfileIcons::IndexOf(key));
        for (int i = 0; i < ProfileIcons::count; ++i) if (std::find(v.begin(), v.end(), i) == v.end()) v.push_back(i);
        return v;
    }();
    return order;
}
// The glyph of a source that has no logo of its own (assets\\icons): the HTML bookmarks file is a file, anything
// else the globe — the same two names Réglages › « Importer depuis un navigateur… » gives its list.
inline const wchar_t* SourceIcon(const BrowserSource& s) { return s.file ? L"file" : L"favicon"; }
// The draft of a first run: the board's sample look (heart, 200°, 88 %) under the default profile's name.
inline Profiles::Profile PaperSeed(const std::wstring& id, const std::wstring& name) {
    Profiles::Profile p; p.id = id; p.name = name; p.icon = L"heart"; p.hue = K::PaperHue; p.intensity = K::PaperChroma; p.neutral = false; return p;
}

class Window {
public:
    enum Id : int { None = 0, Lang = 1, Close = 2, Primary = 10, Back = 11, SkipAll = 12, SkipStep = 13, Cancel = 14, Decline = 15, Unsaved = 16,
                    Name = 20, Hue = 21, Intensity = 22, Icons = 23, Browser = 30, Profile = 31, CheckBookmarks = 32, CheckHistory = 33, IconBase = 100 };
    static constexpr UINT FrameMessage = WM_APP + 0x4F0, HostMessage = WM_APP + 0x4F1, ReplayDoneMessage = WM_APP + 0x4F2, SourcesMessage = WM_APP + 0x4F3;
    static constexpr float TextGamma = OnboardingParts::TextGamma, TextContrast = OnboardingParts::TextContrast;
    static constexpr float WelcomeRaise = 35.5f / 721;   // (579 - 508) / 2 over the picture box
    // QC Fenêtres 23: the window on a work area of workW × workH DIP: k the scale (down to 85.7 % from 125 %, never under
    // 100 % of the pixels: the texts stay at 12 DIP at least), height the window's height in the boards' units.
    // 1366 × 768 at 150 % (911 × 464 DIP): k 0.857, 617 × 432. 1024 × 600 at 100 % (552 DIP): k 1, 720 × 520.
    struct Fit { float k = 1, height = Layout::height; };
    static Fit FitFor(UINT dpi, float workW, float workH) {
        const float kFit = std::min({1.f, (workH - 32) / Layout::height, (workW - 32) / Layout::width});
        const float lowest = std::max(96.f / static_cast<float>(dpi ? dpi : 96), 12.f / 14);
        Fit f; f.k = std::min(1.f, std::max(kFit, lowest));
        f.height = std::clamp(std::floor((workH - 32) / f.k), MinHeight, Layout::height);
        return f;
    }
private:
    struct Item { int id; D2D1_RECT_F r; };
    using Layer = Onboarding::Shaders::Layer;   // src/shader-layer.h (shared with the Réglages card)
    enum LayerId { HalftoneWelcome = 0, HalftoneOutro = 1, Gem = 2, Grain = 3, LayerCount = 4 };

    HINSTANCE instance_ = nullptr; HWND hwnd_ = nullptr, edit_ = nullptr; HFONT editFont_ = nullptr; HBRUSH editBrush_ = nullptr; UINT editDpi_ = 0;
    std::wstring root_; Chrome chrome_; Chrome* c_ = &chrome_; Accessibility::Bridge uia_; ContextMenu::Menu menu_; FrameClock::Clock clock_; bool clockOk_ = false;
    K::Glyphs glyphs_; Onboarding::Shaders::Renderer gpu_; bool gpuTried_ = false; Layer layers_[LayerCount];
    Onboarding::Flow flow_; Options options_; Profiles::Profile draft_; Profiles::NameError nameError_ = Profiles::NameError::None;
    std::wstring nameAtFocus_;   // QC Fenêtres 27: the name when the field took the focus (a first Échap puts it back)
    SaveFailure saveFailure_ = SaveFailure::None;   // QC Fenêtres 21: the profile was not written (until a try succeeds or the name changes)
    std::vector<BrowserSource> sources_; bool sourcesLoaded_ = false; ImportPick pick_; std::wstring errorDetail_;
    bool errorLasting_ = false;   // board 5.1: the cause stays (QC Fenêtres 20): no Retour, the main button picks another browser
    std::vector<Item> items_; Screen arranged_ = Screen::Welcome;   // whose boxes items_ holds
    UINT dpi_ = 96; bool done_ = false, keyboard_ = false, offscreen_ = false, syncingEdit_ = false, menuOpen_ = false;
    // QC Fenêtres 23: k_ the window's scale (1: the boards' size), height_ its height in the boards' units (580: whole),
    // scroll_ how far the middle is scrolled up from its bottom (0: the fields in view), the footer's extra row (its text
    // above the buttons) easing from footerFrom_ to footerTo_. pass_: the band being drawn when the window is cut in three.
    float k_ = 1, height_ = Layout::height, scroll_ = 0, footerFrom_ = 0, footerTo_ = 0, editK_ = 0, dragFrom_ = 0, dragScroll_ = 0;
    Motion::Time footerAt_{}; bool scrollDragging_ = false;
    enum class Pass { All, Header, Middle, Footer }; Pass pass_ = Pass::All;
    int focus_ = None, hover_ = None, pressed_ = None, dragging_ = None;
    std::map<int, float> glow_; float iconScroll_ = 0, iconScrollTarget_ = 0;
    // The seed's icon when it is no longer offered ("" none): it keeps its own cell (slot OldSlot) for as long as this
    // window lasts, selected until another icon is chosen, so the stored key never changes without a choice.
    std::wstring oldIcon_;
    Motion::Time opened_{}, lastStep_{}, changed_{}, left_{}, outroStart_{}, importStarted_{}, importAnsweredAt_{};
    Screen shown_ = Screen::Welcome, from_ = Screen::Welcome; bool changing_ = false, entering_ = false, leaving_ = false;
    unsigned importToken_ = 0; bool importAnswered_ = false; float importAtAnswer_ = 0, progressForTest_ = -1; ImportOutcome pending_;
    double secondsForTest_ = -1;
    Onboarding::Tuning::Values tuning_ = Onboarding::Tuning::Defaults(); OnboardingDebug::Panel panel_;
    std::vector<BarItem> bar_; Motion::Time barAt_{};   // the imported bookmarks bar shown in the mock (boards 4 – 5.1)
    // The end of the flow (board 7): the logo's exit inside the dot field, then the hand-off of the window.
    Motion::Time exitAt_{}; bool exitRunning_ = false, handedOff_ = false; float logoScale_ = 1, logoAlpha_ = 1;
    // Board 6's dither (src/onboarding-dither.h, src/onboarding-parts.h): rastered on the CPU at the device's pixels.
    OnboardingParts::TrameLayer trame_;
    void DropTrame() { trame_.Drop(); }
    void ShadeTrame(ID2D1RenderTarget* t, Motion::Time now) { trame_.Shade(t, ShaderSeconds(now), tuning_[Onboarding::Tuning::Trame], now); }
    // Review panel: a transition replayed for the eye only (the flow does not move), or the hand-off on a stand-in.
    bool replaying_ = false, exitReplay_ = false; Motion::Time replayUntil_{}; OnboardingHandoff::Stage previewStage_;

    // ---- small helpers ----
    float Scale() const { return dpi_ / 96.f * k_; }   // DIP of the boards' units on this screen, in device pixels per 96
    // ---- QC Fenêtres 23: header 0 – 48, footer 66 (+ its text row), the middle in between scrolls ----
    static constexpr float HeaderH = 48, FooterH = 66, FooterGap = 10, FadeH = 24, MinHeight = 240;
    float TextFloorNow() const { return k_ < 1 ? 12 / k_ : 0; }   // texts never under 12 DIP: 14 → 12, the 12s stay 12
    bool FooterMoving(Motion::Time now) const { return footerFrom_ != footerTo_ && !offscreen_ && !options_.reduced && Ms(footerAt_, now) < 220; }
    float FooterExtra() const { const auto now = Motion::Now(); return FooterMoving(now) ? footerFrom_ + (footerTo_ - footerFrom_) * EaseOut(Ms(footerAt_, now) / 220.f) : footerTo_; }
    float MiddleBottom() const { return height_ - FooterH - FooterExtra(); }
    float Overflow() const { return std::max(0.f, Layout::height - height_ + FooterExtra()); }   // what the middle cannot show
    bool Banded() const { return Overflow() > .01f; }
    float MiddleShift() const { return MiddleBottom() - (Layout::height - FooterH) + scroll_; }   // a board's y to the window's, in the middle
    float FooterShift() const { return height_ - Layout::height; }   // the footer keeps the window's bottom
    enum class Band { Header, Middle, Footer };
    static Band BandOf(int id) { return id == Lang || id == Close ? Band::Header : id >= Primary && id <= Unsaved ? Band::Footer : Band::Middle; }
    float ShiftOf(int id) const { if (!Banded()) return 0; const Band b = BandOf(id); return b == Band::Header ? 0 : b == Band::Footer ? FooterShift() : MiddleShift(); }
    D2D1_RECT_F OnWindow(int id, D2D1_RECT_F r) const { const float d = ShiftOf(id); return {r.left, r.top + d, r.right, r.bottom + d}; }
    void SetFooter(float extra) {
        if (std::fabs(extra - footerTo_) < .01f) return;
        footerFrom_ = FooterExtra(); footerTo_ = extra; footerAt_ = Motion::Now(); RequestFrame();
    }
    void ScrollTo(float to) {
        const float s = std::clamp(to, 0.f, Overflow()); if (std::fabs(s - scroll_) < .01f) return;
        scroll_ = s; if (edit_ && IsWindowVisible(edit_)) PlaceEdit(); Invalidate();
    }
    // Tab (or a click) on a control of the middle brings it into view, 8 clear of the band's edges.
    void Reveal(int id) {
        if (!Banded() || BandOf(id) != Band::Middle) return;
        const auto r = id == Icons ? Strip() : Rect(id); if (r.bottom <= r.top) return;
        const float top = r.top + MiddleShift(), bottom = r.bottom + MiddleShift(); float to = scroll_;
        if (top < HeaderH + 8) to += HeaderH + 8 - top; else if (bottom > MiddleBottom() - 8) to -= bottom - (MiddleBottom() - 8);
        ScrollTo(to);
    }
    struct Knob { float top, length; };
    Knob ScrollThumb() const { const float band = MiddleBottom() - HeaderH, over = Overflow(), len = std::max(24.f, band * band / (band + over)); return {HeaderH + (band - len) * (over > 0 ? 1 - scroll_ / over : 1), len}; }
    bool OnScrollbar(float x, float y) const { return Banded() && x >= Layout::width - 12 && y >= HeaderH && y < MiddleBottom(); }
    int Px(float dip) const { return static_cast<int>(std::lround(dip * Scale())); }
    static float Ms(Motion::Time from, Motion::Time to) { return static_cast<float>(std::chrono::duration<double, std::milli>(to - from).count()); }
    static float EaseOut(float u) { u = Motion::Clamp(u); const float v = 1 - u; return 1 - v * v * v * v; }   // ≈ cubic-bezier(.23, 1, .32, 1)
    static bool In(D2D1_RECT_F r, float x, float y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }
    static D2D1_RECT_F Box(float x, float y, float w, float h) { return {x, y, x + w, y + h}; }
    // The boards' flex layout lands on half pixels (23.5, 131.5 …); like the engine that drew them, boxes start
    // on a device pixel (half up: 23.5 is 24 at 100 %).
    float Sx(float dip) const { const float s = Scale(); return std::floor(dip * s + .5f) / s; }
    void Invalidate() { if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE); }
    bool Annotation(Screen s) const { return s == Screen::Annotation; }
    // Board 6 has no border: its content sits one DIP up and left of the bordered boards.
    D2D1_POINT_2F Nudge(Screen s) const { return Annotation(s) ? D2D1::Point2F(-1, -1) : D2D1::Point2F(0, 0); }
    const BrowserSource* Source() const { return pick_.browser >= 0 && pick_.browser < static_cast<int>(sources_.size()) ? &sources_[static_cast<std::size_t>(pick_.browser)] : nullptr; }
    const BrowserProfile* SourceProfile() const { const auto* s = Source(); return s && pick_.profile >= 0 && pick_.profile < static_cast<int>(s->profiles.size()) ? &s->profiles[static_cast<std::size_t>(pick_.profile)] : nullptr; }
    bool HasBookmarks() const { const auto* s = Source(); if (!s || !s->available) return false; if (s->file) return true; const auto* p = SourceProfile(); return p && p->bookmarks; }
    bool HasHistory() const { const auto* s = Source(); if (!s || !s->available || s->file) return false; const auto* p = SourceProfile(); return p && p->history; }
    bool ProfileSelectShown() const { const auto* s = Source(); return s && s->profiles.size() > 1; }
    void SyncImport() { const auto* s = Source(); flow_.SetSourceAvailable(s && s->available); flow_.SetCategories(pick_.bookmarks && HasBookmarks(), pick_.history && HasHistory()); }
    // The sources are listed off the UI thread and adopted when they arrive (SourcesMessage). Until then board 3
    // shows its select with « Recherche des navigateurs… » and nothing to import. Tests (no window): at once.
    unsigned sourcesAsked_ = 0; bool sourcesLoading_ = false; float slowestChangeMs_ = 0, slowestFrameMs_ = 0; unsigned frames_ = 0;
    // SEC-26: the list comes back in this shared slot; SourcesMessage only wakes the window (no pointer in a message).
    struct SourcesSlot { std::mutex lock; std::vector<BrowserSource> found; unsigned asked = 0; bool ready = false; };
    std::shared_ptr<SourcesSlot> sourcesSlot_ = std::make_shared<SourcesSlot>();
    struct SourcesJob { std::function<std::vector<BrowserSource>()> list; HWND window; unsigned asked; std::shared_ptr<SourcesSlot> slot; };
    void RequestSources() {
        if (offscreen_ || !hwnd_ || !options_.hooks.sources) { LoadSources(); return; }
        auto* job = new SourcesJob{options_.hooks.sources, hwnd_, ++sourcesAsked_, sourcesSlot_}; sourcesLoading_ = true;
        HANDLE thread = CreateThread(nullptr, 0, [](LPVOID p) -> DWORD {
            std::unique_ptr<SourcesJob> j(static_cast<SourcesJob*>(p));
            auto found = j->list();
            { std::lock_guard<std::mutex> hold(j->slot->lock); if (j->asked >= j->slot->asked) { j->slot->found = std::move(found); j->slot->asked = j->asked; j->slot->ready = true; } }
            PostMessageW(j->window, SourcesMessage, j->asked, 0);   // the window may be gone: the slot is shared
            return 0;
        }, job, 0, nullptr);
        if (!thread) { delete job; sourcesLoading_ = false; LoadSources(); return; }
        CloseHandle(thread);
    }
    void LoadSources() { AdoptSources(options_.hooks.sources ? options_.hooks.sources() : std::vector<BrowserSource>{}); }
    void AdoptSources(std::vector<BrowserSource> found) {
        sources_ = std::move(found); sourcesLoaded_ = true; sourcesLoading_ = false;
        if (!Source() || !Source()->available) { pick_.browser = -1; pick_.profile = 0; for (std::size_t i = 0; i < sources_.size(); ++i) if (sources_[i].available) { pick_.browser = static_cast<int>(i); break; } }
        if (!SourceProfile()) pick_.profile = 0;
        SyncImport();
    }
    static constexpr int OldSlot = ProfileIcons::count;   // the old icon's cell (key IconBase + OldSlot)
    bool HasOld() const { return !oldIcon_.empty(); }
    void Seed(const Profiles::Profile& p) {
        draft_ = p; oldIcon_ = ProfileIcons::Known(p.icon.c_str()) && !ProfileIcons::Offered(p.icon.c_str()) ? p.icon : std::wstring();
    }
    int IconSlot() const {
        if (HasOld() && draft_.icon == oldIcon_) return OldSlot;
        const int index = ProfileIcons::IndexOf(draft_.icon.c_str()); const auto& o = IconOrder(); for (std::size_t i = 0; i < o.size(); ++i) if (o[i] == index) return static_cast<int>(i); return 0;
    }
    int SlotIcon(int slot) const { return slot == OldSlot ? ProfileIcons::IndexOf(oldIcon_.c_str()) : IconOrder()[static_cast<std::size_t>(slot)]; }   // index in ProfileIcons::all
    float SlotX(int slot) const { return slot == OldSlot ? 0 : (HasOld() ? Layout::oldLead : 0) + slot * Layout::cellPitch; }   // from the strip's start, unscrolled
    float IconScrollMax() const { return SlotX(ProfileIcons::count - 1) + Layout::cell - Layout::stripW; }
    void RevealIcon(bool animate) {
        // The selected cell stays clear of the fades: one cell from either end, unless it is the first or the last.
        const int slot = IconSlot(); const bool first = slot == OldSlot || (!HasOld() && slot == 0);
        const float x = SlotX(slot), lo = first ? 0 : Layout::cellPitch, hi = Layout::stripW - Layout::cell - (slot == ProfileIcons::count - 1 ? 0 : Layout::cellPitch);
        float target = iconScrollTarget_;
        if (x - target < lo) target = x - lo; else if (x - target > hi) target = x - hi;
        iconScrollTarget_ = std::clamp(target, 0.f, IconScrollMax());
        if (!animate || options_.reduced || offscreen_) iconScroll_ = iconScrollTarget_; else RequestFrame();
    }

    // ---- geometry of the interactive parts (items_) ----
    K::Font Label() const { return {14, 20, 500, 0}; }
    float ButtonWidth(const std::wstring& label, int weight) { return OnboardingParts::ButtonWidth(*c_, label, weight); }
    D2D1_RECT_F LangBox(Screen s) { const auto n = Nudge(s); const float w = OnboardingParts::LanguageWidth(*c_); return Box(Layout::langLeft + n.x, Layout::headerTop + n.y, w, Layout::control); }
    D2D1_RECT_F CloseBox(Screen s) const { const auto n = Nudge(s); return Box(Layout::closeLeft + n.x - n.x * 2, Layout::headerTop + n.y, Layout::control, Layout::control); }
    D2D1_RECT_F NameField() const { return Box(Sx(Layout::rowLeft), Layout::fieldTop, Layout::fieldW, Layout::fieldH); }
    D2D1_RECT_F Strip() const { return Box(Sx(Layout::stripLeft), Layout::fieldTop, Layout::stripW, Layout::cell); }
    D2D1_RECT_F Cell(int slot) const { return Box(Sx(Layout::stripLeft) + SlotX(slot) - iconScroll_, Layout::fieldTop, Layout::cell, Layout::cell); }
    D2D1_RECT_F OldRule() const { return Box(Sx(Layout::stripLeft) + Layout::cell + ProfileIcons::Picker::oldGap - iconScroll_, Layout::fieldTop, ProfileIcons::Picker::oldRule, Layout::cell); }
    D2D1_RECT_F Track(int which) const { const float top = which == Hue ? Layout::hueRow : Layout::intensityRow; return Box(Sx(Layout::track), top + (Layout::row - Layout::trackH) / 2, Layout::trackW, Layout::trackH); }
    D2D1_RECT_F Lane(int which) const { const float top = which == Hue ? Layout::hueRow : Layout::intensityRow; return Box(Sx(Layout::track), top, Layout::trackW, Layout::row); }
    float Fraction(int which) const { return which == Hue ? draft_.hue / 359.f : K::IntensityPercent(draft_) / 100.f; }
    D2D1_RECT_F Thumb(int which) const { const auto t = Track(which); const float x = std::round(Fraction(which) * (Layout::trackW - Layout::thumbW)), cy = (t.top + t.bottom) / 2; return Box(t.left + x, cy - Layout::thumbH / 2, Layout::thumbW, Layout::thumbH); }
    D2D1_RECT_F BrowserSelect() const { const float total = ProfileSelectShown() ? Layout::browserW + Layout::selectGap + Layout::profileW : Layout::browserW; return Box(360 - total / 2, Layout::selectsTop + 24, Layout::browserW, Layout::selectH); }
    D2D1_RECT_F ProfileSelect() const { const auto b = BrowserSelect(); return Box(b.right + Layout::selectGap, b.top, Layout::profileW, Layout::selectH); }
    struct Checks { D2D1_RECT_F bookmarks, history; float labelB, labelH; };
    Checks CheckBoxes() {
        const float w1 = K::Width(*c_, TR(onboarding_import_bookmarks), Label()), w2 = K::Width(*c_, TR(import_item_history), Label());
        const float total = 16 + 7 + w1 + 20 + 16 + 7 + w2, left = 360 - total / 2, top = Layout::checksTop;
        Checks c; c.bookmarks = Box(left, top, 16 + 7 + w1, 24); c.history = Box(left + 16 + 7 + w1 + 20, top, 16 + 7 + w2, 24); c.labelB = w1; c.labelH = w2; return c;
    }
    struct ButtonSpec { int id; std::wstring label; bool accent; };
    std::vector<ButtonSpec> LeftButtons(Screen s) {
        switch (s) {
        case Screen::Welcome: return {{SkipAll, TR(onboarding_skip_browse), false}};
        case Screen::Profile:   // QC Fenêtres 21: a passing failure keeps « Continuer sans enregistrer » beside Retour
            if (saveFailure_ == SaveFailure::Busy) return {{Back, TR(common_back), false}, {Unsaved, TR(onboarding_continue_unsaved), false}};
            return {{Back, TR(common_back), false}};
        case Screen::ImportPick: return {{Back, TR(common_back), false}, {SkipStep, TR(onboarding_skip), false}};
        case Screen::ImportRunning: return {{Cancel, TR(common_cancel), false}};
        case Screen::ImportError:   // QC Fenêtres 20: a passing cause can go back to board 3; a lasting one does it with its main button
            if (errorLasting_) return {{SkipStep, TR(onboarding_skip), false}};
            return {{Back, TR(common_back), false}, {SkipStep, TR(onboarding_skip), false}};
        case Screen::Annotation: return {{Decline, TR(common_later), false}};   // #125 v2 E2 (Paper 1SWL-0): « Plus tard »
        default: return {};
        }
    }
    std::wstring PrimaryLabel(Screen s) {
        switch (s) {
        case Screen::Welcome: return TR(onboarding_start);
        case Screen::Profile: return saveFailure_ == SaveFailure::Busy ? TR(onboarding_retry) : saveFailure_ == SaveFailure::Denied ? TR(onboarding_continue_unsaved) : TR(onboarding_continue);
        case Screen::ImportDone: return TR(onboarding_continue);
        case Screen::ImportPick: return TR(onboarding_import_action);
        case Screen::ImportError: return errorLasting_ ? TR(onboarding_choose_browser) : TR(onboarding_retry);
        case Screen::Annotation: return TR(onboarding_try_minute);   // #125 v2 E2: « Essayer en 1 minute » (the tutorial, once the browser is up)
        default: return L"";
        }
    }
    // Boards 1 and 6 set their buttons in Medium, the others in SemiBold.
    static int ButtonWeight(Screen s) { return s == Screen::Welcome || s == Screen::Annotation ? 500 : 600; }
    std::vector<Item> ButtonBoxes(Screen s) {
        std::vector<Item> out; const auto n = Nudge(s); const float top = Layout::barTop - n.y; float x = Layout::barLeft + n.x; const int weight = ButtonWeight(s);
        for (const auto& b : LeftButtons(s)) { const float w = ButtonWidth(b.label, weight); out.push_back({b.id, Box(x, top, w, Layout::button)}); x += w + 8; }
        const std::wstring primary = PrimaryLabel(s);
        if (!primary.empty()) {
            const float w = ButtonWidth(primary, weight);
            out.push_back({Primary, s == Screen::ImportDone ? Box(360 - w / 2, top, w, Layout::button) : Box(Layout::barRight - n.x - w, top, w, Layout::button)});
        }
        return out;
    }
    void Arrange() { Arrange(flow_.screen()); }
    void Arrange(Screen s) {
        const K::TextFloorScope textFloor(TextFloorNow());
        items_.clear(); arranged_ = s;
        if (s == Screen::Closed || s == Screen::Outro) return;
        if (s == Screen::Profile) {
            items_.push_back({Name, NameField()});
            if (HasOld()) items_.push_back({IconBase + OldSlot, Cell(OldSlot)});
            for (int i = 0; i < ProfileIcons::count; ++i) items_.push_back({IconBase + i, Cell(i)});
            items_.push_back({Hue, Lane(Hue)}); items_.push_back({Intensity, Lane(Intensity)});
        }
        if (s == Screen::ImportPick) {
            items_.push_back({Browser, BrowserSelect()});
            if (ProfileSelectShown()) items_.push_back({Profile, ProfileSelect()});
            const auto c = CheckBoxes(); items_.push_back({CheckBookmarks, c.bookmarks}); items_.push_back({CheckHistory, c.history});
        }
        for (const auto& b : ButtonBoxes(s)) items_.push_back(b);
        items_.push_back({Lang, LangBox(s)}); items_.push_back({Close, CloseBox(s)});
        if (s == flow_.screen()) SetFooter(FooterRowFor(s));
    }
    // QC Fenêtres 23, the footer's text (a refused name, a profile not saved, board 5.1's help): between the buttons on
    // 2 lines at most, else above them on the whole width (a second row, 10 above the buttons, the middle shorter).
    struct FooterText { std::wstring text; D2D1_RECT_F between{}; bool chip = false; };
    static K::Font FooterFont() { return {12, 16, 400, 0}; }
    bool FooterTextOf(Screen s, FooterText& out) const {
        if (s == Screen::Profile && nameError_ != Profiles::NameError::None) { const auto b = Rect(Back); out.text = NameErrorText(); out.between = {b.right + 12, b.top, Rect(Primary).left - 12, b.bottom}; return Placed(b); }
        if (s == Screen::Profile && saveFailure_ != SaveFailure::None) { out.text = SaveFailureText(); out.between = SaveFailureBox(); return Placed(Rect(Back)); }
        if (s == Screen::ImportError) { const auto skip = Rect(SkipStep); out.text = TR(onboarding_import_later); out.between = {skip.right + 4, skip.top, Rect(Primary).left - 12, skip.bottom}; out.chip = true; return Placed(skip); }
        return false;
    }
    static float TextRoom(const FooterText& f, float width) { return f.chip ? width - (8 + 14 + 4) - 8 : width; }   // the chip: info glyph on the left, 8 on the right
    float LinesOf(const std::wstring& text, float width) { const K::Font f = FooterFont(); return K::WrappedHeight(*c_, text, width, f) / K::Floored(f).line; }
    bool FooterAbove(const FooterText& f) { return LinesOf(f.text, TextRoom(f, f.between.right - f.between.left)) > 2.01f; }
    float FooterRowFor(Screen s) {
        FooterText f; if (!FooterTextOf(s, f) || !FooterAbove(f)) return 0;
        return K::WrappedHeight(*c_, f.text, TextRoom(f, Layout::barRight - Layout::barLeft), FooterFont()) + FooterGap;
    }
    void DrawFooterText(Screen s, float alpha) {
        if (pass_ == Pass::Header || pass_ == Pass::Middle) return;
        FooterText f; if (!FooterTextOf(s, f)) return;
        const K::Font font = FooterFont(); const float line = K::Floored(font).line;
        const bool above = FooterAbove(f);
        const float room = TextRoom(f, above ? Layout::barRight - Layout::barLeft : f.between.right - f.between.left), h = K::WrappedHeight(*c_, f.text, room, font);
        if (!f.chip) {   // a reason, in danger: centred on the button row, or above the buttons
            const D2D1_RECT_F box = above ? D2D1_RECT_F{Layout::barLeft, f.between.top - FooterGap - h, Layout::barRight, f.between.top - FooterGap}
                                          : D2D1_RECT_F{f.between.left, (f.between.top + f.between.bottom - h) / 2, f.between.right, (f.between.top + f.between.bottom + h) / 2};
            K::Text(*c_, f.text, box, font, K::Col(K::Token::danger, alpha), DWRITE_TEXT_ALIGNMENT_LEADING, true);
            return;
        }
        // 1CES-0: canvas chip, radius 8, padding 6 / 8, gap 4, 4 after « Passer »; on two lines it grows from the row's centre.
        const float textW = std::min(K::Width(*c_, f.text, font), room), chipH = h + 12;
        const D2D1_RECT_F chip = above ? Box(Layout::barLeft - 8, f.between.top - FooterGap - h - 6, 8 + 14 + 4 + textW + 8, chipH)
                                       : Box(f.between.left, (f.between.top + f.between.bottom) / 2 - chipH / 2, 8 + 14 + 4 + textW + 8, chipH);
        K::Fill(*c_, chip, 8, K::Col(K::Token::canvas, alpha));
        glyphs_.Fill(*c_, K::Path::info, Box(chip.left + 8, chip.top + 7 + (line - 16) / 2, 14, 14), 112, PopupKit::White(.6f * alpha));
        K::Text(*c_, f.text, {chip.left + 26, chip.top + 6, chip.left + 26 + textW + 1, chip.bottom}, font, PopupKit::White(.6f * alpha), DWRITE_TEXT_ALIGNMENT_LEADING, true);
    }
    D2D1_RECT_F Rect(int id) const { for (const auto& i : items_) if (i.id == id) return i.r; return {}; }
    bool Enabled(int id) const {
        if (replaying_) return true;   // a replayed board is shown as it looks, whatever the flow's state
        if (flow_.screen() == Screen::ImportPick) {
            if (id == Primary) return flow_.CanImport();
            if (id == CheckBookmarks) return HasBookmarks();
            if (id == CheckHistory) return HasHistory();
            if (id == Browser) return !sources_.empty();
        }
        if (flow_.screen() == Screen::ImportRunning && id == Cancel) return !importAnswered_;
        return true;
    }
    int Hit(float x, float y) const {
        if (replaying_) return None;
        const bool banded = Banded();
        for (auto it = items_.rbegin(); it != items_.rend(); ++it) {
            if (!In(OnWindow(it->id, it->r), x, y)) continue;
            if (banded && BandOf(it->id) == Band::Middle && (y < HeaderH || y >= MiddleBottom())) continue;   // under the header or the footer
            if (it->id >= IconBase && !In(OnWindow(Icons, Strip()), x, y)) continue;
            return Enabled(it->id) ? it->id : None;
        }
        return None;
    }
    std::vector<int> TabOrder() const {
        std::vector<int> o; const Screen s = flow_.screen();
        if (s == Screen::Profile) o = {Name, Icons, Hue, Intensity};
        if (s == Screen::ImportPick) { o.push_back(Browser); if (ProfileSelectShown()) o.push_back(Profile); o.push_back(CheckBookmarks); o.push_back(CheckHistory); }
        for (const auto& i : items_) if (i.id >= Primary && i.id <= Unsaved) o.push_back(i.id);
        if (s != Screen::Outro && s != Screen::Closed) { o.push_back(Lang); o.push_back(Close); }
        o.erase(std::remove_if(o.begin(), o.end(), [this](int id) { return !Enabled(id); }), o.end());
        return o;
    }

    // ---- time ----
    void RequestFrame() {
        if (!hwnd_ || offscreen_) return;
        if (clockOk_) clock_.Request(); else SetTimer(hwnd_, 1, 16, nullptr);
    }
    bool Visible() const { return hwnd_ && IsWindowVisible(hwnd_) && !IsIconic(hwnd_); }
    bool ShaderOn(Screen s) const { return s == Screen::Welcome || s == Screen::Outro || s == Screen::Annotation || s == Screen::ImportRunning || s == Screen::ImportDone || s == Screen::ImportError; }
    bool ShadersLoop() const { return !offscreen_ && Onboarding::ShaderLoops(options_.reduced, gpu_.Animated(), Visible(), hwnd_ && IsIconic(hwnd_)) && (ShaderOn(shown_) || (changing_ && ShaderOn(from_))); }
    // Board 2 <-> board 3: the tunable timeline (src/onboarding-tuning.h). Reduced motion keeps the plain fade.
    bool Tuned() const { return changing_ && !options_.reduced; }
    const Onboarding::Tuning::Row& Tune() const { return tuning_[Onboarding::Tuning::Between(from_, shown_)]; }
    float Change(Motion::Time now) const {
        if (!changing_) return 1.f;
        return Motion::Clamp(Ms(changed_, now) / (Tuned() ? Onboarding::Tuning::TotalMs(Tune()) : static_cast<float>(Onboarding::TransitionMs(options_.reduced))));
    }
    float BarShown(Motion::Time now) const { return bar_.empty() ? 0.f : offscreen_ || options_.reduced ? 1.f : Motion::Clamp(Ms(barAt_, now) / 300.f); }
    float BarItemShown(std::size_t i, Motion::Time now) const { return offscreen_ || options_.reduced ? 1.f : Motion::Clamp((Ms(barAt_, now) - 120 - 40.f * i) / 220.f); }
    bool BarArriving() const { return !bar_.empty() && !offscreen_ && Ms(barAt_, Motion::Now()) < 400 + 40.f * bar_.size(); }
    double ShaderSeconds(Motion::Time now) const {
        if (secondsForTest_ >= 0) return secondsForTest_;
        if (offscreen_ || options_.reduced || !gpu_.Animated()) return 0;
        return std::chrono::duration<double>(now - opened_).count();
    }
    float Progress(Motion::Time now) const {
        if (progressForTest_ >= 0) return progressForTest_;
        const float run = .9f * (1 - std::exp(-Ms(importStarted_, importAnswered_ ? importAnsweredAt_ : now) / 1200.f));
        if (!importAnswered_) return run;
        return importAtAnswer_ + (1 - importAtAnswer_) * EaseOut(Ms(importAnsweredAt_, now) / 250.f);
    }
    // Something other than a shader loop is in motion (every tick is a new picture).
    bool Animating() const {
        if (changing_ || entering_ || leaving_ || replaying_ || exitRunning_ || FooterMoving(Motion::Now())) return true;
        if (std::fabs(iconScroll_ - iconScrollTarget_) > .01f) return true;
        if (flow_.screen() == Screen::ImportRunning || BarArriving()) return true;
        for (const auto& g : glow_) { const float want = g.first == hover_ ? 1.f : 0.f; if (std::fabs(g.second - want) > .001f) return true; }
        return false;
    }
    bool Moving() const { return Animating() || ShadersLoop() || flow_.screen() == Screen::Outro; }
    void Step() {
        const auto now = Motion::Now(); const float dt = lastStep_ == Motion::Time{} ? 16 : std::min(100.f, Ms(lastStep_, now)); lastStep_ = now;
        if (entering_) { const float u = Motion::Clamp(Ms(opened_, now) / 150.f); PopupKit::SetAlpha(hwnd_, u); if (u >= 1) entering_ = false; }
        if (leaving_) {
            const float u = Motion::Clamp(Ms(left_, now) / (flow_.ending() == Onboarding::Ending::Completed ? Onboarding::OutroFadeMs : 120.f));
            PopupKit::SetAlpha(hwnd_, 1 - u);
            if (u >= 1) { done_ = true; leaving_ = false; PostMessageW(hwnd_, WM_NULL, 0, 0); return; }
        }
        if (changing_ && Change(now) >= 1) {
            changing_ = false; from_ = shown_; Invalidate();
            if (flow_.screen() == Screen::Outro && shown_ == Screen::Outro && !exitReplay_) { exitAt_ = now; exitRunning_ = true; }   // board 7 is in place: the exit begins
        }
        if (replaying_ && !exitReplay_ && !changing_ && now >= replayUntil_) EndReplay();
        for (auto& g : glow_) { const float want = g.first == hover_ ? 1.f : 0.f, step = dt / 120.f; g.second = want > g.second ? std::min(want, g.second + step) : std::max(want, g.second - step); }
        if (std::fabs(iconScroll_ - iconScrollTarget_) > .01f) { iconScroll_ += (iconScrollTarget_ - iconScroll_) * std::min(1.f, dt / 60.f); if (std::fabs(iconScroll_ - iconScrollTarget_) < .3f) iconScroll_ = iconScrollTarget_; Arrange(); Invalidate(); }
        bool settling = false; for (const auto& g : glow_) { const float want = g.first == hover_ ? 1.f : 0.f; if (std::fabs(g.second - want) <= .001f && g.second != want) settling = true; }
        if (settling) Invalidate();
        if (flow_.screen() == Screen::ImportRunning && importAnswered_ && Ms(importAnsweredAt_, now) >= 250 && Ms(importStarted_, now) >= (options_.reduced ? 300 : 900)) ApplyImport();
        if (exitRunning_ && !leaving_ && !changing_) StepExit(now);
        if (Animating() || (ShadersLoop() && ShadeDue(now))) Invalidate();   // a tick with nothing new to show paints nothing
        if (Moving()) RequestFrame(); else if (!clockOk_) KillTimer(hwnd_, 1);
    }

    // ---- flow events ----
    void Changed(Screen before) {
        const Screen now = flow_.screen();
        if (now == before) { Arrange(); Invalidate(); return; }
        if (now == Screen::Closed) { Leave(); return; }
        from_ = shown_; shown_ = now; changed_ = Motion::Now(); changing_ = !offscreen_; saveFailure_ = SaveFailure::None; scroll_ = 0;
        focus_ = None; hover_ = None; pressed_ = None; dragging_ = None; ShowEdit(false);
        if (now == Screen::ImportPick && !sourcesLoaded_ && !sourcesLoading_) RequestSources();
        if (now == Screen::Outro) outroStart_ = changed_;
        if (now == Screen::Profile) RevealIcon(false);
        Arrange(); Invalidate(); RequestFrame();
        if (uia_.Attached()) uia_.ChildrenChanged(0);
    }
    // Board 7, once in place: a pause, the logo shrinks and fades inside the dot field (the dots go on), then the
    // window itself leaves on the stage (src/onboarding-handoff.h) while the browser comes in.
    void StepExit(Motion::Time now) {
        const auto plan = Onboarding::Tuning::ExitPlanFor(tuning_[Onboarding::Tuning::Exit], options_.reduced);
        const auto f = Onboarding::Tuning::ExitAt(plan, Ms(exitAt_, now));
        logoScale_ = f.logoScale; logoAlpha_ = f.logoAlpha; Invalidate();
        if (f.windowLeaving) { exitRunning_ = false; HandOff(plan); }
    }
    void HandOff(const Onboarding::Tuning::ExitPlan& plan) {
        const bool replay = exitReplay_; OnboardingHandoff::Stage* stage = replay ? &previewStage_ : options_.stage; bool started = false;
        if (stage && hwnd_ && !offscreen_) {
            RedrawWindow(hwnd_, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW); DwmFlush();
            auto shot = OnboardingHandoff::Capture(hwnd_, Layout::radius * Scale());
            if (shot.Valid()) {
                if (replay) { const auto standIn = OnboardingHandoff::Placeholder(hwnd_); started = stage->Start(std::move(shot), plan, &standIn, hwnd_, ReplayDoneMessage); }
                else started = stage->Start(std::move(shot), plan);
            }
        }
        if (replay) { if (started) PopupKit::SetAlpha(hwnd_, 0); else EndReplay(); return; }
        if (started) { handedOff_ = true; PopupKit::SetAlpha(hwnd_, 0); flow_.OutroDone(); done_ = true; PostMessageW(hwnd_, WM_NULL, 0, 0); }   // its picture is on the stage: the real window goes at once
        else { const Screen before = flow_.screen(); flow_.OutroDone(); Changed(before); }   // no stage: the plain fade
    }
    void EndReplay() {
        replaying_ = false; exitReplay_ = false; exitRunning_ = flow_.screen() == Screen::Outro; changing_ = false; logoScale_ = logoAlpha_ = 1;
        shown_ = from_ = flow_.screen() == Screen::Closed ? shown_ : flow_.screen(); Arrange(); if (hwnd_) PopupKit::SetAlpha(hwnd_, 1); Invalidate(); RequestFrame();
    }
    void Leave() { if (leaving_ || done_) return; ShowEdit(false); leaving_ = true; left_ = Motion::Now(); if (offscreen_ || !hwnd_) { done_ = true; return; } RequestFrame(); }
    void SaveProfile() {
        draft_.name = Profiles::TrimName(draft_.name);
        if (draft_.name.empty()) { nameError_ = Profiles::NameError::Empty; Arrange(); Invalidate(); return; }
        nameError_ = options_.hooks.saveProfile ? options_.hooks.saveProfile(draft_) : Profiles::NameError::None;
        if (nameError_ != Profiles::NameError::None) { saveFailure_ = SaveFailure::None; Arrange(); Invalidate(); return; }
        // QC Fenêtres 21: never on as if saved when nothing was written; the reason replaces the buttons' gap.
        saveFailure_ = options_.hooks.saveFailure ? options_.hooks.saveFailure() : SaveFailure::None;
        if (saveFailure_ == SaveFailure::None) { layers_[Grain].Drop(); flow_.ProfileAccepted(); return; }
        Arrange(); Invalidate();
        if (uia_.Attached()) { uia_.ChildrenChanged(0); uia_.Notify(500, SaveFailureText().c_str(), L"OnboardingProfileNotSaved"); }
    }
    std::wstring SaveFailureText() const { return saveFailure_ == SaveFailure::Busy ? TR(onboarding_profile_busy) : TR(onboarding_profile_denied); }
    void BeginImport(bool retry) {
        SyncImport();
        const unsigned token = retry ? flow_.Retry() : flow_.BeginImport(); if (!token) return;
        importToken_ = token; importStarted_ = Motion::Now(); importAnswered_ = false; pending_ = {};
        if (!retry) bar_.clear();
        const bool started = options_.hooks.startImport && options_.hooks.startImport(token, pick_, flow_.askedBookmarks(), flow_.askedHistory());
        if (!started) { importToken_ = 0; flow_.CancelImport(); }
    }
    void ApplyImport() {
        const Screen before = flow_.screen(); errorDetail_ = pending_.detail; errorLasting_ = pending_.lasting; importAnswered_ = false;
        flow_.ImportFinished(importToken_, pending_.bookmarksSaved, pending_.historySaved); importToken_ = 0; Changed(before);
    }
    std::wstring ErrorTitle() const {
        if (flow_.failedBookmarks() && flow_.failedHistory()) return TR(onboarding_import_failed_both);
        return flow_.failedBookmarks() ? TR(onboarding_import_failed_bookmarks) : TR(onboarding_import_failed_history);
    }
    void SetLanguage(I18n::Locale l) {
        if (l == I18n::Current()) return;
        const bool defaultName = draft_.name == Profiles::DefaultName();
        I18n::SetForProcess(l);
        if (options_.hooks.language) options_.hooks.language(l);
        if (defaultName) { draft_.name = Profiles::DefaultName(); SyncEdit(); }
        if (hwnd_) SetWindowTextW(hwnd_, TR(onboarding_welcome_title));
        if (sourcesLoaded_ || sourcesLoading_) RequestSources();   // the labels follow the language
        Arrange(); Invalidate();
        if (uia_.Attached()) uia_.ChildrenChanged(0);
    }
    POINT Below(D2D1_RECT_F r) const { POINT p{Px(r.left), Px(r.bottom + 4)}; ClientToScreen(hwnd_, &p); return p; }
    int Menu(const std::vector<ContextMenu::Item>& items, int anchor, bool keyboard) {
        if (!hwnd_ || offscreen_) return 0;
        Reveal(anchor); menuOpen_ = true; Invalidate();
        const int chosen = menu_.Track(items, Below(OnWindow(anchor, Rect(anchor))), nullptr, keyboard, options_.reduced, false, true);
        menuOpen_ = false; Invalidate(); return chosen;
    }
    void LanguageMenu(bool keyboard) {
        std::vector<ContextMenu::Item> items;
        for (I18n::Locale l : {I18n::Locale::Fr, I18n::Locale::En}) { ContextMenu::Item i; i.id = 1 + static_cast<int>(l); i.label = UiLanguage::Autonym(l); i.checked = l == I18n::Current(); items.push_back(i); }
        const int chosen = Menu(items, Lang, keyboard);
        if (chosen) SetLanguage(chosen == 2 ? I18n::Locale::En : I18n::Locale::Fr);
    }
    void BrowserMenu(bool keyboard) {
        std::vector<ContextMenu::Item> items;
        for (std::size_t n = 0; n < sources_.size(); ++n) { ContextMenu::Item i; i.id = static_cast<int>(n) + 1; i.label = NativeUI::EscapeMenuText(sources_[n].name); i.description = sources_[n].detail; i.enabled = sources_[n].available; i.checked = static_cast<int>(n) == pick_.browser; i.image = sources_[n].logo; if (!i.image) i.icon = SourceIcon(sources_[n]); items.push_back(i); }
        const int chosen = Menu(items, Browser, keyboard);
        if (chosen && chosen - 1 != pick_.browser) { pick_.browser = chosen - 1; pick_.profile = 0; SyncImport(); Arrange(); Invalidate(); }
    }
    void ProfileMenu(bool keyboard) {
        const auto* s = Source(); if (!s) return;
        std::vector<ContextMenu::Item> items;
        for (std::size_t n = 0; n < s->profiles.size(); ++n) { ContextMenu::Item i; i.id = static_cast<int>(n) + 1; i.label = NativeUI::EscapeMenuText(s->profiles[n].label); i.checked = static_cast<int>(n) == pick_.profile; items.push_back(i); }
        const int chosen = Menu(items, Profile, keyboard);
        if (chosen) { pick_.profile = chosen - 1; SyncImport(); Invalidate(); }
    }
    void SelectIcon(int slot) {
        if (slot == OldSlot && HasOld()) draft_.icon = oldIcon_;   // taken back
        else { slot = std::clamp(slot, 0, ProfileIcons::count - 1); draft_.icon = ProfileIcons::all[IconOrder()[static_cast<std::size_t>(slot)]].key; }
        RevealIcon(true); Arrange(); Invalidate();
    }
    void SetSlider(int which, int value) {
        if (which == Hue) draft_.hue = ((value % 360) + 360) % 360; else K::SetIntensityPercent(draft_, value);
        Invalidate();
        if (uia_.Attached()) uia_.RangeChanged(which, 0, which == Hue ? draft_.hue : K::IntensityPercent(draft_));
    }
    void DragSlider(int which, float x) {
        const float u = Motion::Clamp((x - Sx(Layout::track) - Layout::thumbW / 2) / (Layout::trackW - Layout::thumbW));
        SetSlider(which, static_cast<int>(std::lround(u * (which == Hue ? 359 : 100))));
    }
    // How long the UI thread was held by the longest board change (for the log: a change must never block).
    struct ChangeTimer { Window& w; Motion::Time start = Motion::Now(); Screen before; ~ChangeTimer() { if (w.flow_.screen() != before) w.slowestChangeMs_ = std::max(w.slowestChangeMs_, Ms(start, Motion::Now())); } };
    void Activate(int id, bool keyboard) {
        if (!Enabled(id)) return;
        const Screen before = flow_.screen(); const ChangeTimer timer{*this, Motion::Now(), before};
        switch (id) {
        case Lang: LanguageMenu(keyboard); return;
        case Close: case SkipAll: flow_.Skip(); break;
        case Back: flow_.Back(); break;
        case SkipStep: flow_.SkipImport(); break;
        case Cancel: importToken_ = 0; flow_.CancelImport(); break;
        case Decline: flow_.AnswerAnnotation(false); break;
        case Unsaved: layers_[Grain].Drop(); flow_.ProfileUnsaved(); break;
        case Browser: BrowserMenu(keyboard); return;
        case Profile: ProfileMenu(keyboard); return;
        case CheckBookmarks: pick_.bookmarks = !pick_.bookmarks; SyncImport(); Invalidate(); return;
        case CheckHistory: pick_.history = !pick_.history; SyncImport(); Invalidate(); return;
        case Name: FocusName(true); return;
        case Primary:
            if (before == Screen::Welcome) flow_.Start();
            else if (before == Screen::Profile) { if (saveFailure_ == SaveFailure::Denied) { layers_[Grain].Drop(); flow_.ProfileUnsaved(); } else SaveProfile(); }
            else if (before == Screen::ImportPick) BeginImport(false);
            else if (before == Screen::ImportDone) flow_.Continue();
            else if (before == Screen::ImportError) { if (errorLasting_) flow_.Back(); else BeginImport(true); }
            else if (before == Screen::Annotation) flow_.AnswerAnnotation(true);
            break;
        default: return;
        }
        Changed(before);
        if (before == Screen::ImportError && flow_.screen() == Screen::ImportPick) { focus_ = Browser; keyboard_ = keyboard; Invalidate(); }   // back on board 3: on its browser list
    }
    void Focus(int id, bool keyboard) {
        keyboard_ = keyboard;
        if (id == Name) { FocusName(true); return; }
        ShowEdit(false); focus_ = id; if (hwnd_ && GetFocus() != hwnd_ && !offscreen_) SetFocus(hwnd_);
        if (id == Icons) RevealIcon(true);
        Reveal(id);
        Invalidate();
    }
    void TabTo(bool back) {
        const auto order = TabOrder(); if (order.empty()) return;
        auto it = std::find(order.begin(), order.end(), focus_);
        int next;
        if (it == order.end()) next = back ? order.back() : order.front();
        else if (back) next = it == order.begin() ? order.back() : *(it - 1);
        else next = it + 1 == order.end() ? order.front() : *(it + 1);
        Focus(next, true);
    }
    bool Key(WPARAM key) {
        keyboard_ = true; const bool shift = GetKeyState(VK_SHIFT) < 0;
        if (key == VK_ESCAPE) { if (!(focus_ == Name && NameEscape())) Activate(Close, true); return true; }
        if (key == VK_TAB) { TabTo(shift); return true; }
        if (flow_.screen() == Screen::Outro) return false;
        if (key == VK_RETURN) {
            if (focus_ == None || focus_ == Icons || focus_ == Hue || focus_ == Intensity || focus_ == Name) Activate(Primary, true); else Activate(focus_, true);
            return true;
        }
        if (key == VK_SPACE && focus_ != None && focus_ != Icons && focus_ != Hue && focus_ != Intensity) { Activate(focus_, true); return true; }
        if ((key == VK_DOWN || key == VK_F4) && (focus_ == Browser || focus_ == Profile || focus_ == Lang)) { Activate(focus_, true); return true; }
        if (focus_ == Icons) {
            int slot = IconSlot();
            // The old cell (F · A, as Réglages): ← ↑ there do nothing, → ↓ reach the first new icon; ← ↑ from it reach the old one.
            if (slot == OldSlot && (key == VK_LEFT || key == VK_UP)) return true;
            if (HasOld() && slot == 0 && (key == VK_LEFT || key == VK_UP)) { SelectIcon(OldSlot); return true; }
            if (slot == OldSlot) slot = -1;
            switch (key) { case VK_LEFT: case VK_UP: --slot; break; case VK_RIGHT: case VK_DOWN: ++slot; break; case VK_HOME: slot = 0; break; case VK_END: slot = ProfileIcons::count - 1; break; default: return false; }
            SelectIcon(std::clamp(slot, 0, ProfileIcons::count - 1)); return true;
        }
        if (focus_ == Hue || focus_ == Intensity) {
            const bool hue = focus_ == Hue; const int v = hue ? draft_.hue : K::IntensityPercent(draft_), step = shift ? 10 : 1; int next = v;
            switch (key) {
            case VK_LEFT: case VK_DOWN: next = v - step; break; case VK_RIGHT: case VK_UP: next = v + step; break;
            case VK_PRIOR: next = v + 30; break; case VK_NEXT: next = v - 30; break;
            case VK_HOME: next = 0; break; case VK_END: next = hue ? 359 : 100; break;
            default: return false;
            }
            SetSlider(focus_, hue ? next : std::clamp(next, 0, 100)); return true;
        }
        return false;
    }

    // ---- the name field: a native EDIT while it has the focus, Direct2D text otherwise ----
    std::wstring EditText() const { if (!edit_) return draft_.name; const int n = GetWindowTextLengthW(edit_); std::wstring s(static_cast<std::size_t>(n) + 1, L'\0'); GetWindowTextW(edit_, s.data(), n + 1); s.resize(static_cast<std::size_t>(n)); return s; }
    void SyncEdit() { if (!edit_) return; syncingEdit_ = true; SetWindowTextW(edit_, draft_.name.c_str()); syncingEdit_ = false; }
    void PlaceEdit() {
        if (!edit_) return;
        if (editDpi_ != dpi_ || editK_ != k_) {   // 14, or 12 DIP at least on a window drawn smaller (QC Fenêtres 23)
            if (editFont_) DeleteObject(editFont_);
            editFont_ = CreateFontW(-Px(std::max(14.f, TextFloorNow())), 0, 0, 0, FW_MEDIUM, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Inter Display");
            SendMessageW(edit_, WM_SETFONT, reinterpret_cast<WPARAM>(editFont_), TRUE); editDpi_ = dpi_; editK_ = k_;
        }
        const auto f = OnWindow(Name, NameField()); const int x0 = Px(f.left + 10), y0 = Px(f.top + 6), x1 = Px(f.right - 10), y1 = Px(f.top + 26);
        SetWindowPos(edit_, HWND_TOP, x0, y0, x1 - x0, y1 - y0, SWP_NOACTIVATE);
        if (Banded()) {   // the part under the header or the footer is not shown
            const int top = std::max(0, Px(HeaderH) - y0), bottom = std::min(y1 - y0, Px(MiddleBottom()) - y0);
            SetWindowRgn(edit_, CreateRectRgn(0, top, x1 - x0, std::max(top, bottom)), TRUE);
        } else SetWindowRgn(edit_, nullptr, TRUE);
    }
    void ShowEdit(bool show) {
        if (!edit_) return;
        if (show) { PlaceEdit(); ShowWindow(edit_, SW_SHOWNA); }
        else if (IsWindowVisible(edit_)) { const bool had = GetFocus() == edit_; ShowWindow(edit_, SW_HIDE); if (had && hwnd_) SetFocus(hwnd_); }
    }
    void FocusName(bool selectAll) {
        if (flow_.screen() != Screen::Profile) return;
        if (focus_ != Name) nameAtFocus_ = draft_.name;
        focus_ = Name; Reveal(Name); Invalidate(); if (!edit_) return;
        SyncEdit(); ShowEdit(true); SetFocus(edit_);
        if (selectAll) SendMessageW(edit_, EM_SETSEL, 0, -1);
        Invalidate();
    }
    // QC Fenêtres 27: Échap in the name field first cancels the change (the name as it was when the field took the
    // focus, all selected, the field keeps the focus); with nothing changed it leaves, as everywhere else.
    bool NameEscape() {
        if (EditText() == nameAtFocus_) return false;
        draft_.name = nameAtFocus_; nameError_ = Profiles::NameError::None; SyncEdit();
        if (edit_) SendMessageW(edit_, EM_SETSEL, 0, -1);
        Invalidate(); return true;
    }
    static LRESULT CALLBACK EditProc(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto* self = reinterpret_cast<Window*>(data);
        switch (msg) {
        case WM_GETDLGCODE: return DLGC_WANTALLKEYS | DefSubclassProc(h, msg, w, l);
        case WM_KEYDOWN:
            if (w == VK_TAB || w == VK_RETURN || w == VK_ESCAPE) { self->Key(w); return 0; }
            break;
        case WM_CHAR:
            if (w == L'\r' || w == 27 || w == L'\t') return 0;
            // 32 user-perceived characters at most (a surrogate pair counts once), as everywhere a profile is named.
            if (w >= 0x20 && !IS_LOW_SURROGATE(static_cast<wchar_t>(w))) { DWORD a = 0, b = 0; SendMessageW(h, EM_GETSEL, reinterpret_cast<WPARAM>(&a), reinterpret_cast<LPARAM>(&b)); if (a == b && Profiles::NameLength(self->EditText()) >= Profiles::MaxNameLength) { MessageBeep(MB_OK); return 0; } }
            break;
        case WM_KILLFOCUS: { const LRESULT r = DefSubclassProc(h, msg, w, l); self->draft_.name = Profiles::TrimName(self->EditText()); ShowWindow(h, SW_HIDE); if (self->focus_ == Name) self->focus_ = None; self->Invalidate(); return r; }
        case WM_NCDESTROY: RemoveWindowSubclass(h, EditProc, 0); break;
        }
        return DefSubclassProc(h, msg, w, l);
    }

    // ---- shaders ----
    void EnsureGpu() {
        if (gpuTried_) return; gpuTried_ = true;
        namespace S = Onboarding::Shaders;
        if (!gpu_.Init()) return;
        const std::wstring dir = root_ + L"\\assets\\onboarding\\"; S::Image logo, gem, noise;
        if (S::LoadPng(c_->Imaging(), dir + L"halftone-logo.png", logo)) gpu_.SetInput(S::Kind::Halftone, logo);
        if (S::LoadPng(c_->Imaging(), dir + L"gem-shape.png", gem, true)) gpu_.SetInput(S::Kind::GemSmoke, gem);
        if (S::LoadPng(c_->Imaging(), dir + L"noise.png", noise)) gpu_.SetInput(S::Kind::GrainGradient, noise);
    }
    void DropLayers() { for (auto& l : layers_) l.Drop(); DropLogos(); DropTrame(); }
    // A source's logo at the size the board gives it (14 in the select, 42 next to the ticks).
    std::map<const FaviconImage*, ID2D1Bitmap*> logos_; ID2D1RenderTarget* logosOwner_ = nullptr;
    void DropLogos() { for (auto& l : logos_) if (l.second) l.second->Release(); logos_.clear(); logosOwner_ = nullptr; }
    bool DrawLogo(const std::shared_ptr<const FaviconImage>& image, D2D1_RECT_F box, float alpha) {
        auto* t = c_->RenderTarget(); if (!t || !image || !image->width || !image->height || image->pixels.size() < static_cast<std::size_t>(image->stride) * image->height) return false;
        if (logosOwner_ != t) { DropLogos(); logosOwner_ = t; }
        auto& bitmap = logos_[image.get()];
        if (!bitmap && FAILED(t->CreateBitmap(D2D1::SizeU(image->width, image->height), image->pixels.data(), image->stride, D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), &bitmap))) bitmap = nullptr;
        if (!bitmap) return false;
        K::DrawBitmap(t, bitmap, box, alpha); return true;
    }
    // Renders the layer for the target's pixel density; still frames are kept until the target or size changes.
    void Shade(LayerId id, ID2D1RenderTarget* t, Motion::Time now, bool loops) {
        namespace S = Onboarding::Shaders;
        Layer& layer = layers_[id]; EnsureGpu(); if (!gpu_.Ready()) return;
        float w = 721, h = 508; S::Kind kind = S::Kind::Halftone; S::Uniforms u;
        const double seconds = ShaderSeconds(now);
        switch (id) {
        // The dot field covers the whole window on both boards (the designer's request: no square of dots around
        // the logo). Board 1's logo stays where Paper has it: the centre of a 508-high node, 35.5 above the window's.
        case HalftoneWelcome: h = 579; u = S::Halftone(static_cast<float>(Onboarding::LoopPhase(seconds, Onboarding::HalftoneLoopSeconds)), true, WelcomeRaise); break;
        case HalftoneOutro: h = 579; u = S::Halftone(static_cast<float>(Onboarding::LoopPhase(seconds, Onboarding::HalftoneLoopSeconds)), true, 0, logoScale_, logoAlpha_); break;
        case Gem: w = Layout::gemW; h = Layout::gemH; kind = S::Kind::GemSmoke; u = S::GemSmoke(S::GemStillSeconds + static_cast<float>(std::fmod(seconds, S::GemPeriod))); break;
        default: w = OnboardingParts::GrainW; h = OnboardingParts::GrainH; kind = S::Kind::GrainGradient; u = OnboardingParts::GrainUniforms(seconds, draft_); break;   // the board's colours, at the profile's hue
        }
        const float key = id == HalftoneOutro ? logoScale_ * 16 + logoAlpha_ : 0;   // the logo's exit is a new picture even when nothing loops
        OnboardingParts::Shade(gpu_, layer, t, kind, u, w, h, loops, Due(id, now), key, now);
    }
    // Loop pacing: frames come at the display's rate (src/frame-clock.h); a layer is drawn again on the first
    // tick after its own period. The halftone lattice travels about 1.3 px per second and the gradient's wave
    // takes half a minute: 30 pictures a second show both without a visible step; the small gem follows the display.
    static float PeriodMs(LayerId id) { return id == Gem ? 0.f : 1000.f / 30; }
    bool Due(LayerId id, Motion::Time now) const { const Layer& l = layers_[id]; return l.shaded == Motion::Time{} || Ms(l.shaded, now) >= PeriodMs(id) - 3; }
    bool ShadeDue(Motion::Time now) const {
        for (Screen s : {shown_, changing_ ? from_ : shown_}) {
            if (s == Screen::Welcome && Due(HalftoneWelcome, now)) return true;
            if (s == Screen::Outro && Due(HalftoneOutro, now)) return true;
            if (s == Screen::Annotation && Due(Grain, now)) return true;
            if ((s == Screen::ImportRunning || s == Screen::ImportDone || s == Screen::ImportError) && Due(Gem, now)) return true;
        }
        return false;
    }
    void DrawLayer(LayerId id, D2D1_RECT_F to, float alpha) {
        const Layer& l = layers_[id]; auto* t = c_->RenderTarget();
        if (l.bitmap && l.owner == t) t->DrawBitmap(l.bitmap, to, alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }

    // ---- drawing ----
    struct Backdrop { int kind = 0; float x = 0, y = 0, w = 0, bookmarks = 0; };   // kind: 1 halftone (board 1), 2 halftone (board 7), 3 browser mock, 4 grain
    static Backdrop BackOf(Screen s) {
        switch (s) {
        case Screen::Welcome: return {1};
        case Screen::Outro: return {2};
        case Screen::Profile: return {3, 72, 99, 2521, 0};
        case Screen::ImportPick: return {3, 18, 48, 1383, 0};
        case Screen::ImportRunning: case Screen::ImportDone: case Screen::ImportError: return {3, 18, 48, 1383, 1};
        case Screen::Annotation: return {4};
        default: return {};
        }
    }
    struct Veil { float top, from, to, alpha; unsigned color; };   // the bottom gradient of each board
    static Veil VeilOf(Screen s) {
        switch (s) {
        case Screen::Welcome: return {312, .003f, .6982f, 1, K::Token::canvas};
        case Screen::Profile: return {303, .0029f, .4125f, 1, K::Token::canvas};
        case Screen::Annotation: return {OnboardingParts::GrainVeilTop, OnboardingParts::GrainVeilFrom, OnboardingParts::GrainVeilTo, 1, 0x000000};
        case Screen::Outro: return {312, .003f, .6982f, 0, K::Token::canvas};
        default: return {327, .0029f, .4125f, 1, K::Token::canvas};
        }
    }
    void DrawChip(D2D1_RECT_F plate, float alpha) {
        // The mock's profile button, redrawn with the draft: the chrome's own look (plate = ink 15 % on the canvas).
        const auto ink = K::Ink(draft_); const float size = plate.right - plate.left, k = size / 32;
        K::Fill(*c_, {plate.left - k, plate.top - k, plate.right + k, plate.bottom + k}, 0, K::Col(K::Token::canvas, alpha));
        K::Fill(*c_, plate, 8 * k, K::Col(ProfileColor::Over(ink, .153), alpha));
        const float g = 16 * k, gx = (plate.left + plate.right - g) / 2, gy = (plate.top + plate.bottom - g) / 2;
        if (!c_->GlassProfileGlyph(ProfileIcons::Fill(draft_.icon.c_str()), plate, Design::ProfileButton::glassGlyph * k, K::Col(ink, alpha)))   // as the chrome's button
            glyphs_.Fill(*c_, ProfileIcons::Fill(draft_.icon.c_str()), Box(gx, gy, g, g), 256, K::Col(ink, alpha));
    }
    // The mock's tab title. In the Paper picture the bottom of the « y » of « By Val.S » is cut (the screenshot
    // was taken from a build whose tab titles were clipped to a short box); the title is drawn again as text, in
    // its full line box, ascender to descender, over the tab's own colour. `left`, `capTop`: where the picture's
    // title starts and where its capitals begin; `k`: DIP of the 1180-wide layout per unit drawn.
    std::wstring mockTitle_ = L"By Val.S";   // i18n-exempt: the sample page of the mock (a name)
    void DrawMockTitle(float left, float capTop, float k, float alpha) {
        const K::Font f{14 * k, 20 * k, 500, -.28f * k}; const float top = capTop - (K::Baseline({14, 20, 500, 0}) - .727f * 14) * k;   // Inter's capitals are 0.727 em tall
        const float width = std::min(K::Width(*c_, mockTitle_, f), 88 * k);   // the tab's title lane: cut on the right, never vertically
        K::Fill(*c_, {left - 2 * k, top - 1 * k, left + 90 * k, top + 21 * k}, 0, K::Col(K::Token::raised, alpha));
        K::Text(*c_, mockTitle_, {left, top, left + width + 1, top + 20 * k}, f, K::Col(0x949494, alpha), DWRITE_TEXT_ALIGNMENT_LEADING, false, true);
    }
    void DrawMock(float x, float y, float w, float bookmarks, float alpha) {
        auto* t = c_->RenderTarget(); if (alpha <= 0) return;
        const K::TextFloorScope picture(0);   // the browser in the picture keeps its own small texts
        if (bookmarks < 1) {
            const float s = w / Layout::mockUnits;
            if (auto* b = c_->AssetBitmap(L"onboarding\\mock-plain.png")) K::DrawBitmap(t, b, Box(x, y, Layout::mockPlainUnits * s, Layout::mockPlainH * s), alpha);
            DrawChip({x + 7.75f * s, y + 7.25f * s, x + 39.5f * s, y + 39 * s}, alpha);
            DrawMockTitle(x + 78 * s, y + 17.75f * s, s, alpha);
        }
        if (bookmarks > 0) {
            const float s = w / Layout::mockWideUnits, a = alpha * bookmarks;
            if (auto* b = c_->AssetBitmap(L"onboarding\\mock-bookmarks.png")) K::DrawBitmap(t, b, Box(x, y, Layout::mockWideShown * s, Layout::mockWideH * s), a);
            DrawChip({x + 8.25f * s, y + 9 * s, x + 45.75f * s, y + 46.25f * s}, a);
            DrawMockTitle(x + 91 * s, y + 21 * s, s * Layout::mockWideUnits / Layout::mockUnits, a);
            DrawBar(x, y, s, a);
        }
    }
    // The mock's bookmarks bar, with what was really imported: the picture's sample items are covered and the
    // source's bar items are laid out as the browser's own bar does it (src/bookmarks-bar.h: padding 8, icon 16,
    // gap 6, folders with a 12 caret, 2 between items, an item never wider than 160, the title cut with « … »),
    // at the mock's scale (its layout is 1180 wide, shown 1383 wide). Links carry the globe: the import brings no
    // site icon. What does not fit is cut by the window's edge, where the real bar would put its « » » button.
    void DrawBar(float x, float y, float s, float alpha) {
        if (alpha <= 0) return;
        const auto now = Motion::Now(); const float k = s * Layout::mockWideUnits / Layout::mockUnits;
        K::Fill(*c_, {x + 2 * s, y + 100 * s, x + Layout::mockWideShown * s, y + 134 * s}, 0, K::Col(K::Token::canvas, alpha));
        const K::Font label{14 * k, 20 * k, 500, -.28f * k}; const float cy = y + 117.25f * s; float left = x + 19.5f * s - 8 * k;
        for (std::size_t i = 0; i < bar_.size() && left < Layout::width; ++i) {
            const BarItem& item = bar_[i]; const float a = alpha * BarItemShown(i, now);
            const float fixed = 8 * k + 16 * k + 6 * k + (item.folder ? 18 * k : 0) + 8 * k, title = std::min(K::Width(*c_, item.title, label), 160 * k - fixed);
            if (a > 0) {
                const D2D1_RECT_F icon = Box(left + 8 * k, cy - 8 * k, 16 * k, 16 * k);
                c_->Icon(item.folder ? L"folder-closed" : L"favicon", icon, 16 * k, .6f * a);
                K::Text(*c_, item.title, {left + 30 * k, cy - 10 * k, left + 30 * k + title + 1, cy + 10 * k}, label, K::Col(0x979797, a), DWRITE_TEXT_ALIGNMENT_LEADING, false, true);
                if (item.folder) glyphs_.Stroke(*c_, K::Path::chevron, Box(left + 30 * k + title + 6 * k, cy - 6 * k, 12 * k, 12 * k), 24, 2, K::Col(0x979797, .7f * a));
            }
            left += fixed + title + 2 * k;
        }
    }
    void DrawBack(const Backdrop& b, float alpha) {
        if (alpha <= 0) return;
        auto* t = c_->RenderTarget();
        if (b.kind == 1 || b.kind == 2) {
            const LayerId id = b.kind == 1 ? HalftoneWelcome : HalftoneOutro; const float centre = b.kind == 1 ? 255.f : 290.5f;
            if (layers_[id].bitmap && layers_[id].owner == t) DrawLayer(id, Box(-1, 1, 721, 579), alpha);
            else if (auto* logo = c_->AssetBitmap(L"onboarding\\halftone-logo.png")) { const float side = 721 * .46f; K::DrawBitmap(t, logo, Box(-1 + (721 - side) / 2, centre - side / 2, side, side), alpha); }
        } else if (b.kind == 3) DrawMock(b.x, b.y, b.w, b.bookmarks, alpha);
        else if (b.kind == 4) OnboardingParts::GrainBackdrop(*c_, layers_[Grain], trame_, draft_, alpha);
    }
    static bool Placed(D2D1_RECT_F r) { return r.right > r.left && r.bottom > r.top; }   // a control without a box is never drawn
    void DrawButton(int id, const std::wstring& label, unsigned raisedOrAccent, bool accent, int weight, float alpha) {
        const auto r = Rect(id); if (!Placed(r)) return; const bool enabled = Enabled(id);
        const float glow = enabled ? glow_[id] : 0, press = enabled && pressed_ == id && hover_ == id ? 1.f : 0.f;
        OnboardingParts::FooterButton(*c_, r, label, raisedOrAccent, accent, weight, glow, press, enabled, focus_ == id && keyboard_, alpha);
    }
    void DrawButtons(Screen s, float alpha) {
        if (pass_ == Pass::Header || pass_ == Pass::Middle) return;
        const unsigned accent = s == Screen::Welcome ? K::Token::accent : 0;
        const auto fill = K::Accent(draft_); const unsigned profile = (static_cast<unsigned>(fill.r) << 16) | (static_cast<unsigned>(fill.g) << 8) | fill.b;
        for (const auto& b : LeftButtons(s)) DrawButton(b.id, b.label, K::Token::raised, false, ButtonWeight(s), alpha);
        const std::wstring primary = PrimaryLabel(s);
        if (!primary.empty()) DrawButton(Primary, primary, accent ? accent : profile, true, ButtonWeight(s), alpha);
    }
    void DrawHeader(Screen s, float tone, float alpha) {
        if (alpha <= 0) return;
        auto control = [&](int id, D2D1_RECT_F r) { return OnboardingParts::Control{r, .08f * glow_[id] + (pressed_ == id && hover_ == id ? .04f : 0) + (id == Lang && menuOpen_ ? .08f : 0), focus_ == id && keyboard_}; };
        const auto lang = control(Lang, LangBox(s)); const auto close = control(Close, CloseBox(s));
        OnboardingParts::HeaderControls(*c_, glyphs_, lang, close, tone, alpha);
    }
    void DrawTitle(const std::wstring& text, const char* icon, float side, float vx, float vy, float alpha) {
        if (pass_ == Pass::Middle || pass_ == Pass::Footer) return;
        const K::Font f{16, 16, 600, -.56f}; const float w = K::Width(*c_, text, f), total = 16 + 4 + w, left = Sx(Layout::titleCentre - total / 2), top = Layout::titleTop;
        // 1C7C-0 sits at top 16.4 + the 1 px border, moved by a transform: the engine keeps the fraction (the
        // glyph is antialiased across two rows) and the text lands one row lower than a box at 17 would put it.
        glyphs_.Fill(*c_, icon, Box(left, top, 16, 16), side, PopupKit::White(.5f * alpha), vx, vy);
        K::Text(*c_, text, {left + 20, std::ceil(top), left + 20 + w + 8, std::ceil(top) + 16}, f, K::Col(K::Token::text, alpha));
    }
    void DrawSelect(int id, const std::wstring& caption, const std::wstring& value, const BrowserSource* logo, float alpha) {
        const auto r = Rect(id); if (!Placed(r)) return;
        const float a = alpha * (Enabled(id) ? 1.f : K::Token::disabled);
        K::Text(*c_, caption, {r.left, r.top - 24, r.right + 40, r.top - 4}, Label(), K::Col(K::Token::secondary, alpha));
        K::Fill(*c_, r, 6, K::Col(K::Lerp(K::FromHex(K::Token::raised), K::FromHex(K::Token::hover), glow_[id]), a));
        float x = r.left + 10;
        if (logo) {
            const D2D1_RECT_F box = Box(x, r.top + 9, 14, 14);
            if (!DrawLogo(logo->logo, box, a)) c_->Icon(SourceIcon(*logo), box, 14, .7f * a);
            x += 14 + 6;
        }
        K::Text(*c_, value, {x, r.top + 6, r.right - 10 - 16 - 12, r.bottom}, Label(), K::Col(K::Token::text, a), DWRITE_TEXT_ALIGNMENT_LEADING, false, true);
        glyphs_.Stroke(*c_, K::Path::chevron, Box(r.right - 10 - 16, r.top + 8, 16, 16), 24, 1.8f, K::Col(K::Token::secondary, a));
        if (focus_ == id && keyboard_) PopupKit::InsetRing(*c_, r, 6);
    }
    void DrawCheck(int id, const std::wstring& label, bool on, float alpha) {
        const auto r = Rect(id); if (!Placed(r)) return;
        const bool enabled = Enabled(id); const float a = alpha * (enabled ? 1.f : K::Token::disabled);
        const D2D1_RECT_F box = Box(r.left, r.top + 4, 16, 16);
        if (on && enabled) { K::Fill(*c_, box, 3, K::Col(K::Accent(draft_), a)); glyphs_.Stroke(*c_, K::Path::check, Box(box.left + 1, box.top + 1, 14, 14), 24, 1.8f, K::Col(K::Token::text, a)); }
        else K::Border(*c_, box, 3, 1.5f, PopupKit::White(.5f * a));
        K::Text(*c_, label, {box.right + 7, r.top + 2, r.right + 8, r.bottom}, Label(), K::Col(K::Token::text, a));
        if (focus_ == id && keyboard_) PopupKit::InsetRing(*c_, {r.left - 4, r.top, r.right + 4, r.bottom}, 6);
    }
    void DrawSlider(int which, float alpha) {
        auto* t = c_->RenderTarget(); auto* b = c_->SolidBrush(); const auto tr = Track(which); const float top = which == Hue ? Layout::hueRow : Layout::intensityRow;
        K::Text(*c_, which == Hue ? TR(profile_hue) : TR(profile_intensity), {Sx(Layout::laneLabel), top + 2, Sx(Layout::laneLabel) + 66, top + 22}, Label(), K::Col(K::Token::secondary, alpha));
        std::vector<K::Stop> stops;
        if (which == Hue) {
            // 1C6N-0: linear-gradient(in oklab 90deg, …) — the board's nine stops.
            static const unsigned hues[9] = {0xFF8FB4, 0xF8A052, 0xDAB33A, 0x6FD087, 0x0FD4BB, 0x61BFFF, 0xA59AFF, 0xE995E2, 0xFF8FB4};
            std::vector<std::pair<float, K::Rgb8>> s; for (int i = 0; i < 9; ++i) s.push_back({i / 8.f, K::FromHex(hues[i])});
            stops = K::OklabStops(s);
        } else stops = K::OklabStops({{0, K::FromHex(0xB7B7B7)}, {1, K::IntensityEnd(draft_)}}, 12);
        K::Gradient(*c_, tr, 5, {tr.left, 0}, {tr.right, 0}, stops, alpha);
        const auto th = Thumb(which);
        b->SetColor(K::Col(0x101010, alpha)); t->FillRoundedRectangle(D2D1::RoundedRect({th.left - 1, th.top - 1, th.right + 1, th.bottom + 1}, 3, 3), b);   // box-shadow 0 0 0 1px #101010
        K::Fill(*c_, th, 2, K::Col(K::Token::text, alpha));
        if (focus_ == which && keyboard_) { b->SetColor(PopupKit::White(.5f * alpha)); t->DrawRoundedRectangle(D2D1::RoundedRect({th.left - 3.5f, th.top - 3.5f, th.right + 3.5f, th.bottom + 3.5f}, 5, 5), b, 1.5f); }
        const std::wstring value = which == Hue ? std::to_wstring(draft_.hue) + L"°" : std::to_wstring(K::IntensityPercent(draft_)) + L" %";
        K::Text(*c_, value, {Sx(Layout::valueLeft) - 20, top + 2, Sx(Layout::valueLeft) + Layout::valueW, top + 22}, Label(), K::Col(K::Token::text, alpha), DWRITE_TEXT_ALIGNMENT_TRAILING);
    }
    void DrawProfile(float alpha) {
        auto* t = c_->RenderTarget();
        DrawTitle(TR(onboarding_profile_title), K::Path::user, 128, 4, 61.6f, alpha);
        // Name
        K::Text(*c_, TR(bookmark_field_name), {Sx(Layout::rowLeft), Layout::labelTop, Sx(Layout::rowLeft) + Layout::fieldW, Layout::labelTop + 20}, Label(), K::Col(K::Token::secondary, alpha));
        const auto field = NameField();
        K::Fill(*c_, field, 6, K::Col(K::Lerp(K::FromHex(K::Token::raised), K::FromHex(K::Token::hover), focus_ == Name ? 0 : glow_[Name]), alpha));
        if (focus_ == Name) K::Border(*c_, field, 6, 1, PopupKit::White((keyboard_ ? .5f : .2f) * alpha));
        if (nameError_ != Profiles::NameError::None) K::Border(*c_, field, 6, 1, K::Col(K::Token::danger, alpha));
        if (!edit_ || !IsWindowVisible(edit_)) K::Text(*c_, draft_.name, {field.left + 10, field.top + 6, field.right - 10, field.bottom}, Label(), K::Col(K::Token::text, alpha), DWRITE_TEXT_ALIGNMENT_LEADING, false, true);
        K::Fill(*c_, Box(Sx(Layout::rowLeft + 95), Layout::labelTop, 1, 56), 0, PopupKit::White(K::Token::focus * alpha));
        // Icons
        K::Text(*c_, TR(profile_icon), {Sx(Layout::stripLeft), Layout::labelTop, Sx(Layout::stripLeft) + Layout::stripW, Layout::labelTop + 20}, Label(), K::Col(K::Token::secondary, alpha));
        const auto strip = Strip(); const auto ink = K::Ink(draft_); const int selected = IconSlot();
        t->PushAxisAlignedClip(strip, D2D1_ANTIALIAS_MODE_ALIASED);
        if (HasOld()) { const auto rule = OldRule(); if (rule.right > strip.left && rule.left < strip.right) K::Fill(*c_, rule, 0, PopupKit::White(ProfileIcons::Picker::oldRuleInk * alpha)); }
        for (int n = HasOld() ? -1 : 0; n < ProfileIcons::count; ++n) {
            const int slot = n < 0 ? OldSlot : n;
            const auto r = Cell(slot); if (r.right <= strip.left || r.left >= strip.right) continue;
            const bool on = slot == selected;
            // The Settings picker's cell (owner's retouch 19/12, ProfileIcons::Picker): chosen = the ink at 20 %, no frame;
            // the glass icon at 20; the light ring (2 inside the cell: the strip clips anything outside) only for keyboard focus.
            namespace PP = ProfileIcons::Picker;
            if (on) K::Fill(*c_, r, PP::cellRadius, K::Col(ink, PP::selectedFill * alpha));
            else if (glow_[IconBase + slot] > 0) K::Fill(*c_, r, PP::cellRadius, PopupKit::White(.06f * glow_[IconBase + slot] * alpha));
            const char* fill = ProfileIcons::all[SlotIcon(slot)].fill;
            if (!c_->GlassProfileGlyph(fill, r, PP::glassGlyph, K::Col(ink, alpha)))   // every icon in the profile's colour, as the editor's picker
                glyphs_.Fill(*c_, fill, Box(r.left + 8, r.top + 8, 16, 16), 256, on ? K::Col(ink, alpha) : K::Col(K::Token::secondary, alpha));
            if (on && focus_ == Icons && keyboard_) K::Border(*c_, r, PP::cellRadius, 2, PopupKit::White(.5f * alpha));
        }
        // 1C6H-0: linear-gradient(in oklab 89.68deg, #17171700 19.92%, #171717 80.09%), 53 wide; mirrored once scrolled.
        const K::Rgb8 canvas = K::FromHex(K::Token::canvas);
        const float more = Motion::Clamp((IconScrollMax() - iconScroll_) / 12), less = Motion::Clamp(iconScroll_ / 12);
        if (more > 0) K::Gradient(*c_, {strip.right - Layout::stripFade, strip.top, strip.right, strip.bottom}, 0, {strip.right - Layout::stripFade, 0}, {strip.right, 0}, {{.1992f, canvas, 0}, {.8009f, canvas, 1}}, alpha * more);
        if (less > 0) K::Gradient(*c_, {strip.left, strip.top, strip.left + Layout::stripFade, strip.bottom}, 0, {strip.left + Layout::stripFade, 0}, {strip.left, 0}, {{.1992f, canvas, 0}, {.8009f, canvas, 1}}, alpha * less);
        t->PopAxisAlignedClip();
        K::Fill(*c_, Box(Sx(283.5f), Layout::labelTop, 1, 56), 0, PopupKit::White(K::Token::focus * alpha));
        DrawSlider(Hue, alpha); DrawSlider(Intensity, alpha);
        DrawButtons(Screen::Profile, alpha);
        DrawFooterText(Screen::Profile, alpha);   // a refused name, or (QC Fenêtres 21) a profile not saved: 12 after the last left button, centred on the row
    }
    D2D1_RECT_F SaveFailureBox() const {
        const auto left = Rect(saveFailure_ == SaveFailure::Busy ? Unsaved : Back), primary = Rect(Primary);
        return {left.right + 12, left.top, primary.left - 12, left.bottom};
    }
    // Board 2's refused name: one reason for the screen and the screen reader.
    std::wstring NameErrorText() const { return nameError_ == Profiles::NameError::Duplicate ? TR(profile_name_duplicate) : nameError_ == Profiles::NameError::TooLong ? TR(profile_name_max) : TR(profile_name_empty); }
    void DrawImportPick(float alpha) {
        DrawTitle(TR(onboarding_import_title), K::Path::cloudDown, 128, 0, 0, alpha);
        const auto* s = Source();
        DrawSelect(Browser, TR(onboarding_import_browser), s ? s->name : std::wstring(sourcesLoaded_ ? TR(onboarding_import_none) : TR(onboarding_import_searching)), s, alpha);
        if (ProfileSelectShown()) { const auto* p = SourceProfile(); DrawSelect(Profile, TRF(onboarding_import_profile, s->name), p ? p->label : std::wstring(), nullptr, alpha); }
        DrawCheck(CheckBookmarks, TR(onboarding_import_bookmarks), pick_.bookmarks && HasBookmarks(), alpha);
        DrawCheck(CheckHistory, TR(import_item_history), pick_.history && HasHistory(), alpha);
        DrawButtons(Screen::ImportPick, alpha);
    }
    // Boards 4, 5 and 5.1: source logo, 19 ticks, GemSmoke logo; `state` 0 running, 1 done, 2 failed.
    void DrawImportFlow(int state, Motion::Time now, float alpha) {
        const auto* s = Source(); const float top = Layout::flowTop, flowLeft = Sx(Layout::flowLeft);
        const D2D1_RECT_F logo = Box(flowLeft, Sx(top + (Layout::flowH - Layout::logo) / 2), Layout::logo, Layout::logo);
        if (!s || !DrawLogo(s->logo, logo, alpha)) c_->Icon(s ? SourceIcon(*s) : L"favicon", logo, Layout::logo, .7f * alpha);
        std::vector<D2D1_RECT_F> bars; const float first = flowLeft + Layout::logoBox + 12, y = Sx(top + (Layout::flowH - Layout::tickH) / 2);
        for (int i = 0; i < Layout::ticks; ++i) bars.push_back(Box(first + i * Layout::tickPitch, y, Layout::tick, Layout::tickH));
        const auto ink = K::Ink(draft_);
        if (state == 0) {
            const int lit = Onboarding::ProgressBars(Progress(now), Layout::ticks);
            for (int i = 0; i < Layout::ticks; ++i) K::Fill(*c_, bars[static_cast<std::size_t>(i)], 1, i < lit ? K::Col(ink, alpha) : K::Col(0xDDDDDD, K::Token::focus * alpha));
        } else K::BlurredBars(*c_, bars, 1, state == 1 ? K::Col(ink, .2f * alpha) : K::Col(K::Token::danger, .2f * alpha), 4);
        const D2D1_RECT_F gem = Box(first + Layout::ticks * Layout::tickPitch, top, Layout::gemW, Layout::gemH);
        if (layers_[Gem].bitmap && layers_[Gem].owner == c_->RenderTarget()) DrawLayer(Gem, gem, alpha);
        const D2D1_RECT_F mark = Box(360 - 16, Sx(top + 12.5f), 32, 32);
        if (state == 1) glyphs_.Fill(*c_, K::Path::checkBold, mark, 256, K::Col(ink, alpha));
        if (state == 2) glyphs_.Fill(*c_, K::Path::warning, mark, 256, K::Col(K::Token::danger, alpha));
    }
    void DrawImportRunning(Motion::Time now, float alpha) {
        DrawTitle(TR(onboarding_import_title), K::Path::cloudDown, 128, 0, 0, alpha);
        K::Text(*c_, TR(onboarding_import_running), {1, 436, 719, 456}, Label(), K::Col(K::Token::secondary, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
        DrawImportFlow(0, now, alpha); DrawButtons(Screen::ImportRunning, alpha);
    }
    void DrawImportDone(Motion::Time now, float alpha) {
        DrawTitle(TR(onboarding_import_title), K::Path::cloudDown, 128, 0, 0, alpha);
        K::Text(*c_, TR(onboarding_import_done), {1, 436, 719, 456}, Label(), K::Col(K::Token::secondary, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
        DrawImportFlow(1, now, alpha); DrawButtons(Screen::ImportDone, alpha);
    }
    void DrawImportError(Motion::Time now, float alpha) {
        DrawTitle(TR(onboarding_import_title), K::Path::cloudDown, 128, 0, 0, alpha);
        K::Text(*c_, ErrorTitle(), {1, 418, 719, 438}, Label(), K::Col(K::Token::danger, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
        K::Text(*c_, errorDetail_, {32, 439, 688, 455}, {12, 16, 400, 0}, K::Col(K::Token::danger, alpha), DWRITE_TEXT_ALIGNMENT_CENTER, false, true);   // 1CEQ-0: measured one row above 440 on the board
        DrawImportFlow(2, now, alpha); DrawButtons(Screen::ImportError, alpha);
        DrawFooterText(Screen::ImportError, alpha);   // « Vous pourrez importer vos données plus tard… »
    }
    void DrawAnnotation(float alpha) {
        const auto accent = K::Accent(draft_);
        K::Text(*c_, TR(onboarding_annotation_title), {0, 415, 720, 453}, {32, 38, 500, -1.12f}, K::Col(K::Token::text, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
        K::Text(*c_, TR(onboarding_annotation_line1), {0, 458, 720, 478}, {14, 20, 400, 0}, K::Col(K::Token::secondary, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
        K::Text(*c_, TR(onboarding_annotation_line2), {0, 478, 720, 498}, {14, 20, 400, 0}, K::Col(K::Token::secondary, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
        OnboardingParts::AnnotationDemo(*c_, glyphs_, accent, alpha);   // 1CHL-0 at (81, 155): the picked button, its frame and tags, the crosshair, the note
        DrawButtons(Screen::Annotation, alpha);
    }
    void DrawContent(Screen s, Motion::Time now, float alpha) {
        if (alpha <= 0) return;
        if (pass_ == Pass::Footer) { DrawButtons(s, alpha); DrawFooterText(s, alpha); return; }   // nothing of the middle in the footer's band
        switch (s) {
        case Screen::Welcome:
            K::Text(*c_, TR(onboarding_welcome_title), {1, 426, 719, 464}, {32, 38, 500, -1.12f}, K::Col(K::Token::text, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
            K::Text(*c_, TR(onboarding_welcome_body), {1, 469, 719, 489}, {14, 20, 400, 0}, K::Col(K::Token::secondary, alpha), DWRITE_TEXT_ALIGNMENT_CENTER);
            DrawButtons(s, alpha); break;
        case Screen::Profile: DrawProfile(alpha); break;
        case Screen::ImportPick: DrawImportPick(alpha); break;
        case Screen::ImportRunning: DrawImportRunning(now, alpha); break;
        case Screen::ImportDone: DrawImportDone(now, alpha); break;
        case Screen::ImportError: DrawImportError(now, alpha); break;
        case Screen::Annotation: DrawAnnotation(alpha); break;
        default: break;
        }
    }
    // Text weight of the boards (src/onboarding-parts.h).
    void TextLook(ID2D1RenderTarget* t) { OnboardingParts::TextLook(*c_, t); }
    void Draw(Motion::Time now) {
        auto* t = c_->RenderTarget(); if (!t) return;
        TextLook(t);
        // QC Fenêtres 23: the boards' units scaled by k_; cut in three bands (header, scrolling middle, footer) when the
        // window is shorter than the board or its footer has a second row.
        const K::TextFloorScope textFloor(TextFloorNow());
        D2D1_MATRIX_3X2_F base; t->GetTransform(&base); const D2D1_MATRIX_3X2_F scaled = D2D1::Matrix3x2F::Scale(k_, k_) * base;
        t->SetTransform(scaled);
        scroll_ = std::clamp(scroll_, 0.f, Overflow()); const bool banded = Banded(); const float middleBottom = MiddleBottom();
        const Screen to = shown_, from = changing_ ? from_ : shown_; const float raw = Change(now); float u = EaseOut(raw);
        const bool tuned = Tuned(); Onboarding::Tuning::Frame tf;
        if (tuned) { tf = Onboarding::Tuning::At(Tune(), Ms(changed_, now)); u = tf.mock; }
        // Shader layers of the boards on screen.
        const bool loops = ShadersLoop();
        for (Screen s : {from, to}) {
            if (s == Screen::Welcome) Shade(HalftoneWelcome, t, now, loops);
            if (s == Screen::Outro) Shade(HalftoneOutro, t, now, loops);
            if (s == Screen::Annotation) { Shade(Grain, t, now, loops); ShadeTrame(t, now); }
            if (s == Screen::ImportRunning || s == Screen::ImportDone || s == Screen::ImportError) Shade(Gem, t, now, loops);
        }
        const float toneFrom = Annotation(from) ? 1.f : 0.f, toneTo = Annotation(to) ? 1.f : 0.f, tone = toneFrom + (toneTo - toneFrom) * u;
        const K::Rgb8 ground = K::Lerp(K::FromHex(K::Token::canvas), K::FromHex(0x000000), tone);
        t->Clear(K::Col(ground));
        if (banded) { t->PushAxisAlignedClip({0, HeaderH, Layout::width, middleBottom}, D2D1_ANTIALIAS_MODE_ALIASED); t->SetTransform(D2D1::Matrix3x2F::Translation(0, MiddleShift()) * scaled); pass_ = Pass::Middle; }
        Backdrop a = BackOf(from), b = BackOf(to);
        // The bookmarks bar only exists once bookmarks were imported: until then the mock has none.
        for (Backdrop* k : {&a, &b}) if (k->kind == 3 && k->bookmarks > 0) k->bookmarks = BarShown(now);
        if (a.kind == 3 && b.kind == 3) {
            // One mock: it travels between its two framings and gains the bookmarks bar.
            const float m = Onboarding::Moves(options_.reduced) ? u : (raw < .4f ? 0.f : 1.f);
            DrawMock(a.x + (b.x - a.x) * m, a.y + (b.y - a.y) * m, a.w + (b.w - a.w) * m, a.bookmarks + (b.bookmarks - a.bookmarks) * (from == to ? 1.f : u), 1 - tf.dim);
        } else if (from == to) DrawBack(b, 1);
        else { DrawBack(a, 1 - u); DrawBack(b, u); }
        const Veil va = VeilOf(from), vb = VeilOf(to);
        const float top = va.top + (vb.top - va.top) * u, alpha = va.alpha + (vb.alpha - va.alpha) * u;
        if (alpha > 0) {
            const K::Rgb8 color = K::Lerp(K::FromHex(va.color), K::FromHex(vb.color), u);
            K::Gradient(*c_, {-2, top, 727, 579}, 0, {0, top}, {0, 579}, {{va.from + (vb.from - va.from) * u, color, 0}, {va.to + (vb.to - va.to) * u, color, 1}}, alpha);
            if (tone > 0) K::Fill(*c_, {0, 578.5f, 720, 580}, 0, K::Col(color, tone));
        }
        const bool swapped = !changing_ || (tuned ? tf.swapped : raw >= .4f); const Screen content = swapped ? to : from;
        const float contentAlpha = !changing_ ? 1.f : tuned ? (swapped ? tf.newAlpha : tf.oldAlpha) : raw < .4f ? 1 - raw / .4f : (raw - .4f) / .6f;
        const float headerAlpha = (from == Screen::Outro ? 0.f : 1.f) + ((to == Screen::Outro ? 0.f : 1.f) - (from == Screen::Outro ? 0.f : 1.f)) * u;
        // The board being drawn gets ITS boxes: during a change the one that leaves is not the flow's any more, and
        // a control looked up in another board's boxes would be drawn at the window's corner. Input keeps the
        // flow's board: its boxes are put back right after.
        const Screen live = arranged_;
        if (content != arranged_) Arrange(content);
        auto layer = [&] {
            if (pass_ == Pass::All || pass_ == Pass::Header) DrawHeader(content == Screen::Outro ? from : content, tone, headerAlpha);
            if (tuned && tf.rise > 0) {   // the new content climbs into place; the header stays put
                D2D1_MATRIX_3X2_F at; t->GetTransform(&at); t->SetTransform(D2D1::Matrix3x2F::Translation(0, tf.rise) * at);
                DrawContent(content, now, contentAlpha); t->SetTransform(at);
            } else DrawContent(content, now, contentAlpha);
        };
        layer();
        if (banded) {
            t->SetTransform(scaled); t->PopAxisAlignedClip();
            // Paper 23: a 24 fade of the ground at the top of the middle (the cut picture reads as content that goes on),
            // a bar 4 wide, radius 2, #FFFFFF33, 4 from the edge; a #FFFFFF0F rule over the footer.
            K::Gradient(*c_, {0, HeaderH, Layout::width, HeaderH + FadeH}, 0, {0, HeaderH}, {0, HeaderH + FadeH}, {{0, ground, 1}, {1, ground, 0}}, 1);
            const auto thumb = ScrollThumb(); K::Fill(*c_, Box(Layout::width - 8, thumb.top, 4, thumb.length), 2, PopupKit::White(0x33 / 255.f));
            t->PushAxisAlignedClip({0, 0, Layout::width, HeaderH}, D2D1_ANTIALIAS_MODE_ALIASED); pass_ = Pass::Header; layer(); t->PopAxisAlignedClip();
            t->PushAxisAlignedClip({0, middleBottom, Layout::width, height_}, D2D1_ANTIALIAS_MODE_ALIASED); pass_ = Pass::Footer;
            t->SetTransform(D2D1::Matrix3x2F::Translation(0, FooterShift()) * scaled); layer(); t->SetTransform(scaled); t->PopAxisAlignedClip();
            K::Fill(*c_, {0, middleBottom, Layout::width, middleBottom + 1}, 0, PopupKit::White(0x0F / 255.f));
            pass_ = Pass::All;
        }
        if (arranged_ != live) Arrange(live);
        const float hairline = 1 - tone;
        if (hairline > 0) PopupKit::Outline(*c_, Layout::width, height_, Layout::radius, PopupKit::White((0x1A / 255.f) * hairline));
        t->SetTransform(base);
    }
    void Paint() {
        if (!chrome_.RenderTarget()) chrome_.Resize();
        auto* t = chrome_.RenderTarget(); if (!t) return;
        const auto began = Motion::Now();
        t->BeginDraw(); Draw(began);
        if (t->EndDraw() == D2DERR_RECREATE_TARGET) { DropLayers(); chrome_.RecreateTarget(); }
        if (++frames_ > 1) slowestFrameMs_ = std::max(slowestFrameMs_, Ms(began, Motion::Now()));   // the first frame builds the shaders: before the window shows
    }

    // ---- UI Automation ----
    void AttachUia() { uia_.Attach(UiaHost()); }
    Accessibility::Host UiaHost() {
        Accessibility::Host host; host.window = hwnd_;
        host.nodes = [this] {
            std::vector<Accessibility::Node> nodes; RECT win{}; GetWindowRect(hwnd_, &win); const Screen s = flow_.screen();
            auto bounds = [&](D2D1_RECT_F paper, int id) { const auto r = OnWindow(id, paper); return RECT{win.left + Px(r.left), win.top + Px(r.top), win.left + Px(r.right), win.top + Px(r.bottom)}; };
            auto hidden = [&](D2D1_RECT_F paper, int id) { const auto r = OnWindow(id, paper); return Banded() && BandOf(id) == Band::Middle && (r.bottom <= HeaderH || r.top >= MiddleBottom()); };   // scrolled out of the middle
            auto text = [&](long long key, const std::wstring& value) { Accessibility::Node n; n.key = key; n.parent = 500; n.role = Accessibility::Role::Text; n.name = value; n.focusable = false; nodes.push_back(n); };
            auto button = [&](int id, const std::wstring& name, const wchar_t* automation) { Accessibility::Node n; n.key = id; n.parent = 500; n.role = Accessibility::Role::Button; n.name = name; n.automationId = automation; n.bounds = bounds(Rect(id), id); n.offscreen = hidden(Rect(id), id); n.enabled = Enabled(id); nodes.push_back(n); return nodes.size() - 1; };
            Accessibility::Node g; g.key = 500; g.role = Accessibility::Role::Group; g.focusable = false; g.bounds = win; g.automationId = L"Onboarding";
            switch (s) {
            case Screen::Profile: g.name = TR(onboarding_profile_title); break;
            case Screen::ImportPick: case Screen::ImportRunning: case Screen::ImportDone: case Screen::ImportError: g.name = TR(onboarding_import_title); break;
            case Screen::Annotation: g.name = TR(onboarding_annotation_title); g.help = std::wstring(TR(onboarding_annotation_line1)) + L" " + TR(onboarding_annotation_line2); break;
            default: g.name = TR(onboarding_welcome_title); g.help = TR(onboarding_welcome_body); break;
            }
            nodes.push_back(g);
            if (s == Screen::Outro || s == Screen::Closed) return nodes;
            if (s == Screen::Profile) {
                Accessibility::Node name; name.key = Name; name.parent = 500; name.role = Accessibility::Role::Edit; name.name = TR(bookmark_field_name); name.value = draft_.name; name.automationId = L"OnboardingName"; name.bounds = bounds(NameField(), Name); name.offscreen = hidden(NameField(), Name);
                if (nameError_ != Profiles::NameError::None) name.help = NameErrorText();   // the same reason as on screen (a too long name is not « empty »)
                nodes.push_back(name);
                Accessibility::Node list; list.key = Icons; list.parent = 500; list.role = Accessibility::Role::List; list.name = TR(profile_icon); list.automationId = L"OnboardingIcons"; list.focusable = false; list.bounds = bounds(Strip(), Icons); list.offscreen = hidden(Strip(), Icons); nodes.push_back(list);
                const int selected = IconSlot(); const auto strip = Strip(); const int first = HasOld() ? 1 : 0;
                for (int i = HasOld() ? -1 : 0; i < ProfileIcons::count; ++i) {
                    const int slot = i < 0 ? OldSlot : i; const I18n::Text label = ProfileIcons::all[SlotIcon(slot)].label;
                    Accessibility::Node n; n.key = IconBase + slot; n.parent = Icons; n.role = Accessibility::Role::ListItem;
                    n.name = slot == OldSlot ? TRF(profile_icon_old, I18n::T(label.id)) : std::wstring(I18n::T(label.id));   // as Réglages: « Études, ancienne icône, plus proposée »
                    n.selected = slot == selected; n.position = slot == OldSlot ? 1 : slot + 1 + first; n.count = ProfileIcons::count + first; n.automationId = L"OnboardingIcon"; const auto r = Cell(slot); n.bounds = bounds(r, IconBase + slot); n.offscreen = r.right <= strip.left || r.left >= strip.right || hidden(r, IconBase + slot); nodes.push_back(n);
                }
                for (int which : {Hue, Intensity}) {
                    Accessibility::Node n; n.key = which; n.parent = 500; n.role = Accessibility::Role::Slider; n.automationId = which == Hue ? L"OnboardingHue" : L"OnboardingIntensity"; n.name = which == Hue ? TR(profile_hue) : TR(profile_intensity);
                    n.rangeMin = 0; n.rangeMax = which == Hue ? 359 : 100; n.smallChange = 1; n.largeChange = 10; n.rangeValue = which == Hue ? draft_.hue : K::IntensityPercent(draft_);
                    n.value = which == Hue ? std::to_wstring(draft_.hue) + L"°, " + ProfileColor::HueName(draft_.hue) : I18n::Percent(K::IntensityPercent(draft_)); n.bounds = bounds(Lane(which), which); n.offscreen = hidden(Lane(which), which); nodes.push_back(n);
                }
            }
            if (s == Screen::ImportPick) {
                const auto* src = Source();
                const auto b = button(Browser, TR(onboarding_import_browser), L"OnboardingBrowser"); nodes[b].value = src ? src->name : std::wstring(TR(onboarding_import_none)); nodes[b].expand = 1;
                if (ProfileSelectShown()) { const auto p = button(Profile, TRF(onboarding_import_profile, src->name), L"OnboardingSourceProfile"); nodes[p].value = SourceProfile() ? SourceProfile()->label : std::wstring(); nodes[p].expand = 1; }
                const auto cb = button(CheckBookmarks, TR(onboarding_import_bookmarks), L"OnboardingBookmarks"); nodes[cb].toggle = pick_.bookmarks && HasBookmarks() ? 2 : 1;
                const auto ch = button(CheckHistory, TR(import_item_history), L"OnboardingHistory"); nodes[ch].toggle = pick_.history && HasHistory() ? 2 : 1;
            }
            if (s == Screen::ImportRunning) text(600, TR(onboarding_import_running));
            if (s == Screen::ImportDone) text(600, TR(onboarding_import_done));
            if (s == Screen::ImportError) { text(600, ErrorTitle()); text(601, errorDetail_); text(602, TR(onboarding_import_later)); }
            if (s == Screen::Profile && saveFailure_ != SaveFailure::None) text(603, SaveFailureText());   // QC Fenêtres 21: also announced when it appears
            static const wchar_t* ids[] = {L"OnboardingPrimary", L"OnboardingBack", L"OnboardingSkip", L"OnboardingSkipStep", L"OnboardingCancel", L"OnboardingDecline", L"OnboardingContinueUnsaved"};
            for (const auto& b : const_cast<Window*>(this)->LeftButtons(s)) button(b.id, b.label, ids[b.id - Primary]);
            const std::wstring primary = const_cast<Window*>(this)->PrimaryLabel(s);
            if (!primary.empty()) button(Primary, primary, ids[0]);
            const auto lang = button(Lang, TR(language_label), L"OnboardingLanguage"); nodes[lang].value = UiLanguage::Autonym(I18n::Current()); nodes[lang].expand = 1;
            button(Close, TR(common_close), L"OnboardingClose");
            return nodes;
        };
        host.focused = [this]() -> long long { return focus_ == Icons ? IconBase + IconSlot() : focus_; };
        host.invoke = [this](long long key) { if (key >= IconBase) SelectIcon(static_cast<int>(key - IconBase)); else Activate(static_cast<int>(key), true); };
        host.toggle = [this](long long key) { Activate(static_cast<int>(key), true); };
        host.expand = [this](long long key, bool open) { if (open) Activate(static_cast<int>(key), true); };
        host.select = [this](long long key) { if (key >= IconBase) SelectIcon(static_cast<int>(key - IconBase)); };
        host.setRange = [this](long long key, double v) { if (key == Hue || key == Intensity) SetSlider(static_cast<int>(key), static_cast<int>(std::lround(v))); };
        host.setValue = [this](long long key, const std::wstring& v) { if (key == Name) { draft_.name = v; SyncEdit(); nameError_ = Profiles::NameError::None; Invalidate(); } };
        host.focus = [this](long long key) { Focus(key >= IconBase ? static_cast<int>(Icons) : static_cast<int>(key), true); };
        return host;
    }

    // ---- window ----
    // QC Fenêtres 23: the size is set before the first picture, on the work area of the pointer's monitor (centred), or
    // of the window's own after a move to another screen or a DPI change (moved inside it if it would stick out).
    MONITORINFO WorkOf(bool pointer) const {
        MONITORINFO mi{sizeof(mi)}; POINT cursor{}; GetCursorPos(&cursor);
        GetMonitorInfoW(pointer ? MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY) : MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &mi);
        ShrinkWorkForTest(mi.rcWork); return mi;
    }
    void Note(const std::wstring& line) const { if (options_.hooks.log) options_.hooks.log(line); }
    // Test only (BROWSER_ANNOTATIONS_TEST=1, the real window on a test machine whose screen is large):
    // BROWSER_TEST_WORK_AREA=<w>x<h>, in DIP, makes the work area that small from its top-left corner. Only ever smaller:
    // a larger or malformed value is ignored, with a log line.
    void ShrinkWorkForTest(RECT& work) const {
        wchar_t on[8]{}, value[64]{};
        if (GetEnvironmentVariableW(L"BROWSER_ANNOTATIONS_TEST", on, 8) == 0 || std::wstring(on) != L"1") return;
        const DWORD n = GetEnvironmentVariableW(L"BROWSER_TEST_WORK_AREA", value, 64); if (n == 0 || n >= 64) return;
        wchar_t* end = nullptr; const long w = std::wcstol(value, &end, 10); long h = 0; bool ok = end != value && (*end == L'x' || *end == L'X');
        if (ok) { wchar_t* start = end + 1; h = std::wcstol(start, &end, 10); ok = end != start && *end == 0; }
        const float s = static_cast<float>(dpi_) / 96; const LONG pw = std::lround(w * s), ph = std::lround(h * s);
        if (!ok || w <= 0 || h <= 0 || pw > work.right - work.left || ph > work.bottom - work.top) { Note(std::wstring(L"ONBOARDING test work area ignored (not WxH, or larger than the real one): ") + value); return; }   // i18n-exempt: log only
        work.right = work.left + pw; work.bottom = work.top + ph; Note(std::wstring(L"ONBOARDING test work area ") + value + L" DIP");   // i18n-exempt: log only
    }
    Fit FitOn(const MONITORINFO& mi) const { const float d = 96.f / static_cast<float>(dpi_); return FitFor(dpi_, (mi.rcWork.right - mi.rcWork.left) * d, (mi.rcWork.bottom - mi.rcWork.top) * d); }
    void ApplyFit(Fit f) { k_ = f.k; height_ = f.height; scroll_ = std::clamp(scroll_, 0.f, Overflow()); }
    void Resize(bool center) {
        const MONITORINFO mi = WorkOf(center); ApplyFit(FitOn(mi));
        const int w = Px(Layout::width), h = Px(height_); const RECT& work = mi.rcWork;
        if (center) SetWindowPos(hwnd_, nullptr, work.left + (work.right - work.left - w) / 2, work.top + (work.bottom - work.top - h) / 2, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        else {
            RECT now{}; GetWindowRect(hwnd_, &now);
            const int x = std::max<int>(work.left, std::min<int>(now.left, work.right - w)), y = std::max<int>(work.top, std::min<int>(now.top, work.bottom - h));
            SetWindowPos(hwnd_, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        Note(L"ONBOARDING window " + std::to_wstring(w) + L" x " + std::to_wstring(h) + L" px, scale " + std::to_wstring(static_cast<int>(std::lround(k_ * 1000))) + L" per mille, middle scrolls " + std::to_wstring(static_cast<int>(std::lround(Overflow()))));   // i18n-exempt: log only
        NativeUI::ConfigureShadowlessPopup(hwnd_, Layout::radius * k_); chrome_.Resize(); DropLayers();
        if (edit_ && IsWindowVisible(edit_)) PlaceEdit();
    }
    static LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
        auto* self = reinterpret_cast<Window*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (msg == WM_NCCREATE) { self = static_cast<Window*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams); SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self)); }
        return self && self->hwnd_ == h ? self->Handle(h, msg, w, l) : DefWindowProcW(h, msg, w, l);
    }
    LRESULT Handle(HWND h, UINT msg, WPARAM w, LPARAM l) {
        const float s = Scale();
        switch (msg) {
        case WM_GETOBJECT: { LRESULT r; if (uia_.OnGetObject(h, w, l, r)) return r; break; }
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(h, &ps); Paint(); EndPaint(h, &ps); NativeUI::EditBuffer::Flush(edit_); return 0; }
        case FrameMessage: if (l == FrameClock::ClockLost) { clock_.Stop(); clockOk_ = false; SetTimer(h, 1, 16, nullptr); return 0; } clock_.Acknowledge(); Step(); return 0;
        case WM_TIMER: if (w == 1) Step(); return 0;
        case HostMessage: if (options_.hooks.message) options_.hooks.message(w, l); return 0;
        case ReplayDoneMessage: if (exitReplay_) EndReplay(); return 0;
        case SourcesMessage: {
            std::vector<BrowserSource> found; bool fresh = false;
            { std::lock_guard<std::mutex> hold(sourcesSlot_->lock); if (sourcesSlot_->ready && sourcesSlot_->asked == sourcesAsked_) { found = std::move(sourcesSlot_->found); sourcesSlot_->ready = false; fresh = true; } }
            if (fresh) { AdoptSources(std::move(found)); Arrange(); Invalidate(); if (uia_.Attached()) uia_.ChildrenChanged(0); }
            return 0;
        }
        case WM_CTLCOLOREDIT:
            if (reinterpret_cast<HWND>(l) == edit_) { const HDC dc = reinterpret_cast<HDC>(w); NativeUI::EditBuffer::Clip(edit_, dc); SetTextColor(dc, RGB(255, 255, 255)); SetBkColor(dc, RGB(0x29, 0x29, 0x29)); return reinterpret_cast<LRESULT>(editBrush_); }
            break;
        case WM_COMMAND:
            if (reinterpret_cast<HWND>(l) == edit_ && HIWORD(w) == EN_CHANGE && !syncingEdit_) { draft_.name = EditText(); nameError_ = Profiles::NameError::None; if (saveFailure_ != SaveFailure::None) { saveFailure_ = SaveFailure::None; Arrange(); } Invalidate(); }
            return 0;
        case WM_NCHITTEST: {
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)}; ScreenToClient(h, &p); const float x = p.x / s, y = p.y / s;
            if (y < HeaderH && Hit(x, y) == None && flow_.screen() != Screen::Closed) return HTCAPTION;   // the header moves the window
            return HTCLIENT;
        }
        case WM_MOUSEMOVE: {
            TRACKMOUSEEVENT tr{sizeof(tr), TME_LEAVE, h, 0}; TrackMouseEvent(&tr);
            const float x = GET_X_LPARAM(l) / s, y = GET_Y_LPARAM(l) / s;
            if (scrollDragging_) { const auto th = ScrollThumb(); const float travel = std::max(1.f, MiddleBottom() - HeaderH - th.length); ScrollTo(dragScroll_ - (y - dragFrom_) * Overflow() / travel); return 0; }
            if (dragging_) { DragSlider(dragging_, x); return 0; }
            const int id = Hit(x, y);
            if (id != hover_) { hover_ = id; if (id) glow_[id]; Invalidate(); RequestFrame(); }
            return 0;
        }
        case WM_MOUSELEAVE: if (hover_ && !dragging_) { hover_ = None; Invalidate(); RequestFrame(); } return 0;
        case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
            const float x = GET_X_LPARAM(l) / s, y = GET_Y_LPARAM(l) / s; keyboard_ = false;
            if (OnScrollbar(x, y)) { scrollDragging_ = true; dragFrom_ = y; dragScroll_ = scroll_; SetCapture(h); return 0; }   // its bar is dragged
            const int id = Hit(x, y);
            if (id == Name) { FocusName(false); POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)}; MapWindowPoints(h, edit_, &p, 1); SendMessageW(edit_, WM_LBUTTONDOWN, w, MAKELPARAM(std::max<LONG>(0, p.x), std::max<LONG>(0, p.y))); return 0; }
            ShowEdit(false); SetFocus(h); SetCapture(h);
            if (id == Hue || id == Intensity) { focus_ = id; dragging_ = id; DragSlider(id, x); return 0; }
            if (id >= IconBase) { focus_ = Icons; SelectIcon(id - IconBase); return 0; }
            pressed_ = id; focus_ = id; Invalidate(); return 0;
        }
        case WM_LBUTTONUP: {
            // What was pressed is read first: releasing the capture sends WM_CAPTURECHANGED, which forgets it.
            const int was = pressed_, slider = dragging_; pressed_ = None; dragging_ = None;
            if (scrollDragging_) { scrollDragging_ = false; if (GetCapture() == h) ReleaseCapture(); return 0; }
            if (GetCapture() == h) ReleaseCapture();
            const float x = GET_X_LPARAM(l) / s, y = GET_Y_LPARAM(l) / s; Invalidate();
            if (slider) return 0;
            const int id = Hit(x, y);
            if (id && id == was) Activate(id, false);
            return 0;
        }
        case WM_CAPTURECHANGED: dragging_ = None; pressed_ = None; scrollDragging_ = false; Invalidate(); return 0;
        case WM_MOUSEWHEEL: {
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)}; ScreenToClient(h, &p);
            if (flow_.screen() == Screen::Profile && In(OnWindow(Icons, {Strip().left, Layout::labelTop, Strip().right, Strip().bottom}), p.x / s, p.y / s)) {
                iconScrollTarget_ = std::clamp(iconScrollTarget_ - GET_WHEEL_DELTA_WPARAM(w) / static_cast<float>(WHEEL_DELTA) * Layout::cellPitch, 0.f, IconScrollMax());
                if (options_.reduced) { iconScroll_ = iconScrollTarget_; Arrange(); Invalidate(); } else RequestFrame();
            } else if (Banded()) {   // QC Fenêtres 23: the middle scrolls as Windows says (lines per notch, 20 each)
                UINT lines = 3; SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
                const float step = lines == WHEEL_PAGESCROLL ? MiddleBottom() - HeaderH : static_cast<float>(lines) * 20;
                ScrollTo(scroll_ + GET_WHEEL_DELTA_WPARAM(w) / static_cast<float>(WHEEL_DELTA) * step);
            }
            return 0;
        }
        case WM_SETCURSOR:
            if (LOWORD(l) == HTCLIENT && hover_ == Name && reinterpret_cast<HWND>(w) == h) { SetCursor(LoadCursor(nullptr, IDC_IBEAM)); return TRUE; }   // the name is a text field
            break;
        case WM_KEYDOWN: Key(w); return 0;
        case WM_SYSKEYDOWN: if (w == VK_F4) { Activate(Close, true); return 0; } break;
        case WM_SIZE: if (w != SIZE_MINIMIZED) { lastStep_ = {}; RequestFrame(); } return 0;
        case WM_SHOWWINDOW: if (w) RequestFrame(); break;
        case WM_DPICHANGED: {   // the same fit, on the new screen, at once
            dpi_ = HIWORD(w); const RECT* r = reinterpret_cast<const RECT*>(l);
            SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            Resize(false); Arrange(); Invalidate(); return 0;
        }
        case WM_EXITSIZEMOVE: case WM_DISPLAYCHANGE: {   // moved to another screen (same DPI), or the screen changed: fit again if it differs
            const Fit f = FitOn(WorkOf(false)); if (std::fabs(f.k - k_) > .001f || std::fabs(f.height - height_) > .01f) { Resize(false); Arrange(); Invalidate(); }
            break;
        }
        case WM_CLOSE: Activate(Close, false); return 0;
        }
        return DefWindowProcW(h, msg, w, l);
    }
public:
    Window() = default; Window(const Window&) = delete; Window& operator=(const Window&) = delete;
    HWND Handle() const { return hwnd_; }
    const Onboarding::Flow& Flow() const { return flow_; }
    const Profiles::Profile& Draft() const { return draft_; }
    // The entry of board 3's « Navigateur » list that is chosen, as the host handed it (null: none).
    const BrowserSource* PickedSource() const { return Source(); }
    float SlowestChangeMs() const { return slowestChangeMs_; }
    float SlowestFrameMs() const { return slowestFrameMs_; }
    // The import the window is waiting for (0: none). The host writes nothing for any other token.
    unsigned ImportToken() const { return flow_.screen() == Screen::ImportRunning && !importAnswered_ ? importToken_ : 0; }
    // The host's answer to Hooks::startImport (UI thread). Results of a cancelled or older import are ignored.
    void ImportFinished(unsigned token, const ImportOutcome& outcome) {
        if (!token || token != importToken_ || flow_.screen() != Screen::ImportRunning || importAnswered_) return;
        pending_ = outcome; importAtAnswer_ = Progress(Motion::Now()); importAnswered_ = true; importAnsweredAt_ = Motion::Now();
        if (outcome.bookmarksSaved) { bar_ = outcome.bar; barAt_ = importAnsweredAt_; }   // the bar fills as the bookmarks land
        if (offscreen_) ApplyImport(); else RequestFrame();
    }
    // Shows the window and runs until the flow ends. `root`: the folder that holds assets\.
    Result Run(HINSTANCE instance, const std::wstring& root, Options options) {
        instance_ = instance; root_ = root; options_ = std::move(options); Seed(options_.seed);
        flow_ = Onboarding::Flow(Onboarding::Flow::Config{options_.annotation});
        Result result;
        WNDCLASSEXW wc{sizeof(wc)}; wc.lpfnWndProc = Proc; wc.hInstance = instance; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = L"LisiereOnboarding"; wc.style = CS_DBLCLKS;
        wc.hIcon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(101), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
        wc.hIconSm = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(101), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
        RegisterClassExW(&wc);
        hwnd_ = CreateWindowExW(WS_EX_APPWINDOW | WS_EX_LAYERED, wc.lpszClassName, TR(onboarding_welcome_title), WS_POPUP | WS_CLIPCHILDREN | WS_MINIMIZEBOX | WS_SYSMENU, 0, 0, 1, 1, nullptr, nullptr, instance, this);
        if (!hwnd_) return result;
        if (options_.hooks.created) options_.hooks.created(hwnd_);
        NativeUI::ConfigureFullClientFrame(hwnd_);
        const int noBackdrop = 1; DwmSetWindowAttribute(hwnd_, 38 /* DWMWA_SYSTEMBACKDROP_TYPE */, &noBackdrop, sizeof(noBackdrop));
        SetLayeredWindowAttributes(hwnd_, 0, 0, LWA_ALPHA);
        { POINT cursor{}; GetCursorPos(&cursor); MONITORINFO mi{sizeof(mi)}; GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY), &mi); SetWindowPos(hwnd_, nullptr, mi.rcWork.left, mi.rcWork.top, 1, 1, SWP_NOZORDER | SWP_NOACTIVATE); }
        dpi_ = GetDpiForWindow(hwnd_); if (!dpi_) dpi_ = 96;
        if (FAILED(chrome_.Init(hwnd_, root_))) { DestroyWindow(hwnd_); hwnd_ = nullptr; return result; }
        Resize(true); dpi_ = GetDpiForWindow(hwnd_); Resize(true);
        edit_ = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd_, nullptr, instance, nullptr);
        if (edit_) { NativeUI::SelectAllOnCtrlA(edit_); SetWindowSubclass(edit_, EditProc, 0, reinterpret_cast<DWORD_PTR>(this)); SendMessageW(edit_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0); SendMessageW(edit_, EM_LIMITTEXT, 2 * Profiles::MaxNameLength, 0); NativeUI::EditBuffer::Attach(edit_); }
        editBrush_ = CreateSolidBrush(RGB(0x29, 0x29, 0x29));
        menu_.Init(instance, hwnd_, root_);
        clockOk_ = clock_.Start(hwnd_, FrameMessage);
        if (options_.debug) {
            if (!options_.tuningFile.empty()) tuning_ = Onboarding::Tuning::Read(OnboardingDebug::Load(options_.tuningFile));
            panel_.Open(instance, hwnd_, root_, options_.tuningFile, &tuning_, [this] { Invalidate(); }, [this](Onboarding::Tuning::Section s) { Replay(s); });
        }
        shown_ = from_ = Screen::Welcome; RevealIcon(false); Arrange(); AttachUia();
        RequestSources();   // listed in the background while the first boards are read: ready before board 3
        // Everything a later board needs that takes time is made ready now, before the window shows: the two
        // pictures of the browser mock are decoded (tens of ms each, once), the shaders are built by the first
        // frame. No board change then waits for anything.
        chrome_.AssetBitmap(L"onboarding\\mock-plain.png"); chrome_.AssetBitmap(L"onboarding\\mock-bookmarks.png");
        Paint();
        opened_ = Motion::Now(); entering_ = true; done_ = false;
        ShowWindow(hwnd_, SW_SHOW); SetForegroundWindow(hwnd_); SetFocus(hwnd_); RequestFrame();
        MSG msg;
        while (!done_ && GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        if (!done_) { PostQuitMessage(static_cast<int>(msg.wParam)); if (flow_.screen() != Screen::Closed) flow_.Skip(); }   // WM_QUIT while the window was open
        result.ending = flow_.ending() == Onboarding::Ending::None ? Onboarding::Ending::Skipped : flow_.ending();
        result.annotate = result.ending == Onboarding::Ending::Completed && flow_.annotate(); result.profileSaved = flow_.profileApplied(); result.handedOff = handedOff_;
        previewStage_.Stop();
        panel_.Close(); clock_.Stop(); KillTimer(hwnd_, 1); uia_.Detach(); menu_.Dispose(); DropLayers(); gpu_.Dispose(); glyphs_.Clear();
        if (edit_) { RemoveWindowSubclass(edit_, EditProc, 0); DestroyWindow(edit_); edit_ = nullptr; }
        if (editFont_) { DeleteObject(editFont_); editFont_ = nullptr; }
        if (editBrush_) { DeleteObject(editBrush_); editBrush_ = nullptr; }
        chrome_.Dispose(); DestroyWindow(hwnd_); hwnd_ = nullptr;
        return result;
    }

    // Debug panel « Rejouer 2 → 3 »: board 2 is shown again for a moment, then the transition plays. The flow is
    // taken to board 3 if it was before it (nothing is saved: review only).
    void Replay(Onboarding::Tuning::Section section) {
        namespace T = Onboarding::Tuning;
        if (offscreen_ || !hwnd_ || exitReplay_ || previewStage_.Active() || flow_.screen() == Screen::Closed || flow_.screen() == Screen::Outro) return;
        static const Screen boards[T::Sections][2] = {{Screen::Welcome, Screen::Profile}, {Screen::Profile, Screen::ImportPick}, {Screen::ImportPick, Screen::ImportRunning}, {Screen::ImportRunning, Screen::ImportDone},
                                                      {Screen::ImportDone, Screen::Annotation}, {Screen::Annotation, Screen::Outro}, {Screen::Outro, Screen::Outro}, {Screen::Annotation, Screen::Annotation}};
        if (!sourcesLoaded_ && !sourcesLoading_) RequestSources();
        ShowEdit(false); focus_ = hover_ = pressed_ = None; replaying_ = true; logoScale_ = logoAlpha_ = 1; const auto now = Motion::Now();
        if (section == T::Trame) { from_ = shown_ = Screen::Annotation; changing_ = false; replayUntil_ = now + std::chrono::milliseconds(6000); }   // board 6, to look at its dither
        else if (section == T::Exit) { exitReplay_ = true; from_ = shown_ = Screen::Outro; changing_ = false; exitAt_ = now; exitRunning_ = true; }   // « 7 → navigateur » on a stand-in for the browser
        else {
            from_ = boards[section][0]; shown_ = boards[section][1]; changing_ = true; changed_ = now + std::chrono::milliseconds(450);   // the first board is shown a moment, then the transition plays
            replayUntil_ = changed_ + std::chrono::milliseconds(static_cast<int>(T::TotalMs(tuning_[section])) + 800);
        }
        Invalidate(); RequestFrame();
    }
    const Onboarding::Tuning::Values& TuningForTest() const { return tuning_; }
    void SetTuningForTest(const Onboarding::Tuning::Values& v) { tuning_ = v; }
    void SetMockTitleForTest(const std::wstring& title) { mockTitle_ = title; }
    void SetBarForTest(std::vector<BarItem> items) { bar_ = std::move(items); barAt_ = Motion::Now(); }
    const std::vector<BarItem>& BarForTest() const { return bar_; }
    // ---- tests: the same drawing code into an offscreen target, and the events without a window ----
    void SetupForTest(const std::wstring& root, Options options) {
        root_ = root; options_ = std::move(options); Seed(options_.seed); offscreen_ = true; flow_ = Onboarding::Flow(Onboarding::Flow::Config{options_.annotation});
        shown_ = from_ = Screen::Welcome; RevealIcon(false);
    }
    void ActivateForTest(int id) { Arrange(); Activate(id, true); }
    void SetLanguageForTest(I18n::Locale l) { SetLanguage(l); }   // what the language menu does with its answer
    bool KeyForTest(WPARAM key) { Arrange(); return Key(key); }
    int FocusForTest() const { return focus_; }
    void TypeNameForTest(const std::wstring& name) { draft_.name = name; nameError_ = Profiles::NameError::None; if (saveFailure_ != SaveFailure::None) { saveFailure_ = SaveFailure::None; Arrange(); } }   // what typing in the field does (no EDIT off screen)
    SaveFailure SaveFailureForTest() const { return saveFailure_; }
    float SaveFailureLinesForTest(Chrome& chrome) { Chrome* keep = c_; c_ = &chrome; Arrange(); const K::TextFloorScope textFloor(TextFloorNow()); const auto r = SaveFailureBox(); const float lines = LinesOf(SaveFailureText(), r.right - r.left); c_ = keep; return lines; }
    // QC Fenêtres 23: the window as on a small screen (FitFor), its scroll, its footer row, its parts where they are drawn.
    void SetFitForTest(Fit f) { ApplyFit(f); }
    float OverflowForTest() const { return Overflow(); }
    float ScrollForTest() const { return scroll_; }
    void ScrollForTest(float to) { ScrollTo(to); }
    float FooterRowForTest(Chrome& chrome) { Chrome* keep = c_; c_ = &chrome; Arrange(); c_ = keep; return footerTo_; }
    D2D1_RECT_F OnWindowForTest(Chrome& chrome, int id) { Chrome* keep = c_; c_ = &chrome; Arrange(); c_ = keep; return OnWindow(id, Rect(id)); }
    int HitForTest(Chrome& chrome, float x, float y) { Chrome* keep = c_; c_ = &chrome; Arrange(); c_ = keep; return Hit(x, y); }
    const std::wstring& NameForTest() const { return draft_.name; }
    std::vector<Accessibility::Node> UiaNodesForTest() { Arrange(); return UiaHost().nodes(); }   // what a screen reader is given
    void SetProgressForTest(float fraction) { progressForTest_ = fraction; }
    void SetShaderSecondsForTest(double seconds) { secondsForTest_ = seconds; }
    void SetDraftForTest(const Profiles::Profile& p) { Seed(p); RevealIcon(false); }   // as another seed: an old icon gets its cell
    void SetPickForTest(const ImportPick& pick) { pick_ = pick; SyncImport(); }
    const ImportPick& PickForTest() const { return pick_; }
    std::vector<std::pair<int, D2D1_RECT_F>> ItemsForTest(Chrome& chrome) { Chrome* keep = c_; c_ = &chrome; Arrange(); c_ = keep; std::vector<std::pair<int, D2D1_RECT_F>> out; for (const auto& i : items_) out.push_back({i.id, i.r}); return out; }
    bool ShadersReadyForTest() const { return gpu_.Ready(); }
    // One frame of a transition, `ms` after it began (the flow must already be on `to`).
    bool RenderTransitionForTest(Screen from, float ms, UINT dpi, const wchar_t* path) {
        from_ = from; shown_ = flow_.screen(); changing_ = true; changed_ = Motion::Now() - std::chrono::microseconds(static_cast<long long>(ms * 1000));
        const bool ok = RenderForTest(dpi, path); changing_ = false; from_ = shown_; return ok;
    }
    bool RenderForTest(UINT dpi, const wchar_t* path) {
        offscreen_ = true; dpi_ = dpi;
        const bool ok = PopupKit::RenderPng(root_, Layout::width * k_, height_ * k_, dpi, path, c_, [this] {
            auto* t = c_->RenderTarget(); if (!t) return;
            gpuTried_ = gpuTried_ && gpu_.Ready();   // the first render loads the shader inputs with this target's factory
            Arrange(); t->BeginDraw(); Draw(Motion::Now()); t->EndDraw(); DropLayers(); glyphs_.Clear();
        });
        return ok;
    }
};

} // namespace OnboardingUI
} // namespace NativeChrome
