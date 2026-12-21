// Jiggicons glass identity icons (src/glass-icons.h, src/icon-tint.h) drawn by the production painters off screen
// (software Direct2D into WIC: no window, no WebView2, no profile), for the side-by-side with Paper « 06 · Favoris »
// (a2PF9 the picker in the 7 tints, a2TAL the rule's examples), plus checks:
//  - the « Icône » picker: every cell, chosen or not, draws its icon in the profile's colour (a2PF9), the chosen cell
//    keeps its plate; a grey profile (« Personnel », or an intensity under 5 %) draws no hue at all;
//  - the profile button (18 DIP, a2PF9 / a2SSI) and the profile menu's rows in the profile's colour;
//  - a profile with an old icon (Famille, Diplôme, Pinceau, Vélo, Poignée de main; Paper 06 · Favoris « Cas non dessinés »
//    F, choice A): its own cell left of the grid, chosen, the 1 x 68 rule 8 from it and 8 from the grid, the grid in place;
//    another icon chosen and saved at once, the old cell kept to come back to it, gone at the next display; the arrows
//    and the spoken name of the card; never in the creation window (a new profile starts from an offered icon).
// Usage: glass_icons_render_test.exe <repo root> <output dir>
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <wincodec.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include "../../src/profile-menu.h"
#include "../../src/profile-editor.h"

namespace PM = NativeChrome::ProfileMenu; namespace PE = NativeChrome::ProfileEditor;
static int failures = 0;
static void Expect(bool ok, const char* what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++failures; }

// Clearly coloured pixels (HSV saturation > .35, value > .3) of a PNG inside `box` (DIP at `k`): how many, their mean hue.
struct Hues { int count = 0; double hue = -1; };
static Hues HuesIn(const std::wstring& path, D2D1_RECT_F box, float k) {
    IWICImagingFactory* f = nullptr; IWICBitmapDecoder* d = nullptr; IWICBitmapFrameDecode* fr = nullptr; IWICFormatConverter* c = nullptr; Hues h; double sx = 0, sy = 0;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) && SUCCEEDED(f->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d)) &&
        SUCCEEDED(d->GetFrame(0, &fr)) && SUCCEEDED(f->CreateFormatConverter(&c)) && SUCCEEDED(c->Initialize(fr, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
        const int x0 = std::max(0, static_cast<int>(box.left * k)), y0 = std::max(0, static_cast<int>(box.top * k)), x1 = static_cast<int>(box.right * k), y1 = static_cast<int>(box.bottom * k);
        if (x1 > x0 && y1 > y0) { std::vector<BYTE> px(static_cast<size_t>(x1 - x0) * (y1 - y0) * 4); WICRect r{x0, y0, x1 - x0, y1 - y0};
            if (SUCCEEDED(c->CopyPixels(&r, (x1 - x0) * 4, static_cast<UINT>(px.size()), px.data()))) for (size_t i = 0; i < px.size(); i += 4) {
                const double b = px[i] / 255.0, g = px[i + 1] / 255.0, rd = px[i + 2] / 255.0, hi = std::max({rd, g, b}), lo = std::min({rd, g, b}), span = hi - lo;
                if (hi <= .3 || span / hi <= .35) continue;
                const double deg = hi == rd ? 60 * std::fmod((g - b) / span + 6, 6.0) : hi == g ? 60 * ((b - rd) / span + 2) : 60 * ((rd - g) / span + 4);
                sx += std::cos(deg * 3.14159265358979 / 180); sy += std::sin(deg * 3.14159265358979 / 180); ++h.count;
            } }
    }
    if (h.count) { h.hue = std::atan2(sy, sx) * 180 / 3.14159265358979; if (h.hue < 0) h.hue += 360; }
    if (c) c->Release(); if (fr) fr->Release(); if (d) d->Release(); if (f) f->Release(); return h;
}
// One pixel of a PNG (0xRRGGBB), at DIP (x, y) scaled by k.
static std::uint32_t PixelAt(const std::wstring& path, float x, float y, float k) {
    IWICImagingFactory* f = nullptr; IWICBitmapDecoder* d = nullptr; IWICBitmapFrameDecode* fr = nullptr; IWICFormatConverter* c = nullptr; std::uint32_t out = 0xFFFFFFFF;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) && SUCCEEDED(f->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d)) &&
        SUCCEEDED(d->GetFrame(0, &fr)) && SUCCEEDED(f->CreateFormatConverter(&c)) && SUCCEEDED(c->Initialize(fr, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
        BYTE px[4] = {}; WICRect r{static_cast<int>(x * k), static_cast<int>(y * k), 1, 1};
        if (SUCCEEDED(c->CopyPixels(&r, 4, 4, px))) out = static_cast<std::uint32_t>(px[2]) << 16 | static_cast<std::uint32_t>(px[1]) << 8 | px[0];
    }
    if (c) c->Release(); if (fr) fr->Release(); if (d) d->Release(); if (f) f->Release(); return out;
}
static bool Near(std::uint32_t a, std::uint32_t b, int tol) {
    for (int sh : {16, 8, 0}) if (std::abs(static_cast<int>((a >> sh) & 255) - static_cast<int>((b >> sh) & 255)) > tol) return false;
    return true;
}
static double HueOf(ProfileColor::Rgb8 c) {
    const double r = c.r / 255.0, g = c.g / 255.0, b = c.b / 255.0, hi = std::max({r, g, b}), lo = std::min({r, g, b}), span = hi - lo;
    if (span <= 0) return -1;
    return hi == r ? 60 * std::fmod((g - b) / span + 6, 6.0) : hi == g ? 60 * ((b - r) / span + 2) : 60 * ((r - g) / span + 4);
}
static double Apart(double a, double b) { return std::fabs(std::fmod(a - b + 540, 360.0) - 180); }

