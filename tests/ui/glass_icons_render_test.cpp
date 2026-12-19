// Jiggicons glass identity icons (src/glass-icons.h, src/icon-tint.h) drawn by the production painters off screen
// (software Direct2D into WIC: no window, no WebView2, no profile), for the side-by-side with Paper « 06 · Favoris »
// (a2PF9 the picker in the 7 tints, a2TAL the rule's examples), plus checks:
//  - the « Icône » picker: every cell, chosen or not, draws its icon in the profile's colour (a2PF9), the chosen cell
//    keeps its plate; a grey profile (« Personnel », or an intensity under 5 %) draws no hue at all;
//  - the profile button (18 DIP, a2PF9 / a2SSI) and the profile menu's rows in the profile's colour.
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
    PM::Model model; model.tabCount = 1;
    for (const auto& k : cases) {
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
    model.profiles.front().current = true;
    PM::Menu menu; Expect(menu.RenderForTest(model, root, -1, -1, false, (out + L"\\menu-profils.png").c_str(), nullptr), "profile menu renders (every row's glass icon)");
    std::printf("%d failed\n", failures);
    return failures ? 1 : 0;
}
