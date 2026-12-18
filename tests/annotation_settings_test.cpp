// Réglages › « Annotations » (src/annotation-settings.h, src/settings-panel.h) — variant B since 2026-11-26 (Paper
// « Réglages › Annotations · B (maquette prête) », Val's choice): « S'ouvre en » (two cards, one source of truth with the
// chat's layout, both ways), « Revoir le tutoriel », « Pour un nouveau site » (agent, model · effort, permissions: starting
// values only), « Garder les annotations terminées », « Ce qui est envoyé à l'agent » (read-only page), « Zone sensible »;
// renders with two profile colours (every mark of the choice is the profile's), in French and English.
//  - the pure model (confirmation texts, logos = annotation-kit);
//  - the real drawer on an owner far off screen: rows, Tab order, UIA tree (names, roles, states), retention menu,
//    folder, clear-all confirmation (count named, focus on Annuler), labels that fit their boxes, PNG captures;
//  - « Ton agent » (worker C): the section no longer lists agents — no MCP rows (Claude Desktop / Codex), no « Autre
//    app ou réglage manuel », no « Proposer de connecter un agent » (Réglages › Agents: tests/agents_settings_test.cpp);
//  - APPDATA, LOCALAPPDATA, USERPROFILE, CODEX_HOME and PATH of this process are still redirected to
//    build\annotations-v2-qa\settings\tmp before anything runs (the test aborts otherwise), and
//    test-annotation-settings.ps1 fingerprints the real %APPDATA%\Claude and %USERPROFILE%\.codex configurations.
// Usage: annotation_settings_test.exe <repo root> <capture folder>
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#include "../src/chrome.h"
#include "../src/settings-panel.h"
#include "../src/annotation-kit.h"
#include "../src/agent-connect.h"
#include "../src/profile-color.h"

using namespace NativeChrome;
namespace AS = AnnotationSettings;
namespace AC = AgentConnect;
using SettingsUI::Kind;
static int failures = 0, checks = 0;
static void Check(bool ok, const char* what) { ++checks; if (!ok) { ++failures; std::printf("FAIL %s\n", what); } else std::printf("ok   %s\n", what); }
static void Pump(int ms = 30) { const DWORD end = GetTickCount() + ms; MSG m; while (static_cast<int>(end - GetTickCount()) > 0) while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } }
static std::string Utf8(const std::wstring& w) { const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr); std::string s(size_t(n), '\0'); WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr); return s; }
static bool StartsWithI(const std::wstring& s, const std::wstring& prefix) { return s.size() >= prefix.size() && CompareStringOrdinal(s.c_str(), int(prefix.size()), prefix.c_str(), int(prefix.size()), TRUE) == CSTR_EQUAL; }
static void RemoveTree(const std::wstring& dir) {
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) { do { const std::wstring n = fd.cFileName; if (n == L"." || n == L"..") continue; const std::wstring p = dir + L"\\" + n; if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) RemoveTree(p); else { SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_NORMAL); DeleteFileW(p.c_str()); } } while (FindNextFileW(h, &fd)); FindClose(h); }
    RemoveDirectoryW(dir.c_str());
}
static const SettingsUI::Slot* Find(const std::vector<SettingsUI::Slot>& slots, Kind kind, const std::wstring& text) { for (auto& s : slots) if (s.kind == kind && s.text == text) return &s; return nullptr; }
// A control's node by its hit (the drawer keys controls SettingsUI::Drawer::UiaKey(hit)).
static const Accessibility::Node* Node(const std::vector<Accessibility::Node>& nodes, int hit) { const long long key = SettingsUI::Drawer::UiaKey(hit); for (auto& n : nodes) if (n.key == key) return &n; return nullptr; }
static const Accessibility::Node* NodeNamed(const std::vector<Accessibility::Node>& nodes, const std::wstring& name) { for (auto& n : nodes) if (n.name == name) return &n; return nullptr; }

// ---------------------------------------------------------------- the pure model
static void TestModel() {
    Check(AS::ClearTitle(1) == L"Effacer l'annotation ?" && AS::ClearAction(1) == L"Effacer 1 annotation", "clear: singular");
    Check(AS::ClearTitle(12) == L"Effacer les 12 annotations ?" && AS::ClearAction(12) == L"Effacer 12 annotations" && AS::ClearBody(12).find(L"Impossible d'annuler") != std::wstring::npos, "clear: the count is named, irreversible said");
    namespace G = NativeChrome::Annotations::Glyphs;
    auto same = [](const AS::Glyph& a, const NativeChrome::Annotations::Glyph& b) { return std::strcmp(a.d, b.d) == 0 && a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h; };
    Check(same(AS::ClaudeLogo, G::claude) && same(AS::OpenAiLogo, G::openai) && same(AS::Mark, G::mark), "logos and mark: the exact Paper paths of annotation-kit.h");
    Check(AS::ClaudeRgb == (NativeChrome::Annotations::Ink_::claude >> 8), "Claude logo colour #D97757 (annotation-kit token)");
    // Search: the section's rows exist only when the mode is compiled in.
    Check(SettingsUI::SearchSettings(L"annotation").empty() && SettingsUI::SearchSettings(L"codex").empty(), "search without the mode: nothing about annotations");
    const auto found = SettingsUI::SearchSettings(L"annotations", true);
    Check(!found.empty() && found[0].entry->hit == SettingsUI::CatAnnotations, "search with the mode: « Annotations » first");
    {   // The section is titled « Annotations » (user's copy, Paper p-K-0); the agents stay findable by their words.
        Check(std::wstring(found[0].entry->title) == L"Annotations" && std::wstring(found[0].entry->path) == L"Réglages", "search: « Annotations » · Réglages");
        bool cat = false; for (const auto& r : SettingsUI::SearchSettings(L"agents", true)) cat = cat || r.entry->hit == SettingsUI::CatAnnotations;
        Check(cat, "search: « agents » still finds the section");
        bool mcp = false; for (const auto& r : SettingsUI::SearchSettings(L"claude", true)) mcp = mcp || std::wstring(r.entry->path) == L"Annotations › Agents";
        Check(!mcp, "search: no agent row under « Annotations » any more (« Ton agent »: Réglages › Agents)");
        for (const auto& r : SettingsUI::SearchSettings(L"annot", true)) Check(std::wstring(r.entry->path).find(L"et agents") == std::wstring::npos && std::wstring(r.entry->title).find(L"et agents") == std::wstring::npos, "search: no « Annotations et agents » left");
    }
    {   // V3: no launcher switch any more (the launcher only exists in the mode).
        bool none = true; for (const auto& r : SettingsUI::SearchSettings(L"lanceur", true)) if (std::wstring(r.entry->title).find(L"lanceur") != std::wstring::npos) none = false;
        Check(none, "search: no « Afficher le lanceur d'annotations » row (V3)");
        bool prompt = false; for (const auto& r : SettingsUI::SearchSettings(L"proposer", true)) prompt = prompt || std::wstring(r.entry->title) == L"Proposer de connecter un agent";
        Check(!prompt, "search: no « Proposer de connecter un agent » (« Ton agent »: the window never opens by itself)");
    }
}

