// A page that keeps changing its title must not disturb the browser (performance audit of 22 Dec 2026, point 7).
// src/main.cpp's own window procedure, timers, painting and history, on a window of a Windows desktop of its own that is
// never displayed. Tabs carry no WebView2 controller (TabTitleChanged is what DocumentTitleChanged calls); every file goes
// to <out>. The parts that need src/history-save.h are compiled only when it exists (HISTORY_SAVE_GROUPED), so the
// others also run on a build without the fix, where they fail.
//  - drawing: only the changed tab's place is repainted, nothing when the text is the same or not shown (compact column,
//    fullscreen); the tooltip text, the screen readers' name and the window title follow at once; the same pixels as a
//    whole repaint, at 100 and 150 %, wide and narrow tabs, under the pointer, with sound (the browser has one theme, dark);
//  - history: changes close together are one write, not made by the title event itself; the last title is saved, also when
//    Windows ends the session, a profile leaves the screen or its window; a private window writes nothing;
//  - clearing (all, or a period) while a write waits or is under way: nothing cleared comes back;
//  - another window's pages are kept, and a visit saved during a write is counted once.
// Usage: title_changes_test.exe <repo root> <out folder> [animations]
#ifndef BROWSER_MAIN_HOST_TESTS   // tests/main-host/main_host_tests.cpp includes src/main.cpp once for several tests
#include "../../src/main.cpp"
#endif
#include <cstdio>
#include <fstream>
#include <functional>
#include <thread>