int wmain(int argc, wchar_t** argv) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (argc < 3) return 2;
    const std::wstring root = argv[1], out = argv[2];
    CreateDirectoryW(out.c_str(), nullptr);
    // The 7 Paper tints (a2PF9's legend), the designer's 3 examples (a2TAL), a free violet and a low intensity. A colour
    // code goes through the editor's own « Code couleur » (FromHex): a profile always shows at OKLCH L .78.
    struct Case { const wchar_t* name; const wchar_t* hex; int hue; float intensity; bool neutral; const wchar_t* icon; };
    const Case cases[] = {
        {L"bleu", L"#3E67FF", 0, 0, false, L"house"},          {L"vert", L"#6FD087", 0, 0, false, L"game-controller"},
        {L"cyan", L"#4FC3D9", 0, 0, false, L"code"},           {L"violet", L"#B49BFF", 0, 0, false, L"heart"},
        {L"rose", L"#F08BC4", 0, 0, false, L"briefcase"},      {L"orange", L"#F0714C", 0, 0, false, L"leaf"},
        {L"gris-personnel", nullptr, 0, 0, true, L"airplane-tilt"},
        {L"exemple-vert-eau", L"#3FBFA0", 0, 0, false, L"beach-ball"}, {L"exemple-brun", L"#B07A4A", 0, 0, false, L"compass"},
        {L"exemple-jaune", L"#E3D04A", 0, 0, false, L"square-multiple"},
        {L"libre-violet-285", nullptr, 285, .10f, false, L"heart"}, {L"libre-faible-30-intensite-3", nullptr, 30, .005f, false, L"house"},
        {L"libre-ambre-55", nullptr, 55, .14f, false, L"briefcase"},
    };
    PM::Model model; model.tabCount = 1; int caseIndex = 0;
    for (const auto& k : cases) {
        const bool tint = caseIndex++ < 7;   // the 7 tints: the picker's states, cropped, for the owner (19/12)
        Profiles::Profile p; p.id = L"p"; p.name = k.name; p.icon = k.icon; p.hue = k.hue; p.intensity = k.intensity; p.neutral = k.neutral;
        if (k.hex) { int hue = 0; float chroma = 0; Expect(ProfileColor::FromHex(k.hex, hue, chroma), "colour code read"); p.hue = hue; p.intensity = chroma; p.neutral = chroma <= 0; }
        const auto ink = PE::InkOf(p); const double inkHue = HueOf(ink);
        const std::uint32_t inkRgb = static_cast<std::uint32_t>(ink.r) << 16 | static_cast<std::uint32_t>(ink.g) << 8 | ink.b;
        const bool grey = IconTint::Detail::ToHsl(inkRgb).s < IconTint::greyUnder;   // the rule: saturation under 5 %, no hue
        std::printf("     %ls: ink %ls (hue %.0f)\n", k.name, ProfileColor::Hex(ink).c_str(), inkHue);
        // The editor's block (« Icône » picker, the colour, the preview) at 2x.
        PE::Editor ed; ed.SetWidth(368); ed.SetValue(p);
        NativeChrome::Chrome c; const float h = ed.Height(); const std::wstring file = out + L"\\editeur-" + k.name + L"@2x.png";
        if (SUCCEEDED(c.InitOffscreen(root, 192, 368, h))) {
            c.RenderTarget()->BeginDraw(); c.RenderTarget()->Clear(D2D1::ColorF(0x17 / 255.f, 0x17 / 255.f, 0x17 / 255.f)); ed.Paint(c, {0, 0}); c.RenderTarget()->EndDraw();
            Expect(SUCCEEDED(c.SavePng(file.c_str())), "editor renders");
            int coloured = 0, cells = 0; double worst = 0;
            for (int i = 0; i < ProfileIcons::count; ++i) {
                const auto r = ed.Cell(i); const auto hues = HuesIn(file, {r.left + 4, r.top + 4, r.right - 4, r.bottom - 4}, 2); ++cells;
                if (hues.count > 20) { ++coloured; worst = std::max(worst, Apart(hues.hue, inkHue)); }
                else if (!grey) std::printf("     cell %d: %d coloured pixels\n", i, hues.count);
            }
            std::printf("     %d / %d cells in colour, hue at most %.0f degrees from the ink\n", coloured, cells, worst);
            if (grey) Expect(coloured == 0, "grey profile: no hue in the picker");
            else Expect(coloured == cells && worst <= 20, "every icon of the picker in the profile's colour, chosen or not (a2PF9)");
        }
        c.Dispose();
        if (tint) {   // The « Icône » picker (owner, 19/12): 2 x 5 centred; chosen = the ink at 20 %, no ring; the light ring only for keyboard focus.
            const float top = ed.IconsTop() - PE::Layout::label - PE::Layout::labelGap - 6, h2 = PE::Layout::label + PE::Layout::labelGap + 2 * PE::Layout::cell + PE::Layout::cellGap + 16;
            const int chosen = ProfileIcons::IndexOf(p.icon.c_str()), other = (chosen + 2) % ProfileIcons::count;
            const auto bg = 0x171717u; auto blend = [&](float a) { const int r = static_cast<int>(0x17 + (ink.r - 0x17) * a + .5f), g = static_cast<int>(0x17 + (ink.g - 0x17) * a + .5f), b = static_cast<int>(0x17 + (ink.b - 0x17) * a + .5f); return static_cast<std::uint32_t>(r << 16 | g << 8 | b); };
            for (int state = 0; state < 3; ++state) {
                PE::Editor e2; e2.SetWidth(368); e2.SetValue(p);
                if (state == 1) e2.TestFocus(PE::Icons);   // keyboard focus on the chosen icon (a radio group: focus = choice)
                if (state == 2) { const auto o = e2.Cell(other); e2.PointerMove((o.left + o.right) / 2, (o.top + o.bottom) / 2); }   // the pointer over another icon
                const wchar_t* tag = state == 0 ? L"choisi" : state == 1 ? L"choisi-focus-clavier" : L"survol-autre";
                const std::wstring f2 = out + L"\\selecteur-" + k.name + L"-" + tag + L"@2x.png";
                NativeChrome::Chrome s2;
                if (SUCCEEDED(s2.InitOffscreen(root, 192, 368, h2))) {
                    s2.RenderTarget()->BeginDraw(); s2.RenderTarget()->Clear(D2D1::ColorF(0x17 / 255.f, 0x17 / 255.f, 0x17 / 255.f)); e2.Paint(s2, {0, -top}); s2.RenderTarget()->EndDraw();
                    Expect(SUCCEEDED(s2.SavePng(f2.c_str())), "picker crop renders");
                    auto cell = [&](int i) { auto r = e2.Cell(i); r.top -= top; r.bottom -= top; return r; };
                    const auto r = cell(chosen), o = cell(other);
                    const std::uint32_t inside = PixelAt(f2, r.left + 1, (r.top + r.bottom) / 2, 2), edge = PixelAt(f2, r.left + .25f, (r.top + r.bottom) / 2, 2), outside = PixelAt(f2, r.left - 3, (r.top + r.bottom) / 2, 2);   // the focus ring: 2 DIP, 2 to 4 DIP outside the cell (as before)
                    if (state == 0) {
                        Expect(Near(inside, blend(.20f), 3) && Near(edge, blend(.20f), 3), "chosen: the ink at 20 % up to its edge, no ring");
                        Expect(Near(outside, bg, 1), "chosen without focus: nothing around the cell");
                        Expect(cell(0).left == 96 && cell(4).right == 368 - 96 && cell(5).left == cell(0).left && cell(9).right == cell(4).right, "2 x 5 centred in 368 (96 | 176 | 96), both rows on the same columns");
                    } else if (state == 1) {
                        Expect(Near(inside, blend(.20f), 3), "chosen with keyboard focus: the same 20 % fill");
                        Expect(((outside >> 16) & 255) > 0x50 && ((outside >> 16) & 255) == ((outside >> 8) & 255), "chosen with keyboard focus: the light 2 DIP ring outside the cell");
                    } else {
                        const std::uint32_t hover = PixelAt(f2, o.left + 1, (o.top + o.bottom) / 2, 2);
                        Expect(Near(hover, 0x262626, 2), "another icon under the pointer: the white 6 % hover, unchanged");
                        Expect(Near(PixelAt(f2, r.left + 1, (r.top + r.bottom) / 2, 2), blend(.20f), 3), "the chosen cell keeps its fill meanwhile");
                    }
                }
                s2.Dispose();
            }
        }
        // The profile button, 44 x 44 at 2x (its 18 DIP glass icon on the plate).
        NativeChrome::Chrome b;
        if (SUCCEEDED(b.InitOffscreen(root, 192, 44, 44))) {
            b.SetProfileButton(k.name, ProfileIcons::Fill(p.icon.c_str()), PE::Color(ink), false);
            b.RenderTarget()->BeginDraw(); b.RenderTarget()->Clear(D2D1::ColorF(0x17 / 255.f, 0x17 / 255.f, 0x17 / 255.f)); b.DrawProfileButton(0, 0, NativeChrome::Motion::Now()); b.RenderTarget()->EndDraw();
            const std::wstring bf = out + L"\\bouton-" + k.name + L"@2x.png"; Expect(SUCCEEDED(b.SavePng(bf.c_str())), "button renders");
            const auto hues = HuesIn(bf, {6, 6, 38, 38}, 2);
            if (!grey) Expect(hues.count > 30 && Apart(hues.hue, inkHue) <= 20, "profile button: the glass icon in the profile's colour");
        }
        b.Dispose();
        PM::Profile row; row.id = std::wstring(L"p") + k.name; row.name = k.name; row.icon = p.icon; row.ink = PE::Color(ink); row.windows = 1; model.profiles.push_back(row);
    }
    {   // F · A: an old icon keeps its own cell for the display that started with it.
        int hue = 0; float chroma = 0; Expect(ProfileColor::FromHex(L"#6FD087", hue, chroma), "old icon: colour code read");
        auto profile = [&](const wchar_t* icon) { Profiles::Profile p; p.id = L"famille"; p.name = L"Famille"; p.icon = icon; p.hue = hue; p.intensity = chroma; return p; };
        const auto ink = PE::InkOf(profile(L"house")); const std::uint32_t bg = 0x171717u;
        auto blend = [&](std::uint32_t to, float a) { std::uint32_t o = 0; for (int sh : {16, 8, 0}) { const int f = static_cast<int>((bg >> sh) & 255), e = static_cast<int>((to >> sh) & 255); o |= static_cast<std::uint32_t>(static_cast<int>(f + (e - f) * a + .5f)) << sh; } return o; };
        const std::uint32_t inkRgb = static_cast<std::uint32_t>(ink.r) << 16 | static_cast<std::uint32_t>(ink.g) << 8 | ink.b, chosen = blend(inkRgb, PE::Layout::selectedFill), rule = blend(0xFFFFFF, PE::Layout::oldRuleInk);
        // The editor's « Icône » block, cropped at 2x; returns the file (empty when it could not render).
        auto shoot = [&](PE::Editor& e, const std::wstring& name, float& top) {
            top = e.IconsTop() - PE::Layout::label - PE::Layout::labelGap - 6; const float h2 = PE::Layout::label + PE::Layout::labelGap + 2 * PE::Layout::cell + PE::Layout::cellGap + 16;
            const std::wstring f = out + L"\\ancienne-icone-" + name + L"@2x.png"; NativeChrome::Chrome s; bool ok = false;
            if (SUCCEEDED(s.InitOffscreen(root, 192, 368, h2))) { s.RenderTarget()->BeginDraw(); s.RenderTarget()->Clear(D2D1::ColorF(0x17 / 255.f, 0x17 / 255.f, 0x17 / 255.f)); e.Paint(s, {0, -top}); s.RenderTarget()->EndDraw(); ok = SUCCEEDED(s.SavePng(f.c_str())); }
            s.Dispose(); Expect(ok, "old icon: the picker renders"); return ok ? f : std::wstring(); };
        auto items = [](PE::Editor& e) { int n = 0; for (const auto& x : e.Nodes(0, 0, RECT{})) if (x.automationId == L"ProfileIcon") ++n; return n; };
        const wchar_t* labels[] = {L"Famille", L"Études", L"Pinceau", L"Vélo", L"Poignée de main"};   // the catalogue's names (Paper's card says « Diplôme » for the graduation cap)
        I18n::SetForProcess(I18n::Locale::Fr);
        int which = 0;
        for (const wchar_t* oldKey : {L"users-three", L"graduation-cap", L"paint-brush", L"bicycle", L"handshake"}) {
            const int old = ProfileIcons::IndexOf(oldKey); const std::wstring tag = oldKey; const bool shots = which < 2;
            Expect(old >= ProfileIcons::count && !ProfileIcons::Offered(oldKey), "old icon: not one of the 10 offered");
            PE::Editor e; e.SetWidth(368); int saves = 0; std::wstring saved;
            PE::Editor::Hooks h; h.changed = [&](const Profiles::Profile& v, PE::Stop) { ++saves; saved = v.icon; }; e.TestAttach(h, PE::Style::Drawer);
            e.Display(profile(oldKey));
            // Geometry: 32 at x 47 (368 wide: grid at 96), the rule 1 x 68 at 87, 8 from the cell and 8 from the grid; the grid in place.
            const auto oc = e.OldCell(), orl = e.OldRule();
            Expect(e.OldIndex() == old && e.GridLeft() == 96 && e.Cell(0).left == 96 && oc.left == 47 && oc.right - oc.left == 32 && oc.top == e.IconsTop() && oc.bottom - oc.top == 32,
                   "old icon: its own cell of 32 left of the grid (x 47), on the first row; the grid stays at 96");
            Expect(orl.left == 87 && orl.right - orl.left == 1 && orl.top == e.IconsTop() && orl.bottom - orl.top == 68 && orl.left - oc.right == 8 && e.GridLeft() - orl.right == 8,
                   "old icon: the rule 1 x 68, 8 from the cell and 8 from the grid");
            {   const auto nodes = e.Nodes(0, 0, RECT{}); int n = 0, sel = 0; bool firstOld = false, housePos = false;
                for (const auto& x : nodes) if (x.automationId == L"ProfileIcon") { ++n; if (x.selected) ++sel;
                    if (n == 1) firstOld = x.name == std::wstring(labels[which]) + L", ancienne icône, plus proposée" && x.selected && x.position == 1 && x.count == 11;
                    if (x.name == I18n::T(ProfileIcons::all[0].label.id)) housePos = x.position == 2 && x.count == 11; }
                char what[200]; std::snprintf(what, sizeof what, "old icon: spoken « %ls, ancienne icône, plus proposée », first of 11, chosen; the grid follows", labels[which]);
                Expect(n == 11 && sel == 1 && firstOld && housePos, what); }
            float top = 0;
            if (shots) {
                const std::wstring f = shoot(e, tag + L"-souris", top); const float my = e.IconsTop() - top + 16;
                Expect(Near(PixelAt(f, oc.left + 1, my, 2), chosen, 3), "old icon, mouse: its cell chosen (the ink at 20 %)");
                Expect(Near(PixelAt(f, orl.left + .5f, e.IconsTop() - top + 34, 2), rule, 2), "old icon: the rule in white at 10 %");
                Expect(Near(PixelAt(f, oc.right + 4, my, 2), bg, 1) && Near(PixelAt(f, orl.right + 4, my, 2), bg, 1), "old icon: nothing between the cell, the rule and the grid");
                bool grid = true; for (int i = 0; i < ProfileIcons::count; ++i) { const auto r = e.Cell(i); grid = grid && Near(PixelAt(f, r.left + 1, (r.top + r.bottom) / 2 - top, 2), bg, 2); }
                Expect(grid, "old icon: no grid cell chosen");
            }
            // Keyboard: the ring on the old cell; the arrows of the card. Every move chooses and saves.
            e.TestFocus(PE::Icons);
            if (shots) { const std::wstring f = shoot(e, tag + L"-clavier", top); const float my = e.IconsTop() - top + 16;
                const std::uint32_t ring = PixelAt(f, oc.left - 3, my, 2), firstCell = PixelAt(f, e.Cell(0).left - 3, my, 2);
                Expect(((ring >> 16) & 255) > 0x50 && Near(firstCell, bg, 1), "old icon, keyboard: the focus ring on the old cell, as on the others (not on the first grid cell)"); }
            for (WPARAM k : {VK_LEFT, VK_UP, VK_DOWN}) e.Key(k);
            Expect(e.Value().icon == oldKey && saves == 0, "old icon: ← ↑ ↓ from the old cell do nothing");
            e.Key(VK_RIGHT); Expect(e.Value().icon == L"house" && saves == 1 && saved == L"house", "old icon: → from the old cell chooses and saves the house");
            e.Key(VK_LEFT); Expect(e.Value().icon == oldKey && saves == 2 && saved == oldKey, "old icon: ← from the house comes back to the old icon (saved, its key unchanged)");
            { const auto leaf = e.Cell(5); e.PointerDown((leaf.left + leaf.right) / 2, (leaf.top + leaf.bottom) / 2); e.Key(VK_LEFT); }
            Expect(e.Value().icon == L"leaf" && saves == 3, "old icon: ← from the leaf (2nd row's start) does nothing");
            // A click elsewhere: chosen and saved at once; the old cell stays for this display (one click takes it back).
            { const auto house = e.Cell(0); e.PointerDown((house.left + house.right) / 2, (house.top + house.bottom) / 2); }
            Expect(e.Value().icon == L"house" && saves == 4 && saved == L"house" && e.OldIndex() == old, "old icon: a click on the house chooses and saves it, the old cell stays");
            e.TestFocus(PE::None);
            if (shots) { const std::wstring f = shoot(e, tag + L"-apres-clic", top); const float my = e.IconsTop() - top + 16;
                Expect(Near(PixelAt(f, oc.left + 1, my, 2), bg, 2) && Near(PixelAt(f, e.Cell(0).left + 1, my, 2), chosen, 3) && Near(PixelAt(f, orl.left + .5f, my, 2), rule, 2), "old icon after a click: the house chosen, the old cell and its rule still there"); }
            e.SetValue(profile(L"house"));
            Expect(e.OldIndex() == old && items(e) == 11, "old icon: a refresh of the same profile keeps the old cell");
            { const auto o = e.OldCell(); e.PointerDown((o.left + o.right) / 2, (o.top + o.bottom) / 2); }
            Expect(e.Value().icon == oldKey && saves == 5 && saved == oldKey, "old icon: a click on the old cell takes it back (saved)");
            e.Key(VK_RIGHT); e.Display(profile(L"house"));   // the next display: the icon is no longer the old one
            Expect(e.OldIndex() < 0 && items(e) == 10, "old icon: gone at the next display once the icon has changed");
            if (shots) { const std::wstring f = shoot(e, tag + L"-reaffiche", top); const float my = e.IconsTop() - top + 16;
                Expect(Near(PixelAt(f, oc.left + 1, my, 2), bg, 1) && Near(PixelAt(f, orl.left + .5f, my, 2), bg, 1) && Near(PixelAt(f, e.Cell(0).left + 1, my, 2), chosen, 3), "old icon, next display: no old cell, no rule, the grid in place"); }
            e.Display(profile(oldKey)); Expect(e.OldIndex() == old, "old icon: still the old icon at the next display: the cell is there again");
            ++which;
        }
        {   I18n::SetForProcess(I18n::Locale::En); PE::Editor e; e.SetWidth(368); e.Display(profile(L"users-three")); bool en = false;
            for (const auto& x : e.Nodes(0, 0, RECT{})) if (x.automationId == L"ProfileIcon" && x.position == 1) en = x.name == L"Family, old icon, no longer offered";
            Expect(en, "old icon EN: « Family, old icon, no longer offered »"); I18n::SetForProcess(I18n::Locale::Fr); }
        {   PE::Editor e; e.SetWidth(368); e.Display(profile(L"heart"));
            Expect(e.OldIndex() < 0 && items(e) == 10, "no old icon: no extra cell, the grid alone");
            PE::Editor narrow; narrow.SetWidth(292); narrow.Display(profile(L"users-three"));
            Expect(narrow.GridLeft() == 58 && narrow.OldCell().left == 9, "old icon in the drawer's 292: the cell at x 9, the grid in place");
            PE::Editor never; never.SetWidth(292); never.SetValue(profile(L"graduation-cap"));   // a first value without Display() (Réglages' first display)
            Expect(never.OldIndex() == ProfileIcons::IndexOf(L"graduation-cap") && never.Value().icon == L"graduation-cap" && items(never) == 11, "old icon: a first value without Display() gives the old cell too, the key unchanged"); }
        {   Profiles::Registry reg; Expect(ProfileIcons::Offered(Profiles::FirstUnusedIcon(reg).c_str()), "creation window: a new profile starts from an offered icon");
            for (const wchar_t* k : {L"users-three", L"graduation-cap", L"paint-brush", L"bicycle", L"handshake"}) { Profiles::Profile p; p.id = k; p.icon = k; reg.items.push_back(p); }
            for (int i = 0; i < ProfileIcons::count; ++i) { Profiles::Profile p; p.id = std::wstring(L"o") + std::to_wstring(i); p.icon = ProfileIcons::all[i].key; reg.items.push_back(p); }
            Expect(ProfileIcons::Offered(Profiles::FirstUnusedIcon(reg).c_str()), "creation window: even with every icon in use, never an old one (the old cell never shows there)"); }
    }
    model.profiles.front().current = true;
    PM::Menu menu; Expect(menu.RenderForTest(model, root, -1, -1, false, (out + L"\\menu-profils.png").c_str(), nullptr), "profile menu renders (every row's glass icon)");
    std::printf("%d failed\n", failures);
    return failures ? 1 : 0;
}
