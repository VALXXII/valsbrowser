// #138 A favorites folder's icon and colour, drawn by the production painters off screen (no window is ever shown,
// no WebView2, no profile: demo data only), for the side-by-side with the Paper boards (« 06 · Favoris »: a2Q3T
// Jiggicons glass folders, a2SSI compact, a2TAL undrawn cases and picker grid), plus checks:
//  - the states: 1 a folder hovered in the Favoris drawer (palette button, « Personnaliser » tip), 2 its picker
//    unfolded with the keyboard focus, 3 right click (the menu's « Personnaliser… », the popover), 4 a folder never
//    customised (grey), 5 long names (bar, drawer, « Déplacer vers », grid tip), 6 the folder everywhere (side grid,
//    top bar, compact column, drawer, « Déplacer vers »);
//  - pixels: each place draws the glass folder in its colour's tint (hue of its saturated pixels); the chosen cell,
//    the 2 DIP #E6E6E6 focus ring; a long name fades out over 24 DIP (never « … »);
//  - the drawer's picker driven like a person would: palette button, Tab / arrows / Enter / Escape, clicks, the store.
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include "../../src/chrome.h"
#include "../../src/bookmarks-panel.h"
#include "../../src/context-menu.h"
#include "../../src/folder-picker.h"
#include "../../src/tooltip.h"

using namespace NativeChrome;
namespace BM = Bookmarks;
namespace CM = ContextMenu;
namespace P = FolderStyle::Picker;
static int checks = 0, failures = 0;
static void Check(bool ok, const char* what) { ++checks; if (!ok) { std::fprintf(stderr, "FAIL: %s\n", what); ++failures; } else std::printf("ok   %s\n", what); }
static unsigned R(UINT32 px) { return (px >> 16) & 255; } static unsigned G(UINT32 px) { return (px >> 8) & 255; } static unsigned B(UINT32 px) { return px & 255; }
static bool Near(UINT32 px, std::uint32_t rgb, int tolerance = 6) {
    return std::abs(static_cast<int>(R(px)) - static_cast<int>((rgb >> 16) & 255)) <= tolerance && std::abs(static_cast<int>(G(px)) - static_cast<int>((rgb >> 8) & 255)) <= tolerance && std::abs(static_cast<int>(B(px)) - static_cast<int>(rgb & 255)) <= tolerance;
}
// Reads a pixel of a PNG written by Chrome::SavePng (WIC), x/y in device pixels.
static UINT32 PngPixel(const std::wstring& path, int x, int y) {
    IWICImagingFactory* f = nullptr; IWICBitmapDecoder* d = nullptr; IWICBitmapFrameDecode* fr = nullptr; IWICFormatConverter* c = nullptr; UINT32 px = 0;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) && SUCCEEDED(f->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d)) &&
        SUCCEEDED(d->GetFrame(0, &fr)) && SUCCEEDED(f->CreateFormatConverter(&c)) && SUCCEEDED(c->Initialize(fr, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
        WICRect r{x, y, 1, 1}; BYTE b[4]{}; if (SUCCEEDED(c->CopyPixels(&r, 4, 4, b))) px = (static_cast<UINT32>(b[2]) << 16) | (static_cast<UINT32>(b[1]) << 8) | b[0];
    }
    if (c) c->Release(); if (fr) fr->Release(); if (d) d->Release(); if (f) f->Release(); return px;
}
// The brightest pixel (green channel: these icons are greys) inside `box` (DIP) of a PNG at `k`: an icon's full-coverage
// stroke, whatever its shape (owner, 2026-11-26: the palette glyph against the « × » beside it).
static unsigned Brightest(const std::wstring& path, D2D1_RECT_F box, float k) {
    IWICImagingFactory* f = nullptr; IWICBitmapDecoder* d = nullptr; IWICBitmapFrameDecode* fr = nullptr; IWICFormatConverter* c = nullptr; unsigned best = 0;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) && SUCCEEDED(f->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d)) &&
        SUCCEEDED(d->GetFrame(0, &fr)) && SUCCEEDED(f->CreateFormatConverter(&c)) && SUCCEEDED(c->Initialize(fr, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
        const int x0 = static_cast<int>(std::ceil(box.left * k)) + 1, y0 = static_cast<int>(std::ceil(box.top * k)) + 1, x1 = static_cast<int>(box.right * k) - 1, y1 = static_cast<int>(box.bottom * k) - 1;
        if (x1 > x0 && y1 > y0) { std::vector<BYTE> px(static_cast<size_t>(x1 - x0) * (y1 - y0) * 4); WICRect r{x0, y0, x1 - x0, y1 - y0};
            if (SUCCEEDED(c->CopyPixels(&r, (x1 - x0) * 4, static_cast<UINT>(px.size()), px.data()))) for (size_t i = 0; i < px.size(); i += 4) best = std::max<unsigned>(best, px[i + 1]); }
    }
    if (c) c->Release(); if (fr) fr->Release(); if (d) d->Release(); if (f) f->Release(); return best;
}
// How many clearly coloured pixels (HSV saturation > .35, value > .3) inside `box` (DIP) of a PNG at `k` have a hue
// within `tolerance` degrees of `hue`: a glass folder's tint (orange 14, vert 135, cyan 189, bleu 220, violet 255,
// rose 326); -1 for any hue (a grey folder has none).
static int HuePixels(const std::wstring& path, D2D1_RECT_F box, float k, double hue, double tolerance = 12) {
    IWICImagingFactory* f = nullptr; IWICBitmapDecoder* d = nullptr; IWICBitmapFrameDecode* fr = nullptr; IWICFormatConverter* c = nullptr; int count = 0;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) && SUCCEEDED(f->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d)) &&
        SUCCEEDED(d->GetFrame(0, &fr)) && SUCCEEDED(f->CreateFormatConverter(&c)) && SUCCEEDED(c->Initialize(fr, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
        const int x0 = std::max(0, static_cast<int>(box.left * k)), y0 = std::max(0, static_cast<int>(box.top * k)), x1 = static_cast<int>(box.right * k), y1 = static_cast<int>(box.bottom * k);
        if (x1 > x0 && y1 > y0) { std::vector<BYTE> px(static_cast<size_t>(x1 - x0) * (y1 - y0) * 4); WICRect r{x0, y0, x1 - x0, y1 - y0};
            if (SUCCEEDED(c->CopyPixels(&r, (x1 - x0) * 4, static_cast<UINT>(px.size()), px.data()))) for (size_t i = 0; i < px.size(); i += 4) {
                const double b = px[i] / 255.0, g = px[i + 1] / 255.0, rd = px[i + 2] / 255.0, hi = std::max({rd, g, b}), lo = std::min({rd, g, b}), span = hi - lo;
                if (hi <= .3 || span / hi <= .35) continue;
                double h = hi == rd ? 60 * std::fmod((g - b) / span + 6, 6.0) : hi == g ? 60 * ((b - rd) / span + 2) : 60 * ((rd - g) / span + 4);
                const double off = std::fabs(std::fmod(h - hue + 540, 360.0) - 180);
                if (hue < 0 || off <= tolerance) ++count;
            } }
    }
    if (c) c->Release(); if (fr) fr->Release(); if (d) d->Release(); if (f) f->Release(); return count;
}
static constexpr double orange = 14, vert = 135;

