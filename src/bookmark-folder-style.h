#pragma once
#include "i18n.h"
// #138 A favorites folder's look: a colour and an icon. Pure C++17 (no HWND, Direct2D or WebView2): the colours, the
// 12 icons, how a stored look resolves, the sizes each surface draws, the picker's geometry and its keyboard model.
// tests/folder_style_test.cpp checks it. Drawn by Chrome::FolderLook / Chrome::PaintFolderPicker.
//  - Jiggicons glass folders (Paper « Browser Design », page « 06 · Favoris », boards « Proposition — Dossiers de
//    favoris · Jiggicons » a2Q3T and « Proposition — Cas non dessinés · nouvelles icônes » a2TAL, 19 Dec 2026): the
//    plain folder or one of its 11 small-icon variants (src/glass-icons.h), in one of the 7 tints (src/icon-tint.h).
//  - Colours: the profiles' palette in the same order (a2TAL case 3): bleu, vert, cyan, violet, rose, orange, gris.
//    « ambre » (earlier builds) is the key of orange, so stored folders keep their colour. No colour (the earlier
//    « Sans couleur »), a folder never customised or a key this build does not know: grey (owner's decision).
//  - Icons: an earlier emblem with no glass variant draws the plain folder in its colour (a2TAL case 4); « camera »
//    draws the image variant. Stored keys are never rewritten by drawing; the picker writes what is chosen.
//  - Stored as keys (src/bookmarks.h, file version 2).
#include <cstdint>
#include <cstring>
#include <string>
#include "glass-icons.h"
#include "icon-tint.h"