// The chat's lists as src/annotation-mode.h hands them (Chat::NewSiteLists: never the « Default » alias).
static AS::Lists ChatLists(AS::ChatApp app) {
    AS::Lists l;
    if (app == AS::ChatApp::ClaudeCode) {
        l.models.push_back({"opus", L"Opus 5.5", L"For complex work and everyday tasks"}); l.models.push_back({"fable", L"Fable 5.2", L"For your toughest challenges"});
        l.models.push_back({"sonnet", L"Sonnet 5.5", L"Most efficient for simpler tasks"}); l.models.push_back({"haiku", L"Haiku 5.5", L"Fastest for quick answers"});
        l.defaultModel = "opus";
        for (const char* e : {"low", "medium", "high", "xhigh", "max"}) l.efforts.push_back({e, std::wstring(e, e + std::strlen(e)), L""});
    } else {
        l.models.push_back({"gpt-6.2-sol", L"6.2 Sol", L"Fast, go-to model for coding and everyday work."}); l.models.push_back({"gpt-6.2-astra", L"6.2 Astra", L"Our most capable model."});
        l.defaultModel = "gpt-6.2-sol";
        for (const char* e : {"low", "medium", "high", "xhigh", "max", "ultra"}) l.efforts.push_back({e, std::wstring(e, e + std::strlen(e)), L""});
    }
    return l;
}
static void SetProfile(ProfileColor::Rgb8 fill, ProfileColor::Rgb8 ink) {
    Design::Accent::Set((unsigned long)fill.r << 16 | (unsigned long)fill.g << 8 | fill.b); Design::Accent::SetInk((unsigned long)ink.r << 16 | (unsigned long)ink.g << 8 | ink.b);
}
static const ProfileColor::Rgb8 TravailFill{0x1A, 0x86, 0x41}, TravailInk{0x6F, 0xD0, 0x87};   // Paper: « Travail »

