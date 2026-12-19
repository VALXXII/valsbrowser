// Jiggicons glass icons for profiles and favorites folders (src/glass-icons.h, src/icon-tint.h, src/profile-icons.h,
// src/bookmark-folder-style.h): the tables, the designer's colour rule against Paper's 7 palettes and its 3 examples
// (« Browser Design », page « 06 · Favoris », board a2TAL section 6 A), and the keys earlier builds stored.
#include "../src/bookmark-folder-style.h"
#include "../src/icon-tint.h"
#include "../src/profile-icons.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); std::exit(1); } } while (0)

namespace {
int Diff(std::uint32_t a, std::uint32_t b) {
    int worst = 0;
    for (int shift : {16, 8, 0}) worst = std::max(worst, std::abs(static_cast<int>((a >> shift) & 0xFF) - static_cast<int>((b >> shift) & 0xFF)));
    return worst;
}
// The roles a profile icon uses (the folder roles stay the blue reference's, recoloured the same way).
constexpr GlassIcons::Role profileRoles[] = {GlassIcons::Glass, GlassIcons::Rim, GlassIcons::Body, GlassIcons::Body2, GlassIcons::Light,
                                             GlassIcons::Solid, GlassIcons::Sheen, GlassIcons::Dark, GlassIcons::Edge};
int Worst(const IconTint::Palette& a, const IconTint::Palette& b) {
    int worst = 0;
    for (auto r : profileRoles) for (int k = 0; k < 2; ++k) {
        CHECK(a.stop[r][k].alpha == b.stop[r][k].alpha);   // opacities never change
        const int d = Diff(a.stop[r][k].rgb, b.stop[r][k].rgb); if (d > worst) worst = d;
    }
    return worst;
}
int Count(const GlassIcons::Icon& icon) {   // shapes with path data, every one well formed
    int n = 0;
    for (const auto& layer : icon.layers) {
        if (layer.mode != GlassIcons::Plain) CHECK(layer.mask[0].d && layer.mask[0].d[0] == 'M');
        for (const auto& s : layer.shapes) if (s.d) { CHECK(s.d[0] == 'M' && (s.fill.role != GlassIcons::None || s.stroke.role != GlassIcons::None)); ++n; }
    }
    return n;
}
}