namespace FolderStyle {

// `dot`: the swatch, the chosen cell's ring and its 20 % fill: Paper's tint colours (bleu #3E67FF and orange #F0714C
// from the boards' legend, the others the profile tokens --color-profile-*).
struct Color { const char* key; I18n::Text label; std::uint32_t dot; GlassIcons::Tint tint; };   // 0xRRGGBB
inline constexpr Color colors[] = {
    {"bleu", {I18n::Id::folder_color_blue}, 0x3E67FF, GlassIcons::Bleu},
    {"vert", {I18n::Id::folder_color_green}, 0x6FD087, GlassIcons::Vert},
    {"cyan", {I18n::Id::folder_color_cyan}, 0x4FC3D9, GlassIcons::Cyan},
    {"violet", {I18n::Id::folder_color_violet}, 0xB49BFF, GlassIcons::Violet},
    {"rose", {I18n::Id::folder_color_pink}, 0xF08BC4, GlassIcons::Rose},
    {"ambre", {I18n::Id::folder_color_orange}, 0xF0714C, GlassIcons::Orange},
    {"gris", {I18n::Id::folder_color_grey}, 0xB3B3B3, GlassIcons::Gris},
};
inline constexpr int colorCount = static_cast<int>(sizeof(colors) / sizeof(colors[0]));
inline constexpr int greyColor = colorCount - 1;   // the default

// The 12 choices in the picker's order (a2TAL case 4: the plain folder first, a2Q3T's ten variants, Éclair last).
struct Icon { const char* key; I18n::Text label; const GlassIcons::Icon* glass; };
inline constexpr Icon icons[] = {   // the picker's order as drawn (a2TAL case 4 and 6 D): two rows of six
    {"folder", {I18n::Id::folder_icon_folder}, &GlassIcons::folder},
    {"briefcase", {I18n::Id::folder_icon_briefcase}, &GlassIcons::folderBriefcase},
    {"code", {I18n::Id::folder_icon_code}, &GlassIcons::folderCode},
    {"star", {I18n::Id::folder_icon_star}, &GlassIcons::folderStar},
    {"heart", {I18n::Id::folder_icon_heart}, &GlassIcons::folderHeart},
    {"clock", {I18n::Id::folder_icon_clock}, &GlassIcons::folderClock},
    {"globe", {I18n::Id::folder_icon_globe}, &GlassIcons::folderGlobe},
    {"image", {I18n::Id::folder_icon_image}, &GlassIcons::folderImage},
    {"music-notes", {I18n::Id::folder_icon_music_notes}, &GlassIcons::folderMusic},
    {"people", {I18n::Id::folder_icon_people}, &GlassIcons::folderPeople},
    {"cloud", {I18n::Id::folder_icon_cloud}, &GlassIcons::folderCloud},
    {"lightning", {I18n::Id::folder_icon_lightning}, &GlassIcons::folderLightning},
};
inline constexpr int iconCount = static_cast<int>(sizeof(icons) / sizeof(icons[0]));
// Phosphor Fill 2.1.1 `palette` (MIT, viewBox 256): the drawer's « Personnaliser » button (board 23DE-0).
inline constexpr const char* palettePath = "M200.77,53.89A103.27,103.27,0,0,0,128,24h-1.07A104,104,0,0,0,24,128c0,43,26.58,79.06,69.36,94.17A32,32,0,0,0,136,192a16,16,0,0,1,16-16h46.21a31.81,31.81,0,0,0,31.2-24.88,104.43,104.43,0,0,0,2.59-24A103.28,103.28,0,0,0,200.77,53.89ZM84,168a12,12,0,1,1,12-12A12,12,0,0,1,84,168Zm0-56a12,12,0,1,1,12-12A12,12,0,0,1,84,112Zm44-24a12,12,0,1,1,12-12A12,12,0,0,1,128,88Zm44,24a12,12,0,1,1,12-12A12,12,0,0,1,172,112Z";

inline int ColorIndex(const std::string& key) { for (int i = 0; i < colorCount; ++i) if (key == colors[i].key) return i; return greyColor; }   // none / unknown: grey
inline int IconIndex(const std::string& key) {   // 0: the plain folder (none, unknown, or an earlier emblem without a variant)
    for (int i = 1; i < iconCount; ++i) if (key == icons[i].key) return i;
    if (key == "camera") for (int i = 1; i < iconCount; ++i) if (!std::strcmp(icons[i].key, "image")) return i;
    return 0;
}
inline const char* ColorKey(int index) { return index >= 0 && index < colorCount ? colors[index].key : colors[greyColor].key; }
inline const char* IconKey(int index) { return index > 0 && index < iconCount ? icons[index].key : ""; }
inline std::wstring WideKey(const char* key) { std::wstring w; for (const char* c = key; c && *c; ++c) w += static_cast<wchar_t>(*c); return w; }   // ASCII keys (UIA ids)
inline const char* PalettePath() { return palettePath; }
// What a picker choice stores: the chosen keys, except that a part drawn the same as before keeps its stored key (an
// earlier emblem such as « newspaper » draws the plain folder, « » and « gris » both draw grey): changing only the
// colour of such a folder never erases its icon key, and an earlier build still finds what it stored.
inline std::string KeptIcon(const std::string& chosen, const std::string& stored) { return IconIndex(chosen) == IconIndex(stored) ? stored : chosen; }
inline std::string KeptColor(const std::string& chosen, const std::string& stored) { return ColorIndex(chosen) == ColorIndex(stored) ? stored : chosen; }

// What a stored look draws: the glass folder `glass` in the colours of tint `tint`; `dot` its colour. Every folder
// has one (`styled` stays for the surfaces: always true from Resolve).
struct Look { bool styled = false; const GlassIcons::Icon* glass = nullptr; GlassIcons::Tint tint = GlassIcons::Gris; std::uint32_t dot = 0; };
inline Look Resolve(int color, int icon) {
    if (color < 0 || color >= colorCount) color = greyColor;
    if (icon < 0 || icon >= iconCount) icon = 0;
    Look l; l.styled = true; l.glass = icons[icon].glass; l.tint = colors[color].tint; l.dot = colors[color].dot;
    return l;
}
inline Look Resolve(const std::string& icon, const std::string& color) { return Resolve(ColorIndex(color), IconIndex(icon)); }

// Folder sizes (DIP) per surface. Drawn in Paper: the Favoris drawer 20 (a2Q3T « Nouveau », 32 tile), the compact
// column and its grid 18 (a2SSI), the picker's cells 28 (a2TAL section 6 B). Elsewhere the size of today's folder with
// an emblem (a2TAL case 5: « each place keeps its size, only the icon changes »).
namespace Size {
inline constexpr float bar = 16;      // top favorites bar (a2TAL « Barre de favoris — nouvelles icônes »)
inline constexpr float tile = 18;     // side panel grid and the « » » popover's grid (a2SSI)
inline constexpr float compact = 20;  // compact column tiles (a2V2E « Barre compacte · icônes de 20 »)
inline constexpr float drawer = 20;   // Favoris drawer tile (a2Q3T)
inline constexpr float menu = 18;     // menus « Déplacer vers » and folder menus
inline constexpr float header = 18;   // the picker popover's header tile (23SG-0)
}

// Long names (board section 5): cut under a 24 DIP fade into the surface, never « … ».
inline constexpr float nameFade = 24;

// ---- The picker (board 23F4-0 in the drawer, 23SD-0 as a popover; a2TAL section 6 B for the grid) ----------------
namespace Picker {
inline constexpr int swatches = colorCount;            // the 7 colours (no « Sans couleur » any more)
inline constexpr int cells = iconCount, columns = 6, rows = (cells + columns - 1) / columns;
inline constexpr int count = swatches + cells;         // focus stops: swatches 0..6, cells 7..18
inline constexpr float padding = 10, gap = 10, popoverGap = 8;
inline constexpr float swatch = 24, swatchDot = 18, swatchGap = 8, selectedRing = 1.5f;   // 23FK-0: #FFFFFF 1.5 inset
// a2TAL 6 B: 6 x 2 cells of 40, 4 apart (260), centred in the 268 usable, the icon 28; chosen and focus as before:
// radius 6, the folder's colour at 20 % with a 1 DIP inset ring of it, focus a 2 DIP light ring.
inline constexpr float cell = 40, cellGap = 4, cellRadius = 6, cellRing = 1, focusRing = 2, icon = 28, usable = 268;
inline constexpr float hintSize = 12, hintLine = 16;
inline constexpr std::uint32_t surface = 0x1E1E1E, focusColor = 0xE6E6E6, hint = 0x8C8C8C;
inline constexpr float selectedFill = .20f;            // a chosen cell: its folder colour at 20 % over #1E1E1E (#242D4B for bleu)
// The popover (23SD-0): 288 wide, #1E1E1E, a 1 DIP #2E2E2E border, radius 8; a header row (32 tile #202020 radius 6,
// the folder 18, its name 14/18 semibold white, 8 apart) over the swatches and the grid, 8 apart.
inline constexpr float popoverWidth = 288, popoverRadius = 8, border = 1, headerTile = 32, headerGap = 8, nameSize = 14, nameLine = 18;
inline constexpr std::uint32_t popoverBorder = 0x2E2E2E, headerTileFill = 0x202020;
inline constexpr float gridWidth = columns * cell + (columns - 1) * cellGap;     // 260
inline constexpr float gridHeight = rows * cell + (rows - 1) * cellGap;          // 84
inline constexpr float gridInset = (usable - gridWidth) / 2;                     // 4: centred under the swatches' left edge
// A grid's cells: the popover's (a2TAL 6 B: 40, icon 28, centred in 268); the drawer's (a2TAL 6 D: its box 250, 230
// inside the padding) the same 6 x 2 and gap 4 in cells of 35 filling the 230, the icon 24.
struct Grid { float cell, icon, inset; constexpr float Width() const { return columns * cell + (columns - 1) * cellGap; } constexpr float Height() const { return rows * cell + (rows - 1) * cellGap; } };
// In the popover the grid is centred between its outer edges, 14 | 260 | 14 in 288 (Paper's 1 DIP border takes no
// room: 23SD-0's rows start 10 in). Ours does (content from 11), so from the swatches' left edge the inset is 3.
inline constexpr float popoverGridLeft = (popoverWidth - gridWidth) / 2;            // 14 from the outer edge
inline constexpr Grid popoverGrid{cell, icon, popoverGridLeft - border - padding};   // 3
inline constexpr float drawerUsable = 230;
inline constexpr Grid drawerGrid{(drawerUsable - (columns - 1) * cellGap) / columns, 24, 0};
inline constexpr float swatchesWidth = swatches * swatch + (swatches - 1) * swatchGap;
inline constexpr float PopoverHeight() { return border + padding + headerTile + popoverGap + swatch + popoverGap + gridHeight + padding + border; }
// Inside the drawer: swatches, grid and hint under each other, 10 apart, 10 of padding.
inline constexpr float DrawerHeight(float hintHeight) { return padding + swatch + gap + drawerGrid.Height() + gap + hintHeight + padding; }

struct Box { float left = 0, top = 0, right = 0, bottom = 0; };
// Focus stop `index` relative to the swatches' row top-left `x`, `y` and the grid's top `gridTop`, in grid `g`.
inline Box Stop(int index, float x, float y, float gridTop, const Grid& g = popoverGrid) {
    if (index < swatches) { const float l = x + index * (swatch + swatchGap); return {l, y, l + swatch, y + swatch}; }
    const int c = index - swatches, col = c % columns, row = c / columns;
    const float l = x + g.inset + col * (g.cell + cellGap), t = gridTop + row * (g.cell + cellGap);
    return {l, t, l + g.cell, t + g.cell};
}
inline int HitStop(float px, float py, float x, float y, float gridTop, const Grid& g = popoverGrid) {
    for (int i = 0; i < count; ++i) { const Box b = Stop(i, x, y, gridTop, g); if (px >= b.left && px < b.right && py >= b.top && py < b.bottom) return i; }
    return -1;
}

// Keyboard model (board 2: « Tab et flèches pour se déplacer, Entrée pour choisir, Échap pour fermer. »). Two groups,
// one stop each in the Tab order: the swatches and the grid. Tab / Maj+Tab go to the other group, on its chosen item;
// arrows move inside a group (Left/Right one step in reading order, Up/Down a grid row; Down from the swatches enters
// the grid's first row, Up from it returns to the swatch above); Home/End its first/last; Enter or Space chooses,
// which applies at once (the picker stays open); Escape closes.
enum class Key { Tab, BackTab, Left, Right, Up, Down, Home, End, Choose, Close };
enum class Outcome { None, Moved, Chosen, Unchanged, Close };
struct Model {
    int color = greyColor, icon = 0;   // the folder's look: colour index (grey by default), icon index (0 the plain folder)
    int focus = -1;                    // focus stop, -1 none (pointer use)
    static constexpr int SwatchOf(int color) { return color < 0 || color >= swatches ? greyColor : color; }
    static constexpr int CellOf(int icon) { return swatches + icon; }
    bool InSwatches() const { return focus >= 0 && focus < swatches; }
    void FocusChosen() { focus = SwatchOf(color); }
    // Chooses stop `index` (click, Enter): Chosen when the look changed.
    Outcome Choose(int index) {
        if (index < 0 || index >= count) return Outcome::None;
        focus = index;
        if (index < swatches) { if (index == color) return Outcome::Unchanged; color = index; return Outcome::Chosen; }
        const int i = index - swatches; if (i == icon) return Outcome::Unchanged; icon = i; return Outcome::Chosen;
    }
    Outcome Press(Key k) {
        if (k == Key::Close) return Outcome::Close;
        if (focus < 0 || focus >= count) { FocusChosen(); return Outcome::Moved; }   // the first key from the pointer: the chosen colour
        const int from = focus;
        if (k == Key::Choose) return Choose(focus);
        if (k == Key::Tab || k == Key::BackTab) focus = InSwatches() ? CellOf(icon) : SwatchOf(color);
        else if (InSwatches()) {
            if (k == Key::Left) focus = focus > 0 ? focus - 1 : 0;
            else if (k == Key::Right) focus = focus < swatches - 1 ? focus + 1 : swatches - 1;
            else if (k == Key::Home) focus = 0;
            else if (k == Key::End) focus = swatches - 1;
            else if (k == Key::Down) focus = CellOf(focus < columns ? focus : columns - 1);   // the cell under it (row 0)
        } else {
            const int c = focus - swatches;
            if (k == Key::Left) focus = swatches + (c > 0 ? c - 1 : 0);
            else if (k == Key::Right) focus = swatches + (c < cells - 1 ? c + 1 : cells - 1);
            else if (k == Key::Home) focus = swatches;
            else if (k == Key::End) focus = swatches + cells - 1;
            else if (k == Key::Down) focus = c + columns < cells ? focus + columns : focus;
            else if (k == Key::Up) focus = c >= columns ? focus - columns : (c < swatches ? c : swatches - 1);   // row 0: the swatch above
        }
        return focus != from ? Outcome::Moved : Outcome::None;
    }
};
}

} // namespace FolderStyle
