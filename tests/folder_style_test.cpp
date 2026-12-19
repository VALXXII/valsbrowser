// #138 A favorites folder's look (src/bookmark-folder-style.h): the 7 colours and 12 Jiggicons glass folders (Paper
// « Browser Design », page « 06 · Favoris », boards a2Q3T and a2TAL), how a stored look resolves (earlier keys
// included), the picker's geometry (a2TAL section 6 B) and its keyboard model.
#include "../src/bookmark-folder-style.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); std::exit(1); } } while (0)

using namespace FolderStyle;

int main() {
    // ---- Colours: the profiles' palette in Paper's order; grey is the default ------------------------------------
    {
        CHECK(colorCount == 7 && greyColor == 6);
        const std::uint32_t dots[] = {0x3E67FF, 0x6FD087, 0x4FC3D9, 0xB49BFF, 0xF08BC4, 0xF0714C, 0xB3B3B3};
        const char* keys[] = {"bleu", "vert", "cyan", "violet", "rose", "ambre", "gris"};   // « ambre »: earlier builds' key, now orange
        const GlassIcons::Tint tints[] = {GlassIcons::Bleu, GlassIcons::Vert, GlassIcons::Cyan, GlassIcons::Violet, GlassIcons::Rose, GlassIcons::Orange, GlassIcons::Gris};
        for (int i = 0; i < colorCount; ++i) {
            CHECK(colors[i].dot == dots[i] && !std::strcmp(colors[i].key, keys[i]) && colors[i].tint == tints[i]);
            CHECK(ColorIndex(keys[i]) == i && !std::strcmp(ColorKey(i), keys[i]));
        }
        CHECK(ColorIndex("") == greyColor && ColorIndex("turquoise") == greyColor && !std::strcmp(ColorKey(-1), "gris"));   // no colour / unknown: grey
    }
    // ---- 12 glass folders in the picker's order; the first is the plain folder ----------------------------------------
    {
        CHECK(iconCount == 12 && Picker::cells == 12 && Picker::columns == 6 && Picker::rows == 2);
        const char* order[] = {"folder", "briefcase", "code", "star", "heart", "clock", "globe", "image", "music-notes", "people", "cloud", "lightning"};   // a2TAL case 4 / 6 D
        std::set<const GlassIcons::Icon*> glass;
        for (int i = 0; i < iconCount; ++i) {
            CHECK(!std::strcmp(icons[i].key, order[i]) && icons[i].glass && glass.insert(icons[i].glass).second);
            if (i > 0) CHECK(IconIndex(order[i]) == i && !std::strcmp(IconKey(i), order[i]));
        }
        CHECK(IconIndex("") == 0 && IconIndex("folder") == 0 && IconIndex("unicorn") == 0 && !std::strcmp(IconKey(0), ""));
        // Earlier emblems: no glass variant → the plain folder; « camera » → the image variant (stored keys are kept).
        for (const char* old : {"house", "book-open", "shopping-cart", "airplane", "game-controller", "graduation-cap", "palette", "film-strip",
                                "newspaper", "chat-circle", "coffee", "lightbulb", "rocket", "leaf", "paw-print"}) CHECK(IconIndex(old) == 0);
        CHECK(IconIndex("camera") == 7);
        CHECK(PalettePath() && !std::strncmp(PalettePath(), "M200.77,53.89", 13));
    }
    // ---- Resolve: every folder is a glass folder in a tint -------------------------------------------------------------
    {
        const Look never = Resolve("", "");   // never customised: the grey plain folder
        CHECK(never.styled && never.glass == &GlassIcons::folder && never.tint == GlassIcons::Gris && never.dot == 0xB3B3B3);
        const Look amber = Resolve("newspaper", "ambre");   // an earlier look: orange, plain (newspaper has no variant)
        CHECK(amber.styled && amber.glass == &GlassIcons::folder && amber.tint == GlassIcons::Orange && amber.dot == 0xF0714C);
        const Look greyIcon = Resolve("music-notes", "");   // an icon without colour: grey
        CHECK(greyIcon.glass == &GlassIcons::folderMusic && greyIcon.tint == GlassIcons::Gris);
        const Look photo = Resolve("camera", "vert");
        CHECK(photo.glass == &GlassIcons::folderImage && photo.tint == GlassIcons::Vert);
        CHECK(Resolve(-1, 99).glass == &GlassIcons::folder && Resolve(-1, 99).tint == GlassIcons::Gris);
        CHECK(Size::bar == 16 && Size::tile == 18 && Size::drawer == 20 && Size::menu == 18 && Size::header == 18 && nameFade == 24);
    }
    // ---- Geometry (a2TAL 6 B: 6 x 2 cells of 40, 4 apart, centred in the 268 usable) -----------------------------------
    {
        CHECK(Picker::cell == 40 && Picker::cellGap == 4 && Picker::cellRadius == 6 && Picker::icon == 28);
        CHECK(Picker::gridWidth == 260 && Picker::gridHeight == 84 && Picker::gridInset == 4 && Picker::swatchesWidth == 7 * 24 + 6 * 8);
        CHECK(Picker::PopoverHeight() == 1 + 10 + 32 + 8 + 24 + 8 + 84 + 10 + 1 && Picker::DrawerHeight(32) == 10 + 24 + 10 + 74 + 10 + 32 + 10);
        // The drawer's grid (a2TAL 6 D): 6 x 2 cells of 35, 4 apart, filling its 230 from the left; the icon 24.
        CHECK(Picker::drawerGrid.cell == 35 && Picker::drawerGrid.icon == 24 && Picker::drawerGrid.inset == 0 && Picker::drawerGrid.Width() == Picker::drawerUsable && Picker::drawerGrid.Height() == 74);
        CHECK(Picker::popoverGrid.Width() == Picker::gridWidth && Picker::popoverGrid.Height() == Picker::gridHeight);
        const auto d0 = Picker::Stop(Picker::swatches, 100, 50, 84, Picker::drawerGrid), dLast = Picker::Stop(Picker::count - 1, 100, 50, 84, Picker::drawerGrid);
        CHECK(d0.left == 100 && d0.right == 135 && dLast.right == 100 + Picker::drawerUsable && dLast.bottom == 84 + 74);
        CHECK(Picker::HitStop(134, 85, 100, 50, 84, Picker::drawerGrid) == Picker::swatches && Picker::HitStop(136, 85, 100, 50, 84, Picker::drawerGrid) == -1);
        CHECK(Picker::popoverWidth - 2 * Picker::padding == Picker::usable);
        const auto s0 = Picker::Stop(0, 100, 50, 84), s6 = Picker::Stop(6, 100, 50, 84);
        CHECK(s0.left == 100 && s0.right == 124 && s0.top == 50 && s6.left == 100 + 6 * 32 && s6.bottom == 74);
        const Picker::Grid centred{Picker::cell, Picker::icon, Picker::gridInset};   // the grid centred in 268 from x = 100
        const auto c0 = Picker::Stop(Picker::swatches, 100, 50, 84, centred), c9 = Picker::Stop(Picker::swatches + 9, 100, 50, 84, centred), last = Picker::Stop(Picker::count - 1, 100, 50, 84, centred);
        CHECK(c0.left == 104 && c0.top == 84 && c0.right == 144 && c9.left == 104 + 3 * 44 && c9.top == 128 && last.left == 104 + 5 * 44 && last.bottom == 84 + 84);
        CHECK(last.right + Picker::gridInset == 100 + Picker::usable);   // centred in the usable 268 of a borderless box
        // The popover: from its outer edge, 14 | 260 | 14 (a2TAL 6 B), content from border + padding = 11.
        const float in = Picker::border + Picker::padding;
        const auto p0 = Picker::Stop(Picker::swatches, in, 50, 84, Picker::popoverGrid), pLast = Picker::Stop(Picker::count - 1, in, 50, 84, Picker::popoverGrid);
        CHECK(Picker::popoverGrid.inset == 3 && p0.left == 14 && Picker::popoverWidth - pLast.right == 14);
        CHECK(Picker::HitStop(101, 51, 100, 50, 84, centred) == 0 && Picker::HitStop(237, 129, 100, 50, 84, centred) == Picker::swatches + 9);
        CHECK(Picker::HitStop(145, 90, 100, 50, 84, centred) == -1 && Picker::HitStop(102, 90, 100, 50, 84, centred) == -1 && Picker::HitStop(99, 51, 100, 50, 84, centred) == -1);   // gaps
    }
    // ---- Keyboard model (board 2) -----------------------------------------------------------------------------------
    {
        using Picker::Key; using Picker::Outcome;
        Picker::Model m; m.color = 5; m.icon = 11;   // orange + Éclair
        CHECK(m.Press(Key::Right) == Outcome::Moved && m.focus == Picker::Model::SwatchOf(5));   // the first key focuses the chosen colour
        CHECK(m.focus == 5 && m.Press(Key::Right) == Outcome::Moved && m.focus == 6 && m.Press(Key::Right) == Outcome::None);   // grey is the last swatch
        CHECK(m.Press(Key::Home) == Outcome::Moved && m.focus == 0 && m.Press(Key::Left) == Outcome::None);
        CHECK(m.Press(Key::End) == Outcome::Moved && m.focus == 6);
        CHECK(m.Press(Key::Tab) == Outcome::Moved && m.focus == Picker::Model::CellOf(11));         // Tab: the grid, on the chosen icon
        CHECK(m.Press(Key::BackTab) == Outcome::Moved && m.focus == Picker::Model::SwatchOf(5));     // back: the chosen colour
        CHECK(m.Press(Key::Tab) == Outcome::Moved && m.Press(Key::Down) == Outcome::None);           // last row
        CHECK(m.Press(Key::Left) == Outcome::Moved && m.focus == Picker::Model::CellOf(10));
        CHECK(m.Press(Key::Up) == Outcome::Moved && m.focus == Picker::Model::CellOf(4));
        CHECK(m.Press(Key::Up) == Outcome::Moved && m.focus == 4);                                    // row 0 → the swatch above
        CHECK(m.Press(Key::Left) == Outcome::Moved && m.Press(Key::Down) == Outcome::Moved && m.focus == Picker::Model::CellOf(3));   // swatch 3 → cell 3
        m.focus = 6; CHECK(m.Press(Key::Down) == Outcome::Moved && m.focus == Picker::Model::CellOf(5));   // swatch 6 has no column: the last one
        m.focus = Picker::Model::CellOf(6); CHECK(m.Press(Key::Left) == Outcome::Moved && m.focus == Picker::Model::CellOf(5));   // reading order across rows
        // Enter / Space chooses and applies at once; the same choice again changes nothing.
        m.focus = Picker::Model::CellOf(9); CHECK(m.Press(Key::Choose) == Outcome::Chosen && m.icon == 9 && m.color == 5);
        CHECK(m.Press(Key::Choose) == Outcome::Unchanged && m.icon == 9);
        m.focus = greyColor; CHECK(m.Press(Key::Choose) == Outcome::Chosen && m.color == greyColor && m.icon == 9);   // grey: the icon stays
        CHECK(m.Choose(Picker::Model::CellOf(0)) == Outcome::Chosen && m.icon == 0 && m.focus == Picker::swatches);   // the plain folder
        CHECK(m.Choose(-1) == Outcome::None && m.Choose(Picker::count) == Outcome::None);
        CHECK(m.Press(Key::Close) == Outcome::Close);
        Picker::Model fresh; CHECK(fresh.color == greyColor && fresh.Press(Key::Choose) == Outcome::Moved && fresh.focus == greyColor);   // a first Enter only focuses
        CHECK(fresh.Press(Key::Choose) == Outcome::Unchanged);   // a never-customised folder already shows grey
    }
    std::puts("folder style tests passed");
    return 0;
}
