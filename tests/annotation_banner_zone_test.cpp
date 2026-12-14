// The « Mode Annotation » band under the complete column opened over the page (bug 2026-12-14, compact column): its left
// end is cut away up to the column's edge, the SAME device pixel as the hole src/main.cpp SidebarHoles cuts in the page
// windows (no gap where the page would show, no band over the column), at 100 / 125 / 150 / 175 %, for the compact
// column (40) and a column folding (fractional widths), in a wide and a narrow window. Pure geometry
// (src/annotation-banner.h BannerCutPx), no window.
//   python -I tests/annotation-banner/run.py   (builds and runs it with the host test)
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include "annotation-banner.h"
#include <cstdio>

static int checks = 0, failures = 0;
static void Expect(bool ok, const char* what, double scale, float left) {
    ++checks; if (!ok) { ++failures; std::printf("FAIL %s (scale %.2f, band left %.2f DIP)\n", what, scale, left); }
}
static int Px(float dip, float k) { return int(std::lround(dip * k)); }   // src/main.cpp S()

int main() {
    using NativeChrome::Annotations::BannerCutPx;
    for (float k : {1.f, 1.25f, 1.5f, 1.75f}) {
        for (float width : {1180.f, 700.f}) {
            for (float left : {40.f, 40.5f, 63.2f, 120.75f, 248.f}) {   // the band's left = the page zone's (the column's drawn width)
                const RECT band{Px(left, k), Px(32, k), Px(width, k) - Px(4, k), Px(64, k)};
                const int hole = Px(248 + 1, k);   // the column over the page (complete 248) + its 1 DIP border
                const int cut = BannerCutPx(band, hole);
                if (left < 249) Expect(band.left + cut == hole, "the band shows from the hole's edge on", k, left);
                Expect(cut >= 0 && cut <= band.right - band.left, "the cut stays within the band", k, left);
                Expect(BannerCutPx(band, 0) == 0 && BannerCutPx(band, band.left) == 0, "no column over the page: nothing cut", k, left);
                Expect(BannerCutPx(band, band.right + 50) == band.right - band.left, "a column wider than the band: all of it cut, never more", k, left);
            }
        }
    }
    std::printf("%s: %d checks, %d failures\n", failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
