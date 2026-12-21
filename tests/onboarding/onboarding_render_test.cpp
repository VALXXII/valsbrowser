// Onboarding window (src/onboarding.h): every board rendered off screen by the production drawing code
// (software Direct2D into WIC, the shaders through Direct3D), at 96 and 120 DPI, saved as PNG for the
// side-by-side audit with the Paper screenshots (design/onboarding-evidence/), plus the checks that do not
// need eyes: Paper geometry of the interactive parts, the colours taken from the profile, keyboard order,
// the events of each button, both languages.
// Usage: onboarding_render_test.exe <repo root> <output dir>
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <dwmapi.h>
#include <wincodec.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "../../src/onboarding.h"

static int failures = 0, checks = 0;
static void Expect(bool ok, const char* what) { ++checks; std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++failures; }
static bool Near(float a, float b, float eps = .51f) { return std::fabs(a - b) <= eps; }

namespace UI = NativeChrome::OnboardingUI; namespace K = NativeChrome::OnboardingKit;
using Onboarding::Screen;

static std::vector<UI::BrowserSource> FakeSources() {
    UI::BrowserSource chrome; chrome.name = L"Google Chrome"; chrome.profiles = {{L"Profil 1", true, true}, {L"Travail", true, false}};
    UI::BrowserSource edge; edge.name = L"Microsoft Edge"; edge.profiles = {{L"", true, true}};
    UI::BrowserSource gone; gone.name = L"Vivaldi"; gone.available = false; gone.detail = L"Installé, pas encore pris en charge";
    UI::BrowserSource file; file.name = L"Fichier de favoris HTML…"; file.file = true;
    return {chrome, edge, gone, file};
}
// The Chrome logo of the boards (a Paper image), only to compare the renders with the Paper screenshots: the
// product shows the logo of the browser installed on the machine (src/browser-catalog.h).
static std::shared_ptr<const NativeChrome::FaviconImage> PaperLogo(const std::wstring& root) {
    IWICImagingFactory* wic = nullptr; CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
    Onboarding::Shaders::Image image; auto out = std::make_shared<NativeChrome::FaviconImage>();
    if (wic && Onboarding::Shaders::LoadPng(wic, root + L"\\design\\onboarding-evidence\\fixtures\\source-logo.png", image)) {
        out->width = image.width; out->height = image.height; out->stride = image.width * 4; out->pixels.resize(image.rgba.size());
        for (std::size_t i = 0; i + 3 < image.rgba.size(); i += 4) { const unsigned a = image.rgba[i + 3]; out->pixels[i] = static_cast<unsigned char>(image.rgba[i + 2] * a / 255); out->pixels[i + 1] = static_cast<unsigned char>(image.rgba[i + 1] * a / 255); out->pixels[i + 2] = static_cast<unsigned char>(image.rgba[i] * a / 255); out->pixels[i + 3] = static_cast<unsigned char>(a); }
    }
    if (wic) wic->Release();
    return out->width ? out : nullptr;
}
// A PNG as 0xRRGGBB pixels (device pixels).
struct Png { UINT w = 0, h = 0; std::vector<std::uint32_t> px; std::uint32_t At(int x, int y) const { return x >= 0 && y >= 0 && static_cast<UINT>(x) < w && static_cast<UINT>(y) < h ? px[static_cast<std::size_t>(y) * w + x] : 0xFFFFFFFF; } };
static Png ReadPng(const std::wstring& path) {
    Png out; IWICImagingFactory* f = nullptr; IWICBitmapDecoder* d = nullptr; IWICBitmapFrameDecode* fr = nullptr; IWICFormatConverter* c = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) && SUCCEEDED(f->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d)) &&
        SUCCEEDED(d->GetFrame(0, &fr)) && SUCCEEDED(f->CreateFormatConverter(&c)) && SUCCEEDED(c->Initialize(fr, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) && SUCCEEDED(c->GetSize(&out.w, &out.h))) {
        std::vector<BYTE> raw(static_cast<std::size_t>(out.w) * out.h * 4);
        if (SUCCEEDED(c->CopyPixels(nullptr, out.w * 4, static_cast<UINT>(raw.size()), raw.data()))) { out.px.resize(static_cast<std::size_t>(out.w) * out.h); for (std::size_t i = 0; i < out.px.size(); ++i) out.px[i] = static_cast<std::uint32_t>(raw[i * 4 + 2]) << 16 | static_cast<std::uint32_t>(raw[i * 4 + 1]) << 8 | raw[i * 4]; }
        else out.w = out.h = 0;
    }
    if (c) c->Release(); if (fr) fr->Release(); if (d) d->Release(); if (f) f->Release(); return out;
}
static bool NearRgb(std::uint32_t a, std::uint32_t b, int tol) {
    for (int sh : {16, 8, 0}) if (std::abs(static_cast<int>((a >> sh) & 255) - static_cast<int>((b >> sh) & 255)) > tol) return false;
    return true;
}
// Width in device pixels of what differs from `fill` (by more than 24 on a channel) inside `box` (device pixels).
static int InkWidth(const Png& img, int l, int t, int r, int b, std::uint32_t fill) {
    int lo = 1 << 30, hi = -1;
    for (int y = t; y < b; ++y) for (int x = l; x < r; ++x) if (!NearRgb(img.At(x, y), fill, 24)) { lo = std::min(lo, x); hi = std::max(hi, x); }
    return hi < 0 ? 0 : hi - lo + 1;
}
struct Fixture {
    std::shared_ptr<const NativeChrome::FaviconImage> logo;
    UI::Window window; std::wstring root, out; int saved = 0, started = 0; unsigned token = 0; Profiles::Profile savedProfile; I18n::Locale language = I18n::Locale::Fr; bool refuseName = false, tooLong = false; UI::SaveFailure failure = UI::SaveFailure::None;
    void Setup(bool annotation = true, const Profiles::Profile* seed = nullptr) {
        UI::Options o; o.seed = seed ? *seed : UI::PaperSeed(L"default", L"Alex"); o.annotation = annotation; o.reduced = true;
        o.hooks.saveProfile = [this](const Profiles::Profile& p) { if (refuseName) return Profiles::NameError::Duplicate; if (tooLong) return Profiles::NameError::TooLong; if (failure != UI::SaveFailure::None) return Profiles::NameError::None; ++saved; savedProfile = p; return Profiles::NameError::None; };
        o.hooks.saveFailure = [this] { return failure; };
        o.hooks.sources = [this] { auto s = FakeSources(); s[0].logo = logo; return s; };
        o.hooks.startImport = [this](unsigned t, const UI::ImportPick&, bool, bool) { ++started; token = t; return true; };
        o.hooks.language = [this](I18n::Locale l) { language = l; };
        window.SetupForTest(root, o);
    }
    bool Shot(const wchar_t* name) {
        bool ok = true;
        for (UINT dpi : {96u, 120u}) { const std::wstring path = out + L"\\" + name + (dpi == 96 ? L"@96.png" : L"@120.png"); ok = window.RenderForTest(dpi, path.c_str()) && ok; }
        return ok;
    }
};

