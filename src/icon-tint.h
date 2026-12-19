#pragma once
// The colours a glass icon (src/glass-icons.h) is drawn in: a Palette, one gradient (two stops) per colour role.
// Pure C++17 (no Win32): unit-tested in tests/glass_icons_test.cpp.
//  - The 7 tints of Paper « 06 · Favoris » (bleu, vert, cyan, violet, rose, orange, gris): GlassIcons::palette, exact.
//  - A profile (free hue + intensity): recalculated from the profile's ink colour, see ForProfile.
//  - A favorites folder: one of the 7 tints by its colour key, see FolderTint.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include "glass-icons.h"

namespace IconTint {

struct Palette {
    GlassIcons::Stop stop[GlassIcons::RoleCount][2]{};
    bool operator==(const Palette& o) const { return !std::memcmp(stop, o.stop, sizeof(stop)); }
    bool operator!=(const Palette& o) const { return !(*this == o); }
};
inline Palette Of(GlassIcons::Tint t) {
    Palette p; if (t >= GlassIcons::TintCount) t = GlassIcons::Gris;
    for (int r = 0; r < GlassIcons::RoleCount; ++r) for (int k = 0; k < 2; ++k) p.stop[r][k] = GlassIcons::palette[t][r][k];
    return p;
}

// The colour each tint stands for: the profile tokens --color-profile-* (vert, cyan, violet, rose, gris) and Paper's
// legend dots of board a2PF9 (bleu #3E67FF, orange #F0714C). A profile whose ink is exactly one of them draws in that
// tint's exact palette.
struct Reference { GlassIcons::Tint tint; std::uint32_t rgb; };
inline constexpr Reference references[] = {
    {GlassIcons::Bleu, 0x3E67FF}, {GlassIcons::Vert, 0x6FD087}, {GlassIcons::Cyan, 0x4FC3D9}, {GlassIcons::Violet, 0xB49BFF},
    {GlassIcons::Rose, 0xF08BC4}, {GlassIcons::Orange, 0xF0714C}, {GlassIcons::Gris, 0xB3B3B3},
};

namespace Detail {
struct Hsl { double h = 0, s = 0, l = 0; };   // h 0..1
inline Hsl ToHsl(std::uint32_t rgb) {
    const double r = ((rgb >> 16) & 255) / 255.0, g = ((rgb >> 8) & 255) / 255.0, b = (rgb & 255) / 255.0;
    const double hi = std::max({r, g, b}), lo = std::min({r, g, b}), l = (hi + lo) / 2, d = hi - lo;
    if (d <= 0) return {0, 0, l};
    const double s = l <= .5 ? d / (hi + lo) : d / (2 - hi - lo);
    double h = hi == r ? (g - b) / d + (g < b ? 6 : 0) : hi == g ? (b - r) / d + 2 : (r - g) / d + 4;
    return {h / 6, s, l};
}
inline double Channel(double p, double q, double t) {
    if (t < 0) t += 1;
    if (t > 1) t -= 1;
    if (t < 1.0 / 6) return p + (q - p) * 6 * t;
    if (t < .5) return q;
    if (t < 2.0 / 3) return p + (q - p) * (2.0 / 3 - t) * 6;
    return p;
}
inline std::uint32_t FromHsl(double h, double s, double l) {
    double r = l, g = l, b = l;
    if (s > 0) { const double q = l < .5 ? l * (1 + s) : l + s - l * s, p = 2 * l - q; r = Channel(p, q, h + 1.0 / 3); g = Channel(p, q, h); b = Channel(p, q, h - 1.0 / 3); }
    auto byte = [](double v) { return static_cast<std::uint32_t>(std::lround(std::clamp(v, 0.0, 1.0) * 255)); };
    return byte(r) << 16 | byte(g) << 8 | byte(b);
}
} // namespace Detail

// Paper board « Cas non dessinés » a2TAL, section 6 A (the designer's rule, 19 Dec 2026), in HSL: start from the
// reference blue icon (hue 220); for each of its colours keep the lightness, take the profile colour's hue, multiply
// the saturation by (profile saturation / 90 %), at most 1. White and black do not change. A nearly grey profile
// (saturation under 5 %) gets saturation 0. Violets: then each colour lightens 12 % towards white (L + (1 - L) x 0.12),
// in full from 250 to 290 degrees, rising linearly from 235 and falling linearly to 305. Opacities do not change.
inline constexpr double fullSaturation = .90, greyUnder = .05, violetLift = .12;
inline double VioletWeight(double hueDegrees) {
    if (hueDegrees >= 250 && hueDegrees <= 290) return 1;
    if (hueDegrees > 235 && hueDegrees < 250) return (hueDegrees - 235) / 15;
    if (hueDegrees > 290 && hueDegrees < 305) return (305 - hueDegrees) / 15;
    return 0;
}
inline Palette Recalculated(std::uint32_t rgb) {
    const auto c = Detail::ToHsl(rgb);
    const double factor = c.s < greyUnder ? 0 : c.s / fullSaturation, lift = violetLift * VioletWeight(c.h * 360);
    Palette p = Of(GlassIcons::Bleu);
    for (auto& role : p.stop) for (auto& stop : role) {
        if (stop.rgb == 0xFFFFFF || stop.rgb == 0) continue;
        const auto o = Detail::ToHsl(stop.rgb);
        stop.rgb = Detail::FromHsl(c.h, std::min(1.0, o.s * factor), o.l + (1 - o.l) * lift);
    }
    return p;
}

// A profile's icon colours from its ink (src/profile-color.h; the grey « Personnel » ink is #B3B3B3, the gris tint):
// the tint's exact palette when the ink is exactly one of the 7 colours (section 6 A), else the rule.
inline Palette ForProfile(std::uint32_t inkRgb) {
    for (const auto& ref : references) if (ref.rgb == inkRgb) return Of(ref.tint);
    return Recalculated(inkRgb);
}
inline Palette ForProfile(float r, float g, float b) {
    auto byte = [](float v) { return static_cast<std::uint32_t>(std::lround(std::clamp(v, 0.f, 1.f) * 255)); };
    return ForProfile(byte(r) << 16 | byte(g) << 8 | byte(b));
}

// A favorites folder colour key (src/bookmark-folder-style.h) -> its tint. « ambre » (stored by earlier builds) is
// Paper's orange; no key, an unknown key or the earlier « Sans couleur » -> grey (owner's decision).
inline GlassIcons::Tint FolderTint(const char* key) {
    struct Pair { const char* key; GlassIcons::Tint tint; };
    static constexpr Pair pairs[] = {{"bleu", GlassIcons::Bleu}, {"vert", GlassIcons::Vert}, {"cyan", GlassIcons::Cyan}, {"violet", GlassIcons::Violet},
                                     {"rose", GlassIcons::Rose}, {"ambre", GlassIcons::Orange}, {"gris", GlassIcons::Gris}};
    if (key) for (const auto& p : pairs) if (!std::strcmp(p.key, key)) return p.tint;
    return GlassIcons::Gris;
}

} // namespace IconTint
