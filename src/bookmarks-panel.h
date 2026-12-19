#pragma once
#include "i18n.h"
// "Favoris" drawer (Ctrl+Maj+O, "Gérer les favoris"): the History drawer's twin, docked
// to the same right edge under the toolbar, 268 DIP wide. Header + close, a search
// field (type anywhere to filter: every word in the title or the address), then the
// tree: "Barre de favoris" and "Autres favoris" and their folders, folding on their
// chevron, 16 DIP of indent per level, 48 DIP rows (32 DIP tile + title + detail).
// Hovered or focused rows show their actions ("+" new tab, "×" remove; a folder: "×" and its palette, #138).
// #138 A folder's palette button unfolds the picker under its row (Paper « #138 — Dossiers de favoris », board « C
// finale (validée) » 23EO-0): colours and icons apply at once; Tab and arrows move, Enter chooses, Escape folds it.
// It is also the complete accessible path to every folder: a UIA List whose items
// carry name, address, level, position and an expand/collapse state.
// Folders and the picker fold open and shut on the History drawer's section fold (QC Adresse 16), see Fold below.
// Keyboard: Up/Down rows, Right/Left unfold/fold (or go to the parent), Enter open
// (Ctrl/Shift: new tab), Delete remove (undo toast), F2 edit, Alt+Up/Down move the
// row within its folder, Shift+F10 / Menu key: the row's menu, Escape clears the
// search then closes.
#include <windowsx.h>
#include <dwmapi.h>
#include "drawer-corners.h"   // Mode Focus: the docked drawer's antialiased top corners
#include "resize-border.h"     // the window's resize border wins over the drawer on the window's edges
#include <commctrl.h>
#include <functional>
#include <set>
#include <vector>
#include "chrome.h"
#include "native-ui.h"
#include "download-panel.h"
#include "history.h"
#include "bookmarks.h"
#include "accessibility.h"
#include "bookmark-drag.h"
#include "bookmark-folder-style.h"