static int titleFailures = 0, titleChecks = 0;
static void TitleExpect(bool ok, const std::string& what) { ++titleChecks; std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str()); if (!ok) ++titleFailures; }
static int titleWrites = 0; static ProfileStore::Stamp titleSeen;   // how many times the history file was replaced (its id changes)
static void TitleLook() { const auto s = ProfileStore::StampOf(HistoryFile()); if (s != titleSeen) { titleSeen = s; ++titleWrites; } }
static void TitleCountFrom() { titleSeen = ProfileStore::StampOf(HistoryFile()); titleWrites = 0; }
static void TitlePump(int ms) {
    const ULONGLONG end = GetTickCount64() + ms; MSG m;
    do { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } TitleLook(); Sleep(2); } while (GetTickCount64() < end);
}
static std::shared_ptr<Tab> TitleTab(const std::wstring& name) { auto t = std::make_shared<Tab>(); t->title = name; t->home = false; t->uri = L"https://" + name + L".test/"; t->revealed = true; return t; }
static std::string TitleRead(const std::wstring& file) { std::string s; ProfileStore::ReadAll(file, s); return s; }
static bool TitleOnDisk(const char* text) { return TitleRead(HistoryFile()).find(text) != std::string::npos; }
static size_t TitleLines() { return ProfileStore::RecordLines(TitleRead(HistoryFile())); }
[[maybe_unused]] static AddressBar::History TitleParse() { std::istringstream in(TitleRead(HistoryFile())); return AddressBar::History::Read(in); }
[[maybe_unused]] static int TitleVisits(const std::wstring& url) { const auto h = TitleParse(); for (const auto& v : h.Items()) if (v.url == url) return v.visits; return 0; }
static void TitleSettle() { TitlePump(700); InvalidateRect(window, nullptr, FALSE); UpdateWindow(window); ValidateRect(window, nullptr); }
static RECT TitleDirty() { RECT r{}; if (!GetUpdateRect(window, &r, FALSE)) SetRectEmpty(&r); return r; }
static const NativeChrome::Region* TitleRegion(int tab) { for (auto& r : chrome.regions) if (r.id == NativeChrome::TabBase + tab) return &r; return nullptr; }
// Every pixel of the client as the window last drew it. A desktop that is never displayed gives no picture of a window
// (blank), and PrintWindow makes it draw again, which would hide a missing repaint: so the window's own painting (WM_PAINT,
// its update region, its clip) goes to a bitmap that keeps what it is not told to draw again, as the window's surface does.
template <class Tag, typename Tag::Type Member> struct TitleOpen { friend typename Tag::Type TitleMember(Tag) { return Member; } };   // three private members of Chrome
struct TitleTarget { using Type = ID2D1RenderTarget* NativeChrome::Chrome::*; friend Type TitleMember(TitleTarget); }; template struct TitleOpen<TitleTarget, &NativeChrome::Chrome::target>;
struct TitleBrush { using Type = ID2D1SolidColorBrush* NativeChrome::Chrome::*; friend Type TitleMember(TitleBrush); }; template struct TitleOpen<TitleBrush, &NativeChrome::Chrome::brush>;
struct TitleFactory { using Type = ID2D1Factory* NativeChrome::Chrome::*; friend Type TitleMember(TitleFactory); }; template struct TitleOpen<TitleFactory, &NativeChrome::Chrome::factory>;
static IWICBitmap* titleBits = nullptr;
static bool TitleOnBitmap() {
    static IWICImagingFactory* wic = nullptr; if (!wic && FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) return false;
    chrome.RecreateTarget();   // a new window target and brush, nothing cached for the old one; the window target stays alive for Resize
    RECT c; GetClientRect(window, &c); const float dpi = static_cast<float>(GetDpiForWindow(window)); ID2D1RenderTarget* t = nullptr; ID2D1SolidColorBrush* b = nullptr; if (titleBits) titleBits->Release();
    titleBits = nullptr; if (FAILED(wic->CreateBitmap(c.right, c.bottom, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &titleBits))) return false;
    const auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), dpi, dpi);
    if (FAILED((chrome.*TitleMember(TitleFactory{}))->CreateWicBitmapRenderTarget(titleBits, props, &t))) return false;
    t->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE); if (FAILED(t->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1), &b))) return false;
    (chrome.*TitleMember(TitleBrush{}))->Release(); chrome.*TitleMember(TitleBrush{}) = b; chrome.*TitleMember(TitleTarget{}) = t; InvalidateRect(window, nullptr, FALSE); UpdateWindow(window); return true;
}
static std::vector<UINT32> TitlePixels() {
    RECT c; GetClientRect(window, &c); UINT w = 0, h = 0; if (!titleBits || FAILED(titleBits->GetSize(&w, &h)) || w != static_cast<UINT>(c.right) || h != static_cast<UINT>(c.bottom)) return {};
    std::vector<UINT32> out(static_cast<size_t>(w) * h); if (FAILED(titleBits->CopyPixels(nullptr, w * 4, w * h * 4, reinterpret_cast<BYTE*>(out.data())))) return {};
    for (auto& v : out) v &= 0xFFFFFF;
    return out;
}
static bool TitleBlank(const std::vector<UINT32>& p) { return p.empty() || std::all_of(p.begin(), p.end(), [&](UINT32 v) { return v == p[0]; }); }
// The changed tab's place only: inside its region (2 px around for the rounding), and it covers the title.
static bool TitleOnlyTab(int tab) {
    const auto* r = TitleRegion(tab); if (!r) return false;
    RECT place = ChromePx(r->rect), dirty = TitleDirty(); InflateRect(&place, S(1) + 1, S(1) + 1);
    const bool only = !IsRectEmpty(&dirty) && dirty.left >= place.left && dirty.top >= place.top && dirty.right <= place.right && dirty.bottom <= place.bottom && dirty.right - dirty.left >= S(40);
    if (!only) std::printf("     tab %d at %ld,%ld-%ld,%ld, repainted %ld,%ld-%ld,%ld; column mode %d, open over the page %d, hidden %d, window %.0f DIP\n", tab, place.left, place.top, place.right, place.bottom, dirty.left, dirty.top, dirty.right, dirty.bottom,
        chrome.sidebar ? static_cast<int>(chrome.side.mode) : -1, chrome.sidebarOverlay, chrome.sideHidden, chrome.ClientWidth());
    return only;
}
// The first title Windows stores after the window's frame changed (created, resized) makes it repaint its caption's place,
// once: at most the strip along the top, whatever the browser does. Taken alone here, so the checks below see our own part.
static void TitleFrame(const std::string& when) {
    static int n = 0; TitleSettle(); NativeUI::SetTextIfChanged(window, L"Cadre " + std::to_wstring(++n)); const RECT first = TitleDirty(); ValidateRect(window, nullptr);
    NativeUI::SetTextIfChanged(window, L"Cadre " + std::to_wstring(++n)); const RECT second = TitleDirty(); ValidateRect(window, nullptr);
    std::printf("     the window's title alone, %s: Windows repaints %ld,%ld-%ld,%ld the first time, %ld,%ld-%ld,%ld the next\n", when.c_str(), first.left, first.top, first.right, first.bottom, second.left, second.top, second.right, second.bottom);
    TitleExpect(first.bottom <= S(42) && IsRectEmpty(&second), "the window's title alone, " + when + ": the top strip at most, then nothing");
}
static void TitleWhole() { InvalidateRect(window, nullptr, FALSE); UpdateWindow(window); }
// The picture is the window's last drawing: taking it draws nothing, and a title whose repaint is thrown away is NOT in it.
static bool TitleHonest() {
    TitleSettle(); const int paints = chromePaints; const auto before = TitlePixels(), again = TitlePixels(); const bool still = chromePaints == paints;
    TabTitleChanged(pages[2], pages[2]->title == L"Témoin" ? L"Autre témoin" : L"Témoin"); ValidateRect(window, nullptr); const auto stale = TitlePixels(); const bool quiet = chromePaints == paints;
    TitleWhole(); const auto fresh = TitlePixels();
    std::printf("     picture: blank %d, draws by itself %d, repeats %d, shows the missing repaint %d\n", TitleBlank(before), !still || !quiet, before == again, stale == before && fresh != stale);
    return !TitleBlank(before) && still && quiet && before == again && stale == before && fresh != stale;
}
// After `change`, the window as it painted itself against the same after a whole repaint. `shown`: the picture must also
// have changed (else the check would prove nothing). `except`: an icon that animates on its own.
static void TitleSame(const std::string& what, bool shown, const std::function<void()>& change, int wait = 0, const RECT* except = nullptr) {
    TitleSettle(); const auto before = TitlePixels(); change(); if (wait) TitlePump(wait); UpdateWindow(window); const auto part = TitlePixels(); TitleWhole(); const auto whole = TitlePixels();
    RECT c; GetClientRect(window, &c); size_t differ = 0, moved = 0; const bool sizes = !whole.empty() && part.size() == whole.size() && before.size() == whole.size();
    for (size_t i = 0; sizes && i < whole.size(); ++i) { const POINT p{static_cast<LONG>(i % c.right), static_cast<LONG>(i / c.right)}; if (except && PtInRect(except, p)) continue; differ += part[i] != whole[i]; moved += before[i] != whole[i]; }
    TitleExpect(sizes && !TitleBlank(whole) && differ == 0 && (!shown || moved > 0), what + ": the same pixels as a whole repaint (" + std::to_string(differ) + " differ, " + std::to_string(moved) + " changed)");
}
static const wchar_t* const TitleLong = L"Un titre bien trop long pour sa place, avec 😀 et des accents éèà, qui doit se fondre à la fin sans points de suspension";
static void TitleMatrix(const std::string& where, bool shown) {
    for (const int tab : {2, 1}) { const std::string who = where + (tab == 1 ? ", the tab on screen" : ", another tab");
        TabTitleChanged(pages[tab], L"Départ");
        TitleSame(who + ", a longer title", shown, [&] { TabTitleChanged(pages[tab], TitleLong); });
        TitleSame(who + ", a shorter title", shown, [&] { TabTitleChanged(pages[tab], L"Court"); });
        TitleSame(who + ", an empty title", false, [&] { TabTitleChanged(pages[tab], L""); });
        UpdateInteraction(NativeChrome::TabBase + tab, 0);
        TitleSame(who + ", under the pointer", shown, [&] { TabTitleChanged(pages[tab], TitleLong); });
        UpdateInteraction(0, 0);
        TitleSame(who + ", while its hover comes in", shown, [&] { UpdateInteraction(NativeChrome::TabBase + tab, 0); TitlePump(40); TabTitleChanged(pages[tab], L"Survol"); }, 900);
        UpdateInteraction(0, 0); }
    auto& audio = pages[2]->audio; audio.SiteChanged(L"gamma.test", NativeChrome::Motion::Now()); audio.SetAudible(true, NativeChrome::Motion::Now()); RefreshAudio(); TitleSettle();
    TitleExpect(chrome.audioShown, where + ": the sound button is there");
    RECT icon = ChromePx(chrome.AudioIconDirty()); InflateRect(&icon, 2, 2);   // its meter moves on its own when animations are on
    TitleSame(where + ", a tab that plays sound", shown, [&] { TabTitleChanged(pages[2], L"Lecture en cours"); }, 0, motion.ReducedMotion() ? nullptr : &icon);
    audio.SetAudible(false, NativeChrome::Motion::Now()); audio.heard = false; RefreshAudio(); TitleSettle();
}
// Tabs at the top, more and more of them: the narrowest that still show a title, then icons only.
static void TitleNarrow(const std::string& where) {
    const auto kept = pages; auto add = [] { pages.push_back(TitleTab(L"etroit-" + std::to_wstring(pages.size()))); Layout(); };
    while (chrome.strip.Titled() && pages.size() < 120) add();
    TitleExpect(!chrome.strip.Titled() && pages.size() > kept.size() + 1, where + ": " + std::to_string(pages.size()) + " tabs, icons only");
    pages.pop_back(); Layout(); TitleExpect(chrome.strip.Titled(), "  … one less: titles are back"); TitleMatrix(where + ", narrow tabs", false);
    add(); TitleMatrix(where + ", icons only", false);
    pages = kept; Layout(); TitleSettle();
}
// As large as the scale asks, whatever the screen (a small one would fold the side column to its icons).
static LRESULT CALLBACK TitleWndProc(HWND h, UINT m, WPARAM w, LPARAM l) { const LRESULT r = WndProc(h, m, w, l); if (m == WM_GETMINMAXINFO) reinterpret_cast<MINMAXINFO*>(l)->ptMaxTrackSize = {4000, 4000}; return r; }
// The display's scale: this process's own GetDpiForWindow import answers titleDpi (no display setting is touched).
static UINT titleDpi = 0; static decltype(&::GetDpiForWindow) titleRealDpi = nullptr;
static UINT WINAPI TitleDpiAnswer(HWND h) { return titleDpi ? titleDpi : titleRealDpi(h); }
static bool TitleScale(UINT dpi) {
    if (!titleRealDpi) {
        titleRealDpi = GetDpiForWindow; auto* image = reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr)); const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(image + reinterpret_cast<const IMAGE_DOS_HEADER*>(image)->e_lfanew);
        const DWORD at = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
        for (auto* d = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(image + at); at && d->Name; ++d) {
            if (!d->OriginalFirstThunk) continue;
            auto* name = reinterpret_cast<const IMAGE_THUNK_DATA*>(image + d->OriginalFirstThunk); auto* slot = reinterpret_cast<IMAGE_THUNK_DATA*>(image + d->FirstThunk);
            for (; name->u1.AddressOfData; ++name, ++slot) {
                if (IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal) || strcmp(reinterpret_cast<const char*>(image + name->u1.AddressOfData + 2), "GetDpiForWindow")) continue;
                DWORD was = 0; if (!VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &was)) return false;
                slot->u1.Function = reinterpret_cast<ULONG_PTR>(&TitleDpiAnswer); VirtualProtect(slot, sizeof(*slot), was, &was);
            }
        }
    }
    titleDpi = dpi; RECT r{100, 100, 100 + 1180 * static_cast<LONG>(dpi) / 96, 100 + 740 * static_cast<LONG>(dpi) / 96}; SendMessageW(window, WM_DPICHANGED, MAKEWPARAM(dpi, dpi), reinterpret_cast<LPARAM>(&r)); TitleSettle(); RECT c; GetClientRect(window, &c); return std::abs(c.right * 96 / static_cast<LONG>(dpi) - 1180) < 20 && GetDpiForWindow(window) == dpi && S(100) == static_cast<int>(dpi * 100 / 96);
}
static void TitleDraws(const std::string& where, bool shown) {
    TitleSettle(); TabTitleChanged(pages[2], L"(1) Messages");
    if (shown) TitleExpect(TitleOnlyTab(2), where + ": another tab's title: only its place is repainted");
    else { const RECT r = TitleDirty(); TitleExpect(IsRectEmpty(&r), where + ": no title is shown: nothing is repainted"); }
    { const auto* r = TitleRegion(2); TitleExpect(r && r->tip && std::wstring(r->tip) == L"(1) Messages", where + ": its tooltip text follows at once, before any paint"); }
    { const auto nodes = AccessibleNodes(); TitleExpect(std::any_of(nodes.begin(), nodes.end(), [](const Accessibility::Node& n) { return n.name.find(L"(1) Messages") != std::wstring::npos; }), where + ": screen readers read the new title at once"); }
    UpdateWindow(window); ValidateRect(window, nullptr); TabTitleChanged(pages[2], L"(1) Messages");
    { const RECT r = TitleDirty(); TitleExpect(IsRectEmpty(&r), where + ": the same title again: nothing is repainted"); }
    TitleSettle(); TabTitleChanged(pages[1], L"Onglet affiché 2"); wchar_t text[256]{}; GetWindowTextW(window, text, 256);
    TitleExpect(std::wstring(text).find(L"Onglet affiché 2") != std::wstring::npos, where + ": the tab on screen: the window title (taskbar) follows at once");
    if (shown) TitleExpect(TitleOnlyTab(1), where + ": the tab on screen: only its place is repainted");
    TitleMatrix(where, shown);
}

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 3) { std::fputs("usage: title_changes_test <repo root> <out folder> [animations]\n", stderr); return 2; }
    base = argv[1]; const std::wstring out = argv[2]; const bool animations = argc > 3; std::filesystem::create_directories(out);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HDESK desk = CreateDesktopW((L"BrowserTitleChanges" + std::to_wstring(GetCurrentProcessId())).c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk || !SetThreadDesktop(desk)) { std::fprintf(stderr, "FAIL: own desktop (%lu)\n", GetLastError()); return 1; }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); instance = GetModuleHandleW(nullptr); I18n::SetForProcess(I18n::Locale::Fr);
    dataDir = out + L"\\data"; std::filesystem::remove_all(dataDir); std::filesystem::create_directories(dataDir); logFile = out + L"\\title-changes.log"; std::filesystem::remove(logFile);
    sessionFile = dataDir + L"\\session"; downloadsFile = dataDir + L"\\downloads";
    for (auto name : NativeChrome::FontFiles) AddFontResourceExW((base + L"\\assets\\fonts\\" + name).c_str(), FR_PRIVATE, nullptr);
    paper = CreateSolidBrush(BG);
    WNDCLASSW wc{}; wc.lpfnWndProc = TitleWndProc; wc.hInstance = instance; wc.lpszClassName = L"TitleChangesTest"; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); RegisterClassW(&wc);
    CreateWindowW(wc.lpszClassName, L"browser", WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_CLIPCHILDREN, 100, 100, 1180, 740, nullptr, nullptr, instance, nullptr);
    if (!window) { std::fputs("FAIL: window\n", stderr); return 1; }
    if (FAILED(chrome.Init(window, base))) { std::fputs("FAIL: chrome\n", stderr); return 1; }
    if (tooltip) { DestroyWindow(tooltip); tooltip = nullptr; }   // as in the browser: its own tooltip replaced the classic one
    motion.SetReducedMotion(!animations); chrome.SetMotion(&motion); UpdateFont();
    pages = {TitleTab(L"alpha"), TitleTab(L"beta"), TitleTab(L"gamma")}; current = 1;
    const std::int64_t now = NativeChrome::DownloadsUI::UnixNowMs(), old = now - 90 * 86400000LL;
    for (int i = 0; i < 900; ++i) history.Record(L"https://site" + std::to_wstring(i % 180) + L".example/page-" + std::to_wstring(i), L"Page " + std::to_wstring(i), old - i);
    for (auto& t : pages) history.Record(t->uri, t->title, now);
    SaveHistory(); const size_t entries = TitleLines(); TitleExpect(entries == 903, "the history file holds " + std::to_string(entries) + " pages");

    // ---- Drawing -----------------------------------------------------------------------------------------------------
    settings.tabsPosition = BrowserSettings::TabsPosition::Top; ApplyLayout(); ShowWindow(window, SW_SHOWNORMAL); ShowWindow(window, SW_SHOW);   // the first call obeys the launcher (a hidden start would hide it)
    Layout(); TitlePump(1200); TitleExpect(IsWindowVisible(window), "the window is shown on its own desktop (a hidden one never paints)");
    // First on the window's own surface, as in the browser (the pictures below come from a bitmap in its place).
    TitleFrame("shown");
    for (int turn = 1; turn <= 3; ++turn) for (const int tab : {2, 1}) { TitleSettle(); TabTitleChanged(pages[tab], L"Surface " + std::to_wstring(turn)); TitleExpect(TitleOnlyTab(tab), "the window's own surface, turn " + std::to_string(turn) + (tab == 1 ? ", the tab on screen" : ", another tab") + ": only its place is repainted"); }
    for (const UINT dpi : {96u, 144u}) { const std::string scale = " at " + std::to_string(dpi * 100 / 96) + " %";
        TitleExpect(TitleScale(dpi), "the window works" + scale);
        TitleExpect(TitleOnBitmap() && TitleHonest(), "a picture of the window that draws nothing and shows a missing repaint" + scale);
        TitleFrame("tabs at the top" + scale); TitleDraws("tabs at the top" + scale, true); TitleNarrow("tabs at the top" + scale);
        settings.tabsPosition = BrowserSettings::TabsPosition::Side; ApplyLayout(); Layout(); TitlePump(1200); TitleExpect(chrome.side.mode == NativeChrome::Sidebar::Mode::Complete, "the column shows its titles" + scale); TitleDraws("side column" + scale, true);
        settings.tabsPosition = BrowserSettings::TabsPosition::Compact; ApplyLayout(); Layout(); TitlePump(1500); TitleExpect(chrome.side.mode == NativeChrome::Sidebar::Mode::Compact, "the column folds to its icons" + scale); TitleDraws("folded column" + scale, false);
        settings.tabsPosition = BrowserSettings::TabsPosition::Top; ApplyLayout(); Layout(); TitlePump(1200); }
    TitleScale(96); TitleOnBitmap();

    // ---- History: grouped --------------------------------------------------------------------------------------------
    TitlePump(4500); TitleCountFrom(); bool inEvent = false;
    for (int i = 1; i <= 10; ++i) { TabTitleChanged(pages[2], L"Compteur " + std::to_wstring(i)); inEvent = inEvent || ProfileStore::StampOf(HistoryFile()) != titleSeen; TitlePump(200); }
    TitlePump(4500);
    TitleExpect(!inEvent, "the title event itself writes nothing");
    TitleExpect(titleWrites == 1, "ten changes in two seconds: one write (" + std::to_string(titleWrites) + ")");
    TitleExpect(TitleOnDisk("\tCompteur 10\n") && TitleLines() == entries, "  … the last title, and every page still there");
    TitleCountFrom(); for (int i = 1; i <= 24; ++i) { TabTitleChanged(pages[2], L"Sans fin " + std::to_wstring(i)); TitlePump(500); }
    TitleExpect(titleWrites >= 2 && titleWrites <= 5, "changes that never stop, 12 s: still saved every few seconds (" + std::to_string(titleWrites) + " writes)");
    TitlePump(4500); TitleExpect(TitleOnDisk("\tSans fin 24\n"), "  … and the last one afterwards");
    TabTitleChanged(pages[0], L"Fin de session Windows"); SendMessageW(window, WM_ENDSESSION, TRUE, 0);
    TitleExpect(TitleOnDisk("\tFin de session Windows\n"), "Windows ends the session: saved at once");
    { const std::string before = TitleRead(HistoryFile()); privateWindow = true; TabTitleChanged(pages[0], L"Secret"); TitlePump(4000); SendMessageW(window, WM_ENDSESSION, TRUE, 0); privateWindow = false;
      TitleExpect(TitleRead(HistoryFile()) == before, "a private window writes nothing"); history.SetTitle(pages[0]->uri, L"alpha"); SaveHistory(); }