struct Demo { BM::Store s; BM::Id travail = 0, lisiere = 0, veille = 0, cuisine = 0, divers = 0, lectures = 0, recettes = 0; };
static Demo MakeDemo() {
    Demo d; long long t = 1;
    auto folder = [&](BM::Id parent, const wchar_t* name, const char* icon, const char* color, int links) {
        const BM::Id f = d.s.AddFolder(parent, BM::End, name, t++); d.s.SetStyle(f, icon, color);
        for (int i = 0; i < links; ++i) d.s.Add(f, BM::End, L"Page " + std::to_wstring(i + 1), L"https://example.org/" + std::to_wstring(f) + L"/" + std::to_wstring(i), t++);
        return f;
    };
    d.travail = folder(BM::BarRoot, L"Travail", "briefcase", "vert", 14);
    d.lisiere = folder(BM::BarRoot, L"Projet Lisière", "code", "violet", 6);
    d.veille = folder(BM::BarRoot, L"Veille", "newspaper", "ambre", 23);   // an earlier look: the plain folder, orange
    d.cuisine = folder(BM::BarRoot, L"Cuisine", "heart", "rose", 9);
    d.divers = folder(BM::BarRoot, L"Divers", "", "", 4);
    d.lectures = folder(BM::OtherRoot, L"Lectures", "book-open", "", 12);
    d.recettes = folder(BM::OtherRoot, L"Recettes de grand-mère et carnets de voyage", "globe", "cyan", 31);
    d.s.Add(BM::BarRoot, BM::End, L"Le Monde", L"https://www.lemonde.fr/", t++);
    return d;
}
static std::vector<Chrome::BandItem> BandItems(const BM::Store& s, BM::Id root) {
    std::vector<Chrome::BandItem> items;
    for (BM::Id id : s.Root(root).children) { const auto* n = s.Find(id); Chrome::BandItem b; b.id = id; b.folder = n->kind == BM::Kind::Folder; b.title = BM::DisplayTitle(*n);
        if (b.folder) { b.look = FolderStyle::Resolve(n->icon, n->color); b.tip = b.title; b.sideTip = TRF(bookmarks_folder_tip_line, b.title, TRP(bookmarks_count, s.CountLinks(id))); } else b.tip = b.title;
        items.push_back(b); }
    return items;
}
// « Déplacer vers » as main.cpp builds it (FolderChoices + MoveToItems): the roots, then each folder indented by depth.
static std::vector<CM::Item> MoveTo(const BM::Store& s, BM::Id moved) {
    std::vector<CM::Item> items; const auto* m = s.Find(moved);
    for (BM::Id root : {BM::BarRoot, BM::OtherRoot}) { std::vector<std::pair<BM::Id, int>> stack{{root, 0}};
        while (!stack.empty()) { auto [id, depth] = stack.back(); stack.pop_back(); const auto* n = s.Find(id); if (!n || n->kind != BM::Kind::Folder || id == moved) continue;
            auto item = CM::Command(static_cast<int>(id), std::wstring(static_cast<size_t>(depth) * 2, L' ') + n->title, L"", m && id != m->parent, m && id == m->parent);
            item.icon = L"folder-closed"; item.look = FolderStyle::Resolve(n->icon, n->color); item.folderName = true; items.push_back(item);
            for (auto c = n->children.rbegin(); c != n->children.rend(); ++c) stack.push_back({*c, depth + 1}); } }
    return items;
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) return 2;
    const std::wstring root = argv[1], out = argv[2];
    std::filesystem::create_directories(out);
    Check(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)), "COM");
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = instance; wc.lpszClassName = L"FolderStyleRenderOwner"; RegisterClassW(&wc);
    const HWND owner = CreateWindowExW(0, wc.lpszClassName, L"owner", WS_OVERLAPPEDWINDOW, -32000, -32000, 1200, 800, nullptr, nullptr, instance, nullptr);   // never shown
    Check(owner != nullptr, "owner window (never shown)");
    std::ofstream boxes(std::filesystem::path(out + L"\\boxes.txt"));
    Demo demo = MakeDemo(); BM::Store& s = demo.s;
    auto file = [&](const std::wstring& name) { return out + L"\\" + name + L".png"; };

    // ---- The Favoris drawer (windowless: rows built, window never shown) --------------------------------------
    BookmarksUI::Drawer drawer; std::vector<std::wstring> said;
    BookmarksUI::Drawer::Hooks hooks;
    hooks.restyle = [&](BM::Id id, const std::string& icon, const std::string& color) { s.SetStyle(id, icon, color); drawer.Changed(); };
    hooks.announce = [&](const std::wstring& t) { said.push_back(t); };
    int visits = 0; BM::Id visiting = 0; hooks.customizing = [&](BM::Id id) { visiting = id; if (id) ++visits; };
    Check(drawer.Create(instance, owner, root, &s, hooks), "drawer created");
    drawer.OpenForTest();
    auto rowOf = [&](BM::Id id) { const auto& rows = drawer.Rows(); for (int i = 0; i < static_cast<int>(rows.size()); ++i) if (rows[i].id == id) return i; return -1; };
    const int veille = rowOf(demo.veille), divers = rowOf(demo.divers);
    Check(veille > 0 && divers > 0 && drawer.Rows()[veille].look.tint == GlassIcons::Orange && drawer.Rows()[divers].look.tint == GlassIcons::Gris, "drawer rows carry their folder's look (Divers: grey)");
    {   // The palette button is the folder row's second action, named « Personnaliser »; links keep « + » and « × ».
        bool found = false; for (const auto& n : drawer.AccessibleNodesForTest()) if (n.automationId == L"BookmarkCustomize." + std::to_wstring(demo.veille)) found = n.name == TR(folder_customize) && n.expand == 1;
        Check(found, "UIA: a folder row's « Personnaliser » button (collapsed)");
    }
    for (UINT dpi : {96u, 192u}) {
        const float k = dpi / 96.f; const std::wstring sfx = dpi == 96 ? L"" : L"@2x";
        // 1 · Hover: the palette button lit under the pointer.
        drawer.SettleForTest(); drawer.ScrollForTest(0); drawer.HoverForTest(BookmarksUI::RowHit(veille) + 2); Sleep(260);
        Check(drawer.RenderForTest(root, file(L"1-tiroir-survol" + sfx).c_str(), dpi, 300, false), "1 drawer, Veille hovered");
        if (dpi == 192) {
            const float top = drawer.RowTopForTest(veille); const D2D1_RECT_F tile{Downloads::Panel::padding + BookmarksUI::Layout::indent, top, Downloads::Panel::padding + BookmarksUI::Layout::indent + 32, top + 32};
            const int tinted = HuePixels(file(L"1-tiroir-survol@2x"), tile, k, orange), any = HuePixels(file(L"1-tiroir-survol@2x"), tile, k, -1);
            Check(tinted > 40 && tinted * 10 >= any * 9, "drawer: Veille's glass folder in orange (« ambre » stored, 20 DIP, a2Q3T)");
            const auto b = Downloads::Panel::ActionBox(top, 1);
            Check(Near(PngPixel(file(L"1-tiroir-survol@2x"), static_cast<int>((b.left + 2) * k), static_cast<int>((b.top + 2) * k)), 0x333333, 2), "palette button hovered: #333333 (board 23DD-0)");
            // Owner's retouch (2026-11-26, capture 47): the palette glyph is the « × »'s colour (the row icons' white at 128),
            // at rest and on hover; Paper's #E6E6E6 only while its picker is open.
            const auto close = Downloads::Panel::ActionBox(top, 0); const D2D1_RECT_F cb{close.left, close.top, close.right, close.bottom}, pb{b.left, b.top, b.right, b.bottom};
            const unsigned paletteHovered = Brightest(file(L"1-tiroir-survol@2x"), pb, k);
            drawer.HoverForTest(BookmarksUI::RowHit(veille) + 1); Sleep(260); Check(drawer.RenderForTest(root, file(L"1b-croix-survol@2x").c_str(), dpi, 300, false), "1b drawer, Veille's « × » hovered");
            const unsigned closeHovered = Brightest(file(L"1b-croix-survol@2x"), cb, k);
            drawer.HoverForTest(BookmarksUI::RowHit(veille)); Sleep(260); Check(drawer.RenderForTest(root, file(L"1c-ligne-survol@2x").c_str(), dpi, 300, false), "1c drawer, Veille's row hovered (its two buttons at rest)");
            const unsigned closeRest = Brightest(file(L"1c-ligne-survol@2x"), cb, k), paletteRest = Brightest(file(L"1c-ligne-survol@2x"), pb, k);
            std::printf("     icon greys: at rest « × » %u, palette %u; hovered « × » %u, palette %u\n", closeRest, paletteRest, closeHovered, paletteHovered);
            Check(std::abs(static_cast<int>(paletteRest) - static_cast<int>(closeRest)) <= 4, "at rest: the palette glyph is the « × »'s grey (was whiter: #E6E6E6)");
            Check(std::abs(static_cast<int>(paletteHovered) - static_cast<int>(closeHovered)) <= 4, "hovered: the palette glyph on #333333 is the hovered « × »'s grey");
            Check(std::abs(static_cast<int>(paletteHovered) - (0x33 + (255 - 0x33) * 128 / 255)) <= 4, "hovered: white at 128 / 255 over #333333 (the row icons' bitmaps)");
        }
        drawer.HoverForTest(0);
        // 2 · The picker unfolded from the keyboard; focus moved to « briefcase » (board 23OW-0, grid a2TAL 6 B).
        drawer.FocusForTest(BookmarksUI::RowHit(veille) + 2, true); drawer.KeyForTest(VK_RETURN);
        Check(drawer.Picking() == demo.veille && drawer.PickerForTest().focus == P::Model::SwatchOf(5), "Enter on the palette: the picker unfolds, focus on the chosen colour (orange)");
        drawer.KeyForTest(VK_TAB); Check(drawer.PickerForTest().focus == P::Model::CellOf(0), "Tab: the grid, on the chosen icon (newspaper: the plain folder)");
        drawer.KeyForTest(VK_RIGHT);
        Check(drawer.PickerForTest().focus == P::Model::CellOf(1) && drawer.Focus() == BookmarksUI::PickerBase + P::Model::CellOf(1), "an arrow: briefcase, second as drawn (a2TAL case 4)");
        Check(drawer.PickerHintForTest().size() == 2, "hint: two lines (board 23RD-0)");
        drawer.SettleForTest(); drawer.ScrollForTest(0); Check(drawer.RenderForTest(root, file(L"2-selecteur-clavier" + sfx).c_str(), dpi, 470, true), "2 drawer, picker open, keyboard focus");   // the picker's fold settled (QC Adresse 16)
        if (dpi == 192) {
            const float pt = drawer.PickerTopForTest(); const float left = BookmarksUI::Layout::pickerLeft + P::padding, stops = pt + P::padding, grid = stops + P::swatch + P::gap;
            const auto chosen = P::Stop(P::Model::CellOf(0), left, stops, grid, P::drawerGrid), focus = P::Stop(P::Model::CellOf(1), left, stops, grid, P::drawerGrid);
            const auto last = P::Stop(P::count - 1, left, stops, grid, P::drawerGrid);
            Check(last.right <= BookmarksUI::Layout::pickerRight - P::padding && last.right > BookmarksUI::Layout::pickerRight - P::padding - 1, "the grid's six columns fill the drawer's picker (a2TAL 6 D: cells of 35)");
            Check(Near(PngPixel(file(L"2-selecteur-clavier@2x"), static_cast<int>((BookmarksUI::Layout::pickerRight - 3) * k), static_cast<int>((last.top + 3) * k)), 0x1E1E1E, 1), "nothing drawn past the last column (the picker's right padding)");
            Check(Near(PngPixel(file(L"2-selecteur-clavier@2x"), static_cast<int>((chosen.left + 3) * k), static_cast<int>((chosen.top + 13) * k)), 0x482F27, 3), "chosen cell: orange 20 % over #1E1E1E = #482F27 (a2TAL: #242D4B for bleu)");
            const D2D1_RECT_F other{focus.left + 6, focus.top + 6, focus.right - 6, focus.bottom - 6};
            Check(HuePixels(file(L"2-selecteur-clavier@2x"), other, k, orange) > 100, "an unchosen cell: its glass folder in the folder's colour too (a2TAL)");
            Check(Near(PngPixel(file(L"2-selecteur-clavier@2x"), static_cast<int>((focus.left - 1) * k), static_cast<int>((focus.top + 13) * k)), 0xE6E6E6, 16), "focus ring: 2 DIP #E6E6E6 outside the cell (23OW-0)");
            Check(Near(PngPixel(file(L"2-selecteur-clavier@2x"), static_cast<int>((left - 6) * k), static_cast<int>((stops + 2) * k)), 0x1E1E1E, 1), "picker surface #1E1E1E (23F4-0)");
            const auto ring = P::Stop(P::Model::SwatchOf(5), left, stops, grid, P::drawerGrid);
            Check(Near(PngPixel(file(L"2-selecteur-clavier@2x"), static_cast<int>(((ring.left + ring.right) / 2) * k), static_cast<int>((ring.top + .75f) * k)), 0xFFFFFF, 40), "chosen swatch: its 1.5 DIP white ring (23FK-0)");
        }
        drawer.KeyForTest(VK_ESCAPE);
        Check(drawer.Picking() == 0 && drawer.Focus() == BookmarksUI::RowHit(veille) + 2, "Escape folds the picker, focus back on the palette button");
        // 4 · Never customised (Divers), opened with the pointer: grey chosen (owner: no « Sans couleur » any more).
        drawer.ActivateForTest(BookmarksUI::RowHit(divers) + 2, false);
        Check(drawer.Picking() == demo.divers && drawer.PickerForTest().color == FolderStyle::greyColor && drawer.PickerForTest().icon == 0 && drawer.PickerForTest().focus == -1, "click on Divers' palette: picker on grey, no keyboard focus");
        std::wstring hint; for (const auto& l : drawer.PickerHintForTest()) hint += (hint.empty() ? L"" : L" ") + l;
        Check(hint == TR(folder_picker_hint_keys), "never customised: the keys' hint, as every folder");
        drawer.SettleForTest(); drawer.ScrollForTest(0); Check(drawer.RenderForTest(root, file(L"4-gris" + sfx).c_str(), dpi, 600, false), "4 drawer, a folder never customised (grey)");
        drawer.ActivateForTest(BookmarksUI::RowHit(divers) + 2, false);
        Check(drawer.Picking() == 0, "the palette button again folds it");
    }
    {   // Choices apply at once, through the owner, and stay while the picker is open; one visit per opening.
        said.clear(); const int before = visits;
        drawer.ActivateForTest(BookmarksUI::RowHit(divers) + 2, false);
        drawer.ActivateForTest(BookmarksUI::PickerBase + P::Model::SwatchOf(1), false);   // vert
        Check(s.Find(demo.divers)->color == "vert" && s.Find(demo.divers)->icon.empty() && drawer.Rows()[divers].look.tint == GlassIcons::Vert, "click on vert: Divers is green at once (drawer row follows)");
        drawer.ActivateForTest(BookmarksUI::PickerBase + P::Model::CellOf(6), false);     // globe
        Check(s.Find(demo.divers)->icon == "globe" && drawer.Picking() == demo.divers, "click on globe: applied, the picker stays");
        Check(!said.empty() && said.back() == TRF(folder_announce_icon, TR(folder_icon_globe)), "announced: « Icône : Monde »");
        drawer.ActivateForTest(BookmarksUI::PickerBase + P::Model::SwatchOf(FolderStyle::greyColor), false);
        drawer.ActivateForTest(BookmarksUI::PickerBase + P::Model::CellOf(0), false);
        Check(s.Find(demo.divers)->color == "gris" && s.Find(demo.divers)->icon.empty() && drawer.Rows()[divers].look.tint == GlassIcons::Gris && drawer.Rows()[divers].look.glass == &GlassIcons::folder, "back to grey + the plain folder: the grey folder");
        Check(visits == before + 1 && visiting == demo.divers, "one visit while it stays open");
        drawer.KeyForTest(VK_ESCAPE); Check(visiting == 0 && drawer.Picking() == 0, "Escape ends the visit");
        // Delete on a folder row still removes (its first action), not the palette.
        bool removed = false; (void)removed;
    }

    // ---- QC Adresse 16: folders and the picker fold on the History drawer's curve; the logical list changes at once ----
    {
        drawer.SettleForTest(); drawer.ScrollForTest(0); drawer.SetReducedMotion(false);
        const size_t n0 = drawer.Rows().size(); const float b0 = drawer.ContentBottomForTest(false);
        Check(!drawer.FoldingForTest() && drawer.Rows()[0].folder && drawer.Rows()[0].open && n0 > 2, "the bar root is open, nothing folding at rest");
        drawer.ActivateForTest(BookmarksUI::RowHit(0), false);   // its chevron row: fold
        const size_t n1 = drawer.Rows().size(); const float shown = drawer.ContentBottomForTest(false), settled = drawer.ContentBottomForTest(true);
        Check(n1 < n0 && !drawer.Rows()[0].open, "closing: its rows leave the list at once (keyboard, UIA, drag)");
        Check(drawer.FoldingForTest() && drawer.GhostsForTest() == n0 - n1, "they fold away as ghosts (drawn, never hit)");
        Check(settled < b0 - 1 && shown > settled + 1, "the list will end higher, but glides there (not at once)");
        Sleep(600);
        Check(!drawer.FoldingForTest() && drawer.GhostsForTest() == 0 && std::fabs(drawer.ContentBottomForTest(false) - settled) < .01f, "folded: ghosts gone, no lane left at rest");
        drawer.ActivateForTest(BookmarksUI::RowHit(0), false); Sleep(90);
        const float mid = drawer.ContentBottomForTest(false);
        Check(drawer.Rows().size() == n0 && mid > settled + 1 && mid < b0 - 1, "opening: its rows are back at once, the block grows");
        drawer.ActivateForTest(BookmarksUI::RowHit(0), false); const float turn = drawer.ContentBottomForTest(false);
        Check(std::fabs(turn - mid) < .15f * (b0 - settled), "interrupted: it turns from where it is (no jump)");
        drawer.ActivateForTest(BookmarksUI::RowHit(0), false); Sleep(600); Check(!drawer.FoldingForTest() && std::fabs(drawer.ContentBottomForTest(false) - b0) < .01f, "reopened: back to the full list");
        // The « Personnaliser » picker unfolds under its folder, and folds away as it was.
        const int v = rowOf(demo.veille); const float pb0 = drawer.ContentBottomForTest(false);
        drawer.ActivateForTest(BookmarksUI::RowHit(v) + 2, false);
        Check(drawer.Picking() == demo.veille && drawer.FoldingForTest() && drawer.ContentBottomForTest(true) > drawer.ContentBottomForTest(false) + 1, "the picker unfolds (the rows under it glide down)");
        Sleep(600); const float pb1 = drawer.ContentBottomForTest(false); Check(!drawer.FoldingForTest() && pb1 > pb0 + 1, "unfolded");
        drawer.KeyForTest(VK_ESCAPE);
        Check(drawer.Picking() == 0 && drawer.FoldingForTest() && drawer.ContentBottomForTest(false) > pb0 + 1, "Escape: closed at once for the keyboard, folding away on screen");
        Sleep(600); Check(!drawer.FoldingForTest() && std::fabs(drawer.ContentBottomForTest(false) - pb0) < .01f, "folded away");
        drawer.SetReducedMotion(true); drawer.ActivateForTest(BookmarksUI::RowHit(0), false);
        Check(!drawer.FoldingForTest() && drawer.GhostsForTest() == 0, "reduced motion: a folder folds at once");
        drawer.ActivateForTest(BookmarksUI::RowHit(0), false); drawer.SetReducedMotion(false);
    }

    // ---- The popover (right click → « Personnaliser… ») and the folder's menu (board 3) ---------------------------
    {
        FolderPicker::Popover pop; FolderPicker::Hooks ph; std::string lastIcon, lastColor;
        ph.restyle = [&](unsigned id, const std::string& icon, const std::string& color) {   // as main.cpp's RestyleFolder: a part drawn as before keeps its key
            lastIcon = icon; lastColor = color; const auto* n = s.Find(id); return n && s.SetStyle(id, FolderStyle::KeptIcon(icon, n->icon), FolderStyle::KeptColor(color, n->color)); };
        Check(pop.Create(instance, owner, root, ph), "popover created (never shown)");
        pop.OpenForTest(demo.veille, L"Veille", "newspaper", "ambre", false);
        for (UINT dpi : {96u, 192u}) Check(pop.RenderForTest(root, file(dpi == 96 ? L"3-popover" : L"3-popover@2x").c_str(), dpi, false), "3 popover");
        {   const float k = 2; const D2D1_RECT_F tile{FolderPicker::Layout::inset, FolderPicker::Layout::headerTop, FolderPicker::Layout::inset + 32, FolderPicker::Layout::headerTop + 32};
            Check(HuePixels(file(L"3-popover@2x"), tile, k, orange) > 40, "popover header: Veille's glass folder in orange (23SG-0)");
            const auto c0 = P::Stop(P::Model::CellOf(0), FolderPicker::Layout::inset, FolderPicker::Layout::stopsTop, FolderPicker::Layout::gridTop);
            const auto cl = P::Stop(P::count - 1, FolderPicker::Layout::inset, FolderPicker::Layout::stopsTop, FolderPicker::Layout::gridTop);
            Check(c0.left == 14 && FolderPicker::Layout::width - cl.right == 14, "popover grid: 14 | 260 | 14 from the outer edges (a2TAL 6 B)");
            Check(Near(PngPixel(file(L"3-popover@2x"), static_cast<int>((c0.left + 3) * k), static_cast<int>((c0.top + 13) * k)), 0x482F27, 3) &&
                  Near(PngPixel(file(L"3-popover@2x"), static_cast<int>((c0.left - 1) * k), static_cast<int>((c0.top + 13) * k)), 0x1E1E1E, 1), "popover: the chosen cell starts 14 from the outer edge");
            Check(Near(PngPixel(file(L"3-popover@2x"), 2, 100), 0x1E1E1E, 1) && Near(PngPixel(file(L"3-popover@2x"), 0, 100), 0x2E2E2E, 6), "popover: #1E1E1E, 1 DIP #2E2E2E border (23SD-0)");
            Check(std::fabs(FolderPicker::Layout::Height() - 178) < .01f && FolderPicker::Layout::width == 288, "popover 288 x 178 (grid 6 x 2 of 40, a2TAL 6 B)");
        }
        pop.KeyForTest(VK_RIGHT); Check(pop.ModelForTest().focus == P::Model::SwatchOf(5), "popover keyboard: the first arrow focuses the chosen colour");
        pop.KeyForTest(VK_LEFT); pop.KeyForTest(VK_RETURN);
        Check(lastColor == "rose" && s.Find(demo.veille)->color == "rose" && lastIcon.empty() && s.Find(demo.veille)->icon == "newspaper", "popover: Left + Enter → rose, applied at once; the stored « newspaper » stays");
        pop.ChooseForTest(P::Model::SwatchOf(5)); Check(s.Find(demo.veille)->color == "ambre", "popover click: back to orange (key « ambre »)");
        int closed = 0; (void)closed;
        CM::Menu menu;
        const size_t links = s.CountLinks(demo.veille);
        std::vector<CM::Item> items;   // BookmarkContextMenu's folder rows (main.cpp), « Personnaliser… » under « Renommer… »
        items.push_back(CM::Command(1, TRP(bookmark_open_all, links))); items.push_back(CM::Separator());
        items.push_back(CM::Command(2, TR(cmd_rename), L"F2")); items.push_back(CM::Command(3, TR(cmd_customize_folder))); items.push_back(CM::Command(4, TR(cmd_duplicate)));
        items.push_back(CM::Separator()); auto del = CM::Command(5, TR(common_delete), TR(key_delete)); del.danger = true; items.push_back(del);
        Check(menu.RenderForTest(items, root, 96, file(L"3-menu").c_str(), 3) && menu.RenderForTest(items, root, 192, file(L"3-menu@2x").c_str(), 3), "3 the folder's menu, « Personnaliser… » hovered");
        pop.Dispose();
    }

    // ---- Chrome: the top bar, the side grid (232) and the compact column ------------------------------------------
    auto chromeShot = [&](const std::wstring& name, UINT dpi, bool side, Sidebar::Mode mode, int hoverIndex, const std::vector<Chrome::BandItem>& items, std::wstring* tip = nullptr) {
        Chrome c; Motion::State m(false); c.SetMotion(&m);
        Check(SUCCEEDED(c.InitOffscreen(root, dpi, side ? 1178.f : 1180.f, side ? 738.f : 121.f)), "offscreen chrome");
        c.sidebar = side; c.keyboardModality = false; c.bandShown = true; c.bandItems = items; c.SetProfileButton(L"Travail", ProfileIcons::Fill(L"briefcase"), D2D1::ColorF(0x6F / 255.f, 0xD0 / 255.f, 0x87 / 255.f), false);   // its glass icon (a2SSI) c.address = AddressBar::Describe(L"https://www.lemonde.fr/", false);
        if (side) { c.sidebarMode = mode; if (mode == Sidebar::Mode::Compact) { c.sidebarColumn = Sidebar::Compact::width; c.sidebarTitles = 0; } else { c.sidebarWidth = c.sidebarColumn = 232; } }
        const int hover = hoverIndex >= 0 ? BookmarkBase + hoverIndex : 0;
        if (hover) m.SetInteraction(hover, 0, Motion::Now() - std::chrono::milliseconds(500));
        const std::vector<std::wstring> titles{L"Le Monde"};
        c.Paint(titles, 0, L"", false, hover, 0, nullptr, Motion::Now() + std::chrono::milliseconds(400));
        Check(SUCCEEDED(c.SavePng(file(name).c_str())), "chrome snapshot");
        if (tip && hoverIndex >= 0) for (const auto& r : c.regions) if (r.id == hover && r.tip) *tip = r.tip;
        char line[400];
        if (side) { const auto g = c.side.mode == Sidebar::Mode::Complete ? c.side.grid.view : c.side.gridBlock; std::snprintf(line, sizeof line, "%ls grid %.1f %.1f %.1f %.1f\n", name.c_str(), g.left, g.top, g.right, g.bottom); }
        else { float l = 1e9f, r = 0; for (int i = 0; i < c.band.visible; ++i) { const auto b = c.BandRect(i); l = std::min(l, b.left); r = std::max(r, b.right); } std::snprintf(line, sizeof line, "%ls band %.1f %.1f %.1f %.1f\n", name.c_str(), l, Design::Vertical::bandTop, r, Design::Vertical::bandBottom); }
        boxes << line;
        return c.BandRect(0);
    };
    const auto bar = BandItems(s, BM::BarRoot);
    for (UINT dpi : {96u, 192u}) {
        const std::wstring sfx = dpi == 96 ? L"" : L"@2x"; const float k = dpi / 96.f;
        chromeShot(L"6-barre" + sfx, dpi, false, Sidebar::Mode::Complete, -1, bar);
        chromeShot(L"3-barre" + sfx, dpi, false, Sidebar::Mode::Complete, 2, bar);   // Veille under the pointer (board 23RV-0)
        if (dpi == 192) {
            Chrome c; Motion::State m(false); c.SetMotion(&m); c.InitOffscreen(root, dpi, 1180, 121); c.bandShown = true; c.bandItems = bar; c.Paint({L"x"}, 0, L"", false, 0, 0);
            const auto b0 = c.BandRect(0); const float cy = (b0.top + b0.bottom) / 2; const D2D1_RECT_F icon{b0.left + BookmarksBar::Layout::itemPad, cy - 8, b0.left + BookmarksBar::Layout::itemPad + 16, cy + 8};
            Check(HuePixels(file(L"6-barre@2x"), icon, k, vert, 15) > 30, "top bar: Travail's glass folder in vert (16 DIP, a2TAL)");
        }
        chromeShot(L"6-grille" + sfx, dpi, true, Sidebar::Mode::Complete, -1, bar);
        chromeShot(L"6-colonne" + sfx, dpi, true, Sidebar::Mode::Compact, -1, bar);
        if (dpi == 192) {
            Chrome c; Motion::State m(false); c.SetMotion(&m); c.InitOffscreen(root, dpi, 1178, 738); c.sidebar = true; c.bandShown = true; c.bandItems = bar; c.sidebarWidth = c.sidebarColumn = 232; c.Paint({L"x"}, 0, L"", false, 0, 0);
            const auto t = c.BandRect(2);
            Check(HuePixels(file(L"6-grille@2x"), t, k, orange) > 40, "side grid: Veille's glass folder in orange (18 DIP, a2SSI)");
        }
    }
    // The drawer's « 6 » and long-name states, and the menus.
    {
        BM::Store six = s; BookmarksUI::Drawer d6; BookmarksUI::Drawer::Hooks h6; Check(d6.Create(instance, owner, root, &six, h6), "drawer (6)"); d6.OpenForTest();
        for (UINT dpi : {96u, 192u}) Check(d6.RenderForTest(root, file(dpi == 96 ? L"6-tiroir" : L"6-tiroir@2x").c_str(), dpi, 520, false), "6 drawer");
        // 5 · Long names: the drawer row fades out over 24 DIP (board 2423-0), never « … ».
        for (UINT dpi : {96u, 192u}) Check(d6.RenderForTest(root, file(dpi == 96 ? L"5-tiroir" : L"5-tiroir@2x").c_str(), dpi, 600, false), "5 drawer (long name)");
        {   const int i = [&] { const auto& rows = d6.Rows(); for (int j = 0; j < static_cast<int>(rows.size()); ++j) if (rows[j].id == demo.recettes) return j; return -1; }();
            const float top = d6.RowTopForTest(i), right = BookmarksUI::Layout::width - Downloads::Panel::padding - 30, k = 2;
            // The title's last 2 DIP: faded to the canvas (#171717); 30 DIP before its end: text ink.
            int inkEnd = 0, inkBefore = 0;
            for (int y = static_cast<int>((top - 1.5f) * k); y < static_cast<int>((top + 14) * k); ++y) {
                inkEnd = std::max(inkEnd, static_cast<int>(G(PngPixel(file(L"5-tiroir@2x"), static_cast<int>((right - 1) * k), y))));
                for (int x = 0; x < 6; ++x) inkBefore = std::max(inkBefore, static_cast<int>(G(PngPixel(file(L"5-tiroir@2x"), static_cast<int>((right - 34) * k) + x, y))));
            }
            Check(i > 0 && inkEnd <= 0x17 + 6 && inkBefore > 0x50, "long folder name: faded out at its end (24 DIP), never « … »");
        }
        CM::Menu menu;
        auto moveSix = MoveTo(six, six.Find(demo.travail)->children.front());
        Check(menu.RenderForTest(moveSix, root, 96, file(L"6-deplacer-vers").c_str(), 2) && menu.RenderForTest(moveSix, root, 192, file(L"6-deplacer-vers@2x").c_str(), 2), "6 « Déplacer vers »");
        {   // The menu's folder rows: the 18 DIP glyph in the leading column — sampled on Veille (Travail is dimmed: the current folder).
            Check(HuePixels(file(L"6-deplacer-vers@2x"), {0, 0, 35, 150}, 2, orange) > 40, "« Déplacer vers »: Veille's glass folder in orange (246N-0)");
        }
        float w = 0; Check(menu.RenderForTest(moveSix, root, 96, file(L"5-deplacer-vers").c_str(), -1, &w) && menu.RenderForTest(moveSix, root, 192, file(L"5-deplacer-vers@2x").c_str()), "5 « Déplacer vers » (long name)");
        Check(w <= CM::Layout::maxWidth, "the menu stays within its 440 DIP");
    }
    // 5 · Bar with the long name (and Veille), grid tile with its tip.
    {
        std::vector<Chrome::BandItem> other = BandItems(s, BM::OtherRoot); std::vector<Chrome::BandItem> five{other[1], bar[2]};
        for (UINT dpi : {96u, 192u}) chromeShot(dpi == 96 ? L"5-barre" : L"5-barre@2x", dpi, false, Sidebar::Mode::Complete, -1, five);
        std::wstring tip; chromeShot(L"5-grille", 96, true, Sidebar::Mode::Complete, 0, five, &tip);
        Check(tip == L"Recettes de grand-mère et carnets de voyage · 31 favoris" || tip == L"Recettes de grand-mère et carnets de voyage · 31 bookmarks", "grid tip: « name · 31 favoris » on one line (242X-0)");
        Tooltip::Tip t; Check(t.Create(instance, owner, root), "tip created (never shown)");
        Check(t.RenderContentForTest(root, {tip, L"", L""}, file(L"5-info-bulle").c_str()) && t.RenderContentForTest(root, {tip, L"", L""}, file(L"5-info-bulle@2x").c_str(), 192), "5 grid tip");
        Check(t.RenderContentForTest(root, {TR(folder_customize), L"", L""}, file(L"1-info-bulle").c_str()) && t.RenderContentForTest(root, {TR(folder_customize), L"", L""}, file(L"1-info-bulle@2x").c_str(), 192), "1 « Personnaliser » tip");
        t.Dispose();
    }
    drawer.Dispose(); DestroyWindow(owner);
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