namespace NativeChrome {
namespace BookmarksUI {
namespace Panel = Downloads::Panel;
namespace DrawerMotion = Downloads::DrawerMotion;
using Downloads::Lane;
namespace Layout {
inline constexpr float width = Panel::width, indent = 16, firstRow = HistoryView::Layout::viewTop + 12; // 96
// #138 The folder picker spans the board's row box, 9..259 (250 = 268 less the board drawer's 1 border and 8 padding a
// side), whatever the level's indent: its 6 x 2 grid (FolderStyle::Picker::drawerGrid) and its hint's line breaks need that width (board 23F4-0).
inline constexpr float pickerLeft = 9, pickerRight = width - 9;
static_assert(pickerRight - pickerLeft - 2 * FolderStyle::Picker::padding == FolderStyle::Picker::drawerUsable, "the drawer's picker grid fits its box");
inline constexpr float top = Downloads::DrawerLayout::top;
// The rows' action icons: the « × » / « + » bitmaps ship white at alpha 128 (assets/icons/close-*.png), drawn at full
// opacity; a folder's palette glyph (#138, a path) is filled the same white at that alpha so it matches them.
inline constexpr float rowIconAlpha = 128.f / 255;
}
constexpr int CloseHit = 1, SearchHit = 2, ClearHit = 3, RowBase = 1000;
inline int RowHit(int i) { return RowBase + i * 3; }
inline bool IsRowPart(int hit) { return hit >= RowBase; }
inline int HitIndex(int hit) { return (hit - RowBase) / 3; }
inline int HitPart(int hit) { return (hit - RowBase) % 3; } // 0 row, 1 first action, 2 second action (a folder: 1 remove, 2 its palette)
// #138 The folder picker unfolded under a row: its focus stops (swatches 0..6, cells 7..30) are hits PickerBase + stop.
constexpr int PickerBase = 100;
inline bool IsPickerHit(int hit) { return hit >= PickerBase && hit < PickerBase + FolderStyle::Picker::count; }

struct Row {
    Bookmarks::Id id = 0; int level = 0; bool folder = false, open = false, local = false;
    std::wstring title, detail, site, url; std::size_t count = 0;
    std::string icon, color; FolderStyle::Look look;   // #138: a folder's look (keys as stored, resolved)
};

class Drawer {
public:
    struct Hooks {
        std::function<void(Motion::Time)> schedule;
        std::function<void(const std::wstring&, bool)> open;          // url, new tab
        std::function<void(Bookmarks::Id)> remove;                    // with undo
        std::function<void(Bookmarks::Id, RECT)> edit;                // popover anchored to the row (screen)
        std::function<void(Bookmarks::Id, int)> move;                 // -1 up, +1 down within its folder
        std::function<void(Bookmarks::Id, POINT, bool)> context;      // the row's menu at a screen point
        std::function<void(bool)> closed;
        std::function<std::shared_ptr<const FaviconImage>(const std::wstring&)> icon;
        std::function<void(const std::wstring&)> announce;
        // In-place rename of a row title (design/bookmark-inline-rename-plan.md): the owner's editor
        // colours its EDIT (0: not ours) and follows the row after every paint (scroll, rebuild, resize).
        std::function<LRESULT(HDC, HWND)> editColor;
        std::function<void()> relayout;
        // Drag a row (src/bookmark-drag.h): past the system threshold the drawer releases its capture and hands the
        // bookmark to the owner's drag controller (the button is still down). Absent: rows are not draggable.
        std::function<void(Bookmarks::Id, POINT)> dragStart;
        // #138 A folder's look chosen in its picker (keys, empty = none), applied at once by the owner. `customizing`: the
        // picker opened on a folder (its id) or closed (0): the owner makes one undo step of a whole visit.
        std::function<void(Bookmarks::Id, const std::string&, const std::string&)> restyle;
        std::function<void(Bookmarks::Id)> customizing;
    };
private:
    HWND hwnd_ = nullptr, owner_ = nullptr;
    Chrome chrome_; Motion::State motion_; Hooks hooks_; Accessibility::Bridge uia_;
    const Bookmarks::Store* store_ = nullptr;
    std::vector<Row> rows_; std::set<Bookmarks::Id> open_{Bookmarks::BarRoot, Bookmarks::OtherRoot};
    std::wstring query_; Lane slide_, scroll_;
    int hover_ = 0, pressed_ = 0, focus_ = 0; bool keyboard_ = false, visible_ = false, closing_ = false, tracking_ = false;
    int appliedVisible_ = -1, appliedEntered_ = -1, lead_ = 0; RECT appliedOwner_{};   // lead_: slide offset (window px), see ApplyGeometry
    Bookmarks::Id renaming_ = 0;   // its title is drawn by the owner's in-place editor
    POINT pressAt_{};              // screen point of the left press (row drag threshold)
    int dropRow_ = -1; BookmarkDrag::Mark dropMark_ = BookmarkDrag::Mark::None;   // drop feedback while the owner drags over the drawer
    // #138 The picker: the folder it customizes (0: folded), that folder's row, the choice and keyboard stop, the hint's lines.
    Bookmarks::Id picking_ = 0; int pickerRow_ = -1; FolderStyle::Picker::Model picker_; std::vector<std::wstring> hintLines_;
    Tooltip::Tools tip_;   // « Personnaliser » on a folder's palette button (board 23E0-0; the app's C5 tip)
    // QC Adresse 16: a folder's rows and the « Personnaliser » picker fold on the History drawer's section fold
    // (DrawerMotion::fold): the block's height glides, its rows fade under its clip and tuck 8 DIP up as they fold, the
    // chevron turns with it. rows_ stays the logical list (keyboard, UIA, drag and search see a change at once); the paint
    // and the hit tests use the presented places (shown_), the scroll range and Reveal the settled ones (settled_). A
    // closing folder keeps its rows as ghosts (drawn, never hit) until they have folded. Interrupted, a fold turns from
    // where it is; reduced motion: at once. Present() drops settled folds: nothing runs at rest.
    struct Fold { Lane open; std::vector<Row> ghosts; };
    std::map<Bookmarks::Id, Fold> folds_;
    Lane pickerOpen_;   // the live picker's fold (picking_)
    struct LeavingPicker { Bookmarks::Id id = 0; Lane open; FolderStyle::Picker::Model model; std::vector<std::wstring> hint; } leavingPicker_;   // a picker folding away
    struct Place { float top = 0, clipTop = -1e6f, clipBottom = 1e6f, opacity = 1; };   // content DIP before scroll; top as drawn
    struct Presented { std::vector<Place> rows; std::vector<std::pair<Row, Place>> ghosts; Place picker, leaving; int pickerRow = -1, leavingRow = -1; float bottom = 0; };
    Presented shown_, settled_;
    static constexpr float pickerLeft = Layout::pickerLeft, pickerRight = Layout::pickerRight;
    static float PickerHeightOf(const std::vector<std::wstring>& hint) { return FolderStyle::Picker::DrawerHeight(hint.size() * FolderStyle::Picker::hintLine); }
    float PickerHeight() const { return PickerHeightOf(hintLines_); }
    // 8 under its row's tile, 8 above the next row (as drawn: tucked up while it folds).
    float PickerTop(float scroll, bool settled = false) const { return (settled ? settled_ : shown_).picker.top - scroll; }
    float StopsLeft() const { return pickerLeft + FolderStyle::Picker::padding; }
    static float StopsTopAt(float top) { return top + FolderStyle::Picker::padding; }
    static float GridTopAt(float top) { return StopsTopAt(top) + FolderStyle::Picker::swatch + FolderStyle::Picker::gap; }
    float StopsTop(float scroll) const { return StopsTopAt(PickerTop(scroll)); }
    float GridTop(float scroll) const { return GridTopAt(PickerTop(scroll)); }
    float Dpi() const { return static_cast<float>(GetDpiForWindow(hwnd_ ? hwnd_ : owner_)); }
    int Px(float dip) const { return static_cast<int>(std::lround(dip * Dpi() / 96.f)); }
    int OwnerPx(float dip) const { return static_cast<int>(std::lround(dip * GetDpiForWindow(owner_) / 96.f)); }
    float Height() const { if (testHeight_ > 0) return testHeight_; RECT r{}; if (hwnd_) GetClientRect(hwnd_, &r); return r.bottom * 96.f / Dpi(); }
    Chrome* surface_ = nullptr; float testHeight_ = 0; int testFocused_ = -1;   // RenderForTest: offscreen target, its height, focus forced
    RECT OwnerClient() const { RECT r{}; GetClientRect(owner_, &r); MapWindowPoints(owner_, nullptr, reinterpret_cast<POINT*>(&r), 2); return r; }
    bool Reduced() const { return motion_.ReducedMotion(); }
    float RowTop(int i, float scroll, bool settled = false) const { const auto& p = settled ? settled_ : shown_; return (i >= 0 && i < static_cast<int>(p.rows.size()) ? p.rows[i].top : Layout::firstRow + i * Panel::pitch) - scroll; }
    const Place& PlaceOf(int i) const { static const Place none; return i >= 0 && i < static_cast<int>(shown_.rows.size()) ? shown_.rows[i] : none; }
    float Indent(const Row& r) const { return r.level * Layout::indent; }
    float MaxScroll() const { return std::max(0.f, settled_.bottom + Panel::padding - Height()); }
    // ---- Folds (QC Adresse 16) -------------------------------------------------------
    float FoldOf(const Row& r, Motion::Time now) const { const auto f = folds_.find(r.id); return f != folds_.end() ? Motion::Clamp(f->second.open.Value(now)) : (r.open ? 1.f : 0.f); }
    bool Folding(Motion::Time now) const {
        if (pickerOpen_.Moving(now) || (leavingPicker_.id && leavingPicker_.open.Moving(now))) return true;
        for (const auto& f : folds_) if (f.second.open.Moving(now)) return true;
        return false;
    }
    // Rows [from, to) (siblings and their subtrees) from `y` (content DIP), drawn `shift` lower, inside the clip, at `opacity`.
    // A folding block lays its rows at their full pitch under a clip `open` of its height, tucked up by (1 - open) * 8 DIP
    // (History's DrawerSlots); the rows after it move by its shown height. Returns where the next row goes.
    float LayRange(Presented& p, int from, int to, float y, float shift, float clipTop, float clipBottom, float opacity, Motion::Time now, bool settled) const {
        constexpr float travel = DrawerMotion::foldTravel;
        for (int i = from; i < to;) {
            const Row& r = rows_[i]; p.rows[i] = Place{y + shift, clipTop, clipBottom, opacity}; y += Panel::pitch;
            int end = i + 1; while (end < to && rows_[end].level > r.level) ++end;   // its subtree (an open folder's rows)
            // #138 Its picker, between the row and its rows: the live one, or one folding away.
            const bool live = picking_ && i == pickerRow_, leaving = !live && leavingPicker_.id && leavingPicker_.id == r.id;
            if (live || leaving) {
                const Lane& lane = live ? pickerOpen_ : leavingPicker_.open;
                const float o = settled ? lane.Target() : Motion::Clamp(lane.Value(now)), height = live ? PickerHeight() : PickerHeightOf(leavingPicker_.hint);
                const float top = y - (Panel::pitch - Panel::tile) / 2 + shift;
                (live ? p.picker : p.leaving) = Place{top - (1 - o) * travel, std::max(clipTop, top), std::min(clipBottom, top + o * height), opacity * o};
                (live ? p.pickerRow : p.leavingRow) = i;
                y += o * height;
            }
            const auto f = r.folder ? folds_.find(r.id) : folds_.end();
            if (f != folds_.end()) {   // folding: its rows (opening) or its ghosts (closing) under a clip that follows it
                const float o = settled ? f->second.open.Target() : Motion::Clamp(f->second.open.Value(now));
                const float top = y + shift, inner = shift - (1 - o) * travel, innerTop = std::max(clipTop, top), alpha = opacity * o;
                const size_t ghostsFrom = p.ghosts.size(); float bottom = y;
                if (r.open) bottom = LayRange(p, i + 1, end, y, inner, innerTop, clipBottom, alpha, now, settled);
                else for (const Row& g : f->second.ghosts) { p.ghosts.push_back({g, Place{bottom + inner, innerTop, clipBottom, alpha}}); bottom += Panel::pitch; }
                const float cut = std::min(clipBottom, top + o * (bottom - y));
                for (int k = i + 1; k < end; ++k) p.rows[k].clipBottom = std::min(p.rows[k].clipBottom, cut);
                for (size_t k = ghostsFrom; k < p.ghosts.size(); ++k) p.ghosts[k].second.clipBottom = std::min(p.ghosts[k].second.clipBottom, cut);
                if (p.pickerRow > i && p.pickerRow < end) p.picker.clipBottom = std::min(p.picker.clipBottom, cut);
                if (p.leavingRow > i && p.leavingRow < end) p.leaving.clipBottom = std::min(p.leaving.clipBottom, cut);
                y += o * (bottom - y);
            } else if (end > i + 1) y = LayRange(p, i + 1, end, y, shift, clipTop, clipBottom, opacity, now, settled);
            i = end;
        }
        return y;
    }
    void Lay(Presented& p, Motion::Time now, bool settled) const {
        p.rows.assign(rows_.size(), Place{}); p.ghosts.clear(); p.picker = p.leaving = Place{}; p.pickerRow = p.leavingRow = -1;
        p.bottom = LayRange(p, 0, static_cast<int>(rows_.size()), Layout::firstRow, 0, -1e6f, 1e6f, 1, now, settled);
    }
    // Settled folds leave (their ghosts with them), then the list is laid out as shown now and as it will settle.
    void Present(Motion::Time now) {
        for (auto it = folds_.begin(); it != folds_.end();) it = it->second.open.Moving(now) ? std::next(it) : folds_.erase(it);
        if (leavingPicker_.id && !leavingPicker_.open.Moving(now)) leavingPicker_ = {};
        Lay(settled_, now, true);
        if (Folding(now)) Lay(shown_, now, false); else shown_ = settled_;
    }
    void SettleFolds() { folds_.clear(); leavingPicker_ = {}; pickerOpen_.Snap(pickerOpen_.Target()); scroll_.Snap(scroll_.Target()); Present(Motion::Now()); }
    // The scroll stays within the (settled) content, gliding on the fold when the content got shorter.
    void ClampScroll(Motion::Time now) { scroll_.Set(std::clamp(scroll_.Target(), 0.f, MaxScroll()), now, Motion::Milliseconds(0), Reduced() ? Motion::Milliseconds(0) : DrawerMotion::fold, DrawerMotion::foldSpring); }
    static std::wstring Path(const Bookmarks::Store& s, Bookmarks::Id id) {
        std::wstring path; const auto* n = s.Find(id); int guard = 0;
        while (n && n->parent && guard++ < 16) { const auto* p = s.Find(n->parent); if (!p) break; path = path.empty() ? p->title : p->title + L" › " + path; n = p; }
        return path;
    }
    static bool Matches(const Bookmarks::Node& n, const std::wstring& query) {
        const std::wstring q = AddressBar::Lower(AddressBar::Trim(query)); if (q.empty()) return true;
        const std::wstring title = AddressBar::Lower(Bookmarks::DisplayTitle(n)), text = AddressBar::Lower(AddressBar::MatchText(n.url));
        size_t start = 0;
        while (start < q.size()) {
            const size_t end = q.find_first_of(L" \t", start); const std::wstring term = q.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
            if (!term.empty() && title.find(term) == std::wstring::npos && text.find(term) == std::wstring::npos) return false;
            if (end == std::wstring::npos) break; start = end + 1;
        }
        return true;
    }
    Row MakeRow(const Bookmarks::Node& n, int level) const {
        Row r; r.id = n.id; r.level = level; r.folder = n.kind == Bookmarks::Kind::Folder; r.title = Bookmarks::DisplayTitle(n); r.url = n.url;
        if (r.folder) { r.count = store_->CountLinks(n.id); r.open = open_.count(n.id) > 0; r.detail = r.count == 0 ? std::wstring(TR(bookmarks_folder_empty)) : TRP(bookmarks_count, r.count); r.icon = n.icon; r.color = n.color; r.look = FolderStyle::Resolve(n.icon, n.color); }
        else { AddressBar::Parts p; r.local = AddressBar::Split(n.url, p) && p.scheme == L"file"; r.detail = HistoryView::HostOf(n.url); r.site = AddressBar::SiteOf(n.url); }
        if (r.title.empty()) r.title = r.folder ? std::wstring(TR(bookmarks_unnamed_folder)) : n.url;
        return r;
    }
    void Rebuild() {
        const auto keep = IsRowPart(focus_) && HitIndex(focus_) < static_cast<int>(rows_.size()) ? rows_[HitIndex(focus_)].id : 0;
        rows_.clear(); if (!store_) { Present(Motion::Now()); return; }
        if (!AddressBar::Trim(query_).empty()) {
            for (Bookmarks::Id root : {Bookmarks::BarRoot, Bookmarks::OtherRoot}) for (Bookmarks::Id top : store_->Root(root).children) for (Bookmarks::Id id : store_->Subtree(top)) {
                const auto* n = store_->Find(id); if (!n || !Matches(*n, query_)) continue;
                Row r = MakeRow(*n, 0); const auto path = Path(*store_, id); if (!path.empty()) r.detail = path + (r.folder ? L"" : L" · " + r.detail); r.open = false; rows_.push_back(r);
            }
        } else {
            // Explicit stack (no recursion over data read from disk), children in display order.
            for (Bookmarks::Id root : {Bookmarks::BarRoot, Bookmarks::OtherRoot}) {
                std::vector<std::pair<Bookmarks::Id, int>> stack{{root, 0}};
                while (!stack.empty()) {
                    const auto [id, level] = stack.back(); stack.pop_back();
                    const auto* n = store_->Find(id); if (!n) continue;
                    if (id == Bookmarks::OtherRoot && n->children.empty()) continue;
                    rows_.push_back(MakeRow(*n, level));
                    if (n->kind == Bookmarks::Kind::Folder && open_.count(id) && level < 32)
                        for (auto it = n->children.rbegin(); it != n->children.rend(); ++it) stack.push_back({*it, level + 1});
                }
            }
        }
        if (keep) { for (size_t i = 0; i < rows_.size(); ++i) if (rows_[i].id == keep) { focus_ = RowHit(static_cast<int>(i)) + HitPart(focus_); break; } }
        // #138 The picker follows its folder's row (and its look, which another window may have changed); gone: folded.
        pickerRow_ = -1;
        if (picking_) { for (size_t i = 0; i < rows_.size(); ++i) if (rows_[i].id == picking_ && rows_[i].folder && rows_[i].level > 0) { pickerRow_ = static_cast<int>(i); break; }
            if (pickerRow_ < 0) { picking_ = 0; pickerOpen_.Snap(0); if (IsPickerHit(focus_)) focus_ = SearchHit; if (hooks_.customizing) hooks_.customizing(0); }
            else { picker_.color = FolderStyle::ColorIndex(rows_[pickerRow_].color); picker_.icon = FolderStyle::IconIndex(rows_[pickerRow_].icon); } }
        if (IsRowPart(focus_) && HitIndex(focus_) >= static_cast<int>(rows_.size())) focus_ = rows_.empty() ? SearchHit : RowHit(static_cast<int>(rows_.size()) - 1);
        Present(Motion::Now());
    }
    // ---- Geometry of a row's parts -------------------------------------------------
    D2D1_RECT_F Tile(const Row& r, float top) const { const float x = Panel::padding + Indent(r); return {x, top, x + Panel::tile, top + Panel::tile}; }
    D2D1_RECT_F Action(float top, int slot) const { auto b = Panel::ActionBox(top, slot); return {b.left, b.top, b.right, b.bottom}; }
    D2D1_RECT_F Caret(float top) const { auto b = Panel::ActionBox(top, 1); return {b.left, b.top, b.right, b.bottom}; }
    int Actions(const Row& r) const { return r.folder && r.level == 0 ? 0 : 2; }   // a folder: remove, then its palette (#138)
    int Hit(float x, float y) const {
        x -= OffsetDip();   // window DIP -> content DIP while it slides
        auto in = [&](Design::Box b) { return x >= b.left && x < b.right && y >= b.top && y < b.bottom; };
        if (in(Panel::Close())) return CloseHit;
        if (!query_.empty() && in(HistoryView::Layout::Clear())) return ClearHit;
        if (in(HistoryView::Layout::Search())) return SearchHit;
        if (y < HistoryView::Layout::viewTop) return 0;
        const float scroll = scroll_.Value(Motion::Now());
        if (picking_ && pickerRow_ >= 0 && shown_.pickerRow >= 0) {   // #138: the picker's stops (its shown part while it folds); the rest of its block is inert
            const Place& pk = shown_.picker;
            if (y >= pk.clipTop - scroll && y < pk.clipBottom - scroll) {
                const int stop = FolderStyle::Picker::HitStop(x, y, StopsLeft(), StopsTop(scroll), GridTop(scroll), FolderStyle::Picker::drawerGrid); if (stop >= 0) return PickerBase + stop;
                if (x >= pickerLeft && x < pickerRight) return 0;
            }
        }
        for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
            const float top = RowTop(i, scroll); auto band = Panel::Hover(top); if (y < band.top || y >= band.bottom) continue;
            const Place& pl = PlaceOf(i); if (pl.opacity <= .002f || y < pl.clipTop - scroll || y >= pl.clipBottom - scroll) continue;   // folded away: not there
            const Row& r = rows_[i]; const int n = Actions(r);
            for (int s = 0; s < n; ++s) { const int slot = n == 1 ? 0 : s; const auto a = Action(top, slot); if (x >= a.left && x < a.right && y >= a.top && y < a.bottom) return RowHit(i) + 1 + s; }
            return RowHit(i);
        }
        return 0;
    }
    std::vector<int> Order() const { std::vector<int> o{CloseHit, SearchHit}; if (!query_.empty()) o.push_back(ClearHit); for (int i = 0; i < static_cast<int>(rows_.size()); ++i) o.push_back(RowHit(i)); return o; }
    void Interact(int hover, int pressed) { hover_ = hover; pressed_ = pressed; auto now = Motion::Now(); motion_.SetInteraction(hover_, pressed_ == hover_ ? pressed_ : 0, now); RefreshTip(); Invalidate(); if (hooks_.schedule) hooks_.schedule(now); }
    // #138 « Personnaliser » over the hovered folder's palette button (the C5 tip: 600 ms, centred under it).
    void RefreshTip() {
        if (!tip_) return; tip_.Clear();
        const int i = IsRowPart(hover_) ? HitIndex(hover_) : -1;
        if (i < 0 || i >= static_cast<int>(rows_.size()) || !rows_[i].folder || rows_[i].level == 0) return;
        const auto b = Action(RowTop(i, scroll_.Value(Motion::Now())), 1); const float lead = OffsetDip();   // content DIP -> window DIP while it slides (#143: either side)
        tip_.Add(1, {Px(b.left + lead), Px(b.top), Px(b.right + lead), Px(b.bottom)}, TR(folder_customize));
    }
    void Reveal(int hit) {
        const bool picker = IsPickerHit(hit) && pickerRow_ >= 0;
        if (!IsRowPart(hit) && !picker) return; auto now = Motion::Now();
        const float top = picker ? PickerTop(0, true) : RowTop(HitIndex(hit), 0, true), bottom = picker ? top + PickerHeight() : top + Panel::tile;   // where it settles
        const float scroll = scroll_.Target(), viewTop = HistoryView::Layout::viewTop + 8, viewBottom = Height() - Panel::pitch;
        float target = scroll; if (top - scroll < viewTop) target = top - viewTop; else if (bottom - scroll > viewBottom) target = bottom - viewBottom;
        target = std::clamp(target, 0.f, MaxScroll());
        if (target != scroll) { scroll_.Set(target, now, Motion::Milliseconds(0), Reduced() ? Motion::Milliseconds(0) : DrawerMotion::scroll); if (hooks_.schedule) hooks_.schedule(now); }
    }
    std::wstring Spoken(int i) const {
        const Row& r = rows_[i]; const std::wstring pos = std::to_wstring(i + 1), total = std::to_wstring(rows_.size());
        if (!r.folder) return TRF(bookmarks_spoken_link, r.title, r.detail, pos, total);
        return r.open ? TRF(bookmarks_spoken_folder_open, r.title, r.detail, pos, total) : TRF(bookmarks_spoken_folder_closed, r.title, r.detail, pos, total);
    }
    void SetFocusHit(int hit) {
        focus_ = hit; Reveal(hit); Interact(hover_, pressed_);
        if (uia_.Listening()) uia_.Raise(Key(hit), UIA_AutomationFocusChangedEventId);
        if (!hooks_.announce || !keyboard_) return;
        if (IsPickerHit(hit)) hooks_.announce(StopName(hit - PickerBase));
        else if (hit == SearchHit) hooks_.announce(query_.empty() ? std::wstring(TR(bookmarks_search)) : TRF(bookmarks_search_query, query_));
        else if (hit == CloseHit) hooks_.announce(TR(bookmarks_close));
        else if (IsRowPart(hit) && HitIndex(hit) < static_cast<int>(rows_.size())) {
            const int part = HitPart(hit); const Row& r = rows_[HitIndex(hit)];
            hooks_.announce(part == 0 ? Spoken(HitIndex(hit)) : r.folder && part == 2 ? std::wstring(TR(folder_customize)) : r.folder || part == 2 ? std::wstring(TR(common_delete)) : std::wstring(TR(history_open_new_tab)));
        }
    }
    void SetQuery(std::wstring q) { if (q == query_) return; query_ = std::move(q); if (IsRowPart(focus_)) focus_ = SearchHit; scroll_.Snap(0); folds_.clear(); leavingPicker_ = {}; Rebuild(); Invalidate(); if (uia_.Listening()) uia_.ChildrenChanged(ListKey); if (hooks_.announce) hooks_.announce(rows_.empty() ? EmptyText() : TRP(bookmarks_results, rows_.size())); }
    std::wstring EmptyText() const { const auto q = AddressBar::Trim(query_); return q.empty() ? std::wstring(TR(bookmarks_empty)) : TRF(history_no_results, q); }
    void Toggle(int i, int force = -1) {
        if (i < 0 || i >= static_cast<int>(rows_.size()) || !rows_[i].folder || !query_.empty()) return;
        const auto id = rows_[i].id; const bool open = force < 0 ? !open_.count(id) : force == 1, changed = open != (open_.count(id) > 0);
        // Adresse 16: closing, the rows it shows now fold away as ghosts; opening, its rows grow out of it (from where a fold left it).
        std::vector<Row> ghosts;
        if (changed && !open) { int end = i + 1; while (end < static_cast<int>(rows_.size()) && rows_[end].level > rows_[i].level) ++end; ghosts.assign(rows_.begin() + i + 1, rows_.begin() + end); }
        if (open) open_.insert(id); else open_.erase(id);
        const auto now = Motion::Now();
        if (changed) {
            auto f = folds_.find(id); if (f == folds_.end()) { f = folds_.emplace(id, Fold{}).first; f->second.open.Snap(open ? 0.f : 1.f); }
            f->second.ghosts = std::move(ghosts);
            f->second.open.Set(open ? 1.f : 0.f, now, Motion::Milliseconds(0), Reduced() ? Motion::Milliseconds(0) : DrawerMotion::fold, DrawerMotion::foldSpring);
        }
        Rebuild(); ClampScroll(now); Invalidate(); if (hooks_.schedule) hooks_.schedule(now);
        if (uia_.Listening()) { uia_.ChildrenChanged(ListKey); uia_.Raise(Key(RowHit(i)), UIA_ExpandCollapseExpandCollapseStatePropertyId); }
        if (hooks_.announce) hooks_.announce(open ? TRF(common_section_expanded, rows_[i].title) : TRF(common_section_collapsed, rows_[i].title));
    }
    // ---- #138 The folder picker -------------------------------------------------------------------
    static std::wstring StopName(int stop) {
        namespace P = FolderStyle::Picker;
        if (stop < 0 || stop >= P::count) return L"";
        if (stop < P::swatches) return std::wstring(FolderStyle::colors[stop].label);
        return std::wstring(FolderStyle::icons[stop - P::swatches].label);
    }
    void SyncHint() { hintLines_ = chrome_.WrapWords(TR(folder_picker_hint_keys), pickerRight - FolderStyle::Picker::padding - StopsLeft(), FolderStyle::Picker::hintSize); }
    void OpenPicker(int i, bool keyboard) {
        if (i < 0 || i >= static_cast<int>(rows_.size()) || !rows_[i].folder || rows_[i].level == 0 || !query_.empty()) return;
        const Row& r = rows_[i]; picking_ = r.id; pickerRow_ = i;
        picker_ = {}; picker_.color = FolderStyle::ColorIndex(r.color); picker_.icon = FolderStyle::IconIndex(r.icon); SyncHint();
        // Adresse 16: it unfolds under its row (reopened while it folds away: from where it is).
        const auto now = Motion::Now(); float from = 0; if (leavingPicker_.id == r.id) { from = Motion::Clamp(leavingPicker_.open.Value(now)); leavingPicker_ = {}; }
        pickerOpen_.Snap(from); pickerOpen_.Set(1, now, Motion::Milliseconds(0), Reduced() ? Motion::Milliseconds(0) : DrawerMotion::fold, DrawerMotion::foldSpring);
        Present(now); if (hooks_.schedule) hooks_.schedule(now);
        if (hooks_.customizing) hooks_.customizing(r.id);
        if (uia_.Listening()) uia_.ChildrenChanged(ListKey);
        if (keyboard) { keyboard_ = true; picker_.FocusChosen(); SetFocusHit(PickerBase + picker_.focus); }
        else { Reveal(PickerBase); Invalidate(); }
    }
    void ClosePicker(bool keyboard) {
        if (!picking_) return; const int row = pickerRow_; const bool inside = IsPickerHit(focus_);
        // Adresse 16: it folds away under its row as it was (its choice and hint kept for the drawing), never hit again.
        const auto now = Motion::Now();
        if (!Reduced() && row >= 0) { leavingPicker_.id = picking_; leavingPicker_.model = picker_; leavingPicker_.hint = hintLines_; leavingPicker_.open = pickerOpen_; leavingPicker_.open.Set(0, now, Motion::Milliseconds(0), DrawerMotion::fold, DrawerMotion::foldSpring); }
        else leavingPicker_ = {};
        picking_ = 0; pickerRow_ = -1; picker_ = {}; pickerOpen_.Snap(0);
        Present(now); ClampScroll(now); if (hooks_.schedule) hooks_.schedule(now);
        if (hooks_.customizing) hooks_.customizing(0);
        if (uia_.Listening()) uia_.ChildrenChanged(ListKey);
        if (inside || keyboard) { if (row >= 0 && row < static_cast<int>(rows_.size())) { if (keyboard) SetFocusHit(RowHit(row) + 2); else focus_ = RowHit(row) + 2; } else focus_ = SearchHit; }
        Invalidate();
    }
    void TogglePicker(int i, bool keyboard) { if (picking_ && i == pickerRow_) { ClosePicker(keyboard); return; } ClosePicker(false); OpenPicker(i, keyboard); }
    void ChoosePicker(int stop, bool keyboard) {
        if (!picking_) return; const auto id = picking_;
        const auto out = picker_.Choose(stop); if (keyboard) { keyboard_ = true; focus_ = PickerBase + picker_.focus; }
        if (out == FolderStyle::Picker::Outcome::Chosen) {
            SyncHint();
            if (hooks_.restyle) hooks_.restyle(id, FolderStyle::IconKey(picker_.icon), FolderStyle::ColorKey(picker_.color));   // the owner saves, then Changed()
            if (hooks_.announce) hooks_.announce(stop < FolderStyle::Picker::swatches ? TRF(folder_announce_color, StopName(stop)) : TRF(folder_announce_icon, StopName(stop)));
        }
        if (uia_.Listening()) uia_.Raise(Key(PickerBase + stop), UIA_SelectionItemIsSelectedPropertyId);
        Invalidate();
    }
    // Keys while a picker stop has the focus (the model of src/bookmark-folder-style.h). True when handled.
    bool PickerKey(WPARAM w, bool shift) {
        using K = FolderStyle::Picker::Key; K k;
        switch (w) {
        case VK_TAB: k = shift ? K::BackTab : K::Tab; break;
        case VK_LEFT: k = K::Left; break; case VK_RIGHT: k = K::Right; break; case VK_UP: k = K::Up; break; case VK_DOWN: k = K::Down; break;
        case VK_HOME: k = K::Home; break; case VK_END: k = K::End; break;
        case VK_RETURN: case VK_SPACE: k = K::Choose; break;
        case VK_ESCAPE: k = K::Close; break;
        default: return false;
        }
        if (k == K::Close) { ClosePicker(true); return true; }
        if (k == K::Choose) { ChoosePicker(focus_ - PickerBase, true); return true; }
        picker_.focus = focus_ - PickerBase;
        if (picker_.Press(k) == FolderStyle::Picker::Outcome::Moved) SetFocusHit(PickerBase + picker_.focus);
        return true;
    }
    // `place`: as presented (clipped to its shown part and fading while it folds); `live`: the open one (hover, focus).
    void PaintPicker(Chrome& chrome_, const Place& place, float scroll, const FolderStyle::Picker::Model& model, const std::vector<std::wstring>& hint, bool live, bool focused, Motion::Time now) {
        namespace P = FolderStyle::Picker; const float top = place.top - scroll, h = PickerHeightOf(hint), clipTop = place.clipTop - scroll, clipBottom = place.clipBottom - scroll;
        if (place.opacity <= .002f || clipBottom <= clipTop) return;
        auto* t = chrome_.RenderTarget(); const bool layered = place.opacity < .998f;
        t->PushAxisAlignedClip(D2D1::RectF(0, clipTop, Layout::width, clipBottom), D2D1_ANTIALIAS_MODE_ALIASED);
        if (layered) t->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), place.opacity), nullptr);
        chrome_.FillBox({pickerLeft, top, pickerRight, top + h}, P::cellRadius, Chrome::Rgb(P::surface));   // #1E1E1E, radius 6
        const int focusStop = live && focused && keyboard_ && IsPickerHit(focus_) ? focus_ - PickerBase : -1;
        chrome_.PaintFolderPicker(StopsLeft(), StopsTopAt(top), P::gap, model, [&](int stop) { return live ? motion_.Visual(PickerBase + stop, now).hover : 0.f; }, focusStop, P::drawerGrid);
        float y = GridTopAt(top) + P::drawerGrid.Height() + P::gap; chrome_.ink = Chrome::Rgb(P::hint);
        for (const auto& line : hint) { chrome_.Text(line, {StopsLeft(), y, pickerRight - P::padding, y + P::hintLine}, P::hintSize, 1); y += P::hintLine; }
        chrome_.ink = D2D1::ColorF(1, 1, 1, 1);
        if (layered) t->PopLayer();
        t->PopAxisAlignedClip();
    }
    RECT RowScreen(int i) const { const float top = RowTop(i, scroll_.Value(Motion::Now())); RECT r{Px(Panel::padding - 6), Px(top - 6), Px(Layout::width - Panel::padding + 6), Px(top + Panel::tile + 6)}; MapWindowPoints(hwnd_, nullptr, reinterpret_cast<POINT*>(&r), 2); return r; }
    void Activate(int hit, bool keyboard, bool newTab = false) {
        if (hit == CloseHit) { Hide(keyboard, true); return; }
        if (hit == SearchHit) { focus_ = SearchHit; Invalidate(); return; }
        if (hit == ClearHit) { SetQuery(L""); focus_ = SearchHit; Invalidate(); return; }
        if (IsPickerHit(hit)) { ChoosePicker(hit - PickerBase, keyboard); return; }
        if (!IsRowPart(hit)) return;
        const int i = HitIndex(hit), part = HitPart(hit); if (i >= static_cast<int>(rows_.size())) return;
        const Row r = rows_[i];
        if (part == 0) { if (r.folder) Toggle(i); else if (hooks_.open) hooks_.open(r.url, newTab); return; }
        if (r.folder && part == 2) { TogglePicker(i, keyboard); return; }   // #138: its palette
        const bool remove = r.folder || part == 2;
        if (!remove) { if (hooks_.open) hooks_.open(r.url, true); return; }
        if (hooks_.remove) hooks_.remove(r.id);
        if (keyboard) { const int next = std::min(i, static_cast<int>(rows_.size()) - 1); focus_ = next >= 0 ? RowHit(next) : SearchHit; Reveal(focus_); }
    }
    void KeyDown(WPARAM w) {
        const bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0, alt = GetKeyState(VK_MENU) < 0;
        keyboard_ = true;
        if (picking_ && IsPickerHit(focus_) && PickerKey(w, shift)) return;   // #138: the picker's stops
        if (w == VK_ESCAPE && picking_) { ClosePicker(true); return; }        // Escape folds an open picker first
        if (w == VK_ESCAPE) { if (!query_.empty()) { SetQuery(L""); SetFocusHit(SearchHit); } else Hide(true, true); return; }
        const int i = IsRowPart(focus_) ? HitIndex(focus_) : -1;
        if (alt && (w == VK_UP || w == VK_DOWN) && i >= 0 && hooks_.move && query_.empty() && rows_[i].level > 0) { hooks_.move(rows_[i].id, w == VK_UP ? -1 : 1); return; }
        const auto order = Order();
        if (w == VK_TAB || w == VK_DOWN || w == VK_UP) {
            const bool back = w == VK_UP || (w == VK_TAB && shift); int from = IsRowPart(focus_) ? RowHit(i) : focus_;
            auto it = std::find(order.begin(), order.end(), from); int k = it == order.end() ? (back ? static_cast<int>(order.size()) - 1 : 0) : static_cast<int>(it - order.begin()) + (back ? -1 : 1);
            if (w != VK_TAB) k = std::clamp(k, 0, static_cast<int>(order.size()) - 1); else k = (k + static_cast<int>(order.size())) % static_cast<int>(order.size());
            SetFocusHit(order[k]); return;
        }
        if (w == VK_HOME && !rows_.empty() && i >= 0) { SetFocusHit(RowHit(0)); return; }
        if (w == VK_END && !rows_.empty() && i >= 0) { SetFocusHit(RowHit(static_cast<int>(rows_.size()) - 1)); return; }
        if (i >= 0 && (w == VK_RIGHT || w == VK_LEFT)) {
            const Row& r = rows_[i];
            if (r.folder && HitPart(focus_) == 0) {
                if (w == VK_RIGHT && !r.open && query_.empty()) { Toggle(i, 1); return; }
                if (w == VK_LEFT && r.open && query_.empty()) { Toggle(i, 0); return; }
            }
            if (w == VK_LEFT && HitPart(focus_) == 0 && r.level > 0) { for (int k = i - 1; k >= 0; --k) if (rows_[k].level < r.level) { SetFocusHit(RowHit(k)); return; } }
            const int n = Actions(r); const int part = std::clamp(HitPart(focus_) + (w == VK_RIGHT ? 1 : -1), 0, n); SetFocusHit(RowHit(i) + part); return;
        }
        if (w == VK_DELETE && i >= 0 && Actions(rows_[i]) > 0) { Activate(RowHit(i) + (rows_[i].folder ? 1 : 2), true); return; }   // a folder's remove is its first action
        if (w == VK_F2 && i >= 0 && rows_[i].level > 0 && hooks_.edit) { hooks_.edit(rows_[i].id, RowScreen(i)); return; }
        if ((w == VK_APPS || (w == VK_F10 && shift)) && i >= 0 && hooks_.context) { const RECT r = RowScreen(i); hooks_.context(rows_[i].id, {r.left + Px(8), r.bottom}, true); return; }
        if (w == VK_RETURN) { if (focus_ == SearchHit) { for (int k = 0; k < static_cast<int>(rows_.size()); ++k) if (!rows_[k].folder) { Activate(RowHit(k), true, shift || ctrl); return; } return; } if (focus_) Activate(focus_, true, shift || ctrl); return; }
        if (w == VK_SPACE && focus_ && focus_ != SearchHit) { Activate(focus_, true, ctrl); return; }
        if (w == VK_BACK && focus_ == SearchHit && !query_.empty()) { std::wstring q = query_; if (ctrl) { while (!q.empty() && q.back() == L' ') q.pop_back(); while (!q.empty() && q.back() != L' ') q.pop_back(); } else q.pop_back(); SetQuery(q); }
    }
    void Char(wchar_t c) {
        if (c < 0x20 || c == 0x7f) return;
        if (c == L' ' && (focus_ != SearchHit || query_.empty())) return;
        if (query_.size() >= 256) return;
        focus_ = SearchHit; SetQuery(query_ + c);
    }
    // ---- Paint ----------------------------------------------------------------------
    void Paint() {
        Chrome& chrome_ = surface_ ? *surface_ : this->chrome_;   // RenderForTest draws offscreen
        if (!chrome_.RenderTarget()) chrome_.Resize();
        auto* t = chrome_.RenderTarget(); if (!t || !chrome_.SolidBrush()) return;
        const auto now = Motion::Now(); const float c = Design::Surface::canvas, h = Height(), scroll = scroll_.Value(now);
        Present(now);   // the folds as of this frame (the hit tests use the same places)
        const bool focused = testFocused_ >= 0 ? testFocused_ == 1 : GetFocus() == hwnd_;
        t->BeginDraw(); t->Clear(D2D1::ColorF(c, c, c, 1)); t->SetTransform(D2D1::Matrix3x2F::Translation(OffsetDip(), 0)); chrome_.keyboardModality = keyboard_;
        auto R = [](Design::Box b) { return D2D1_RECT_F{b.left, b.top, b.right, b.bottom}; };
        chrome_.Text(TR(bookmarks_title), R(Panel::Title()), Panel::line, Design::Text::muted, false, true, -.16f);
        const auto cv = motion_.Visual(CloseHit, now);
        chrome_.DrawButton(L"close", R(Panel::Close()), Design::ButtonVariant::Ghost, {cv.hover, cv.press, false, focused && focus_ == CloseHit});
        {   // Search field: the History drawer's, with the accent caret.
            const auto box = R(HistoryView::Layout::Search()); const auto v = motion_.Visual(SearchHit, now);
            chrome_.Round(box, Design::Radius::control, Design::Surface::raised + (Design::Surface::hover - Design::Surface::raised) * .5f * v.hover);
            if (focused && focus_ == SearchHit && keyboard_) chrome_.FocusRing(box, Design::Radius::control);
            chrome_.Icon(L"search", R(HistoryView::Layout::SearchIcon()), Design::Size::icon, Design::Text::secondary);
            const auto text = R(HistoryView::Layout::SearchText(!query_.empty()));
            if (query_.empty()) chrome_.Text(TR(bookmarks_search), text, Panel::line, Design::Text::muted, false, false, -.16f);
            else { const float w = chrome_.TextWidth(query_, Panel::line, false, false, -.16f), shift = std::max(0.f, w - (text.right - text.left - 2));
                t->PushAxisAlignedClip(text, D2D1_ANTIALIAS_MODE_ALIASED); chrome_.Text(query_, {text.left - shift, text.top, text.left - shift + w + 4, text.bottom}, Panel::line, .9f, false, false, -.16f); t->PopAxisAlignedClip(); }
            if (focused && focus_ == SearchHit) {
                const float x = std::round(text.left + std::min(query_.empty() ? 0.f : chrome_.TextWidth(query_, Panel::line, false, false, -.16f), text.right - text.left - 2)) + .5f;
                const auto a = Design::Accent::Get(); chrome_.SolidBrush()->SetColor(D2D1::ColorF(a.r, a.g, a.b, Design::Accent::caretOpacity));
                t->DrawLine({x, (text.top + text.bottom) / 2 - 8}, {x, (text.top + text.bottom) / 2 + 8}, chrome_.SolidBrush(), 1);
            }
            if (!query_.empty()) { const auto v2 = motion_.Visual(ClearHit, now); chrome_.DrawButton(L"close", R(HistoryView::Layout::Clear()), Design::ButtonVariant::Ghost, {v2.hover, v2.press, false, focused && focus_ == ClearHit}); }
        }
        t->PushAxisAlignedClip(D2D1::RectF(0, HistoryView::Layout::viewTop, Layout::width, h), D2D1_ANTIALIAS_MODE_ALIASED);
        if (rows_.empty()) {
            chrome_.Text(EmptyText(), {Panel::padding, Layout::firstRow, Layout::width - Panel::padding, Layout::firstRow + 20}, Panel::line, Design::Text::muted, false, false, -.16f);
            if (query_.empty()) chrome_.Text(TR(bookmarks_empty_hint), {Panel::padding, Layout::firstRow + 22, Layout::width - Panel::padding, Layout::firstRow + 42}, 14, Design::Text::disabled);
        }
        // A row as presented (i < 0: a ghost folding away, never hovered nor focused).
        auto drawRow = [&](const Row& r, int i, float top) {
            const bool live = i >= 0; const int row = live ? RowHit(i) : 0;
            const auto v = live ? motion_.Visual(row, now) : Motion::InteractionVisual{};
            const bool shown = live && ((IsRowPart(hover_) && HitIndex(hover_) == i) || (focused && IsRowPart(focus_) && HitIndex(focus_) == i) || (picking_ && i == pickerRow_));
            const float fold = r.folder ? FoldOf(r, now) : 0.f;   // its fold as shown: the folder glyph and the chevron turn with it
            const auto tile = Tile(r, top);
            if (r.level == 0 && r.folder) {
                // Root sections: a label like the drawers' period headers, folding on the caret.
                chrome_.Text(r.title, {tile.left, top + 4, Layout::width - 60, top + 24}, Panel::line, Design::Text::muted, false, true, -.16f);
            } else {
                chrome_.Round(tile, Design::Radius::control, Design::Surface::raised);
                if (r.folder && r.look.styled) chrome_.FolderLook(r.look, tile, FolderStyle::Size::drawer);   // #138 board 245I-0
                else if (r.folder) chrome_.FolderGlyph(tile, Design::Size::icon, 1, fold, Reduced());
                else if (!chrome_.DrawSiteImage(hooks_.icon && !r.site.empty() ? hooks_.icon(r.site) : nullptr, tile)) chrome_.Icon(r.local ? L"file" : L"favicon", tile, Design::Size::icon, 1);
                const float textLeft = tile.right + Design::Space::md, textRight = shown ? Action(top, Actions(r) == 2 ? 0 : (r.folder ? 0 : 1)).left - 6 : Layout::width - Panel::padding - (r.folder ? 30 : 0);
                const float titleOpacity = (Design::Text::muted + (.78f - Design::Text::muted) * std::max(v.hover, shown ? 1.f : 0.f)) * (1 - .25f * v.press);
                if (r.id != renaming_ && r.folder) chrome_.FadedText(r.title, {textLeft, top - Panel::nameRaise, textRight, top + Panel::line - Panel::nameRaise}, Panel::line, titleOpacity, false, true, -.16f, FolderStyle::nameFade);   // #138 board 2423-0: never « … »
                else if (r.id != renaming_) chrome_.Text(r.title, {textLeft, top - Panel::nameRaise, textRight, top + Panel::line - Panel::nameRaise}, Panel::line, titleOpacity, false, true, -.16f);
                chrome_.Text(r.detail, {textLeft, top + Panel::line, textRight, top + 2 * Panel::line}, Panel::detailText, Design::Text::muted, true, false, -.14f);
            }
            if (r.folder) {   // chevron: points right folded, down open
                const auto box = Caret(top); D2D1_MATRIX_3X2_F base; t->GetTransform(&base);
                if (!(shown && Actions(r) >= 1) || r.level == 0) { t->SetTransform(D2D1::Matrix3x2F::Rotation(-90.f * (1 - fold), {(box.left + box.right) / 2, (box.top + box.bottom) / 2}) * base); chrome_.Icon(L"caret", box, 16, query_.empty() ? 1.f : .4f); t->SetTransform(base); }
            }
            if (shown) {
                const int n = Actions(r);
                for (int s = 0; s < n; ++s) {
                    const int slot = n == 1 ? 0 : s; const int hit = row + 1 + s; const auto av = motion_.Visual(hit, now);
                    if (r.folder && s == 1) {   // #138 its palette (board 23DD-0): 24, #333333 on hover and while its picker is open, glyph 14
                        // Its glyph is the row's other icons' (owner, 2026-11-26: it was whiter than the « × » beside it): white at
                        // the icon bitmaps' 128 / 255, at rest and on hover, pressed like them; Paper's #E6E6E6 while its picker is open.
                        const bool open = picking_ == r.id; const auto box = Action(top, slot);
                        const auto st = Design::Resolve(Design::ButtonVariant::Ghost, {open ? 1.f : av.hover, av.press, false, focused && focus_ == hit});
                        if (st.fill) chrome_.Round(box, st.radius, st.surface); if (st.focus) chrome_.FocusRing(box, st.radius);
                        chrome_.PathGlyph(FolderStyle::PalettePath(), box, 14 * Motion::PressScale(av.press, motion_.ReducedMotion()), open ? Chrome::Rgb(0xE6E6E6) : D2D1::ColorF(1, 1, 1, Layout::rowIconAlpha));
                        continue;
                    }
                    chrome_.DrawButton(r.folder || s == 1 ? L"close" : L"plus", Action(top, slot), Design::ButtonVariant::Ghost, {av.hover, av.press, false, focused && focus_ == hit});
                }
            }
            if (live && focused && focus_ == row) chrome_.FocusRing({tile.left - 6, top - 6, Layout::width - Panel::padding + 6, top + Panel::tile + 6}, Design::Radius::control + 6);
        };
        // Under its fold's clip and opacity (History's rows while a section folds).
        auto folded = [&](const Place& pl, float top, const Row& r, int i) {
            if (pl.opacity <= .002f || top + Panel::tile < HistoryView::Layout::viewTop - 8 || top > h) return;
            const bool clipped = pl.clipTop > -1e5f, layered = pl.opacity < .998f;
            if (clipped) { const float ct = pl.clipTop - scroll, cb = pl.clipBottom - scroll; if (cb <= ct) return; t->PushAxisAlignedClip(D2D1::RectF(0, ct, Layout::width, cb), D2D1_ANTIALIAS_MODE_ALIASED); }
            if (layered) t->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), pl.opacity), nullptr);
            drawRow(r, i, top);
            if (layered) t->PopLayer();
            if (clipped) t->PopAxisAlignedClip();
        };
        for (int i = 0; i < static_cast<int>(rows_.size()); ++i) folded(PlaceOf(i), RowTop(i, scroll), rows_[i], i);
        for (const auto& ghost : shown_.ghosts) folded(ghost.second, ghost.second.top - scroll, ghost.first, -1);
        if (picking_ && shown_.pickerRow >= 0) PaintPicker(chrome_, shown_.picker, scroll, picker_, hintLines_, true, focused, now);   // #138: unfolded under its row
        if (leavingPicker_.id && shown_.leavingRow >= 0) PaintPicker(chrome_, shown_.leaving, scroll, leavingPicker_.model, leavingPicker_.hint, false, focused, now);
        if (dropRow_ >= 0 && dropRow_ < static_cast<int>(rows_.size())) {   // drop feedback (owner's drag): accent tint into a folder, line before/after
            const Row& r = rows_[dropRow_]; const float top = RowTop(dropRow_, scroll); const auto tile = Tile(r, top); const auto a = Design::Accent::Get();
            if (dropMark_ == BookmarkDrag::Mark::Into) chrome_.FillBox({tile.left - 6, top - 6, Layout::width - Panel::padding + 6, top + Panel::tile + 6}, Design::Radius::control + 6, D2D1::ColorF(a.r, a.g, a.b, .18f));
            else if (dropMark_ != BookmarkDrag::Mark::None) {
                const bool after = dropMark_ == BookmarkDrag::Mark::After; const float y = after ? top + Panel::pitch - (Panel::pitch - Panel::tile) / 2 : top - (Panel::pitch - Panel::tile) / 2;
                const float left = r.level == 0 ? Panel::padding + Layout::indent : (after && r.folder && r.open ? tile.left + Layout::indent : tile.left);
                chrome_.FillBox({left, y - 1, Layout::width - Panel::padding, y + 1}, 1, D2D1::ColorF(a.r, a.g, a.b, 1));
            }
        }
        t->PopAxisAlignedClip();
        const float px = t->GetSize().width / std::max(1.f, static_cast<float>(t->GetPixelSize().width)), edge = left_ ? t->GetSize().width - px : 0.f;   // #143: the page's side
        chrome_.Color(1, DownloadsUI::Popup::border); t->FillRectangle(D2D1::RectF(edge, 0, edge + px, h), chrome_.SolidBrush());
        t->SetTransform(D2D1::Matrix3x2F::Identity()); chrome_.KeyOut(LeadDip(), left_); if (!surface_) KeyCorners();
        if (t->EndDraw() == D2DERR_RECREATE_TARGET) chrome_.RecreateTarget();
    }
    // The window never moves while sliding (NativeUI::KeyedDrawer): a slide step is one present, the content drawn
    // `lead_` pixels right of its place and the strip it has not entered keyed out. The region rounds the corner shared
    // with the owner (empty while nothing has entered). Returns true when it painted.
    // Mode Focus (src/focus-mode.h): the column starts 4 DIP under the floating panel (DrawerLayout::liveTop), its right
    // edge on the panel's (liveRight) and its two top corners round (liveRadius): keyed out by Paint with the slide, laid
    // back antialiased by the corner windows (src/drawer-corners.h). A change of those moves the window and repaints it.
    bool ApplyGeometry(Motion::Time now, bool force = false) {
        if (!hwnd_) return false;
        namespace DL = Downloads::DrawerLayout;
        const RECT owner = OwnerClient(); const int column = OwnerPx(Layout::width), top = owner.top + OwnerPx(DL::liveTop), height = std::max(1, static_cast<int>(owner.bottom - OwnerPx(DL::liveBottom) - top));
        const int shown = static_cast<int>(std::lround(column * Motion::Clamp(slide_.Value(now))));
        // #143: on the tab panel's side (the side panel's right edge in its layouts, mirrored), the top bar's on the right.
        const bool left = DL::liveLeft; const int inset = left ? 0 : OwnerPx(DL::liveRight), dock = left ? OwnerPx(DL::liveDock) : 0;
        const RECT window = NativeUI::DockedDrawerRect(owner, column, top, height, left, dock, inset);
        const float radius = left ? 0.f : DL::liveRadius * GetDpiForWindow(owner_) / 96.f;   // the top bar's floating panel only
        const bool restyled = !EqualRect(&window, &cornerWindow_) || radius != corners_.Radius() || left != left_;
        if (!force && !restyled && shown == appliedVisible_ && EqualRect(&owner, &appliedOwner_)) return false;
        const bool moved = force || restyled || !EqualRect(&owner, &appliedOwner_), slid = shown != appliedVisible_;
        appliedVisible_ = shown; appliedOwner_ = owner; lead_ = column - shown; left_ = left; cornerWindow_ = window; corners_.SetRadius(radius);
        if (moved) SetWindowPos(hwnd_, nullptr, window.left, window.top, column, height, SWP_NOACTIVATE | SWP_NOZORDER);
        const int entered = shown > 0;
        if (force || moved || entered != appliedEntered_) { SetWindowRgn(hwnd_, NativeUI::DrawerRegion(entered, column, height, OwnerPx(20), IsZoomed(owner_) || !NativeUI::DrawerOnWindowCorner(left, dock, inset, DL::Side::roundAgainstPanel), left), FALSE); appliedEntered_ = entered; }   // Mode Focus / against the panel: off the window's corner, square
        if (lead_ > 0) corners_.HideLeading();   // it moves with the content: back at rest
        if (restyled && !force) Invalidate();    // the corners keyed out (or no longer) by the next paint
        if (force || !slid || shown == 0 || !IsWindowVisible(hwnd_)) { SyncCorners(); return false; }
        Paint(); ValidateRect(hwnd_, nullptr); SyncCorners();
        if (renaming_ && hooks_.relayout) hooks_.relayout();
        return true;
    }
    // Slide distance in DIP (how far the content is from its docked place while it enters or leaves).
    float LeadDip() const { return lead_ * 96.f / std::max(1.f, Dpi()); }
    // The content's offset in DIP: right of its place docked on the right, left of it docked on the left (#143).
    float OffsetDip() const { return NativeUI::DrawerSlideOffset(lead_, left_) * 96.f / std::max(1.f, Dpi()); }
    bool left_ = false;   // #143: docked on the left (the side panel's layouts), as last placed by ApplyGeometry
    // Mode Focus: the antialiased top corners as presented (src/drawer-corners.h): the trailing one whenever the column is
    // in, the leading one at rest only (it moves with the content while sliding). KeyCorners: Paint's part of them.
    // Docked on the left the radius is 0 (they belong to the top bar's floating panel): nothing shown, nothing keyed.
    DrawerCorners::Pair corners_; RECT cornerWindow_{};
    void SyncCorners() { if (!visible_ || appliedVisible_ <= 0 || !IsWindowVisible(hwnd_)) { corners_.Hide(); return; } int from = 0, to = 0; NativeUI::DrawerContentColumn(lead_, cornerWindow_.right - cornerWindow_.left, left_, from, to); const float c = Design::Surface::canvas; corners_.Place(hwnd_, cornerWindow_, from, to, c + (1 - c) * DownloadsUI::Popup::border, c, lead_ == 0); }
    void KeyCorners() { if (corners_.Radius() <= 0) return; int from = 0, to = 0; NativeUI::DrawerContentColumn(lead_, cornerWindow_.right - cornerWindow_.left, left_, from, to); HRGN cut = corners_.CutRegion(from, to); chrome_.KeyOutRegion(cut); DeleteObject(cut); }
    void Finish() { closing_ = false; visible_ = false; appliedVisible_ = -1; corners_.Hide(); ShowWindow(hwnd_, SW_HIDE); }
    // ---- UI Automation -----------------------------------------------------------------
    static constexpr long long SearchKey = 2, CloseKey = 1, ListKey = 3;
    // #138 The picker: its group and stops, keyed (2000 + stop + 1) << 32 | folder id (the group: stop -1).
    long long PickerKeyOf(int stop) const { return (static_cast<long long>(2001 + stop) << 32) | picking_; }
    long long Key(int hit) const { if (IsPickerHit(hit) && picking_) return PickerKeyOf(hit - PickerBase); if (hit == SearchHit) return SearchKey; if (hit == CloseHit) return CloseKey; if (hit == ClearHit) return 4; if (IsRowPart(hit) && HitIndex(hit) < static_cast<int>(rows_.size())) { const auto id = rows_[HitIndex(hit)].id; return (static_cast<long long>(1 + HitPart(hit)) << 32) | id; } return 0; }
    int HitOf(long long key) const {
        if (key == SearchKey) return SearchHit; if (key == CloseKey) return CloseHit; if (key == 4) return ClearHit;
        const int part = static_cast<int>(key >> 32) - 1; const auto id = static_cast<Bookmarks::Id>(key & 0xffffffff);
        if (part >= 2000) { const int stop = part - 2000; return picking_ && id == picking_ && stop >= 0 && stop < FolderStyle::Picker::count ? PickerBase + stop : 0; }
        for (int i = 0; i < static_cast<int>(rows_.size()); ++i) if (rows_[i].id == id) return RowHit(i) + std::max(0, part);
        return 0;
    }
    std::vector<Accessibility::Node> Nodes() const {
        std::vector<Accessibility::Node> nodes; if (!visible_ || closing_) return nodes;
        auto screen = [&](D2D1_RECT_F r) { RECT p{Px(r.left), Px(r.top), Px(r.right), Px(r.bottom)}; MapWindowPoints(hwnd_, nullptr, reinterpret_cast<POINT*>(&p), 2); return p; };
        auto R = [](Design::Box b) { return D2D1_RECT_F{b.left, b.top, b.right, b.bottom}; };
        Accessibility::Node close; close.key = CloseKey; close.name = TR(bookmarks_close); close.accelerator = TR(key_escape); close.automationId = L"BookmarksClose"; close.bounds = screen(R(Panel::Close())); nodes.push_back(close);
        Accessibility::Node search; search.key = SearchKey; search.role = Accessibility::Role::Edit; search.name = TR(bookmarks_search); search.value = query_; search.automationId = L"BookmarksSearch"; search.bounds = screen(R(HistoryView::Layout::Search())); nodes.push_back(search);
        Accessibility::Node list; list.key = ListKey; list.role = Accessibility::Role::List; list.name = TR(bookmarks_title); list.automationId = L"BookmarksList"; list.focusable = false; RECT w{}; GetWindowRect(hwnd_, &w); list.bounds = w; nodes.push_back(list);
        const float scroll = scroll_.Value(Motion::Now()), h = Height();
        for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
            const Row& r = rows_[i]; const float top = RowTop(i, scroll);
            Accessibility::Node n; n.key = Key(RowHit(i)); n.parent = ListKey; n.role = Accessibility::Role::ListItem; n.name = r.title; n.help = r.folder ? L"Dossier, " + r.detail : r.detail;
            n.automationId = L"Bookmark." + std::to_wstring(r.id); n.position = i + 1; n.count = static_cast<int>(rows_.size()); n.level = r.level + 1;
            n.selected = IsRowPart(focus_) && HitIndex(focus_) == i; if (r.folder && query_.empty()) n.expand = r.open ? 2 : 1;
            n.offscreen = top + Panel::tile < HistoryView::Layout::viewTop || top > h; n.bounds = screen({Panel::padding, top, Layout::width - Panel::padding, top + Panel::tile});
            nodes.push_back(n);
            if (r.folder && r.level > 0) {   // #138: its palette button
                Accessibility::Node p; p.key = Key(RowHit(i) + 2); p.parent = ListKey; p.role = Accessibility::Role::Button; p.name = TR(folder_customize); p.help = r.title;
                p.automationId = L"BookmarkCustomize." + std::to_wstring(r.id); p.expand = picking_ == r.id ? 2 : 1; const auto b = Action(top, 1); p.bounds = screen(b); p.offscreen = n.offscreen; nodes.push_back(p);
            }
            if (picking_ && i == pickerRow_) {   // #138: the picker as a group of buttons, the chosen ones selected
                namespace P = FolderStyle::Picker; const float ptop = PickerTop(scroll);
                Accessibility::Node g; g.key = PickerKeyOf(-1); g.parent = ListKey; g.role = Accessibility::Role::Group; g.name = TRF(folder_customize_named, r.title); g.help = TR(folder_picker_hint_keys);
                g.automationId = L"FolderPicker"; g.focusable = false; g.bounds = screen({pickerLeft, ptop, pickerRight, ptop + PickerHeight()}); nodes.push_back(g);
                for (int s = 0; s < P::count; ++s) {
                    const auto b = P::Stop(s, StopsLeft(), StopsTop(scroll), GridTop(scroll), P::drawerGrid); const bool swatch = s < P::swatches;
                    Accessibility::Node c; c.key = PickerKeyOf(s); c.parent = g.key; c.role = Accessibility::Role::Button; c.name = StopName(s);
                    c.help = swatch ? TR(folder_picker_colors) : TR(folder_picker_icons); c.selected = swatch ? s == picker_.color : s - P::swatches == picker_.icon;
                    c.automationId = swatch ? L"FolderPicker.Color." + FolderStyle::WideKey(FolderStyle::colors[s].key) : L"FolderPicker.Icon." + FolderStyle::WideKey(FolderStyle::icons[s - P::swatches].key);
                    c.position = swatch ? s + 1 : s - P::swatches + 1; c.count = swatch ? P::swatches : P::cells; c.bounds = screen({b.left, b.top, b.right, b.bottom}); nodes.push_back(c);
                }
            }
        }
        return nodes;
    }
    static LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
        auto* self = reinterpret_cast<Drawer*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (msg == WM_NCCREATE) { self = static_cast<Drawer*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams); SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self)); self->hwnd_ = h; }
        { LRESULT border = 0; if (NativeChrome::ResizeBorder::Claim(h, msg, w, l, border)) return border; }   // flush with the window's right edge and bottom: its resize border wins there (src/resize-border.h)
        return self ? self->Handle(h, msg, w, l) : DefWindowProcW(h, msg, w, l);
    }
    LRESULT Handle(HWND h, UINT msg, WPARAM w, LPARAM l) {
        const float s = 96.f / Dpi();
        switch (msg) {
        case WM_GETOBJECT: { LRESULT result; if (uia_.OnGetObject(h, w, l, result)) return result; break; }
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(h, &ps); Paint(); EndPaint(h, &ps); if (renaming_ && hooks_.relayout) hooks_.relayout(); return 0; }
        case WM_CTLCOLOREDIT: if (hooks_.editColor) { if (const LRESULT brush = hooks_.editColor(reinterpret_cast<HDC>(w), reinterpret_cast<HWND>(l))) return brush; } break;
        case WM_SIZE: chrome_.Resize(); Invalidate(); return 0;
        // Placed on a monitor at another DPI: WM_SIZE read the old DPI during the move; redraw at the new one.
        case WM_DPICHANGED: chrome_.Resize(); Invalidate(); return 0;
        case WM_MOUSEACTIVATE: return MA_ACTIVATE;
        case WM_ACTIVATE: if (LOWORD(w) == WA_INACTIVE && !holding_ && !stayForTest) { HWND to = reinterpret_cast<HWND>(l); if (!to || GetWindow(to, GW_OWNER) != owner_ || to == owner_) Hide(false, true); } return 0;
        case WM_SETFOCUS: case WM_KILLFOCUS: Invalidate(); return 0;
        case WM_SETCURSOR: if (LOWORD(l) == HTCLIENT) { POINT p; GetCursorPos(&p); ScreenToClient(h, &p); SetCursor(LoadCursor(nullptr, Hit(p.x * s, p.y * s) == SearchHit ? IDC_IBEAM : IDC_ARROW)); return TRUE; } break;
        case WM_MOUSEMOVE: {
            // A pressed row (not its action buttons, not a root label, not while renaming) dragged past the threshold.
            if ((w & MK_LBUTTON) && hooks_.dragStart && IsRowPart(pressed_) && HitPart(pressed_) == 0 && !renaming_) {
                const int i = HitIndex(pressed_); POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)}; ClientToScreen(h, &p);
                if (i < static_cast<int>(rows_.size()) && rows_[i].level > 0 && (std::abs(p.x - pressAt_.x) > GetSystemMetrics(SM_CXDRAG) || std::abs(p.y - pressAt_.y) > GetSystemMetrics(SM_CYDRAG))) {
                    const Bookmarks::Id id = rows_[i].id; if (GetCapture() == h) ReleaseCapture(); ClosePicker(false); Interact(0, 0); hooks_.dragStart(id, p); return 0;
                }
            }
            if (!tracking_) { TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, h, 0}; TrackMouseEvent(&t); tracking_ = true; } const int hit = Hit(GET_X_LPARAM(l) * s, GET_Y_LPARAM(l) * s); if (hit != hover_) Interact(hit, pressed_); return 0; }
        case WM_MOUSELEAVE: tracking_ = false; Interact(0, 0); return 0;
        case WM_LBUTTONDOWN: { if (renaming_) SetFocus(h); /* a press elsewhere ends the in-place rename (blur commits) */ keyboard_ = false; pressAt_ = {GET_X_LPARAM(l), GET_Y_LPARAM(l)}; ClientToScreen(h, &pressAt_); const int hit = Hit(GET_X_LPARAM(l) * s, GET_Y_LPARAM(l) * s); if (hit == SearchHit) focus_ = SearchHit; if (hit) { SetCapture(h); Interact(hit, hit); } return 0; }
        case WM_LBUTTONUP: { const int hit = Hit(GET_X_LPARAM(l) * s, GET_Y_LPARAM(l) * s), was = pressed_; if (GetCapture() == h) ReleaseCapture(); Interact(hit, 0); if (was && was == hit) { if (IsRowPart(hit)) focus_ = RowHit(HitIndex(hit)); Activate(hit, false, (w & (MK_CONTROL | MK_SHIFT)) != 0); } return 0; }
        case WM_MBUTTONUP: { const int hit = Hit(GET_X_LPARAM(l) * s, GET_Y_LPARAM(l) * s); if (IsRowPart(hit) && HitPart(hit) == 0 && !rows_[HitIndex(hit)].folder && hooks_.open) hooks_.open(rows_[HitIndex(hit)].url, true); return 0; }
        case WM_RBUTTONDOWN: if (renaming_) SetFocus(h); return 0;
        case WM_RBUTTONUP: { const int hit = Hit(GET_X_LPARAM(l) * s, GET_Y_LPARAM(l) * s); if (IsRowPart(hit) && hooks_.context) { const int i = HitIndex(hit); if (rows_[i].level == 0) return 0; focus_ = RowHit(i); POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)}; ClientToScreen(h, &p); hooks_.context(rows_[i].id, p, false); } return 0; }
        case WM_MOUSEWHEEL: { auto now = Motion::Now(); scroll_.Set(std::clamp(scroll_.Target() - GET_WHEEL_DELTA_WPARAM(w) / 120.f * Panel::pitch * 1.5f, 0.f, MaxScroll()), now, Motion::Milliseconds(0), Reduced() ? Motion::Milliseconds(0) : DrawerMotion::scroll); if (hooks_.schedule) hooks_.schedule(now); return 0; }
        case WM_KEYDOWN: case WM_SYSKEYDOWN: if (msg == WM_SYSKEYDOWN && w != VK_UP && w != VK_DOWN && w != VK_F10) break; KeyDown(w); return 0;
        case WM_CHAR: Char(static_cast<wchar_t>(w)); return 0;
        case WM_APP + 1: { const int hit = HitOf(static_cast<long long>(l)); if (!hit) return 0; if (w == 1) Activate(hit, true); else if (w == 2 || w == 3) { if (IsRowPart(hit)) Toggle(HitIndex(hit), w == 2 ? 1 : 0); } else if (w == 4) { keyboard_ = true; SetFocusHit(hit); } return 0; }
        }
        return DefWindowProcW(h, msg, w, l);
    }