#ifdef HISTORY_SAVE_GROUPED
    // Holds the background write where it may no longer be given up: the profile's lock taken, nothing written yet.
    std::atomic<bool> hold{false}, held{false};
    historyWriteHeldForTest = [&] { if (!hold.load()) return; held = true; while (hold.load()) Sleep(2); };
    auto startHeld = [&] { hold = true; held = false; HistorySaveTick(); for (int i = 0; i < 1000 && !held.load(); ++i) Sleep(2); return held.load(); };
    auto releaseSoon = [&] { return std::thread([&] { Sleep(150); hold = false; }); };
    // ---- Another window of the profile, a visit during a write ----------------------------------------------------------
    { TabTitleChanged(pages[2], L"Deux fenêtres");
      auto theirs = TitleParse(), theirBase = theirs; theirs.Record(L"https://autre-fenetre.test/", L"Autre", now); theirs.Record(pages[1]->uri, L"", now); const int visits = TitleVisits(pages[1]->uri);
      HistoryCommit(dataDir, HistoryFile(), theirBase, theirs, 5000); TitlePump(4500);
      TitleExpect(TitleOnDisk("autre-fenetre.test") && TitleOnDisk("\tDeux fenêtres\n") && TitleVisits(pages[1]->uri) == visits + 1 && TitleLines() == entries + 1, "another window saved meanwhile: its page and visit, and this title, are all kept"); }
    { TabTitleChanged(pages[2], L"Pendant"); const int visits = TitleVisits(pages[2]->uri); const bool under = startHeld(); auto release = releaseSoon();
      history.Record(pages[2]->uri, L"Pendant la visite", NativeChrome::DownloadsUI::UnixNowMs()); SaveHistory(); release.join(); TitlePump(300);
      TitleExpect(under && TitleVisits(pages[2]->uri) == visits + 1 && TitleOnDisk("\tPendant la visite\n"), "a visit saved while the write is under way: counted once, its title is the last");
      SaveHistory(); TitleExpect(TitleVisits(pages[2]->uri) == visits + 1, "  … and still once after the next save"); }
    { TabTitleChanged(pages[2], L"Avant"); const bool under = startHeld(); TabTitleChanged(pages[2], L"Après"); hold = false; TitlePump(4500);
      TitleExpect(under && TitleOnDisk("\tAprès\n") && history == historyBase, "a title changed while the write is under way is saved by the next one"); }
    { // The lock held by another window: the browser does not wait, the title is saved once it is free.
      TabTitleChanged(pages[2], L"Occupé"); std::atomic<bool> taken{false}, leave{false}; std::thread other([&] { ProfileStore::Lock l(dataDir); taken = l.Held(); while (!leave.load()) Sleep(2); });
      while (!taken.load()) Sleep(1); const auto a = std::chrono::steady_clock::now(); HistorySaveTick(); const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
      TitlePump(300); const bool waited = !TitleOnDisk("\tOccupé\n"); leave = true; other.join(); TitlePump(600);
      TitleExpect(waited && ms < 200 && TitleOnDisk("\tOccupé\n"), "the profile busy in another window: the interface does not wait (" + std::to_string((int)ms) + " ms), the title is saved after"); }
    // ---- A write that fails or finds the profile busy: kept, and saved by the close --------------------------------------
    { TabTitleChanged(pages[2], L"Échec puis fermeture"); HANDLE f = CreateFileW(HistoryFile().c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr); HistorySaveTick(); TitlePump(2500);
      const bool failed = f != INVALID_HANDLE_VALUE && historyWrite.pending && !historyWrite.job && !historySaveArmed; if (f != INVALID_HANDLE_VALUE) CloseHandle(f); const bool absent = !TitleOnDisk("\tÉchec puis fermeture\n");
      HistoryFlush(); TitleExpect(failed && absent && TitleOnDisk("\tÉchec puis fermeture\n") && !historyWrite.pending, "the write failed (file held by another program): the title waits, the close saves it"); }
    { TabTitleChanged(pages[2], L"Occupé puis fin"); std::atomic<bool> taken{false}, leave{false}; std::thread other([&] { ProfileStore::Lock l(dataDir); taken = l.Held(); while (!leave.load()) Sleep(2); }); while (!taken.load()) Sleep(1);
      HistorySaveTick(); TitlePump(6000); const bool busy = historyWrite.pending && !historyWrite.job && !historySaveArmed;
      const ULONGLONG from = GetTickCount64(); SendMessageW(window, WM_ENDSESSION, TRUE, 0); const ULONGLONG ms = GetTickCount64() - from; const bool absent = !TitleOnDisk("\tOccupé puis fin\n");
      leave = true; other.join(); SendMessageW(window, WM_ENDSESSION, TRUE, 0);
      TitleExpect(busy && absent && TitleOnDisk("\tOccupé puis fin\n"), "the profile busy for over 5 s: the title waits, the end of the session saves it once it is free");
      TitleExpect(ms < 3000, "  … Windows ending the session with the profile still busy waits about 2 s, not 5 (" + std::to_string(ms) + " ms)"); }
    // ---- Clearing -------------------------------------------------------------------------------------------------------
    auto visit = [&] { for (auto& t : pages) history.Record(t->uri, L"Visite", NativeChrome::DownloadsUI::UnixNowMs()); SaveHistory(); };
    { visit(); TabTitleChanged(pages[2], L"À effacer"); ClearLocalTracesSelected({true, false, false, false, false}, NativeChrome::DownloadsUI::UnixNowMs() - 3600000); TabTitleChanged(pages[2], L"Encore"); TitlePump(4500);
      TitleExpect(!TitleOnDisk("gamma.test") && TitleOnDisk("site1.example"), "the last hour cleared while a write waits: nothing comes back, older pages stay"); }
    { visit(); TabTitleChanged(pages[2], L"À effacer"); const bool under = startHeld(); auto release = releaseSoon();
      ClearLocalTracesSelected({true, false, false, false, false}, NativeChrome::DownloadsUI::UnixNowMs() - 3600000); release.join(); TitlePump(4500);
      TitleExpect(under && !TitleOnDisk("gamma.test") && TitleOnDisk("site1.example"), "  … and while a write is under way"); }
    { visit(); TabTitleChanged(pages[2], L"À effacer"); ClearLocalTraces(); TabTitleChanged(pages[2], L"Encore"); TitlePump(4500);
      TitleExpect(TitleLines() == 0 && history.Items().empty(), "everything cleared while a write waits: nothing comes back"); }
    { visit(); TabTitleChanged(pages[2], L"À effacer"); const bool under = startHeld(); auto release = releaseSoon(); ClearLocalTraces(); release.join(); TitlePump(4500); SaveHistory();
      TitleExpect(under && TitleLines() == 0 && history.Items().empty(), "  … and while a write is under way"); }
    { // Given up before it began: the lock is elsewhere while the data is cleared.
      visit(); TabTitleChanged(pages[2], L"À effacer"); std::atomic<bool> taken{false}; std::thread other([&] { ProfileStore::Lock l(dataDir); taken = l.Held(); Sleep(400); }); while (!taken.load()) Sleep(1);
      HistorySaveTick(); ClearLocalTraces(); other.join(); TitlePump(4500); TitleExpect(TitleLines() == 0, "  … and while a write waits for the profile"); }
    { // Another window keeps the profile busy all along: the file stays whole, and what this window knew goes at the next save.
      visit(); const std::string before = TitleRead(HistoryFile()); const size_t known = history.Items().size(); TabTitleChanged(pages[2], L"À effacer"); std::atomic<bool> taken{false}, leave{false};
      std::thread other([&] { ProfileStore::Lock l(dataDir); taken = l.Held(); while (!leave.load()) Sleep(2); }); while (!taken.load()) Sleep(1);
      ClearLocalTracesSelected({true, false, false, false, false}, NativeChrome::DownloadsUI::UnixNowMs() - 3600000);
      TitleExpect(TitleRead(HistoryFile()) == before && history.Items().size() == known, "the last hour cleared, the profile busy: refused, nothing half done");
      ClearLocalTraces(); const bool whole = TitleRead(HistoryFile()) == before, empty = history.Items().empty(); leave = true; other.join();
      TitleExpect(!before.empty() && whole && empty, "everything cleared, the profile busy: empty here, the file untouched");
      HistoryFlush(); TitleExpect(TitleLines() == 0 && history.Items().empty(), "  … and the close erases it from the file"); }
    // ---- The largest history: 1,000 pages (its limit), long addresses and titles --------------------------------------------
    { const std::wstring url(3900, L'u'), title(1500, L't');
      for (int i = 0; i < 999; ++i) history.Record(L"https://grand" + std::to_wstring(i % 200) + L".example/" + std::to_wstring(i) + L"/" + url, title + std::to_wstring(i), now - i);
      history.Record(pages[2]->uri, L"Grand", now); SaveHistory(); TitlePump(4500);
      auto clock = [](const std::function<void()>& f) { const auto a = std::chrono::steady_clock::now(); f(); return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count(); };
      auto done = [] { auto job = historyWrite.job; for (int i = 0; job && i < 5000; ++i) { { std::lock_guard<std::mutex> guard(job->m); if (job->done) return true; } Sleep(2); } return false; };
      std::vector<double> whole, event, start, take, merge; bool ran = history.Items().size() == 1000; int n = 0;
      for (int i = 0; i < 9; ++i) {
          history.SetTitle(pages[2]->uri, L"Seul " + std::to_wstring(++n)); whole.push_back(clock([] { SaveHistory(); }));   // what every title change cost before
          event.push_back(clock([&] { TabTitleChanged(pages[2], L"Groupé " + std::to_wstring(++n)); })); start.push_back(clock([] { HistorySaveTick(); })); ran = done() && ran; take.push_back(clock([] { HistoryWritten(); }));
          TabTitleChanged(pages[2], L"Groupé " + std::to_wstring(++n)); HistorySaveTick(); ran = done() && ran; TabTitleChanged(pages[2], L"Pendant " + std::to_wstring(++n)); merge.push_back(clock([] { HistoryWritten(); })); SaveHistory(); }
      auto show = [](const char* what, std::vector<double> v) { std::sort(v.begin(), v.end()); std::printf("     %-34s median %.1f ms, longest %.1f ms\n", what, v[v.size() / 2], v.back()); return v[v.size() / 2]; };
      std::printf("     file of %zu bytes\n", TitleRead(HistoryFile()).size());
      const double before = show("saved at once (before)", whole); show("the title event", event); const double a = show("the write starts", start), b = show("its result comes back", take), c = show("  … a title changed meanwhile", merge);
      TitleExpect(ran && std::max({a, b, c}) < before, "the largest history: no part left on the interface thread is as long as the save it replaces"); ClearLocalTraces(); TitlePump(500); }
    // ---- Profiles in one window ------------------------------------------------------------------------------------------
    { visit(); ShowWindow(window, SW_HIDE); StartWorkspaces(); auto* first = activeWorkspace; const std::wstring firstFile = HistoryFile(), secondDir = out + L"\\data2"; std::filesystem::remove_all(secondDir); std::filesystem::create_directories(secondDir);
      auto tab = pages[2]; TabTitleChanged(tab, L"Profil quitté");
      { auto w = std::make_unique<Workspace>(); w->id = L"second01"; w->started = true; w->s.dataDir = secondDir; w->s.sessionFile = secondDir + L"\\session"; w->s.downloadsFile = secondDir + L"\\downloads"; workspaces.push_back(std::move(w)); }
      activeWorkspace = workspaces.back().get(); BringToGlobals(activeWorkspace); TitlePump(4500);
      TitleExpect(TitleRead(firstFile).find("\tProfil quitté\n") != std::string::npos && !std::filesystem::exists(secondDir + L"\\history"), "the profile left the screen: its title goes to its own file, the other's is not touched");
      { // Both profiles busy, the one on screen for a moment only: it comes first, and the two share about 2 s.
        const std::wstring firstDir = std::filesystem::path(firstFile).parent_path().wstring(); history.Record(L"https://visible.test/", L"À l'écran", now); historyWrite.pending = true;
        { WorkspaceScope scope(first); history.SetTitle(tab->uri, L"Bloqué"); historyWrite.pending = true; }
        std::atomic<int> taken{0}; std::atomic<bool> leave{false}; std::thread one([&] { ProfileStore::Lock l(firstDir); ++taken; while (!leave.load()) Sleep(2); }), two([&] { ProfileStore::Lock l(secondDir); ++taken; Sleep(700); }); while (taken.load() < 2) Sleep(1);
        const ULONGLONG from = GetTickCount64(); SendMessageW(window, WM_ENDSESSION, TRUE, 0); const ULONGLONG ms = GetTickCount64() - from; const bool blocked = TitleRead(firstFile).find("\tBloqué\n") == std::string::npos; leave = true; one.join(); two.join();
        TitleExpect(blocked && TitleOnDisk("visible.test") && ms < 3000, "Windows ends the session with two busy profiles: the one on screen is served first, about 2 s in all (" + std::to_string(ms) + " ms)"); }
      { WorkspaceScope scope(first); TabTitleChanged(tab, L"Caché"); } DisposeWorkspace(*first);
      TitleExpect(TitleRead(firstFile).find("\tCaché\n") != std::string::npos, "a hidden profile leaves the window: its last title is saved first"); }
    historyWriteHeldForTest = nullptr;
#else
    TitleExpect(false, "history writes are not grouped in this build: the parts about clearing, other windows and profiles are not run");
#endif
    std::printf("%s: %d checks, %d failures (animations %s)\n", titleFailures ? "FAIL" : "PASS", titleChecks, titleFailures, animations ? "on" : "off");
    std::fflush(stdout); TerminateProcess(GetCurrentProcess(), titleFailures ? 1 : 0); return titleFailures ? 1 : 0;
}
