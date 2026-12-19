#pragma once
// Native "Réglages" drawer, painted with Direct2D through its own Chrome
// instance (shared fonts, icons, helpers). Layout from the Paper page
// "Réglages v4": a short root (search, the two most used settings, four
// categories with a summary of their state) and one sub-view per category. It docks to the window's right edge
// under the toolbar like the download history drawer, but always arrives with
// a slide and leaves the same way. Layout from the Paper frames "Réglages —
// panneau v2", "Autorisations des sites (sous-vue)" and "Autorisations ›
// meet.google.com".
//
// Motion (Apple / Emil): every lane retargets from the value on screen, so a
// toggle flicked twice or a drawer reopened mid-exit never jumps.
//  - Drawer: critically damped springs, exit snappier than enter.
//  - Engine choice: the selection plate and its check glide to the new row.
//  - Switches: the knob slides on a short spring and stretches while pressed.
//  - "Voir plus…": the extra engines unfold like a download section.
//  - Sub-views (Autorisations › site) push in from the right; the view below
//    slides 30% the other way and dims (iOS navigation), and pops back the same way.
//  - Value rows open the native menu as their list of choices (described
//    options for anti-tracking, sleeping tabs and site permissions).
//  - Address fields (custom search engine, custom home page) unfold under the
//    choice that needs them; editing happens in a native EDIT laid over the field.
// Reduced motion keeps every state change and drops the travel.
#include <windowsx.h>
#include <dwmapi.h>
#include "drawer-corners.h"   // Mode Focus: the docked drawer's antialiased top corners
#include "resize-border.h"     // the window's resize border wins over the drawer on the window's edges
#include <commctrl.h>
#include <array>
#include <ctime>
#include <map>
#include <functional>
#include <vector>
#include "chrome.h"
#include "downloads.h"
#include "settings.h"
#include "context-menu.h"
#include "native-ui.h"
#include "tooltip.h"
#include "modal.h"
#include "accessibility.h"
#include "svg-path.h"
#include "annotation-settings.h"
#include "profile-editor.h"
#include "tabs-position-icon.h"
#include "i18n.h"
#include "ui-language.h"
#include "onboarding-flow.h"   // the halftone loop (LoopPhase, HalftoneLoopSeconds, ShaderLoops)
#include "shader-layer.h"     // the onboarding's halftone logo shader, drawn by the « navigateur par défaut » card

namespace NativeChrome {
namespace SettingsUI {
using Downloads::Lane; using Downloads::Spring; using Downloads::Easing; using Downloads::Settle;
using BrowserSettings::Engine;

// ---- Hit identifiers ----------------------------------------------------------
enum Hit : int {
    None = 0, Close = 1, Back = 2, EngineBase = 10, More = 20,
    RestoreTabs = 30, Folder = 31, AskWhere = 32, ReduceMotion = 33, Suggestions = 34, Passwords = 35, Autofill = 36, ClearOnExit = 37,
    ClearData = 40, CheckUpdates = 41, ResetAll = 42, ResetSite = 43, ManagePasswords = 44, ImportData = 46,
    // The « navigateur par défaut » card at the bottom of the root (Paper « 01 · Réglages — racine »): « Plus tard » hides it
    // for 30 days, « Browser par défaut » opens Windows' Default apps page on Browser.
    DefaultLater = 47, DefaultMake = 48,
    AboutVersion = 49,   // the footer's version line: opens « À propos de Browser » (Paper « À propos : point d'entrée » A)
    Tracking = 50, Sleep = 51, Zoom = 52, Permissions = 53, HomePageHit = 54, TabPositionHit = 55, AutoplayHit = 56, BookmarksBarHit = 57,
    ConfirmClose = 38, CloseWithLastTab = 39, AdBlock = 60, HttpsOnly = 61, ThirdPartyCookies = 62, MemorySaver = 63, MuteBackground = 64, GrayscaleText = 65,
    CustomSearchField = 70, HomepageField = 71, SearchField = 72, SearchDismiss = 73,
    CatEngine = 80, CatTabs = 81, CatPrivacy = 82, CatDownloads = 83, CatDisplay = 84,
    CatProfiles = 85, ProfileDelete = 86, ProfileEditorHit = 87, ProfileClearData = 88, ProfileRowBase = 700,   // Réglages › Profils (Paper p-I-0 P02)
    CatAnnotations = 89,   // « Annotations » (85..88 are Profils)
    LanguageHit = 66,      // « Langue » (root, under Profils): browser-wide interface language, applied at next start
    FocusModeHit = 68,     // Affichage › « Mode Focus » (src/focus-mode.h), right after « Réduire les animations »
    // « Annotations »: clear all (lot R: the history rows — retention, folder — went with the annotation history).
    AnnotationClear = 45,
    // « Agents » (« Ton agent », Paper « Réglages › Agents »): the root row, one button per chat agent, the advanced
    // « Connecter un agent externe » (the MCP « Connecter un agent » window), the failed install's « Installer moi-même ↗ ».
    AgentBase = 90, ExternalAgents = 92, CatAgents = 93, ManualBase = 94,
    // « Position des onglets » (#127): one hit per segment (En haut, Panneau latéral, Panneau compact): 96..98 — 93..95
    // are « Ton agent »'s CatAgents and ManualBase (+ 2 agents); 58, 59, 67 stay free (lot R removed those rows).
    TabsLayoutBase = 96,
    SiteBase = 100, PermissionBase = 400, ResultBase = 600,
    // QC Réglages 3: Confidentialité › « Adresses e‑mail » (its row 58, its « Tout retirer » 59), one hit per e-mail and one
    // per ✕ (Forms::Store::Limit = 500 each).
    EmailsHit = 58, EmailsResetAll = 59, EmailBase = 1000, EmailRemoveBase = 1600,
    EmailsStartEmpty = 67, EmailsTroubleTip = 69,   // QC Réglages 3 (Designer 17/12): the unusable file's button, its sentence's tooltip
    // The root footer's layout switch (Val's « Atelier », « 01 · Réglages — racine »): Classique, Panneau latéral,
    // Compact, 500..502 (the same setting as « Position des onglets » above, one source of truth).
    LayoutSwitchBase = 500,
    // Réglages › Annotations · B (Paper « Réglages › Annotations · B (maquette prête) », 27IH-0): « S'ouvre en » (800
    // Commentaire, 801 Panneau: one radio group), « Revoir le tutoriel », « Pour un nouveau site » (agent, model · effort,
    // permissions), « Garder les annotations terminées », « Ce qui est envoyé à l'agent » (its read-only page).
    OpensBase = 800, TutorialHit = 802, NewSiteAgent = 803, NewSiteModel = 804, NewSitePermissions = 805, RetentionHit = 806, SentHit = 807,
};
inline constexpr bool IsOpens(int hit) { return hit == OpensBase || hit == OpensBase + 1; }
inline constexpr int AgentHit(AnnotationSettings::ChatApp a) { return AgentBase + static_cast<int>(a); }
inline constexpr bool IsAgent(int hit) { return hit >= AgentBase && hit < AgentBase + AnnotationSettings::ChatAppCount; }
inline constexpr int ManualHit(AnnotationSettings::ChatApp a) { return ManualBase + static_cast<int>(a); }
inline constexpr int ReasonTipBase = 9000;   // QC chat 5: the tooltip of a failed agent's reason (a tooltip id, never a hit)
inline constexpr bool IsManual(int hit) { return hit >= ManualBase && hit < ManualBase + AnnotationSettings::ChatAppCount; }
inline bool IsField(int hit) { return hit == CustomSearchField || hit == HomepageField || hit == SearchField; }
inline bool IsResult(int hit) { return hit >= ResultBase && hit < ResultBase + 32; }
inline int EngineHit(int index) { return EngineBase + index; }
inline bool IsEngine(int hit) { return hit >= EngineBase && hit < EngineBase + BrowserSettings::EngineCount; }
inline bool IsSite(int hit) { return hit >= SiteBase && hit < PermissionBase; }
inline bool IsEmail(int hit) { return hit >= EmailBase && hit < EmailBase + 500; }
inline bool IsEmailRemove(int hit) { return hit >= EmailRemoveBase && hit < EmailRemoveBase + 500; }
inline bool IsPermission(int hit) { return hit >= PermissionBase && hit < PermissionBase + 100; }
inline bool IsProfileRow(int hit) { return hit >= ProfileRowBase && hit < ProfileRowBase + 64; }
inline constexpr bool IsLayoutSwitch(int hit) { return hit >= LayoutSwitchBase && hit < LayoutSwitchBase + BrowserSettings::TabsPositionCount; }
inline constexpr bool IsTabsLayout(int hit) { return hit >= TabsLayoutBase && hit < TabsLayoutBase + BrowserSettings::TabsPositionCount; }
constexpr int SwitchHits[] = {RestoreTabs, AskWhere, ReduceMotion, Suggestions, Passwords, Autofill, ClearOnExit,
                              ConfirmClose, CloseWithLastTab, AdBlock, HttpsOnly, ThirdPartyCookies, MemorySaver, MuteBackground,
                              GrayscaleText, FocusModeHit};
constexpr int SwitchCount = 16;
static_assert(sizeof(SwitchHits) / sizeof(SwitchHits[0]) == SwitchCount, "one animated switch per entry");
inline int SwitchIndex(int hit) { for (int i = 0; i < SwitchCount; ++i) if (SwitchHits[i] == hit) return i; return -1; }

// ---- Geometry (DIP, panel-local; x = 0 is the drawer's leading edge) -----------
namespace Layout {
using Design::Box;
inline constexpr float width = 332, top = Downloads::DrawerLayout::top;                          // under the toolbar
inline constexpr float inset = 12, rowLeft = inset, rowRight = width - inset;                    // rows: 12..320
inline constexpr float textLeft = rowLeft + 8;                                                    // 20: labels, names
inline constexpr float slotRight = rowRight - 4, slot = Design::Size::compact;                   // trailing 24 DIP slot: ..316
inline constexpr float iconLeft = textLeft, iconSize = Design::Size::icon;                        // favicon / caret: 20..36
inline constexpr float nameLeft = iconLeft + iconSize + Design::Space::md;                        // 44
inline constexpr float padTop = 16, headerHeight = 24, padBottom = 16, groupGap = 32;
inline constexpr float viewTop = padTop + headerHeight + groupGap;                                 // 72: content scrolls under the header
inline constexpr float label = 24, rowGap = 6, row = 32, pitch = row + rowGap;                    // label: 20 + 4 below
inline constexpr float folderRow = 54, twoLinePad = 8, descriptionLine = 18, siteRow = 54;
inline constexpr float emailRow = 36, emailRemove = 24, emailRemoveGlyph = 12;   // QC Réglages 3: « Adresses e‑mail » rows, their ✕
inline constexpr Box EmailRemoveBox(float y) { return {rowRight - 6 - emailRemove, y + (emailRow - emailRemove) / 2, rowRight - 6, y + (emailRow + emailRemove) / 2}; }
// Address field: a 32 DIP field, 6 DIP, one 18 DIP hint line.
inline constexpr float field = 32, fieldHint = 6, fieldRow = field + fieldHint + descriptionLine;
inline constexpr float TwoLine(size_t lines) { return 2 * twoLinePad + 20 + 2 + lines * descriptionLine; }
// « Position des onglets » (Paper « Réglages › Onglets · 3 icônes (validée) » 1XOS-0): padding 6, label 16/20, 2, the
// description 14/18, 10, then the segmented control (1XOW-0): white 4 %, radius 8, padding 2, gap 2, segments 60 high,
// radius 6 (active white 12 %), icon 20 over its short name 13/16 (gap 6; active Medium white, else Regular 70 %).
inline constexpr float segPad = 2, segGap = 2, segHeight = 60, segRadius = 8, segInner = 6, segIcon = 20, segIconGap = 6, segLabel = 16, segFont = 13;
inline constexpr float SegmentedRow(size_t lines) { return 6 + 20 + 2 + lines * descriptionLine + 10 + 2 * segPad + segHeight + 6; }
// Footer of every settings view: hairline, 12, version (24), 16.
inline constexpr float footer = 1 + 12 + slot + padBottom;                                        // 53
// Version line (Val's « Atelier » boards 26YE-0 / 271F-0 / 274F-0 / 26V2-0, « 01 · Réglages — racine »): the « BETA »
// chip (10/10 Medium, tracking 0.02em, white 50 %, on a white 4 % plate, radius 4, padding 2 / 4), 6, then the version.
inline constexpr float betaFont = 10, betaTracking = .2f, betaPadX = 4, betaPadY = 2, betaLine = 10, betaRadius = 4, betaGap = 6;
inline constexpr float betaHeight = betaLine + 2 * betaPadY;                                       // 14
// Layout switch (same boards; the root view only): between the footer's hairline and the version line. Hairline, 12
// (4 + the 16 DIP hover label + 2 while a label shows), the control's 2 DIP top margin, the control (white 4 %, radius 8,
// padding 2, gap 2; three segments 28 high, radius 6: selected white 12 %, hovered white 4 %; the tabs-position icons at
// 16), its 4 DIP bottom margin, 6, the version line. The control keeps 4 DIP from the column on both sides (16..316).
// Hover label: 12/16 Regular, tracking -0.01em, white 50 %, centred in a 109 DIP box at the column's start (Classique),
// across the column (Panneau latéral) or at its end (Compact).
inline constexpr float switchMarginTop = 2, switchMarginSide = 4, switchMarginBottom = 4, switchRowGap = 6;
inline constexpr float switchPad = 2, switchGap = 2, switchSeg = 28, switchRadius = 8, switchSegRadius = 6, switchIcon = 16;
inline constexpr float switchControl = 2 * switchPad + switchSeg;                                                  // 32
inline constexpr float switchBlock = switchMarginTop + switchControl + switchMarginBottom + switchRowGap;          // 44: what the footer grows by
inline constexpr float switchLabel = 16, switchLabelGap = 2, switchLabelBox = 109, switchLabelFont = 12, switchLabelTracking = -.12f;
inline constexpr float switchLabelGrow = 4 + switchLabel + switchLabelGap - 12;                                   // 10: the hairline rises while a label shows
// `versionTop`: top of the version's 24 DIP slot.
inline constexpr Box SwitchControl(float versionTop) {
    return {rowLeft + switchMarginSide, versionTop - switchRowGap - switchMarginBottom - switchControl, rowRight - switchMarginSide, versionTop - switchRowGap - switchMarginBottom};
}
inline constexpr Box SwitchSegment(float versionTop, int k) {
    const Box c = SwitchControl(versionTop); const float w = (c.right - c.left - 2 * switchPad - 2 * switchGap) / 3, x = c.left + switchPad + k * (w + switchGap);
    return {x, c.top + switchPad, x + w, c.top + switchPad + switchSeg};
}
// The label's centre line (x) and its 16 DIP line (y).
inline constexpr float SwitchLabelCentre(int k) { return k == 0 ? rowLeft + switchLabelBox / 2 : k == 1 ? (rowLeft + rowRight) / 2 : rowRight - switchLabelBox / 2; }
inline constexpr float SwitchLabelTop(float versionTop) { return SwitchControl(versionTop).top - switchMarginTop - switchLabelGap - switchLabel; }
static_assert(switchBlock == 44 && switchLabelGrow == 10, "Paper 26YE-0: the switch adds 2 + 32 + 4 + 6; a label lifts the hairline by 10");
static_assert(SwitchControl(0).left == 16 && SwitchControl(0).right == 316 && SwitchControl(0).bottom == -10, "Paper 270P-0: 4 DIP inside the column, 4 + 6 above the version");
// « Navigateur par défaut » card (Paper 1DQM-0, above the version, under the footer's hairline and its 12 DIP): the
// halftone area (110 high, top corners 22, the shader node 308 x 159 at 0.2 / -3 over a #1D1D1D -> #121212 gradient,
// then a #171717 radial veil 81 high at 33.2), the question 2 px up into it (14/20 Medium, centred, balanced, #FFFFFFE6),
// 10, the two buttons (32 high, 12 padding, 10 apart, radius 6), 12, a white 4 % hairline (the footer's); 12 more to the version.
inline constexpr float cardArt = 110, cardRadius = 22, cardShaderW = 308, cardShaderH = 159, cardShaderX = .2f, cardShaderY = -3;
inline constexpr float cardVeilTop = 33.2f, cardVeilH = 81, cardText = cardArt - 2, cardLine = 20, cardTextWidth = 306;   // Paper's column
inline constexpr float cardButton = 32, cardButtonPad = 12, cardButtonGap = 10;
// The question's lines (1 or 2) set the height: 203 with two lines (French), 183 with one (English).
inline constexpr float CardButtons(size_t lines) { return cardText + lines * cardLine + 10; }
inline constexpr float CardHeight(size_t lines) { return CardButtons(lines) + cardButton + 12 + 1; }
inline constexpr float CardBlock(size_t lines) { return CardHeight(lines) + 12; }                       // the card and the gap under it
static_assert(CardHeight(2) == 203, "Paper 1DQM-0: 203 high with the two French lines");
// QC Réglages 18 (Paper « Carte par défaut, petite fenêtre »): the card stays in the footer while the list keeps the search
// and 3 rows (32 + 24 + 3 x 38 = 170 under the 72 DIP header) next to the 312 DIP footer: a drawer of 554 DIP or more.
// Shorter, the footer keeps the switch and the version (97) and the card is the list's last row, 32 under the last rubric.
inline constexpr float cardFooterMin = 554, cardListGap = 32;
// Search results: a card 6 DIP under the field; rows of title + path (8 / 10 / 12 padding).
inline constexpr float resultGap = 6, resultRow = 8 + 20 + 2 + 18 + 8, resultPadLeft = 10, resultPadRight = 12, maxResults = 7;
inline constexpr float searchDim = .32f;                                                           // the root behind results (--opacity-browser-disabled)
inline constexpr float switchWidth = 28, switchHeight = 16, knob = 12, knobInset = 2, knobStretch = 3;
inline constexpr float topFade = 16, bottomFade = 48;
inline constexpr Box Title(bool sub) { return {sub ? nameLeft : textLeft, padTop, rowRight - slot - 8, padTop + headerHeight}; }
inline constexpr Box BackButton() { return {rowLeft, padTop, rowLeft + slot, padTop + headerHeight}; }
inline constexpr Box CloseButton() { return {rowRight - slot, padTop, rowRight, padTop + headerHeight}; }
inline constexpr Box Row(float y, float h = row) { return {rowLeft, y, rowRight, y + h}; }
inline constexpr Box Trailing(float y, float h = row) { return {slotRight - slot, y + (h - slot) / 2, slotRight, y + (h + slot) / 2}; }
inline constexpr Box Switch(float y, float h = row) { return {slotRight - switchWidth, y + (h - switchHeight) / 2, slotRight, y + (h + switchHeight) / 2}; }
inline constexpr Box Icon(float y, float h = row) { return {iconLeft, y + (h - iconSize) / 2, iconLeft + iconSize, y + (h + iconSize) / 2}; }
inline constexpr Box Chevron(float y, float h = row) { return {slotRight - 16, y + (h - 24) / 2, slotRight, y + (h + 24) / 2}; }
// « À propos de Browser » (Paper « Browser — référence unifiée », « À propos : point d'entrée » variant A, 1V0L-0): the
// version line of the footer is the entry. `y`: top of the version's 24 DIP slot. Plate 274 x 40 from x 8, 8 DIP above and
// below the slot, ending 10 DIP before the update button; chevron (Phosphor caret-right) 12 DIP, 10 from the plate's right.
inline constexpr float aboutLeft = 8, aboutPad = 8, aboutGap = 10, aboutChevron = 12, aboutChevronInset = 10;
inline constexpr Box About(float y) { return {aboutLeft, y - aboutPad, Trailing(y, slot).left - aboutGap, y + slot + aboutPad}; }
inline constexpr Box AboutChevron(float y) {
    return {About(y).right - aboutChevronInset - aboutChevron, y + (slot - aboutChevron) / 2, About(y).right - aboutChevronInset, y + (slot + aboutChevron) / 2};
}
static_assert(About(0).right - About(0).left == 274 && About(0).bottom - About(0).top == 40, "Paper 1V0L-0: 274 x 40");
// Two-line switch rows wrap their description up to 16 DIP before the switch.
inline constexpr float descriptionWidth = slotRight - switchWidth - 16 - textLeft;
// Chat agent rows (Paper « Réglages › Agents » + Designer's answer, 2026-11-24, « Ton agent » V1): padding 8, the logo 16
// in a 32 x 32 tile (#262626, radius 8), 10, the name 16/20 over its state — a 14 DIP icon, 4, the words 13/16 medium —
// then, when there is one, a note (13/18 #8C8C8C) and the « Installer moi-même ↗ » link (13/18, underlined), 4 under the
// state; 10, then the row's button (28 high, radius 6, padding 10, 13/16 medium), centred on the row.
inline constexpr float agentPad = 8, agentTile = 32, agentTileRadius = 8, agentLogo = 16, agentGap = 10;
inline constexpr float agentText = rowLeft + agentPad + agentTile + agentGap;                     // 62
inline constexpr float agentRight = rowRight - agentPad;                                          // 312
inline constexpr float agentStatus = 16, agentIcon = 14, agentIconGap = 4, agentExtraGap = 4, agentExtraLine = 18;
inline constexpr float agentButton = 28, agentButtonPad = 10, agentButtonRadius = 6;
inline constexpr float AgentRow(size_t lines, size_t extra = 0) {   // 54 with one state line and nothing under it
    return 2 * agentPad + std::max(agentTile, 20 + 2 + lines * agentStatus + (extra ? agentExtraGap + extra * agentExtraLine : 0.f));
}
// QC chat 5 (Designer, board « Raison d'un échec d'installation »): a failed row, aligned at the top — its name, its state,
// the reason (the note's lines, 4 under the state, the whole column wide), then the actions line 6 under it (28 high: the
// button, then the link 12 apart, or two buttons 8 apart).
inline constexpr float agentActsGap = 6, agentLinkGap = 12, agentButtonsGap = 8;
inline constexpr float AgentRowUnder(size_t lines, size_t notes) {
    return 2 * agentPad + 20 + 2 + lines * agentStatus + (notes ? agentExtraGap + notes * agentExtraLine : 0.f) + agentActsGap + agentButton;
}
inline constexpr Box AgentButton(float top, float h, float w) { return {agentRight - w, top + (h - agentButton) / 2, agentRight, top + (h + agentButton) / 2}; }
// The board's note under the agents: 13/18 at 50 %, 4 DIP under the last row, across the row's padding (20..312).
inline constexpr float agentNoteTop = 4, agentNoteLine = 18, agentNoteWidth = agentRight - textLeft;
// Réglages › Annotations · B (Paper 27IH-0 « Réglages › Annotations · B (maquette prête) », Val's choice) has its own
// template: sections 28 apart, the first one 28 under the header (68; the other views 72); rows padded 8 / 4 / 8 / 8 (their
// 16/20 title wraps before the value: 36 high on one line, 56 on two); values, descriptions and notes 14/18 without
// tracking; a 12 DIP caret-down 6 after the value, a 14 DIP caret-right; the danger row stays 32.
inline constexpr float bSection = 28, bTop = padTop + headerHeight + bSection;                    // 68
inline constexpr float bPad = 8, bTitle = 20, bLine = 18, bGap = 12, bChevron = 12, bChevronGap = 6, bCaret = 14;
inline constexpr float bWidth = slotRight - textLeft;                                              // 296: 20..316
inline constexpr float BRow(size_t titleLines = 1) { return 2 * bPad + titleLines * bTitle; }
inline constexpr float BTwoLine(size_t lines) { return 2 * bPad + bTitle + 2 + lines * bLine; }
inline constexpr float bDescription = bWidth - bCaret - bGap;                                      // 270: a nav row's text column
// « S'ouvre en » (Paper 27MC-0, Val's v2 retouch): the title, 10, two cards 8 apart (equal widths), each a preview 84 high
// (radius 8) then, 8 under it, the band's icon 14, 6, the name 13/16 medium.
inline constexpr float opensTitleGap = 10, opensGap = 8, opensPreview = 84, opensRadius = 8, opensCaptionGap = 8, opensCaption = 16;
inline constexpr float opensIcon = 14, opensIconGap = 6, opensFont = 13, opensFocus = 4;   // the focus ring: 4 DIP around the whole card
inline constexpr float opensWidth = (bWidth - opensGap) / 2;                                       // 144
inline constexpr float OpensRow() { return bPad + bTitle + opensTitleGap + opensPreview + opensCaptionGap + opensCaption + bPad; }   // 154
inline constexpr Box OpensPreview(float top, int k) { const float x = textLeft + k * (opensWidth + opensGap), y = top + bPad + bTitle + opensTitleGap; return {x, y, x + opensWidth, y + opensPreview}; }
inline constexpr Box OpensCard(float top, int k) { const Box p = OpensPreview(top, k); return {p.left, p.top, p.right, p.bottom + opensCaptionGap + opensCaption}; }
}
static_assert(Layout::nameLeft == Layout::rowLeft + Layout::slot + 8, "sub-view title: 8 DIP after the back button");
static_assert(Layout::viewTop == 72, "content starts 32 DIP under the 24 DIP header");
static_assert(Layout::AgentRow(1) == 54 && Layout::agentText == 62 && Layout::agentRight == 312, "Paper « Réglages › Agents »: 54 DIP rows, text at 62, ending at 312");
static_assert(Layout::bTop == 68 && Layout::BRow() == 36 && Layout::BRow(2) == 56 && Layout::opensWidth == 144 && Layout::OpensRow() == 154, "Paper 27IH-0: 68, rows 36 / 56, cards 144 wide, « S'ouvre en » 154 high");

namespace Timing {
inline constexpr Spring selectSpring{.26f}, switchSpring{.2f}, pageSpring{.34f};
inline constexpr Motion::Milliseconds opens{120};   // « S'ouvre en »: the border's cross-fade from card to card (Val's v2)
inline constexpr Motion::Milliseconds select = Settle(.26f), toggle = Settle(.2f), press{120}, spin{900}, page = Settle(.34f);
}

enum class View { Main, Engine, Tabs, Privacy, Downloads, Display, Sites, Site, Profiles, Profile, Annotations, Agents, Sent, Emails };
inline const wchar_t* Title(View v) {
    switch (v) {
    case View::Engine: return TR(settings_engine); case View::Tabs: return TR(settings_tabs); case View::Privacy: return TR(settings_privacy);
    case View::Downloads: return TR(settings_downloads); case View::Display: return TR(settings_display); case View::Sites: return TR(settings_permissions);
    case View::Profiles: return TR(settings_profiles);
    case View::Annotations: return TR(settings_annotations);
    case View::Agents: return TR(agents_settings_title);
    case View::Sent: return TR(annotations_sent_title);
    case View::Emails: return TR(settings_emails);
    default: return TR(settings_title);
    }
}
// The row that opened a view (focus lands back on it when the view is popped).
inline int Opener(View v) {
    switch (v) {
    case View::Engine: return CatEngine; case View::Tabs: return CatTabs; case View::Privacy: return CatPrivacy;
    case View::Downloads: return CatDownloads; case View::Display: return CatDisplay; case View::Sites: return Permissions; case View::Profiles: return CatProfiles;
    case View::Annotations: return CatAnnotations; case View::Agents: return CatAgents; case View::Sent: return SentHit; case View::Emails: return EmailsHit; default: return None;
    }
}
// One laid-out element of a view's scrolling list (content coordinates).
enum class Kind { Label, Engine, Switch, Folder, Value, Nav, SiteRow, Note, Field, Search, Danger, ProfileRow, Editor, Agent, Segmented, Cards, Card, EmailRow, Button };   // Button: neutral (#FFFFFF14), as the card's « Plus tard »
struct Slot {
    Kind kind = Kind::Label; int hit = 0, index = -1;
    float top = 0, height = Layout::row, opacity = 1;
    float clipTop = -1e6f, clipBottom = 1e6f;
    std::wstring text, value;              // label; value/summary/description text (Agent: the action's label)
    std::vector<std::wstring> lines;       // wrapped description (two-line switches and nav rows; Agent: its status)
    const wchar_t* icon = nullptr;         // leading 16 DIP glyph (root rows): the label moves to nameLeft
    const char* path = nullptr;            // or a 256-unit Phosphor path (Profils row, profile rows)
    const char* valueGlyph = nullptr;      // a glyph before the value (« Profils » → the current profile)
    D2D1_COLOR_F ink{1, 1, 1, 1}; bool current = false;   // profile rows: identity ink, this window's profile
    const AnnotationSettings::Glyph* glyph = nullptr; // or a vector glyph in its own viewBox (annotation mark)
    bool disabled = false;                 // shown, not actionable (no hover, not in the Tab order)
    bool error = false;                    // Agent: the status is an error (danger ink)
    bool fine = false;                     // Note: the « Réglages › Agents » note (13/18, 4 DIP under its row)
    std::vector<std::wstring> notes;       // Agent: the lines under its state (Claude Desktop alone: why it is not installed)
    bool manual = false;                   // Agent: « Installer moi-même ↗ » under its state (a failed install)
    bool under = false, manualFirst = false;   // Agent (QC chat 5): a failed row's layout; « Installer moi-même ↗ » as the strong button first
    std::wstring detail;                   // Agent (QC chat 5): the reason's raw cause, cleaned (its tooltip)
    // Réglages › Annotations · B's template (Layout::b…): Value rows wrap their title (`lines`) before a 14/18 value and a 12
    // DIP caret-down; Nav rows have a 14 DIP caret-right and 14/18 descriptions; Notes are 14/18 lines at `alpha` from `padTop`.
    bool tall = false; float alpha = .5f, padTop = 0;
    // A note folding in or out under the row (QC Réglages 5): `lines` from `noteAt` on are drawn at `noteAlpha`, `noteShift`
    // DIP from their place (they arrive from 8 DIP above as the row opens).
    size_t noteAt = SIZE_MAX; float noteAlpha = 1, noteShift = 0;
};
// Key in LayoutInput::lines of the section's shortcut reminder (no hit: it is read, not focused).
inline constexpr int ShortcutsNoteKey = -2;
// Réglages › Annotations · B: the note under « Pour un nouveau site », « Ce qui est envoyé »'s lines and its closing note.
inline constexpr int NewSiteNoteKey = -3, SentNoteKey = -4;
// « Langue »: why its last save failed, wrapped under the label (QC Réglages 6: the cause and what to do take two lines).
inline constexpr int LanguageFailedKey = -5;
// « Fermez toutes les fenêtres de Browser pour l’appliquer. » (QC Réglages 13), wrapped where it shows: under a switch's
// description, under a value row's label (« Lecture automatique »), under « Langue »'s label (after its glyph).
inline constexpr int PendingSwitchKey = -6, PendingValueKey = -7, PendingLeadKey = -8;
inline constexpr int SentLineKey(int k) { return -10 - k; }
// One profile as the drawer lists it (Paper P02 « Profils · liste »).
struct ProfileItem { std::wstring id, name; const char* glyph = nullptr; D2D1_COLOR_F ink{1, 1, 1, 1}; bool current = false; };
inline constexpr float DrawerNoteTravel = 8;   // QC Réglages 5 (Paper): the note glides 8 DIP down as its row opens
// A row's note as drawn (QC Réglages 5): its lines (kept while it leaves), the row's share of their height, their opacity.
struct NoteFold { std::vector<std::wstring> lines; float h = 0, a = 0; };
// Per-frame inputs of the pure layout.
struct LayoutInput {
    const std::map<int, std::vector<std::wstring>>* lines = nullptr; // wrapped descriptions by hit
    std::vector<std::wstring> noSitesLines;                     // "Autorisations des sites" with nothing to manage
    float customReveal = 0, homeReveal = 0;                     // address fields unfolding (0..1)
    float customLines = 1, homeLines = 1;                       // lines under each address field (hint or error; animated)
    std::wstring folderName;                                     // the downloads folder's own name (root summary)
    bool autoplayPending = false, cookiesPending = false, grayscalePending = false; // differ from what the engine started with
    const BrowserSettings::State* state = nullptr;
    const std::vector<BrowserSettings::Site>* sites = nullptr; bool sitesLoaded = false;
    bool sitesQuiet = false;   // first load still within its grace period: no « Chargement… » flash
    // « Annotations » (only when the annotation mode is compiled in: dev / preview builds).
    bool annotations = false;
    // « Agents » (only when the chat is compiled in): the chat agents' status, wrapped status lines, the two notes.
    bool chat = false; const AnnotationSettings::ChatAgents* chatAgents = nullptr;
    std::array<std::vector<std::wstring>, AnnotationSettings::ChatAppCount> chatLines, chatNotes;
    std::array<float, AnnotationSettings::ChatAppCount> chatHeights{};   // > 0: the row's height as drawn (it glides to a new state's height)
    std::vector<std::wstring> paidLines, externalLines;
    std::size_t annotationCount = SIZE_MAX;                     // SIZE_MAX: not counted yet
    // Réglages › Annotations · B: « S'ouvre en » (0 Commentaire, 1 Panneau; -1: no row), « Revoir le tutoriel », « Pour un
    // nouveau site » (its three values), the B value rows' wrapped titles and values (by hit).
    int layout = -1; bool tutorial = false, newSite = false;
    std::map<int, std::wstring> bValues; std::map<int, std::vector<std::wstring>> bTitles;
    bool vaultManager = false; std::size_t vaultCount = 0;   // E8: the vault is active (entry shown) and its account count
    bool importData = false;                                   // « Importer depuis un navigateur… » (not in a private window)
    int site = -1;                                             // Site view: index into sites
    const std::vector<ProfileItem>* profiles = nullptr;        // Réglages › Profils
    float editorHeight = 0;                                    // Profils › <profil>: the editor block
    // « Langue » (shown when the host can save the preference): the saved language, and whether the last save failed.
    bool language = false; I18n::Locale languageSaved = I18n::Locale::Fr; bool languageFailed = false;
    // QC Réglages 18: the « navigateur par défaut » card as the root's last row (a short drawer): its lines, fold, opacity.
    bool card = false; size_t cardLines = 2; float cardFold = 1, cardOpacity = 1;
    // QC Réglages 1: « Autorisations retirées pour … » while « Annuler » stands (wrapped; its fade), the rows « Tout retirer »
    // took leaving (`ghost`, fading), the rows an undo brought back entering (ms since they landed; -1: none).
    std::vector<std::wstring> removedLines; float removedAlpha = 1;
    const std::vector<BrowserSettings::Site>* ghost = nullptr; float ghostAlpha = 0, sitesEnterMs = -1; bool reduced = false;
    // QC Réglages 3: « Adresses e‑mail » (shown: the host can read them, normal windows), most recently used first; its notes
    // wrapped; the ones « Retirer » / « Tout retirer » took, leaving where they stood (index in the list before; fade, fold).
    bool emailsShown = false, autofillOff = false; const std::vector<std::wstring>* emails = nullptr;
    int emailsTrouble = 0; std::vector<std::wstring> emailsTroubleTitle, emailsTroubleNote; bool emailsCanCheck = false;   // 1 damaged, 2 newer
    std::vector<std::wstring> emailsOffLines, emailsEmptyLines; std::vector<std::pair<int, std::wstring>> emailsLeaving; float emailsLeaveA = 0, emailsLeaveH = 0;
    // The notes of « Langue », « Lecture automatique », « Bloquer les cookies tiers », « Affichage lissé » as they fold (by
    // hit). No entry: the note as it stands, fully open.
    std::map<int, NoteFold> noteFold;
};
// Phosphor Bold « translate » (official @phosphor-icons/core path, Paper p-K-0), drawn like the Profils glyph.
inline constexpr const char* TranslateGlyph = "M250.73,210.63l-56-112a12,12,0,0,0-21.46,0l-20.52,41A84.2,84.2,0,0,1,114,126.22,107.48,107.48,0,0,0,139.33,68H160a12,12,0,0,0,0-24H108V32a12,12,0,0,0-24,0V44H32a12,12,0,0,0,0,24h83.13A83.69,83.69,0,0,1,96,110.35,84,84,0,0,1,83.6,91a12,12,0,1,0-21.81,10A107.55,107.55,0,0,0,78,126.24,83.54,83.54,0,0,1,32,140a12,12,0,0,0,0,24,107.47,107.47,0,0,0,64-21.07,108.4,108.4,0,0,0,45.39,19.44l-24.13,48.26a12,12,0,1,0,21.46,10.73L151.41,196h65.17l12.68,25.36a12,12,0,1,0,21.47-10.73ZM163.41,172,184,130.83,204.58,172Z";
// Phosphor regular « envelope » (the list under a field's, src/field-list.h): « Adresses e‑mail » rows (QC Réglages 3).
inline constexpr const char* EnvelopeGlyph = "M224,48H32a8,8,0,0,0-8,8V192a16,16,0,0,0,16,16H216a16,16,0,0,0,16-16V56A8,8,0,0,0,224,48Zm-20.57,16L128,133.15,52.57,64ZM216,192H40V74.19l82.59,75.71a8,8,0,0,0,10.82,0L216,74.19V192Z";
// Phosphor Bold « robot » (official @phosphor-icons/core 2.1.1 path): the root « Agents » row, drawn like the Profils
// glyph. Not on the board (« Réglages › Agents » shows the view only): the Designer may swap it.
inline constexpr const char* AgentsGlyph = "M72,104a16,16,0,1,1,16,16A16,16,0,0,1,72,104Zm96,16a16,16,0,1,0-16-16A16,16,0,0,0,168,120Zm68-40V192a36,36,0,0,1-36,36H56a36,36,0,0,1-36-36V80A36,36,0,0,1,56,44h60V16a12,12,0,0,1,24,0V44h60A36,36,0,0,1,236,80Zm-24,0a12,12,0,0,0-12-12H56A12,12,0,0,0,44,80V192a12,12,0,0,0,12,12H200a12,12,0,0,0,12-12Zm-12,82a30,30,0,0,1-30,30H86a30,30,0,0,1,0-60h84A30,30,0,0,1,200,162Zm-80-6v12h16V156ZM86,168H96V156H86a6,6,0,0,0,0,12Zm90-6a6,6,0,0,0-6-6H160v12h10A6,6,0,0,0,176,162Z";
inline std::wstring Host(const std::wstring& origin) {
    std::wstring h = origin; const auto scheme = h.find(L"://"); if (scheme != std::wstring::npos) h = h.substr(scheme + 3);
    while (!h.empty() && h.back() == L'/') h.pop_back();
    return h;
}

inline std::vector<Slot> ContentSlots(View view, const LayoutInput& in, float scroll, float* contentBottom = nullptr) {
    using namespace Layout;
    std::vector<Slot> slots; float y = viewTop - scroll;
    auto labelAt = [&](std::wstring text) { Slot s; s.kind = Kind::Label; s.top = y; s.height = label; s.text = std::move(text); slots.push_back(s); y += label + rowGap; };
    auto add = [&](Kind kind, int hit, float h, std::wstring text = L"", std::wstring value = L"") {
        Slot s; s.kind = kind; s.hit = hit; s.top = y; s.height = h; s.text = std::move(text); s.value = std::move(value); slots.push_back(s); y += h + rowGap; return &slots.back();
    };
    auto endGroup = [&] { y += groupGap - rowGap; };
    const auto* st = in.state;
    auto described = [&](int hit) -> std::vector<std::wstring> {
        if (!in.lines) return {};
        const auto it = in.lines->find(hit); return it == in.lines->end() ? std::vector<std::wstring>{} : it->second;
    };
    auto twoLine = [&](int hit, const wchar_t* label) { auto lines = described(hit); auto* s = add(Kind::Switch, hit, TwoLine(lines.size()), label); s->lines = std::move(lines); };
    // An address field unfolding under its choice: clipped to its share of the reveal.
    auto fieldAt = [&](int hit, float reveal, float clipTop = -1e6f, float clipBottom = 1e6f, float opacity = 1) {
        const float r = Motion::Clamp(reveal); if (r <= .001f) return;
        // Its hint or error may take a second line (QC Réglages 7): the row grows with it, on the fold (as it unfolds).
        const float rowH = field + fieldHint + std::max(1.f, hit == CustomSearchField ? in.customLines : in.homeLines) * descriptionLine;
        Slot s; s.kind = Kind::Field; s.hit = hit; s.top = y - (1 - r) * 8; s.height = rowH; s.opacity = r * opacity;
        s.clipTop = std::max(clipTop, y); s.clipBottom = std::min(clipBottom, y + r * rowH);
        slots.push_back(s); y += r * (rowH + rowGap);
    };
    auto lead = [&](Kind kind, int hit, const wchar_t* icon, const wchar_t* text, std::wstring value) { auto* s = add(kind, hit, row, text, std::move(value)); s->icon = icon; return s; };
    auto pendingNote = [&](int key) { auto lines = described(key); if (lines.empty()) lines.push_back(TR(language_pending)); return lines; };
    auto noteOf = [&](int hit, std::vector<std::wstring> current) { NoteFold f; const auto it = in.noteFold.find(hit); if (it != in.noteFold.end()) f = it->second; else { f.lines = std::move(current); f.h = f.a = f.lines.empty() ? 0.f : 1.f; } return f; };
    auto withNote = [](Slot* s, const NoteFold& f) { s->noteAt = s->lines.size(); s->lines.insert(s->lines.end(), f.lines.begin(), f.lines.end()); s->noteAlpha = f.a; s->noteShift = -(1 - f.h) * DrawerNoteTravel; };
    // A switch whose note folds under its description; a value row whose note folds under its label.
    auto switchNoted = [&](int hit, const wchar_t* label, bool on) {
        auto desc = described(hit); const auto f = noteOf(hit, on ? pendingNote(PendingSwitchKey) : std::vector<std::wstring>{});
        auto* s = add(Kind::Switch, hit, TwoLine(desc.size()) + f.h * f.lines.size() * descriptionLine, label); s->lines = std::move(desc); withNote(s, f); return s;
    };
    auto valueNoted = [&](int hit, const wchar_t* label, std::wstring value, std::vector<std::wstring> current) {
        const auto f = noteOf(hit, std::move(current));
        auto* s = add(Kind::Value, hit, f.lines.empty() ? row : row + f.h * (TwoLine(f.lines.size()) - row), label, std::move(value)); withNote(s, f); return s;
    };
    if (view == View::Main) {
        add(Kind::Search, SearchField, field);
        endGroup();
        lead(Kind::Nav, CatEngine, L"favicon-mask", TR(settings_engine), st ? std::wstring(BrowserSettings::Info(st->engine).name) : L"");
        lead(Kind::Value, HomePageHit, L"home-mask", TR(settings_homepage), st ? BrowserSettings::Info(st->newTabPage).label : L"");
        fieldAt(HomepageField, in.homeReveal);
        // « Profils » is always listed, even with one profile (Paper P02 XTM-0): its value is the
        // current profile, glyph in its ink then its name.
        if (in.profiles && !in.profiles->empty()) {
            const ProfileItem* cur = &in.profiles->front(); for (const auto& p : *in.profiles) if (p.current) cur = &p;
            auto* s = add(Kind::Nav, CatProfiles, row, TR(settings_profiles), cur->name); s->path = ProfileIcons::Bold::userCircle; s->valueGlyph = cur->glyph; s->ink = cur->ink;
        }
        // « Langue » (Paper p-K-0): the saved language by its own name; a note while it differs from this
        // process's language (applied at the next start), or why it could not be saved (danger ink).
        if (in.language) {
            std::vector<std::wstring> lines;
            if (in.languageFailed) { lines = described(LanguageFailedKey); if (lines.empty()) lines.push_back(TR(language_save_failed)); }
            else if (in.languageSaved != I18n::Current()) lines = pendingNote(PendingLeadKey);
            auto* s = valueNoted(LanguageHit, TR(language_label), UiLanguage::Autonym(in.languageSaved), std::move(lines));
            s->path = TranslateGlyph; s->error = in.languageFailed;
        }
        endGroup();
        lead(Kind::Nav, CatTabs, L"tabs-mask", TR(settings_tabs), st ? (st->restoreTabs ? TR(settings_tabs_restored) : TR(settings_tabs_not_restored)) : L"");
        lead(Kind::Nav, CatPrivacy, L"shield-mask", TR(settings_privacy), st ? BrowserSettings::Info(st->tracking).label : L"");
        lead(Kind::Nav, CatDownloads, L"downloads-mask", TR(settings_downloads), st ? (st->askWhereToSave ? std::wstring(TR(settings_downloads_ask)) : in.folderName) : L"");
        lead(Kind::Nav, CatDisplay, L"eye-mask", TR(settings_display), st ? BrowserSettings::ZoomLabel(st->zoomPercent) : L"");
        if (in.annotations) { auto* s = lead(Kind::Nav, CatAnnotations, nullptr, TR(settings_annotations), L""); s->glyph = &AnnotationSettings::Mark; }
        if (in.chat) { auto* s = lead(Kind::Nav, CatAgents, nullptr, TR(agents_settings_title), in.chatAgents ? AnnotationSettings::ChatSummary(*in.chatAgents) : L""); s->path = AgentsGlyph; }
        if (in.card) {   // QC Réglages 18: 32 under the last rubric, its 203 DIP kept, no hairline under it; it folds away with « Plus tard »
            y += cardListGap * in.cardFold - rowGap;
            Slot s; s.kind = Kind::Card; s.top = y; s.height = CardHeight(in.cardLines) * in.cardFold; s.opacity = in.cardOpacity; s.clipTop = y; s.clipBottom = y + s.height;
            slots.push_back(s); y += s.height + rowGap;
        }
        y -= rowGap;
    } else if (view == View::Engine) {
        for (int i = 0; i < BrowserSettings::EngineCount; ++i) { auto* s = add(Kind::Engine, EngineHit(i), row); s->index = i; }
        fieldAt(CustomSearchField, in.customReveal);
        endGroup();
        twoLine(Suggestions, TR(settings_suggestions));
        y -= rowGap;
    } else if (view == View::Tabs) {
        // « Disposition » first (#127): « Position des onglets » as three segments.
        labelAt(TR(settings_group_layout));
        { auto lines = described(TabsLayoutBase); auto* s = add(Kind::Segmented, TabsLayoutBase, SegmentedRow(lines.size()), TR(settings_tabs_position)); s->lines = std::move(lines); s->index = st ? static_cast<int>(st->tabsPosition) : 0; }
        endGroup();
        labelAt(TR(settings_group_opening));
        twoLine(RestoreTabs, TR(settings_restore_tabs));
        add(Kind::Value, TabPositionHit, row, TR(settings_new_tabs), st ? BrowserSettings::Info(st->tabPosition).label : L"");
        endGroup();
        labelAt(TR(settings_group_closing));
        twoLine(ConfirmClose, TR(settings_confirm_close));
        twoLine(CloseWithLastTab, TR(settings_close_with_last_tab));
        endGroup();
        labelAt(TR(settings_group_sleep));
        add(Kind::Value, Sleep, row, TR(settings_sleeping_tabs), st ? BrowserSettings::SleepLabel(st->sleepMinutes) : L"");
        twoLine(MemorySaver, TR(settings_memory_saver));
        y -= rowGap;
    } else if (view == View::Privacy) {
        labelAt(TR(settings_group_protection));
        add(Kind::Value, Tracking, row, TR(settings_tracking), st ? BrowserSettings::Info(st->tracking).label : L"");
        twoLine(AdBlock, TR(settings_ad_blocker));
        twoLine(HttpsOnly, TR(settings_https_only));
        switchNoted(ThirdPartyCookies, TR(settings_third_party_cookies), in.cookiesPending);
        endGroup();
        labelAt(TR(settings_group_forms));
        twoLine(Passwords, TR(settings_passwords));
        // E8: the vault's manager, a separate entry from the switch (shown only while the vault is active).
        if (in.vaultManager) add(Kind::Nav, ManagePasswords, row, TR(settings_manage_passwords), in.vaultCount == SIZE_MAX ? std::wstring(TR(settings_vault_unreadable)) : std::to_wstring(in.vaultCount));
        twoLine(Autofill, TR(settings_autofill));
        // QC Réglages 3: always there, even with the switch off (to empty the list); no fill at rest, like « Autorisations ».
        if (in.emailsShown) add(Kind::Nav, EmailsHit, row, TR(settings_emails), in.emailsTrouble ? std::wstring(TR(settings_emails_unreadable)) : std::to_wstring(in.emails ? in.emails->size() : 0));
        endGroup();
        labelAt(TR(settings_group_data));
        if (in.sitesLoaded && in.sites && in.sites->empty()) {
            // Nothing to manage yet: an inert row says why instead of opening an empty view.
            auto* s = add(Kind::Nav, None, TwoLine(in.noSitesLines.size()), TR(settings_site_permissions)); s->lines = in.noSitesLines;
        } else add(Kind::Nav, Permissions, row, TR(settings_site_permissions), in.sitesLoaded && in.sites ? std::to_wstring(in.sites->size()) : L"");
        if (in.importData) add(Kind::Nav, ImportData, row, TR(settings_import_data));
        twoLine(ClearOnExit, TR(settings_clear_on_exit));
        add(Kind::Danger, ClearData, row, TR(settings_clear_data));
        y -= rowGap;
    } else if (view == View::Downloads) {
        add(Kind::Folder, Folder, folderRow);
        twoLine(AskWhere, TR(settings_ask_where));
        y -= rowGap;
    } else if (view == View::Display) {
        labelAt(TR(settings_group_pages));
        add(Kind::Value, Zoom, row, TR(settings_zoom), st ? BrowserSettings::ZoomLabel(st->zoomPercent) : L"");
        add(Kind::Value, BookmarksBarHit, row, TR(settings_bookmarks_bar), st ? BrowserSettings::ShortLabel(st->bookmarksBar) : L"");
        twoLine(ReduceMotion, TR(settings_reduce_motion));
        twoLine(FocusModeHit, TR(settings_focus_mode));
        switchNoted(GrayscaleText, TR(settings_grayscale_text), in.grayscalePending);
        endGroup();
        labelAt(TR(settings_group_sound));
        valueNoted(AutoplayHit, TR(settings_autoplay), st ? BrowserSettings::Info(st->autoplay).label : L"", in.autoplayPending ? pendingNote(PendingValueKey) : std::vector<std::wstring>{});
        twoLine(MuteBackground, TR(settings_mute_background));
        y -= rowGap;
    } else if (view == View::Annotations) {
        namespace AS = AnnotationSettings;
        // Paper « Réglages › Annotations · B (maquette prête) » (27IH-0, Val's choice): « Mode Annotation », « Pour un nouveau
        // site », « Historique », « Zone sensible », 28 apart, the first 28 under the header. « Ton agent »: the agents
        // themselves are in « Agents » (the external apps: its advanced « Connecter un agent externe »).
        y += bTop - viewTop;
        auto section = [&] { y += bSection - rowGap; };
        auto value = [&](int hit, const wchar_t* text) {
            const auto t = in.bTitles.find(hit); const auto v = in.bValues.find(hit);
            std::vector<std::wstring> lines = t == in.bTitles.end() || t->second.empty() ? std::vector<std::wstring>{text} : t->second;
            auto* s = add(Kind::Value, hit, BRow(lines.size()), text, v == in.bValues.end() ? L"" : v->second); s->lines = std::move(lines); s->tall = true; return s;
        };
        auto note = [&](int key, const wchar_t* text, float padTop, float alpha) {
            auto lines = described(key); if (lines.empty()) lines.push_back(text);
            auto* s = add(Kind::Note, None, padTop + lines.size() * bLine, text); s->lines = std::move(lines); s->tall = true; s->padTop = padTop; s->alpha = alpha; return s;
        };
        labelAt(TR(settings_group_annotation_mode));
        if (in.layout >= 0) { auto* s = add(Kind::Cards, OpensBase, OpensRow(), TR(annotations_opens_in)); s->index = in.layout; }
        if (in.tutorial) { auto* s = add(Kind::Nav, TutorialHit, BRow(), TR(annotations_tutorial)); s->tall = true; }
        section();
        if (in.newSite) {
            labelAt(TR(settings_group_new_site));
            value(NewSiteAgent, TR(annotations_new_site_agent));
            value(NewSiteModel, TR(annotations_new_site_model));
            value(NewSitePermissions, TR(annotations_new_site_permissions));
            note(NewSiteNoteKey, TR(annotations_new_site_note), 0, .5f);
            section();
        }
        labelAt(TR(settings_group_annotation_history));
        value(RetentionHit, TR(annotations_keep_done));
        { auto lines = described(SentHit); auto* s = add(Kind::Nav, SentHit, BTwoLine(lines.size()), TR(annotations_sent_row)); s->lines = std::move(lines); s->tall = true; }
        section();
        // « Effacer toutes les annotations… » stays (privacy: the chat still stores each element sent), then the shortcut.
        labelAt(TR(settings_group_sensitive));
        { auto* s = add(Kind::Danger, AnnotationClear, row, TR(settings_clear_annotations)); s->disabled = in.annotationCount == 0 || in.annotationCount == SIZE_MAX; }
        note(ShortcutsNoteKey, AS::ShortcutsNote(), 4, .5f);
        y -= rowGap;
    } else if (view == View::Sent) {
        // « Ce qui est envoyé » (read-only, the Designer's minimal page; not drawn: B's own values): what an annotation
        // hands the agent, one 14/18 line each (#B9B9B9), 6 apart; 28 lower, the note (#8B8B8B).
        y += bTop - viewTop;
        int k = 0;
        for (const auto id : AnnotationSettings::SentLines) {
            auto lines = described(SentLineKey(k++)); if (lines.empty()) lines.push_back(I18n::T(id));
            auto* s = add(Kind::Note, None, lines.size() * bLine, I18n::T(id)); s->lines = std::move(lines); s->tall = true; s->alpha = .7f;
        }
        y += bSection - rowGap;
        {   auto lines = described(SentNoteKey); if (lines.empty()) lines.push_back(TR(annotations_sent_never_html));
            auto* s = add(Kind::Note, None, lines.size() * bLine, TR(annotations_sent_never_html)); s->lines = std::move(lines); s->tall = true; }
        y -= rowGap;
    } else if (view == View::Agents) {
        // Paper « Réglages › Agents »: « Agents du chat » (Claude Code, Codex, each with its one status and its action),
        // the paid-account note, then « Avancé » › « Connecter un agent externe » (the MCP « Connecter un agent » window).
        namespace AS = AnnotationSettings;
        labelAt(TR(agents_settings_group_chat));
        for (int i = 0; i < AS::ChatAppCount; ++i) {
            const auto app = AS::ChatAppAt(i); const AS::ChatAgent agent = in.chatAgents ? (*in.chatAgents)[app] : AS::ChatAgent{};
            auto lines = in.chatLines[static_cast<size_t>(i)]; if (lines.empty()) lines.push_back(AS::ChatStatusText(agent));
            auto notes = in.chatNotes[static_cast<size_t>(i)]; if (notes.empty() && !AS::ChatNote(agent).empty()) notes.push_back(AS::ChatNote(agent));
            const bool manual = AS::ChatManualLink(agent); const auto action = AS::ChatActionFor(agent); const bool under = AS::ChatUnder(agent);
            const float natural = under ? Layout::AgentRowUnder(lines.size(), notes.size()) : AgentRow(lines.size(), notes.size() + (manual ? 1 : 0)), drawn = in.chatHeights[static_cast<size_t>(i)];
            auto* s = add(Kind::Agent, action == AS::ChatAction::None ? None : AgentHit(app), drawn > 0 ? drawn : natural, AS::ChatAppName(app), AS::ChatActionLabel(action));
            s->index = i; s->lines = std::move(lines); s->notes = std::move(notes); s->manual = manual; s->disabled = !AS::ChatActionEnabled(agent); s->error = AS::ChatStatusIsError(agent);
            s->under = under; s->manualFirst = under && manual && agent.manualFirst; s->detail = under ? agent.detail : std::wstring();   // QC chat 5
        }
        {   auto lines = in.paidLines; if (lines.empty()) lines.push_back(TR(agents_settings_paid_note));
            auto* s = add(Kind::Note, None, agentNoteTop + lines.size() * agentNoteLine, TR(agents_settings_paid_note)); s->lines = std::move(lines); s->fine = true; }
        endGroup();
        labelAt(TR(agents_settings_group_advanced));
        {   auto lines = in.externalLines; if (lines.empty()) lines.push_back(TR(agents_settings_external_note));
            auto* s = add(Kind::Nav, ExternalAgents, TwoLine(lines.size()), TR(agents_settings_external)); s->lines = std::move(lines); }
        y -= rowGap;
    } else if (view == View::Emails) {
        // QC Réglages 3 (Paper « Adresses e-mail retenues »): the switch-off note (14/18, 50 %, 12 above the count), « N
        // adresses », 36 DIP rows (envelope 16, the address, ✕ 24 on hover / focus); empty: « Aucune adresse retenue » and how
        // it fills. A removed row fades out (Reveal exit 140 ms), then the rows under it rise on DrawerMotion::fold.
        const size_t n = in.emails ? in.emails->size() : 0, leaving = in.emailsLeaving.size();
        if (in.autofillOff) { auto* s = add(Kind::Note, None, in.emailsOffLines.size() * bLine, TR(settings_emails_off)); s->lines = in.emailsOffLines; s->tall = true; y += 12 - rowGap; }
        if (in.emailsTrouble) {   // Designer 17/12: in place of the list, the empty state's styles; damaged: « Repartir d'une liste vide »
            auto* t = add(Kind::EmailRow, None, 20 + (std::max<size_t>(1, in.emailsTroubleTitle.size()) - 1) * 22.f, in.emailsTrouble == 1 ? TR(settings_emails_damaged_title) : TR(settings_emails_newer_title));
            t->tall = true; t->index = -1; t->lines = in.emailsTroubleTitle;
            y += 4 - rowGap;
            auto* s = add(Kind::Note, None, in.emailsTroubleNote.size() * bLine, in.emailsTrouble == 1 ? TR(settings_emails_damaged_note) : TR(settings_emails_newer_note)); s->lines = in.emailsTroubleNote; s->tall = true; s->index = EmailsTroubleTip;
            y += 12 - rowGap;
            if (in.emailsTrouble == 1) add(Kind::Button, EmailsStartEmpty, cardButton, TR(settings_emails_start_empty));
            else if (in.emailsCanCheck) add(Kind::Button, CheckUpdates, cardButton, TR(settings_check_updates));   // the existing action, its own words
            else y -= 12 - rowGap;
        } else if (n || leaving) {
            labelAt(TRP(settings_emails_count, n ? n : leaving)); if (!n) slots.back().opacity = in.emailsLeaveA;
            size_t kept = 0, gone = 0;
            for (size_t k = 0; k < n + leaving; ++k) {
                if (gone < leaving && in.emailsLeaving[gone].first == static_cast<int>(k)) {
                    const float h = emailRow * in.emailsLeaveH;
                    Slot s; s.kind = Kind::EmailRow; s.top = y; s.height = emailRow; s.text = in.emailsLeaving[gone].second; s.opacity = in.emailsLeaveA;
                    s.clipTop = y; s.clipBottom = y + h; slots.push_back(s); y += (emailRow + rowGap) * in.emailsLeaveH; ++gone; continue;
                }
                if (kept >= n) break;
                auto* s = add(Kind::EmailRow, EmailBase + static_cast<int>(kept), emailRow, (*in.emails)[kept]); s->index = static_cast<int>(kept); ++kept;
            }
        } else {
            auto* t = add(Kind::EmailRow, None, 20, TR(settings_emails_empty)); t->tall = true; t->index = -1;
            y += 4 - rowGap;
            auto* s = add(Kind::Note, None, in.emailsEmptyLines.size() * bLine, TR(settings_emails_empty_note)); s->lines = in.emailsEmptyLines; s->tall = true;
        }
        y -= rowGap;
    } else if (view == View::Sites) {
        const size_t n = in.sites ? in.sites->size() : 0;
        namespace RV = Downloads::Reveal;
        // QC Réglages 1 (Paper « Tout retirer, Annuler »): the removed rows leave where they were (fade, 24 DIP up, 140 ms; reduced
        // motion: a 100 ms fade), then the sentence fades in (100 ms) in their place; an undo brings the rows back (240 ms, 35 ms
        // apart, rising 24 DIP).
        if (in.ghost && in.ghostAlpha > .002f) {
            const float y0 = y; y -= (1 - in.ghostAlpha) * (in.reduced ? 0.f : RV::maskTravel);
            labelAt(TRP(settings_sites_count, in.ghost->size())); slots.back().opacity = in.ghostAlpha;
            for (const auto& site : *in.ghost) { auto* s = add(Kind::SiteRow, None, siteRow, Host(site.origin), BrowserSettings::SiteSummary(site)); s->opacity = in.ghostAlpha; }
            y = y0;
        }
        if (!in.removedLines.empty()) {
            std::wstring text; for (const auto& l : in.removedLines) text += (text.empty() ? L"" : L" ") + l;
            auto* s = add(Kind::Note, None, in.removedLines.size() * 20.f, text); s->lines = in.removedLines; s->alpha = .7f; s->opacity = in.removedAlpha;   // 14/20 #FFFFFFB3
            if (n) y += 20 - rowGap;   // the list that stays, 20 under it
        }
        auto entering = [&](size_t i) { if (in.sitesEnterMs < 0) return 1.f; if (in.reduced) return Motion::Clamp(in.sitesEnterMs / static_cast<float>(RV::fade.count()));
            return Downloads::Curves::emphasized.At(Motion::Clamp((in.sitesEnterMs - i * static_cast<float>(RV::stagger.count())) / static_cast<float>(RV::enter.count()))); };
        if (!in.sitesLoaded) { if (!in.sitesQuiet && in.removedLines.empty()) add(Kind::Note, None, row, TR(settings_loading)); }
        else if (!n) { if (in.removedLines.empty()) add(Kind::Note, None, 2 * descriptionLine, TR(settings_no_sites)); }
        else {
            labelAt(TRP(settings_sites_count, n)); slots.back().opacity = entering(0);
            for (size_t i = 0; i < n; ++i) {
                auto* s = add(Kind::SiteRow, SiteBase + static_cast<int>(i), siteRow, Host((*in.sites)[i].origin), BrowserSettings::SiteSummary((*in.sites)[i]));
                s->index = static_cast<int>(i);
                const float v = entering(i); s->opacity = v; s->top += (1 - v) * (in.reduced ? 0.f : RV::maskTravel);
            }
        }
        y -= rowGap;
    } else if (view == View::Profiles) {
        const size_t n = in.profiles ? in.profiles->size() : 0;
        labelAt(TRP(settings_profiles_count, n));
        for (size_t i = 0; i < n; ++i) {   // one line, 40 high, 2 apart (Paper XSN-0)
            const auto& p = (*in.profiles)[i];
            Slot s; s.kind = Kind::ProfileRow; s.hit = ProfileRowBase + static_cast<int>(i); s.index = static_cast<int>(i); s.top = y; s.height = 40;
            s.text = p.name; s.path = p.glyph; s.ink = p.ink; s.current = p.current; slots.push_back(s); y += 40 + 2;
        }
        y += rowGap - 2;
        y -= rowGap;
    } else if (view == View::Profile) {
        Slot s; s.kind = Kind::Editor; s.hit = ProfileEditorHit; s.top = y; s.height = in.editorHeight; slots.push_back(s); y += s.height;
    } else if (in.sites && in.site >= 0 && in.site < static_cast<int>(in.sites->size())) {
        labelAt(TR(settings_permissions));
        const auto& site = (*in.sites)[in.site];
        for (size_t i = 0; i < site.permissions.size(); ++i) {
            const auto& p = site.permissions[i];
            auto* s = add(Kind::Value, PermissionBase + static_cast<int>(i), row, BrowserSettings::PermissionName(p.kind), BrowserSettings::PermissionValue(p.kind, p.state));
            s->index = static_cast<int>(i);
        }
        y -= rowGap;
    }
    if (contentBottom) *contentBottom = y + scroll;
    return slots;
}

// "…\Downloads": the folder's own name, the rest elided; a drive root stays whole.
inline std::wstring FolderText(const std::wstring& path) {
    std::wstring p = path; while (p.size() > 3 && (p.back() == L'\\' || p.back() == L'/')) p.pop_back();
    const auto slash = p.find_last_of(L"\\/");
    if (p.empty()) return TR(settings_downloads_folder_default);
    if (slash == std::wstring::npos || slash + 1 >= p.size()) return p;
    if (slash <= 2) return p; // "C:\Users" stays readable
    return L"…\\" + p.substr(slash + 1);   // i18n-exempt: path elision mark
}
// Quality review 16/12, « Onglets » 8: « Mode Focus »'s note names where the pointer brings the bars back: the window's
// top (tabs at the top) or its left edge (the side panel and the compact one: the column comes back from there).
inline const wchar_t* FocusModeNote(BrowserSettings::TabsPosition p) { return BrowserSettings::SidePanel(p) ? TR(settings_focus_mode_note_side) : TR(settings_focus_mode_note); }
// Second lines of the two-line switches.
inline const std::pair<int, I18n::Text> Descriptions[] = {
    {Suggestions, {I18n::Id::settings_suggestions_note}},
    {RestoreTabs, {I18n::Id::settings_restore_tabs_note}},
    {ConfirmClose, {I18n::Id::settings_confirm_close_note}},
    {CloseWithLastTab, {I18n::Id::settings_close_with_last_tab_note}},
    {MemorySaver, {I18n::Id::settings_memory_saver_note}},
    {AdBlock, {I18n::Id::settings_ad_blocker_note}},
    {HttpsOnly, {I18n::Id::settings_https_only_note}},
    {ThirdPartyCookies, {I18n::Id::settings_third_party_cookies_note}},
    {Passwords, {I18n::Id::settings_passwords_note}},
    {Autofill, {I18n::Id::settings_autofill_note}},
    {ClearOnExit, {I18n::Id::settings_clear_on_exit_note}},
    {AskWhere, {I18n::Id::settings_ask_where_note}},
    {ReduceMotion, {I18n::Id::settings_reduce_motion_note}},
    {FocusModeHit, {I18n::Id::settings_focus_mode_note}},
    {MuteBackground, {I18n::Id::settings_mute_background_note}},
    {GrayscaleText, {I18n::Id::settings_grayscale_text_note}},
};
// Settings search: every row a query can reach, with where it lives and the words it answers to.
// Titles, paths and keywords are catalog ids (I18n::Text converts at use): the index is never frozen in one language.
struct Searchable { int hit; I18n::Text title, path; View view; I18n::Text keywords; };
using I = I18n::Id;
inline const Searchable SearchIndex[] = {
    {CatEngine, {I::settings_engine}, {I::settings_title}, View::Main, {I::search_kw_engine}},
    {Suggestions, {I::settings_suggestions}, {I::settings_engine}, View::Engine, {I::search_kw_suggestions}},
    {HomePageHit, {I::settings_homepage}, {I::settings_title}, View::Main, {I::search_kw_homepage}},
    {LanguageHit, {I::language_label}, {I::settings_title}, View::Main, {I::language_keywords}},
    // Quality review 16/12, Réglages 2: « Profils » (found only where the row is: not in a private window).
    {CatProfiles, {I::settings_profiles}, {I::settings_title}, View::Main, {I::search_kw_profiles}},
    {RestoreTabs, {I::settings_restore_tabs}, {I::settings_path_tabs_opening}, View::Tabs, {I::search_kw_restore_tabs}},
    {TabPositionHit, {I::settings_new_tabs}, {I::settings_path_tabs_opening}, View::Tabs, {I::search_kw_new_tabs}},
    {TabsLayoutBase, {I::settings_tabs_position}, {I::settings_path_tabs_layout}, View::Tabs, {I::search_kw_tabs_position}},
    {ConfirmClose, {I::settings_confirm_close}, {I::settings_path_tabs_closing}, View::Tabs, {I::search_kw_confirm_close}},
    {CloseWithLastTab, {I::settings_close_with_last_tab}, {I::settings_path_tabs_closing}, View::Tabs, {I::search_kw_close_with_last_tab}},
    {Sleep, {I::settings_sleeping_tabs}, {I::settings_path_tabs_sleep}, View::Tabs, {I::search_kw_sleep}},
    {MemorySaver, {I::settings_memory_saver}, {I::settings_path_tabs_sleep}, View::Tabs, {I::search_kw_memory_saver}},
    {Tracking, {I::settings_tracking}, {I::settings_path_privacy_protection}, View::Privacy, {I::search_kw_tracking}},
    {AdBlock, {I::settings_ad_blocker}, {I::settings_path_privacy_protection}, View::Privacy, {I::search_kw_ad_blocker}},
    {HttpsOnly, {I::settings_https_only}, {I::settings_path_privacy_protection}, View::Privacy, {I::search_kw_https_only}},
    {ThirdPartyCookies, {I::settings_third_party_cookies}, {I::settings_path_privacy_protection}, View::Privacy, {I::search_kw_third_party_cookies}},
    {Passwords, {I::settings_passwords}, {I::settings_path_privacy_forms}, View::Privacy, {I::search_kw_passwords}},
    // « Gérer les mots de passe » (found only while the vault is active, as its row).
    {ManagePasswords, {I::settings_manage_passwords}, {I::settings_path_privacy_forms}, View::Privacy, {I::search_kw_manage_passwords}},
    {Autofill, {I::settings_autofill}, {I::settings_path_privacy_forms}, View::Privacy, {I::search_kw_autofill}},
    {EmailsHit, {I::settings_emails}, {I::settings_path_privacy_forms}, View::Privacy, {I::search_kw_emails}},   // QC Réglages 3: only where the row is shown
    {Permissions, {I::settings_site_permissions}, {I::settings_path_privacy_data}, View::Privacy, {I::search_kw_site_permissions}},
    {ClearOnExit, {I::settings_clear_on_exit}, {I::settings_path_privacy_data}, View::Privacy, {I::search_kw_clear_on_exit}},
    {ImportData, {I::settings_import_data}, {I::settings_path_privacy_data}, View::Privacy, {I::search_kw_import_data}},
    {ClearData, {I::settings_clear_data}, {I::settings_path_privacy_data}, View::Privacy, {I::search_kw_clear_data}},
    {Folder, {I::settings_save_in}, {I::settings_downloads}, View::Downloads, {I::search_kw_folder}},
    {AskWhere, {I::settings_ask_where}, {I::settings_downloads}, View::Downloads, {I::search_kw_folder}},
    {Zoom, {I::settings_zoom}, {I::settings_path_display_pages}, View::Display, {I::search_kw_zoom}},
    {BookmarksBarHit, {I::settings_bookmarks_bar}, {I::settings_path_display_pages}, View::Display, {I::search_kw_bookmarks_bar}},
    {ReduceMotion, {I::settings_reduce_motion}, {I::settings_path_display_pages}, View::Display, {I::search_kw_reduce_motion}},
    {FocusModeHit, {I::settings_focus_mode}, {I::settings_path_display_pages}, View::Display, {I::search_kw_focus_mode}},
    {GrayscaleText, {I::settings_grayscale_text}, {I::settings_path_display_pages}, View::Display, {I::search_kw_grayscale_text}},
    {AutoplayHit, {I::settings_autoplay}, {I::settings_path_display_sound}, View::Display, {I::search_kw_autoplay}},
    {MuteBackground, {I::settings_mute_background}, {I::settings_path_display_sound}, View::Display, {I::search_kw_mute_background}},
    // « Annotations » (found only when the annotation mode is compiled in).
    {CatAnnotations, {I::settings_annotations}, {I::settings_title}, View::Main, {I::search_kw_annotations}},
    {OpensBase, {I::annotations_opens_in}, {I::settings_path_annotations_mode}, View::Annotations, {I::search_kw_annotation_layout}},
    {TutorialHit, {I::annotations_tutorial}, {I::settings_path_annotations_mode}, View::Annotations, {I::search_kw_annotation_tutorial}},
    {NewSiteAgent, {I::annotations_new_site_agent}, {I::settings_path_annotations_new_site}, View::Annotations, {I::search_kw_annotation_new_site}},
    {NewSiteModel, {I::annotations_new_site_model}, {I::settings_path_annotations_new_site}, View::Annotations, {I::search_kw_annotation_new_site}},
    {NewSitePermissions, {I::annotations_new_site_permissions}, {I::settings_path_annotations_new_site}, View::Annotations, {I::search_kw_annotation_new_site}},
    {RetentionHit, {I::annotations_keep_done}, {I::settings_path_annotations_history}, View::Annotations, {I::search_kw_annotation_retention}},
    {SentHit, {I::annotations_sent_row}, {I::settings_path_annotations_history}, View::Annotations, {I::search_kw_annotation_sent}},
    {AnnotationClear, {I::settings_clear_annotations}, {I::settings_path_annotations_sensitive}, View::Annotations, {I::search_kw_clear_annotations}},
    // « Agents » (found only when the chat is compiled in).
    {CatAgents, {I::agents_settings_title}, {I::settings_title}, View::Main, {I::agents_search_kw_chat}},
    {AgentHit(AnnotationSettings::ChatApp::ClaudeCode), {I::agents_brand_claude_code}, {I::agents_settings_title}, View::Agents, {I::agents_search_kw_chat}},
    {AgentHit(AnnotationSettings::ChatApp::Codex), {I::brand_codex}, {I::agents_settings_title}, View::Agents, {I::agents_search_kw_chat}},
    {ExternalAgents, {I::agents_settings_external}, {I::agents_settings_title}, View::Agents, {I::agents_search_kw_external}},
};
inline bool IsAnnotationEntry(const Searchable& e) { return e.view == View::Annotations || e.hit == CatAnnotations; }
// Rows of « Annotations » that are the chat's own values (no chat compiled in: no row, nothing found).
inline bool IsChatAnnotationEntry(const Searchable& e) { return e.hit == OpensBase || e.hit == NewSiteAgent || e.hit == NewSiteModel || e.hit == NewSitePermissions; }
inline bool IsAgentsEntry(const Searchable& e) { return e.view == View::Agents || e.hit == CatAgents; }
// Case- and accent-insensitive form for matching ("Économiseur" ~ "economiseur").
inline std::wstring Folded(const std::wstring& text) {
    std::wstring out; out.reserve(text.size());
    for (wchar_t c : text) {
        c = static_cast<wchar_t>(towlower(c));
        switch (c) {
        case L'à': case L'â': case L'ä': c = L'a'; break; case L'é': case L'è': case L'ê': case L'ë': c = L'e'; break;
        case L'î': case L'ï': c = L'i'; break; case L'ô': case L'ö': c = L'o'; break; case L'ù': case L'û': case L'ü': c = L'u'; break;
        case L'ç': c = L'c'; break; case L'’': c = L'\''; break; case L'\u2010': case L'\u2011': c = L'-'; break; default: break;   // « e‑mail » typed with a normal or a no-break hyphen
        }
        out += c;
    }
    return out;
}
// Results: title matches first (with the matched span), then keyword matches.
struct SearchResult { const Searchable* entry; size_t at = std::wstring::npos, length = 0; };
// `profiles`: the root lists « Profils »; `vault`: « Gérer les mots de passe » is shown (the vault is active).
inline std::vector<SearchResult> SearchSettings(const std::wstring& query, bool annotations = false, bool importData = true, bool chat = false, bool profiles = true, bool vault = false, bool emails = false) {
    std::vector<SearchResult> titled, keyed; const std::wstring q = Folded(BrowserSettings::TrimText(query));
    if (q.empty()) return {};
    for (const auto& e : SearchIndex) {
        if (!annotations && IsAnnotationEntry(e)) continue;
        if (!chat && (IsAgentsEntry(e) || IsChatAnnotationEntry(e))) continue;
        if (!importData && e.hit == ImportData) continue;   // a private window has no import row
        if ((!profiles && e.hit == CatProfiles) || (!vault && e.hit == ManagePasswords) || (!emails && e.hit == EmailsHit)) continue;   // no row, no result
        const size_t at = Folded(I18n::T(e.title.id)).find(q);
        if (at != std::wstring::npos) titled.push_back({&e, at, q.size()});
        else if (Folded(I18n::T(e.keywords.id)).find(q) != std::wstring::npos) keyed.push_back({&e});
    }
    titled.insert(titled.end(), keyed.begin(), keyed.end());
    if (titled.size() > static_cast<size_t>(Layout::maxResults)) titled.resize(static_cast<size_t>(Layout::maxResults));
    return titled;
}
// Address fields: placeholder, hint, error.
struct FieldText { const wchar_t* placeholder; const wchar_t* hint; const wchar_t* error; };
// The custom search address refused (QC Réglages 7): « %s » missing, or the address itself not usable (spaces, another
// scheme, no site name) — two different fixes, two messages.
inline const wchar_t* CustomSearchError(const std::wstring& typed) { return typed.find(L"%s") == std::wstring::npos ? TR(settings_custom_search_error) : TR(settings_custom_search_invalid); }
inline FieldText FieldTexts(int hit) {
    if (hit == SearchField) return {TR(settings_search_placeholder), L"", L""};
    if (hit == CustomSearchField) return {TR(settings_custom_search_placeholder), TR(settings_custom_search_hint), TR(settings_custom_search_error)};
    return {TR(settings_homepage_placeholder), TR(settings_homepage_hint), TR(settings_homepage_error)};
}
inline const wchar_t* NoSitesDescription() { return TR(settings_no_sites_description); }
inline const wchar_t* SitesNote() { return TR(settings_sites_note); }
// « Effacer toutes les annotations… »: the host shows this confirmation (src/modal.h, A6 vocabulary like
// « Supprimer N favoris ? »): it names the count, focus starts on Annuler, the destructive action is never Entrée.
inline Modal::Spec ClearAnnotationsSpec(std::size_t count) {
    Modal::Spec s; s.kind = Modal::Kind::Generic; s.scope = Modal::Scope::Window; s.automationId = L"ClearAnnotations";
    s.title = AnnotationSettings::ClearTitle(count); s.body = AnnotationSettings::ClearBody(count);
    s.buttons = {Modal::Make(Modal::CancelButton, TR(common_cancel), Modal::Role::Secondary, false, true, true, L"DialogCancel"),
                 Modal::Make(Modal::AcceptButton, AnnotationSettings::ClearAction(count), Modal::Role::Danger, true, false, false, L"DialogClearAnnotations")};
    return s;
}

class Drawer {
public:
    struct Version { std::wstring text; bool checking = false, canCheck = false; };
    struct Hooks {
        std::function<void(Motion::Time)> schedule;                 // display-paced frames
        std::function<void(bool)> closed;                           // true when closed from the keyboard
        std::function<void(BrowserSettings::Change)> changed;       // the state changed: apply + save
        std::function<void()> pickFolder;                           // modal folder picker (may change the state)
        std::function<void(bool keyboard)> managePasswords;          // E8: the vault manager (B05)
        std::function<std::pair<bool, std::size_t>()> vaultInfo;     // E8: {vault active here, account count}
        std::function<std::wstring()> clearOnExitNote;               // « Effacer en quittant »: what it really deletes (depends on the vault)
        std::function<void(bool keyboard)> clearData;               // modal confirmation + clear; `keyboard`: how the row was activated (focus ring)
        std::function<void(bool keyboard)> importData;              // « Importer depuis un navigateur… » (src/browser-import.h); absent: no row
        std::function<void()> checkUpdates;
        std::function<Version()> version;                           // "browser 0.3.x · À jour"
        std::function<void(bool keyboard)> about;                   // the version line opens « À propos de Browser » (A8); absent: plain text
        std::function<std::wstring()> downloadFolder;               // effective folder (default resolved)
        std::function<bool()> reducedMotion;                        // system || setting
        std::function<void(std::function<void(std::vector<BrowserSettings::Site>)>)> loadSites; // async, UI thread
        std::function<void(const std::wstring&, BrowserSettings::Permission, BrowserSettings::PermissionState)> setPermission;
        std::function<void(const std::wstring&)> resetSites;                                       // empty origin: all
        // QC Réglages 1: remove at once and offer « Annuler » 10 s (the host keeps a copy in memory, shows the toast and calls
        // PermissionsUndoEnded); `sites`: how many the list showed. Replaces resetSites when given. undoPermissions: Ctrl+Z.
        std::function<void(const std::wstring& origin, std::size_t sites)> removePermissions;
        std::function<void()> undoPermissions;
        // F6 while « Annuler » stands: focus the toast's button (true when it took it); the drawer stays open while the window
        // that took the activation is `keepOpenFor`'s (the toast), and F6 there brings the focus back.
        std::function<bool()> focusToast; std::function<bool(HWND)> keepOpenFor;
        // QC Réglages 3: the e-mails Browser keeps for the list under a field, most recently used first (false: none to show —
        // a private window, an unreadable file: no row). removeEmails: gone at once, « Annuler » 10 s in the host's toast (false:
        // nothing removed, the host said why); undoEmails: Ctrl+Z. The host calls EmailsUndoEnded.
        std::function<bool(std::vector<std::wstring>&)> emails;
        // Designer 17/12: why the file cannot be used when `emails` said no (1 damaged, 2 newer, 0 neither: the row hides) and
        // its raw detail for the tooltip; « Repartir d'une liste vide » (the drawer reads the file again after it).
        std::function<int(std::wstring& tip)> emailsTrouble; std::function<void()> emailsStartEmpty;
        std::function<bool(const std::vector<std::wstring>&)> removeEmails;
        std::function<void()> undoEmails;
        std::function<int(const std::vector<ContextMenu::Item>&, RECT, bool)> choose;            // modal native menu, 0 = dismissed
        // Réglages › Profils (Paper p-I-0 P02). Empty `profiles` hides the row (private window).
        std::function<std::vector<ProfileItem>()> profiles;
        std::function<Profiles::Profile(const std::wstring&)> profile;                          // full record of one profile
        std::function<bool(const Profiles::Profile&, Profiles::NameError*)> saveProfile;          // name/icon/colour edit
        std::function<Profiles::NameError(const std::wstring& name, const std::wstring& id)> validateProfileName;
        std::function<void(const std::wstring&, bool keyboard)> deleteProfile;                  // P04 confirmation + undo
        std::function<bool()> profilesReadOnly;                                                   // registry not writable: no edit/delete
        // ---- « Annotations » (every hook optional; the section exists only when `annotations` says so).
        // Nothing here touches the store or another app's configuration: the host does, off the UI thread,
        // and answers on the UI thread. See design/annotations-settings.md for the main.cpp wiring.
        std::function<bool()> annotations;                                                         // the annotation mode is compiled in
        std::function<void(std::function<void(std::size_t)>)> countAnnotations;                    // published + drafts (async)
        std::function<void(std::size_t count, bool keyboard)> clearAnnotations;                    // ClearAnnotationsSpec(count), then clear; call AnnotationsChanged()
        std::function<long long()> now;                                                            // UTC seconds (tests); default time()
        // ---- « Agents » (« Ton agent », src/agent-status.h through src/chat-agents-view.h; no « Agents » row without
        // chatAgents). The host calls ChatAgentsChanged() after every change of an agent's status (its listener).
        std::function<AnnotationSettings::ChatAgents()> chatAgents;                                // the status now (cheap, UI thread)
        std::function<void()> refreshChatAgents;                                                    // detect again: the view was opened
        // The row's button, from its click (mouse or keyboard) ONLY: Installer / Réessayer (an install) carry the
        // install's consent (AgentStatus::UserClicked), Se connecter opens the CLI's own sign-in.
        std::function<void(AnnotationSettings::ChatApp, AnnotationSettings::ChatAction)> chatAgentAction;
        std::function<void()> openExternalAgents;                                                   // « Connecter un agent externe »: the MCP window
        // ---- « Annotations » · B (Paper 27IH-0): the chat's OWN remembered values (src/annotation-entry.h; one source of
        // truth with the band and the chat). No row without its hook. The host calls AnnotationSettingsChanged() after every
        // change, wherever it came from (the band's switch, Ctrl+Maj+D, this drawer, the chat's lists read).
        std::function<bool()> chatLayoutComment;                                                    // « S'ouvre en »: Commentaire (true) or Panneau
        std::function<void(bool comment)> setChatLayout;                                            // the band's own switch
        std::function<void(bool keyboard)> openTutorial;                                            // « Revoir le tutoriel »: the tutorial's own entry
        std::function<AnnotationSettings::NewSite()> newSite;                                       // « Pour un nouveau site »: the starting values
        std::function<void(const AnnotationSettings::NewSite&)> setNewSite;
        std::function<AnnotationSettings::Lists(AnnotationSettings::ChatApp)> newSiteLists;         // the chat's model / effort lists for an agent
        // « Langue » (both optional; no row without saveLanguage). savedLanguage: the preference as stored now;
        // saveLanguage: write it (true only once it is on disk). The process keeps its language until restarted.
        std::function<I18n::Locale()> savedLanguage;
        std::function<bool(I18n::Locale)> saveLanguage;
        // The « navigateur par défaut » card (both optional; no card without defaultBrowser or unless it answers 0).
        // defaultBrowser: -1 this copy is not registered with Windows, 0 not the default, 1 the default (read when the
        // drawer opens and when the window comes back to the front). setDefaultBrowser: open Windows' Default apps page.
        std::function<int()> defaultBrowser;
        std::function<void()> setDefaultBrowser;
    };
private:
    HWND hwnd_ = nullptr, owner_ = nullptr;
    Tooltip::Tools tip_;
    Chrome chrome_; Chrome* pc_ = &chrome_; Motion::State motion_;   // pc_: the surface painted (chrome_, or an offscreen one for RenderForTest)
    BrowserSettings::State* state_ = nullptr; Hooks hooks_;
    ID2D1GradientStopCollection* stops_ = nullptr; ID2D1LinearGradientBrush* fade_ = nullptr;
    Lane slide_, plate_, page_;
    static constexpr int MaxDepth = 4;
    std::array<Lane, MaxDepth> scrolls_;       // one per view depth
    std::array<Lane, SwitchCount> switches_, knobPress_;
    std::array<View, MaxDepth> views_{View::Main, View::Main, View::Main, View::Main}; int depth_ = 0; // navigation stack
    // Search: the query typed in the root's field and what it finds.
    std::wstring query_; std::vector<SearchResult> results_; NativeUI::AccentCaret caret_;
    std::vector<BrowserSettings::Site> sites_; bool sitesLoaded_ = false; int site_ = -1; unsigned loadTicket_ = 0;
    // QC Réglages 1: the site whose permissions were just removed, kept for its own page while that page slides away
    // (the list underneath has already lost it). Dropped once the page is still, or when another page is pushed.
    std::vector<BrowserSettings::Site> leavingSite_;
    // QC Réglages 1: a removal waiting for its « Annuler » (its sentence, wrapped), the rows leaving, the rows coming back.
    bool removalPending_ = false; std::vector<std::wstring> removedLines_; Lane removedFade_, ghost_; std::vector<BrowserSettings::Site> ghostSites_;
    bool sitesEnterPending_ = false, sitesEntering_ = false; Motion::Time sitesEnterAt_{};
    float SitesEnterMs(Motion::Time now) const { return sitesEntering_ ? std::chrono::duration<float, std::milli>(now - sitesEnterAt_).count() : -1.f; }
    bool SitesEnterMoving(Motion::Time now) const { const float ms = SitesEnterMs(now); return ms >= 0 && ms < (Reduced() ? Downloads::Reveal::fade.count() : Downloads::Reveal::enter.count() + Downloads::Reveal::stagger.count() * static_cast<float>(sites_.size())); }
    void StartRemoval(const std::wstring& text) {
        const auto now = Motion::Now(); removalPending_ = true; sitesEnterPending_ = sitesEntering_ = false;
        if (!pc_->RenderTarget()) pc_->Resize();
        removedLines_ = Wrap(text, Layout::rowRight - Layout::textLeft);
        removedFade_.Snap(0); removedFade_.Set(1, now, Reduced() ? Motion::Milliseconds(0) : Downloads::Reveal::exit, Downloads::Reveal::fade);
        Announce(TRF(settings_permissions_undo_hint, text));   // polite, once
    }
    // « Annotations »: what the host last said, read when the section (or the root) is shown.
    unsigned countTicket_ = 0;
    std::size_t annotationCount_ = SIZE_MAX;
    // « Annotations » · B: the chat's layout (-1: no row), the new-site choices and the lists of their agent, the B value rows'
    // values and wrapped titles; `opens_` carries the cards' border from one to the other (0 Commentaire … 1 Panneau).
    int layout_ = -1; AnnotationSettings::NewSite newSite_; AnnotationSettings::Lists lists_;
    std::map<int, std::wstring> bValues_; std::map<int, std::vector<std::wstring>> bTitles_;
    Lane opens_;
    // « Agents »: the chat agents' status as last read, its wrapped lines, the two notes.
    AnnotationSettings::ChatAgents chatAgents_;
    std::array<std::vector<std::wstring>, AnnotationSettings::ChatAppCount> chatLines_, chatNotes_;
    std::array<DownloadIcon::Model, AnnotationSettings::ChatAppCount> installIcons_;   // « Installation… »: the Downloads button's morph
    // An install's end (audit #11): the download icon fades into the state's own icon in 150 ms — the simple check of « Prêt »
    // (design decision of 15 Dec 2026: never the Downloads button's circled check), or the error icon; 0 none, 1 success, 2 failure.
    std::array<int, AnnotationSettings::ChatAppCount> installEnd_{}; std::array<Motion::Time, AnnotationSettings::ChatAppCount> installEndAt_{};
    static constexpr float InstallEndMs = 150;
    // A row whose state changes height glides to it (200 ms, from where it is drawn), the rows under it with it (#12).
    std::array<Lane, AnnotationSettings::ChatAppCount> agentH_; mutable std::array<float, AnnotationSettings::ChatAppCount> agentHValue_{};
    // QC chat 5: a failed row's reason and actions enter and leave with the row's height and their opacity, 150 ms
    // (0.23, 1, 0.32, 1). Leaving, what they were is kept (`underOut_`) and drawn fading while the row glides shut.
    struct UnderShot { bool on = false; std::vector<std::wstring> notes; bool manual = false, manualFirst = false; float from = 0, to = 0; };
    std::array<UnderShot, AnnotationSettings::ChatAppCount> underLast_, underOut_;
    std::vector<std::wstring> paidLines_, externalLines_;
    std::map<const char*, ID2D1PathGeometry*> glyphs_;   // logos and the annotation mark (factory resources)
    float heightOverride_ = 0;                            // RenderForTest: the offscreen page's height (DIP)
    // A first permissions load answered within this grace shows the list (or « Aucun site ») directly.
    static constexpr int loadGraceMs = 250; Motion::Time loadStart_{};
    bool LoadQuiet(Motion::Time now) const { return !sitesLoaded_ && now < loadStart_ + Motion::Milliseconds(loadGraceMs); }
    std::map<int, std::vector<std::wstring>> lines_; std::vector<std::wstring> noSitesLines_, sitesNoteLines_;
    // QC Réglages 3: the e-mails (most recently used first), whether the host can show them, their notes, the rows leaving.
    std::vector<std::wstring> emails_, emailsNoteLines_, emailsOffLines_, emailsEmptyLines_; bool emailsShown_ = false, emailsUndoPending_ = false;
    std::wstring announced_;   // the last sentence said to screen readers (tests)
    int emailsTrouble_ = 0; std::wstring emailsTroubleTip_; std::vector<std::wstring> emailsDamagedLines_[2], emailsNewerLines_[2];   // [0] title, [1] note
    std::vector<std::pair<int, std::wstring>> emailsLeaving_; Lane emailsLeaveA_, emailsLeaveH_;
    void LoadEmails() {
        emails_.clear(); emailsTrouble_ = 0; emailsTroubleTip_.clear();
        emailsShown_ = hooks_.emails && hooks_.emails(emails_);
        if (!emailsShown_) { emails_.clear(); if (hooks_.emailsTrouble) { emailsTrouble_ = hooks_.emailsTrouble(emailsTroubleTip_); emailsShown_ = emailsTrouble_ != 0; } }   // Designer 17/12: the row stays, « Illisible »
    }
    // « Retirer » (one) or « Tout retirer » (all): gone from the store at once (the host keeps a copy for « Annuler »), the
    // rows fade out where they stood (140 ms; reduced: 100 ms) and fold (DrawerMotion::fold; reduced: at once after).
    void RemoveEmails(std::vector<int> which, Motion::Time now) {
        if (!hooks_.removeEmails || which.empty()) return;
        std::vector<std::wstring> values; for (const int i : which) if (i >= 0 && i < static_cast<int>(emails_.size())) values.push_back(emails_[static_cast<size_t>(i)]);
        if (values.empty() || !hooks_.removeEmails(values)) return;   // not removed: the host says why (its toast), the list stays
        emailsLeaving_.clear(); for (const int i : which) emailsLeaving_.push_back({i, emails_[static_cast<size_t>(i)]});
        std::sort(emailsLeaving_.begin(), emailsLeaving_.end());
        for (auto it = emailsLeaving_.rbegin(); it != emailsLeaving_.rend(); ++it) emails_.erase(emails_.begin() + it->first);
        emailsUndoPending_ = true;
        Announce(TRF(settings_permissions_undo_hint, std::wstring(values.size() == 1 ? TR(toast_email_removed) : TR(toast_emails_removed)) + L"."));   // said once, here: the notice stays silent
        emailsLeaveA_.Snap(1); emailsLeaveH_.Snap(1);
        if (Reduced()) { emailsLeaveA_.Set(0, now, Motion::Milliseconds(0), Downloads::Reveal::fade); emailsLeaveH_.Set(0, now, Downloads::Reveal::fade, Motion::Milliseconds(1)); }
        else { emailsLeaveA_.Set(0, now, Motion::Milliseconds(0), Downloads::Reveal::exit); emailsLeaveH_.Set(0, now, Downloads::Reveal::exit, Downloads::DrawerMotion::fold, Downloads::DrawerMotion::foldSpring); }
        if (focus_ && (IsEmail(focus_) || IsEmailRemove(focus_))) focus_ = emails_.empty() ? Back : EmailBase + std::min(which.front(), static_cast<int>(emails_.size()) - 1);
        if (uia_.Listening()) uia_.ChildrenChanged(DrawerKey);
        Repoint(); RefreshTips(); Invalidate(); Schedule(now);
    }

    // Address fields: reveal lanes, a choice waiting for its address, the edit in progress.
    Lane customReveal_, homeReveal_; bool customPending_ = false, homePending_ = false;
    Lane customLines_, homeLines_; mutable float customLinesValue_ = 1, homeLinesValue_ = 1;   // lines under each field (hint or error)
    // QC Réglages 5: the notes that come and go under four rows (« Fermez toutes les fenêtres… », or why the language was not
    // saved) fold their row open on DrawerMotion::fold and fade in gliding 8 DIP down; reduced motion: the height at once, a
    // 100 ms fade (leaving: the fade first, then the height).
    struct NoteLane { Lane h, a; std::vector<std::wstring> lines; bool on = false; };
    static constexpr int NoteHits[] = {LanguageHit, AutoplayHit, ThirdPartyCookies, GrayscaleText};
    std::map<int, NoteLane> noteLanes_; mutable Motion::Time revealNow_{}; mutable bool revealTarget_ = false;
    std::vector<std::wstring> Measured(int key, const wchar_t* text) const { const auto it = lines_.find(key); return it != lines_.end() && !it->second.empty() ? it->second : std::vector<std::wstring>{text}; }
    std::vector<std::wstring> NoteNow(int hit) const {
        if (!state_) return {};
        if (hit == LanguageHit) { if (!hooks_.saveLanguage) return {}; if (languageFailed_) return Measured(LanguageFailedKey, TR(language_save_failed)); return languageSaved_ != I18n::Current() ? Measured(PendingLeadKey, TR(language_pending)) : std::vector<std::wstring>{}; }
        const bool pending = hit == AutoplayHit ? state_->autoplay != launchAutoplay_ : hit == ThirdPartyCookies ? state_->blockThirdPartyCookies != launchCookies_ : state_->grayscaleText != launchGrayscale_;
        if (!pending) return {};
        return hit == AutoplayHit ? Measured(PendingValueKey, TR(language_pending)) : Measured(PendingSwitchKey, TR(language_pending));
    }
    void SyncNotes(Motion::Time now, bool snap = false) {
        for (const int hit : NoteHits) {
            auto& n = noteLanes_[hit]; auto current = NoteNow(hit); const bool on = !current.empty(); if (on) n.lines = std::move(current);
            const float v = on ? 1.f : 0.f;
            if (snap) { n.on = on; n.h.Snap(v); n.a.Snap(v); continue; }
            if (on == n.on) continue;
            n.on = on;
            if (!Reduced()) { n.h.Set(v, now, Motion::Milliseconds(0), Downloads::DrawerMotion::fold, Downloads::DrawerMotion::foldSpring); n.a.Set(v, now, Motion::Milliseconds(0), Downloads::DrawerMotion::fold, Downloads::DrawerMotion::foldSpring); }
            else if (on) { n.h.Snap(1); n.a.Set(1, now, Motion::Milliseconds(0), Downloads::Reveal::fade); }
            else { n.a.Set(0, now, Motion::Milliseconds(0), Downloads::Reveal::fade); n.h.Set(0, now, Downloads::Reveal::fade, Motion::Milliseconds(1)); }
        }
        Invalidate(); Schedule(now);
    }
    // Root footer's layout switch: 1 while a hover / keyboard label shows (the hairline sits 10 DIP higher).
    Lane switchReveal_;
    HWND edit_ = nullptr; int editing_ = 0; RECT editRect_{}; bool editShown_ = false; bool cancelEdit_ = false; HFONT editFont_ = nullptr; UINT editDpi_ = 0;
    HBRUSH editBrush_ = nullptr; COLORREF editBrushColor_ = 0; std::map<int, std::wstring> drafts_; std::map<int, bool> errors_;
    BrowserSettings::Autoplay launchAutoplay_ = BrowserSettings::Autoplay::Muted; bool launchCookies_ = false, launchGrayscale_ = false; // engine flags of this run
    int hover_ = 0, pressed_ = 0, focus_ = 0;
    I18n::Locale languageSaved_ = I18n::Current(); bool languageFailed_ = false;   // « Langue »: preference as saved, last save failed
    int defaultBrowser_ = -1;   // the host's last answer (Hooks::defaultBrowser)
    // The card shows while Browser is registered but not the default, unless « Plus tard » was answered < 30 days ago.
    bool CardDue() const { return defaultBrowser_ == 0 && state_ && BrowserSettings::DefaultBrowserCardDue(*state_, NowSeconds()); }
    bool CardIn(View v) const { return v == View::Main && CardDue(); }
    // « Plus tard » (QC Réglages 5, Paper « Carte par défaut, sortie animée »): the card fades out where it is (150 ms,
    // emphasized) and its buttons stop answering at the click; from 100 ms its block folds away on DrawerMotion::fold
    // (≈ 380 ms), the switch and the version staying at the bottom. Reduced motion: a 100 ms fade, then the size at once
    // and the switch and the version fade in 100 ms at their place. CardShown: drawn (due, or leaving).
    Lane cardFade_, cardFold_; bool cardLeaving_ = false; Motion::Time cardLaterAt_{};
    bool CardLeaving(Motion::Time now) const { return cardLeaving_ && (cardFold_.Moving(now) || cardFold_.Value(now) > .0005f || cardFade_.Moving(now)); }
    bool CardShown(View v) const { return v == View::Main && (CardIn(v) || CardLeaving(Motion::Now())); }
    float CardFold() const { return cardLeaving_ && !CardIn(View::Main) ? Motion::Clamp(cardFold_.Value(Motion::Now())) : 1.f; }
    float CardOpacity() const { return cardLeaving_ && !CardIn(View::Main) ? Motion::Clamp(cardFade_.Value(Motion::Now())) : 1.f; }
    // QC Réglages 18: a drawer under 554 DIP lists the card last; a change of mode (resize, zoom) cross-fades it in 120 ms.
    bool CardInList() const { return Height() < Layout::cardFooterMin; }
    Lane cardSwap_; int cardMode_ = -1;
    float CardSwap() const { return Motion::Clamp(cardSwap_.Value(Motion::Now())); }
    void SyncCardMode(Motion::Time now, bool snap = false) {
        const int mode = CardInList() ? 1 : 0;
        if (!snap && cardMode_ >= 0 && mode != cardMode_ && CardShown(View::Main)) { cardSwap_.Snap(0); cardSwap_.Set(1, now, Motion::Milliseconds(0), Reduced() ? Motion::Milliseconds(0) : Motion::Milliseconds(120), Downloads::Curves::emphasized); }
        else if (snap) cardSwap_.Snap(1);
        cardMode_ = mode;
    }
    // Reduced motion: the switch and the version fade back in at their new place once the size changed.
    float FooterSettle(Motion::Time now) const {
        if (!cardLeaving_ || !Reduced()) return 1;
        const float ms = std::chrono::duration<float, std::milli>(now - cardLaterAt_).count(), fade = static_cast<float>(Downloads::Reveal::fade.count());
        return ms < fade ? 1.f : Motion::Clamp((ms - fade) / fade);
    }
    // Its halftone: the onboarding's renderer and shader (src/onboarding-shaders.h), one layer, the onboarding's loop.
    std::wstring root_; Onboarding::Shaders::Renderer gpu_; bool gpuTried_ = false; Onboarding::Shaders::Layer cardLayer_;
    Motion::Time cardClock_{}; double cardSecondsForTest_ = -1; bool forceSoftwareForTest_ = false;
    ID2D1PathGeometry* cardMask_ = nullptr; ID2D1RadialGradientBrush* cardVeil_ = nullptr; ID2D1LinearGradientBrush* cardGround_ = nullptr; ID2D1RenderTarget* cardBrushes_ = nullptr;
    // Profiles: the list as last read, the profile open in the detail view and its editor block.
    std::vector<ProfileItem> profiles_; int profileIndex_ = -1; std::wstring profileId_; ProfileEditor::Editor editor_;
    std::vector<std::wstring> profileNoteLines_, lastProfileNoteLines_;
    bool LastProfile() const { return profiles_.size() < 2; }
    bool ProfilesReadOnly() const { return hooks_.profilesReadOnly && hooks_.profilesReadOnly(); }
    bool keyboard_ = false, visible_ = false, closing_ = false, tracking_ = false, modal_ = false, animatingPainted_ = false, spinning_ = false;
    int appliedVisible_ = -1, appliedEntered_ = -1, lead_ = 0; RECT appliedOwner_{}, appliedWindow_{};
    Motion::Time spinStart_{}, landStart_{};
    // Update spinner: a constant counter-clockwise turn while a check runs. When
    // it ends, the glyph keeps its speed and eases into the next full turn (cubic
    // Hermite: the spin's velocity in, zero out), so it settles on its rest pose.
    bool landing_ = false; float landFrom_ = 0, landDistance_ = 0, landSeconds_ = 0;
    static constexpr float spinSpeed = 360.f * 1000 / Timing::spin.count(); // degrees per second
    float Seconds(Motion::Time from, Motion::Time to) const { return static_cast<float>(std::chrono::duration<double>(to - from).count()); }
    bool Landing(Motion::Time now) const { return landing_ && Seconds(landStart_, now) < landSeconds_; }
    bool Spinning(Motion::Time now) const { return !Reduced() && (spinning_ || Landing(now)); }
    float SpinDegrees(Motion::Time now) const {
        if (spinning_) return std::fmod(Seconds(spinStart_, now) * spinSpeed, 360.f);
        if (!Landing(now)) return 0;
        const float u = Motion::Clamp(Seconds(landStart_, now) / landSeconds_), u2 = u * u, u3 = u2 * u;
        return std::fmod(landFrom_ + (3 * u2 - 2 * u3) * landDistance_ + (u - 2 * u2 + u3) * spinSpeed * landSeconds_, 360.f);
    }
    void SetChecking(bool checking, Motion::Time now) {
        if (checking && !spinning_) { spinStart_ = now - std::chrono::duration_cast<Motion::Clock::duration>(std::chrono::duration<double>(SpinDegrees(now) / spinSpeed)); landing_ = false; }
        else if (!checking && spinning_ && !Reduced()) {
            landFrom_ = SpinDegrees(now); landDistance_ = 360 - landFrom_;
            if (landDistance_ < 60) landDistance_ += 360; // too close to rest to brake smoothly: one more turn
            landSeconds_ = std::clamp(2 * landDistance_ / spinSpeed, .25f, .7f); landStart_ = now; landing_ = true;
        }
        spinning_ = checking;
    }
    bool* SwitchField(int hit) const {
        if (!state_) return nullptr;
        switch (hit) {
        case RestoreTabs: return &state_->restoreTabs; case AskWhere: return &state_->askWhereToSave; case ReduceMotion: return &state_->reduceMotion;
        case Suggestions: return &state_->searchSuggestions; case Passwords: return &state_->passwords; case Autofill: return &state_->autofill;
        case ClearOnExit: return &state_->clearOnExit; case ConfirmClose: return &state_->confirmCloseTabs; case CloseWithLastTab: return &state_->closeWithLastTab;
        case AdBlock: return &state_->adBlock; case HttpsOnly: return &state_->httpsOnly; case ThirdPartyCookies: return &state_->blockThirdPartyCookies;
        case MemorySaver: return &state_->memorySaver; case MuteBackground: return &state_->muteBackground;
        case GrayscaleText: return &state_->grayscaleText; case FocusModeHit: return &state_->focusMode; default: return nullptr;
        }
    }
    static BrowserSettings::Change SwitchChange(int hit) {
        using C = BrowserSettings::Change;
        switch (hit) {
        case RestoreTabs: return C::RestoreTabs; case AskWhere: return C::AskWhereToSave; case ReduceMotion: return C::ReduceMotion;
        case Suggestions: return C::SearchSuggestions; case Passwords: return C::Passwords; case Autofill: return C::Autofill;
        case ConfirmClose: return C::ConfirmCloseTabs; case CloseWithLastTab: return C::CloseWithLastTab; case AdBlock: return C::AdBlock;
        case HttpsOnly: return C::HttpsOnly; case ThirdPartyCookies: return C::ThirdPartyCookies; case MemorySaver: return C::MemorySaver;
        case MuteBackground: return C::MuteBackground; case GrayscaleText: return C::GrayscaleText;
        case FocusModeHit: return C::FocusMode; default: return C::ClearOnExit;
        }
    }
    bool SwitchValue(int hit) const { auto* f = SwitchField(hit); return f && *f; }
    bool AnnotationsOn() const { return hooks_.annotations && hooks_.annotations(); }
    bool ChatOn() const { return static_cast<bool>(hooks_.chatAgents); }
    bool NewSiteOn() const { return hooks_.newSite && hooks_.setNewSite && hooks_.newSiteLists; }
    long long NowSeconds() const { return hooks_.now ? hooks_.now() : static_cast<long long>(std::time(nullptr)); }
    bool Reduced() const { return motion_.ReducedMotion(); }
    float Dpi() const { return static_cast<float>(GetDpiForWindow(hwnd_ ? hwnd_ : owner_)); }
    int Px(float dip) const { return static_cast<int>(std::lround(dip * Dpi() / 96.f)); }
    int OwnerPx(float dip) const { return static_cast<int>(std::lround(dip * GetDpiForWindow(owner_) / 96.f)); }
    float Height() const { if (heightOverride_ > 0) return heightOverride_; RECT r{}; if (hwnd_) GetClientRect(hwnd_, &r); return r.bottom * 96.f / Dpi(); }
    View Current() const { return views_[depth_]; }
    // The footer's version line (every view but Sites / Site / Profile): top of its 24 DIP slot; an entry to
    // « À propos de Browser » when the host gives the hook and there is a version to show.
    float VersionTop() const { return Height() - Layout::padBottom - Layout::slot; }
    bool VersionIn(View view) const { return view != View::Profile && view != View::Sites && view != View::Site && view != View::Emails; }
    bool AboutOn() const { return hooks_.about && hooks_.version && !hooks_.version().text.empty(); }
    int DepthOf(View v) const { for (int d = depth_; d >= 0; --d) if (views_[d] == v) return d; return -1; }
    bool Searching() const { return !BrowserSettings::TrimText(query_).empty(); }
    // Footer height per view (DIP): main = clear + version; sites = note + "Tout retirer"; site = one danger row.
    float FooterHeight(View v) const {
        if (v == View::Profile) { const auto& note = LastProfile() ? lastProfileNoteLines_ : profileNoteLines_; return 1 + 12 + note.size() * Layout::descriptionLine + 8 + Layout::row + Layout::padBottom; }
        if (v == View::Emails) return 1 + 12 + emailsNoteLines_.size() * 20 + 8 + Layout::row + Layout::padBottom;   // QC Réglages 3: note + « Tout retirer »
        return v == View::Sites ? 1 + 12 + 40 + 8 + Layout::row + Layout::padBottom : v == View::Site ? 1 + 12 + Layout::row + Layout::padBottom : Layout::footer + (CardShown(v) && !CardInList() ? Layout::CardBlock(CardLines().size()) * CardFold() : 0) + SwitchHeight(v);
    }
    // Root footer's layout switch (Val's « Atelier » boards): the root view only, under the « navigateur par défaut »
    // card when it shows, above the version line. Selected segment = the « Position des onglets » setting.
    bool SwitchIn(View v) const { return v == View::Main && state_ != nullptr; }
    float SwitchReveal(Motion::Time now) const { return switchReveal_.Value(now); }
    float SwitchHeight(View v) const { return SwitchIn(v) ? Layout::switchBlock + Layout::switchLabelGrow * SwitchReveal(Motion::Now()) : 0.f; }
    int SwitchSelected() const { return state_ ? std::clamp(static_cast<int>(state_->tabsPosition), 0, BrowserSettings::TabsPositionCount - 1) : 0; }
    // The segment whose label shows: the hovered one, else the keyboard-focused one; -1 for none.
    int SwitchLabelIndex() const { return IsLayoutSwitch(hover_) ? hover_ - LayoutSwitchBase : keyboard_ && IsLayoutSwitch(focus_) ? focus_ - LayoutSwitchBase : -1; }
    // Pointer: the whole control answers (padding and the 2 DIP gaps go to the nearest segment), so the label never
    // blinks between two segments.
    int SwitchAt(float x, float y) const {
        const auto c = Layout::SwitchControl(VersionTop());
        if (x < c.left || x >= c.right || y < c.top || y >= c.bottom) return -1;
        for (int k = 0; k < BrowserSettings::TabsPositionCount - 1; ++k) if (x < (Layout::SwitchSegment(VersionTop(), k).right + Layout::SwitchSegment(VersionTop(), k + 1).left) / 2) return k;
        return BrowserSettings::TabsPositionCount - 1;
    }
    void SyncSwitchLabel(Motion::Time now) {
        const float target = SwitchIn(Current()) && SwitchLabelIndex() >= 0 ? 1.f : 0.f;
        // The hover fade's 120 ms (Motion::Interaction), so the hairline moves with the label; reduced motion: at once.
        if (target != switchReveal_.Target()) switchReveal_.Set(target, now, Motion::Milliseconds(0), Reduced() ? Motion::Milliseconds(0) : Motion::Milliseconds(120), Downloads::Curves::emphasized);
    }
    float ViewBottom(View v) const { return Height() - FooterHeight(v); }
    LayoutInput Input() const {
        LayoutInput in; in.lines = &lines_;
        if (state_) { std::wstring f = FolderText(hooks_.downloadFolder ? hooks_.downloadFolder() : state_->downloadFolder); if (f.rfind(L"…\\", 0) == 0) f = f.substr(2); in.folderName = f; } in.noSitesLines = noSitesLines_;   // i18n-exempt: path elision mark
        in.customReveal = customRevealValue_; in.homeReveal = homeRevealValue_; in.customLines = customLinesValue_; in.homeLines = homeLinesValue_;
        for (const auto& [hit, n] : noteLanes_) { NoteFold f; f.lines = n.lines; f.h = revealTarget_ ? n.h.Target() : n.h.Value(revealNow_); f.a = revealTarget_ ? n.a.Target() : n.a.Value(revealNow_); if (f.h <= 0 && f.a <= 0 && !n.on) f.lines.clear(); in.noteFold[hit] = std::move(f); }
        in.language = static_cast<bool>(hooks_.saveLanguage); in.languageSaved = languageSaved_; in.languageFailed = languageFailed_;
        in.autoplayPending = state_ && state_->autoplay != launchAutoplay_;
        in.cookiesPending = state_ && state_->blockThirdPartyCookies != launchCookies_;
        in.grayscalePending = state_ && state_->grayscaleText != launchGrayscale_;
        in.profiles = &profiles_; in.editorHeight = editor_.Height();
        in.state = state_; in.sites = &sites_; in.sitesLoaded = sitesLoaded_; in.sitesQuiet = LoadQuiet(Motion::Now()); in.site = site_;
        in.annotations = AnnotationsOn();
        in.chat = ChatOn(); in.chatAgents = &chatAgents_; in.chatLines = chatLines_; in.chatNotes = chatNotes_; in.paidLines = paidLines_; in.externalLines = externalLines_; in.chatHeights = agentHValue_;
        in.annotationCount = annotationCount_;
        in.layout = layout_; in.tutorial = static_cast<bool>(hooks_.openTutorial); in.newSite = NewSiteOn(); in.bValues = bValues_; in.bTitles = bTitles_;
        in.importData = static_cast<bool>(hooks_.importData);
        in.emailsShown = emailsShown_; in.emails = &emails_; in.emailsTrouble = emailsTrouble_; { const auto* t = emailsTrouble_ == 1 ? emailsDamagedLines_ : emailsNewerLines_; in.emailsTroubleTitle = t[0]; in.emailsTroubleNote = t[1]; } in.emailsCanCheck = hooks_.version && hooks_.checkUpdates && hooks_.version().canCheck; in.autofillOff = state_ && !state_->autofill; in.emailsOffLines = emailsOffLines_; in.emailsEmptyLines = emailsEmptyLines_;
        if (!emailsLeaving_.empty()) { in.emailsLeaveA = revealTarget_ ? emailsLeaveA_.Target() : emailsLeaveA_.Value(revealNow_); in.emailsLeaveH = revealTarget_ ? emailsLeaveH_.Target() : emailsLeaveH_.Value(revealNow_); if (in.emailsLeaveH > .001f || in.emailsLeaveA > .002f) in.emailsLeaving = emailsLeaving_; }
        if (removalPending_) { in.removedLines = removedLines_; in.removedAlpha = revealTarget_ ? 1.f : removedFade_.Value(revealNow_); }
        if (!ghostSites_.empty()) { const float g = revealTarget_ ? ghost_.Target() : ghost_.Value(revealNow_); if (g > .002f) { in.ghost = &ghostSites_; in.ghostAlpha = g; } }
        in.sitesEnterMs = revealTarget_ ? -1.f : SitesEnterMs(revealNow_); in.reduced = Reduced();
        in.card = CardShown(View::Main) && CardInList(); if (in.card) { in.cardLines = CardLines().size(); in.cardFold = CardFold(); in.cardOpacity = CardOpacity() * CardSwap(); }
        if (hooks_.vaultInfo) { const auto v = hooks_.vaultInfo(); in.vaultManager = v.first; in.vaultCount = v.second; } return in;
    }
    mutable float customRevealValue_ = 0, homeRevealValue_ = 0;
    void Reveals(Motion::Time now, bool target) const {
        revealNow_ = now; revealTarget_ = target;
        customRevealValue_ = target ? customReveal_.Target() : customReveal_.Value(now);
        homeRevealValue_ = target ? homeReveal_.Target() : homeReveal_.Value(now);
        customLinesValue_ = target ? customLines_.Target() : customLines_.Value(now); homeLinesValue_ = target ? homeLines_.Target() : homeLines_.Value(now);
        for (size_t i = 0; i < agentH_.size(); ++i) agentHValue_[i] = target ? agentH_[i].Target() : agentH_[i].Value(now);
    }
    LayoutInput InputFor(View v) const { LayoutInput in = Input(); if (v == View::Site && !leavingSite_.empty()) { in.sites = &leavingSite_; in.site = 0; } return in; }
    std::wstring SiteTitle() const { return !leavingSite_.empty() ? Host(leavingSite_.front().origin) : site_ >= 0 && site_ < static_cast<int>(sites_.size()) ? Host(sites_[site_].origin) : L""; }
    std::vector<Slot> Slots(View v, Motion::Time now, bool target = false) const {
        const int d = std::max(0, DepthOf(v)); Reveals(now, target);
        return ContentSlots(v, InputFor(v), target ? scrolls_[d].Target() : scrolls_[d].Value(now));
    }
    float MaxScroll(View v, Motion::Time now, bool target) const {
        float bottom = 0; Reveals(now, target); ContentSlots(v, InputFor(v), 0, &bottom);
        return std::max(0.f, bottom + Layout::groupGap - ViewBottom(v));
    }
    int SelectedIndex() const { return state_ ? static_cast<int>(state_->engine) : 0; }
    // Selection plate: content y of the selected row (animated), unscrolled.
    float EngineTop(int index) const {
        Reveals(Motion::Now(), true);
        for (const auto& s : ContentSlots(View::Engine, Input(), 0)) if (s.kind == Kind::Engine && s.index == index) return s.top;
        return Layout::viewTop + Layout::label + Layout::rowGap; // hidden engine: tucked under the first row
    }
    template<class T> static void Drop(T*& p) { if (p) { p->Release(); p = nullptr; } }
    void PushOpacity(float opacity) {
        ID2D1Layer* layer = nullptr; auto* t = pc_->RenderTarget();
        if (FAILED(t->CreateLayer(&layer))) return;
        t->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), opacity), layer);
        layer->Release();
    }
    void Fill(Design::Box b, float radius, float r, float g, float bl, float a) {
        auto* brush = pc_->SolidBrush(); brush->SetColor(D2D1::ColorF(r, g, bl, a));
        pc_->RenderTarget()->FillRoundedRectangle(D2D1::RoundedRect({b.left, b.top, b.right, b.bottom}, radius, radius), brush);
    }
    void White(Design::Box b, float radius, float a) { if (a > .001f) Fill(b, radius, 1, 1, 1, a); }
    static D2D1_RECT_F R(Design::Box b) { return {b.left, b.top, b.right, b.bottom}; }
    Motion::InteractionVisual Interaction(int hit, Motion::Time now) const { return motion_.Visual(hit, now); }
    // Balanced wrap (CSS text-wrap: balance): the greedy line count, at the
    // narrowest width that keeps it, so lines come out even instead of a short last one.
    // `size`: the text's DIP size (14: descriptions, tracked -1 %; 12 / 13: the « Agents » status lines and note, untracked).
    std::vector<std::wstring> Wrap(const std::wstring& text, float width, float size = 14, bool medium = false) const {
        auto lines = Greedy(text, width, size, medium);
        if (lines.size() < 2) return lines;
        float lo = width / lines.size(), hi = width;
        for (int k = 0; k < 10 && hi - lo > .5f; ++k) { const float mid = (lo + hi) / 2; if (Greedy(text, mid, size, medium).size() == lines.size()) hi = mid; else lo = mid; }
        return Greedy(text, hi, size, medium);
    }
    // `tracked` false: Réglages › Annotations · B's 14/18 lines, drawn without tracking (Paper 27IH-0).
    std::vector<std::wstring> Greedy(const std::wstring& text, float width, float size = 14, bool medium = false, bool tracked = true) const {
        std::vector<std::wstring> lines; std::wstring line, word; const float tracking = tracked && size >= 14 ? -.01f * size : 0.f;
        for (size_t i = 0; i <= text.size(); ++i) {
            if (i < text.size() && text[i] != L' ') { word += text[i]; continue; }
            if (word.empty()) continue;
            const std::wstring candidate = line.empty() ? word : line + L" " + word;
            if (!line.empty() && pc_->TextWidth(candidate, size, medium, false, tracking) > width) { lines.push_back(line); line = word; } else line = candidate;
            word.clear();
        }
        if (!line.empty()) lines.push_back(line);
        return lines;
    }
    void MeasureDescriptions() {
        if (!pc_->RenderTarget()) pc_->Resize();
        lines_.clear();
        for (const auto& [hit, text] : Descriptions) lines_[hit] = Wrap(I18n::T(text.id), Layout::descriptionWidth);
        if (state_) lines_[FocusModeHit] = Wrap(FocusModeNote(state_->tabsPosition), Layout::descriptionWidth);
        noSitesLines_ = Wrap(NoSitesDescription(), Layout::rowRight - 8 - Layout::textLeft);
        if (hooks_.clearOnExitNote) lines_[ClearOnExit] = Wrap(hooks_.clearOnExitNote(), Layout::descriptionWidth);
        sitesNoteLines_ = Wrap(SitesNote(), Layout::rowRight - Layout::textLeft - 4);
        emailsNoteLines_ = Wrap(TR(settings_emails_note), Layout::rowRight - Layout::textLeft - 4);   // QC Réglages 3
        emailsOffLines_ = Wrap(TR(settings_emails_off), Layout::slotRight + 1 - Layout::textLeft); emailsEmptyLines_ = Wrap(TR(settings_emails_empty_note), Layout::slotRight + 1 - Layout::textLeft);
        emailsDamagedLines_[0] = Wrap(TR(settings_emails_damaged_title), Layout::rowRight - Layout::textLeft, 16); emailsDamagedLines_[1] = Wrap(TR(settings_emails_damaged_note), Layout::slotRight + 1 - Layout::textLeft);
        emailsNewerLines_[0] = Wrap(TR(settings_emails_newer_title), Layout::rowRight - Layout::textLeft, 16); emailsNewerLines_[1] = Wrap(TR(settings_emails_newer_note), Layout::slotRight + 1 - Layout::textLeft);
        profileNoteLines_ = Wrap(TR(settings_profile_delete_note), Layout::rowRight - Layout::textLeft - 4);
        lastProfileNoteLines_ = Wrap(TR(settings_last_profile_note), Layout::rowRight - Layout::textLeft - 4);
        lines_[LanguageFailedKey] = Wrap(TR(language_save_failed), Layout::rowRight - 8 - Layout::nameLeft);   // under « Langue »'s label (x 44 .. 312)
        lines_[PendingLeadKey] = Wrap(TR(language_pending), Layout::rowRight - 8 - Layout::nameLeft);
        lines_[PendingValueKey] = Wrap(TR(language_pending), Layout::rowRight - 8 - Layout::textLeft);
        lines_[PendingSwitchKey] = Wrap(TR(language_pending), Layout::descriptionWidth);
        // Réglages › Annotations · B: its notes and descriptions break like Paper's text (greedy, untracked 14/18).
        lines_[ShortcutsNoteKey] = Greedy(AnnotationSettings::ShortcutsNote(), Layout::bWidth, 14, false, false);
        lines_[NewSiteNoteKey] = Greedy(TR(annotations_new_site_note), Layout::bWidth, 14, false, false);
        lines_[SentHit] = Greedy(TR(annotations_sent_row_note), Layout::bDescription, 14, false, false);
        { int k = 0; for (const auto id : AnnotationSettings::SentLines) lines_[SentLineKey(k++)] = Greedy(I18n::T(id), Layout::bWidth, 14, false, false); }
        lines_[SentNoteKey] = Greedy(TR(annotations_sent_never_html), Layout::bWidth, 14, false, false);
        MeasureB();
        paidLines_ = Greedy(TR(agents_settings_paid_note), Layout::agentNoteWidth, 13);   // the board breaks it greedily (« … payant / (Pro, … »)
        externalLines_ = Wrap(TR(agents_settings_external_note), Layout::Chevron(0).left - 8 - Layout::textLeft);
        lines_[TabsLayoutBase] = Wrap(TR(settings_tabs_position_note), Layout::slotRight - Layout::textLeft);
        MeasureChat();
    }
    // « Agents »: the state (after its icon) and the note wrap in the text column, 10 DIP before the row's button.
    // `glide`: a new status while « Agents » is on screen — each row glides to its new height (#12); otherwise at once.
    void MeasureChat(bool glide = false) {
        if (!pc_->RenderTarget()) pc_->Resize();
        namespace AS = AnnotationSettings; const auto now = Motion::Now();
        for (int i = 0; i < AS::ChatAppCount; ++i) {
            const auto& a = chatAgents_[AS::ChatAppAt(i)]; const auto action = AS::ChatActionFor(a); const size_t k = static_cast<size_t>(i);
            const bool under = AS::ChatUnder(a);   // QC chat 5: the actions are under the reason, the text runs to the row's end
            const float right = under ? Layout::agentRight : Layout::agentRight - (action == AS::ChatAction::None ? 0.f : ChatButtonWidth(AS::ChatActionLabel(action)) + Layout::agentGap);
            const float icon = AS::ChatIconFor(a) == AS::ChatIcon::None ? 0.f : Layout::agentIcon + Layout::agentIconGap;
            chatLines_[k] = Wrap(AS::ChatStatusText(a), right - Layout::agentText - icon, 13, true);
            const auto note = AS::ChatNote(a);
            chatNotes_[k] = note.empty() ? std::vector<std::wstring>{} : Greedy(note, right - Layout::agentText, 13);
            // the row's height as ContentSlots lays it out (one state line at least, the note, the link)
            const float h = under ? Layout::AgentRowUnder(std::max<size_t>(1, chatLines_[k].size()), chatNotes_[k].size())
                                  : Layout::AgentRow(std::max<size_t>(1, chatLines_[k].size()), chatNotes_[k].size() + (AS::ChatManualLink(a) ? 1 : 0));
            const bool cross = glide && agentH_[k].Target() > 0 && under != underLast_[k].on;   // QC chat 5: into or out of a failure
            if (cross && !under) underOut_[k] = UnderShot{true, underLast_[k].notes, underLast_[k].manual, underLast_[k].manualFirst, agentH_[k].Value(now), h};
            else if (under) underOut_[k] = UnderShot{};
            if (glide && agentH_[k].Target() > 0) agentH_[k].Set(h, now, Motion::Milliseconds(0), Motion::Milliseconds(cross ? 150 : 200), cross ? Downloads::Bezier{.23f, 1, .32f, 1} : Downloads::Curves::emphasized);
            else { agentH_[k].Snap(h); underOut_[k] = UnderShot{}; }
            underLast_[k] = under ? UnderShot{true, chatNotes_[k], AS::ChatManualLink(a), AS::ChatManualLink(a) && a.manualFirst, 0, h} : UnderShot{};
        }
    }
    // A vector glyph (Paper path, its own viewBox) fitted in `box` at `size` DIP.
    void PaintGlyph(const AnnotationSettings::Glyph& g, Design::Box box, float size, D2D1_COLOR_F color, float rotation = 0) {
        auto* t = pc_->RenderTarget(); auto* brush = pc_->SolidBrush(); if (!t || !brush) return;
        auto& geometry = glyphs_[g.d];
        if (!geometry) { ID2D1Factory* f = nullptr; t->GetFactory(&f); geometry = DialogKit::SvgGeometry(f, g.d); if (f) f->Release(); }
        if (!geometry) return;
        const float k = size / std::max(g.w, g.h), x = (box.left + box.right) / 2 - (g.x + g.w / 2) * k, y = (box.top + box.bottom) / 2 - (g.y + g.h / 2) * k;
        D2D1_MATRIX_3X2_F base; t->GetTransform(&base);
        const auto turn = rotation != 0 ? D2D1::Matrix3x2F::Rotation(rotation, {(box.left + box.right) / 2, (box.top + box.bottom) / 2}) : D2D1::Matrix3x2F::Identity();
        t->SetTransform(D2D1::Matrix3x2F::Scale(k, k) * D2D1::Matrix3x2F::Translation(x, y) * turn * base);
        brush->SetColor(color); t->FillGeometry(geometry, brush); t->SetTransform(base);
    }

    // Ghost icon button (14 DIP glyph at 70%, shared button radius): fills and brightens on hover.
    void IconButton(const wchar_t* icon, Design::Box box, int hit, Motion::Time now, float rotation = 0, bool enabled = true) {
        auto* t = pc_->RenderTarget(); const auto v = Interaction(hit, now);
        const float h = enabled ? v.hover : 0, p = enabled ? v.press : 0;
        if (h > 0 || p > 0) {
            const float c = Design::Surface::canvas, hovered = c + (Design::Surface::hover - c) * h, fill = hovered + (Design::Surface::pressed - hovered) * p;
            pc_->Round(R(box), Design::Radius::button, fill);
        }
        if (focus_ == hit) pc_->FocusRing(R(box), Design::Radius::button);
        D2D1_MATRIX_3X2_F base; t->GetTransform(&base);
        if (rotation != 0) t->SetTransform(D2D1::Matrix3x2F::Rotation(rotation, {(box.left + box.right) / 2, (box.top + box.bottom) / 2}) * base);
        // Full-opacity 14 px masks (the regular icons bake in 50% at 16 px): Paper's exact 70%, crisp bold strokes.
        const float size = 14 * Motion::PressScale(p, Reduced(), enabled), a = enabled ? .7f + .3f * h : Design::Text::disabled;
        pc_->TintedIcon((std::wstring(icon) + L"-mask").c_str(), R(box), size, D2D1::ColorF(1, 1, 1, a));
        t->SetTransform(base);
    }
    // Opaque equivalent of `amount` white over the canvas: row fills never stack
    // translucent layers where the selection plate crosses a hovered row.
    static float Tint(float amount) { const float c = Design::Surface::canvas; return c + (1 - c) * amount; }
    static constexpr float hoverTint = .04f, pressTint = .03f, plateTint = .04f;
    void RowSurface(Design::Box box, int hit, Motion::Time now) {
        if (!hit) return;
        const auto v = Interaction(hit, now); const float amount = hoverTint * v.hover + pressTint * v.press;
        if (amount > .0005f) pc_->Round(R(box), Design::Radius::control, Tint(amount));
    }
    void RowFocus(Design::Box box, int hit) { if (focus_ == hit) pc_->FocusRing(R(box), Design::Radius::control); }
    void Label16(const std::wstring& text, float left, float top, float right, float opacity) { pc_->Text(text, {left, top, right, top + 20}, 16, opacity, false, false, -.16f); }
    void Label14(const std::wstring& text, float left, float top, float right, float opacity, float height = 18) { pc_->Text(text, {left, top, right, top + height}, 14, opacity, false, false, -.14f); }
    // The engine's own favicon (assets\engines\<key>.png), dimmed like its name until selected.
    void EngineTile(int index, float y, float strength) {
        const auto box = Layout::Icon(y);
        if (static_cast<Engine>(index) == Engine::Custom) { pc_->TintedIcon(L"favicon-mask", R(box), 16, D2D1::ColorF(1, 1, 1, .6f + .3f * strength)); return; }
        const std::string key = BrowserSettings::Info(static_cast<Engine>(index)).key;
        if (auto* favicon = pc_->AssetBitmap(L"engines\\" + std::wstring(key.begin(), key.end()) + L".png")) {
            pc_->RenderTarget()->DrawBitmap(favicon, R(box), .75f + .25f * strength, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            return;
        }
        White(box, 4, .7f + .3f * strength);
    }
    void EngineRow(const Slot& s, Motion::Time now) {
        RowFocus(Layout::Row(s.top), s.hit);
        const float plateTop = plate_.Value(now), closeness = Motion::Clamp(1 - std::abs(plateTop - (s.top + paintScroll_)) / Layout::pitch);
        EngineTile(s.index, s.top, closeness);
        pc_->Text(BrowserSettings::Info(static_cast<Engine>(s.index)).name, {Layout::nameLeft, s.top, Layout::slotRight - Layout::slot - 4, s.top + Layout::row}, 16, .7f + .3f * closeness, false, false, -.16f);
    }
    float paintScroll_ = 0; // scroll of the view being painted (the plate rides on it)
    // Leading glyph of a root row: full-opacity 16 DIP mask at Paper's 70%, brighter on hover.
    void Lead(const Slot& s, float hover) {
        if (s.icon) pc_->TintedIcon(s.icon, R(Layout::Icon(s.top)), 16, D2D1::ColorF(1, 1, 1, .7f + .2f * hover));
        else if (s.path) pc_->PathGlyph(s.path, R(Layout::Icon(s.top)), 16, D2D1::ColorF(1, 1, 1, .7f + .2f * hover));
        else if (s.glyph) PaintGlyph(*s.glyph, Layout::Icon(s.top), 14, D2D1::ColorF(1, 1, 1, .7f + .2f * hover)); // the mark at the masks' optical size
    }
    // « Agents » › a chat agent (Paper « Réglages › Agents », Designer's answer): logo tile, name over its state (icon +
    // words), the note / « Installer moi-même ↗ » under it, then the row's one button.
    static D2D1_COLOR_F Rgb(unsigned c, float a = 1) { return D2D1::ColorF(((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f, a); }
    static D2D1_COLOR_F Of(Design::Rgb c, float a = 1) { return D2D1::ColorF(c.r, c.g, c.b, a); }
    float ChatButtonWidth(const std::wstring& label) const { return std::ceil(pc_->TextWidth(label, 13, true)) + 2 * Layout::agentButtonPad; }
    Design::Box AgentAction(const Slot& s) const { return s.under ? UnderRetry(s) : Layout::AgentButton(s.top, s.height, ChatButtonWidth(s.value)); }
    // QC chat 5: a failed row (or one gliding shut from it) keeps its text at the top; its actions line under the reason.
    bool Leaving(const Slot& s) const { const size_t k = static_cast<size_t>(s.index); return s.kind == Kind::Agent && !s.under && k < underOut_.size() && underOut_[k].on && agentH_[k].Moving(Motion::Now()); }
    float ActsTop(const Slot& s, size_t notes) const { return s.top + Layout::agentPad + 22 + s.lines.size() * Layout::agentStatus + (notes ? Layout::agentExtraGap + notes * Layout::agentExtraLine : 0.f) + Layout::agentActsGap; }
    Design::Box UnderManual(const Slot& s, size_t notes, bool manualFirst) const {
        const float t = ActsTop(s, notes);
        if (manualFirst) return {Layout::agentText, t, Layout::agentText + ChatButtonWidth(TR(agents_manual_install)), t + Layout::agentButton};
        const auto retry = UnderRetry(s, notes, false); const float tt = t + (Layout::agentButton - Layout::agentExtraLine) / 2;
        return {retry.right + Layout::agentLinkGap, tt, retry.right + Layout::agentLinkGap + std::ceil(pc_->TextWidth(TR(agents_manual_install), 13, true)), tt + Layout::agentExtraLine};
    }
    Design::Box UnderRetry(const Slot& s, size_t notes, bool manualFirst) const {
        const float t = ActsTop(s, notes), x = manualFirst ? UnderManual(s, notes, true).right + Layout::agentButtonsGap : Layout::agentText;
        return {x, t, x + ChatButtonWidth(s.under && !s.value.empty() ? s.value : std::wstring(TR(agents_action_retry))), t + Layout::agentButton};
    }
    Design::Box UnderRetry(const Slot& s) const { return UnderRetry(s, s.notes.size(), s.manualFirst); }
    // How much of the failed row's block shows (its opacity, and the logo going from centred to the top): 1 at rest.
    float Underness(const Slot& s) const {
        const size_t k = static_cast<size_t>(s.index);
        if (s.under) { const float base = Layout::AgentRow(s.lines.size()), full = Layout::AgentRowUnder(s.lines.size(), s.notes.size()); return full > base ? Motion::Clamp((s.height - base) / (full - base)) : 1.f; }
        if (!Leaving(s)) return 0.f;
        const auto& o = underOut_[k]; return o.from > o.to ? Motion::Clamp((s.height - o.to) / (o.from - o.to)) : 0.f;
    }
    float AgentTextTop(const Slot& s) const {
        if (s.under || Leaving(s)) return s.top + Layout::agentPad;
        const float extra = s.notes.size() + (s.manual ? 1.f : 0.f); return s.top + s.height / 2 - (20 + 2 + s.lines.size() * Layout::agentStatus + (extra > 0 ? Layout::agentExtraGap + extra * Layout::agentExtraLine : 0.f)) / 2; }
    // The link's box: its own words (13 medium), on the last line under the state.
    Design::Box ManualLink(const Slot& s) const {
        if (s.under) return UnderManual(s, s.notes.size(), s.manualFirst);   // QC chat 5
        const float y = AgentTextTop(s) + 22 + s.lines.size() * Layout::agentStatus + Layout::agentExtraGap + s.notes.size() * Layout::agentExtraLine;
        return {Layout::agentText, y, Layout::agentText + std::ceil(pc_->TextWidth(TR(agents_manual_install), 13, true)), y + Layout::agentExtraLine};
    }
    bool InstallEnding(int i, Motion::Time now) const {
        const auto k = installEnd_[static_cast<size_t>(i)]; if (!k) return false;
        return std::chrono::duration<double, std::milli>(now - installEndAt_[static_cast<size_t>(i)]).count() < InstallEndMs;
    }
    bool InstallAnimating() const {
        if (Reduced() || DepthOf(View::Agents) < 0) return false;
        const auto now = Motion::Now();
        for (int i = 0; i < AnnotationSettings::ChatAppCount; ++i) if (AnnotationSettings::ChatIconAnimated(chatAgents_[AnnotationSettings::ChatAppAt(i)]) || InstallEnding(i, now) || agentH_[static_cast<size_t>(i)].Moving(now)) return true;
        return false;
    }
    void AgentRow(const Slot& s, Motion::Time now) {
        namespace AS = AnnotationSettings; namespace Ink = AS::ChatInk; const auto app = AS::ChatAppAt(s.index); const auto& agent = chatAgents_[app];
        const float cy = s.top + s.height / 2;
        // QC chat 5: a failed row's logo sits at the top, next to the name (from centred, with the block's height)
        const float u = Underness(s), tileTop = (cy - Layout::agentTile / 2) + (s.top + Layout::agentPad - (cy - Layout::agentTile / 2)) * u;
        const Design::Box tile{Layout::rowLeft + Layout::agentPad, tileTop, Layout::rowLeft + Layout::agentPad + Layout::agentTile, tileTop + Layout::agentTile};
        Fill(tile, Layout::agentTileRadius, ((Ink::tile >> 16) & 255) / 255.f, ((Ink::tile >> 8) & 255) / 255.f, (Ink::tile & 255) / 255.f, 1);
        PaintGlyph(AS::Logo(app), tile, Layout::agentLogo, app == AS::ChatApp::ClaudeCode ? Rgb(AS::ClaudeRgb) : D2D1::ColorF(1, 1, 1, 1));
        const bool action = !s.value.empty() && !s.under;   // QC chat 5: a failed row's buttons are under its reason
        const Design::Box box = action ? AgentAction(s) : Design::Box{Layout::agentRight, cy, Layout::agentRight, cy};
        const float textRight = action ? box.left - Layout::agentGap : Layout::agentRight, top = AgentTextTop(s);
        Label16(s.text, Layout::agentText, top, textRight, Ink::nameAlpha);
        // The state: its icon (the Downloads morph while installing), then its words, in its tone.
        const auto tone = AS::ChatToneFor(agent);
        const D2D1_COLOR_F ink = tone == AS::ChatTone::Accent ? Of(Design::Accent::Ink()) : Rgb(tone == AS::ChatTone::Danger ? Ink::danger : Ink::status);
        float x = Layout::agentText; const float y = top + 22;
        const auto icon = AS::ChatIconFor(agent);
        if (icon != AS::ChatIcon::None) {
            const D2D1_RECT_F iconBox{x, y + (Layout::agentStatus - Layout::agentIcon) / 2, x + Layout::agentIcon, y + (Layout::agentStatus + Layout::agentIcon) / 2};
            bool drawn = false; const size_t k = static_cast<size_t>(s.index);
            if (AS::ChatIconAnimated(agent) && !Reduced()) { const auto pose = installIcons_[k].At(now); drawn = !pose.idle && pc_->DrawDownloadIcon(pose, iconBox, Layout::agentIcon, 1); }
            else if (!Reduced() && InstallEnding(s.index, now)) {   // #11: the install's end, the download icon fading into its state's icon
                const float ms = static_cast<float>(std::chrono::duration<double, std::milli>(now - installEndAt_[k]).count());
                if ((installEnd_[k] == 1 && icon == AS::ChatIcon::Check) || (installEnd_[k] == 2 && icon == AS::ChatIcon::Error)) {
                    const float u = Motion::Clamp(ms / InstallEndMs); auto from = Of(Design::Accent::Ink()); from.a *= 1 - u; auto to = ink; to.a *= u;
                    pc_->PathGlyph(AS::ChatGlyphs::For(AS::ChatIcon::Download), iconBox, Layout::agentIcon, from); pc_->PathGlyph(AS::ChatGlyphs::For(icon), iconBox, Layout::agentIcon, to); drawn = true;
                }
            }
            if (!drawn) pc_->PathGlyph(AS::ChatGlyphs::For(icon), iconBox, Layout::agentIcon, ink);
            x += Layout::agentIcon + Layout::agentIconGap;
        }
        pc_->ink = ink;
        for (size_t k = 0; k < s.lines.size(); ++k) { const float ly = y + k * Layout::agentStatus; pc_->Text(s.lines[k], {x, ly, textRight, ly + Layout::agentStatus}, 13, 1, false, true); }
        // Under the state: the note (Claude Desktop alone), then « Installer moi-même ↗ » (underlined, brighter on hover).
        float ny = y + s.lines.size() * Layout::agentStatus + Layout::agentExtraGap;
        if (s.under || Leaving(s)) { AgentUnder(s, u, now); pc_->ink = D2D1::ColorF(1, 1, 1, 1); return; }   // QC chat 5
        pc_->ink = Rgb(Ink::note);
        for (const auto& line : s.notes) { pc_->Text(line, {Layout::agentText, ny, textRight, ny + Layout::agentExtraLine}, 13, 1); ny += Layout::agentExtraLine; }
        if (s.manual) {
            const auto link = ManualLink(s); const auto v = Interaction(ManualHit(app), now);
            const auto c = Rgb(Ink::link); const float lift = .5f * v.hover;
            pc_->ink = D2D1::ColorF(c.r + (1 - c.r) * lift, c.g + (1 - c.g) * lift, c.b + (1 - c.b) * lift, 1);
            pc_->Text(TR(agents_manual_install), {link.left, link.top, link.right + 1, link.bottom}, 13, 1, false, true);
            auto* t = pc_->RenderTarget(); auto* brush = pc_->SolidBrush();
            const float px = t->GetSize().width / std::max(1.f, static_cast<float>(t->GetPixelSize().width));
            brush->SetColor(pc_->ink); t->FillRectangle(D2D1::RectF(link.left, link.bottom - 3 - px, link.right, link.bottom - 3), brush);   // 1 px underline
            if (focus_ == ManualHit(app)) pc_->FocusRing({link.left - 4, link.top, link.right + 4, link.bottom}, Design::Radius::control);
        }
        pc_->ink = D2D1::ColorF(1, 1, 1, 1);
        if (!action) return;
        // The row's button: the missing action in the profile accent (its click is the consent), Annuler / Réessayer
        // neutral; dimmed when it cannot act (« Annuler » until the host can stop a sign-in).
        AgentButtonPaint(box, s.value, AS::ChatActionStrong(agent), s.hit, !s.disabled, now);
    }
    // QC chat 5: a failed row's reason (the note's 13/18 #8C8C8C, the column's whole width) and its actions line; `u` its
    // opacity while it enters or leaves with the row's height. Leaving: what it was, not clickable.
    void AgentUnder(const Slot& s, float u, Motion::Time now) {
        namespace Ink = AnnotationSettings::ChatInk; const auto app = AnnotationSettings::ChatAppAt(s.index);
        const bool live = s.under; const auto& o = underOut_[static_cast<size_t>(s.index)];
        const auto& notes = live ? s.notes : o.notes; const bool manual = live ? s.manual : o.manual, first = live ? s.manualFirst : o.manualFirst;
        auto* t = pc_->RenderTarget(); if (!t) return;
        const bool fade = u < .999f; if (fade) PushOpacity(u);
        float ny = s.top + Layout::agentPad + 22 + s.lines.size() * Layout::agentStatus + Layout::agentExtraGap;
        pc_->ink = Rgb(Ink::note);
        for (const auto& line : notes) { pc_->Text(line, {Layout::agentText, ny, Layout::agentRight, ny + Layout::agentExtraLine}, 13, 1); ny += Layout::agentExtraLine; }
        const auto retry = UnderRetry(s, notes.size(), manual && first);
        AgentButtonPaint(retry, s.value.empty() || !live ? std::wstring(TR(agents_action_retry)) : s.value, false, live ? s.hit : 0, !live || !s.disabled, now);   // leaving: as it was, not clickable
        if (manual) {
            const auto m = UnderManual(s, notes.size(), first); const int hit = live ? ManualHit(app) : 0;
            if (first) AgentButtonPaint(m, TR(agents_manual_install), true, hit, true, now);
            else {
                const auto v = Interaction(hit, now); const auto c = Rgb(Ink::link); const float lift = .5f * (hit ? v.hover : 0.f);
                pc_->ink = D2D1::ColorF(c.r + (1 - c.r) * lift, c.g + (1 - c.g) * lift, c.b + (1 - c.b) * lift, 1);
                pc_->Text(TR(agents_manual_install), {m.left, m.top, m.right + 1, m.bottom}, 13, 1, false, true);
                auto* brush = pc_->SolidBrush(); const float px = t->GetSize().width / std::max(1.f, static_cast<float>(t->GetPixelSize().width));
                if (brush) { brush->SetColor(pc_->ink); t->FillRectangle(D2D1::RectF(m.left, m.bottom - 3 - px, m.right, m.bottom - 3), brush); }
                if (hit && focus_ == hit) pc_->FocusRing({m.left - 4, m.top, m.right + 4, m.bottom}, Design::Radius::control);
            }
        }
        if (fade) t->PopLayer();
    }
    // A row's button (28 high, radius 6, padding 10, 13/16 medium): the profile's accent when strong, #2A2A2A else.
    void AgentButtonPaint(Design::Box box, const std::wstring& label, bool strong, int hit, bool enabled, Motion::Time now) {
        namespace Ink = AnnotationSettings::ChatInk;
        const auto v = Interaction(hit, now);
        auto* t = pc_->RenderTarget(); if (!t) return; D2D1_MATRIX_3X2_F base; t->GetTransform(&base);
        const float scale = Motion::PressScale(enabled ? v.press : 0, Reduced(), enabled);
        if (scale != 1) t->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale, {(box.left + box.right) / 2, (box.top + box.bottom) / 2}) * base);
        const bool dim = !enabled; if (dim) PushOpacity(Design::Text::disabled);
        const float hover = enabled ? v.hover : 0, press = enabled ? v.press : 0;
        if (strong) { const auto c = Design::Accent::StateColor(Design::Accent::Get(), hover, press); Fill(box, Layout::agentButtonRadius, c.r, c.g, c.b, 1); }
        else { const auto rest = Rgb(Ink::neutral); const float lift = .06f * hover + .04f * press; Fill(box, Layout::agentButtonRadius, rest.r + (1 - rest.r) * lift, rest.g + (1 - rest.g) * lift, rest.b + (1 - rest.b) * lift, 1); }
        pc_->ink = D2D1::ColorF(1, 1, 1, 1);
        pc_->Text(label, {box.left + Layout::agentButtonPad - 1, box.top + 6, box.right - Layout::agentButtonPad + 1, box.top + 22}, 13, 1, false, true);
        if (dim) t->PopLayer();
        if (hit && focus_ == hit) pc_->FocusRing(R(box), Layout::agentButtonRadius);
        t->SetTransform(base);
    }
    void SwitchRow(const Slot& s, Motion::Time now) {
        RowFocus(Layout::Row(s.top, s.height), s.hit);
        const int i = SwitchIndex(s.hit); const float on = Motion::Clamp(switches_[i].Value(now));
        const auto track = Layout::Switch(s.top, s.height);
        if (s.lines.empty()) Label16(s.text, Layout::textLeft, s.top + (s.height - 20) / 2, track.left - 16, .7f + .3f * on);
        else {
            // Two-line row (Paper): label 16 DIP, description 14 DIP at 50%, 2 DIP apart, 8 DIP padding.
            Label16(s.text, Layout::textLeft, s.top + Layout::twoLinePad, track.left - 16, .7f + .3f * on);
            for (size_t k = 0; k < s.lines.size(); ++k) {
                const bool note = k >= s.noteAt; const float a = note ? s.noteAlpha : 1.f; if (a <= .002f) continue;
                Label14(s.lines[k], Layout::textLeft, s.top + Layout::twoLinePad + 22 + k * Layout::descriptionLine + (note ? s.noteShift : 0.f), track.left - 8, .5f * a);
            }
        }
        // Track: 10% white off, 70% on. Knob: 70% white off, the canvas on.
        const auto v = Interaction(s.hit, now);
        White(track, Layout::switchHeight / 2, .10f + .60f * on + .05f * v.hover * (1 - on));
        const float c = Design::Surface::canvas, offTrack = c + (1 - c) * .10f, offKnob = offTrack + (1 - offTrack) * .7f;
        const float knobGray = offKnob + (c - offKnob) * on;
        const float stretch = Reduced() ? 0 : Layout::knobStretch * Motion::Clamp(knobPress_[i].Value(now));
        const float travel = Layout::switchWidth - 2 * Layout::knobInset - Layout::knob;
        float left = track.left + Layout::knobInset + travel * on - stretch * on;
        const Design::Box knob{left, track.top + Layout::knobInset, left + Layout::knob + stretch, track.top + Layout::knobInset + Layout::knob};
        Fill(knob, Layout::knob / 2, knobGray, knobGray, knobGray, 1);
    }
    // Label + trailing value on one line (value and nav rows): where each ends. The value is right-aligned
    // before the chevron (8 DIP), the label stops 8 DIP before the value (and its glyph).
    struct TrailingSpan { float labelLeft, labelRight, valueLeft, valueRight; };
    TrailingSpan Trailing(const Slot& s) const {
        const bool counted = s.hit == Permissions; const float right = Layout::Chevron(s.top).left;
        float w = pc_->TextWidth(s.value, 14, counted, false, counted ? 0.f : -.14f);
        TrailingSpan t; t.labelLeft = (s.icon || s.path || s.glyph) ? Layout::nameLeft : Layout::textLeft;
        // The label keeps its natural width; the value (a profile name, a folder) gets the rest and trims. When even
        // that leaves under 48 DIP, the value keeps 48 and the label trims instead.
        const float labelW = pc_->TextWidth(s.text, 16, false, false, -.16f);
        w = std::min(w, std::max(std::min(w, 48.f), right - 8 - (s.valueGlyph ? 16 + 6 : 0) - 8 - t.labelLeft - labelW));
        t.valueRight = right - 8; t.valueLeft = t.valueRight - w; t.labelRight = right - w - (s.valueGlyph ? 16 + 6 : 0) - 16; return t;
    }
    // Label + current value + chevron: opens its list of choices (native menu).
    // « Position des onglets » (1XOS-0): label, description, then the three segments (src/tabs-position-icon.h icons).
    D2D1_RECT_F SegmentBox(const Slot& s, int k) const {
        const float top = s.top + 6 + 20 + 2 + s.lines.size() * Layout::descriptionLine + 10 + Layout::segPad, left = Layout::textLeft + Layout::segPad, right = Layout::slotRight - Layout::segPad;
        const float w = (right - left - Layout::segGap * (BrowserSettings::TabsPositionCount - 1)) / BrowserSettings::TabsPositionCount, x = left + k * (w + Layout::segGap);
        return {x, top, x + w, top + Layout::segHeight};
    }
    void SegmentedRow(const Slot& s, Motion::Time now) {
        Label16(s.text, Layout::textLeft, s.top + 6, Layout::slotRight, 1);
        for (size_t k = 0; k < s.lines.size(); ++k) Label14(s.lines[k], Layout::textLeft, s.top + 6 + 22 + k * Layout::descriptionLine, Layout::slotRight, .5f);
        const auto first = SegmentBox(s, 0);
        const D2D1_RECT_F control{Layout::textLeft, first.top - Layout::segPad, Layout::slotRight, first.bottom + Layout::segPad};
        pc_->FillBox(control, Layout::segRadius, D2D1::ColorF(1, 1, 1, 0x0A / 255.f));
        static const I18n::Id shorts[] = {I18n::Id::tabs_position_top, I18n::Id::tabs_position_short_side, I18n::Id::tabs_position_short_compact};
        for (int k = 0; k < BrowserSettings::TabsPositionCount; ++k) {
            const auto b = SegmentBox(s, k); const int hit = TabsLayoutBase + k; const bool active = k == s.index; const float hv = Interaction(hit, now).hover;
            if (active || hv > 0) pc_->FillBox(b, Layout::segInner, D2D1::ColorF(1, 1, 1, active ? 0x1F / 255.f : 0x0A / 255.f * hv));
            if (focus_ == hit && keyboard_) pc_->FocusRing(b, Layout::segInner);
            const float content = Layout::segIcon + Layout::segIconGap + Layout::segLabel, top = b.top + (Layout::segHeight - content) / 2, cx = (b.left + b.right) / 2;
            TabsPositionIcon::Paint(pc_->RenderTarget(), pc_->Factory(), pc_->SolidBrush(), {cx - Layout::segIcon / 2, top, cx + Layout::segIcon / 2, top + Layout::segIcon}, Layout::segIcon, k,
                active ? TabsPositionIcon::State::Active : hv > .5f ? TabsPositionIcon::State::Hover : TabsPositionIcon::State::Rest);
            const std::wstring name = I18n::T(shorts[k]); const float tw = pc_->TextWidth(name, Layout::segFont, active), ty = top + Layout::segIcon + Layout::segIconGap;
            pc_->Text(name, {cx - tw / 2 - 1, ty, cx + tw / 2 + 1, ty + Layout::segLabel}, Layout::segFont, active ? 1.f : .7f, false, active, 0);
        }
    }
    void ValueRow(const Slot& s, Motion::Time now) {
        RowFocus(Layout::Row(s.top, s.height), s.hit);
        const auto v = Interaction(s.hit, now); const auto chevron = Layout::Chevron(s.top);
        const auto t = Trailing(s); const float w = t.valueRight - t.valueLeft;
        Lead(s, v.hover);
        Label16(s.text, t.labelLeft, s.top + 6, t.labelRight, .7f + .3f * v.hover);
        pc_->Text(s.value, {chevron.left - 8 - w - 1, s.top + 6, chevron.left - 8 + 1, s.top + 26}, 14, .5f + .2f * v.hover, false, false, -.14f);
        pc_->Icon(L"caret", R(chevron), 14, .5f + .3f * v.hover);
        // A pending note (applied at the next launch) or a save error under the label: aligned with the label
        // (x 44 when the row has a glyph, Paper p-K-0), danger ink for an error.
        const float noteLeft = (s.icon || s.path || s.glyph) ? Layout::nameLeft : Layout::textLeft;
        if (s.error) pc_->ink = D2D1::ColorF(Design::Danger::r, Design::Danger::g, Design::Danger::b, 1);
        for (size_t k = 0; k < s.lines.size(); ++k) {
            const bool note = k >= s.noteAt; const float a = note ? s.noteAlpha : 1.f; if (a <= .002f) continue;
            Label14(s.lines[k], noteLeft, s.top + 6 + 22 + k * Layout::descriptionLine + (note ? s.noteShift : 0.f), Layout::rowRight - 8, (s.error ? 1.f : .5f) * a);
        }
        pc_->ink = D2D1::ColorF(1, 1, 1, 1);
    }
    // ---- Réglages › Annotations · B (Paper 27IH-0) -------------------------------------------------------------
    // The values of its value rows, and their 16/20 titles wrapped in what the value leaves (Paper 27LL-0: « Garder les
    // annotations terminées » on two lines before « 30 jours »).
    float BValueWidth(const std::wstring& v) const { return std::min(std::ceil(pc_->TextWidth(v, 14, false, false, 0)), Layout::bWidth - Layout::bGap - Layout::bChevronGap - Layout::bChevron - 96); }
    void MeasureB() {
        namespace AS = AnnotationSettings;
        if (!pc_->RenderTarget()) pc_->Resize();
        bValues_.clear(); bTitles_.clear();
        if (NewSiteOn()) {
            bValues_[NewSiteAgent] = AS::ChatAppName(AS::AgentShown(newSite_));
            bValues_[NewSiteModel] = AS::ModelValue(lists_, newSite_);
            bValues_[NewSitePermissions] = AS::ModeName(newSite_.mode);
        }
        if (state_) bValues_[RetentionHit] = AS::RetentionLabel(state_->annotationRetentionDays);
        const std::pair<int, const wchar_t*> titles[] = {{NewSiteAgent, TR(annotations_new_site_agent)}, {NewSiteModel, TR(annotations_new_site_model)},
                                                         {NewSitePermissions, TR(annotations_new_site_permissions)}, {RetentionHit, TR(annotations_keep_done)}};
        for (const auto& [hit, title] : titles) {
            const auto v = bValues_.find(hit); if (v == bValues_.end()) continue;
            bTitles_[hit] = Greedy(title, Layout::bWidth - Layout::bGap - BValueWidth(v->second) - Layout::bChevronGap - Layout::bChevron, 16);
        }
    }
    // A value row: its title (one or two lines) at 70 %, the value 14/18 at 50 % then the 12 DIP caret-down, centred on the row.
    void ValueRowB(const Slot& s, Motion::Time now) {
        RowFocus(Layout::Row(s.top, s.height), s.hit);
        const auto v = Interaction(s.hit, now); const float cy = s.top + s.height / 2;
        const Design::Box caret{Layout::slotRight - Layout::bChevron, cy - Layout::bChevron / 2, Layout::slotRight, cy + Layout::bChevron / 2};
        const float valueRight = caret.left - Layout::bChevronGap, valueLeft = valueRight - BValueWidth(s.value);
        for (size_t k = 0; k < s.lines.size(); ++k) Label16(s.lines[k], Layout::textLeft, s.top + Layout::bPad + k * Layout::bTitle, valueLeft - Layout::bGap + 1, .7f + .3f * v.hover);
        pc_->Text(s.value, {valueLeft - 1, cy - Layout::bLine / 2, valueRight + 1, cy + Layout::bLine / 2}, 14, .5f + .2f * v.hover, false, false, 0);
        pc_->PathGlyph(DialogKit::Glyph::caretDown, R(caret), Layout::bChevron, D2D1::ColorF(1, 1, 1, .5f + .3f * v.hover));
    }
    // A row that opens something: its title, its description 14/18 at 50 %, the 14 DIP caret-right centred on the row.
    void NavRowB(const Slot& s, Motion::Time now) {
        RowFocus(Layout::Row(s.top, s.height), s.hit);
        const auto v = Interaction(s.hit, now); const float cy = s.top + s.height / 2;
        const Design::Box caret{Layout::slotRight - Layout::bCaret, cy - Layout::bCaret / 2, Layout::slotRight, cy + Layout::bCaret / 2};
        const float right = caret.left - Layout::bGap + 1;
        Label16(s.text, Layout::textLeft, s.top + Layout::bPad, right, .7f + .3f * v.hover);
        for (size_t k = 0; k < s.lines.size(); ++k) { const float y = s.top + Layout::bPad + Layout::bTitle + 2 + k * Layout::bLine; pc_->Text(s.lines[k], {Layout::textLeft, y, right, y + Layout::bLine}, 14, .5f, false, false, 0); }
        pc_->PathGlyph(DialogKit::Glyph::caretRight, R(caret), Layout::bCaret, D2D1::ColorF(1, 1, 1, .5f + .3f * v.hover));
    }
    // « S'ouvre en » (Paper 27MC-0, Val's v2): the title, then two cards side by side — an exclusive choice, like a switch.
    // The border crosses from card to card in 120 ms (Réduire les animations: at once); every colour that marks the choice
    // is the window's profile colour, read at each paint (it follows a profile change live).
    void OpensCards(const Slot& s, Motion::Time now) {
        namespace AS = AnnotationSettings;
        Label16(s.text, Layout::textLeft, s.top + Layout::bPad, Layout::slotRight, .7f);
        const float panel = Motion::Clamp(opens_.Value(now));
        for (int k = 0; k < 2; ++k) {
            const int hit = OpensBase + k; const float on = k == 1 ? panel : 1 - panel;
            const auto preview = Layout::OpensPreview(s.top, k), card = Layout::OpensCard(s.top, k);
            OpensPreview(preview, k, on, Interaction(hit, now).hover);
            // Caption: the band's icon 14, 6, the name 13/16 medium; chosen #E8E8E8 (white 90 %), else #8B8B8B (white 50 %).
            const float cy = preview.bottom + Layout::opensCaptionGap + Layout::opensCaption / 2, a = .5f + .4f * on;
            PaintGlyph(k == 0 ? AS::CommentGlyph : AS::PanelGlyph, {preview.left, cy - Layout::opensIcon / 2, preview.left + Layout::opensIcon, cy + Layout::opensIcon / 2}, Layout::opensIcon, D2D1::ColorF(1, 1, 1, a), k == 1 ? 180.f : 0.f);
            const float x = preview.left + Layout::opensIcon + Layout::opensIconGap;
            pc_->Text(k == 0 ? TR(annotations_opens_comment) : TR(annotations_opens_panel), {x, cy - Layout::opensCaption / 2, preview.right, cy + Layout::opensCaption / 2}, Layout::opensFont, a, false, true, 0);
            // Keyboard focus (the focus rule: 1 DIP white 50 %), 4 DIP around the whole card so the chosen border stays seen.
            if (focus_ == hit) pc_->FocusRing({card.left - Layout::opensFocus, card.top - Layout::opensFocus, card.right + Layout::opensFocus, card.bottom + Layout::opensFocus}, Layout::opensRadius + Layout::opensFocus);
        }
    }
    // One preview (Paper 27MG-0 / 27MT-0): #1F1F1F, radius 8, 1 px #2B2B2B (#3A3A3A under the pointer) — chosen: 1.5 px in
    // the profile ink (Travail #6FD087). Inside (from the border, as Paper's border-box), the mini view of the layout: a light
    // page (#E9E9E9) whose element is outlined 1.5 px in the profile colour (Travail #1A8641), then a small dark bubble next to
    // it (Commentaire) or the dark chat at the right with two lines and a field (Panneau). Sizes and places: Paper's.
    void OpensPreview(Design::Box box, int k, float on, float hover) {
        auto* t = pc_->RenderTarget(); auto* brush = pc_->SolidBrush(); if (!t || !brush) return;
        const float r = Layout::opensRadius;
        brush->SetColor(Rgb(0x1F1F1F)); t->FillRoundedRectangle(D2D1::RoundedRect(R(box), r, r), brush);
        const float bw = 1 + .5f * on, ox = box.left + bw, oy = box.top + bw, w = box.right - box.left - 2 * bw, h = box.bottom - box.top - 2 * bw;
        auto rect = [&](float x, float y, float rw, float rh, float radius, D2D1_COLOR_F c) {
            radius = std::min({radius, rw / 2, rh / 2}); brush->SetColor(c);
            t->FillRoundedRectangle(D2D1::RoundedRect({ox + x, oy + y, ox + x + rw, oy + y + rh}, radius, radius), brush);
        };
        const auto fill = Design::Accent::Get(); const D2D1_COLOR_F accent{fill.r, fill.g, fill.b, 1};
        auto element = [&](float x, float y, float ew, float eh) { rect(x - 1.5f, y - 1.5f, ew + 3, eh + 3, 3 + 1.5f, accent); rect(x, y, ew, eh, 3, Rgb(0x2A2A2A)); };   // box-shadow 0 0 0 1.5px
        if (k == 0) {   // Commentaire (27MH-0 … 27MN-0)
            rect(8, 8, w - 16, h - 16, 4, Rgb(0xE9E9E9));
            rect(16, 18, 46, 5, 3, Rgb(0xC9C9C9)); rect(16, 28, 34, 5, 3, Rgb(0xC9C9C9));
            element(16, 44, 40, 12);
            rect(62, 40, 58, 26, 6, Rgb(0x1A1A1A));
            rect(62 + 6, 40 + 6, 30, 3, 2, Rgb(0x6B6B6B)); rect(62 + 58 - 5 - 8, 40 + 26 - 5 - 8, 8, 8, 2, accent);
        } else {        // Panneau (27MU-0 … 27N2-0)
            rect(8, 8, 72, h - 16, 4, Rgb(0xE9E9E9));
            rect(15, 18, 44, 5, 3, Rgb(0xC9C9C9)); rect(15, 28, 32, 5, 3, Rgb(0xC9C9C9));
            element(15, 44, 38, 12);
            const float cx = 84, cw = w - 8 - cx, ch = h - 16;
            rect(cx, 8, cw, ch, 4, Rgb(0x141414));
            rect(cx + cw - 5 - 26, 8 + 6, 26, 8, 3, Rgb(0x2E2E2E));
            rect(cx + 5, 8 + 20, 30, 3, 2, Rgb(0x5A5A5A)); rect(cx + 5, 8 + 26, 22, 3, 2, Rgb(0x5A5A5A));
            rect(cx + 4, 8 + ch - 4 - 12, cw - 8, 12, 3, Rgb(0x262626));
        }
        // The border (inside the box, as CSS draws it): the rest one fades out while the chosen one fades in.
        auto ring = [&](float width, D2D1_COLOR_F c) { const float i = width / 2; brush->SetColor(c); t->DrawRoundedRectangle(D2D1::RoundedRect({box.left + i, box.top + i, box.right - i, box.bottom - i}, r - i, r - i), brush, width); };
        if (on < .999f) { const auto a = Rgb(0x2B2B2B), b = Rgb(0x3A3A3A); const float hv = Motion::Clamp(hover); ring(1, D2D1::ColorF(a.r + (b.r - a.r) * hv, a.g + (b.g - a.g) * hv, a.b + (b.b - a.b) * hv, 1 - on)); }
        if (on > .001f) { const auto ink = Design::Accent::Ink(); ring(1.5f, D2D1::ColorF(ink.r, ink.g, ink.b, on)); }
    }
    // Address field: the value (or its placeholder) in a quiet well, a hint under it.
    // While editing, a native EDIT sits on the text and this paints the frame around it.
    void FieldRow(const Slot& s, Motion::Time now) {
        const auto v = Interaction(s.hit, now); const bool editing = editing_ == s.hit, error = errors_[s.hit];
        const Design::Box box{Layout::rowLeft, s.top, Layout::rowRight, s.top + Layout::field};
        pc_->Round(R(box), Design::Radius::control, Tint(FieldFill(v.hover, editing)));
        auto* brush = pc_->SolidBrush(); auto* t = pc_->RenderTarget();
        const float px = t->GetSize().width / std::max(1.f, static_cast<float>(t->GetPixelSize().width));
        brush->SetColor(error ? D2D1::ColorF(1, .482f, .431f, .5f) : D2D1::ColorF(1, 1, 1, editing ? .2f : .06f + .04f * v.hover));
        t->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(box.left + px / 2, box.top + px / 2, box.right - px / 2, box.bottom - px / 2), Design::Radius::control, Design::Radius::control), brush, px);
        if (focus_ == s.hit && !editing) pc_->FocusRing(R(box), Design::Radius::control);
        const auto texts = FieldTexts(s.hit);
        if (!editing) {
            const std::wstring value = FieldValue(s.hit);
            if (value.empty()) Label14(texts.placeholder, Layout::textLeft, s.top + 7, Layout::rowRight - 8, .35f);
            else pc_->Text(value, {Layout::textLeft, s.top + 7, Layout::rowRight - 8, s.top + 25}, 14, .9f, false, false, -.14f);
        }
        const float hint = s.top + Layout::field + Layout::fieldHint; const auto lines = FieldLines(s.hit);
        if (error) pc_->ink = D2D1::ColorF(1, .482f, .431f, 1);
        for (size_t k = 0; k < lines.size(); ++k) Label14(lines[k], Layout::textLeft, hint + k * Layout::descriptionLine, Layout::rowRight, error ? 1.f : .5f);
        pc_->ink = D2D1::ColorF(1, 1, 1, 1);
    }
    static float FieldFill(float hover, bool editing) { return editing ? .02f : .03f + .02f * hover; }
    // Root search (Paper "Rechercher un réglage"): a 4% well; focused, a 10% hairline;
    // a typed query shows a clear button. The EDIT sits on the text while editing.
    static constexpr float searchFill = .04f;
    void SearchRow(const Slot& s, Motion::Time now) {
        const auto v = Interaction(s.hit, now); const bool editing = editing_ == SearchField;
        const Design::Box box{Layout::rowLeft, s.top, Layout::rowRight, s.top + Layout::field};
        pc_->Round(R(box), Design::Radius::control, Tint(searchFill + .02f * v.hover * (editing ? 0 : 1)));
        auto* brush = pc_->SolidBrush(); auto* t = pc_->RenderTarget();
        const float px = t->GetSize().width / std::max(1.f, static_cast<float>(t->GetPixelSize().width));
        if (editing) { brush->SetColor(D2D1::ColorF(1, 1, 1, .1f)); t->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(box.left + px / 2, box.top + px / 2, box.right - px / 2, box.bottom - px / 2), Design::Radius::control, Design::Radius::control), brush, px); }
        if (focus_ == s.hit && !editing) pc_->FocusRing(R(box), Design::Radius::control);
        const Design::Box glass{box.left + 8, s.top + 9, box.left + 22, s.top + 23};
        pc_->TintedIcon(L"search-mask", R(glass), 14, D2D1::ColorF(1, 1, 1, editing || Searching() ? .7f : .5f));
        if (!editing) {
            if (query_.empty()) Label14(FieldTexts(SearchField).placeholder, SearchTextLeft(), s.top + 7, Layout::rowRight - 8, .4f);
            else pc_->Text(query_, {SearchTextLeft(), s.top + 7, ClearBox(s.top).left - 4, s.top + 25}, 14, .9f, false, false, -.14f);
        }
        if (Searching()) pc_->TintedIcon(L"close-mask", R(ClearBox(s.top)), 12, D2D1::ColorF(1, 1, 1, .5f + .3f * Interaction(SearchDismiss, now).hover));
    }
    static constexpr float SearchTextLeft() { return Layout::rowLeft + 8 + 14 + 8; } // 42
    static Design::Box ClearBox(float top) { return {Layout::rowRight - 4 - 20, top + 4, Layout::rowRight - 4, top + 28}; }
    // Results card: opaque (#202020, the field's own 4%), 6 DIP under the field, over the dimmed root.
    Design::Box ResultCard(float fieldTop) const {
        const float top = fieldTop + Layout::field + Layout::resultGap;
        return {Layout::rowLeft, top, Layout::rowRight, top + std::max<size_t>(1, results_.size()) * Layout::resultRow};
    }
    void ResultCardPaint(float fieldTop, Motion::Time now) {
        const auto card = ResultCard(fieldTop);
        pc_->Round(R(card), Design::Radius::control, Tint(searchFill));
        if (results_.empty()) { Label14(TRF(settings_search_no_result, BrowserSettings::TrimText(query_)), card.left + Layout::resultPadLeft, card.top + 19, card.right - Layout::resultPadRight, .5f); return; }
        for (size_t i = 0; i < results_.size(); ++i) {
            const auto& r = results_[i]; const int hit = ResultBase + static_cast<int>(i);
            const Design::Box row{card.left, card.top + i * Layout::resultRow, card.right, card.top + (i + 1) * Layout::resultRow};
            const auto v = Interaction(hit, now);
            if (v.hover > 0 || v.press > 0) pc_->Round(R(row), Design::Radius::control, Tint(searchFill + .04f * v.hover + .03f * v.press));
            if (focus_ == hit) pc_->FocusRing(R(row), Design::Radius::control);
            const int sw = SwitchIndex(r.entry->hit);
            const float right = row.right - Layout::resultPadRight - (sw >= 0 ? Layout::switchWidth : 16) - 16, x = row.left + Layout::resultPadLeft, y = row.top + 8;
            // Title at 70%, the matched span in full white.
            const std::wstring title = I18n::T(r.entry->title.id);
            if (r.at == std::wstring::npos) Label16(title, x, y, right, .7f + .2f * v.hover);
            else {
                const std::wstring a = title.substr(0, r.at), m = title.substr(r.at, r.length), b = title.substr(r.at + r.length);
                const float wa = pc_->TextWidth(a, 16, false, false, -.16f), wm = pc_->TextWidth(m, 16, false, false, -.16f);
                Label16(a, x, y, x + wa + 1, .7f + .2f * v.hover); Label16(m, x + wa, y, x + wa + wm + 1, 1); Label16(b, x + wa + wm, y, right, .7f + .2f * v.hover);
            }
            Label14(I18n::T(r.entry->path.id), x, y + 22, right, .5f);
            if (sw >= 0) {
                // The switch works from the result itself.
                const float on = Motion::Clamp(switches_[sw].Value(now));
                const Design::Box track{row.right - Layout::resultPadRight - Layout::switchWidth, row.top + (Layout::resultRow - Layout::switchHeight) / 2, row.right - Layout::resultPadRight, row.top + (Layout::resultRow + Layout::switchHeight) / 2};
                const float base = Tint(searchFill), offTrack = base + (1 - base) * .10f, onTrack = base + (1 - base) * .70f;
                const float trackGray = offTrack + (onTrack - offTrack) * on;
                Fill(track, Layout::switchHeight / 2, trackGray, trackGray, trackGray, 1);
                const float offKnob = offTrack + (1 - offTrack) * .7f, c = Design::Surface::canvas, knobGray = offKnob + (c - offKnob) * on;
                const float travel = Layout::switchWidth - 2 * Layout::knobInset - Layout::knob, left = track.left + Layout::knobInset + travel * on;
                Fill({left, track.top + Layout::knobInset, left + Layout::knob, track.top + Layout::knobInset + Layout::knob}, Layout::knob / 2, knobGray, knobGray, knobGray, 1);
            } else {
                auto* t = pc_->RenderTarget(); const Design::Box chevron{row.right - Layout::resultPadRight - 16, row.top + (Layout::resultRow - 24) / 2, row.right - Layout::resultPadRight, row.top + (Layout::resultRow + 24) / 2};
                D2D1_MATRIX_3X2_F base; t->GetTransform(&base);
                t->SetTransform(D2D1::Matrix3x2F::Rotation(-90, {(chevron.left + chevron.right) / 2, (chevron.top + chevron.bottom) / 2}) * base);
                pc_->Icon(L"caret", R(chevron), 14, .5f + .3f * v.hover); t->SetTransform(base);
            }
        }
    }
    // Label + count + right chevron: pushes a sub-view.
    void NavRow(const Slot& s, Motion::Time now) {
        if (!s.hit) { // inert: label + why, no chevron, no hover
            Label16(s.text, Layout::textLeft, s.top + Layout::twoLinePad, Layout::rowRight - 8, .5f);
            for (size_t k = 0; k < s.lines.size(); ++k) Label14(s.lines[k], Layout::textLeft, s.top + Layout::twoLinePad + 22 + k * Layout::descriptionLine, Layout::rowRight - 8, .4f);
            return;
        }
        if (!s.lines.empty()) {   // a described entry (« Connecter un agent externe »): label over its description, the chevron centred
            RowFocus(Layout::Row(s.top, s.height), s.hit);
            auto* t = pc_->RenderTarget(); const auto v = Interaction(s.hit, now); const auto chevron = Layout::Chevron(s.top, s.height);
            Label16(s.text, Layout::textLeft, s.top + Layout::twoLinePad, chevron.left - 8, .7f + .3f * v.hover);
            for (size_t k = 0; k < s.lines.size(); ++k) Label14(s.lines[k], Layout::textLeft, s.top + Layout::twoLinePad + 22 + k * Layout::descriptionLine, chevron.left - 8, .5f);
            D2D1_MATRIX_3X2_F base; t->GetTransform(&base);
            t->SetTransform(D2D1::Matrix3x2F::Rotation(-90, {(chevron.left + chevron.right) / 2, (chevron.top + chevron.bottom) / 2}) * base);
            pc_->Icon(L"caret", R(chevron), 14, .5f + .3f * v.hover);
            t->SetTransform(base);
            return;
        }
        RowFocus(Layout::Row(s.top), s.hit);
        auto* t = pc_->RenderTarget(); const auto v = Interaction(s.hit, now); const auto chevron = Layout::Chevron(s.top);
        const bool counted = s.hit == Permissions; // a count reads in tabular figures; a summary in text
        const auto tr = Trailing(s); const float w = tr.valueRight - tr.valueLeft;
        Lead(s, v.hover);
        Label16(s.text, tr.labelLeft, s.top + 6, tr.labelRight, .7f + .3f * v.hover);
        if (!s.value.empty()) pc_->Text(s.value, {chevron.left - 8 - w - 1, s.top + 6, chevron.left - 8 + 1, s.top + 26}, 14, .5f + .2f * v.hover, counted, false, counted ? 0.f : -.14f);
        if (s.valueGlyph) { const float x = chevron.left - 8 - w - 6 - 16; const D2D1_RECT_F g{x, s.top + 8, x + 16, s.top + 24}; const auto ink = D2D1::ColorF(s.ink.r, s.ink.g, s.ink.b, 1); if (!pc_->GlassProfileGlyph(s.valueGlyph, g, 16, ink)) pc_->PathGlyph(s.valueGlyph, g, 16, ink); }
        D2D1_MATRIX_3X2_F base; t->GetTransform(&base);
        t->SetTransform(D2D1::Matrix3x2F::Rotation(-90, {(chevron.left + chevron.right) / 2, (chevron.top + chevron.bottom) / 2}) * base);
        pc_->Icon(L"caret", R(chevron), 14, .5f + .3f * v.hover);
        t->SetTransform(base);
    }
    // A folder row: « Enregistrer dans » (downloads) or « Ouvrir le dossier des annotations » (s.text / s.value).
    void FolderRow(const Slot& s, Motion::Time now) {
        RowFocus(Layout::Row(s.top, Layout::folderRow), s.hit);
        Label16(s.text.empty() ? std::wstring(TR(settings_save_in)) : s.text, Layout::textLeft, s.top + 8, Layout::Trailing(s.top).left - 8, .7f);
        const std::wstring folder = s.hit != Folder ? s.value : FolderText(hooks_.downloadFolder ? hooks_.downloadFolder() : (state_ ? state_->downloadFolder : L""));
        pc_->Text(folder, {Layout::textLeft, s.top + 30, Layout::Trailing(s.top).left - 8, s.top + 46}, 14, .5f, false, false, -.14f);
        // Closed at rest, it opens on hover: cross-fade on the row's own hover tween.
        const auto v = Interaction(s.hit, now); const auto box = Layout::Trailing(s.top, Layout::folderRow);
        const float h = Motion::Clamp(v.hover);
        pc_->FolderGlyph(R(box), 14 * Motion::PressScale(v.press, Reduced()), .7f + .3f * h, h, Reduced());
    }
    // QC Réglages 3: envelope 16 (#FFFFFF99, 90 % hovered), the address 16; the ✕ (24, plate #FFFFFF14, radius 6) on hover
    // or focus, « Retirer » as its tip. Empty state: « Aucune adresse retenue » (16, 90 %).
    void EmailRow(const Slot& s, Motion::Time now) {
        if (s.tall) { if (s.lines.empty()) Label16(s.text, Layout::textLeft, s.top, Layout::rowRight, .9f); else for (size_t k = 0; k < s.lines.size(); ++k) Label16(s.lines[k], Layout::textLeft, s.top + k * 22, Layout::rowRight, .9f); return; }
        const auto row = Layout::Row(s.top, s.height); const int x = s.hit ? EmailRemoveBase + s.index : None;
        const auto v = Interaction(s.hit, now); const auto xv = x ? Interaction(x, now) : Motion::InteractionVisual{};
        if (xv.hover > .0005f) pc_->Round(R(row), Design::Radius::control, Tint(hoverTint * xv.hover));   // the row stays lit under its ✕
        RowFocus(row, s.hit);
        const float lit = std::max({v.hover, xv.hover, focus_ == s.hit || focus_ == x ? 1.f : 0.f});
        pc_->PathGlyph(EnvelopeGlyph, R(Layout::Icon(s.top + 8, 20)), 16, D2D1::ColorF(1, 1, 1, .6f + .3f * lit));
        const auto box = Layout::EmailRemoveBox(s.top);
        Label16(s.text, Layout::nameLeft, s.top + 8, (lit > .001f ? box.left : Layout::rowRight) - 8, .8f + .2f * lit);
        if (x && lit > .001f) {
            pc_->Round(R(box), Design::Radius::button, Tint(.08f * lit + .04f * xv.hover));
            if (focus_ == x) pc_->FocusRing(R(box), Design::Radius::button);
            pc_->PathGlyph(DialogKit::Glyph::close, R(Design::Box{box.left + 6, box.top + 6, box.right - 6, box.bottom - 6}), Layout::emailRemoveGlyph, D2D1::ColorF(1, 1, 1, (.7f + .3f * xv.hover) * lit));
        }
    }
    void SiteRow(const Slot& s, Motion::Time now) {
        RowFocus(Layout::Row(s.top, s.height), s.hit);
        auto* t = pc_->RenderTarget(); const auto v = Interaction(s.hit, now); const auto chevron = Layout::Chevron(s.top, s.height);
        pc_->Icon(L"favicon", R(Layout::Icon(s.top + 8, 20)), 16, .6f + .3f * v.hover);
        Label16(s.text, Layout::nameLeft, s.top + 8, chevron.left - 8, .8f + .2f * v.hover);
        Label14(s.value, Layout::nameLeft, s.top + 30, chevron.left - 8, .5f, 16);
        D2D1_MATRIX_3X2_F base; t->GetTransform(&base);
        t->SetTransform(D2D1::Matrix3x2F::Rotation(-90, {(chevron.left + chevron.right) / 2, (chevron.top + chevron.bottom) / 2}) * base);
        pc_->Icon(L"caret", R(chevron), 14, .5f + .3f * v.hover);
        t->SetTransform(base);
    }
    // Profile row (Paper XSN-0): one line, 40 high; hover or this window's profile: its ink at 10 %;
    // glyph in its ink, name 16 (white when current or hovered, else 70 %), check lane 16, chevron 24.
    void ProfileRow(const Slot& s, Motion::Time now) {
        auto* t = pc_->RenderTarget(); const auto v = Interaction(s.hit, now); const auto row = Layout::Row(s.top, s.height);
        const float lit = std::max(s.current ? 1.f : 0.f, v.hover);
        if (lit > 0 || v.press > 0) Fill(row, Design::Radius::r8, s.ink.r, s.ink.g, s.ink.b, .10f * lit + .06f * v.press);
        if (focus_ == s.hit) pc_->FocusRing(R(row), Design::Radius::r8);
        const float cy = s.top + s.height / 2;
        if (s.path) { const D2D1_RECT_F g{Layout::textLeft, cy - 8, Layout::textLeft + 16, cy + 8}; const auto ink = D2D1::ColorF(s.ink.r, s.ink.g, s.ink.b, 1); if (!pc_->GlassProfileGlyph(s.path, g, 16, ink)) pc_->PathGlyph(s.path, g, 16, ink); }
        const Design::Box chevron{Layout::rowRight - 4 - 24, cy - 12, Layout::rowRight - 4, cy + 12};
        const Design::Box check{chevron.left - 8 - 16, cy - 8, chevron.left - 8, cy + 8};
        Label16(s.text, Layout::textLeft + 16 + 8, cy - 10, check.left - 8, s.current ? 1.f : .7f + .3f * v.hover);
        if (s.current) pc_->Icon(L"check", R(check), 14, .9f);
        D2D1_MATRIX_3X2_F base; t->GetTransform(&base);
        t->SetTransform(D2D1::Matrix3x2F::Rotation(-90, {(chevron.left + chevron.right) / 2, (chevron.top + chevron.bottom) / 2}) * base);
        pc_->Icon(L"caret", R(chevron), 14, .5f + .3f * v.hover);
        t->SetTransform(base);
    }
    void Plate(Motion::Time now, float scroll) {
        // One plate for the selection: it glides between rows, the check rides on it.
        const float y = plate_.Value(now) - scroll;
        pc_->Round(R(Layout::Row(y)), Design::Radius::control, Tint(plateTint)); // opaque: covers a hover fill instead of adding to it
        pc_->Icon(L"check", R(Layout::Trailing(y)), 14, .9f);
    }
    void DangerRow(const wchar_t* text, float top, int hit, Motion::Time now, bool enabled) {
        const auto v = Interaction(hit, now); const auto row = Layout::Row(top);
        if (enabled && (v.hover > 0 || v.press > 0)) Fill(row, Design::Radius::control, 1, .482f, .431f, .08f * v.hover + .05f * v.press);
        if (focus_ == hit) pc_->FocusRing(R(row), Design::Radius::control);
        pc_->ink = D2D1::ColorF(1, .482f, .431f, 1);
        Label16(text, Layout::textLeft, top + 6, Layout::rowRight, enabled ? 1.f : Design::Text::disabled);
        pc_->ink = D2D1::ColorF(1, 1, 1, 1);
    }
    Design::Box ButtonBox(const Slot& s) const { return {Layout::textLeft, s.top, Layout::textLeft + CardButtonWidth(s.text.c_str()), s.top + Layout::cardButton}; }
    void DangerContent(const Slot& s, Motion::Time now) { DangerRow(s.text.c_str(), s.top, s.hit, now, !s.disabled); }
    // ---- « Navigateur par défaut » card -------------------------------------------------
    // Shader frames only while someone can see them move: open (not leaving), on the root, the card shown, motion
    // allowed, a hardware device (WARP draws one still frame). Hidden, the drawer asks the host for no frame at all.
    bool CardLoops() const { return visible_ && !closing_ && (CardIn(Current()) || (CardShown(Current()) && CardOpacity() > .001f)) && Onboarding::ShaderLoops(Reduced(), gpu_.Animated(), true, false) && !page_.Moving(Motion::Now()); }
    // A new halftone picture is due (30 a second, as the onboarding's lattice).
    bool CardFrameDue(Motion::Time now) const { return CardLoops() && (cardLayer_.shaded == Motion::Time{} || std::chrono::duration<float, std::milli>(now - cardLayer_.shaded).count() >= 1000.f / 30 - 3); }
    double CardSeconds(Motion::Time now) const {
        if (cardSecondsForTest_ >= 0) return cardSecondsForTest_;
        if (Reduced() || !gpu_.Animated()) return 0;   // reduced motion / software device: Paper's still frame
        return std::chrono::duration<double>(now - cardClock_).count();
    }
    void DropCard() { cardLayer_.Drop(); Drop(cardMask_); Drop(cardVeil_); Drop(cardGround_); cardBrushes_ = nullptr; }
    // Balanced two lines (CSS text-wrap: balance): the break that makes the longer line shortest.
    // Measured once per drawer (the language is the process's; widths in DIP do not follow the DPI).
    mutable std::vector<std::wstring> cardLines_;
    const std::vector<std::wstring>& CardLines() const {
        if (cardLines_.empty()) { if (pc_->TextWidth(TR(settings_default_browser_question), 14, true, false, 0) > 0) cardLines_ = BalancedLines(Layout::cardTextWidth); else { static std::vector<std::wstring> two(2); return two; } }   // fonts not ready yet: measured later
        return cardLines_;
    }
    std::vector<std::wstring> BalancedLines(float width) const {
        const std::wstring text = TR(settings_default_browser_question);
        auto w = [this](const std::wstring& t) { return pc_->TextWidth(t, 14, true, false, 0); };
        if (w(text) <= width) return {text};
        std::vector<std::wstring> best; float bestW = 1e9f;
        for (size_t at = text.find(L' '); at != std::wstring::npos; at = text.find(L' ', at + 1)) {
            std::wstring a = text.substr(0, at), b = text.substr(at + 1);
            const float m = std::max(w(a), w(b)); if (m <= width && m < bestW) { bestW = m; best = {a, b}; }
        }
        return best.empty() ? std::vector<std::wstring>{text} : best;
    }
    struct CardBox { Design::Box card, art, text, later, make; };
    float CardButtonWidth(const wchar_t* label) const { return std::round((pc_->TextWidth(label, 14, true, false, 0) + 2 * Layout::cardButtonPad) * 4) / 4; }
    CardBox CardBoxes(float top) const {
        using namespace Layout; CardBox c;
        const size_t lines = CardLines().size();
        c.card = {rowLeft, top, rowRight, top + CardHeight(lines)}; c.art = {rowLeft, top, rowRight, top + cardArt};
        c.text = {rowLeft, top + cardText, rowRight, top + cardText + lines * cardLine};
        const float lw = CardButtonWidth(TR(settings_default_browser_later)), mw = CardButtonWidth(TR(settings_default_browser_make));
        const float left = (rowLeft + rowRight - lw - cardButtonGap - mw) / 2, y = top + CardButtons(lines);
        c.later = {left, y, left + lw, y + cardButton}; c.make = {left + lw + cardButtonGap, y, left + lw + cardButtonGap + mw, y + cardButton};
        return c;
    }
    void EnsureCardGpu() {
        if (gpuTried_) return; gpuTried_ = true;
        namespace S = Onboarding::Shaders; S::Image logo;
        if (!gpu_.Init(forceSoftwareForTest_)) return;
        if (S::LoadPng(pc_->Imaging(), root_ + L"\\assets\\onboarding\\halftone-logo.png", logo)) gpu_.SetInput(S::Kind::Halftone, logo);
    }
    // The halftone area: ground gradient, the shader node, the veil, clipped to the top-rounded 110 DIP.
    void CardArt(Design::Box art, Motion::Time now) {
        using namespace Layout; namespace S = Onboarding::Shaders;
        auto* t = pc_->RenderTarget(); auto* f = pc_->Factory(); if (!t || !f) return;
        if (cardBrushes_ != t) { Drop(cardMask_); Drop(cardVeil_); Drop(cardGround_); cardBrushes_ = t; }
        // Ground: linear-gradient(180deg, #1D1D1D 0%, #121212 51.38%) over the shader node's box.
        const float nodeLeft = art.left + cardShaderX, nodeTop = art.top + cardShaderY;
        if (!cardGround_) {
            ID2D1GradientStopCollection* stops = nullptr; const D2D1_GRADIENT_STOP g[] = {{0, D2D1::ColorF(0x1D1D1D)}, {.5138f, D2D1::ColorF(0x121212)}};
            if (SUCCEEDED(t->CreateGradientStopCollection(g, 2, &stops))) t->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, 0}, {0, cardShaderH}), stops, &cardGround_);
            Drop(stops);
        }
        // Veil: radial-gradient(ellipse 185% 86.245% at 50% 96.45%, #171717 26.83%, #17171700 100%) over 308 x 81.
        if (!cardVeil_) {
            ID2D1GradientStopCollection* stops = nullptr; const D2D1_GRADIENT_STOP g[] = {{.2683f, D2D1::ColorF(0x171717, 1)}, {1, D2D1::ColorF(0x171717, 0)}};
            if (SUCCEEDED(t->CreateGradientStopCollection(g, 2, &stops)))
                t->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties({cardShaderW / 2, .9645f * cardVeilH}, {0, 0}, 1.85f * cardShaderW, .86245f * cardVeilH), stops, &cardVeil_);
            Drop(stops);
        }
        // Top corners 22, square bottom: a rounded rectangle reaching 22 below the area, cut by the area's clip.
        if (!cardMask_ && SUCCEEDED(f->CreatePathGeometry(&cardMask_))) {
            ID2D1GeometrySink* sink = nullptr; const float w = art.right - art.left, h = cardArt, r = cardRadius;
            if (SUCCEEDED(cardMask_->Open(&sink))) {
                sink->BeginFigure({0, h}, D2D1_FIGURE_BEGIN_FILLED); sink->AddLine({0, r});
                sink->AddArc(D2D1::ArcSegment({r, 0}, {r, r}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL)); sink->AddLine({w - r, 0});
                sink->AddArc(D2D1::ArcSegment({w, r}, {r, r}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL)); sink->AddLine({w, h});
                sink->EndFigure(D2D1_FIGURE_END_CLOSED); sink->Close(); sink->Release();
            }
        }
        ID2D1Layer* layer = nullptr; D2D1_MATRIX_3X2_F base; t->GetTransform(&base);
        const auto at = D2D1::Matrix3x2F::Translation(art.left, art.top);
        if (cardMask_ && SUCCEEDED(t->CreateLayer(nullptr, &layer))) t->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), cardMask_, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, at), layer);
        else t->PushAxisAlignedClip(R(art), D2D1_ANTIALIAS_MODE_ALIASED);
        if (cardGround_) { t->SetTransform(D2D1::Matrix3x2F::Translation(nodeLeft, nodeTop) * base); t->FillRectangle(D2D1::RectF(0, 0, cardShaderW, cardShaderH), cardGround_); t->SetTransform(base); }
        // The shader node at the target's pixel density; a new picture only when the loop moved on.
        EnsureCardGpu();
        const D2D1_RECT_F node{nodeLeft, nodeTop, nodeLeft + cardShaderW, nodeTop + cardShaderH};
        bool drawn = false;
        if (gpu_.Ready()) {
            const auto px = t->GetPixelSize(); const auto dip = t->GetSize(); const float scale = px.width / std::max(1.f, dip.width);
            const unsigned ow = static_cast<unsigned>(std::lround(cardShaderW * scale)), oh = static_cast<unsigned>(std::lround(cardShaderH * scale));
            const float drift = static_cast<float>(Onboarding::LoopPhase(CardSeconds(now), Onboarding::HalftoneLoopSeconds));
            auto& l = cardLayer_; const bool current = l.bitmap && l.owner == t && l.frame.width == ow && l.frame.height == oh;
            if (!current || l.key != drift) {
                if (gpu_.Render(S::Kind::Halftone, S::HalftoneCard(drift), cardShaderW, cardShaderH, ow, oh, l.frame) && l.Upload(t)) { l.key = drift; l.shaded = now; }
                else if (!current) l.Drop();
            }
            if (l.bitmap && l.owner == t) { t->DrawBitmap(l.bitmap, node, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR); drawn = true; }
        }
        if (!drawn) if (auto* logo = pc_->AssetBitmap(L"onboarding\\halftone-logo.png")) {   // no shader: the plain picture, same framing
            const float side = cardShaderW * .63f, cx = (node.left + node.right) / 2, cy = (node.top + node.bottom) / 2;
            t->DrawBitmap(logo, D2D1::RectF(cx - side / 2, cy - side / 2, cx + side / 2, cy + side / 2), 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        }
        if (cardVeil_) { t->SetTransform(D2D1::Matrix3x2F::Translation(art.left, art.top + cardVeilTop) * base); t->FillRectangle(D2D1::RectF(0, 0, cardShaderW, cardVeilH), cardVeil_); t->SetTransform(base); }
        if (layer) { t->PopLayer(); layer->Release(); } else t->PopAxisAlignedClip();
    }
    void CardButton(Design::Box box, const wchar_t* label, int hit, bool primary, Motion::Time now) {
        auto* t = pc_->RenderTarget(); auto* brush = pc_->SolidBrush(); const auto v = Interaction(hit, now);
        if (primary) { const auto c = Design::Accent::StateColor(Design::Accent::Get(), v.hover, v.press); brush->SetColor(D2D1::ColorF(c.r, c.g, c.b, 1)); }
        else brush->SetColor(D2D1::ColorF(1, 1, 1, 0x14 / 255.f + hoverTint * v.hover + pressTint * v.press));   // #FFFFFF14
        t->FillRoundedRectangle(D2D1::RoundedRect(R(box), Design::Radius::control, Design::Radius::control), brush);
        if (focus_ == hit) pc_->FocusRing(R(box), Design::Radius::control);
        const float w = pc_->TextWidth(label, 14, true, false, 0), x = (box.left + box.right - w) / 2, y = (box.top + box.bottom - 20) / 2;
        pc_->Text(label, {x, y, x + w + 1, y + 20}, 14, primary ? 1.f : 0xBF / 255.f + (1 - 0xBF / 255.f) * std::max(v.hover, v.press), false, true, 0);   // #FFFFFF / #FFFFFFBF
    }
    void Card(float top, Motion::Time now, bool hairline = true) {
        auto* t = pc_->RenderTarget(); auto* brush = pc_->SolidBrush(); if (!t || !brush) return;
        const auto c = CardBoxes(top);
        CardArt(c.art, now);
        const auto& lines = CardLines();
        for (size_t k = 0; k < lines.size() && k < 2; ++k) {
            const float w = pc_->TextWidth(lines[k], 14, true, false, 0), x = (c.text.left + c.text.right - w) / 2, y = c.text.top + k * Layout::cardLine;
            pc_->Text(lines[k], {x, y, x + w + 1, y + Layout::cardLine}, 14, 0xE6 / 255.f, false, true, 0);   // #FFFFFFE6
        }
        CardButton(c.later, TR(settings_default_browser_later), DefaultLater, false, now);
        CardButton(c.make, TR(settings_default_browser_make), DefaultMake, true, now);
        const float px = t->GetSize().width / std::max(1.f, static_cast<float>(t->GetPixelSize().width));
        if (hairline) { brush->SetColor(D2D1::ColorF(1, 1, 1, .04f)); t->FillRectangle(D2D1::RectF(c.card.left, c.card.bottom - px, c.card.right, c.card.bottom), brush); }   // border-bottom: the footer's white 4 % hairline (designer, 2026-11-23; Paper had #FFFFFF14)
    }
    // « BETA » before the version (Paper 2716-0): the chip centred on the version's 24 DIP slot at `y`, from the text's
    // left edge; returns where the version starts (6 DIP after the chip).
    D2D1_RECT_F BetaBox(float y) const {
        const float w = pc_->TextWidth(TR(settings_beta), Layout::betaFont, true, true, Layout::betaTracking) + 2 * Layout::betaPadX;
        const float top = y + (Layout::slot - Layout::betaHeight) / 2;
        return {Layout::textLeft, top, Layout::textLeft + w, top + Layout::betaHeight};
    }
    float Beta(float y) {
        const auto chip = BetaBox(y);
        pc_->FillBox(chip, Layout::betaRadius, D2D1::ColorF(1, 1, 1, 0x0A / 255.f));   // #FFFFFF0A
        pc_->Text(TR(settings_beta), {chip.left + Layout::betaPadX, chip.top + Layout::betaPadY, chip.right - Layout::betaPadX + 1, chip.bottom - Layout::betaPadY}, Layout::betaFont, .5f, true, true, Layout::betaTracking);   // #FFFFFF80
        return chip.right + Layout::betaGap;
    }
    // The root's layout switch (Val's boards 26YE-0 rest, 271F-0 « Panneau latéral », 274F-0 « Compact », 26V2-0 « Classique »).
    float SwitchLabelAlpha(int k, Motion::Time now) const {
        const int hit = LayoutSwitchBase + k;
        return std::max(std::clamp(Interaction(hit, now).hover, 0.f, 1.f), keyboard_ && focus_ == hit && !IsLayoutSwitch(hover_) ? 1.f : 0.f);
    }
    void LayoutSwitch(Motion::Time now) {
        const float y = VersionTop(); const int selected = SwitchSelected();
        pc_->FillBox(R(Layout::SwitchControl(y)), Layout::switchRadius, D2D1::ColorF(1, 1, 1, 0x0A / 255.f));   // #FFFFFF0A
        for (int k = 0; k < BrowserSettings::TabsPositionCount; ++k) {
            const auto b = R(Layout::SwitchSegment(y, k)); const int hit = LayoutSwitchBase + k; const bool active = k == selected;
            const float hv = std::clamp(Interaction(hit, now).hover, 0.f, 1.f);
            if (active || hv > 0) pc_->FillBox(b, Layout::switchSegRadius, D2D1::ColorF(1, 1, 1, active ? 0x1F / 255.f : 0x0A / 255.f * hv));   // #FFFFFF1F / #FFFFFF0A
            if (focus_ == hit && keyboard_) pc_->FocusRing(b, Layout::switchSegRadius);
            const float cx = (b.left + b.right) / 2, cy = (b.top + b.bottom) / 2, s = Layout::switchIcon / 2;
            TabsPositionIcon::Paint(pc_->RenderTarget(), pc_->Factory(), pc_->SolidBrush(), {cx - s, cy - s, cx + s, cy + s}, Layout::switchIcon, k,
                active ? TabsPositionIcon::State::Active : hv > .5f ? TabsPositionIcon::State::Hover : TabsPositionIcon::State::Rest);
        }
        const float top = Layout::SwitchLabelTop(y);
        for (int k = 0; k < BrowserSettings::TabsPositionCount; ++k) {
            const float a = SwitchLabelAlpha(k, now); if (a <= .002f) continue;
            const std::wstring label = SwitchLabel(k); const float w = pc_->TextWidth(label, Layout::switchLabelFont, false, true, Layout::switchLabelTracking), cx = Layout::SwitchLabelCentre(k);
            pc_->Text(label, {cx - w / 2, top, cx + w / 2 + 1, top + Layout::switchLabel}, Layout::switchLabelFont, .5f * a, true, false, Layout::switchLabelTracking);   // #FFFFFF80
        }
    }
    static std::wstring SwitchLabel(int k) {
        static const I18n::Id labels[] = {I18n::Id::layout_switch_classic, I18n::Id::layout_switch_side, I18n::Id::layout_switch_compact};
        return I18n::T(labels[std::clamp(k, 0, 2)]);
    }
    void Footer(View view, Motion::Time now) {
        const float h = Height(), top = h - FooterHeight(view);
        auto* t = pc_->RenderTarget(); auto* brush = pc_->SolidBrush();
        const float px = t->GetSize().width / std::max(1.f, static_cast<float>(t->GetPixelSize().width));
        pc_->Color(1, .04f); t->FillRectangle(D2D1::RectF(Layout::rowLeft, top, Layout::rowRight, top + px), brush);
        if (view == View::Profile) {
            const bool last = LastProfile(); const auto& lines = last ? lastProfileNoteLines_ : profileNoteLines_;
            for (size_t k = 0; k < lines.size(); ++k) Label14(lines[k], Layout::textLeft, top + 13 + k * Layout::descriptionLine, Layout::rowRight, .5f);
            const float y = top + 13 + lines.size() * Layout::descriptionLine + 8;
            if (last) { // « Effacer les données… »: the last profile is never deleted (Paper XXY-0)
                const auto v = Interaction(ProfileClearData, now); const auto row = Layout::Row(y);
                if (v.hover > 0 || v.press > 0) pc_->Round(R(row), Design::Radius::r8, Tint(hoverTint * v.hover + pressTint * v.press));
                if (focus_ == ProfileClearData) pc_->FocusRing(R(row), Design::Radius::r8);
                Label16(TR(settings_clear_data), Layout::textLeft, y + 6, Layout::rowRight - 32, .9f + .1f * v.hover);
                const auto chevron = Layout::Chevron(y); D2D1_MATRIX_3X2_F base; t->GetTransform(&base);
                t->SetTransform(D2D1::Matrix3x2F::Rotation(-90, {(chevron.left + chevron.right) / 2, (chevron.top + chevron.bottom) / 2}) * base);
                pc_->Icon(L"caret", R(chevron), 14, .5f + .3f * v.hover); t->SetTransform(base);
            } else DangerRow(TR(settings_delete_profile), y, ProfileDelete, now, !ProfilesReadOnly());
        } else if (view == View::Emails) {
            for (size_t k = 0; k < emailsNoteLines_.size(); ++k) Label14(emailsNoteLines_[k], Layout::textLeft, top + 13 + k * 20, Layout::rowRight, .5f, 20);
            DangerRow(TR(settings_remove_all), top + 13 + emailsNoteLines_.size() * 20 + 8, EmailsResetAll, now, !emails_.empty() && hooks_.removeEmails);
        } else if (view != View::Sites && view != View::Site) {
            if (CardShown(view) && !CardInList()) { const float o = CardOpacity() * CardSwap(); if (o > .002f) { const bool layered = o < .998f; if (layered) PushOpacity(o); Card(top + 13, now); if (layered) t->PopLayer(); } }
            const float settle = FooterSettle(now); const bool settling = settle < .998f; if (settling) PushOpacity(settle);
            if (SwitchIn(view)) LayoutSwitch(now);
            // Version + check for updates. The glyph spins while a check runs.
            const auto version = hooks_.version ? hooks_.version() : Version{};
            const float y = h - Layout::padBottom - Layout::slot;
            const float versionLeft = version.text.empty() ? Layout::textLeft : BetaBox(y).right + Layout::betaGap;
            // The line opens « À propos » (Paper 1V0L-0): nothing at rest; hover = white 4 % plate (radius 6) and the
            // chevron (white 50 %), the drawer's hover / press / focus ring like its other rows (120 ms, A1).
            const bool about = AboutOn(); float textRight = Layout::Trailing(y, Layout::slot).left - 4;
            if (about) {
                const auto row = Layout::About(y), chevron = Layout::AboutChevron(y);
                RowSurface(row, AboutVersion, now); RowFocus(row, AboutVersion);
                const float shown = focus_ == AboutVersion ? 1.f : Interaction(AboutVersion, now).hover;
                if (shown > .001f) pc_->PathGlyph(DialogKit::Glyph::caretRight, R(chevron), Layout::aboutChevron, D2D1::ColorF(1, 1, 1, .5f * shown));
                textRight = chevron.left - 4;
            }
            // « BETA » over the line's hover plate (which is opaque): it stays on hover, press and keyboard focus (Val, 2026-11-26).
            if (!version.text.empty()) Beta(y);
            pc_->Text(version.text, {versionLeft, y, textRight, y + Layout::slot}, 14, .5f, true, false, -.14f);
            float turn = 0;
            if (Spinning(now)) turn = -SpinDegrees(now); // counter-clockwise, the way the glyph's arrow points
            IconButton(L"reload", Layout::Trailing(y, Layout::slot), CheckUpdates, now, turn, version.canCheck && !version.checking);
            if (settling) t->PopLayer();
        } else if (view == View::Sites) {
            const auto& lines = sitesNoteLines_;
            for (size_t k = 0; k < lines.size() && k < 2; ++k) Label14(lines[k], Layout::textLeft, top + 13 + k * 20, Layout::rowRight, .5f, 20);
            DangerRow(TR(settings_remove_all), top + 13 + 40 + 8, ResetAll, now, !sites_.empty());
        } else DangerRow(TR(settings_remove_permissions), top + 13, ResetSite, now, true);
    }
    // Scroll edge fades (DIP): reach grows with the content hidden on that side, capped by Layout.
    static std::pair<float, float> FadeReach(float scroll, float max) {
        return {std::clamp(scroll, 0.f, Layout::topFade), std::clamp(max - scroll, 0.f, Layout::bottomFade)};
    }
    // One view at a horizontal offset (navigation push/pop).
    void PaintView(int depth, float x, float opacity, Motion::Time now) {
        auto* target = pc_->RenderTarget(); const View view = views_[depth];
        D2D1_MATRIX_3X2_F base; target->GetTransform(&base);
        target->SetTransform(D2D1::Matrix3x2F::Translation(x, 0) * base);
        const bool layered = opacity < .998f; if (layered) PushOpacity(opacity);
        const float c = Design::Surface::canvas, h = Height();
        pc_->Round({0, 0, Layout::width, h}, 0, c); // opaque page: the view beneath never shows through
        // Header
        if (view == View::Main) pc_->Text(TR(settings_title), R(Layout::Title(false)), 16, .9f, false, true, -.16f);
        else {
            IconButton(L"back", Layout::BackButton(), Back, now);
            const std::wstring title = view == View::Site ? SiteTitle() : view == View::Profile ? editor_.Value().name : Title(view);
            pc_->Text(title, R(Layout::Title(true)), 16, .9f, false, true, -.16f);
        }
        IconButton(L"close", Layout::CloseButton(), Close, now);
        // Content, clipped between the header and the footer.
        // Clip and fades share device-pixel-aligned edges (no unfaded sliver at 125/150 %).
        const float dip = target->GetSize().width / std::max(1.f, static_cast<float>(target->GetPixelSize().width));
        const float viewTop = std::ceil((Layout::viewTop - Layout::groupGap / 2) / dip) * dip, viewBottom = std::floor(ViewBottom(view) / dip) * dip;
        const float scroll = scrolls_[depth].Value(now); paintScroll_ = scroll;
        const bool dim = view == View::Main && Searching(); float searchTop = Layout::viewTop - scroll;
        target->PushAxisAlignedClip(D2D1::RectF(0, viewTop, Layout::width, viewBottom), D2D1_ANTIALIAS_MODE_ALIASED);
        const auto slots = Slots(view, now);
        // Three passes: row fills, then the selection plate over them, then row contents.
        auto pass = [&](bool surfaces) { for (const auto& s : slots) {
            if (s.top + s.height < viewTop || s.top > viewBottom || s.opacity <= .002f || (surfaces && (s.kind == Kind::Label || s.kind == Kind::Note || s.kind == Kind::Field || s.kind == Kind::Search || s.kind == Kind::Danger || s.kind == Kind::ProfileRow || s.kind == Kind::Editor || s.kind == Kind::Agent || s.kind == Kind::Cards || s.kind == Kind::Card))) continue;
            if (s.kind == Kind::Search) searchTop = s.top;
            const float opacity = s.opacity * (dim && s.kind != Kind::Search ? Layout::searchDim : 1.f); // results own the root while a query stands
            const bool clipped = s.clipTop > -1e5f, fading = opacity < .998f;
            if (clipped) target->PushAxisAlignedClip(D2D1::RectF(0, std::max(s.clipTop, viewTop), Layout::width, std::min(s.clipBottom, viewBottom)), D2D1_ANTIALIAS_MODE_ALIASED);
            if (fading) PushOpacity(opacity);
            if (surfaces) RowSurface(Layout::Row(s.top, s.height), s.hit, now);
            else switch (s.kind) {
            case Kind::Label: pc_->Text(s.text, {Layout::textLeft, s.top, Layout::rowRight, s.top + 20}, 14, .5f, false, true, -.14f); break;
            case Kind::Note:
                if (s.fine) { for (size_t k = 0; k < s.lines.size(); ++k) { const float y = s.top + Layout::agentNoteTop + k * Layout::agentNoteLine; pc_->Text(s.lines[k], {Layout::textLeft, y, Layout::agentRight, y + Layout::agentNoteLine}, 13, AnnotationSettings::ChatInk::noteAlpha); } break; }
                if (s.tall) { for (size_t k = 0; k < s.lines.size(); ++k) { const float y = s.top + s.padTop + k * Layout::bLine; pc_->Text(s.lines[k], {Layout::textLeft, y, Layout::slotRight + 1, y + Layout::bLine}, 14, s.alpha, false, false, 0); } break; }   // Réglages › Annotations · B: 14/18, untracked
                { const auto lines = s.lines.empty() ? Wrap(s.text, Layout::rowRight - Layout::textLeft) : s.lines; for (size_t k = 0; k < lines.size(); ++k) Label14(lines[k], Layout::textLeft, s.top + k * 20, Layout::rowRight, s.alpha, 20); break; }
            case Kind::Engine: EngineRow(s, now); break;
            case Kind::Search: SearchRow(s, now); break;
            case Kind::Danger: DangerContent(s, now); break;
            case Kind::Switch: SwitchRow(s, now); break;
            case Kind::Segmented: SegmentedRow(s, now); break;
            case Kind::Folder: FolderRow(s, now); break;
            case Kind::Value: if (s.tall) ValueRowB(s, now); else ValueRow(s, now); break;
            case Kind::Nav: if (s.tall) NavRowB(s, now); else NavRow(s, now); break;
            case Kind::Cards: OpensCards(s, now); break;
            case Kind::SiteRow: SiteRow(s, now); break;
            case Kind::EmailRow: EmailRow(s, now); break;
            case Kind::Button: CardButton(ButtonBox(s), s.text.c_str(), s.hit, false, now); break;
            case Kind::Field: FieldRow(s, now); break;
            case Kind::ProfileRow: ProfileRow(s, now); break;
            case Kind::Editor: editor_.Paint(*pc_, {Layout::textLeft, s.top}); break;
            case Kind::Agent: AgentRow(s, now); break;
            case Kind::Card: Card(s.top, now, false); break;   // QC Réglages 18: the list's last row
            }
            if (fading) target->PopLayer();
            if (clipped) target->PopAxisAlignedClip();
        } };
        pass(true); if (view == View::Engine) Plate(now, scroll); pass(false);
        if (dim) ResultCardPaint(searchTop, now);
        // Scroll edge effects: content dissolves into the canvas where more lies beyond.
        const float max = MaxScroll(view, now, false);
        // The fade is always opaque canvas AT the edge (what the clip cuts is never visible) and only
        // its reach follows the distance left to scroll, so it eases away continuously at either end.
        // (It used to dim the whole overlay instead — by the top fade's 16 DIP — which near the bottom
        // let half-clipped rows show through, cut by a hard line at the footer.)
        const auto [topReach, bottomReach] = FadeReach(scroll, max);
        if (fade_ && topReach > 0) {
            fade_->SetStartPoint({0, viewTop + topReach}); fade_->SetEndPoint({0, viewTop});
            target->FillRectangle(D2D1::RectF(0, viewTop, Layout::width, viewTop + topReach), fade_);
        }
        if (fade_ && bottomReach > 0) {
            fade_->SetStartPoint({0, viewBottom - bottomReach}); fade_->SetEndPoint({0, viewBottom});
            target->FillRectangle(D2D1::RectF(0, viewBottom - bottomReach, Layout::width, viewBottom), fade_);
        }
        target->PopAxisAlignedClip();
        Footer(view, now);
        if (layered) target->PopLayer();
        target->SetTransform(base);
    }
    void Paint(Motion::Time now) {
        auto* target = pc_->RenderTarget(); auto* brush = pc_->SolidBrush(); if (!target || !brush) return;
        if (!fade_) {
            const float c = Design::Surface::canvas;
            D2D1_GRADIENT_STOP stops[] = {{0, D2D1::ColorF(c, c, c, 0)}, {1, D2D1::ColorF(c, c, c, 1)}};
            if (FAILED(target->CreateGradientStopCollection(stops, 2, &stops_)) ||
                FAILED(target->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, 0}, {0, 1}), stops_, &fade_))) { Drop(fade_); Drop(stops_); }
        }
        const float c = Design::Surface::canvas, h = Height();
        target->Clear(D2D1::ColorF(c, c, c, 1));
        pc_->keyboardModality = keyboard_;
        // Navigation: views below the current position slide 30% left and dim; the
        // one above enters from the right edge (iOS push). Reduced motion: no travel.
        const float pos = page_.Value(now); const int lo = std::clamp(static_cast<int>(std::floor(pos)), 0, MaxDepth - 1), hi = std::min(MaxDepth - 1, lo + 1);
        target->PushAxisAlignedClip(D2D1::RectF(0, 0, Layout::width, h), D2D1_ANTIALIAS_MODE_ALIASED);
        const float t = pos - lo;
        if (t < .001f || lo == hi) PaintView(lo, 0, 1, now);
        else { PaintView(lo, -.3f * Layout::width * t, 1 - .5f * t, now); PaintView(hi, Layout::width * (1 - t), 1, now); }
        target->PopAxisAlignedClip();
        // Leading edge: one physical pixel, a touch lighter than the canvas (as the download drawer), on the page's side
        // (#143: the right edge when docked on the left).
        const float px = target->GetSize().width / std::max(1.f, static_cast<float>(target->GetPixelSize().width)), edge = left_ ? target->GetSize().width - px : 0.f;
        pc_->Color(1, .02f); target->FillRectangle(D2D1::RectF(edge, 0, edge + px, h), brush);
    }
    void PaintNow() {
        if (!pc_->RenderTarget()) pc_->Resize();
        auto* target = pc_->RenderTarget(); if (!target) return;
        target->BeginDraw(); target->SetTransform(D2D1::Matrix3x2F::Translation(OffsetDip(), 0)); Paint(Motion::Now()); target->SetTransform(D2D1::Matrix3x2F::Identity()); chrome_.KeyOut(LeadDip(), left_); KeyCorners();
        if (target->EndDraw() == D2DERR_RECREATE_TARGET) { Drop(fade_); Drop(stops_); DropCard(); pc_->RecreateTarget(); }
    }

    // ---- Input -----------------------------------------------------------------
    int HitAt(float x, float y) const {
        x -= OffsetDip();   // window DIP -> content DIP while it slides
        const View view = Current(); const float h = Height();
        auto in = [x, y](Design::Box b) { return x >= b.left && x < b.right && y >= b.top && y < b.bottom; };
        if (page_.Moving(Motion::Now())) return None;
        if (in(Layout::CloseButton())) return Close;
        if (view != View::Main && in(Layout::BackButton())) return Back;
        const float footerTop = h - FooterHeight(view);
        if (view == View::Profile) {
            const float y = footerTop + 13 + (LastProfile() ? lastProfileNoteLines_ : profileNoteLines_).size() * Layout::descriptionLine + 8;
            if (in(Layout::Row(y))) return LastProfile() ? ProfileClearData : ProfilesReadOnly() ? None : ProfileDelete;
        } else if (view == View::Emails) { if (!emails_.empty() && hooks_.removeEmails && in(Layout::Row(footerTop + 13 + emailsNoteLines_.size() * 20 + 8))) return EmailsResetAll; }
        else if (view != View::Sites && view != View::Site) {
            if (in(Layout::Trailing(h - Layout::padBottom - Layout::slot, Layout::slot))) return CheckUpdates;
            if (AboutOn() && in(Layout::About(h - Layout::padBottom - Layout::slot))) return AboutVersion;
            if (SwitchIn(view)) { const int k = SwitchAt(x, y); if (k >= 0) return LayoutSwitchBase + k; }
            if (CardIn(view) && !CardInList()) { const auto c = CardBoxes(footerTop + 13); if (in(c.later)) return DefaultLater; if (in(c.make)) return DefaultMake; }
        } else if (view == View::Sites) { if (!sites_.empty() && in(Layout::Row(footerTop + 13 + 40 + 8))) return ResetAll; }
        else if (in(Layout::Row(footerTop + 13))) return ResetSite;
        if (y < Layout::viewTop - Layout::groupGap / 2 || y >= footerTop) return None;
        if (view == View::Main && Searching()) {
            // While results stand, only the field and the card answer; the dimmed root dismisses.
            const float fieldTop = Layout::viewTop - scrolls_[0].Value(Motion::Now());
            if (in(ClearBox(fieldTop))) return SearchDismiss;
            if (in(Layout::Row(fieldTop, Layout::field))) return SearchField;
            const auto card = ResultCard(fieldTop);
            if (in(card)) { const int i = static_cast<int>((y - card.top) / Layout::resultRow); return i < static_cast<int>(results_.size()) ? ResultBase + i : None; }
            return SearchDismiss;
        }
        for (const auto& s : Slots(view, Motion::Now())) {
            if (s.kind == Kind::Agent && s.manual && s.opacity >= .5f && in(ManualLink(s))) return ManualHit(AnnotationSettings::ChatAppAt(s.index));   // the link, whatever its button does
            if (s.kind == Kind::Card) { if (CardIn(view) && s.opacity >= .5f && y >= s.clipTop && y < s.clipBottom) { const auto c = CardBoxes(s.top); if (in(c.later)) return DefaultLater; if (in(c.make)) return DefaultMake; } continue; }
            if (!s.hit || s.opacity < .5f || s.disabled) continue;
            if (s.kind == Kind::EmailRow && in(Layout::EmailRemoveBox(s.top)) && y >= s.clipTop && y < s.clipBottom) return EmailRemoveBase + s.index;   // its ✕
            if (s.kind == Kind::Agent) { if (in(AgentAction(s))) return s.hit; continue; }   // only the button answers
            if (s.kind == Kind::Button) { if (in(ButtonBox(s)) && y >= s.clipTop && y < s.clipBottom) return s.hit; continue; }
            if (s.kind == Kind::Segmented) { for (int k = 0; k < BrowserSettings::TabsPositionCount; ++k) { const auto b = SegmentBox(s, k); if (x >= b.left && x < b.right && y >= b.top && y < b.bottom && y >= s.clipTop && y < s.clipBottom) return TabsLayoutBase + k; } continue; }
            if (s.kind == Kind::Cards) { for (int k = 0; k < 2; ++k) if (in(Layout::OpensCard(s.top, k))) return OpensBase + k; continue; }   // a whole card (preview and caption)
            if (in(Layout::Row(s.top, s.height)) && y >= s.clipTop && y < s.clipBottom) return s.hit;
        }
        return None;
    }
    std::vector<int> FocusOrder() const {
        const View view = Current(); std::vector<int> order;
        if (view != View::Main) order.push_back(Back);
        order.push_back(Close);
        if (view == View::Main && Searching()) { order.push_back(SearchField); for (size_t i = 0; i < results_.size(); ++i) order.push_back(ResultBase + static_cast<int>(i)); return order; }
        for (const auto& s : Slots(view, Motion::Now())) {
            if (s.kind == Kind::Card) { if (CardIn(view)) { order.push_back(DefaultLater); order.push_back(DefaultMake); } continue; }   // after the last rubric
            if (s.kind == Kind::Segmented) { for (int k = 0; k < BrowserSettings::TabsPositionCount; ++k) order.push_back(TabsLayoutBase + k); continue; }   // #127: each segment
            if (s.kind == Kind::Cards) { if (s.index >= 0) order.push_back(OpensBase + s.index); continue; }   // a radio group: Tab reaches the chosen card, ← → the other
            const bool manualFirst = s.kind == Kind::Agent && s.manual && s.manualFirst && s.opacity > .5f;   // QC chat 5: the strong « Installer moi-même ↗ » comes first
            if (manualFirst) order.push_back(ManualHit(AnnotationSettings::ChatAppAt(s.index)));
            if (s.hit && s.opacity > .5f && (!s.disabled || s.kind == Kind::Agent)) order.push_back(s.hit);   // a busy agent button keeps the focus
            if (s.kind == Kind::Agent && s.manual && s.opacity > .5f && !manualFirst) order.push_back(ManualHit(AnnotationSettings::ChatAppAt(s.index)));   // then its link
        }
        if (view == View::Profile) { if (LastProfile()) order.push_back(ProfileClearData); else if (!ProfilesReadOnly()) order.push_back(ProfileDelete); }
        else if (view == View::Emails) { if (!emails_.empty() && hooks_.removeEmails) order.push_back(EmailsResetAll); }
        else if (view != View::Sites && view != View::Site) {
            if (CardIn(view) && !CardInList()) { order.push_back(DefaultLater); order.push_back(DefaultMake); }
            if (SwitchIn(view)) for (int k = 0; k < BrowserSettings::TabsPositionCount; ++k) order.push_back(LayoutSwitchBase + k);   // the layout switch, left to right
            if (AboutOn()) order.push_back(AboutVersion);   // the version line, then its update button (left to right)
            if (hooks_.version && hooks_.version().canCheck) order.push_back(CheckUpdates);
        }
        else if (view == View::Sites) { if (!sites_.empty()) order.push_back(ResetAll); }
        else order.push_back(ResetSite);
        return order;
    }
    void Interact(int hover, int pressed) {
        hover_ = hover; pressed_ = pressed; const auto now = Motion::Now();
        motion_.SetInteraction(hover_, pressed_ == hover_ ? pressed_ : 0, now);
        SyncSwitchLabel(now);
        for (int i = 0; i < SwitchCount; ++i)
            knobPress_[i].Set(pressed_ == SwitchHits[i] && hover_ == SwitchHits[i] ? 1.f : 0.f, now, Motion::Milliseconds(0), Reduced() ? Motion::Milliseconds(0) : Timing::press, Downloads::Curves::emphasized);
        Invalidate(); Schedule(now);
    }
    void Repoint() {
        if (!hwnd_ || !visible_) return;
        POINT p; GetCursorPos(&p); ScreenToClient(hwnd_, &p); RECT client; GetClientRect(hwnd_, &client);
        const float s = 96.f / Dpi(); Interact(PtInRect(&client, p) ? HitAt(p.x * s, p.y * s) : 0, pressed_);
    }
    void Schedule(Motion::Time now) { if (hooks_.schedule) hooks_.schedule(now); }
    void ScrollTo(float target, Motion::Time now) {
        target = std::clamp(target, 0.f, MaxScroll(Current(), now, true));
        scrolls_[depth_].Set(target, now, Motion::Milliseconds(0), Reduced() ? Motion::Milliseconds(0) : Downloads::DrawerMotion::scroll);
    }
    void Reveal(int hit) {
        const auto now = Motion::Now(); const float scroll = scrolls_[depth_].Target();
        for (const auto& s : Slots(Current(), now, true)) {
            if (s.hit != hit && !(s.kind == Kind::Cards && IsOpens(hit)) && !(s.kind == Kind::Card && (hit == DefaultLater || hit == DefaultMake))) continue;   // « S'ouvre en »: either card is in its slot
            // Clear of the edge fades, so a focused row never sits half dissolved.
            const float top = Layout::viewTop + (scroll > 0 ? Layout::topFade / 2 : 0), bottom = ViewBottom(Current()) - Layout::bottomFade;
            if (s.top < top) ScrollTo(scroll - (top - s.top), now);
            else if (s.top + s.height > bottom) ScrollTo(scroll + (s.top + s.height - bottom), now);
            return;
        }
    }
    // Modal work (folder picker, confirmation, choice menus) must not close the drawer it came from.
    template<class F> void Modal(F f) { modal_ = true; f(); modal_ = false; if (visible_ && !closing_) { Activated(); Changed(); } }
    // A value row's choices, right-aligned under it (screen pixels).
    int Choose(const std::vector<ContextMenu::Item>& items, int hit, bool keyboard) {
        if (!hooks_.choose) return 0;
        for (const auto& s : Slots(Current(), Motion::Now())) {
            if (s.hit != hit) continue;
            const auto row = Layout::Row(s.top, s.height);
            RECT r{Px(row.left), Px(row.top), Px(row.right), Px(row.bottom)}; MapWindowPoints(hwnd_, nullptr, reinterpret_cast<POINT*>(&r), 2);
            int chosen = 0; Modal([&] { chosen = hooks_.choose(items, r, keyboard); });
            return chosen;
        }
        return 0;
    }
    void Navigate(int depth, Motion::Time now) {
        depth = std::clamp(depth, 0, MaxDepth - 1);
        if (depth > depth_) scrolls_[depth].Snap(0);
        // Popping back lands keyboard focus on the row that pushed the view.
        const int from = depth_; const View left = views_[from]; depth_ = depth; motion_.ClearInteractions();
        if (editing_) Commit(false);
        if (left == View::Profile && depth < from) { editor_.Blur(); editor_.Hide(); }
        focus_ = depth < from && keyboard_ ? (left == View::Site ? SiteBase + std::max(0, site_) : left == View::Profile ? ProfileRowBase + std::max(0, profileIndex_) : Opener(left)) : 0;
        if (focus_) { const auto order = FocusOrder(); if (std::find(order.begin(), order.end(), focus_) == order.end()) focus_ = 0; }
        if (uia_.Listening()) uia_.ChildrenChanged(DrawerKey);
        page_.Set(static_cast<float>(depth), now, Motion::Milliseconds(0), Reduced() ? Motion::Milliseconds(0) : Timing::page, Timing::pageSpring);
    }
    void Push(View v, Motion::Time now) {
        if (depth_ + 1 >= MaxDepth) return;
        views_[depth_ + 1] = v; leavingSite_.clear();   // a new page: never the removed site's copy
        if (v == View::Engine) plate_.Snap(EngineTop(SelectedIndex()));
        if (v == View::Agents) LoadChat(true);   // from its row or a search result: detected again as it opens
        Navigate(depth_ + 1, now);
    }
    // Search ---------------------------------------------------------------------------
    void SetQuery(std::wstring q) {
        query_ = std::move(q); results_ = Find();
        motion_.ClearInteractions(); if (IsResult(focus_)) focus_ = 0;
        Invalidate(); Schedule(Motion::Now());
    }
    // The rows a query can reach here: those this drawer shows (Profils in a normal window, the vault's list while active).
    std::vector<SearchResult> Find() const { return SearchSettings(query_, AnnotationsOn(), static_cast<bool>(hooks_.importData), ChatOn(), !profiles_.empty(), hooks_.vaultInfo && hooks_.vaultInfo().first, emailsShown_); }
    void ClearSearch() { if (edit_ && editing_ == SearchField) SetWindowTextW(edit_, L""); SetQuery(L""); }
    // A result: a switch toggles where it is; anything else opens its view on the row.
    void OpenResult(int index, bool keyboard) {
        if (index < 0 || index >= static_cast<int>(results_.size())) return;
        const auto& e = *results_[index].entry; const auto now = Motion::Now();
        if (SwitchIndex(e.hit) >= 0) { Activate(e.hit, keyboard); return; }
        if (editing_) EndEdit();
        if (e.view != View::Main) Push(e.view, now);
        else ClearSearch();
        keyboard_ = true; focus_ = e.hit == OpensBase ? OpensBase + std::max(0, layout_) : e.hit; Reveal(e.hit);
        Repoint(); RefreshTips(); Invalidate(); Schedule(now);
    }
    void LoadSites() {
        if (!hooks_.loadSites) { sitesLoaded_ = true; return; }
        const unsigned ticket = ++loadTicket_; loadStart_ = Motion::Now();
        hooks_.loadSites([this, ticket](std::vector<BrowserSettings::Site> sites) {
            if (ticket != loadTicket_ || !hwnd_) return; // a newer load superseded this one
            sites_ = std::move(sites); sitesLoaded_ = true;
            if (sitesEnterPending_) { sitesEnterPending_ = false; sitesEntering_ = !sites_.empty(); sitesEnterAt_ = Motion::Now(); }   // « Annuler »: the rows come back
            if (Current() == View::Site && (site_ < 0 || site_ >= static_cast<int>(sites_.size()))) Navigate(depth_ - 1, Motion::Now());
            if (visible_) { auto order = FocusOrder(); if (focus_ && std::find(order.begin(), order.end(), focus_) == order.end()) focus_ = 0; RefreshTips(); Invalidate(); Schedule(Motion::Now()); }
        });
    }
    // ---- « Annotations » ---------------------------------------------------
    // Asks the host for the annotation count (async, off the UI thread there).
    void LoadAnnotations() {
        if (!AnnotationsOn()) return;
        if (hooks_.countAnnotations) {
            const unsigned ticket = ++countTicket_;
            hooks_.countAnnotations([this, ticket](std::size_t n) { if (ticket == countTicket_ && hwnd_) { annotationCount_ = n; AnnotationsRelaid(); } });
        }
    }
    void AnnotationsRelaid() {
        if (!visible_) return;
        auto order = FocusOrder(); if (focus_ && std::find(order.begin(), order.end(), focus_) == order.end()) focus_ = 0;
        RefreshTips(); Invalidate(); Schedule(Motion::Now());
    }
    void Announce(const std::wstring& text) { announced_ = text; if (uia_.Listening()) uia_.Notify(HitBase + Close, text.c_str(), L"Reglages"); }   // i18n-exempt: UIA activity id
    // ---- « Agents » ------------------------------------------------------------
    // Reads the chat agents' status (cheap: the host keeps it); `detect`: also asks for a new detection (the view opens),
    // whose answer comes back through ChatAgentsChanged().
    void LoadChat(bool detect) {
        if (!ChatOn()) return;
        ApplyChat(hooks_.chatAgents(), false);
        if (detect && hooks_.refreshChatAgents) hooks_.refreshChatAgents();
    }
    // A new status: the rows follow; while « Agents » is on screen, a screen reader hears what changed (« Claude Code :
    // Installation… », « Codex : Version 0.9 »).
    void ApplyChat(const AnnotationSettings::ChatAgents& next, bool announce) {
        namespace AS = AnnotationSettings;
        const auto now = Motion::Now();   // the download icon runs while « Installation… » shows (no percentage: an empty ring, the arrow bobbing)
        const bool shown = visible_ && DepthOf(View::Agents) >= 0 && !Reduced();
        const auto was = chatAgents_; chatAgents_ = next; MeasureChat(shown);
        for (int i = 0; i < AS::ChatAppCount; ++i) {
            const auto app = AS::ChatAppAt(i); const size_t k = static_cast<size_t>(i);
            installIcons_[k].Update(AS::ChatIconAnimated(next[app]), 0.f, false, now, Reduced());
            // #11: an install that ends plays its end (success morph into the check, or the fade to the error icon)
            if (was[app].state == AS::ChatState::Installing && next[app].state != AS::ChatState::Installing) {
                installEnd_[k] = next[app].state == AS::ChatState::Ready ? 1 : next[app].state == AS::ChatState::InstallFailed ? 2 : 0; installEndAt_[k] = now;
            } else if (next[app].state == AS::ChatState::Installing) installEnd_[k] = 0;
        }
        if (shown) Schedule(now);
        if (announce && visible_ && Current() == View::Agents)
            for (int i = 0; i < AS::ChatAppCount; ++i) { const auto app = AS::ChatAppAt(i); if (was[app].state != next[app].state) Announce(TRF(agents_announce_status, AS::ChatAppName(app), AS::ChatStatusText(next[app]) + (next[app].reason.empty() ? std::wstring() : L". " + next[app].reason))); }   // QC chat 5: and why
        AnnotationsRelaid();
    }
    // The row's button, from its click (mouse, Entrée, Espace) ONLY: the host turns Installer / Réessayer
    // into AgentStatus::Install / Retry(UserClicked(agent)) on the spot — the click IS the consent — and Se connecter into
    // AgentStatus::SignIn. Nothing here runs by itself.
    void ChatAgentAction(AnnotationSettings::ChatApp app) {
        namespace AS = AnnotationSettings; const auto& a = chatAgents_[app];
        if (!AS::ChatActionEnabled(a) || !hooks_.chatAgentAction) return;
        hooks_.chatAgentAction(app, AS::ChatActionFor(a));
    }
    // « Installer moi-même ↗ »: the host opens the official page (its command to paste is there).
    void ChatManualInstall(AnnotationSettings::ChatApp app) {
        if (!AnnotationSettings::ChatManualLink(chatAgents_[app]) || !hooks_.chatAgentAction) return;
        hooks_.chatAgentAction(app, AnnotationSettings::ChatAction::ManualInstall);
    }
    // ---- « Annotations » · B ----------------------------------------------------------------------------
    // Reads the chat's layout and new-site choices again (and the lists of their agent); the cards' border crosses over
    // (120 ms) when `animate` and shown.
    void ReadChatSettings(bool animate) {
        const bool on = AnnotationsOn();   // no section (compiled out, a private window): the chat's files are not even read
        layout_ = on && hooks_.chatLayoutComment ? (hooks_.chatLayoutComment() ? 0 : 1) : -1;
        if (on && NewSiteOn()) { newSite_ = hooks_.newSite(); lists_ = hooks_.newSiteLists(AnnotationSettings::AgentShown(newSite_)); }
        const float target = layout_ == 1 ? 1.f : 0.f;
        if (animate && visible_ && !Reduced()) opens_.Set(target, Motion::Now(), Motion::Milliseconds(0), Timing::opens); else opens_.Snap(target);
        MeasureB();
    }
    // « S'ouvre en »: a card chosen (click, Entrée / Espace, ← →, UIA). The chat does the switching (the band's own path) and
    // answers through AnnotationSettingsChanged(); read again here as well, for a host that does not answer.
    void ChooseLayout(int k) {
        if (layout_ < 0 || k == layout_ || !hooks_.setChatLayout) return;
        hooks_.setChatLayout(k == 0);
        ReadChatSettings(true);
        if (uia_.Listening()) uia_.ChildrenChanged(DrawerKey);
    }
    // « Pour un nouveau site »: the row's list of choices (the Réglages choice menu, « menu décrit »).
    //   Agent: Claude Code / Codex, each with its state as « Réglages › Agents » says it; another agent drops the model.
    //   Modèle: the agent's models as the chat's picker lists them (never its « Default » alias), a separator, its efforts.
    //   Autorisations: the chat's four mode lines with their words (Paper 14RK-0).
    void ChooseNewSite(int hit, bool keyboard) {
        namespace AS = AnnotationSettings; if (!NewSiteOn()) return;
        auto next = newSite_; std::vector<ContextMenu::Item> items;
        if (hit == NewSiteAgent) {
            const auto shown = AS::AgentShown(newSite_);
            for (int i = 0; i < AS::ChatAppCount; ++i) {
                const auto app = AS::ChatAppAt(i); auto item = ContextMenu::Command(i + 1, AS::ChatAppName(app), L"", true, app == shown);
                if (ChatOn()) item.description = AS::ChatStatusText(chatAgents_[app]); items.push_back(item);
            }
            const int chosen = Choose(items, hit, keyboard); if (chosen <= 0) return;
            const auto app = AS::ChatAppAt(chosen - 1); if (app == shown) return;
            next.agent = AS::AgentId(app); next.model.clear();   // a model belongs to its agent
            if (!AS::FindChoice(hooks_.newSiteLists(app).efforts, next.effort)) next.effort.clear();
        } else if (hit == NewSiteModel) {
            constexpr int effortBase = 1000; const auto* model = AS::ModelShown(lists_, newSite_.model); const auto* effort = AS::EffortShown(lists_, newSite_.effort);
            for (size_t i = 0; i < lists_.models.size(); ++i) {
                const auto& m = lists_.models[i]; auto item = ContextMenu::Command(static_cast<int>(i) + 1, m.name.empty() ? std::wstring(m.id.begin(), m.id.end()) : m.name, L"", true, model && model->id == m.id);
                item.description = m.description; items.push_back(item);
            }
            if (!lists_.efforts.empty()) {
                if (!items.empty()) items.push_back(ContextMenu::Separator());
                for (size_t i = 0; i < lists_.efforts.size(); ++i) {
                    const auto& e = lists_.efforts[i]; auto item = ContextMenu::Command(effortBase + static_cast<int>(i) + 1, AS::EffortName(e.id, e.name), L"", true, effort && effort->id == e.id);
                    item.help = TR(annotations_effort_help); items.push_back(item);
                }
            }
            const int chosen = Choose(items, hit, keyboard); if (chosen <= 0) return;
            if (chosen > effortBase) { if (chosen - effortBase - 1 < static_cast<int>(lists_.efforts.size())) next.effort = lists_.efforts[static_cast<size_t>(chosen - effortBase - 1)].id; }
            else if (chosen - 1 < static_cast<int>(lists_.models.size())) next.model = lists_.models[static_cast<size_t>(chosen - 1)].id;
        } else {
            const std::string shown = AS::ModeShown(newSite_.mode);
            for (int i = 0; i < AS::ModeKindCount; ++i) {
                auto item = ContextMenu::Command(i + 1, AS::ModeName(AS::ModeKinds[i]), L"", true, shown == AS::ModeKinds[i]);
                item.description = AS::ModeDescription(AS::ModeKinds[i], AS::AgentShown(newSite_)); items.push_back(item);
            }
            const int chosen = Choose(items, hit, keyboard); if (chosen <= 0 || chosen > AS::ModeKindCount) return;
            next.mode = AS::ModeKinds[chosen - 1];
        }
        if (next == newSite_) return;
        hooks_.setNewSite(next); ReadChatSettings(false);
        if (uia_.Listening()) uia_.ChildrenChanged(DrawerKey);
    }
    // ---- UI Automation: the whole drawer ----------------------------------------------------------------
    // The drawer (Pane) and its header (Retour / Fermer); Réglages › Profils: the profile list (List +
    // ListItems, current one selected), the detail editor (Edit, List/ListItem radios, Sliders with RangeValue,
    // hex Edit) and its footer action; every other view (root « Profils » row included): one node per row
    // (SlotNodes), toggles, values, folders, agents… Controls are keyed HitBase + hit.
    Accessibility::Bridge uia_;
    static constexpr long long DrawerKey = 1, ListKey = 2, EditorBase = 3000, HitBase = 10000, TextBase = 100000;
    static constexpr UINT UiaInvoke = WM_APP + 52;
    long long FocusKey() const {
        if (focus_ == ProfileEditorHit) { const int f = editor_.Focus(); return f ? EditorBase + (f == ProfileEditor::Icons ? 100 + editor_.IconIndex() : f) : 0; }
        return focus_ ? HitBase + focus_ : 0;
    }
    void RaiseFocus() { if (uia_.Listening() && FocusKey()) uia_.Raise(FocusKey(), UIA_AutomationFocusChangedEventId); }
    RECT ScreenOf(Design::Box b) const {
        RECT w{}; GetWindowRect(hwnd_, &w); const float k = Dpi() / 96.f;
        return {w.left + static_cast<LONG>(b.left * k), w.top + static_cast<LONG>(b.top * k), w.left + static_cast<LONG>(b.right * k), w.top + static_cast<LONG>(b.bottom * k)};
    }
    std::vector<Accessibility::Node> UiaNodes() const {
        std::vector<Accessibility::Node> nodes; if (!hwnd_ || !visible_) return nodes;
        const View view = Current(); RECT win{}; GetWindowRect(hwnd_, &win);
        Accessibility::Node pane; pane.key = DrawerKey; pane.role = Accessibility::Role::Group; pane.focusable = false; pane.bounds = win; pane.automationId = L"SettingsDrawer";
        pane.name = view == View::Profile ? editor_.Value().name : Title(view); nodes.push_back(pane);
        auto button = [&](int hit, const std::wstring& name, Design::Box box, const wchar_t* id) {
            Accessibility::Node n; n.key = HitBase + hit; n.parent = DrawerKey; n.role = Accessibility::Role::Button; n.name = name; n.automationId = id; n.bounds = ScreenOf(box); nodes.push_back(n);
        };
        if (view != View::Main) { button(Back, TR(common_back), Layout::BackButton(), L"SettingsBack"); nodes.back().accelerator = TR(key_backspace); }
        button(Close, TR(settings_close), Layout::CloseButton(), L"SettingsClose"); nodes.back().accelerator = TR(key_escape);
        const auto now = Motion::Now();
        if (view != View::Profiles && view != View::Profile) SlotNodes(nodes, view);
        else if (view == View::Profiles) {
            Accessibility::Node list; list.key = ListKey; list.parent = DrawerKey; list.role = Accessibility::Role::List; list.name = TRP(settings_profiles_count, profiles_.size()); list.focusable = false; list.automationId = L"ProfileList"; list.bounds = win; nodes.push_back(list);
            for (const auto& sl : Slots(View::Profiles, now)) {
                if (sl.kind != Kind::ProfileRow) continue;
                Accessibility::Node n; n.key = HitBase + sl.hit; n.parent = ListKey; n.role = Accessibility::Role::ListItem; n.name = sl.current ? TRF(settings_profile_this_window, sl.text) : sl.text;
                n.selected = sl.current; n.position = sl.index + 1; n.count = static_cast<int>(profiles_.size()); n.automationId = L"ProfileListItem"; n.help = TR(settings_profile_open_detail); n.bounds = ScreenOf(Layout::Row(sl.top, sl.height)); nodes.push_back(n);
            }
        } else if (view == View::Profile) {
            auto ed = editor_.Nodes(EditorBase, DrawerKey, win); nodes.insert(nodes.end(), ed.begin(), ed.end());
            const float y = Height() - FooterHeight(View::Profile) + 13 + (LastProfile() ? lastProfileNoteLines_ : profileNoteLines_).size() * Layout::descriptionLine + 8;
            if (LastProfile()) button(ProfileClearData, TR(settings_clear_data), Layout::Row(y), L"ProfileClearData");
            else { button(ProfileDelete, TR(settings_delete_profile), Layout::Row(y), L"ProfileDelete"); nodes.back().enabled = !ProfilesReadOnly(); nodes.back().help = TR(settings_profile_delete_note); }
        }
        return nodes;
    }
    // Every view but Profils: one node per row of the view on screen, in reading order (UiaNodes adds the
    // pane and the header). Static text is keyed from TextBase, controls HitBase + hit.
    void SlotNodes(std::vector<Accessibility::Node>& out, View view) const {
        using Accessibility::Role;
        auto add = [&](long long hitOrText, Role role, std::wstring name, Design::Box b) -> Accessibility::Node& {
            Accessibility::Node n; n.key = hitOrText >= TextBase ? hitOrText : HitBase + hitOrText; n.parent = DrawerKey; n.role = role; n.name = std::move(name); n.bounds = ScreenOf(b); out.push_back(std::move(n)); return out.back();
        };
        auto join = [](const std::vector<std::wstring>& lines) { std::wstring t; for (const auto& l : lines) t += (t.empty() ? L"" : L" ") + l; return t; };
        long long textKey = TextBase;
        const float top = Layout::viewTop - Layout::groupGap / 2, bottom = ViewBottom(view);
        if (view == View::Main && Searching()) {
            const float fieldTop = Layout::viewTop - scrolls_[0].Value(Motion::Now());
            auto& f = add(SearchField, Role::Edit, TR(settings_search_placeholder), Layout::Row(fieldTop, Layout::field)); f.value = query_;
            const auto card = ResultCard(fieldTop);
            for (size_t i = 0; i < results_.size(); ++i) {
                auto& n = add(ResultBase + static_cast<int>(i), Role::Button, I18n::T(results_[i].entry->title.id), {card.left, card.top + i * Layout::resultRow, card.right, card.top + (i + 1) * Layout::resultRow});
                n.help = I18n::T(results_[i].entry->path.id); if (SwitchIndex(results_[i].entry->hit) >= 0) n.toggle = SwitchValue(results_[i].entry->hit) ? 2 : 1;
            }
            return;
        }
        for (const auto& s : Slots(view, Motion::Now())) {
            if (s.opacity < .5f) continue;
            const auto box = Layout::Row(s.top, s.height); const bool offscreen = s.top + s.height <= top || s.top >= bottom;
            Accessibility::Node* n = nullptr;
            switch (s.kind) {
            case Kind::Label: n = &add(textKey++, Role::Text, s.text, box); n->focusable = false; break;
            case Kind::Note: n = &add(textKey++, Role::Text, s.text, box); n->focusable = false; break;
            case Kind::Search: n = &add(s.hit, Role::Edit, TR(settings_search_placeholder), box); n->value = query_; break;
            case Kind::Field: n = &add(s.hit, Role::Edit, s.hit == CustomSearchField ? TR(settings_custom_search_name) : TR(settings_homepage_name), box); n->value = FieldValue(s.hit); n->help = FieldMessage(s.hit); break;   // a displayed error is what is read (QC Réglages 8)
            case Kind::Engine: n = &add(s.hit, Role::Button, BrowserSettings::Info(static_cast<Engine>(s.index)).name, box); n->selected = s.index == SelectedIndex(); break;
            case Kind::Switch: n = &add(s.hit, Role::Button, s.text, box); n->toggle = SwitchValue(s.hit) ? 2 : 1; n->help = join(s.lines); break;
            case Kind::Segmented: for (int k = 0; k < BrowserSettings::TabsPositionCount; ++k) { const auto b = SegmentBox(s, k); auto* seg = &add(TabsLayoutBase + k, Role::Button, BrowserSettings::Info(static_cast<BrowserSettings::TabsPosition>(k)).label, Layout::Box{b.left, b.top, b.right, b.bottom}); seg->selected = k == s.index; seg->help = s.text; } break;
            case Kind::Value: n = &add(s.hit, Role::Button, s.text, box); n->status = s.value; n->expand = 1; if (!s.tall) n->help = join(s.lines); break;   // B: `lines` is its wrapped title
            case Kind::Cards: {   // « S'ouvre en »: a radio group — « Commentaire, 1 sur 2, sélectionné »
                auto& list = add(textKey++, Role::List, s.text, box); list.focusable = false; list.automationId = L"SettingsAnnotationOpensIn"; list.offscreen = offscreen;
                const long long listKey = list.key;
                for (int k = 0; k < 2; ++k) {
                    auto& item = add(OpensBase + k, Role::ListItem, k == 0 ? TR(annotations_opens_comment) : TR(annotations_opens_panel), Layout::OpensCard(s.top, k));
                    item.parent = listKey; item.selected = k == s.index; item.position = k + 1; item.count = 2; item.offscreen = offscreen;
                    item.focusable = k == s.index;   // roving: Tab reaches the chosen card, ← → the other one
                    item.help = k == 0 ? TR(annotations_opens_comment_help) : TR(annotations_opens_panel_help); item.automationId = k == 0 ? L"SettingsOpensComment" : L"SettingsOpensPanel";
                }
                break;
            }
            case Kind::Nav: if (s.hit == CatProfiles) { n = &add(s.hit, Role::Button, TRF(settings_profiles_name, s.value), box); n->automationId = L"SettingsProfiles"; n->help = TR(settings_profiles_help); }
                else if (!s.hit) { n = &add(textKey++, Role::Text, s.text + (s.lines.empty() ? L"" : L" : " + join(s.lines)), box); n->focusable = false; }
                else { n = &add(s.hit, Role::Button, s.text, box); n->status = s.value; if (!s.lines.empty()) n->help = join(s.lines);
                       if (s.hit == ImportData) n->automationId = L"SettingsImportData"; else if (s.hit == ExternalAgents) n->automationId = L"SettingsExternalAgents"; else if (s.hit == CatAgents) n->automationId = L"SettingsAgents"; } break;
            case Kind::Folder: n = &add(s.hit, Role::Button, s.text.empty() ? std::wstring(TR(settings_save_in)) : s.text, box);
                n->help = hooks_.downloadFolder ? hooks_.downloadFolder() : L""; break;
            case Kind::SiteRow: if (!s.hit) break; n = &add(s.hit, Role::Button, s.text, box); n->help = s.value; break;
            case Kind::EmailRow:   // « adresse, 1 sur 4, Suppr pour retirer » (the value read as the name); the ✕ as its button
                if (s.tall) { n = &add(textKey++, Role::Text, s.text, box); n->focusable = false; break; }
                if (!s.hit) break;
                n = &add(s.hit, Role::Button, s.text, box); n->help = TRF(settings_email_a11y, std::to_wstring(s.index + 1), std::to_wstring(emails_.size()));
                n->offscreen = offscreen; n = &add(EmailRemoveBase + s.index, Role::Button, TR(settings_email_remove), Layout::EmailRemoveBox(s.top)); n->help = s.text; n->focusable = false; break;   // a removed row leaving is not read
            case Kind::Danger: n = &add(s.hit, Role::Button, s.text, box); n->enabled = !s.disabled; n->focusable = !s.disabled;
                if (s.hit == AnnotationClear && annotationCount_ != SIZE_MAX) n->help = annotationCount_ == 0 ? std::wstring(TR(settings_no_annotation)) : AnnotationSettings::ClearAction(annotationCount_); break;
            case Kind::ProfileRow: case Kind::Editor: break;   // Profils views: described by UiaNodes
            case Kind::Button: n = &add(s.hit, Role::Button, s.text, ButtonBox(s)); break;
            case Kind::Card: if (CardIn(view)) {   // QC Réglages 18: the card as the list's last row, read in its place
                const auto c = CardBoxes(s.top);
                add(textKey++, Role::Text, TR(settings_default_browser_question), c.text).focusable = false; out.back().offscreen = offscreen;
                auto& later = add(DefaultLater, Role::Button, TR(settings_default_browser_later), c.later); later.automationId = L"SettingsDefaultBrowserLater"; later.help = TR(settings_default_browser_later_help); later.offscreen = offscreen;
                auto& make = add(DefaultMake, Role::Button, TR(settings_default_browser_make), c.make); make.automationId = L"SettingsDefaultBrowser"; make.help = TR(settings_default_browser_help); make.offscreen = offscreen;
            } break;
            case Kind::Agent: {
                // The row reads as one sentence (« Claude Code : Version 2.1, Prêt »); its button names the agent it acts on.
                n = &add(textKey++, Role::Text, s.text + L" : " + join(s.lines) + (s.notes.empty() ? L"" : L". " + join(s.notes)), box); n->focusable = false; n->offscreen = offscreen;
                if (!s.detail.empty()) n->help = s.detail;   // QC chat 5: the reason's raw cause, as its tooltip says it
                if (s.hit) {
                    n = &add(s.hit, Role::Button, s.value + L" " + s.text, AgentAction(s)); n->help = join(s.lines); n->enabled = !s.disabled;
                    n->automationId = s.index == 0 ? L"SettingsAgentClaudeCode" : L"SettingsAgentCodex"; n->offscreen = offscreen;
                }
                if (s.manual) {   // the link opens the official page: read as « Installer moi-même Claude Code »
                    const int hit = ManualHit(AnnotationSettings::ChatAppAt(s.index)); std::wstring name = TR(agents_manual_install);
                    while (!name.empty() && (name.back() == L' ' || name.back() == L'\u2197')) name.pop_back();
                    n = &add(hit, Role::Button, name + L" " + s.text, ManualLink(s)); n->help = join(s.lines);
                    n->automationId = s.index == 0 ? L"SettingsAgentManualClaudeCode" : L"SettingsAgentManualCodex";
                }
                break;
            }
            }
            if (n) n->offscreen = offscreen;
        }
        const float h = Height(), footerTop = h - FooterHeight(view);
        if (view == View::Emails) {
            add(textKey++, Role::Text, TR(settings_emails_note), {Layout::textLeft, footerTop + 13, Layout::rowRight, footerTop + 13 + emailsNoteLines_.size() * 20}).focusable = false;
            auto& n = add(EmailsResetAll, Role::Button, TR(settings_remove_all), Layout::Row(footerTop + 13 + emailsNoteLines_.size() * 20 + 8)); n.enabled = n.focusable = !emails_.empty() && hooks_.removeEmails;
        } else if (view != View::Sites && view != View::Site) {
            if (CardIn(view) && !CardInList()) {
                const auto c = CardBoxes(footerTop + 13);
                add(textKey++, Role::Text, TR(settings_default_browser_question), c.text).focusable = false;
                auto& later = add(DefaultLater, Role::Button, TR(settings_default_browser_later), c.later); later.automationId = L"SettingsDefaultBrowserLater"; later.help = TR(settings_default_browser_later_help);
                auto& make = add(DefaultMake, Role::Button, TR(settings_default_browser_make), c.make); make.automationId = L"SettingsDefaultBrowser"; make.help = TR(settings_default_browser_help);
            }
            if (SwitchIn(view)) {   // one button per segment, named as its label, the selected one marked (as « Position des onglets »)
                static const wchar_t* ids[] = {L"SettingsLayoutClassic", L"SettingsLayoutSide", L"SettingsLayoutCompact"};
                for (int k = 0; k < BrowserSettings::TabsPositionCount; ++k) {
                    auto& seg = add(LayoutSwitchBase + k, Role::Button, SwitchLabel(k), Layout::SwitchSegment(VersionTop(), k));
                    seg.selected = k == SwitchSelected(); seg.help = TR(settings_tabs_position); seg.automationId = ids[k];
                }
            }
            const auto version = hooks_.version ? hooks_.version() : Version{};
            if (AboutOn() && VersionIn(view)) {   // the line is a button: read as « À propos de Browser », the version and its state as help
                auto& about = add(AboutVersion, Role::Button, TR(settings_about), Layout::About(h - Layout::padBottom - Layout::slot));
                about.automationId = L"SettingsAbout"; about.help = version.text;
            } else if (!version.text.empty()) add(textKey++, Role::Text, version.text, {Layout::textLeft, h - Layout::padBottom - Layout::slot, Layout::rowRight, h - Layout::padBottom}).focusable = false;
            if (version.canCheck) add(CheckUpdates, Role::Button, TR(settings_check_updates), Layout::Trailing(h - Layout::padBottom - Layout::slot, Layout::slot)).enabled = !version.checking;
        } else if (view == View::Sites) { auto& n = add(ResetAll, Role::Button, TR(settings_remove_all), Layout::Row(footerTop + 13 + 40 + 8)); n.enabled = n.focusable = !sites_.empty(); }
        else add(ResetSite, Role::Button, TR(settings_remove_permissions), Layout::Row(footerTop + 13));
    }
    void AttachUia() {
        Accessibility::Host host; host.window = hwnd_;
        host.nodes = [this] { return UiaNodes(); };
        host.focused = [this]() -> long long { return visible_ ? FocusKey() : 0; };
        // Actions never run inside the provider call: they are posted back to the drawer.
        host.invoke = [this](long long key) { PostMessageW(hwnd_, UiaInvoke, 0, static_cast<LPARAM>(key)); };
        host.select = [this](long long key) { PostMessageW(hwnd_, UiaInvoke, 1, static_cast<LPARAM>(key)); };
        host.focus = [this](long long key) { PostMessageW(hwnd_, UiaInvoke, 2, static_cast<LPARAM>(key)); };
        host.toggle = [this](long long key) { PostMessageW(hwnd_, UiaInvoke, 0, static_cast<LPARAM>(key)); };            // switches
        host.expand = [this](long long key, bool) { PostMessageW(hwnd_, UiaInvoke, 0, static_cast<LPARAM>(key)); };   // value rows open their list
        host.setRange = [this](long long key, double v) { if (key > EditorBase && key < HitBase) { editor_.Accessible(EditorBase, key, 2, v); Invalidate(); } };
        host.setValue = [this](long long key, const std::wstring& v) { if (key > EditorBase && key < HitBase) { editor_.AccessibleValue(EditorBase, key, v); Invalidate(); } };
        uia_.Attach(std::move(host));
    }
    void UiaAction(int kind, long long key) {
        keyboard_ = true;
        if (key > EditorBase && key < HitBase) { focus_ = ProfileEditorHit; editor_.Accessible(EditorBase, key, kind == 1 ? 1 : 0, 0); Invalidate(); return; }
        if (key <= HitBase) return; const int hit = static_cast<int>(key - HitBase);
        if (kind == 2) { focus_ = hit; Reveal(hit); Interact(hover_, pressed_); return; }
        focus_ = hit; Activate(hit, true);
        if (!Open()) return;   // closed by the action (Fermer, « À propos de Browser »): no focus event from a leaving drawer
        if (uia_.Listening()) uia_.ChildrenChanged(DrawerKey); RaiseFocus();
    }
    // ---- Profiles -----------------------------------------------------------------------
    void RefreshProfiles() {
        profiles_ = hooks_.profiles ? hooks_.profiles() : std::vector<ProfileItem>{};
        profileIndex_ = -1; for (size_t i = 0; i < profiles_.size(); ++i) if (profiles_[i].id == profileId_) profileIndex_ = static_cast<int>(i);
        if (!profileId_.empty() && hooks_.profile && editor_.Focus() == ProfileEditor::None && !editor_.Dragging()) {
            if (profileIndex_ >= 0) editor_.SetValue(hooks_.profile(profileId_));
        }
        // The profile shown was deleted elsewhere: back to the list.
        if (profileIndex_ < 0 && !profileId_.empty() && DepthOf(View::Profile) >= 0 && Current() == View::Profile) { profileId_.clear(); editor_.Hide(); Navigate(depth_ - 1, Motion::Now()); }
    }
    void OpenProfile(int index) {
        if (index < 0 || index >= static_cast<int>(profiles_.size()) || !hooks_.profile) { profileIndex_ = -1; return; }
        profileIndex_ = index; profileId_ = profiles_[index].id; editor_.Display(hooks_.profile(profileId_));   // a new display (F · A: an old icon gets its cell)
    }
    D2D1_POINT_2F EditorOrigin() const {
        for (const auto& s : Slots(View::Profile, Motion::Now())) if (s.kind == Kind::Editor) return {Layout::textLeft, s.top};
        return {Layout::textLeft, Layout::viewTop};
    }
    // The editor's native edits sit on their painted fields only while the detail view is still
    // and the block is within the visible content (never during a push/pop or a slide).
    void SyncEditor(Motion::Time now) {
        if (!visible_ || closing_ || Current() != View::Profile || page_.Moving(now) || slide_.Moving(now)) { editor_.Hide(); return; }
        const auto o = EditorOrigin(); const float bottom = ViewBottom(View::Profile);
        editor_.Place(o, Dpi() / 96.f, o.y >= Layout::viewTop - Layout::groupGap / 2 && o.y + editor_.FieldsBottom() <= bottom + .5f);   // a colour code's error line below may be cut
    }
    void AttachEditor() {
        ProfileEditor::Editor::Hooks h;
        h.invalidate = [this] { Invalidate(); Schedule(Motion::Now()); };
        h.validateName = [this](const std::wstring& n) { return hooks_.validateProfileName ? hooks_.validateProfileName(n, profileId_) : Profiles::NameError::None; };
        h.changed = [this](const Profiles::Profile& p, ProfileEditor::Stop) {
            if (ProfilesReadOnly() || !hooks_.saveProfile) return;
            Profiles::NameError ne = Profiles::NameError::None;
            // Not written (the host's notice says why): the field shows what is saved, like the list (QC Réglages 10).
            if (!hooks_.saveProfile(p, &ne)) { if (ne != Profiles::NameError::None) editor_.ShowNameError(ne); else if (hooks_.profile && !editor_.Dragging()) editor_.SetValue(hooks_.profile(profileId_)); }
            profiles_ = hooks_.profiles ? hooks_.profiles() : profiles_; Invalidate();
        };
        h.announce = [this](const std::wstring& text) { Announce(text); };   // a refused name / colour code, once
        h.reduced = [this] { return Reduced(); };
        h.focusChanged = [this](ProfileEditor::Stop s) { if (s != ProfileEditor::None) { focus_ = ProfileEditorHit; Invalidate(); RaiseFocus(); } };
        h.tabOut = [this](int dir) {
            const auto order = FocusOrder(); auto it = std::find(order.begin(), order.end(), static_cast<int>(ProfileEditorHit)); if (it == order.end() || order.empty()) return;
            int index = static_cast<int>(it - order.begin()) + dir; index = (index + static_cast<int>(order.size())) % static_cast<int>(order.size());
            focus_ = order[index]; keyboard_ = true; if (hwnd_) SetFocus(hwnd_); Reveal(focus_); Interact(hover_, pressed_); RaiseFocus();
        };
        editor_.Attach(hwnd_, std::move(h), ProfileEditor::Style::Drawer);
        editor_.SetWidth(Layout::rowRight - 8 - Layout::textLeft);
    }
    void Activate(int hit, bool keyboard) {
        if (!state_) return;
        const auto now = Motion::Now(); using namespace BrowserSettings;
        if (hit == Close) { Hide(keyboard, true); return; }
        if (hit == Back) { Navigate(depth_ - 1, now); }
        else if (IsEngine(hit)) {
            const auto engine = static_cast<Engine>(hit - EngineBase);
            // The custom engine needs its address first: unfold the field and edit it.
            if (engine == Engine::Custom && SearchTemplate(state_->customSearch).empty()) { customPending_ = true; SyncReveals(now); StartEdit(CustomSearchField); }
            else if (state_->engine != engine) {
                state_->engine = engine;
                plate_.Set(EngineTop(static_cast<int>(engine)), now, Motion::Milliseconds(0), Reduced() ? Motion::Milliseconds(0) : Timing::select, Timing::selectSpring);
                if (hooks_.changed) hooks_.changed(Change::Engine);
                if (engine != Engine::Custom) customPending_ = false;
                SyncReveals(now);
            }
        } else if (SwitchIndex(hit) >= 0) {
            { bool* value = SwitchField(hit); if (!value) return; *value = !*value; }
            switches_[SwitchIndex(hit)].Set(SwitchValue(hit) ? 1.f : 0.f, now, Motion::Milliseconds(0), Reduced() ? Motion::Milliseconds(0) : Timing::toggle, Timing::switchSpring);
            if (hooks_.changed) hooks_.changed(SwitchChange(hit));
            if (hit == ReduceMotion) SyncReducedMotion();
        } else if (hit == Tracking) {
            std::vector<ContextMenu::Item> items;
            for (int i = 0; i < TrackingCount; ++i) {
                const auto t = static_cast<BrowserSettings::Tracking>(i);
                auto item = ContextMenu::Command(i + 1, i == 2 ? TRF(settings_choice_recommended, Info(t).label) : std::wstring(Info(t).label), L"", true, state_->tracking == t);
                item.description = Info(t).description; items.push_back(item);
            }
            const int chosen = Choose(items, hit, keyboard);
            if (chosen > 0 && static_cast<BrowserSettings::Tracking>(chosen - 1) != state_->tracking) { state_->tracking = static_cast<BrowserSettings::Tracking>(chosen - 1); if (hooks_.changed) hooks_.changed(Change::Tracking); }
        } else if (hit == Sleep) {
            const wchar_t* notes[SleepCount] = {TR(sleep_never_note), TR(sleep_30_note), TR(sleep_120_note), TR(sleep_360_note)};
            std::vector<ContextMenu::Item> items;
            for (int i = 0; i < SleepCount; ++i) { auto item = ContextMenu::Command(i + 1, SleepLabel(SleepChoices[i]), L"", true, state_->sleepMinutes == SleepChoices[i]); item.description = notes[i]; items.push_back(item); }
            const int chosen = Choose(items, hit, keyboard);
            if (chosen > 0 && SleepChoices[chosen - 1] != state_->sleepMinutes) { state_->sleepMinutes = SleepChoices[chosen - 1]; if (hooks_.changed) hooks_.changed(Change::Sleep); }
        } else if (hit == HomePageHit) {
            std::vector<ContextMenu::Item> items;
            for (int i = 0; i < NewTabPageCount; ++i) { const auto p = static_cast<NewTabPage>(i); auto item = ContextMenu::Command(i + 1, Info(p).label, L"", true, state_->newTabPage == p); item.description = Info(p).description; items.push_back(item); }
            const int chosen = Choose(items, hit, keyboard);
            if (chosen > 0) {
                const auto page = static_cast<NewTabPage>(chosen - 1);
                if (page == NewTabPage::Custom && HomepageUrl(state_->homepage).empty()) { homePending_ = true; SyncReveals(Motion::Now()); StartEdit(HomepageField); }
                else { homePending_ = false; if (page != state_->newTabPage) { state_->newTabPage = page; if (hooks_.changed) hooks_.changed(Change::NewTabPage); } SyncReveals(Motion::Now()); }
            }
        } else if (IsTabsLayout(hit) || IsLayoutSwitch(hit)) {   // « Position des onglets » and the root's switch: one setting
            const auto p = static_cast<BrowserSettings::TabsPosition>(hit - (IsLayoutSwitch(hit) ? LayoutSwitchBase : TabsLayoutBase));
            if (p != state_->tabsPosition) { state_->tabsPosition = p; if (hooks_.changed) hooks_.changed(Change::TabsPosition); Invalidate(); }
        } else if (hit == TabPositionHit) {
            std::vector<ContextMenu::Item> items;
            for (int i = 0; i < TabPositionCount; ++i) { const auto p = static_cast<TabPosition>(i); auto item = ContextMenu::Command(i + 1, Info(p).label, L"", true, state_->tabPosition == p); item.description = Info(p).description; items.push_back(item); }
            const int chosen = Choose(items, hit, keyboard);
            if (chosen > 0 && static_cast<TabPosition>(chosen - 1) != state_->tabPosition) { state_->tabPosition = static_cast<TabPosition>(chosen - 1); if (hooks_.changed) hooks_.changed(Change::TabPosition); }
        } else if (hit == LanguageHit && hooks_.saveLanguage) {
            // Two autonyms, the saved one checked; nothing switches now (applied at the next start).
            // The preference is browser-wide: another window may have saved it since this drawer read it. The
            // check mark shows what is on disk now, and an explicit choice is always written (atomically), even
            // when it equals what this drawer last saw: the file may have changed while the menu was open.
            const auto onDisk = [&] { return hooks_.savedLanguage ? hooks_.savedLanguage() : languageSaved_; };
            const auto before = languageSaved_; languageSaved_ = onDisk();
            std::vector<ContextMenu::Item> items;
            for (int i = 0; i < I18n::LocaleCount; ++i) { const auto l = static_cast<I18n::Locale>(i); items.push_back(ContextMenu::Command(i + 1, UiLanguage::Autonym(l), L"", true, languageSaved_ == l)); }
            const int chosen = Choose(items, hit, keyboard);
            bool changed = languageSaved_ != before;
            if (chosen > 0) {
                const auto want = static_cast<I18n::Locale>(chosen - 1);
                if (hooks_.saveLanguage(want)) { changed |= languageSaved_ != want || languageFailed_; languageSaved_ = want; languageFailed_ = false; }
                else { languageSaved_ = onDisk(); languageFailed_ = true; changed = true; Announce(TR(language_save_failed)); }   // never « saved » on failure: the value stays what is on disk; heard once (QC Réglages 8)
            }
            if (changed) { if (uia_.Listening()) uia_.ChildrenChanged(DrawerKey); Invalidate(); }
        } else if (hit == AutoplayHit) {
            std::vector<ContextMenu::Item> items;
            for (int i = 0; i < AutoplayCount; ++i) { const auto a = static_cast<BrowserSettings::Autoplay>(i); auto item = ContextMenu::Command(i + 1, Info(a).label, L"", true, state_->autoplay == a); item.description = Info(a).description; items.push_back(item); }
            const int chosen = Choose(items, hit, keyboard);
            if (chosen > 0 && static_cast<BrowserSettings::Autoplay>(chosen - 1) != state_->autoplay) { state_->autoplay = static_cast<BrowserSettings::Autoplay>(chosen - 1); if (hooks_.changed) hooks_.changed(Change::Autoplay); }
        } else if (IsField(hit)) { if (editing_ != hit) StartEdit(hit); return; }
        else if (hit == SearchDismiss) { if (editing_) EndEdit(); ClearSearch(); }
        else if (IsResult(hit)) { OpenResult(hit - ResultBase, keyboard); if (Searching()) results_ = Find(); }
        else if (hit == CatEngine) Push(View::Engine, now);
        else if (hit == CatTabs) Push(View::Tabs, now);
        else if (hit == CatPrivacy) { LoadSites(); Push(View::Privacy, now); }
        else if (hit == CatDownloads) Push(View::Downloads, now);
        else if (hit == CatDisplay) Push(View::Display, now);
        else if (hit == CatAnnotations) { LoadAnnotations(); Push(View::Annotations, now); }
        else if (hit == CatAgents) Push(View::Agents, now);
        else if (IsAgent(hit)) ChatAgentAction(static_cast<AnnotationSettings::ChatApp>(hit - AgentBase));
        else if (IsManual(hit)) ChatManualInstall(static_cast<AnnotationSettings::ChatApp>(hit - ManualBase));
        else if (hit == ExternalAgents) { if (hooks_.openExternalAgents) hooks_.openExternalAgents(); }
        else if (IsOpens(hit)) { ChooseLayout(hit - OpensBase); if (focus_ && IsOpens(focus_)) focus_ = OpensBase + std::max(0, layout_); }
        else if (hit == TutorialHit) { if (hooks_.openTutorial) { hooks_.openTutorial(keyboard); return; } }   // the host closes the drawer first
        else if (hit == SentHit) Push(View::Sent, now);
        else if (hit == NewSiteAgent || hit == NewSiteModel || hit == NewSitePermissions) ChooseNewSite(hit, keyboard);
        else if (hit == RetentionHit) {
            std::vector<ContextMenu::Item> items; int i = 0;
            for (int d : BrowserSettings::RetentionChoices) { ++i; items.push_back(ContextMenu::Command(i, AnnotationSettings::RetentionLabel(d), L"", true, state_->annotationRetentionDays == d)); }
            const int chosen = Choose(items, hit, keyboard);
            if (chosen > 0 && chosen <= i && BrowserSettings::RetentionChoices[chosen - 1] != state_->annotationRetentionDays) {
                state_->annotationRetentionDays = BrowserSettings::RetentionChoices[chosen - 1]; MeasureB();
                if (hooks_.changed) hooks_.changed(Change::AnnotationRetention);
            }
        }
        else if (hit == AnnotationClear) {
            if (hooks_.clearAnnotations && annotationCount_ != SIZE_MAX && annotationCount_ > 0) { const std::size_t n = annotationCount_; Modal([&] { hooks_.clearAnnotations(n, keyboard); }); }
        }
        else if (hit == Zoom) {
            std::vector<ContextMenu::Item> items;
            for (int i = 0; i < ZoomCount; ++i) items.push_back(ContextMenu::Command(i + 1, ZoomLabel(ZoomChoices[i]), L"", true, state_->zoomPercent == ZoomChoices[i]));
            const int chosen = Choose(items, hit, keyboard);
            if (chosen > 0 && ZoomChoices[chosen - 1] != state_->zoomPercent) { state_->zoomPercent = ZoomChoices[chosen - 1]; if (hooks_.changed) hooks_.changed(Change::Zoom); }
        } else if (hit == BookmarksBarHit) {
            std::vector<ContextMenu::Item> items;
            for (int i = 0; i < BookmarksBarCount; ++i) { const auto b = static_cast<BrowserSettings::BookmarksBar>(i); auto item = ContextMenu::Command(i + 1, Info(b).label, L"", true, state_->bookmarksBar == b); item.description = Info(b).description; items.push_back(item); }
            const int chosen = Choose(items, hit, keyboard);
            if (chosen > 0 && static_cast<BrowserSettings::BookmarksBar>(chosen - 1) != state_->bookmarksBar) { state_->bookmarksBar = static_cast<BrowserSettings::BookmarksBar>(chosen - 1); if (hooks_.changed) hooks_.changed(Change::BookmarksBar); }
        } else if (hit == Permissions) { LoadSites(); Push(View::Sites, now); }
        else if (hit == EmailsHit) { LoadEmails(); Push(View::Emails, now); }   // QC Réglages 3
        else if (IsEmailRemove(hit)) RemoveEmails({hit - EmailRemoveBase}, now);
        else if (hit == EmailsResetAll && !emails_.empty()) { std::vector<int> all; for (int i = 0; i < static_cast<int>(emails_.size()); ++i) all.push_back(i); RemoveEmails(all, now); }
        else if (IsSite(hit)) { site_ = hit - SiteBase; Push(View::Site, now); }
        else if (IsPermission(hit) && site_ >= 0 && site_ < static_cast<int>(sites_.size())) {
            auto& site = sites_[site_]; const int index = hit - PermissionBase;
            if (index < 0 || index >= static_cast<int>(site.permissions.size())) return;
            auto& perm = site.permissions[index];
            // The row's states (BrowserSettings::PermissionChoices): screen sharing without Autoriser, external apps
            // « Autorisées » / « Demander à chaque fois ».
            const auto choices = BrowserSettings::PermissionChoices(perm.kind);
            std::vector<ContextMenu::Item> items;
            for (std::size_t i = 0; i < choices.size(); ++i) { auto item = ContextMenu::Command(static_cast<int>(i) + 1, choices[i].label, L"", true, perm.state == choices[i].state); item.description = choices[i].note; items.push_back(item); }
            const int chosen = Choose(items, hit, keyboard);
            if (chosen > 0 && chosen <= static_cast<int>(choices.size()) && choices[static_cast<std::size_t>(chosen - 1)].state != perm.state) {
                perm.state = choices[static_cast<std::size_t>(chosen - 1)].state;
                if (hooks_.setPermission) hooks_.setPermission(site.origin, perm.kind, perm.state);
                LoadSites();
            }
        } else if (hit == ResetSite && site_ >= 0 && site_ < static_cast<int>(sites_.size())) {
            // QC Réglages 1: removed at once (never a camera left 10 more seconds), « Annuler » in the toast for 10 s.
            const std::wstring origin = sites_[site_].origin;
            if (hooks_.removePermissions) { StartRemoval(TRF(settings_permissions_removed_site, Host(origin))); hooks_.removePermissions(origin, 1); }
            else if (hooks_.resetSites) hooks_.resetSites(origin);
            leavingSite_.assign(1, sites_[site_]);   // its page still reads it while it slides away
            sites_.erase(sites_.begin() + site_);   // the list the view pops back to has lost it already (no jump when the reload lands)
            Navigate(depth_ - 1, now); LoadSites();
        } else if (hit == ResetAll && !sites_.empty()) {
            const std::size_t n = sites_.size();
            if (hooks_.removePermissions) {
                StartRemoval(TRP(settings_permissions_removed_count, n)); ghostSites_ = sites_;
                ghost_.Snap(1); ghost_.Set(0, now, Motion::Milliseconds(0), Reduced() ? Downloads::Reveal::fade : Downloads::Reveal::exit);
                hooks_.removePermissions(L"", n);
            } else if (hooks_.resetSites) hooks_.resetSites(L"");
            sites_.clear(); LoadSites();
        }
        else if (hit == CatProfiles) { RefreshProfiles(); Push(View::Profiles, now); }
        else if (IsProfileRow(hit)) { OpenProfile(hit - ProfileRowBase); if (profileIndex_ >= 0) Push(View::Profile, now); }
        else if (hit == ProfileDelete) { if (hooks_.deleteProfile && !profileId_.empty() && !LastProfile() && !ProfilesReadOnly()) { const std::wstring id = profileId_; Modal([&] { hooks_.deleteProfile(id, keyboard); }); } }
        else if (hit == ProfileClearData) { if (hooks_.clearData) Modal([&] { hooks_.clearData(keyboard); }); }
        else if (hit == ProfileEditorHit) { editor_.SetFocusStop(ProfileEditor::Name, keyboard); }
        else if (hit == Folder) { if (hooks_.pickFolder) Modal([&] { hooks_.pickFolder(); }); }
        else if (hit == ClearData) { if (hooks_.clearData) Modal([&] { hooks_.clearData(keyboard); }); }
        else if (hit == ManagePasswords) { if (hooks_.managePasswords) Modal([&] { hooks_.managePasswords(keyboard); }); }
        else if (hit == ImportData) { if (hooks_.importData) Modal([&] { hooks_.importData(keyboard); }); }
        else if (hit == DefaultMake) { if (hooks_.setDefaultBrowser) hooks_.setDefaultBrowser(); }
        else if (hit == DefaultLater) {   // away for 30 days; the focus goes on to the next stop: the version line, else its button
            state_->defaultBrowserLaterAt = NowSeconds(); if (hooks_.changed) hooks_.changed(Change::DefaultBrowserLater);
            cardLeaving_ = true; cardLaterAt_ = now; cardFade_.Snap(1); cardFold_.Snap(1);
            if (Reduced()) { cardFade_.Set(0, now, Motion::Milliseconds(0), Downloads::Reveal::fade); cardFold_.Set(0, now, Downloads::Reveal::fade, Motion::Milliseconds(1)); }
            else { cardFade_.Set(0, now, Motion::Milliseconds(0), Motion::Milliseconds(150), Downloads::Curves::emphasized); cardFold_.Set(0, now, Motion::Milliseconds(100), Downloads::DrawerMotion::fold, Downloads::DrawerMotion::foldSpring); }
            if (focus_ == DefaultLater || focus_ == DefaultMake) focus_ = !keyboard ? 0 : AboutOn() ? AboutVersion : hooks_.version && hooks_.version().canCheck ? CheckUpdates : 0;
            hover_ = pressed_ = 0; motion_.ClearInteractions();
        }
        else if (hit == EmailsStartEmpty) { if (hooks_.emailsStartEmpty) hooks_.emailsStartEmpty(); LoadEmails(); if (uia_.Listening()) uia_.ChildrenChanged(DrawerKey); RefreshTips(); Changed(); }
        else if (hit == CheckUpdates) { if (hooks_.version && hooks_.version().canCheck && hooks_.checkUpdates) hooks_.checkUpdates(); Changed(); }
        // « À propos de Browser »: the host closes the drawer and opens the A8 window (not Modal(): the drawer must not
        // take the keyboard back from it). `keyboard`: Entrée / Espace / UIA, for the window's focus ring.
        else if (hit == AboutVersion) { if (AboutOn()) { hooks_.about(keyboard); return; } }
        SyncNotes(Motion::Now());   // a choice that brings or takes away a note folds its row
        Repoint(); RefreshTips(); Invalidate(); Schedule(Motion::Now());
    }
    // ---- Address fields -----------------------------------------------------------
    std::wstring FieldValue(int hit) const {
        if (hit == SearchField) return query_;
        const auto d = drafts_.find(hit); if (d != drafts_.end()) return d->second;
        if (!state_) return L"";
        return hit == CustomSearchField ? state_->customSearch : state_->homepage;
    }
    // What is read under a field: its error while one stands (the custom search's depends on what was typed), else its hint.
    std::wstring FieldMessage(int hit) const {
        const auto e = errors_.find(hit); const auto texts = FieldTexts(hit);
        if (e == errors_.end() || !e->second) return texts.hint;
        return hit == CustomSearchField ? CustomSearchError(FieldValue(hit)) : texts.error;
    }
    std::vector<std::wstring> FieldLines(int hit) const { return Wrap(FieldMessage(hit), Layout::rowRight - Layout::textLeft); }
    // The field's row follows its message's line count on the fold (reduced motion: at once).
    void SyncFieldLines(Motion::Time now, bool snap = false) {
        if (!pc_->RenderTarget()) pc_->Resize();
        const float c = static_cast<float>(std::max<size_t>(1, FieldLines(CustomSearchField).size())), h = static_cast<float>(std::max<size_t>(1, FieldLines(HomepageField).size()));
        if (snap || Reduced()) { customLines_.Snap(c); homeLines_.Snap(h); }
        else { customLines_.Set(c, now, Motion::Milliseconds(0), Downloads::DrawerMotion::fold, Downloads::DrawerMotion::foldSpring); homeLines_.Set(h, now, Motion::Milliseconds(0), Downloads::DrawerMotion::fold, Downloads::DrawerMotion::foldSpring); }
        Invalidate(); Schedule(now);
    }
    bool CustomVisible() const { return state_ && (state_->engine == Engine::Custom || customPending_); }
    bool HomeVisible() const { return state_ && (state_->newTabPage == BrowserSettings::NewTabPage::Custom || homePending_); }
    void SyncReveals(Motion::Time now, bool snap = false) {
        const auto d = snap || Reduced() ? Motion::Milliseconds(0) : Downloads::DrawerMotion::fold;
        if (snap) { customReveal_.Snap(CustomVisible() ? 1.f : 0.f); homeReveal_.Snap(HomeVisible() ? 1.f : 0.f); plate_.Snap(EngineTop(SelectedIndex())); return; }
        customReveal_.Set(CustomVisible() ? 1.f : 0.f, now, Motion::Milliseconds(0), d, Downloads::DrawerMotion::foldSpring);
        homeReveal_.Set(HomeVisible() ? 1.f : 0.f, now, Motion::Milliseconds(0), d, Downloads::DrawerMotion::foldSpring);
        plate_.Set(EngineTop(SelectedIndex()), now, Motion::Milliseconds(0), d, Downloads::DrawerMotion::foldSpring);
        Invalidate(); Schedule(now); // the lanes need frames even when no other motion runs
    }
    static LRESULT CALLBACK EditProc(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto* self = reinterpret_cast<Drawer*>(data);
        switch (msg) {
        case WM_GETDLGCODE: return DLGC_WANTALLKEYS | DefSubclassProc(h, msg, w, l);
        case WM_KEYDOWN:
            if (self->editing_ == SearchField) {
                // Enter opens the first result, Down walks into them, Escape clears then leaves.
                if (w == VK_RETURN) { if (!self->results_.empty()) self->OpenResult(0, true); return 0; }
                if (w == VK_DOWN && !self->results_.empty()) { self->keyboard_ = true; self->EndEdit(); self->focus_ = ResultBase; self->Invalidate(); return 0; }
                if (w == VK_ESCAPE) { if (GetWindowTextLengthW(h)) self->ClearSearch(); else self->EndEdit(); return 0; }
                if (w == VK_TAB) { self->keyboard_ = true; self->EndEdit(); return 0; }
                break;
            }
            if (w == VK_RETURN) { self->Commit(true); return 0; }
            if (w == VK_ESCAPE) { self->cancelEdit_ = true; self->EndEdit(); return 0; }
            if (w == VK_TAB) { self->Commit(false); return 0; }
            break;
        case WM_SETFOCUS: { const LRESULT r = DefSubclassProc(h, msg, w, l); self->ApplyCaret(); return r; }
        case WM_KILLFOCUS: if (self->editing_ && !self->cancelEdit_) self->Commit(false); break;
        case WM_CHAR: if (w == L'\r' || w == 27 || w == L'\t') return 0; [[fallthrough]];
        case WM_CUT: case WM_PASTE: case WM_CLEAR: case WM_UNDO: case EM_REPLACESEL: {
            // Placeholder and error follow the text as it is typed.
            const LRESULT r = DefSubclassProc(h, msg, w, l);
            if (self->editing_ == SearchField) { // live: results follow every keystroke
                const int n = GetWindowTextLengthW(h); std::wstring text(static_cast<size_t>(n) + 1, L'\0'); GetWindowTextW(h, text.data(), n + 1); text.resize(static_cast<size_t>(n));
                self->SetQuery(std::move(text));
            }
            if (self->errors_[self->editing_]) { self->errors_[self->editing_] = false; self->SyncFieldLines(Motion::Now()); self->Invalidate(); }
            return r;   // the field itself is recomposed by its EditBuffer (placeholder included): no repaint per keystroke
        }
        case WM_NCDESTROY: RemoveWindowSubclass(h, EditProc, 0); break;
        }
        return DefSubclassProc(h, msg, w, l);
    }
    COLORREF Gray(float amount) const { const int v = static_cast<int>(std::lround(Tint(amount) * 255)); return RGB(v, v, v); }
    float EditFill() const { return editing_ == SearchField ? searchFill : FieldFill(0, true); }
    // The accent caret (#3E67FF at 90%), exact over the field's flat fill; danger while an address is invalid.
    void ApplyCaret() {
        if (!edit_) return;
        const bool error = editing_ != SearchField && errors_[editing_];
        const auto c = error ? Design::DangerRgb() : Design::Accent::Get();
        const COLORREF fill = Gray(EditFill());
        caret_.Apply(edit_, fill, NativeUI::AccentCaret::Mix(fill, RGB(std::lround(c.r * 255), std::lround(c.g * 255), std::lround(c.b * 255)), Design::Accent::caretOpacity), std::max(1, Px(1)), Px(18));
    }
    void StartEdit(int hit) {
        if (!hwnd_ || !state_) return;
        if (!edit_) {
            edit_ = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 1, 1, hwnd_, nullptr, reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(hwnd_, GWLP_HINSTANCE)), nullptr); NativeUI::SelectAllOnCtrlA(edit_);
            if (!edit_) return;
            SendMessageW(edit_, EM_SETLIMITTEXT, 2048, 0);
            SetWindowSubclass(edit_, EditProc, 0, reinterpret_cast<DWORD_PTR>(this));
            // No comctl32 v6 (no cue banner): the placeholder is drawn into the empty field's image, as when it rests.
            NativeUI::EditBuffer::Attach(edit_, [this](HWND h, HDC dc, const RECT& client) {
                if (GetWindowTextLengthW(h) != 0 || !editing_) return;
                RECT rc = client; const auto old = SelectObject(dc, editFont_); SetBkMode(dc, TRANSPARENT); SetTextColor(dc, Gray(.35f * .9f));
                DrawTextW(dc, FieldTexts(editing_).placeholder, -1, &rc, DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
                SelectObject(dc, old);
            });
        }
        const UINT dpi = GetDpiForWindow(hwnd_);
        if (!editFont_ || editDpi_ != dpi) {
            if (editFont_) DeleteObject(editFont_);
            editFont_ = CreateFontW(-Px(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Inter Display"); editDpi_ = dpi;
            SendMessageW(edit_, WM_SETFONT, reinterpret_cast<WPARAM>(editFont_), FALSE);
            SendMessageW(edit_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
        }
        editing_ = hit; cancelEdit_ = false; focus_ = hit;
        const std::wstring value = FieldValue(hit);
        SetWindowTextW(edit_, value.c_str());
        SendMessageW(edit_, EM_SETSEL, hit == SearchField ? value.size() : 0, -1); // a query resumes at its end
        editRect_ = {}; editShown_ = false; PlaceEdit(Motion::Now());
        SetFocus(edit_);
        Reveal(hit); Invalidate(); Schedule(Motion::Now());
    }
    // Lays the EDIT on the field's text line (follows scroll and the unfolding).
    void PlaceEdit(Motion::Time now) {
        if (!edit_ || !editing_) return;
        for (const auto& s : Slots(Current(), now)) {
            if (s.hit != editing_) continue;
            const float top = s.top + 6, bottom = s.top + 26;
            const bool shown = !page_.Moving(now) && top >= s.clipTop - .5f && bottom <= s.clipBottom + .5f &&
                               top >= Layout::viewTop - Layout::groupGap / 2 && bottom <= ViewBottom(Current());
            const bool search = editing_ == SearchField;
            const int slide = NativeUI::DrawerSlideOffset(lead_, left_);   // the content's place while it slides (#143: leftward when docked left)
            const RECT r{slide + Px(search ? SearchTextLeft() : Layout::textLeft), Px(top), slide + Px(search ? ClearBox(s.top).left - 4 : Layout::rowRight - 8), Px(bottom)};
            if (EqualRect(&r, &editRect_) && shown == editShown_) return; // moving it repaints: only when it changes
            editRect_ = r; editShown_ = shown;
            SetWindowPos(edit_, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE | (shown ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
            return;
        }
        ShowWindow(edit_, SW_HIDE); editShown_ = false;
    }
    // Enter / Tab / focus loss: keep a valid address, flag an invalid one.
    void Commit(bool stay) {
        if (!editing_ || !state_) return;
        if (editing_ == SearchField) { EndEdit(); return; } // the query stays; nothing to validate
        const int hit = editing_; const auto now = Motion::Now(); using namespace BrowserSettings;
        const int n = GetWindowTextLengthW(edit_); std::wstring text(static_cast<size_t>(n) + 1, L'\0'); GetWindowTextW(edit_, text.data(), n + 1); text.resize(static_cast<size_t>(n));
        if (TrimText(text).empty()) { // emptied: drop a pending choice, keep the saved one
            drafts_.erase(hit); errors_[hit] = false;
            if (hit == CustomSearchField) customPending_ = false; else homePending_ = false;
            EndEdit(); SyncReveals(now); SyncFieldLines(now); return;
        }
        const std::wstring clean = hit == CustomSearchField ? SearchTemplate(text) : HomepageUrl(text);
        if (clean.empty()) {
            drafts_[hit] = text; errors_[hit] = true; SyncFieldLines(now);
            if (visible_ && !closing_) { Announce(FieldMessage(hit)); if (uia_.Listening()) uia_.ChildrenChanged(DrawerKey); }   // QC Réglages 8: heard once, then read as the field's help
            if (!stay) EndEdit(); else ApplyCaret(); Invalidate(); Schedule(now); return; }
        drafts_.erase(hit); errors_[hit] = false; SyncFieldLines(now);
        if (hit == CustomSearchField) {
            const bool changedText = clean != state_->customSearch; state_->customSearch = clean; customPending_ = false;
            if (changedText && hooks_.changed) hooks_.changed(Change::CustomSearch);
            if (state_->engine != Engine::Custom) { state_->engine = Engine::Custom; if (hooks_.changed) hooks_.changed(Change::Engine); }
        } else {
            const bool changedText = clean != state_->homepage; state_->homepage = clean; homePending_ = false;
            if (changedText && hooks_.changed) hooks_.changed(Change::Homepage);
            if (state_->newTabPage != NewTabPage::Custom) { state_->newTabPage = NewTabPage::Custom; if (hooks_.changed) hooks_.changed(Change::NewTabPage); }
        }
        EndEdit(); SyncReveals(now);
    }
    void EndEdit() {
        if (!editing_) return;
        const int hit = editing_; editing_ = 0;
        if (cancelEdit_ && hit != SearchField) { drafts_.erase(hit); errors_[hit] = false; if (hit == CustomSearchField) customPending_ = false; else homePending_ = false; SyncReveals(Motion::Now()); SyncFieldLines(Motion::Now()); }
        cancelEdit_ = false;
        if (edit_) { ShowWindow(edit_, SW_HIDE); editShown_ = false; if (GetFocus() == edit_ && hwnd_) SetFocus(hwnd_); }
        focus_ = keyboard_ ? hit : 0; Invalidate(); Schedule(Motion::Now());
    }
    void RefreshTips() {
        if (!tip_) return;
        tip_.Clear();
        auto add = [&](UINT_PTR id, Design::Box b, std::wstring text) { tip_.Add(id, {Px(b.left), Px(b.top), Px(b.right), Px(b.bottom)}, std::move(text)); };
        add(Close, Layout::CloseButton(), TR(settings_close_tip));
        const View view = Current();
        if (view != View::Main) add(Back, Layout::BackButton(), TR(common_back));
        if (view == View::Emails) {   // « Retirer » on each ✕ in sight
            for (const auto& s : Slots(view, Motion::Now())) if (s.kind == Kind::Note && s.index == EmailsTroubleTip && !emailsTroubleTip_.empty()) add(EmailsTroubleTip, Layout::Row(s.top, s.height), emailsTroubleTip_);   // the raw detail, never in the text
            for (const auto& s : Slots(view, Motion::Now())) if (s.kind == Kind::EmailRow && s.hit && s.top >= Layout::viewTop - 1 && s.top + s.height <= ViewBottom(view)) add(EmailRemoveBase + s.index, Layout::EmailRemoveBox(s.top), TR(settings_email_remove));
            return;
        }
        if (view == View::Sites || view == View::Site) return;
        add(CheckUpdates, Layout::Trailing(Height() - Layout::padBottom - Layout::slot, Layout::slot), TR(settings_check_updates));
        if (AboutOn() && VersionIn(view)) add(AboutVersion, Layout::About(VersionTop()), TR(settings_about));   // Paper 1V0O-0 « À propos de Browser »
        // QC chat 5: a failed agent's reason shows its raw cause (cleaned) in the tooltip
        if (view == View::Agents) for (const auto& s : Slots(view, Motion::Now())) if (s.kind == Kind::Agent && s.under && !s.detail.empty() && !s.notes.empty()) {
            const float ny = AgentTextTop(s) + 22 + s.lines.size() * Layout::agentStatus + Layout::agentExtraGap;
            add(static_cast<UINT_PTR>(ReasonTipBase + s.index), {Layout::agentText, ny, Layout::agentRight, ny + s.notes.size() * Layout::agentExtraLine}, s.detail);
        }
        for (const auto& s : Slots(view, Motion::Now())) if (s.kind == Kind::Folder && s.top >= Layout::viewTop - 1 && s.top + s.height <= ViewBottom(view)) {
            add(Folder, Layout::Row(s.top, s.height), hooks_.downloadFolder ? hooks_.downloadFolder() : std::wstring(TR(settings_change_folder)));
        }
    }
    void Invalidate() { if (hwnd_ && visible_) InvalidateRect(hwnd_, nullptr, FALSE); }
    void Activated() { ShowWindow(hwnd_, SW_SHOW); SetForegroundWindow(hwnd_); SetFocus(hwnd_); }
    void SyncReducedMotion() { motion_.SetReducedMotion(hooks_.reducedMotion ? hooks_.reducedMotion() : Motion::PreferredReducedMotion()); }

    // ---- Window ----------------------------------------------------------------
    RECT OwnerClient() const { RECT r{}; GetClientRect(owner_, &r); MapWindowPoints(owner_, nullptr, reinterpret_cast<POINT*>(&r), 2); return r; }
    // The 332 DIP column docked on the tab panel's side under the toolbar (#143: the owner's right edge in the top bar, the
    // side panel's right edge in its layouts). The window never moves while sliding (NativeUI::KeyedDrawer): a slide step
    // is one present, the content drawn `lead_` pixels toward its entering edge and the strip it has not entered keyed
    // out. The region rounds the corner shared with the owner (empty while nothing has entered). Returns true when it painted.
    bool ApplyGeometry(Motion::Time now, bool force = false) {
        if (!hwnd_) return false;
        namespace DL = Downloads::DrawerLayout;
        const RECT owner = OwnerClient();
        const int column = OwnerPx(Layout::width), top = owner.top + OwnerPx(DL::liveTop), height = std::max(1, static_cast<int>(owner.bottom - OwnerPx(DL::liveBottom) - top));
        const int shown = static_cast<int>(std::lround(column * Motion::Clamp(slide_.Value(now))));
        const bool left = DL::liveLeft; const int inset = left ? 0 : OwnerPx(DL::liveRight), dock = left ? OwnerPx(DL::liveDock) : 0;   // Mode Focus: the floating panel's right edge (0 otherwise)
        const RECT window = NativeUI::DockedDrawerRect(owner, column, top, height, left, dock, inset);
        const float radius = left ? 0.f : DL::liveRadius * GetDpiForWindow(owner_) / 96.f;   // Mode Focus: round top corners (src/drawer-corners.h; the top bar's floating panel only)
        const bool restyled = !EqualRect(&window, &appliedWindow_) || radius != corners_.Radius() || left != left_;
        if (!force && !restyled && shown == appliedVisible_ && EqualRect(&owner, &appliedOwner_)) return false;
        const bool resized = !EqualRect(&owner, &appliedOwner_) || !EqualRect(&window, &appliedWindow_) || left != left_, slid = shown != appliedVisible_;
        appliedVisible_ = shown; appliedOwner_ = owner; lead_ = column - shown; left_ = left; corners_.SetRadius(radius);
        if (force || !EqualRect(&window, &appliedWindow_)) { SetWindowPos(hwnd_, nullptr, window.left, window.top, column, height, SWP_NOACTIVATE | SWP_NOZORDER); appliedWindow_ = window; }
        const int entered = shown > 0;
        if (force || resized || entered != appliedEntered_) { SetWindowRgn(hwnd_, NativeUI::DrawerRegion(entered, column, height, OwnerPx(20), IsZoomed(owner_) || !NativeUI::DrawerOnWindowCorner(left, dock, inset, DL::Side::roundAgainstPanel), left), FALSE); appliedEntered_ = entered; }   // Mode Focus / against the panel: off the window's corner, square
        if (lead_ > 0) corners_.HideLeading();   // Mode Focus: it moves with the content: back at rest
        if (restyled && !force) InvalidateRect(hwnd_, nullptr, FALSE);   // the corners keyed out (or no longer) by the next paint
        if (resized) SyncCardMode(now);   // QC Réglages 18: footer or list, cross-faded
        if (resized) { for (int d = 0; d <= depth_; ++d) scrolls_[d].Snap(std::clamp(scrolls_[d].Target(), 0.f, MaxScroll(views_[d], now, true))); RefreshTips(); Invalidate(); }
        if (force || !slid || shown == 0 || !IsWindowVisible(hwnd_)) { SyncCorners(); return false; }
        PaintNow(); ValidateRect(hwnd_, nullptr); SyncCorners();
        return true;
    }
    // Slide distance in DIP (how far the content is from its docked place while it enters or leaves).
    float LeadDip() const { return lead_ * 96.f / std::max(1.f, Dpi()); }
    // The content's offset in DIP: right of its place docked on the right, left of it docked on the left (#143).
    float OffsetDip() const { return NativeUI::DrawerSlideOffset(lead_, left_) * 96.f / std::max(1.f, Dpi()); }
    // Mode Focus: the antialiased top corners as presented (src/drawer-corners.h): the trailing one whenever the column is
    // in, the leading one at rest only (it moves with the content while sliding). KeyCorners: the paint's part of them.
    // Docked on the left the radius is 0 (they belong to the top bar's floating panel): nothing shown, nothing keyed.
    void SyncCorners() { if (!visible_ || appliedVisible_ <= 0 || !IsWindowVisible(hwnd_)) { corners_.Hide(); return; } int from = 0, to = 0; NativeUI::DrawerContentColumn(lead_, appliedWindow_.right - appliedWindow_.left, left_, from, to); const float c = Design::Surface::canvas; corners_.Place(hwnd_, appliedWindow_, from, to, c + (1 - c) * .02f, c, lead_ == 0); }
    void KeyCorners() { if (corners_.Radius() <= 0) return; int from = 0, to = 0; NativeUI::DrawerContentColumn(lead_, appliedWindow_.right - appliedWindow_.left, left_, from, to); HRGN cut = corners_.CutRegion(from, to); chrome_.KeyOutRegion(cut); DeleteObject(cut); }
    bool left_ = false;   // #143: docked on the left (the side panel's layouts), as last placed by ApplyGeometry
    void Finish() {
        closing_ = false; visible_ = false; appliedVisible_ = -1; appliedWindow_ = {};
        corners_.Hide(); ShowWindow(hwnd_, SW_HIDE);
    }
    DrawerCorners::Pair corners_;   // Mode Focus: the antialiased top corners
    static LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
        auto* self = reinterpret_cast<Drawer*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (msg == WM_NCCREATE) { self = static_cast<Drawer*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams); SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self)); self->hwnd_ = h; }
        { LRESULT border = 0; if (NativeChrome::ResizeBorder::Claim(h, msg, w, l, border)) return border; }   // flush with the window's right edge and bottom: its resize border wins there (src/resize-border.h)
        return self ? self->Handle(h, msg, w, l) : DefWindowProcW(h, msg, w, l);
    }
    LRESULT Handle(HWND h, UINT msg, WPARAM w, LPARAM l) {
        const float scale = 96.f / Dpi();
        switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_GETOBJECT: { LRESULT r; if (uia_.OnGetObject(h, w, l, r)) return r; break; }
        case UiaInvoke: UiaAction(static_cast<int>(w), static_cast<long long>(l)); return 0;
        case WM_CTLCOLOREDIT: {
            { LRESULT r; if (editor_.CtlColor(reinterpret_cast<HWND>(l), reinterpret_cast<HDC>(w), r)) return r; }
            // The EDIT blends into the field: its exact fill, text at 90% white. One brush per fill.
            HDC dc = reinterpret_cast<HDC>(w); const COLORREF fill = Gray(EditFill());
            NativeUI::EditBuffer::Clip(reinterpret_cast<HWND>(l), dc);
            SetTextColor(dc, Gray(.9f)); SetBkColor(dc, fill);
            if (!editBrush_ || fill != editBrushColor_) { if (editBrush_) DeleteObject(editBrush_); editBrush_ = CreateSolidBrush(fill); editBrushColor_ = fill; }
            return reinterpret_cast<LRESULT>(editBrush_);
        }
        case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(h, &ps); PaintNow(); EndPaint(h, &ps); NativeUI::EditBuffer::Flush(edit_); editor_.Flush(); return 0; }
        case WM_SIZE: pc_->Resize(); Invalidate(); return 0;
        case WM_DPICHANGED: ApplyGeometry(Motion::Now(), true); return 0;
        case WM_MOUSEACTIVATE: return MA_ACTIVATE;
        case WM_ACTIVATE: if (LOWORD(w) == WA_INACTIVE && !modal_ && !(hooks_.keepOpenFor && hooks_.keepOpenFor(reinterpret_cast<HWND>(l)))) Hide(false, true); return 0;
        case WM_MOUSEMOVE: {
            if (!tracking_) { TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, h, 0}; TrackMouseEvent(&track); tracking_ = true; }
            if (Current() == View::Profile) { const auto o = EditorOrigin(); if (editor_.Dragging()) { editor_.PointerMove(GET_X_LPARAM(l) * scale - o.x, GET_Y_LPARAM(l) * scale - o.y); return 0; } editor_.PointerMove(GET_X_LPARAM(l) * scale - o.x, GET_Y_LPARAM(l) * scale - o.y); }
            const int hit = HitAt(GET_X_LPARAM(l) * scale, GET_Y_LPARAM(l) * scale);
            if (hit != hover_) Interact(hit, pressed_);
            return 0;
        }
        case WM_MOUSELEAVE: tracking_ = false; editor_.PointerLeave(); Interact(0, 0); return 0;
        case WM_LBUTTONDOWN: {
            if (Current() == View::Profile && !page_.Moving(Motion::Now())) {
                const auto o = EditorOrigin(); keyboard_ = false;
                if (editor_.PointerDown(GET_X_LPARAM(l) * scale - o.x, GET_Y_LPARAM(l) * scale - o.y)) { if (editor_.Dragging()) SetCapture(h); focus_ = ProfileEditorHit; Invalidate(); return 0; }
                if (editor_.Focus()) editor_.Blur();
            }
            const int hit = HitAt(GET_X_LPARAM(l) * scale, GET_Y_LPARAM(l) * scale); keyboard_ = false; if (editing_ && hit != editing_) Commit(false); if (hit) { SetCapture(h); Interact(hit, hit); } return 0; }
        case WM_LBUTTONUP: {
            if (editor_.Dragging()) { editor_.PointerUp(); if (GetCapture() == h) ReleaseCapture(); return 0; }
            const int hit = HitAt(GET_X_LPARAM(l) * scale, GET_Y_LPARAM(l) * scale), was = pressed_;
            if (GetCapture() == h) ReleaseCapture();
            Interact(hit, 0); if (was && was == hit) Activate(hit, false);
            return 0;
        }
        case WM_XBUTTONUP: if (GET_XBUTTON_WPARAM(w) == XBUTTON1 && depth_ > 0) { Navigate(depth_ - 1, Motion::Now()); Repoint(); RefreshTips(); Schedule(Motion::Now()); } return TRUE;
        case WM_CAPTURECHANGED: if (pressed_) Interact(hover_, 0); return 0;
        case WM_MOUSEWHEEL: { const auto now = Motion::Now(); ScrollTo(scrolls_[depth_].Target() - GET_WHEEL_DELTA_WPARAM(w) / 120.f * Layout::pitch * 1.5f, now); Repoint(); Schedule(now); return 0; }
        case WM_KEYDOWN: {
            if (focus_ == ProfileEditorHit && Current() == View::Profile && w != VK_ESCAPE && w != VK_BACK && editor_.Key(w)) { keyboard_ = true; Invalidate(); return 0; }
            if (w == VK_DELETE && IsEmail(focus_) && Current() == View::Emails) { keyboard_ = true; RemoveEmails({focus_ - EmailBase}, Motion::Now()); return 0; }   // QC Réglages 3: Suppr = Retirer
            if (w == 'Z' && GetKeyState(VK_CONTROL) < 0 && emailsUndoPending_ && Current() == View::Emails && hooks_.undoEmails) { keyboard_ = true; hooks_.undoEmails(); return 0; }
            if (w == 'Z' && GetKeyState(VK_CONTROL) < 0 && removalPending_ && hooks_.undoPermissions) { keyboard_ = true; hooks_.undoPermissions(); return 0; }   // QC Réglages 1: = « Annuler »
            if (w == VK_F6 && GetKeyState(VK_CONTROL) >= 0 && (removalPending_ || Current() == View::Emails) && hooks_.focusToast && hooks_.focusToast()) return 0;   // to the toast's « Annuler » / « Réessayer » (the host says whether one of ours is up)
            // Escape and Backspace step back out of a sub-view; Escape on the main view closes.
            if (w == VK_ESCAPE && depth_ == 0 && Searching()) { keyboard_ = true; ClearSearch(); Interact(hover_, pressed_); return 0; }
            if ((w == VK_ESCAPE || w == VK_BACK || (w == VK_LEFT && GetKeyState(VK_MENU) < 0)) && depth_ > 0) { keyboard_ = true; Navigate(depth_ - 1, Motion::Now()); Interact(hover_, pressed_); RefreshTips(); return 0; }
            if (w == VK_ESCAPE) { Hide(true, true); return 0; }
            if (w == VK_TAB || w == VK_DOWN || w == VK_UP) {
                keyboard_ = true; const auto order = FocusOrder();
                const bool back = w == VK_UP || (w == VK_TAB && GetKeyState(VK_SHIFT) < 0);
                auto it = std::find(order.begin(), order.end(), focus_);
                int index = it == order.end() ? (back ? static_cast<int>(order.size()) - 1 : 0) : static_cast<int>(it - order.begin()) + (back ? -1 : 1);
                index = (index + static_cast<int>(order.size())) % static_cast<int>(order.size());
                focus_ = order[index]; Reveal(focus_); RaiseFocus();
                if (focus_ == ProfileEditorHit) editor_.SetFocusStop(back ? ProfileEditor::Hex : ProfileEditor::Name, true);
                Interact(hover_, pressed_); return 0;
            }
            if ((w == VK_LEFT || w == VK_RIGHT) && (IsTabsLayout(focus_) || IsLayoutSwitch(focus_))) {   // segments: the arrows move the focus, Entrée / Espace select
                const int base = IsLayoutSwitch(focus_) ? static_cast<int>(LayoutSwitchBase) : static_cast<int>(TabsLayoutBase);
                keyboard_ = true; focus_ = std::clamp(focus_ + (w == VK_RIGHT ? 1 : -1), base, base + BrowserSettings::TabsPositionCount - 1); RaiseFocus(); Interact(hover_, pressed_); return 0; }
            if ((w == VK_LEFT || w == VK_RIGHT) && IsOpens(focus_)) {   // « S'ouvre en »: a radio group, the arrows choose
                keyboard_ = true; const int k = w == VK_RIGHT ? 1 : 0; focus_ = OpensBase + k; ChooseLayout(k); focus_ = OpensBase + std::max(0, layout_); RaiseFocus(); Interact(hover_, pressed_); return 0; }
            if ((w == VK_RETURN || w == VK_SPACE) && focus_) { keyboard_ = true; Activate(focus_, true); return 0; }
            // Typing on the root starts a search (as Ctrl+F / F3 would).
            if (depth_ == 0 && ((w == 'F' && GetKeyState(VK_CONTROL) < 0) || w == VK_F3)) { keyboard_ = true; StartEdit(SearchField); return 0; }
            return 0;
        }
        }
        return DefWindowProcW(h, msg, w, l);
    }
public:
    // Recently closed by deactivation: the click that caused it must not reopen it.
    ULONGLONG hiddenAt = 0;
    Drawer() { slide_.Snap(0); page_.Snap(0); customReveal_.Snap(0); homeReveal_.Snap(0); customLines_.Snap(1); homeLines_.Snap(1); cardFade_.Snap(1); cardFold_.Snap(1); cardSwap_.Snap(1); }
    // Tests: the navigation stack and page position (to prove which view each frame paints).
    View CurrentViewForTest() const { return Current(); }
    void ActivateForTest(int hit, bool keyboard) { Activate(hit, keyboard); }   // as a click (false) or Entrée / Espace / UIA (true)
    int DepthForTest() const { return depth_; }
    float PageForTest(Motion::Time now) const { return page_.Value(now); }
    float SlideForTest(Motion::Time now) const { return slide_.Value(now); }
    bool PageMovingForTest(Motion::Time now) const { return page_.Moving(now); }
    std::wstring SitePageTitleForTest() const { return SiteTitle(); }
    std::vector<Slot> SitePageSlotsForTest() const { return Slots(View::Site, Motion::Now()); }
    // The views a frame at `now` paints (same rule as Paint): one, or two during a push / pop.
    std::vector<View> PaintedViewsForTest(Motion::Time now) const {
        const float pos = page_.Value(now); const int lo = std::clamp(static_cast<int>(std::floor(pos)), 0, MaxDepth - 1), hi = std::min(MaxDepth - 1, lo + 1);
        if (pos - lo < .001f || lo == hi) return {views_[lo]}; return {views_[lo], views_[hi]};
    }
    static std::pair<float, float> FadeReachForTest(float scroll, float max) { return FadeReach(scroll, max); }
    bool SitesNoteForTest(Motion::Time now) const { return !sitesLoaded_ && !LoadQuiet(now); }   // « Chargement… » drawn
    // « Annotations » tests: the laid-out rows, the Tab order, hit testing, the UIA tree, the agents.
    std::vector<Slot> SlotsForTest() const { return Slots(Current(), Motion::Now(), true); }
    std::vector<int> FocusOrderForTest() const { return FocusOrder(); }
    int HitForTest(float x, float y) const { return HitAt(x + OffsetDip(), y); }   // content DIP (layout boxes), wherever the slide is
    int FocusForTest() const { return focus_; }
    void KeyForTest(WPARAM key) { if (hwnd_) Handle(hwnd_, WM_KEYDOWN, key, 0); }
    std::vector<Accessibility::Node> AccessibleNodesForTest() const { return UiaNodes(); }
    static constexpr long long UiaKey(int hit) { return HitBase + hit; }   // a control's UIA key
    const AnnotationSettings::ChatAgents& ChatAgentsForTest() const { return chatAgents_; }
    std::size_t AnnotationCountForTest() const { return annotationCount_; }
    Design::Box AgentActionForTest(const Slot& s) const { return AgentAction(s); }
    TrailingSpan TrailingForTest(const Slot& s) const { return Trailing(s); }
    float TextWidthForTest(const std::wstring& text, float size) const { return pc_->TextWidth(text, size, false, false, size >= 16 ? -.16f : -.14f); }
    void SettleForTest() { for (auto& h : agentH_) h.Snap(h.Target()); installEnd_ = {}; opens_.Snap(opens_.Target()); slide_.Snap(slide_.Target()); page_.Snap(page_.Target()); for (auto& l : scrolls_) l.Snap(l.Target()); for (int i = 0; i < SwitchCount; ++i) { switches_[i].Snap(switches_[i].Target()); knobPress_[i].Snap(0); } customLines_.Snap(customLines_.Target()); homeLines_.Snap(homeLines_.Target()); for (auto& [hit, n] : noteLanes_) { n.h.Snap(n.h.Target()); n.a.Snap(n.a.Target()); } cardFade_.Snap(cardFade_.Target()); cardFold_.Snap(cardFold_.Target()); cardLeaving_ = false; cardSwap_.Snap(cardSwap_.Target()); removedFade_.Snap(removedFade_.Target()); ghost_.Snap(ghost_.Target()); ghostSites_.clear(); sitesEntering_ = false; emailsLeaveA_.Snap(0); emailsLeaveH_.Snap(0); emailsLeaving_.clear(); if (Current() != View::Site) leavingSite_.clear(); }
    void ScrollForTest(float y) { scrolls_[depth_].Snap(std::clamp(y, 0.f, MaxScroll(Current(), Motion::Now(), true))); }
    void HoverForTest(int hit) { Interact(hit, 0); }
    // The root footer's layout switch and « BETA » chip (tests/settings_layout_switch_test.cpp).
    float FooterHeightForTest() const { return FooterHeight(Current()); }
    float SwitchRevealForTest() const { return SwitchReveal(Motion::Now()); }
    int SwitchLabelForTest() const { return SwitchLabelIndex(); }
    Design::Box SwitchControlForTest() const { return Layout::SwitchControl(VersionTop()); }
    Design::Box SwitchSegmentForTest(int k) const { return Layout::SwitchSegment(VersionTop(), k); }
    D2D1_RECT_F BetaForTest() const { return BetaBox(VersionTop()); }
    void SettleSwitchForTest() { switchReveal_.Snap(switchReveal_.Target()); }
    void FocusForTest(int hit, bool keyboard) { focus_ = hit; keyboard_ = keyboard; Invalidate(); }
    Design::Box AboutForTest() const { return Layout::About(VersionTop()); }
    Design::Box AboutChevronForTest() const { return Layout::AboutChevron(VersionTop()); }
    float HeightForTest() const { return Height(); }
    void HeightOverrideForTest(float h) { heightOverride_ = h; SyncCardMode(Motion::Now(), true); }   // QC Réglages 18: the drawer at 300…920 DIP
    void OpenWithoutWindowForTest() { visible_ = true; closing_ = false; }   // the UIA tree as when open; the window stays hidden (windowless tests)
    std::pair<RECT, std::wstring> TipForTest(int hit) { RefreshTips(); const auto* t = tip_.ToolForTest(static_cast<UINT_PTR>(hit)); return t ? std::make_pair(t->rect, t->text) : std::make_pair(RECT{}, std::wstring()); }
    // Paints the drawer as it stands into a PNG (offscreen Direct2D: works on a locked desktop).
    bool RenderForTest(const std::wstring& png, UINT dpi, float height, const std::wstring& root) {
        Chrome off; if (FAILED(off.InitOffscreen(root, dpi, Layout::width, height))) return false;
        off.SetMotion(&motion_); off.textCacheLimit = 384;
        auto* keepFade = fade_; auto* keepStops = stops_; fade_ = nullptr; stops_ = nullptr; auto keepGlyphs = std::move(glyphs_); glyphs_.clear();
        pc_ = &off; heightOverride_ = height;
        off.RenderTarget()->BeginDraw(); Paint(Motion::Now()); const HRESULT drawn = off.RenderTarget()->EndDraw();
        const bool ok = SUCCEEDED(drawn) && SUCCEEDED(off.SavePng(png.c_str()));
        for (auto& g : glyphs_) Drop(g.second); glyphs_ = std::move(keepGlyphs); Drop(fade_); Drop(stops_); fade_ = keepFade; stops_ = keepStops;
        DropCard(); pc_ = &chrome_; heightOverride_ = 0; off.Dispose();
        return ok;
    }
    ~Drawer() { Dispose(); }
    bool Create(HINSTANCE instance, HWND owner, const std::wstring& root, BrowserSettings::State* state, Hooks hooks) {
        owner_ = owner; state_ = state; hooks_ = std::move(hooks); root_ = root;
        if (state_) { launchAutoplay_ = state_->autoplay; launchCookies_ = state_->blockThirdPartyCookies; launchGrayscale_ = state_->grayscaleText; } // engine flags in effect for this run
        motion_.EnablePolish(); pc_->SetMotion(&motion_); pc_->textCacheLimit = 384;
        WNDCLASSW wc{}; wc.lpfnWndProc = Proc; wc.hInstance = instance; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = L"LisiereSettingsDrawer";
        RegisterClassW(&wc);
        CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, TR(settings_title), WS_POPUP | WS_CLIPCHILDREN, 0, 0, Px(Layout::width), Px(400), owner, nullptr, instance, this);
        if (!hwnd_) return false;
        tip_.Create(instance, hwnd_, root);
        NativeUI::ConfigureShadowlessPopup(hwnd_); // DWMWCP_DONOTROUND, no shadow: the region shapes it
        NativeUI::KeyedDrawer(hwnd_);               // the slide's not-yet-entered strip is keyed out
        AttachEditor(); AttachUia();
        return SUCCEEDED(chrome_.Init(hwnd_, root));
    }
    // Release Direct2D/WIC before CoUninitialize; the owner destroys the window.
    void Dispose() {
        // The window may outlive this object (a scope's end, the owner destroying it later): its messages
        // then go to DefWindowProc, never to freed memory.
        if (hwnd_) SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        if (editFont_) { DeleteObject(editFont_); editFont_ = nullptr; }
        if (editBrush_) { DeleteObject(editBrush_); editBrush_ = nullptr; }
        edit_ = nullptr; editing_ = 0; uia_.Detach(); editor_.Detach();
        for (auto& g : glyphs_) Drop(g.second); glyphs_.clear();
        Drop(fade_); Drop(stops_); DropCard(); gpu_.Dispose(); gpuTried_ = false; chrome_.Dispose(); tip_.Dispose(); hwnd_ = nullptr; visible_ = false; }
    HWND Window() const { return hwnd_; }
    HWND EditForTest() const { return edit_; }   // the field being edited (search, address fields)
    UINT RenderDpiForTest() const { return chrome_.dpi; }   // the DPI the drawer is drawn at (tests/ui/address_popup_dpi_test.cpp)
    bool Visible() const { return visible_; }
    bool Closing() const { return closing_; }
    bool Open() const { return visible_ && !closing_; }
    // Slides in from the window's right edge; reopening mid-exit continues from
    // where the drawer is on screen.
    void Show() { Show(View::Main); }
    // Opens on `target`. Closed (or leaving): the stack is rebuilt as Main > target and the page
    // position snapped there BEFORE the first paint and the slide, so the drawer enters already on
    // its view (no root page sliding away under it). Already open: the normal push / pop.
    void Show(View target) {
        if (!hwnd_ || !state_) return;
        SyncReducedMotion();
        auto now = Motion::Now(); const bool reduced = Reduced();
        const bool cold = !visible_ || closing_;
        if (visible_ && !closing_ && target != View::Main && Current() != target) {
            if (target == View::Sites) LoadSites();
            if (target == View::Annotations) LoadAnnotations();
            if (depth_ >= 1 && views_[1] == target) Navigate(1, now);          // e.g. a site's detail: back to the list
            else if (depth_ + 1 < MaxDepth) Push(target, now);               // from what is on screen, like a row
            else { views_[1] = target; depth_ = 1; page_.Snap(1); scrolls_[1].Snap(0); focus_ = 0; motion_.ClearInteractions(); }
            Repoint(); RefreshTips(); Invalidate(); Schedule(now);
            return;
        }
        if (cold && visible_ && target != View::Main) {   // re-shown while leaving: straight onto the target
            if (editing_) Commit(false);
            views_.fill(View::Main); views_[1] = target; depth_ = 1; page_.Snap(1); scrolls_[1].Snap(0); site_ = -1; focus_ = 0; motion_.ClearInteractions();
            if (target == View::Sites) LoadSites();
        }
        if (!visible_) {
            slide_.Snap(0); for (auto& lane : scrolls_) lane.Snap(0); focus_ = 0; keyboard_ = false; hover_ = pressed_ = 0; motion_.ClearInteractions();
            depth_ = 0; views_.fill(View::Main); page_.Snap(0); site_ = -1; leavingSite_.clear(); query_.clear(); results_.clear();
            // An address being typed (and its error) survives the drawer closing while the window lives (QC Réglages 12): a
            // field waiting for its address stays unfolded with its draft; one with nothing typed is dropped as before.
            if (!drafts_.count(CustomSearchField)) customPending_ = false;
            if (!drafts_.count(HomepageField)) homePending_ = false;
            SyncReveals(now, true);
            MeasureDescriptions(); SyncFieldLines(now, true);
            for (int i = 0; i < SwitchCount; ++i) { switches_[i].Snap(SwitchValue(SwitchHits[i]) ? 1.f : 0.f); knobPress_[i].Snap(0); }
            LoadSites(); // the Autorisations row shows how many sites
            LoadEmails(); // « Adresses e‑mail » and its count (QC Réglages 3)
            LoadAnnotations(); // the « Annotations » section's count
            ReadChatSettings(false); // « Annotations » · B: the chat's layout and new-site choices
            LoadChat(target == View::Agents); // the « Agents » row shows the ready agents (detected again when it opens on « Agents »)
            RefreshProfiles(); // the « Profils » row (and its current profile) is there from the first frame
            if (hooks_.savedLanguage) { languageSaved_ = hooks_.savedLanguage(); languageFailed_ = false; }   // « Langue »: the preference as stored now
            SyncNotes(now, true);   // the notes as they stand, open from the first frame
            defaultBrowser_ = hooks_.defaultBrowser ? hooks_.defaultBrowser() : -1;   // the card: Windows' answer now
            cardClock_ = now; cardLayer_.shaded = {};                               // its halftone loop starts on Paper's frame
            cardLeaving_ = false; cardFade_.Snap(1); cardFold_.Snap(1);            // a card that returns 30 days later is already there
            cardMode_ = -1; cardSwap_.Snap(1);                                      // its place (footer or list) set by the first geometry, no fade
            if (target != View::Main) { views_[1] = target; depth_ = 1; page_.Snap(1); scrolls_[1].Snap(0); }
        }
        { const auto version = hooks_.version ? hooks_.version() : Version{}; SetChecking(version.checking, now); }
        closing_ = false; visible_ = true;
        ApplyGeometry(now, true);
        SetWindowPos(hwnd_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        PaintNow(); ValidateRect(hwnd_, nullptr); SyncCorners(); Activated();
        now = Motion::Now();
        slide_.Set(1, now, Motion::Milliseconds(0), reduced ? Motion::Milliseconds(0) : Downloads::DrawerMotion::enter, Downloads::DrawerMotion::enterSpring);
        ApplyGeometry(now); Invalidate();
        Repoint(); RefreshTips(); Schedule(now);
    }
    // Opens straight on « Autorisations des sites » (B02 « Autorisations du site » link).
    void ShowSites() { Show(View::Sites); }
    // Opens on Réglages › Profils (profile menu « Gérer les profils… »).
    void ShowProfiles() { RefreshProfiles(); Show(View::Profiles); }
    // Opens straight on « Annotations » (no-op section when the annotation mode is compiled out).
    void ShowAnnotations() { if (AnnotationsOn()) Show(View::Annotations); else Show(); }
    // The store changed outside the drawer (clear all done, …): ask again.
    void AnnotationsChanged() { if (hwnd_) LoadAnnotations(); }
    // « Annotations » · B: the chat's layout or new-site choices changed (the band's switch, Ctrl+Maj+D, this drawer, the
    // chat's lists read): the cards and the rows follow; shown, the border crosses over in 120 ms.
    void AnnotationSettingsChanged() {
        if (!hwnd_) return;
        ReadChatSettings(true);
        if (!visible_) return;
        if (IsOpens(focus_)) focus_ = OpensBase + std::max(0, layout_);   // the radio group's focus is on its choice
        else { const auto order = FocusOrder(); if (focus_ && std::find(order.begin(), order.end(), focus_) == order.end()) focus_ = 0; }
        if (uia_.Listening()) uia_.ChildrenChanged(DrawerKey);
        RefreshTips(); Invalidate(); Schedule(Motion::Now());
    }
    int LayoutForTest() const { return layout_; }
    float OpensForTest(Motion::Time now) const { return opens_.Value(now); }
    bool OpensMovingForTest(Motion::Time now) const { return opens_.Moving(now); }
    const AnnotationSettings::NewSite& NewSiteForTest() const { return newSite_; }
    // Opens straight on « Agents » (the chat compiled out: the root).
    void ShowAgents() { if (ChatOn()) Show(View::Agents); else Show(); }
    // « Ton agent »: an agent's status changed (the host's AgentStatus listener): the rows follow, announced while shown.
    void ChatAgentsChanged() { if (hwnd_ && ChatOn()) ApplyChat(hooks_.chatAgents(), true); }
    // QC Réglages 1: the host's « Annuler » window ended — restored (« Annuler », Ctrl+Z: the rows come back) or for good (time-out,
    // ✕, another toast: « Aucun site n’a demandé d’accès. » or the list as it is).
    void PermissionsUndoEnded(bool restored) {
        if (!removalPending_) return;
        removalPending_ = false; removedLines_.clear(); ghostSites_.clear(); ghost_.Snap(0); sitesEnterPending_ = restored;
        if (!hwnd_) return;
        LoadSites();
        if (visible_) { if (uia_.Listening()) uia_.ChildrenChanged(DrawerKey); RefreshTips(); Invalidate(); Schedule(Motion::Now()); }
    }
    bool RemovalPendingForTest() const { return removalPending_; }
    // QC Réglages 3: « Gérer la saisie automatique » under a field opens « Adresses e‑mail » (Retour: Confidentialité).
    void ShowEmails() {
        if (!hwnd_ || !state_) return;
        if (!hooks_.emails) { Show(View::Privacy); return; }
        const bool cold = !visible_ || closing_;
        if (!cold && Current() == View::Emails) { LoadEmails(); Invalidate(); return; }
        Show(View::Privacy); LoadEmails();
        if (!visible_ || depth_ != 1 || depth_ + 1 >= MaxDepth) return;
        const auto now = Motion::Now();
        if (cold) { views_[2] = View::Emails; depth_ = 2; page_.Snap(2); scrolls_[2].Snap(0); }
        else Push(View::Emails, now);
        Repoint(); RefreshTips(); Invalidate(); Schedule(now);
    }
    // The host's « Annuler » window for the e-mails ended: restored (the list read again) or for good.
    void EmailsUndoEnded(bool restored) {
        emailsUndoPending_ = false; if (!hwnd_) return;
        if (restored) { emailsLeaving_.clear(); emailsLeaveA_.Snap(0); emailsLeaveH_.Snap(0); }
        LoadEmails();
        if (visible_) { if (uia_.Listening()) uia_.ChildrenChanged(DrawerKey); RefreshTips(); Invalidate(); Schedule(Motion::Now()); }
    }
    const std::vector<std::wstring>& EmailsForTest() const { return emails_; }
    const std::wstring& AnnouncedForTest() const { return announced_; }
    // Leaves along the path it came in on; `animate` false hides at once.
    void Hide(bool keyboard, bool animate) {
        if (!visible_ || closing_) { if (visible_ && !animate) Finish(); return; }
        hiddenAt = GetTickCount64();
        if (editing_) Commit(false);
        editor_.Blur(); editor_.Hide();
        if (GetCapture() == hwnd_) ReleaseCapture();
        motion_.ClearInteractions(); hover_ = pressed_ = 0; tracking_ = false;
        auto now = Motion::Now(); closing_ = true;
        slide_.Set(0, now, Motion::Milliseconds(0), animate && !Reduced() ? Downloads::DrawerMotion::exit : Motion::Milliseconds(0), Downloads::DrawerMotion::exitSpring);
        if (!slide_.Moving(now)) Finish();
        if (hooks_.closed) hooks_.closed(keyboard);
        if (visible_) Schedule(now);
    }
    void Toggle() { if (Open()) Hide(false, true); else Show(); }
    void Reposition() { if (visible_) ApplyGeometry(Motion::Now()); }   // Mode Focus: a new live top / right / radius counts as a move (ApplyGeometry)
    // The window changed layout under the open drawer (the root's layout switch, Réglages › Onglets; Val 2026-11-26): it
    // stays open, on the same view with the same focus, placed where drawers go in the new layout and painted there at
    // once (no frame of its old picture at the new place).
    void Relaid() {
        if (!hwnd_ || !visible_ || closing_) return;
        const auto now = Motion::Now();
        ApplyGeometry(now, true);
        PaintNow(); ValidateRect(hwnd_, nullptr); SyncCorners();
        Repoint(); RefreshTips(); Schedule(now);
    }
    // The state or the version status changed outside the drawer: follow it.
    void Changed() {
        if (!hwnd_ || !visible_ || !state_) return;
        RefreshProfiles(); MeasureB();
        if (pc_->RenderTarget()) lines_[FocusModeHit] = Wrap(FocusModeNote(state_->tabsPosition), Layout::descriptionWidth);   // the tabs moved: « Mode Focus »'s note follows
        const auto now = Motion::Now(); const bool reduced = Reduced();
        for (int i = 0; i < SwitchCount; ++i) switches_[i].Set(SwitchValue(SwitchHits[i]) ? 1.f : 0.f, now, Motion::Milliseconds(0), reduced ? Motion::Milliseconds(0) : Timing::toggle, Timing::switchSpring);
        SyncReveals(now); SyncNotes(now);
        plate_.Set(EngineTop(SelectedIndex()), now, Motion::Milliseconds(0), reduced ? Motion::Milliseconds(0) : Timing::select, Timing::selectSpring);
        SetChecking(hooks_.version && hooks_.version().checking, now);
        if (Searching()) results_ = Find();
        auto order = FocusOrder(); if (focus_ && std::find(order.begin(), order.end(), focus_) == order.end()) focus_ = 0;
        RefreshTips(); Invalidate(); Schedule(now);
    }
    // The person may have changed the default in Windows' Default apps page: read it again (window back in front).
    void RefreshDefaultBrowser() {
        if (!hwnd_ || !visible_ || !hooks_.defaultBrowser) return;
        const int now = hooks_.defaultBrowser(); if (now == defaultBrowser_) return;
        defaultBrowser_ = now;
        if (focus_ == DefaultLater || focus_ == DefaultMake) { const auto order = FocusOrder(); if (std::find(order.begin(), order.end(), focus_) == order.end()) focus_ = 0; }   // the card went
        Repoint(); RefreshTips(); Invalidate(); Schedule(Motion::Now());
    }
    int DefaultBrowserForTest() const { return defaultBrowser_; }
    // The card: whether it shows, its boxes (DIP, drawer-local), whether its halftone loops, the loop's clock for captures.
    bool CardShownForTest() const { return visible_ && CardIn(Current()); }
    CardBox CardForTest() const {
        if (CardInList()) for (const auto& s : Slots(View::Main, Motion::Now(), true)) if (s.kind == Kind::Card) return CardBoxes(s.top);   // QC Réglages 18: in the list
        return CardBoxes(Height() - FooterHeight(View::Main) + 13);
    }
    bool CardInListForTest() const { return CardInList(); }
    bool CardLoopsForTest() const { return CardLoops(); }
    bool CardShaderReadyForTest() const { return gpu_.Ready(); }
    void CardSecondsForTest(double seconds) { cardSecondsForTest_ = seconds; }
    void ForceSoftwareShaderForTest() { forceSoftwareForTest_ = true; }
    Motion::Wake NextWakeForTest() const { return NextWake(Motion::Now()); }
    void SetReducedMotion() { SyncReducedMotion(); Invalidate(); }
    bool Moving(Motion::Time now) const {
        bool moving = slide_.Moving(now) || plate_.Moving(now) || CardLeaving(now) || removedFade_.Moving(now) || ghost_.Moving(now) || SitesEnterMoving(now) || emailsLeaveA_.Moving(now) || emailsLeaveH_.Moving(now) || cardSwap_.Moving(now) || (cardLeaving_ && Reduced() && FooterSettle(now) < 1) || page_.Moving(now) || Spinning(now) || customReveal_.Moving(now) || homeReveal_.Moving(now) || customLines_.Moving(now) || homeLines_.Moving(now) || switchReveal_.Moving(now) || InstallAnimating() || opens_.Moving(now) || editor_.Moving(now);
        for (auto& lane : scrolls_) moving = moving || lane.Moving(now);
        for (auto& lane : switches_) moving = moving || lane.Moving(now);
        for (auto& lane : knobPress_) moving = moving || lane.Moving(now);
        for (const auto& [hit, n] : noteLanes_) moving = moving || n.h.Moving(now) || n.a.Moving(now);
        return moving;
    }
    Motion::Wake NextWake(Motion::Time now) const {
        if (!visible_) return {};
        auto wake = Motion::Earlier(motion_.NextWake(now), Moving(now) || CardLoops() ? Motion::Frame() : Motion::Wake{});
        if (LoadQuiet(now)) wake = Motion::Earlier(wake, Motion::Deadline(now, loadStart_ + Motion::Milliseconds(loadGraceMs)));   // then « Chargement… »
        return wake;
    }
    // Display-paced frame from the host clock; also paints the frame after motion ends.
    void Frame(Motion::Time now) {
        if (!visible_) return;
        const bool painted = ApplyGeometry(now);
        if (closing_ && !slide_.Moving(now)) { Finish(); return; }
        if (cardLeaving_ && !CardLeaving(now) && FooterSettle(now) >= 1) cardLeaving_ = false;   // « Plus tard »: the card has gone
        if (sitesEntering_ && !SitesEnterMoving(now)) sitesEntering_ = false;
        if (!emailsLeaving_.empty() && !emailsLeaveH_.Moving(now) && emailsLeaveH_.Value(now) <= 0) emailsLeaving_.clear();
        if (!ghostSites_.empty() && !ghost_.Moving(now) && ghost_.Value(now) <= 0) ghostSites_.clear();
        if (!leavingSite_.empty() && !page_.Moving(now) && Current() != View::Site) leavingSite_.clear();
        PlaceEdit(now); SyncEditor(now);
        // A slide step is painted by ApplyGeometry (with its region); other motion repaints here.
        const bool content = (Moving(now) && !(closing_ && !page_.Moving(now))) || motion_.NextWake(now).delay.has_value();
        if (content || animatingPainted_ || CardFrameDue(now)) Invalidate();
        if (painted) ValidateRect(hwnd_, nullptr);   // this frame is already presented
        // Rows moved under a still pointer (fold, scroll, navigation): hover follows the layout.
        if (!content && animatingPainted_) { RefreshTips(); Repoint(); }
        animatingPainted_ = content;
    }
};
} // namespace SettingsUI
} // namespace NativeChrome