int wmain(int argc, wchar_t** argv) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const std::wstring root = argc > 1 ? argv[1] : L".", out = argc > 2 ? argv[2] : L".";
    I18n::SetForProcess(I18n::Locale::Fr);
    NativeChrome::Chrome probe; Expect(SUCCEEDED(probe.InitOffscreen(root, 96, 720, 580)), "offscreen surface");

    // ---- colours the boards take from the profile ----
    {
        const auto paper = UI::PaperSeed(L"default", L"Alex");
        Expect(K::Accent(paper) == K::FromHex(0x0099A0), "board accent at 200 deg / 88 %: #0099A0");
        const auto ink = K::Ink(paper); Expect(std::abs(ink.r - 0x00) <= 4 && std::abs(ink.g - 0xD1) <= 1 && std::abs(ink.b - 0xDA) <= 1, "ink at 200 deg / 88 %: #00D1DA (within one step)");
        Expect(K::Rehue(0x0AF4FF, paper) == K::FromHex(0x0AF4FF) && K::IntensityEnd(paper) == K::FromHex(0x00E1EA), "the sample profile gives the boards' literal colours");
        Profiles::Profile pink = paper; pink.hue = 0;
        const auto a = K::Accent(pink), lab = K::Accent(paper); Expect(a.r > a.g && a.r > a.b && !(a == lab), "another hue: the accent follows it");
        Expect(std::fabs(K::ToLab(a).L - .62) < .01, "accent lightness stays OKLCH .62 across hues");
        const auto moved = K::Rehue(0x0099A0, pink); Expect(std::fabs(K::ToLab(moved).L - K::ToLab(K::FromHex(0x0099A0)).L) < .02 && moved.r > moved.b, "a board colour moved to another hue keeps its lightness");
        Profiles::Profile grey = paper; grey.neutral = true;
        Expect(K::Accent(grey) == ProfileColor::NeutralFill() && K::Ink(grey) == ProfileColor::Neutral(), "neutral profile: the grey fill and ink of the chrome");
        const auto g = K::Rehue(0x0AF4FF, grey); Expect(std::abs(g.r - g.g) <= 2 && std::abs(g.g - g.b) <= 2, "neutral profile: the gradient loses its colour");
        Expect(K::MixOklab(K::FromHex(0xFF8FB4), K::FromHex(0xF8A052), 0) == K::FromHex(0xFF8FB4) && K::MixOklab(K::FromHex(0xFF8FB4), K::FromHex(0xF8A052), 1) == K::FromHex(0xF8A052), "oklab interpolation hits its ends");
    }
    // ---- geometry: the Paper boxes of the interactive parts (DIP at 100 %) ----
    {
        Fixture f; f.root = root; f.out = out; f.Setup();
        auto box = [&](int id) { for (const auto& i : f.window.ItemsForTest(probe)) if (i.first == id) return i.second; return D2D1_RECT_F{}; };
        using W = UI::Window;
        // Hug widths are the text's width rounded up + padding, as on the boards: exact.
        auto is = [](D2D1_RECT_F r, float l, float t, float w, float h) {
            const bool ok = Near(r.left, l, .01f) && Near(r.top, t, .01f) && Near(r.right - r.left, w, .01f) && Near(r.bottom - r.top, h, .01f);
            if (!ok) std::printf("     got %.2f %.2f %.2f x %.2f, Paper %.1f %.1f %.1f x %.1f\n", r.left, r.top, r.right - r.left, r.bottom - r.top, l, t, w, h);
            return ok;
        };
        Expect(is(box(W::Lang), 13, 11, 85, 28), "1: language button 85 x 28 at (13, 11)");
        Expect(is(box(W::Close), 679, 11, 28, 28), "1: close button 28 x 28 at (679, 11)");
        Expect(is(box(W::SkipAll), 20, 530, 139, 32), "1: « Passer et naviguer » 139 x 32 at (20, 530)");
        Expect(is(box(W::Primary), 598, 530, 102, 32), "1: « Commencer » 102 x 32, right edge 700");
        f.window.ActivateForTest(W::Primary);
        Expect(f.window.Flow().screen() == Screen::Profile, "Commencer -> board 2");
        Expect(is(box(W::Name), 24, 465, 83, 32), "2: name field 83 x 32 at (23.5 -> 24, 465)");
        Expect(is(box(W::IconBase), 132, 465, 32, 32) && is(box(W::IconBase + 2), 204, 465, 32, 32), "2: icon cells 32, pitch 36, from 131.5 -> 132");
        Expect(is(box(W::Hue), 371, 445, 282, 24) && is(box(W::Intensity), 371, 473, 282, 24), "2: slider lanes 282 x 24 at 370.5 -> 371, rows 445 / 473");
        Expect(is(box(W::Back), 20, 530, 67, 32) && is(box(W::Primary), 612, 530, 88, 32), "2: « Retour » 67, « Continuer » 88");
        f.window.ActivateForTest(W::Primary);
        Expect(f.window.Flow().screen() == Screen::ImportPick && f.saved == 1 && f.savedProfile.name == L"Alex" && f.savedProfile.icon == L"heart" && f.savedProfile.hue == 200, "Continuer saves the draft, then board 3");
        Expect(is(box(W::Browser), 160, 441, 228, 32) && is(box(W::Profile), 400, 441, 160, 32), "3: selects 228 and 160 x 32 at 160 / 400, y 441");
        Expect(is(box(W::CheckBookmarks), 237, 489, 139, 24) && is(box(W::CheckHistory), 396, 489, 87, 24), "3: checks 139 and 87 wide from 237, gap 20");
        Expect(is(box(W::Back), 20, 530, 67, 32) && is(box(W::SkipStep), 95, 530, 67, 32) && is(box(W::Primary), 533, 530, 167, 32), "3: « Retour » « Passer » « Importer mes données »");
        Expect(f.window.Flow().CanImport(), "3: first available browser picked, both boxes checked");
        f.window.ActivateForTest(W::Primary);
        Expect(f.window.Flow().screen() == Screen::ImportRunning && f.started == 1, "Importer starts the host's import");
        Expect(is(box(W::Cancel), 20, 530, 74, 32), "4: « Annuler » (hug)");
        f.window.ImportFinished(f.token + 7, {true, true, L""});
        Expect(f.window.Flow().screen() == Screen::ImportRunning, "an answer with another token is ignored");
        f.window.ImportFinished(f.token, {true, false, L"Google Chrome est ouvert. Fermez-le, puis réessayez."});
        Expect(f.window.Flow().screen() == Screen::ImportError && f.window.Flow().failedHistory(), "history failed -> board 5.1");
        Expect(is(box(W::Back), 20, 530, 67, 32) && is(box(W::SkipStep), 95, 530, 67, 32) && is(box(W::Primary), 610, 530, 90, 32), "5.1 (QC Fenêtres 20): « Retour » « Passer » as on board 3, « Réessayer » 90");
        {   // QC Fenêtres 20: Retour from the error state; a lasting cause picks another browser with the main button.
            Fixture x; x.root = root; x.out = out; x.Setup();
            auto xbox = [&](int id) { for (const auto& i : x.window.ItemsForTest(probe)) if (i.first == id) return i.second; return D2D1_RECT_F{}; };
            x.window.ActivateForTest(W::Primary); x.window.ActivateForTest(W::Primary); x.window.ActivateForTest(W::Primary);
            const UI::ImportPick picked = x.window.PickForTest();
            x.window.ImportFinished(x.token, {true, false, L"Google Chrome est ouvert. Fermez-le, puis réessayez."});
            x.window.ActivateForTest(W::Back);
            Expect(x.window.Flow().screen() == Screen::ImportPick && x.window.FocusForTest() == W::Browser && x.window.PickForTest().browser == picked.browser && x.window.PickForTest().profile == picked.profile && x.started == 1,
                   "20: Retour on 5.1 -> board 3, its browser list focused, browser and profile as they were, nothing started");
            x.window.ActivateForTest(W::Primary);
            UI::ImportOutcome lasting{false, true, L"Format non reconnu."}; lasting.lasting = true;
            x.window.ImportFinished(x.token, lasting);
            const auto primary = xbox(W::Primary);
            Expect(x.window.Flow().screen() == Screen::ImportError && xbox(W::Back).right == 0 && is(xbox(W::SkipStep), 20, 530, 67, 32) && Near(primary.right, 700, .01f) && primary.right - primary.left > 150,
                   "20: lasting cause: « Passer » … « Choisir un autre navigateur », no Retour");
            Expect(x.Shot(L"state-5.1-lasting"), "render: board 5.1, lasting cause");
            x.window.KeyForTest(VK_RETURN);
            Expect(x.window.Flow().screen() == Screen::ImportPick && x.window.FocusForTest() == W::Browser && x.started == 2, "20: Entrée = « Choisir un autre navigateur »: back on board 3, nothing retried");
        }
        f.window.ActivateForTest(W::Primary);
        Expect(f.window.Flow().screen() == Screen::ImportRunning && f.started == 2 && !f.window.Flow().askedBookmarks() && f.window.Flow().askedHistory(), "Réessayer asks for the history only");
        f.window.ImportFinished(f.token, {false, true, L""});
        Expect(f.window.Flow().screen() == Screen::ImportDone, "retry succeeds -> board 5");
        Expect(is(box(W::Primary), 316, 530, 88, 32), "5: « Continuer » centred");
        f.window.ActivateForTest(W::Primary);
        Expect(f.window.Flow().screen() == Screen::Annotation, "Continuer -> board 6");
        Expect(is(box(W::Decline), 19, 531, 79, 32) && is(box(W::Primary), 555, 531, 146, 32) && is(box(W::Lang), 12, 10, 85, 28) && is(box(W::Close), 680, 10, 28, 28), "6 (#125 v2 E2, 1SWL-0): « Plus tard » 79 at 19, « Essayer en 1 minute » 146 to 701, one DIP up and left");
        f.window.ActivateForTest(W::Primary);
        Expect(f.window.Flow().screen() == Screen::Outro && f.window.Flow().annotate(), "« Essayer en 1 minute » -> closing logo (the tutorial once the browser is up)");
    }
    // ---- keyboard, language, name errors, sources ----
    {
        Fixture f; f.root = root; f.out = out; f.Setup(); using W = UI::Window;
        f.window.KeyForTest(VK_TAB); Expect(f.window.FocusForTest() == W::SkipAll, "1: Tab starts on the first button");
        f.window.KeyForTest(VK_TAB); Expect(f.window.FocusForTest() == W::Primary, "1: then the main button");
        f.window.KeyForTest(VK_TAB); f.window.KeyForTest(VK_TAB); Expect(f.window.FocusForTest() == W::Close, "1: then language and close");
        f.window.KeyForTest(VK_TAB); Expect(f.window.FocusForTest() == W::SkipAll, "1: and round again");
        Fixture g; g.root = root; g.out = out; g.Setup();
        g.window.KeyForTest(VK_RETURN); Expect(g.window.Flow().screen() == Screen::Profile, "Entrée with no focus = the main button");
        g.window.KeyForTest(VK_TAB); g.window.KeyForTest(VK_TAB); Expect(g.window.FocusForTest() == W::Icons, "2: Tab: name, then the icon strip");
        g.window.KeyForTest(VK_RIGHT); Expect(g.window.Draft().icon == L"game-controller", "2: Right on the strip selects the next icon (board order)");
        g.window.KeyForTest(VK_HOME); Expect(g.window.Draft().icon == L"briefcase", "2: Début = first icon");
        g.window.KeyForTest(VK_END); Expect(g.window.Draft().icon == L"square-multiple", "2: Fin = last icon (the strip scrolls to it)");
        g.window.KeyForTest(VK_TAB); g.window.KeyForTest(VK_LEFT); Expect(g.window.Draft().hue == 199, "2: Left on Teinte: one degree");
        g.window.KeyForTest(VK_HOME); g.window.KeyForTest(VK_LEFT); Expect(g.window.Draft().hue == 359, "2: the hue wraps from the keyboard");
        g.window.KeyForTest(VK_TAB); g.window.KeyForTest(VK_HOME); Expect(K::IntensityPercent(g.window.Draft()) == 0 && g.window.Draft().neutral, "2: Intensité at 0 = the neutral profile");
        g.window.KeyForTest(VK_END); Expect(K::IntensityPercent(g.window.Draft()) == 100 && !g.window.Draft().neutral, "2: Fin = 100 %");
        g.refuseName = true; g.window.KeyForTest(VK_RETURN);
        Expect(g.window.Flow().screen() == Screen::Profile && g.saved == 0, "2: a name the host refuses keeps the board (error shown)");
        Expect(g.Shot(L"state-2-name-refused"), "render: board 2 with a refused name");
        {   // QA 16/12 Fenêtres 22: the screen reader gets the same reason as the screen, also for a too long name.
            auto help = [&] { for (const auto& n : g.window.UiaNodesForTest()) if (n.key == W::Name) return n.help; return std::wstring(L"<no name field>"); };
            Expect(help() == TR(profile_name_duplicate), "2: a refused name: the field's help is the reason shown");
            g.refuseName = false; g.tooLong = true; g.window.KeyForTest(VK_RETURN);
            Expect(g.window.Flow().screen() == Screen::Profile && help() == TR(profile_name_max), "2: a too long name is read as « 32 caractères au plus. », never as an empty name");
            g.tooLong = false;
        }
        g.refuseName = false; g.window.KeyForTest(VK_RETURN); Expect(g.window.Flow().screen() == Screen::ImportPick && g.saved == 1, "2: accepted once the host agrees");
        UI::ImportPick none = g.window.PickForTest(); none.bookmarks = none.history = false; g.window.SetPickForTest(none);
        Expect(!g.window.Flow().CanImport(), "3: nothing checked: Importer disabled");
        g.window.ActivateForTest(W::Primary); Expect(g.window.Flow().screen() == Screen::ImportPick && g.started == 0, "3: the disabled button does nothing");
        Expect(g.Shot(L"state-3-nothing-checked"), "render: board 3, nothing checked");
        {
            const auto listed = FakeSources();
            Expect(std::wstring(UI::SourceIcon(listed[3])) == L"file" && std::wstring(UI::SourceIcon(listed[0])) == L"favicon" && std::wstring(UI::SourceIcon(listed[2])) == L"favicon", "3: « Fichier de favoris HTML… » carries the file glyph, a browser without a logo the globe");
            Expect(GetFileAttributesW((root + L"\\assets\\icons\\file-96.png").c_str()) != INVALID_FILE_ATTRIBUTES && GetFileAttributesW((root + L"\\assets\\icons\\favicon-96.png").c_str()) != INVALID_FILE_ATTRIBUTES, "3: both glyphs are bundled icons");
        }
        UI::ImportPick file = none; file.browser = 3; file.bookmarks = file.history = true; g.window.SetPickForTest(file);
        Expect(g.window.Flow().CanImport(), "3: HTML file: bookmarks only, still importable");
        Expect(g.Shot(L"state-3-html-file"), "render: board 3, HTML file (no profile select, history unavailable)");
        g.window.ActivateForTest(W::SkipStep); Expect(g.window.Flow().screen() == Screen::Annotation, "3: Passer -> board 6");
        g.window.KeyForTest(VK_ESCAPE); Expect(g.window.Flow().screen() == Screen::Closed && g.window.Flow().ending() == Onboarding::Ending::Skipped, "Échap: straight to the browser");
        {   // QC Fenêtres 21: a profile the host could not write is said, never passed over as saved.
            auto sbox = [&](Fixture& x, int id) { for (const auto& i : x.window.ItemsForTest(probe)) if (i.first == id) return i.second; return D2D1_RECT_F{}; };
            auto spoken = [](Fixture& x, const std::wstring& why) { for (const auto& n : x.window.UiaNodesForTest()) if (n.role == Accessibility::Role::Text && n.name == why) return true; return false; };
            auto fits = [&](Fixture& x) {   // 2 lines at most between the buttons, French and English
                const float fr = x.window.SaveFailureLinesForTest(probe); x.window.SetLanguageForTest(I18n::Locale::En);
                const float en = x.window.SaveFailureLinesForTest(probe); x.window.SetLanguageForTest(I18n::Locale::Fr);
                std::printf("     reason lines: fr %.2f, en %.2f\n", fr, en); return fr > .9f && fr < 2.01f && en > .9f && en < 2.01f;
            };
            Fixture b; b.root = root; b.out = out; b.Setup(); b.window.ActivateForTest(W::Primary);
            b.failure = UI::SaveFailure::Busy; b.window.ActivateForTest(W::Primary);
            const auto unsaved = sbox(b, W::Unsaved), retry = sbox(b, W::Primary);
            Expect(b.window.Flow().screen() == Screen::Profile && b.window.SaveFailureForTest() == UI::SaveFailure::Busy && b.saved == 0 && !b.window.Flow().profileApplied(), "21: another window holds the profiles: still board 2, nothing passed over as saved");
            Expect(unsaved.left > sbox(b, W::Back).right && unsaved.right < retry.left && Near(retry.right, 700, .01f) && spoken(b, TR(onboarding_profile_busy)), "21 passing: [Retour] [Continuer sans enregistrer] reason … [Réessayer], the reason given to the screen reader");
            Expect(fits(b), "21 passing: the reason fits between the buttons on 2 lines at most (FR, EN)");
            Expect(b.Shot(L"state-2-not-saved-busy"), "render: board 2, profile not saved (another window)");
            b.failure = UI::SaveFailure::None; b.window.ActivateForTest(W::Primary);
            Expect(b.window.Flow().screen() == Screen::ImportPick && b.saved == 1 && b.window.Flow().profileApplied(), "21 passing: Réessayer saves once the other window let go, then board 3");
            Fixture u; u.root = root; u.out = out; u.Setup(); u.window.ActivateForTest(W::Primary);
            u.failure = UI::SaveFailure::Busy; u.window.ActivateForTest(W::Primary); u.window.ActivateForTest(W::Unsaved);
            Expect(u.window.Flow().screen() == Screen::ImportPick && u.saved == 0 && !u.window.Flow().profileApplied(), "21 passing: « Continuer sans enregistrer » goes on, nothing saved");
            Fixture c; c.root = root; c.out = out; c.Setup(); c.window.ActivateForTest(W::Primary);
            c.failure = UI::SaveFailure::Busy; c.window.ActivateForTest(W::Primary); c.window.TypeNameForTest(L"Travail");
            Expect(c.window.SaveFailureForTest() == UI::SaveFailure::None && sbox(c, W::Unsaved).right == 0, "21: the reason goes when the name changes");
            Fixture d; d.root = root; d.out = out; d.Setup(); d.window.ActivateForTest(W::Primary);
            d.failure = UI::SaveFailure::Denied; d.window.ActivateForTest(W::Primary);
            Expect(d.window.SaveFailureForTest() == UI::SaveFailure::Denied && sbox(d, W::Unsaved).right == 0 && Near(sbox(d, W::Primary).right, 700, .01f) && spoken(d, TR(onboarding_profile_denied)), "21 lasting: [Retour] reason [Continuer sans enregistrer], no Réessayer");
            Expect(fits(d), "21 lasting: the reason fits between the buttons on 2 lines at most (FR, EN)");
            Expect(d.Shot(L"state-2-not-saved-denied"), "render: board 2, profile not saved (Windows refused)");
            d.window.KeyForTest(VK_RETURN);
            Expect(d.window.Flow().screen() == Screen::ImportPick && d.saved == 0 && !d.window.Flow().profileApplied(), "21 lasting: Entrée = « Continuer sans enregistrer »: board 3, nothing saved");
        }
        {   // QC Fenêtres 27: in the name field a first Échap cancels the name being typed, the next one leaves.
            Fixture e; e.root = root; e.out = out; e.Setup(); e.window.ActivateForTest(W::Primary);
            e.window.ActivateForTest(W::Name); const std::wstring was = e.window.NameForTest();
            e.window.KeyForTest(VK_ESCAPE);
            Expect(e.window.Flow().screen() == Screen::Closed, "27: name unchanged: Échap leaves as before");
            Fixture f; f.root = root; f.out = out; f.Setup(); f.window.ActivateForTest(W::Primary);
            f.window.ActivateForTest(W::Name); f.window.TypeNameForTest(L"Brouillon");
            f.window.KeyForTest(VK_ESCAPE);
            Expect(f.window.Flow().screen() == Screen::Profile && f.window.NameForTest() == was && f.window.FocusForTest() == W::Name && f.saved == 0, "27: name changed: Échap puts back the name of the focus, the field keeps it, the window stays");
            f.window.KeyForTest(VK_ESCAPE);
            Expect(f.window.Flow().screen() == Screen::Closed && f.window.Flow().ending() == Onboarding::Ending::Skipped && f.saved == 0, "27: a second Échap leaves, nothing saved");
        }
        // The language picker: the process language changes at once, the host is told, an untouched default name follows.
        {
            Fixture l; l.root = root; l.out = out; l.Setup(); l.window.SetDraftForTest(UI::PaperSeed(L"default", Profiles::DefaultName()));
            l.window.SetLanguageForTest(I18n::Locale::En);
            Expect(I18n::Current() == I18n::Locale::En && l.language == I18n::Locale::En, "language picker: English at once, preference handed to the host");
            Expect(l.window.Draft().name == L"Personal", "language picker: the untouched default name follows the language");
            l.window.SetLanguageForTest(I18n::Locale::En); Expect(I18n::Current() == I18n::Locale::En, "language picker: same language again changes nothing");
            Profiles::Profile named = UI::PaperSeed(L"default", L"Alex"); l.window.SetDraftForTest(named);
            l.window.SetLanguageForTest(I18n::Locale::Fr);
            Expect(I18n::Current() == I18n::Locale::Fr && l.language == I18n::Locale::Fr && l.window.Draft().name == L"Alex", "language picker: back to French, a name the person typed is kept");
        }
        {
            // Bookmarks not imported: no bar. A long bar: titles cut, the rest clipped by the window.
            Fixture b; b.root = root; b.out = out; b.Setup(); using W2 = UI::Window;
            b.window.ActivateForTest(W2::Primary); b.window.ActivateForTest(W2::Primary);
            { UI::ImportPick p = b.window.PickForTest(); p.bookmarks = false; b.window.SetPickForTest(p); }
            b.window.ActivateForTest(W2::Primary);
            b.window.ImportFinished(b.token, {false, true, L""});
            Expect(b.window.Flow().screen() == Screen::ImportDone && b.window.BarForTest().empty(), "history only: the mock keeps no bookmarks bar");
            Expect(b.Shot(L"state-5-history-only"), "render: board 5, history only (no bar)");
            b.window.SetBarForTest({{L"Un dossier au nom vraiment très long pour la barre", true}, {L"Recettes de cuisine du dimanche et autres", false}, {L"Travail", true}, {L"https://exemple.example/une/adresse", false}, {L"A", false}, {L"Documentation", false}, {L"Encore un", false}, {L"Hors champ", false}});
            Expect(b.Shot(L"state-5-long-bar"), "render: board 5 with a long bar (cut titles, overflow)");
            b.window.ActivateForTest(W2::Primary);
            // A second import from board 3 starts from an empty bar again.
        }
        {
            // The tunable 2 -> 3 timeline belongs to the window; the defaults are the shipped motion.
            Fixture t; t.root = root; t.out = out; t.Setup();
            Expect(t.window.TuningForTest() == Onboarding::Tuning::Defaults(), "tuning: a normal run plays the default 2 -> 3 transition");
            namespace T = Onboarding::Tuning;
            auto v = T::Defaults(); v[T::T23][T::Duration] = 500; v[T::Exit][T::LogoScale] = .8f; t.window.SetTuningForTest(T::Read(T::Write(v)));
            Expect(t.window.TuningForTest()[T::T23][T::Duration] == 500 && t.window.TuningForTest()[T::Exit][T::LogoScale] == .8f && t.window.TuningForTest()[T::T12] == T::Defaults(T::T12), "tuning: values read back from the panel's file drive the window, each transition its own");
            for (int s = 0; s < T::Sections; ++s) t.window.Replay(static_cast<T::Section>(s));
            Expect(t.window.Flow().screen() == Screen::Welcome && t.saved == 0 && t.started == 0, "tuning: « Rejouer » is for the eye only: the flow does not move, nothing is saved or imported");
        }
        {
            // Mid-transition frames: the board that leaves is drawn with ITS OWN boxes. (Bug seen by the designer:
            // board 3's checkboxes, labels and selects piled up in the window's top-left corner for a moment.)
            // Left of the centred title and right of the language button, the header strip holds nothing.
            IWICImagingFactory* wic = nullptr; CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
            auto stray = [&](const std::wstring& name) {
                Onboarding::Shaders::Image img; if (!Onboarding::Shaders::LoadPng(wic, out + L"\\" + name + L"@96.png", img)) return -1;
                int bright = 0;
                for (unsigned y = 0; y < 60; ++y) for (unsigned x = 0; x < 262; ++x) {
                    if (x < 112 && y >= 8 && y < 42) continue;   // « Français » and its chevron
                    const auto* p = &img.rgba[(static_cast<std::size_t>(y) * img.width + x) * 4]; if (p[0] > 110 || p[1] > 110 || p[2] > 110) ++bright;
                }
                return bright;
            };
            Fixture m; m.root = root; m.out = out; m.Setup(); using W3 = UI::Window;
            struct Case { const wchar_t* name; int action; Screen from; float ms; };
            auto frame = [&](const wchar_t* name, Screen from, float ms) { return m.window.RenderTransitionForTest(from, ms, 96, (out + L"\\" + name + L"@96.png").c_str()) ? stray(name) : -1; };
            m.window.ActivateForTest(W3::Primary);
            Expect(frame(L"move-1-2-early", Screen::Welcome, 20) == 0 && frame(L"move-1-2-late", Screen::Welcome, 300) == 0, "1 -> 2: nothing stray in the corner, early or late");
            m.window.ActivateForTest(W3::Primary);
            Expect(frame(L"move-2-3-early", Screen::Profile, 20) == 0 && frame(L"move-2-3-late", Screen::Profile, 300) == 0, "2 -> 3: nothing stray in the corner");
            m.window.ActivateForTest(W3::Back);
            Expect(frame(L"move-3-2-early", Screen::ImportPick, 20) == 0, "3 -> 2: board 3's selects and checkboxes leave from their own places");
            m.window.ActivateForTest(W3::Primary); m.window.ActivateForTest(W3::Primary);
            Expect(frame(L"move-3-4-early", Screen::ImportPick, 20) == 0, "3 -> 4: same on the way to the import");
            m.window.ImportFinished(m.token, {true, false, L"Google Chrome est ouvert. Fermez-le, puis réessayez."});
            Expect(frame(L"move-4-51-early", Screen::ImportRunning, 20) == 0, "4 -> 5.1: « Annuler » leaves from its own place");
            m.window.ActivateForTest(W3::SkipStep);
            Expect(frame(L"move-51-6-early", Screen::ImportError, 20) >= 0, "5.1 -> 6: frame rendered (the light gradient fills the corner: looked at, not counted)");
            m.window.ActivateForTest(W3::Primary);
            Expect(frame(L"move-6-7-early", Screen::Annotation, 20) >= 0, "6 -> 7: frame rendered");
            if (wic) wic->Release();
        }
        {
            // Board 6's dither: the annotation band's texture (src/annotation-dither.h) laid over the gradient.
            namespace TR = Onboarding::Trame; namespace D = NativeChrome::Annotations::Dither; namespace T = Onboarding::Tuning;
            auto raster = [](float scale, double phase, const TR::Look& look, int* dots) { const int w = static_cast<int>(725 * scale), h = static_cast<int>(407 * scale); std::vector<std::uint32_t> px(static_cast<std::size_t>(w) * h, 0xDEADBEEF); *dots = TR::Raster(D::Raster{px.data(), w, w, h}, scale, phase, look); return px; };
            int n0 = 0, n1 = 0, n2 = 0, none = 0; const TR::Look look;
            const auto a = raster(1, 0, look, &n0), again = raster(1, 0, look, &n1), half = raster(1, .5, look, &n2);
            Expect(n0 > 2000 && n0 < 725 * 407 / 4 / 3 && a == again, "dither: dots on a sparse grid, the same picture for the same instant");
            {
                // The raster is the band's field, cell for cell (the reference: Field(), which calls the band's own WaveBand).
                int same = 0, cells = 0;
                for (double phase : {0.0, .37, .81}) { int n = 0; const auto px = raster(1, phase, look, &n);
                    for (int cy = 0; cy * 2 < 407; ++cy) for (int cx = 0; cx * 2 < 725; ++cx) { const float v = TR::Field((cx + .5f) * 2, (cy + .5f) * 2, 725, 407, phase, look); const bool want = v > D::Threshold(cx, cy), tie = std::fabs(v - D::Threshold(cx, cy)) < 2e-4f; ++cells; same += tie || (px[static_cast<std::size_t>(cy * 2) * 725 + cx * 2] != 0) == want; } }
                Expect(same == cells, "dither: every cell is the annotation band's own field (src/annotation-dither.h WaveBand), not a lookalike");
            }
            Expect(a != half && raster(1, Onboarding::LoopPhase(8, 8), look, &n1) == a, "dither: it moves, and the end of a pass is its start (seamless)");
            bool grid = true, ink = true; std::uint32_t top = 0;
            for (int y = 0; y < 407; ++y) for (int x = 0; x < 725; ++x) { const std::uint32_t p = a[static_cast<std::size_t>(y) * 725 + x]; if (!p) continue; grid = grid && (x % 2 == 0) && (y % 2 == 0); const std::uint32_t al = p >> 24; ink = ink && ((p >> 16) & 255) == al && ((p >> 8) & 255) == al && (p & 255) == al; top = std::max(top, al); }
            Expect(grid, "dither: the band's pitch — one dot per 2 DIP cell, the last row and column of a cell left empty");
            Expect(ink && top <= static_cast<std::uint32_t>(std::lround(.22f * 220)) + 1 && top >= 30, "dither: white ink at the band's two alphas, times its own opacity (subtle)");
            TR::Look off = look; off.opacity = 0; raster(1, 0, off, &none);
            Expect(none == 0, "dither: opacity 0 draws nothing");
            int scaled = 0; const auto big = raster(1.25f, 0, look, &scaled);
            Expect(scaled > 0 && D::CellPx(look.cell, 1.25f) == 3, "dither: cells snap to device pixels at 125 % (3 px cell, 2 px dot)");
            // On the board: there, but quiet.
            IWICImagingFactory* wic = nullptr; CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
            Fixture d; d.root = root; d.out = out; d.Setup(); using W4 = UI::Window; d.window.SetShaderSecondsForTest(0);
            d.window.ActivateForTest(W4::Primary); d.window.ActivateForTest(W4::Primary); d.window.ActivateForTest(W4::SkipStep);
            auto quiet = T::Defaults(); quiet[T::Trame][T::TrameOpacity] = 0; d.window.SetTuningForTest(quiet);
            Expect(d.Shot(L"state-6-without-dither"), "render: board 6 without its dither");
            d.window.SetTuningForTest(T::Defaults()); Expect(d.Shot(L"state-6-with-dither"), "render: board 6 with its dither");
            Onboarding::Shaders::Image with, without; double sum = 0, text = 0; long changed = 0;
            if (Onboarding::Shaders::LoadPng(wic, out + L"\\state-6-with-dither@96.png", with) && Onboarding::Shaders::LoadPng(wic, out + L"\\state-6-without-dither@96.png", without)) {
                for (unsigned y = 0; y < 580; ++y) for (unsigned x = 0; x < 720; ++x) {
                    const std::size_t i = (static_cast<std::size_t>(y) * 720 + x) * 4; const int dv = std::abs(with.rgba[i] - without.rgba[i]) + std::abs(with.rgba[i + 1] - without.rgba[i + 1]) + std::abs(with.rgba[i + 2] - without.rgba[i + 2]);
                    if (y < 400) { sum += dv; changed += dv > 0; }
                    if (y >= 415 || (y >= 183 && y < 219 && x >= 86 && x < 316) || (y >= 181 && y < 273 && x >= 341 && x < 630)) text += dv;   // the texts, the buttons, the illustration's button and note
                }
            }
            Expect(changed > 1500 && sum / (720.0 * 400 * 3) < 3.0, "dither on board 6: present (thousands of pixels) and subtle (under 3 / 255 on average)");
            Expect(text == 0, "dither on board 6: nothing of it over the texts, the buttons or the illustration");
            if (wic) wic->Release();
        }
        {
            // The mock's tab title keeps its descenders (the Paper picture cuts the « y » of « By Val.S »): with a
            // title made of descenders, the ink goes well below the baseline and the row under it is the tab again.
            IWICImagingFactory* wic = nullptr; CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
            Fixture g; g.root = root; g.out = out; g.Setup(); using W5 = UI::Window; g.window.SetMockTitleForTest(L"gjpqy");
            g.window.ActivateForTest(W5::Primary); g.window.ActivateForTest(W5::Primary);   // board 3: the mock at 1383 wide
            Expect(g.Shot(L"state-3-tab-descenders"), "render: board 3 with a tab title made of descenders");
            for (UINT dpi : {96u, 120u}) {
                Onboarding::Shaders::Image img; const float sc = dpi / 96.f, s = 1383.f / 1180;
                const bool loaded = Onboarding::Shaders::LoadPng(wic, out + (dpi == 96 ? L"\\state-3-tab-descenders@96.png" : L"\\state-3-tab-descenders@120.png"), img);
                // The tab's title lane in the window: from the picture's title start, between the tab's top and bottom edges.
                const int x0 = static_cast<int>((18 + 78 * s) * sc), x1 = static_cast<int>((18 + 150 * s) * sc), y0 = static_cast<int>((48 + 9 * s) * sc), y1 = static_cast<int>((48 + 38 * s) * sc);
                int top = -1, bottom = -1;
                for (int y = y0; loaded && y < y1; ++y) for (int x = x0; x < x1; ++x) if (img.rgba[(static_cast<std::size_t>(y) * img.width + x) * 4] > 90) { if (top < 0) top = y; bottom = y; }
                const float font = 14 * s * sc;   // « gjpqy »: x-height 0.546 em plus a descender of about 0.21 em — a cut title would stop near 0.55
                Expect(loaded && top >= 0 && (bottom - top + 1) >= .68f * font, dpi == 96 ? "96 DPI: the descenders go their full depth below the baseline (not cut)" : "120 DPI: the descenders go their full depth below the baseline (not cut)");
                bool clear = loaded && bottom + 2 < y1;
                for (int x = x0; clear && x < x1; ++x) clear = img.rgba[(static_cast<std::size_t>(bottom + 2) * img.width + x) * 4] < 60;
                Expect(clear, dpi == 96 ? "96 DPI: under the title the tab is plain again (the ink ends by itself, inside the tab)" : "120 DPI: under the title the tab is plain again");
            }
            g.window.SetMockTitleForTest(L"By Val.S");
            if (wic) wic->Release();
        }
        Fixture h; h.root = root; h.out = out; h.Setup(false);
        h.window.ActivateForTest(W::Primary); h.window.ActivateForTest(W::Primary); h.window.ActivateForTest(W::SkipStep);
        Expect(h.window.Flow().screen() == Screen::Outro, "no annotation mode in the build: board 6 is skipped");
    }
    // ---- the boards, as Paper shows them (French, sample profile) ----
    {
        Fixture f; f.root = root; f.out = out; f.logo = PaperLogo(root); f.Setup(); using W = UI::Window;
        Expect(f.logo != nullptr, "the boards' source logo fixture");
        f.window.SetShaderSecondsForTest(0);
        Expect(f.Shot(L"1"), "render: board 1"); Expect(f.window.ShadersReadyForTest(), "the shaders ran on Direct3D (not the plain-artwork fallback)");
        f.window.ActivateForTest(W::Primary); Expect(f.Shot(L"2"), "render: board 2");
        f.window.ActivateForTest(W::Primary); Expect(f.Shot(L"3"), "render: board 3");
        f.window.ActivateForTest(W::Primary); f.window.SetProgressForTest(7 / 19.f); Expect(f.Shot(L"4"), "render: board 4 (7 ticks of 19, as the board)");
        Expect(f.window.BarForTest().empty(), "4: while the source is read the mock has no bookmarks bar yet");
        Expect(f.Shot(L"state-4-reading"), "render: board 4 before anything is imported (no bar)");
        // The bar of the boards, as an import would hand it over (the boards' sample titles).
        UI::ImportOutcome failed{true, false, L"Google Chrome est ouvert. Fermez-le, puis réessayez."};
        failed.bar = {{L"Veille", true}, {L"Paper", false}, {L"ValXXII/Browser", false}, {L"Le Monde", false}, {L"MDN Web Docs", false}, {L"Mobbin", false}, {L"France Culture", false}};
        f.window.SetBarForTest(failed.bar); Expect(f.Shot(L"4"), "render: board 4 (7 ticks of 19, the imported bar)");
        f.window.SetBarForTest({});
        f.window.ImportFinished(f.token, failed); Expect(f.window.BarForTest().size() == 7, "the saved bookmarks' bar items reach the mock"); Expect(f.Shot(L"5.1"), "render: board 5.1");
        f.window.ActivateForTest(W::Primary); f.window.ImportFinished(f.token, {false, true, L""});
        Expect(f.window.BarForTest().size() == 7, "a retry of the history keeps the bar the first pass imported"); Expect(f.Shot(L"5"), "render: board 5");
        f.window.ActivateForTest(W::Primary); Expect(f.Shot(L"6"), "render: board 6");
        f.window.ActivateForTest(W::Primary); Expect(f.Shot(L"7"), "render: board 7");
    }
    // ---- English, another profile colour, the loop's frames ----
    {   // QC Fenêtres 23 (Paper « Accueil sur petit écran »): smaller to keep 16 of margin, never a text under 12 DIP; then
        // shorter, the header and the footer in place, the middle scrolling from its bottom; the footer's text above the
        // buttons when it needs more than 2 lines between them.
        using W = UI::Window;
        const auto a = W::FitFor(144, 911, 464), b = W::FitFor(96, 1024, 552), c = W::FitFor(96, 1920, 1040), d = W::FitFor(120, 1229, 420);
        std::printf("     fit 150 %%: k %.4f, %.1f x %.1f DIP; 1024 x 600: k %.3f, height %.1f\n", a.k, 720 * a.k, a.height * a.k, b.k, b.height);
        Expect(Near(a.k, 12.f / 14, .001f) && Near(720 * a.k, 617, .5f) && Near(a.height * a.k, 432, .9f), "23: 1366 × 768 at 150 % (911 × 464 DIP): 85.7 %, 617 × 432, not the 74.5 % that would cut the texts under 12");
        Expect(b.k == 1 && Near(b.height, 520, .01f), "23: 1024 × 600 at 100 % (552 DIP): not reduced, 720 × 520");
        Expect(c.k == 1 && Near(c.height, 580, .01f), "23: a large screen: the window as before, 720 × 580");
        Expect(Near(d.k, 12.f / 14, .001f), "23: from 125 %, never under 85.7 %");
        { K::TextFloorScope floor(14); const auto f = K::Floored({12, 16, 400, 0}), g = K::Floored({14, 20, 500, 0}), h = K::Floored({32, 38, 500, -1.12f});
          Expect(Near(f.size, 14, .001f) && Near(f.line, 16 * 14.f / 12, .001f) && Near(g.size, 14, .001f) && Near(h.size, 32, .001f), "23: at 85.7 % the 12s keep 12 DIP (14 units), 14 and above scale"); }
        Expect(K::TextFloor() == 0, "23: the floor ends with its scope (other windows untouched)");
        Fixture f; f.root = root; f.out = out; f.Setup(); f.window.SetFitForTest(a);
        f.window.ActivateForTest(W::Primary); f.window.ActivateForTest(W::Primary);
        const float over = f.window.OverflowForTest();
        const auto primary = f.window.OnWindowForTest(probe, W::Primary), close = f.window.OnWindowForTest(probe, W::Close), hist = f.window.OnWindowForTest(probe, W::CheckHistory);
        std::printf("     board 3 at 150 %%: scrolls %.1f DIP; primary bottom %.1f of %.1f; history %.1f-%.1f\n", over * a.k, primary.bottom, a.height, hist.top, hist.bottom);
        Expect(f.window.Flow().screen() == Screen::ImportPick && Near(over * a.k, 65, 1), "23: board 3 at 150 %: the middle scrolls by 65 DIP");
        Expect(Near(primary.bottom, a.height - 18, .01f) && Near(close.top, 11, .01f) && hist.top >= 48 && hist.bottom <= a.height - 66, "23: header and footer in place, the middle starts at its bottom (the fields in view)");
        Expect(f.window.HitForTest(probe, (hist.left + hist.right) / 2, (hist.top + hist.bottom) / 2) == W::CheckHistory && f.window.HitForTest(probe, (primary.left + primary.right) / 2, (primary.top + primary.bottom) / 2) == W::Primary, "23: a click lands on the part drawn there");
        { const std::wstring path = out + L"\\23-3-small@144.png"; Expect(f.window.RenderForTest(144, path.c_str()), "render: board 3, 1366 × 768 at 150 %"); }
        f.window.ScrollForTest(1000);
        const auto moved = f.window.OnWindowForTest(probe, W::CheckHistory);
        Expect(Near(f.window.ScrollForTest(), over, .01f) && Near(moved.top - hist.top, over, .01f) && f.window.HitForTest(probe, (moved.left + moved.right) / 2, (moved.top + moved.bottom) / 2) != W::CheckHistory, "23: scrolled to the top: the boxes under the footer take no click");
        { const std::wstring path = out + L"\\23-3-small-top@144.png"; Expect(f.window.RenderForTest(144, path.c_str()), "render: board 3 at 150 %, scrolled to the top"); }
        const auto hidden = f.window.OnWindowForTest(probe, W::CheckBookmarks);
        for (int i = 0; i < 8 && f.window.FocusForTest() != W::CheckBookmarks; ++i) f.window.KeyForTest(VK_TAB);
        const auto shown = f.window.OnWindowForTest(probe, W::CheckBookmarks);
        std::printf("     Tab: focus %d, bookmarks %.1f-%.1f (was %.1f-%.1f), scroll %.1f\n", f.window.FocusForTest(), shown.top, shown.bottom, hidden.top, hidden.bottom, f.window.ScrollForTest());
        Expect(hidden.bottom > a.height - 66 && f.window.FocusForTest() == W::CheckBookmarks && shown.top >= 48 + 8 - .01f && shown.bottom <= a.height - 66 + .01f && f.window.ScrollForTest() < over, "23: Tab scrolls to the control that takes the focus (whole in view; at the middle's bottom the fields sit 1 above the footer)");
        Fixture e; e.root = root; e.out = out; e.Setup(); e.window.SetFitForTest(b); e.window.ActivateForTest(W::Primary); e.window.ActivateForTest(W::Primary);
        Expect(Near(e.window.OverflowForTest(), 60, .01f), "23: 1024 × 600 at 100 %: the middle scrolls by 60");
        { const std::wstring path = out + L"\\23-3-1024x600@96.png"; Expect(e.window.RenderForTest(96, path.c_str()), "render: board 3, 1024 × 600 at 100 %"); }
        // The footer's rule at 85.7 % (617 wide): 5.1's help between the buttons (2 lines FR, 1 EN), board 2's reason above.
        Fixture x; x.root = root; x.out = out; x.Setup(); x.window.SetFitForTest(a);
        x.window.ActivateForTest(W::Primary); x.window.ActivateForTest(W::Primary); x.window.ActivateForTest(W::Primary);
        UI::ImportOutcome lasting{false, true, L"Format non reconnu."}; lasting.lasting = true; x.window.ImportFinished(x.token, lasting);
        const float helpFr = x.window.FooterRowForTest(probe); x.window.SetLanguageForTest(I18n::Locale::En); const float helpEn = x.window.FooterRowForTest(probe);
        { const std::wstring path = out + L"\\23-5.1-lasting-en@144.png"; x.window.RenderForTest(144, path.c_str()); }
        x.window.SetLanguageForTest(I18n::Locale::Fr);
        { const std::wstring path = out + L"\\23-5.1-lasting@144.png"; Expect(x.window.RenderForTest(144, path.c_str()), "render: board 5.1 at 85.7 %, lasting cause"); }
        Expect(x.window.Flow().screen() == Screen::ImportError && helpFr == 0 && helpEn == 0, "23: board 5.1 at 85.7 %: the help stays between the buttons (FR, EN)");
        // Board 2's reason at 85.7 %, by the rule on the app's own measure: between the buttons on 2 lines at most, else
        // above them, the middle shorter by as much. The passing cause (3 buttons) is the one that goes above.
        bool above = false;
        for (const auto failure : {UI::SaveFailure::Denied, UI::SaveFailure::Busy}) {
            const bool busy = failure == UI::SaveFailure::Busy; const std::wstring name = busy ? L"busy" : L"denied";
            Fixture y; y.root = root; y.out = out; y.Setup(); y.window.SetFitForTest(a); y.window.ActivateForTest(W::Primary);
            y.failure = failure; y.window.ActivateForTest(W::Primary);
            for (const auto locale : {I18n::Locale::Fr, I18n::Locale::En}) {
                const bool en = locale == I18n::Locale::En; y.window.SetLanguageForTest(locale);
                const float lines = y.window.SaveFailureLinesForTest(probe), row = y.window.FooterRowForTest(probe), scroll = y.window.OverflowForTest();
                std::printf("     board 2 %ls %ls at 85.7 %%: %.2f lines between, row %.1f, middle scrolls %.1f\n", name.c_str(), en ? L"en" : L"fr", lines, row, scroll);
                Expect(y.window.Flow().screen() == Screen::Profile && (lines > 2.01f ? row > 10 : row == 0) && Near(scroll, over + row, .01f), "23: board 2 at 85.7 %: the reason between the buttons on 2 lines at most, else above them, the middle shorter by as much");
                above = above || row > 10;
                const std::wstring path = out + L"\\23-2-" + name + (en ? L"-en" : L"") + L"@144.png";
                Expect(y.window.RenderForTest(144, path.c_str()), "render: board 2 at 85.7 %, profile not saved");
            }
        }
        Expect(above, "23: at 85.7 % a reason that would take 3 lines goes above the buttons (board 2, another window)");
        Fixture z; z.root = root; z.out = out; z.Setup(); z.window.ActivateForTest(W::Primary);
        z.failure = UI::SaveFailure::Denied; z.window.ActivateForTest(W::Primary);
        Expect(z.window.FooterRowForTest(probe) == 0 && z.window.OverflowForTest() == 0, "23: at full size the reason keeps its place between the buttons, nothing scrolls");
    }
    // ---- QC 20/12: the icon strip's cell is the Settings picker's (owner's retouch 19/12, ProfileIcons::Picker) ----
    {
        namespace PP = ProfileIcons::Picker; using W = UI::Window;
        Profiles::Profile p = UI::PaperSeed(L"default", L"Alex"); p.icon = L"briefcase";   // the strip's first icon: slot 0, no scroll
        const auto ink = K::Ink(p); const std::uint32_t inkRgb = static_cast<std::uint32_t>(ink.r) << 16 | static_cast<std::uint32_t>(ink.g) << 8 | ink.b;
        Fixture m; m.root = root; m.out = out; m.Setup(); m.window.ActivateForTest(W::Primary); m.window.SetDraftForTest(p);   // the mouse: no keyboard focus
        Fixture k; k.root = root; k.out = out; k.Setup(); k.window.KeyForTest(VK_RETURN); k.window.SetDraftForTest(p);
        k.window.KeyForTest(VK_TAB); k.window.KeyForTest(VK_TAB);
        Expect(k.window.FocusForTest() == W::Icons && k.window.Draft().icon == L"briefcase", "QC accueil: Tab reaches the icon strip, the icon unchanged");
        D2D1_RECT_F r{}; for (const auto& i : m.window.ItemsForTest(probe)) if (i.first == W::IconBase) r = i.second;
        const std::wstring mouse = out + L"\\accueil-selecteur-souris@192.png", keys = out + L"\\accueil-selecteur-clavier@192.png";
        Expect(m.window.RenderForTest(192, mouse.c_str()) && k.window.RenderForTest(192, keys.c_str()), "QC accueil: board 2 renders at 2x, mouse and keyboard");
        const Png a = ReadPng(mouse), b = ReadPng(keys);
        const int L = static_cast<int>(r.left * 2), T = static_cast<int>(r.top * 2), R = static_cast<int>(r.right * 2), B = static_cast<int>(r.bottom * 2), Y = (T + B) / 2;
        const std::uint32_t bg = a.At(L - 4, Y);
        auto blend = [&](float t) { std::uint32_t o = 0; for (int sh : {16, 8, 0}) { const int from = static_cast<int>((bg >> sh) & 255), to = static_cast<int>((inkRgb >> sh) & 255); o |= static_cast<std::uint32_t>(static_cast<int>(from + (to - from) * t + .5f)) << sh; } return o; };
        { char what[220]; std::snprintf(what, sizeof what, "QC accueil, mouse: the chosen cell = the ink at %d %% up to its edge, no frame (edge %06X, inside %06X, want %06X)", static_cast<int>(PP::selectedFill * 100 + .5f), a.At(L, Y), a.At(L + 2, Y), blend(PP::selectedFill));
          Expect(a.w > 0 && NearRgb(a.At(L, Y), blend(PP::selectedFill), 3) && NearRgb(a.At(L + 2, Y), blend(PP::selectedFill), 3) && NearRgb(a.At(L + 6, Y), blend(PP::selectedFill), 3), what); }
        Expect(NearRgb(a.At(L - 2, Y), bg, 2) && NearRgb(b.At(L - 2, Y), bg, 2), "QC accueil: nothing drawn around the cell, mouse or keyboard");
        { const std::uint32_t ring = b.At(L + 1, Y), fill = blend(PP::selectedFill); bool lighter = true; for (int sh : {16, 8, 0}) lighter = lighter && static_cast<int>((ring >> sh) & 255) > static_cast<int>((fill >> sh) & 255) + 0x30;
          Expect(b.w > 0 && lighter && NearRgb(b.At(L + 6, Y), fill, 3), "QC accueil, keyboard: the light ring inside the chosen cell, the 20 % fill within it"); }
        // The icon at 20: the same glass icon drawn alone at 20 and at 16 (same painter) gives the reference widths.
        auto alone = [&](float size) { NativeChrome::Chrome s; int w = 0;
            if (SUCCEEDED(s.InitOffscreen(root, 192, 32, 32))) { const std::wstring f = out + L"\\accueil-icone-" + std::to_wstring(static_cast<int>(size)) + L"@192.png";
                s.RenderTarget()->BeginDraw(); s.RenderTarget()->Clear(D2D1::ColorF(blend(PP::selectedFill), 1)); s.GlassProfileGlyph(ProfileIcons::Fill(L"briefcase"), {0, 0, 32, 32}, size, K::Col(ink)); s.RenderTarget()->EndDraw();
                if (SUCCEEDED(s.SavePng(f.c_str()))) w = InkWidth(ReadPng(f), 0, 0, 64, 64, blend(PP::selectedFill)); }
            s.Dispose(); return w; };
        const int w20 = alone(PP::glassGlyph), w16 = alone(16), got = InkWidth(a, L + 8, T + 8, R - 8, B - 8, blend(PP::selectedFill));   // 4 DIP in: clear of the cell's rounded corners
        { char what[200]; std::snprintf(what, sizeof what, "QC accueil: the glass icon at %.0f (%d px wide at 2x; alone at 20: %d, at 16: %d)", PP::glassGlyph, got, w20, w16);
          Expect(w20 > w16 + 4 && std::abs(got - w20) <= 1, what); }
    }
    // ---- First launch (Fix, 0.3.1970): a profile whose icon is no longer offered saw « Mallette » chosen and no cell for
    // its own icon. As Réglages (card F · A; PROVISIONAL in this strip): the old icon keeps its own cell at the strip's
    // start, chosen until another one is; the stored key is never replaced without a choice. ----
    {
        I18n::SetForProcess(I18n::Locale::Fr);   // the blocks above leave the window's last language (English)
        using W = UI::Window; const int oldId = W::IconBase + ProfileIcons::count;
        const std::wstring dir = out + L"\\premier-lancement"; CreateDirectoryW(dir.c_str(), nullptr);
        const wchar_t* labels[] = {L"Famille", L"Études", L"Pinceau", L"Vélo", L"Poignée de main"};   // the catalogue's names
        const std::wstring briefcaseName = I18n::T(ProfileIcons::all[ProfileIcons::IndexOf(L"briefcase")].label.id);
        int which = 0;
        for (const wchar_t* key : {L"users-three", L"graduation-cap", L"paint-brush", L"bicycle", L"handshake"}) {
            Profiles::Profile seed = UI::PaperSeed(L"default", L"Alex"); seed.icon = key; const bool shots = which < 2; char what[260];
            Fixture f; f.root = root; f.out = out; f.Setup(true, &seed); f.window.ActivateForTest(W::Primary);
            int n = 0, sel = 0; bool first = false, briefcase = false;
            for (const auto& x : f.window.UiaNodesForTest()) if (x.automationId == L"OnboardingIcon") { ++n; if (x.selected) ++sel;
                if (x.position == 1) first = x.key == oldId && x.selected && x.count == 11 && x.name == std::wstring(labels[which]) + L", ancienne icône, plus proposée";
                if (x.name == briefcaseName) briefcase = !x.selected && x.position == 2; }
            std::snprintf(what, sizeof what, "premier lancement %ls: « %ls, ancienne icône, plus proposée » first of 11 and chosen; « Mallette » 2nd, not chosen (%d items, %d chosen)", key, labels[which], n, sel);
            Expect(f.window.Flow().screen() == Screen::Profile && n == 11 && sel == 1 && first && briefcase, what);
            D2D1_RECT_F oc{}, bc{}; for (const auto& i : f.window.ItemsForTest(probe)) { if (i.first == oldId) oc = i.second; if (i.first == W::IconBase) bc = i.second; }
            std::snprintf(what, sizeof what, "premier lancement %ls: its cell of 32 at the strip's start (132, 465), the first new one 8 + 1 + 8 after it (181)", key);
            Expect(Near(oc.left, 132, .01f) && Near(oc.top, 465, .01f) && Near(oc.right - oc.left, 32, .01f) && Near(oc.bottom - oc.top, 32, .01f) && Near(bc.left, 181, .01f), what);
            Expect(f.window.HitForTest(probe, oc.left + 16, oc.top + 16) == oldId, "premier lancement: a click on the old cell reaches it");
            const auto ink = K::Ink(seed); const std::uint32_t inkRgb = static_cast<std::uint32_t>(ink.r) << 16 | static_cast<std::uint32_t>(ink.g) << 8 | ink.b;
            if (shots) {
                const std::wstring path = dir + L"\\accueil-" + key + L"-souris@192.png";
                Expect(f.window.RenderForTest(192, path.c_str()), "premier lancement: board 2 renders at 2x");
                const Png a = ReadPng(path); const int Y = 465 * 2 + 32, bgX = 131 * 2 - 6; const std::uint32_t bg = a.At(bgX, Y);
                auto blend = [&](std::uint32_t to, float t) { std::uint32_t o = 0; for (int sh : {16, 8, 0}) { const int fr = static_cast<int>((bg >> sh) & 255), e = static_cast<int>((to >> sh) & 255); o |= static_cast<std::uint32_t>(static_cast<int>(fr + (e - fr) * t + .5f)) << sh; } return o; };
                const std::uint32_t chosen = blend(inkRgb, ProfileIcons::Picker::selectedFill), rule = blend(0xFFFFFF, .10f);   // card F · A: white 10 %
                std::snprintf(what, sizeof what, "premier lancement %ls, 2x: the old cell chosen (%06X, want %06X), the rule white 10 %% at 172 (%06X, want %06X), « Mallette » not chosen (%06X)", key, a.At(132 * 2 + 2, Y), chosen, a.At(172 * 2, Y), rule, a.At(181 * 2 + 2, Y));
                Expect(a.w > 0 && NearRgb(a.At(132 * 2 + 2, Y), chosen, 3) && NearRgb(a.At(172 * 2, Y), rule, 3) && NearRgb(a.At(172 * 2 - 4, Y), bg, 2) && NearRgb(a.At(173 * 2 + 4, Y), bg, 2) && NearRgb(a.At(181 * 2 + 2, Y), bg, 3), what);
            }
            f.window.ActivateForTest(W::Primary);
            std::snprintf(what, sizeof what, "premier lancement %ls: « Continuer » saves the profile with its old icon, the key unchanged", key);
            Expect(f.saved == 1 && f.savedProfile.icon == key, what);
            // Keyboard, as Réglages: ← ↑ on the old cell do nothing, → reaches « Mallette », ← comes back; Entrée saves the old key.
            Fixture k; k.root = root; k.out = out; k.Setup(true, &seed); k.window.KeyForTest(VK_RETURN); k.window.KeyForTest(VK_TAB); k.window.KeyForTest(VK_TAB);
            const bool at = k.window.FocusForTest() == W::Icons && k.window.Draft().icon == key;
            if (shots) { const std::wstring path = dir + L"\\accueil-" + key + L"-clavier@192.png"; Expect(k.window.RenderForTest(192, path.c_str()), "premier lancement: board 2 renders at 2x, keyboard"); }
            k.window.KeyForTest(VK_LEFT); k.window.KeyForTest(VK_UP); const bool still = k.window.Draft().icon == key;
            k.window.KeyForTest(VK_RIGHT); const bool next = k.window.Draft().icon == L"briefcase";
            if (shots) { const std::wstring path = dir + L"\\accueil-" + key + L"-apres-choix@192.png"; Expect(k.window.RenderForTest(192, path.c_str()), "premier lancement: board 2 renders at 2x, another icon chosen"); }
            bool kept = false; for (const auto& i : k.window.ItemsForTest(probe)) kept = kept || i.first == oldId;
            k.window.KeyForTest(VK_LEFT); const bool back = k.window.Draft().icon == key;
            k.window.KeyForTest(VK_RETURN);
            std::snprintf(what, sizeof what, "premier lancement %ls, keyboard: Tab keeps the old icon, ← ↑ there do nothing, → chooses « Mallette » (old cell kept), ← takes the old one back, Entrée saves it", key);
            Expect(at && still && next && kept && back && k.saved == 1 && k.savedProfile.icon == key, what);
            ++which;
        }
        Fixture none; none.root = root; none.out = out; none.Setup(); none.window.ActivateForTest(W::Primary);
        bool extra = false; for (const auto& i : none.window.ItemsForTest(probe)) extra = extra || i.first == oldId;
        Expect(!extra, "premier lancement: an offered icon (the sample heart) gives no old cell, the strip as before");
    }
    {
        I18n::SetForProcess(I18n::Locale::En);
        Fixture f; f.root = root; f.out = out; f.Setup(); using W = UI::Window;
        Expect(f.Shot(L"en-1"), "render: board 1 in English");
        f.window.ActivateForTest(W::Primary);
        Profiles::Profile violet = UI::PaperSeed(L"default", L"Studio"); violet.hue = 300; violet.intensity = .14f; violet.icon = L"compass"; f.window.SetDraftForTest(violet);
        Expect(f.Shot(L"en-2-violet"), "render: board 2 in English, violet profile, another icon (the strip scrolled)");
        f.window.ActivateForTest(W::Primary); Expect(f.Shot(L"en-3-violet"), "render: board 3 in English");
        f.window.ActivateForTest(W::SkipStep); Expect(f.Shot(L"en-6-violet"), "render: board 6 follows the profile colour");
        I18n::SetForProcess(I18n::Locale::Fr);
        Fixture loop; loop.root = root; loop.out = out; loop.Setup();
        loop.window.SetShaderSecondsForTest(Onboarding::HalftoneLoopSeconds * .5); Expect(loop.Shot(L"1-loop-half"), "render: board 1 half a turn into the loop");
        loop.window.SetShaderSecondsForTest(Onboarding::HalftoneLoopSeconds); Expect(loop.Shot(L"1-loop-full"), "render: board 1 after one full turn");
    }
    probe.Dispose();
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