int main() {
    using namespace GlassIcons;
    // ---- Tables -------------------------------------------------------------------------------------------------
    {
        CHECK(profileIconCount == 10 && folderIconCount == 12);
        std::set<const Icon*> seen;
        for (auto* i : profileIcons) { CHECK(i && Count(*i) > 0 && seen.insert(i).second); }
        for (auto* i : folderIcons) { CHECK(i && Count(*i) > 0 && seen.insert(i).second); }
        for (auto* i : {&graduationCap, &paintBrush, &bicycle, &handshake}) CHECK(Count(*i) > 0 && seen.insert(i).second);
        for (int t = 0; t < TintCount; ++t) {   // white stays white in every tint
            CHECK(palette[t][Rim][0].rgb == 0xFFFFFF && palette[t][Sheen][0].rgb == 0xFFFFFF && palette[t][BadgeGlyph][0].rgb == 0xFFFFFF);
            CHECK(IconTint::Of(static_cast<Tint>(t)).stop[Glass][0].rgb == palette[t][Glass][0].rgb);
        }
        CHECK(IconTint::Of(TintCount) == IconTint::Of(Gris));
    }
    // ---- The rule (a2TAL 6 A) against Paper's palettes ---------------------------------------------------------------
    {
        CHECK(IconTint::VioletWeight(270) == 1 && IconTint::VioletWeight(242.5) == .5 && IconTint::VioletWeight(297.5) == .5 && IconTint::VioletWeight(220) == 0 && IconTint::VioletWeight(310) == 0);
        for (const auto& ref : IconTint::references) {
            CHECK(IconTint::ForProfile(ref.rgb) == IconTint::Of(ref.tint));   // an exact code: the exact palette
            const int worst = Worst(IconTint::Recalculated(ref.rgb), IconTint::Of(ref.tint));
            std::printf("rule vs Paper, tint %d: %d/255\n", static_cast<int>(ref.tint), worst);
            if (ref.tint == Bleu) continue;                          // the free blue uses the accent hue 227 (designer)
            CHECK(worst <= (ref.tint == Violet ? 5 : 1));            // violet: Paper's own lightened version, up to 5
        }
        CHECK(Worst(IconTint::Recalculated(0x3E67FF), IconTint::Of(Bleu)) > 1);   // the blue profile is not the reference blue
        // The 3 examples drawn on the board (top and bottom of Glass, Light, Body2).
        struct Example { std::uint32_t ink, glass[2], light[2], body2[2]; };
        const Example examples[] = {
            {0x3FBFA0, {0x88DDC9, 0x60D2B6}, {0xC4EEE4, 0xA5E6D6}, {0x38C7A4, 0x165042}},   // vert d'eau
            {0xB07A4A, {0xD5B090, 0xC7966B}, {0xEAD8C8, 0xE0C4AB}, {0xB97C46, 0x4A321C}},   // brun
            {0xE3D04A, {0xF1E174, 0xECD746}, {0xF8F0BA, 0xF4E997}, {0xE7CD18, 0x5C520A}},   // jaune
        };
        for (const auto& e : examples) {
            const auto p = IconTint::ForProfile(e.ink);
            for (int k = 0; k < 2; ++k) CHECK(p.stop[Glass][k].rgb == e.glass[k] && p.stop[Light][k].rgb == e.light[k] && p.stop[Body2][k].rgb == e.body2[k]);
        }
        // A nearly grey profile (saturation under 5 %): no hue at all; black and white unchanged.
        const auto grey = IconTint::Recalculated(0x7C7F80);
        for (auto r : profileRoles) for (int k = 0; k < 2; ++k) { const auto v = grey.stop[r][k].rgb; CHECK(((v >> 16) & 0xFF) == (v & 0xFF) && ((v >> 8) & 0xFF) == (v & 0xFF)); }
        CHECK(IconTint::ForProfile(0x6F / 255.f, 0xD0 / 255.f, 0x87 / 255.f) == IconTint::Of(Vert));   // float inks round to the byte
    }
    // ---- Folder colour keys --------------------------------------------------------------------------------------
    {
        CHECK(IconTint::FolderTint("bleu") == Bleu && IconTint::FolderTint("ambre") == Orange && IconTint::FolderTint("gris") == Gris);
        CHECK(IconTint::FolderTint("") == Gris && IconTint::FolderTint(nullptr) == Gris && IconTint::FolderTint("turquoise") == Gris);
        for (int i = 0; i < FolderStyle::colorCount; ++i) CHECK(IconTint::FolderTint(FolderStyle::colors[i].key) == FolderStyle::colors[i].tint);
        for (int i = 0; i < FolderStyle::iconCount; ++i) CHECK(FolderStyle::icons[i].glass == folderIcons[i]);
    }
    // ---- Profile icons: 10 offered in Paper's order, the earlier ones still known --------------------------------------
    {
        CHECK(ProfileIcons::count == 10 && ProfileIcons::total == 15);
        const wchar_t* offered[] = {L"house", L"game-controller", L"code", L"heart", L"briefcase", L"leaf", L"airplane-tilt", L"beach-ball", L"compass", L"square-multiple"};
        for (int i = 0; i < ProfileIcons::count; ++i) {
            CHECK(!std::wcscmp(ProfileIcons::all[i].key, offered[i]) && ProfileIcons::Offered(offered[i]) && ProfileIcons::IndexOf(offered[i]) == i);
            CHECK(ProfileIcons::all[i].glass == profileIcons[i] && ProfileIcons::GlassOf(ProfileIcons::all[i].fill) == profileIcons[i]);
        }
        // Earlier keys: drawn (glass, Famille its old glyph), never offered, never rewritten.
        struct Legacy { const wchar_t* key; const Icon* glass; };
        const Legacy legacy[] = {{L"users-three", nullptr}, {L"graduation-cap", &graduationCap}, {L"paint-brush", &paintBrush}, {L"bicycle", &bicycle}, {L"handshake", &handshake}};
        for (const auto& l : legacy) {
            CHECK(ProfileIcons::Known(l.key) && !ProfileIcons::Offered(l.key));
            const int i = ProfileIcons::IndexOf(l.key); CHECK(i >= ProfileIcons::count && ProfileIcons::all[i].glass == l.glass);
            CHECK(ProfileIcons::GlassOf(ProfileIcons::Fill(l.key)) == l.glass);
        }
        CHECK(!ProfileIcons::Known(L"unicorn") && ProfileIcons::IndexOf(L"unicorn") == 0 && ProfileIcons::GlassOf(nullptr) == nullptr);
        CHECK(ProfileIcons::GlassOf(ProfileIcons::Bold::gear) == nullptr);   // other glyphs stay flat
    }
    std::puts("glass icons tests passed");
    return 0;
}