public:
    bool holding_ = false; // a menu or the popover opened from the drawer: deactivation keeps it open
    bool stayForTest = false; // QA only (--qa-drawer-stays, dev builds): an app that is not in the foreground keeps its drawer
    ULONGLONG hiddenAt = 0;
    ~Drawer() { Dispose(); }
    void Dispose() {
        // The window may outlive this object (a scope's end, the owner destroying it later): its messages
        // then go to DefWindowProc, never to freed memory.
        if (hwnd_) SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        tip_.Dispose(); uia_.Detach(); chrome_.Dispose(); hwnd_ = nullptr; visible_ = false;
    }
    bool Create(HINSTANCE instance, HWND owner, const std::wstring& root, const Bookmarks::Store* store, Hooks hooks) {
        owner_ = owner; store_ = store; hooks_ = std::move(hooks); motion_.EnablePolish(); chrome_.SetMotion(&motion_); chrome_.textCacheLimit = 1024;
        WNDCLASSW wc{}; wc.lpfnWndProc = Proc; wc.hInstance = instance; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = L"LisiereBookmarksDrawer";
        RegisterClassW(&wc);
        CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, TR(bookmarks_title), WS_POPUP | WS_CLIPCHILDREN, 0, 0, Px(Layout::width), Px(400), owner, nullptr, instance, this);
        if (!hwnd_) return false;
        NativeUI::ConfigureShadowlessPopup(hwnd_); // DWMWCP_DONOTROUND, no shadow: the region shapes it
        NativeUI::KeyedDrawer(hwnd_);               // the slide's not-yet-entered strip is keyed out
        Accessibility::Host host; host.window = hwnd_;
        host.nodes = [this] { return Nodes(); };
        host.focused = [this]() -> long long { return GetFocus() == hwnd_ ? Key(IsRowPart(focus_) ? focus_ : focus_) : 0; };
        host.invoke = [this](long long key) { PostMessageW(hwnd_, WM_APP + 1, 1, static_cast<LPARAM>(key)); };
        host.select = [this](long long key) { PostMessageW(hwnd_, WM_APP + 1, 4, static_cast<LPARAM>(key)); };
        host.focus = [this](long long key) { PostMessageW(hwnd_, WM_APP + 1, 4, static_cast<LPARAM>(key)); };
        host.expand = [this](long long key, bool open) { PostMessageW(hwnd_, WM_APP + 1, open ? 2 : 3, static_cast<LPARAM>(key)); };
        host.setValue = [this](long long key, const std::wstring& value) { if (key == SearchKey) { focus_ = SearchHit; SetQuery(value.substr(0, 256)); } };
        // The in-place rename EDIT on a row (a child HWND): named like the popover's field.
        host.label = [this](HWND child, Accessibility::Node& node) { if (!child || !renaming_ || GetParent(child) != hwnd_ || child == hwnd_) return false; node.name = TR(bookmark_field_name); node.automationId = L"BookmarkRename" /* i18n-exempt: UIA id */; return true; };
        uia_.Attach(std::move(host));
        const bool ok = SUCCEEDED(chrome_.Init(hwnd_, root));
        tip_.Create(instance, hwnd_, root);   // after the window's own procedure: the tip reads the hover it settled
        return ok;
    }
    HWND Window() const { return hwnd_; }
    UINT RenderDpiForTest() const { return chrome_.dpi; }   // the DPI the drawer is drawn at (tests/ui/address_popup_dpi_test.cpp)
    bool Visible() const { return visible_; }
    bool Open() const { return visible_ && !closing_; }
    bool Closing() const { return closing_; }
    const std::vector<Row>& Rows() const { return rows_; }
    const std::wstring& Query() const { return query_; }
    int Focus() const { return focus_; }
    void Invalidate() { if (hwnd_ && visible_) InvalidateRect(hwnd_, nullptr, FALSE); }
    void SetReducedMotion(bool reduced) { motion_.SetReducedMotion(reduced); if (reduced) SettleFolds(); Invalidate(); }
    void Show(bool keyboard) {
        if (!hwnd_) return;
        motion_.SetReducedMotion(Motion::PreferredReducedMotion()); auto now = Motion::Now();
        if (!visible_) { slide_.Snap(0); scroll_.Snap(0); query_.clear(); motion_.ClearInteractions(); hover_ = pressed_ = 0; appliedVisible_ = -1; appliedOwner_ = {}; picking_ = 0; pickerRow_ = -1; folds_.clear(); leavingPicker_ = {}; pickerOpen_.Snap(0); }
        Rebuild(); focus_ = SearchHit; keyboard_ = keyboard;
        slide_.Set(1, now, Motion::Milliseconds(0), Reduced() ? Motion::Milliseconds(0) : DrawerMotion::enter, DrawerMotion::enterSpring);
        closing_ = false; visible_ = true; ApplyGeometry(now, true);
        SetWindowPos(hwnd_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        Paint(); ValidateRect(hwnd_, nullptr); SyncCorners(); SetForegroundWindow(hwnd_); SetFocus(hwnd_);
        if (uia_.Listening()) { uia_.ChildrenChanged(ListKey); uia_.Raise(SearchKey, UIA_AutomationFocusChangedEventId); }
        std::size_t links = 0; if (store_) links = store_->CountLinks(Bookmarks::BarRoot) + store_->CountLinks(Bookmarks::OtherRoot);
        if (hooks_.announce) hooks_.announce(links ? TRP(bookmarks_announce_count, links) : std::wstring(TR(bookmarks_announce_none)));
        if (hooks_.schedule) hooks_.schedule(now);
    }
    void Hide(bool keyboard, bool animate) {
        if (!visible_ || closing_) { if (visible_ && !animate) Finish(); return; }
        hiddenAt = GetTickCount64(); if (GetCapture() == hwnd_) ReleaseCapture(); motion_.ClearInteractions(); hover_ = pressed_ = 0;
        if (picking_) { picking_ = 0; pickerRow_ = -1; pickerOpen_.Snap(0); if (hooks_.customizing) hooks_.customizing(0); }
        leavingPicker_ = {}; Present(Motion::Now());
        auto now = Motion::Now(); closing_ = true;
        slide_.Set(0, now, Motion::Milliseconds(0), animate && !Reduced() ? DrawerMotion::exit : Motion::Milliseconds(0), DrawerMotion::exitSpring);
        if (!slide_.Moving(now)) Finish();
        if (hooks_.closed) hooks_.closed(keyboard);
        if (visible_ && hooks_.schedule) hooks_.schedule(now);
    }
    void Reposition() { if (visible_) ApplyGeometry(Motion::Now()); }   // Mode Focus: a new live top / right / radius counts as a move (ApplyGeometry)
    // The store changed (add, remove, move, rename, undo).
    // In-place rename: the title box of the (non-root) row `id`, in drawer client pixels, when the whole
    // title line is inside the list's visible area; false otherwise (folded away, filtered, scrolled out).
    bool TitleBox(Bookmarks::Id id, RECT& box) const {
        if (!hwnd_ || !visible_) return false;
        const float scroll = scroll_.Value(Motion::Now()), h = Height();
        for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
            const Row& r = rows_[i]; if (r.id != id) continue; if (r.level == 0) return false;
            const float top = RowTop(i, scroll), lineTop = top - Panel::nameRaise, lineBottom = top + Panel::line - Panel::nameRaise;
            if (lineTop < HistoryView::Layout::viewTop || lineBottom > h) return false;
            const Place& pl = PlaceOf(i); if (pl.opacity < .998f || lineTop + scroll < pl.clipTop || lineBottom + scroll > pl.clipBottom) return false;   // still folding
            const float left = Tile(r, top).right + Design::Space::md, right = Action(top, Actions(r) == 2 ? 0 : (r.folder ? 0 : 1)).left - 6;
            if (right <= left + 8) return false;
            box = {Px(left), Px(lineTop), Px(right), Px(lineBottom)};
            return true;
        }
        return false;
    }
    void SetRenaming(Bookmarks::Id id) { if (renaming_ == id) return; renaming_ = id; Invalidate(); }
    Bookmarks::Id Renaming() const { return renaming_; }
    void Changed() { if (!hwnd_ || !visible_) return; Rebuild(); scroll_.Snap(std::clamp(scroll_.Target(), 0.f, MaxScroll())); Invalidate(); if (uia_.Listening()) uia_.ChildrenChanged(ListKey); }
    // Keeps a row focused (after a move or an edit).
    // ---- Drop target for the owner's drag controller (src/bookmark-drag.h) ----------------------------------------
    // The place under `screen` for `dragged`, or invalid (outside the list, a search is active: no tree order there).
    // Near the list's top/bottom edge it scrolls a step per pointer move (no timer at rest).
    BookmarkDrag::ListDrop DropAt(POINT screen, Bookmarks::Id dragged) {
        BookmarkDrag::ListDrop none; if (!hwnd_ || !visible_ || !store_ || !query_.empty()) return none;
        RECT wr{}; GetWindowRect(hwnd_, &wr); if (!PtInRect(&wr, screen)) return none;
        POINT p = screen; ScreenToClient(hwnd_, &p); const float k = 96.f / Dpi(), x = p.x * k, y = p.y * k; (void)x;
        if (y < HistoryView::Layout::viewTop) return none;
        const auto now = Motion::Now(); const float h = Height();
        if (y < HistoryView::Layout::viewTop + 24 || y > h - 24) {
            const float step = y < HistoryView::Layout::viewTop + 24 ? -Panel::pitch / 2 : Panel::pitch / 2;
            const float to = std::clamp(scroll_.Target() + step, 0.f, MaxScroll()); if (to != scroll_.Target()) { scroll_.Snap(to); Invalidate(); }
        }
        const float scroll = scroll_.Value(now);
        std::vector<BookmarkDrag::Row> rows; rows.reserve(rows_.size());
        for (const Row& r : rows_) rows.push_back({r.id, r.level, r.folder, r.open});
        for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
            const float top = RowTop(i, scroll) - (Panel::pitch - Panel::tile) / 2;
            if (y >= top && y < top + Panel::pitch) return BookmarkDrag::ListTarget(*store_, dragged, rows, i, (y - top) / Panel::pitch);
        }
        if (!rows_.empty() && y >= RowTop(static_cast<int>(rows_.size()) - 1, scroll)) {   // below the last row: end of the last root shown
            const Bookmarks::Id root = store_->Find(Bookmarks::OtherRoot)->children.empty() ? Bookmarks::BarRoot : Bookmarks::OtherRoot;
            BookmarkDrag::ListDrop r; if (BookmarkDrag::Accepts(*store_, dragged, root)) { r.drop = {root, Bookmarks::End, true}; r.row = static_cast<int>(rows_.size()) - 1; r.mark = BookmarkDrag::Mark::After; } return r;
        }
        return none;
    }
    void SetDropMarker(int row, BookmarkDrag::Mark mark) { if (row == dropRow_ && mark == dropMark_) return; dropRow_ = row; dropMark_ = mark; Invalidate(); }
    void FocusBookmark(Bookmarks::Id id) { for (int i = 0; i < static_cast<int>(rows_.size()); ++i) if (rows_[i].id == id) { keyboard_ = true; SetFocusHit(RowHit(i)); return; } }
    // #138 « Personnaliser… » from a drawer row's menu: unfolds that folder's picker. False when its row is not shown.
    bool CustomizeFolder(Bookmarks::Id id, bool keyboard) {
        if (!visible_ || closing_ || !query_.empty()) return false;
        for (int i = 0; i < static_cast<int>(rows_.size()); ++i) if (rows_[i].id == id && rows_[i].folder && rows_[i].level > 0) { if (picking_ != id) { ClosePicker(false); OpenPicker(i, keyboard); } else if (keyboard) { picker_.FocusChosen(); SetFocusHit(PickerBase + picker_.focus); } return true; }
        return false;
    }
    Bookmarks::Id Picking() const { return picking_; }
    const FolderStyle::Picker::Model& PickerForTest() const { return picker_; }
    const std::vector<std::wstring>& PickerHintForTest() const { return hintLines_; }
    void HoverForTest(int hit) { Interact(hit, 0); }
    void ActivateForTest(int hit, bool keyboard) { Activate(hit, keyboard); }
    float RowTopForTest(int i) { Present(Motion::Now()); return RowTop(i, scroll_.Value(Motion::Now())); }   // as shown now
    float PickerTopForTest() { Present(Motion::Now()); return pickerRow_ >= 0 ? PickerTop(scroll_.Value(Motion::Now())) : -1; }
    bool FoldingForTest() const { return Folding(Motion::Now()); }
    std::size_t GhostsForTest() { Present(Motion::Now()); return shown_.ghosts.size(); }
    float ContentBottomForTest(bool settled) { Present(Motion::Now()); return (settled ? settled_ : shown_).bottom; }
    void SettleForTest() { SettleFolds(); }
    void ScrollForTest(float to) { scroll_.Snap(std::clamp(to, 0.f, MaxScroll())); Invalidate(); }
    // Windowless use (fixtures): the rows built as if it had opened, the window never shown.
    void OpenForTest() { visible_ = true; closing_ = false; Rebuild(); focus_ = SearchHit; }
    void FocusForTest(int hit, bool keyboard) { keyboard_ = keyboard; focus_ = hit; if (IsPickerHit(hit)) picker_.focus = hit - PickerBase; }
    // The drawer as it paints now, offscreen at `dpi`, `height` DIP high, to `png` (`focused`: as if it held the keyboard).
    bool RenderForTest(const std::wstring& root, const wchar_t* png, UINT dpi, float height, bool focused) {
        Chrome off; if (FAILED(off.InitOffscreen(root, dpi, Layout::width, height))) return false;
        off.SetMotion(&motion_); off.textCacheLimit = 1024; surface_ = &off; testHeight_ = height; testFocused_ = focused ? 1 : 0;
        const int keepLead = lead_; lead_ = 0; Paint(); lead_ = keepLead;
        surface_ = nullptr; testHeight_ = 0; testFocused_ = -1;
        const bool ok = SUCCEEDED(off.SavePng(png)); off.Dispose(); return ok;
    }
    Motion::Wake NextWake(Motion::Time now) const {
        if (!visible_) return {};
        const bool moving = slide_.Moving(now) || scroll_.Moving(now) || Folding(now);
        return Motion::Earlier(motion_.NextWake(now), moving ? Motion::Frame() : Motion::Wake{});
    }
    void Frame(Motion::Time now) {
        if (!visible_) return;
        const bool slid = ApplyGeometry(now);
        if (closing_ && !slide_.Moving(now)) { Finish(); return; }
        if (NextWake(now).delay || painted_) Invalidate();
        if (slid) ValidateRect(hwnd_, nullptr);   // a slide step: already presented with its region
        painted_ = NextWake(now).delay.has_value();
    }
    bool painted_ = false;
    // Test hooks (smoke run and fixtures).
    void TypeForTest(const std::wstring& text) { for (wchar_t c : text) Char(c); }
    void KeyForTest(WPARAM key) { KeyDown(key); }
    void PaintForTest() { Paint(); }
    std::vector<Accessibility::Node> AccessibleNodesForTest() const { return Nodes(); }
};
} // namespace BookmarksUI
} // namespace NativeChrome