// ---------------------------------------------------------------- redirected environment (temp folders only)
struct Env {
    std::wstring base, appData, local, home, codexHome, emptyBin, app;
    AC::Environment env; AC::Target target; long long now = 1794700000;
    std::vector<BrowserAnnotations::Reader> readers;
};
static bool Redirect(Env& e, const std::wstring& root) {
    e.base = root + L"\\build\\annotations-v2-qa\\settings\\tmp";
    RemoveTree(e.base);
    CreateDirectoryW((root + L"\\build").c_str(), nullptr); CreateDirectoryW((root + L"\\build\\annotations-v2-qa").c_str(), nullptr);
    CreateDirectoryW((root + L"\\build\\annotations-v2-qa\\settings").c_str(), nullptr); CreateDirectoryW(e.base.c_str(), nullptr);
    e.appData = e.base + L"\\Roaming"; e.local = e.base + L"\\Local"; e.home = e.base + L"\\Users\\Test"; e.codexHome = e.home + L"\\.codex";
    e.emptyBin = e.base + L"\\empty-bin"; e.app = e.base + L"\\Browser";
    for (const auto* d : {&e.appData, &e.local, &e.emptyBin, &e.app}) CreateDirectoryW(d->c_str(), nullptr);
    CreateDirectoryW((e.base + L"\\Users").c_str(), nullptr); CreateDirectoryW(e.home.c_str(), nullptr);
    SetEnvironmentVariableW(L"APPDATA", e.appData.c_str()); SetEnvironmentVariableW(L"LOCALAPPDATA", e.local.c_str());
    SetEnvironmentVariableW(L"USERPROFILE", e.home.c_str()); SetEnvironmentVariableW(L"CODEX_HOME", nullptr); SetEnvironmentVariableW(L"PATH", e.emptyBin.c_str());
    e.env = AC::Environment::FromProcess();
    for (const std::wstring* v : {&e.env.appData, &e.env.localAppData, &e.env.userProfile, &e.env.path}) if (!StartsWithI(*v, e.base)) { std::printf("ABORT: environment not redirected (%s)\n", Utf8(*v).c_str()); return false; }
    e.env.now = [&e] { return static_cast<std::int64_t>(e.now); };
    e.env.mcpbAssociated = [] { return false; };                 // no .mcpb handler: the config merge path
    e.env.openFile = [](const std::wstring&) { return false; };   // never opens anything
    e.env.driveType = [](const std::wstring&) { return unsigned(DRIVE_FIXED); };
    e.target.bridgeExe = e.app + L"\\browser-annotations-mcp.exe"; e.target.storeRoot = e.app + L"\\annotations"; e.target.version = "0.3.242";
    // The relay must be a real program for this machine (agent-connect BridgeUsable, since 1d658b5: PE header and machine
    // checked): a copy of this test executable (a « MZ » text file is refused, nothing gets written).
    { wchar_t self[MAX_PATH]{}; GetModuleFileNameW(nullptr, self, MAX_PATH); if (!CopyFileW(self, e.target.bridgeExe.c_str(), FALSE)) { std::printf("ABORT: no relay copy\n"); return false; } }
    CreateDirectoryW(e.target.storeRoot.c_str(), nullptr);
    return true;
}
int wmain(int argc, wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 2;
    INITCOMMONCONTROLSEX cc{sizeof cc, ICC_STANDARD_CLASSES}; InitCommonControlsEx(&cc);
    const std::wstring root = argc > 1 ? argv[1] : L".";
    const std::wstring shots = argc > 2 ? argv[2] : root + L"\\build\\annotations-v2-qa\\settings";
    Env e; if (!Redirect(e, root)) return 5;
    TestModel();

    HINSTANCE hi = GetModuleHandleW(nullptr);
    WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = hi; wc.lpszClassName = L"AnnotationSettingsOwner"; RegisterClassW(&wc);
    HWND owner = CreateWindowExW(0, wc.lpszClassName, L"owner", WS_POPUP | WS_VISIBLE, -32000, -32000, 1100, 860, nullptr, nullptr, hi, nullptr);   // off screen
    Modal::Dialog confirm; Check(confirm.Create(hi, owner, root, {}), "confirmation dialog created");

    BrowserSettings::State st;
    std::vector<BrowserSettings::Change> changes; std::size_t count = 3, clearAsked = 0; int clears = 0;
    std::vector<ContextMenu::Item> menu; int choice = 0;
    Modal::Result confirmResult; std::wstring confirmTitle; int confirmFocus = -9; bool confirmShot = false;
    SettingsUI::Drawer::Hooks h;
    h.annotations = [] { return true; };
    h.changed = [&](BrowserSettings::Change c) { changes.push_back(c); };
    h.now = [&] { return e.now; };
    h.countAnnotations = [&](std::function<void(std::size_t)> done) { done(count); };
    h.clearAnnotations = [&](std::size_t n, bool) {
        ++clears; clearAsked = n;
        confirm.Show(SettingsUI::ClearAnnotationsSpec(n), {100, 100, 1200, 960}, [&](const Modal::Result& r) { confirmResult = r; }); confirm.FinishAnimationsForTest();
        confirmFocus = confirm.FocusForTest();
        confirmShot = confirm.RenderForTest(shots + L"\\confirm-clear-96.png", 96) && confirm.RenderForTest(shots + L"\\confirm-clear-144.png", 144);
        confirm.KeyForTest(VK_RETURN); confirm.FinishAnimationsForTest();
    };
    h.choose = [&](const std::vector<ContextMenu::Item>& items, RECT, bool) { menu = items; return choice; };
    // B: a stand-in for the chat (its remembered layout and new-site choices; its answer to a change comes back through
    // AnnotationSettingsChanged(), as src/annotation-mode.h's watch does).
    bool chatComment = false; int layoutSets = 0, tutorials = 0; bool tutorialKeyboard = false; AS::NewSite newSite; int newSiteSets = 0;
    h.chatAgents = [] { AS::ChatAgents a; a.claude.state = AS::ChatState::Ready; a.claude.version = L"2.1.326"; a.codex.state = AS::ChatState::NotInstalled; return a; };
    h.chatLayoutComment = [&] { return chatComment; };
    h.setChatLayout = [&](bool comment) { ++layoutSets; chatComment = comment; };
    h.openTutorial = [&](bool keyboard) { ++tutorials; tutorialKeyboard = keyboard; };
    h.newSite = [&] { return newSite; };
    h.setNewSite = [&](const AS::NewSite& v) { ++newSiteSets; newSite = v; };
    h.newSiteLists = [](AS::ChatApp app) { return ChatLists(app); };
    h.reducedMotion = [] { return false; };   // the border's cross-fade runs whatever this PC's animation setting
    SetProfile(TravailFill, TravailInk);
    SettingsUI::Drawer dr; Check(dr.Create(hi, owner, root, &st, h), "drawer created");
    using V = SettingsUI::View;
    const float height = 860;   // a tall window: the whole section on screen in the captures
    auto shot = [&](const wchar_t* name) {
        dr.ScrollForTest(0); dr.SettleForTest(); Pump(20);
        const bool a = dr.RenderForTest(shots + L"\\" + name + L"-96.png", 96, height, root), b = dr.RenderForTest(shots + L"\\" + name + L"-144.png", 144, height, root);
        Check(a && b, (std::string("capture ") + Utf8(name) + " (96 and 144 dpi)").c_str());
    };

    // ---- Root: the category row, its summary --------------------------------------------------
    CreateDirectoryW((e.appData + L"\\Claude").c_str(), nullptr);   // Claude Desktop « installed » (its config folder), Codex not
    dr.Show(); dr.SettleForTest();
    {
        const auto slots = dr.SlotsForTest(); const auto* cat = Find(slots, Kind::Nav, L"Annotations");
        Check(cat && cat->hit == SettingsUI::CatAnnotations && cat->glyph == &AS::Mark && cat->value.empty(), "root: « Annotations » with the annotation mark, no agent summary (« Ton agent »: the « Agents » row)");
        const auto* display = Find(slots, Kind::Nav, L"Affichage et son"); Check(display && cat && cat->top > display->top, "root: after « Affichage et son »");
    }
    shot(L"root");
    {
        SettingsUI::Drawer plain; SettingsUI::Drawer::Hooks ph; BrowserSettings::State ps; Check(plain.Create(hi, owner, root, &ps, ph), "drawer without the mode");
        plain.Show(); plain.SettleForTest(); bool none = true; for (auto& s : plain.SlotsForTest()) none = none && s.hit != SettingsUI::CatAnnotations;
        Check(none, "mode compiled out: no « Annotations » row"); plain.Hide(false, false); plain.Dispose();
    }
    {   // With Profils (main #69): both sections side by side, distinct hits, both reachable (Tab, UIA, navigation).
        SettingsUI::Drawer both; SettingsUI::Drawer::Hooks bh = h; BrowserSettings::State bs;
        bh.profiles = [] { SettingsUI::ProfileItem a; a.id = L"default"; a.name = L"Personnel"; a.current = true; SettingsUI::ProfileItem b; b.id = L"p2"; b.name = L"Travail"; return std::vector<SettingsUI::ProfileItem>{a, b}; };
        Check(both.Create(hi, owner, root, &bs, bh), "drawer with Profils and Annotations");
        both.ShowProfiles(); both.SettleForTest(); both.KeyForTest(VK_ESCAPE); both.SettleForTest();   // profiles read, back on the root
        const auto rs = both.SlotsForTest(); const auto* prof = Find(rs, Kind::Nav, L"Profils"); const auto* ann = Find(rs, Kind::Nav, L"Annotations");
        Check(prof && ann && prof->hit == SettingsUI::CatProfiles && ann->hit == SettingsUI::CatAnnotations && prof->hit != ann->hit && prof->value == L"Personnel", "root: « Profils » (Personnel) and « Annotations », distinct hits");
        const auto order = both.FocusOrderForTest();
        Check(std::find(order.begin(), order.end(), SettingsUI::CatProfiles) != order.end() && std::find(order.begin(), order.end(), SettingsUI::CatAnnotations) != order.end(), "root Tab order reaches both rows");
        const auto nodes = both.AccessibleNodesForTest(); const auto* pn = Node(nodes, SettingsUI::CatProfiles); const auto* an = Node(nodes, SettingsUI::CatAnnotations);
        Check(pn && pn->automationId == L"SettingsProfiles" && pn->name == L"Profils, Personnel" && an && an->name == L"Annotations" && an->status.empty(), "UIA root: « Profils, Personnel » (SettingsProfiles) and « Annotations »");
        both.ActivateForTest(SettingsUI::CatProfiles, true); both.SettleForTest();
        const auto pnodes = both.AccessibleNodesForTest(); int items = 0; for (auto& n : pnodes) items += n.automationId == L"ProfileListItem";
        Check(both.CurrentViewForTest() == SettingsUI::View::Profiles && items == 2, "« Profils » still opens its list (2 ProfileListItem)");
        both.KeyForTest(VK_ESCAPE); both.SettleForTest(); both.ActivateForTest(SettingsUI::CatAnnotations, true); both.SettleForTest();
        Check(both.CurrentViewForTest() == SettingsUI::View::Annotations && Node(both.AccessibleNodesForTest(), SettingsUI::AnnotationClear), "« Annotations » still opens its section");
        both.Hide(false, false); both.Dispose();
    }

    // ---- The section ---------------------------------------------------------------------------
    dr.ActivateForTest(SettingsUI::CatAnnotations, false); dr.SettleForTest();
    Check(dr.CurrentViewForTest() == V::Annotations, "row opens the « Annotations » view");
    if (argc > 3 && std::wstring(argv[3]) == L"--hold") {
        // Real UIA client (test-annotation-settings.ps1): the section stays open while it reads it; the state is
        // printed at the end (nothing may change by reading).
        dr.Hide(false, false); dr.Show(V::Annotations); dr.SettleForTest(); Pump(100);   // on screen (the drawer without the mode above took the activation)
        std::printf("READY\n"); std::fflush(stdout);
        const DWORD end = GetTickCount() + 12000; while (static_cast<int>(end - GetTickCount()) > 0) Pump(20);
        std::printf("prompt=%d changes=%d\n", st.annotationConnectPrompt ? 1 : 0, static_cast<int>(changes.size())); std::fflush(stdout);
        dr.Hide(false, false); dr.Dispose(); confirm.Dispose(); DestroyWindow(owner); RemoveTree(e.base);
        return failures ? 1 : 0;
    }
    shot(L"section");
    {   // As tall as the board (Paper 27K2-0: 980), at 1x and 2x: compared with Paper's export side by side.
        dr.ScrollForTest(0); dr.SettleForTest(); Pump(20);
        Check(dr.RenderForTest(shots + L"\\b-board-96.png", 96, 980, root) && dr.RenderForTest(shots + L"\\b-board-192.png", 192, 980, root), "capture b-board (the board's height, 96 and 192 dpi)");
    }
    auto slots = dr.SlotsForTest();
    {
        using namespace SettingsUI;
        bool agentRows = false; for (auto& s : slots) agentRows = agentRows || s.kind == Kind::Agent || s.kind == Kind::Switch;
        Check(!agentRows && !Find(slots, Kind::Nav, L"Autre app ou réglage manuel"), "« Ton agent »: no agent rows, no switch, no « Autre app ou réglage manuel » (Réglages › Agents has them)");
        const auto* note = Find(slots, Kind::Note, AS::ShortcutsNote()); Check(note && note->hit == 0 && note->tall, "shortcut reminder: Ctrl+Maj+A (text, not focusable, 14/18)");
        Check(std::wstring(AS::ShortcutsNote()) == L"Ctrl+Maj+A lance le mode Annotation.", "lot R: the reminder no longer names Ctrl+Maj+H nor the history");
        Check(!Find(slots, Kind::Folder, L"Ouvrir le dossier des annotations"), "no « Ouvrir le dossier des annotations »");
        const auto* clear = Find(slots, Kind::Danger, L"Effacer toutes les annotations…"); Check(clear && !clear->disabled, "« Effacer toutes les annotations… » enabled (3 annotations)");
        std::vector<std::wstring> labels; for (auto& s : slots) if (s.kind == Kind::Label) labels.push_back(s.text);
        Check(labels == std::vector<std::wstring>{L"Mode Annotation", L"Pour un nouveau site", L"Historique", L"Zone sensible"}, "B: Mode Annotation, Pour un nouveau site, Historique, Zone sensible");
        Check(clear && note && clear->top < note->top, "« Effacer toutes les annotations… » kept, above the reminder (Zone sensible)");
        // Paper 27IH-0, every place: sections 28 apart (the first 28 under the header), rows 6 apart, padded 8 (36; 56 on two lines).
        auto top = [&](Kind k, const std::wstring& t) { const auto* s = Find(slots, k, t); return s ? s->top : -1.f; };
        auto height = [&](Kind k, const std::wstring& t) { const auto* s = Find(slots, k, t); return s ? s->height : -1.f; };
        Check(top(Kind::Label, L"Mode Annotation") == 68 && top(Kind::Cards, L"S'ouvre en") == 98 && height(Kind::Cards, L"S'ouvre en") == 154, "B: « Mode Annotation » at 68, « S'ouvre en » 98..252");
        Check(top(Kind::Nav, L"Revoir le tutoriel") == 258 && height(Kind::Nav, L"Revoir le tutoriel") == 36, "B: « Revoir le tutoriel » 258, 36 high");
        Check(top(Kind::Label, L"Pour un nouveau site") == 322 && top(Kind::Value, L"Agent") == 352 && top(Kind::Value, L"Modèle") == 394 && top(Kind::Value, L"Autorisations") == 436, "B: new-site rows 352 / 394 / 436 (36 high, 6 apart)");
        Check(top(Kind::Note, L"Chaque site garde ensuite son propre choix.") == 478 && height(Kind::Note, L"Chaque site garde ensuite son propre choix.") == 18, "B: « Chaque site garde ensuite son propre choix. » 478, one 18 line");
        Check(top(Kind::Label, L"Historique") == 524 && top(Kind::Value, L"Garder les annotations terminées") == 554 && height(Kind::Value, L"Garder les annotations terminées") == 56, "B: « Garder les annotations terminées » on two lines (56), as on the board");
        Check(top(Kind::Nav, L"Ce qui est envoyé à l'agent") == 616 && height(Kind::Nav, L"Ce qui est envoyé à l'agent") == 74, "B: « Ce qui est envoyé à l'agent » 616, its description on two lines (74)");
        Check(top(Kind::Label, L"Zone sensible") == 718 && top(Kind::Danger, L"Effacer toutes les annotations…") == 748 && note && note->top == 786 && note->padTop == 4, "B: « Zone sensible » 718, the clear row 748 (32), the reminder 4 under its 6 gap");
        const auto* sent = Find(slots, Kind::Nav, L"Ce qui est envoyé à l'agent");
        Check(sent && sent->lines == std::vector<std::wstring>{L"Capture, styles et espacements de", L"l'élément. Jamais son code HTML."}, "B: the description breaks as on the board");
        const auto* keep = Find(slots, Kind::Value, L"Garder les annotations terminées");
        Check(keep && keep->lines == std::vector<std::wstring>{L"Garder les annotations", L"terminées"} && keep->value == L"30 jours", "B: « Garder les annotations / terminées » · « 30 jours » (as on the board)");
        Check(Find(slots, Kind::Value, L"Agent") && Find(slots, Kind::Value, L"Agent")->value == L"Claude Code" && Find(slots, Kind::Value, L"Modèle")->value == L"Opus 5.5 · Moyen" && Find(slots, Kind::Value, L"Autorisations")->value == L"Demander",
              "nothing chosen: Claude Code, the agent's own model by its name (never « Modèle par défaut ») · Moyen, Demander");
        // Every label fits its box (no clipped text).
        using namespace SettingsUI::Layout; bool fit = true;
        for (auto& s : slots) {
            float right = 0, left = textLeft;
            if (s.kind == Kind::Value && s.tall) {
                const float v = dr.TextWidthForTest(s.value, 14), room = bWidth - bGap - v - bChevronGap - bChevron;
                for (auto& line : s.lines) if (dr.TextWidthForTest(line, 16) > room + .5f) { fit = false; std::printf("     title too wide: %s\n", Utf8(line).c_str()); }
                continue;
            }
            if (s.kind == Kind::Nav && s.tall) {
                if (dr.TextWidthForTest(s.text, 16) > bDescription) { fit = false; std::printf("     title too wide: %s\n", Utf8(s.text).c_str()); }
                for (auto& line : s.lines) if (dr.TextWidthForTest(line, 14) > bDescription + 2) { fit = false; std::printf("     line too wide: %s\n", Utf8(line).c_str()); }
                continue;
            }
            if (s.kind == Kind::Note && s.tall) { for (auto& line : s.lines) if (dr.TextWidthForTest(line, 14) > bWidth + 2) { fit = false; std::printf("     line too wide: %s\n", Utf8(line).c_str()); } continue; }
            if (s.kind == Kind::Danger) right = rowRight; else continue;
            const float w = dr.TextWidthForTest(s.text, 16);
            if (w > right - left) { fit = false; std::printf("     label too wide: %s (%.1f > %.1f)\n", Utf8(s.text).c_str(), w, right - left); }
        }
        Check(fit, "every label and description line fits its box");
    }
    {
        using namespace SettingsUI;
        const std::vector<int> want{Back, Close, OpensBase + 1, TutorialHit, NewSiteAgent, NewSiteModel, NewSitePermissions, RetentionHit, SentHit, AnnotationClear};
        Check(dr.FocusOrderForTest() == want, "Tab order: Retour, Fermer, the chosen card (Panneau), tutorial, agent, model, permissions, retention, what is sent, clear");
        bool walked = true; for (size_t i = 0; i < want.size(); ++i) { dr.KeyForTest(VK_TAB); walked = walked && dr.FocusForTest() == want[i]; }
        dr.KeyForTest(VK_TAB); walked = walked && dr.FocusForTest() == want[0];
        Check(walked, "Tab walks that order and wraps");
        dr.KeyForTest(VK_UP); Check(dr.FocusForTest() == want.back(), "Up walks back");
    }
    {   // UIA: names, roles, states, reading order.
        using Accessibility::Role; const auto nodes = dr.AccessibleNodesForTest();
        const auto* close = Node(nodes, SettingsUI::Close); const auto* back = Node(nodes, SettingsUI::Back);
        Check(close && close->role == Role::Button && close->name == L"Fermer les réglages" && close->accelerator == L"Échap" && back && back->name == L"Retour", "UIA: Retour, Fermer les réglages (Échap)");
        Check(NodeNamed(nodes, L"Annotations") && NodeNamed(nodes, L"Annotations")->role == Role::Group && NodeNamed(nodes, L"Annotations")->automationId == L"SettingsDrawer", "UIA: the drawer pane is named after the view");
        Check(!Node(nodes, SettingsUI::AgentBase) && !NodeNamed(nodes, L"Proposer de connecter un agent") && !NodeNamed(nodes, L"Afficher le lanceur d'annotations"), "UIA: no agent button, no toggle");
        {   const auto* list = NodeNamed(nodes, L"S'ouvre en"); const auto* c = Node(nodes, SettingsUI::OpensBase); const auto* p = Node(nodes, SettingsUI::OpensBase + 1);
            Check(list && list->role == Role::List && c && p && c->role == Role::ListItem && p->role == Role::ListItem && c->parent == list->key && p->parent == list->key && !c->selected && p->selected && c->position == 1 && p->position == 2 && p->count == 2 && c->name == L"Commentaire" && p->name == L"Panneau",
                  "UIA: « S'ouvre en » is a list of two items (Commentaire 1/2, Panneau 2/2 selected)"); }
        {   const auto* m = Node(nodes, SettingsUI::NewSiteModel); const auto* r = Node(nodes, SettingsUI::RetentionHit); const auto* t = Node(nodes, SettingsUI::TutorialHit);
            Check(m && m->name == L"Modèle" && m->status == L"Opus 5.5 · Moyen" && m->expand == 1 && r && r->name == L"Garder les annotations terminées" && r->status == L"30 jours" && r->help.empty() && t && t->name == L"Revoir le tutoriel", "UIA: value rows read « Modèle, Opus 5.5 · Moyen », « Garder les annotations terminées, 30 jours »; « Revoir le tutoriel »"); }
        const auto* clear = Node(nodes, SettingsUI::AnnotationClear); Check(clear && clear->enabled && clear->help == L"Effacer 3 annotations", "UIA: clear names the count");
        Check(NodeNamed(nodes, AS::ShortcutsNote()) != nullptr, "UIA: the shortcut reminder is readable");
        std::vector<long long> focusables; for (auto& n : nodes) if (n.focusable && n.role != Role::Text && n.role != Role::Group) focusables.push_back(n.key);
        std::vector<long long> order; for (int k : dr.FocusOrderForTest()) order.push_back(SettingsUI::Drawer::UiaKey(k));
        Check(focusables == order, "UIA reading order of the controls = the Tab order");
    }

    // ---- B: « S'ouvre en » — one source of truth with the chat's layout, both ways ---------------------
    {
        using namespace SettingsUI;
        Check(dr.LayoutForTest() == 1 && dr.OpensForTest(Motion::Now()) == 1, "never chosen: Panneau (the chat's default)");
        dr.FocusForTest(OpensBase + 1, true); dr.KeyForTest(VK_LEFT);
        Check(layoutSets == 1 && chatComment && dr.LayoutForTest() == 0 && dr.FocusForTest() == OpensBase, "← on the cards: Commentaire chosen, through the chat's own switch (setChatLayout)");
        Check(dr.OpensMovingForTest(Motion::Now()), "the border crosses over (120 ms)");
        dr.SettleForTest(); slots = dr.SlotsForTest();
        { const auto* cards = Find(slots, Kind::Cards, L"S'ouvre en"); Check(cards && cards->index == 0 && dr.OpensForTest(Motion::Now()) == 0, "the row shows Commentaire"); }
        { const auto order = dr.FocusOrderForTest(); Check(std::find(order.begin(), order.end(), OpensBase) != order.end() && std::find(order.begin(), order.end(), OpensBase + 1) == order.end(), "Tab now reaches Commentaire (the chosen card) only"); }
        shot(L"b-comment");
        dr.KeyForTest(VK_LEFT); Check(layoutSets == 1, "← on the first card: nothing more");
        // The band's switch (or Ctrl+Maj+D) changes the chat's layout: the row follows (the watch of src/annotation-mode.h).
        chatComment = false; dr.AnnotationSettingsChanged();
        Check(dr.LayoutForTest() == 1 && dr.FocusForTest() == OpensBase + 1 && layoutSets == 1, "band → Réglages: Panneau shown, the focus follows the choice, nothing written back");
        dr.SettleForTest(); { const auto nodes = dr.AccessibleNodesForTest(); const auto* p = Node(nodes, OpensBase + 1); Check(p && p->selected, "UIA: Panneau selected after the band's change"); }
        // A click on a card: the same path.
        dr.ActivateForTest(OpensBase, false); Check(layoutSets == 2 && chatComment && dr.LayoutForTest() == 0, "click on Commentaire: chosen");
        dr.ActivateForTest(OpensBase, false); Check(layoutSets == 2, "click on the chosen card: nothing more");
        dr.ActivateForTest(OpensBase + 1, true); Check(layoutSets == 3 && !chatComment, "Entrée on Panneau: chosen again");
        dr.SettleForTest();
        // Hover on the card not chosen, keyboard focus on the chosen one: captured for review.
        dr.HoverForTest(OpensBase); dr.FocusForTest(OpensBase + 1, true); Pump(300); shot(L"b-hover-focus"); dr.HoverForTest(0); dr.FocusForTest(0, false); Pump(300);
        const int hit = dr.HitForTest(20 + 72, 136 + 42 - 0.f), hit2 = dr.HitForTest(172 + 72, 228 + 8);
        Check(hit == OpensBase && hit2 == OpensBase + 1, "hit test: a whole card (preview and caption)");
    }
    // ---- B: « Revoir le tutoriel » -------------------------------------------------------------------
    dr.ActivateForTest(SettingsUI::TutorialHit, true);
    Check(tutorials == 1 && tutorialKeyboard, "« Revoir le tutoriel »: the tutorial's own entry (keyboard said)");
    // ---- B: « Pour un nouveau site » — starting values, the chat's own lists -------------------------------
    {
        using namespace SettingsUI;
        choice = 0; dr.ActivateForTest(NewSiteModel, false);
        bool alias = false; int sonnet = 0, high = 0, separators = 0; bool opusChecked = false, mediumChecked = false;
        for (const auto& it : menu) {
            if (it.separator) { ++separators; continue; }
            alias = alias || it.label.find(L"efault") != std::wstring::npos || it.label.find(L"défaut") != std::wstring::npos;
            if (it.label == L"Sonnet 5.5") sonnet = it.id; if (it.label == L"Élevé") high = it.id;
            if (it.label == L"Opus 5.5") opusChecked = it.checked; if (it.label == L"Moyen") mediumChecked = it.checked;
        }
        Check(!alias && sonnet > 0 && high > 0 && separators == 1 && opusChecked && mediumChecked && newSiteSets == 0, "« Modèle »: the agent's models, a separator, its efforts (Faible…Max), never « Default »; Opus 5.5 and Moyen checked; dismissed: nothing written");
        choice = sonnet; dr.ActivateForTest(NewSiteModel, false);
        Check(newSiteSets == 1 && newSite.model == "sonnet" && newSite.agent.empty() && Find(dr.SlotsForTest(), Kind::Value, L"Modèle")->value == L"Sonnet 5.5 · Moyen", "Sonnet 5.5 chosen: « Sonnet 5.5 · Moyen » (the board's value)");
        choice = high; dr.ActivateForTest(NewSiteModel, false);
        Check(newSiteSets == 2 && newSite.effort == "high" && Find(dr.SlotsForTest(), Kind::Value, L"Modèle")->value == L"Sonnet 5.5 · Élevé", "effort chosen in the same menu: « Sonnet 5.5 · Élevé »");
        choice = 0; dr.ActivateForTest(NewSitePermissions, true);
        std::vector<std::wstring> modes; for (const auto& it : menu) modes.push_back(it.label);
        Check(modes == std::vector<std::wstring>{L"Modifier seul", L"Automatique", L"Demander", L"Planifier"} && menu.size() == 4 && menu[2].checked && menu[1].description == L"Claude décide seul des autorisations." && menu[2].description == L"Propose chaque modification.",
              "« Autorisations »: the chat's four lines, in its order, with its words; Demander checked");
        choice = 2; dr.ActivateForTest(NewSitePermissions, true); Check(newSite.mode == "auto" && Find(dr.SlotsForTest(), Kind::Value, L"Autorisations")->value == L"Automatique", "Automatique chosen (stored as the line, « auto », for either agent)");
        choice = 0; dr.ActivateForTest(NewSiteAgent, false);
        Check(menu.size() == 2 && menu[0].label == L"Claude Code" && menu[0].checked && menu[1].label == L"Codex" && menu[1].description == L"Pas installé", "« Agent »: Claude Code (checked), Codex with its state");
        choice = 2; dr.ActivateForTest(NewSiteAgent, false);
        Check(newSite.agent == "codex" && newSite.model.empty() && newSite.effort == "high" && newSite.mode == "auto" && Find(dr.SlotsForTest(), Kind::Value, L"Agent")->value == L"Codex" && Find(dr.SlotsForTest(), Kind::Value, L"Modèle")->value == L"6.2 Sol · Élevé",
              "Codex chosen: its own default model (6.2 Sol), the effort kept when Codex has it, the mode line kept");
        shot(L"b-codex");
        newSite = {}; dr.AnnotationSettingsChanged(); dr.SettleForTest();
        Check(Find(dr.SlotsForTest(), Kind::Value, L"Modèle")->value == L"Opus 5.5 · Moyen", "the chat's values read back (watch): nothing chosen again");
    }
    // ---- B: « Garder les annotations terminées » -------------------------------------------------------
    {
        using namespace SettingsUI;
        choice = 0; dr.ActivateForTest(RetentionHit, false);
        Check(menu.size() == 3 && menu[0].label == L"7 jours" && menu[1].label == L"30 jours" && menu[1].checked && menu[2].label == L"90 jours", "retention: 7 / 30 / 90 jours, 30 checked (the saved value)");
        const std::size_t before = changes.size(); choice = 1; dr.ActivateForTest(RetentionHit, false);
        Check(st.annotationRetentionDays == 7 && changes.size() == before + 1 && changes.back() == BrowserSettings::Change::AnnotationRetention && Find(dr.SlotsForTest(), Kind::Value, L"Garder les annotations terminées")->value == L"7 jours", "7 jours chosen: saved (AnnotationRetention), shown");
        choice = 2; dr.ActivateForTest(RetentionHit, false); Check(st.annotationRetentionDays == 30, "back to 30 jours");
    }
    // ---- B: « Ce qui est envoyé » (read-only page) ----------------------------------------------------
    {
        using namespace SettingsUI;
        dr.ActivateForTest(SentHit, true); dr.SettleForTest();
        const auto ss = dr.SlotsForTest(); std::vector<std::wstring> lines; bool tall = true;
        for (const auto& s : ss) { if (s.kind != Kind::Note) continue; lines.push_back(s.text); tall = tall && s.tall; }
        Check(dr.CurrentViewForTest() == V::Sent && lines == std::vector<std::wstring>{L"Adresse et taille de la page", L"Balise, rôle et texte de l'élément", L"Fichier et ligne, ou composant React, si connus", L"Sélecteur CSS, taille et position", L"Espacements et styles calculés", L"Capture de l'élément (si l'agent accepte les images)", L"Le code HTML de l'élément n'est jamais envoyé."} && tall,
              "« Ce qui est envoyé »: the six things sent, then « Le code HTML de l'élément n'est jamais envoyé. »");
        bool alphas = true; for (const auto& s : ss) if (s.kind == Kind::Note) alphas = alphas && (s.text == L"Le code HTML de l'élément n'est jamais envoyé." ? s.alpha == .5f : s.alpha == .7f);
        Check(alphas && ss.front().top == 68, "list #B9B9B9 (70 %), the note #8B8B8B (50 %), from 68");
        const auto order = dr.FocusOrderForTest(); Check(order.size() >= 2 && order[0] == Back && order[1] == Close && std::find(order.begin(), order.end(), SentHit) == order.end() && std::count_if(order.begin(), order.end(), [](int h) { return h >= 800 && h < 900; }) == 0, "read-only: nothing to focus but Retour, Fermer and the footer");
        const auto nodes = dr.AccessibleNodesForTest(); Check(NodeNamed(nodes, L"Ce qui est envoyé") && NodeNamed(nodes, L"Ce qui est envoyé")->automationId == L"SettingsDrawer" && NodeNamed(nodes, L"Espacements et styles calculés"), "UIA: the page is named « Ce qui est envoyé », its lines readable");
        shot(L"b-sent");
        dr.KeyForTest(VK_ESCAPE); dr.SettleForTest();
        Check(dr.CurrentViewForTest() == V::Annotations && dr.FocusForTest() == SentHit, "Échap: back to Annotations, focus on « Ce qui est envoyé à l'agent »");
    }
    // ---- B: search ------------------------------------------------------------------------------------
    {
        bool tutorial = false, retention = false; for (const auto& r : SettingsUI::SearchSettings(L"tutoriel", true, true, true)) tutorial = tutorial || (r.entry->hit == SettingsUI::TutorialHit && std::wstring(r.entry->path) == L"Annotations › Mode Annotation");
        for (const auto& r : SettingsUI::SearchSettings(L"garder", true, true, true)) retention = retention || (r.entry->hit == SettingsUI::RetentionHit && std::wstring(r.entry->path) == L"Annotations › Historique");
        bool noChat = true; for (const auto& r : SettingsUI::SearchSettings(L"modele", true, true, false)) noChat = noChat && r.entry->hit != SettingsUI::NewSiteModel;
        bool chat = false; for (const auto& r : SettingsUI::SearchSettings(L"modele", true, true, true)) chat = chat || r.entry->hit == SettingsUI::NewSiteModel;
        Check(tutorial && retention && noChat && chat, "search: « tutoriel », « garder » found under their sections; the chat's rows only with the chat");
    }
    // ---- B: renders — two profile colours (every mark of the choice is the profile's), and English ----------------
    {
        const auto purpleFill = ProfileColor::AccentFill(300, .2f), purpleInk = ProfileColor::Ink(300, .2f);
        SetProfile(purpleFill, purpleInk); dr.Show(V::Annotations); shot(L"b-profile-violet");
        chatComment = true; dr.AnnotationSettingsChanged(); dr.SettleForTest(); shot(L"b-profile-violet-comment");
        chatComment = false; dr.AnnotationSettingsChanged(); dr.SettleForTest();
        SetProfile(TravailFill, TravailInk);
        dr.Hide(false, false); I18n::SetForProcess(I18n::Locale::En); dr.Show(V::Annotations); dr.SettleForTest();
        const auto es = dr.SlotsForTest(); std::vector<std::wstring> labels; for (auto& s : es) if (s.kind == Kind::Label) labels.push_back(s.text);
        Check(labels == std::vector<std::wstring>{L"Annotation mode", L"For a new site", L"History", L"Danger zone"} && Find(es, Kind::Cards, L"Opens in") && Find(es, Kind::Value, L"Model") && Find(es, Kind::Value, L"Model")->value == L"Opus 5.5 · Medium", "English: the section's words");
        shot(L"b-english");
        dr.Hide(false, false); I18n::SetForProcess(I18n::Locale::Fr); dr.Show(V::Annotations); dr.SettleForTest();
    }

    // ---- Clear all ---------------------------------------------------------------------------------
    dr.ActivateForTest(SettingsUI::AnnotationClear, true);
    Check(clears == 1 && clearAsked == 3, "« Effacer toutes les annotations… »: the host confirms 3");
    Check(confirmFocus == Modal::Dialog::ButtonHit(0), "confirmation: focus starts on Annuler");
    Check(confirmResult.button == Modal::CancelButton, "confirmation: Entrée does not erase (Annuler)");
    Check(confirmShot, "confirmation captured (96 and 144 dpi)");
    {
        const auto spec = SettingsUI::ClearAnnotationsSpec(3);
        Check(spec.title == L"Effacer les 3 annotations ?" && spec.buttons.size() == 2 && spec.buttons[1].label == L"Effacer 3 annotations" && spec.buttons[1].role == Modal::Role::Danger && spec.buttons[0].isCancel, "confirmation: « Effacer 3 annotations », destructive, Échap = Annuler");
    }
    count = 0; dr.AnnotationsChanged(); slots = dr.SlotsForTest();
    {
        const auto* clear = Find(slots, Kind::Danger, L"Effacer toutes les annotations…"); const auto order = dr.FocusOrderForTest();
        Check(clear && clear->disabled && std::find(order.begin(), order.end(), SettingsUI::AnnotationClear) == order.end(), "no annotation: clear disabled and out of the Tab order");
        dr.ActivateForTest(SettingsUI::AnnotationClear, true); Check(clears == 1, "no annotation: nothing asked");
        const auto nodes = dr.AccessibleNodesForTest(); const auto* n = Node(nodes, SettingsUI::AnnotationClear); Check(n && !n->enabled && n->help == L"Aucune annotation", "UIA: « Aucune annotation »");
    }
    // Keyboard focus ring on a button, for the capture.
    count = 3; dr.AnnotationsChanged(); dr.Show(V::Annotations);
    for (int guard = 0; guard < 40 && dr.FocusForTest() != SettingsUI::AnnotationClear; ++guard) dr.KeyForTest(VK_TAB);
    shot(L"focus-clear");
    // Escape / Retour pops back to the root with the focus on the row that opened the section.
    dr.KeyForTest(VK_ESCAPE); dr.SettleForTest();
    Check(dr.CurrentViewForTest() == V::Main && dr.FocusForTest() == SettingsUI::CatAnnotations, "Échap: back to Réglages, focus on « Annotations »");
    dr.Hide(false, false); dr.Dispose(); confirm.Dispose(); DestroyWindow(owner);
    RemoveTree(e.base);
    std::printf("\n%d checks, %d failures\n", checks, failures);
    CoUninitialize();
    return failures ? 1 : 0;
}
