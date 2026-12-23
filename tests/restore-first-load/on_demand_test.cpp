// Restored tabs load at their first click (performance audit of 22 Dec 2026, point 1): at the start only the tab on
// screen asks for a page — both of a split view —, the others are tabs like any other (place, title, icon, group) with
// no page process until they are shown. src/main.cpp's own restore, save and window procedure; every tab really started
// asks a stand-in WebView2 environment for its controller: that count is the truth.
//   * the start: the tab on screen only; titles and icons of the others at once; a split view: its two pages;
//   * nothing lost: restarts in a row without opening anything, the automatic save while tabs wait, a file of the
//     published version (no titles) read and written back unchanged, 128 tabs;
//   * one page per tab: two fast clicks, a tab only passed through (« fermer les autres onglets », ten tabs closed one
//     after the other), a link opened at the start; the loading bar there with the tab, before its page is asked for;
//   * a tab with no page: closed and reopened, duplicated, moved, an address typed right after the click, the sleep timer.
// Before the fix (every restored tab started at once) the counts of the first cases fail.
// Screen-free: a window on a desktop of its own (CreateDesktop), never displayed. No WebView2, no network; every file
// goes to <out>\data. Run by tests/update-integration/run_all.py through the shared host (tests/main-host).
#ifndef BROWSER_MAIN_HOST_TESTS   // tests/main-host/main_host_tests.cpp includes src/main.cpp once for several tests
#include "../../src/main.cpp"
#endif
#include <cstdio>
#include <fstream>

static int demandFailures = 0, demandChecks = 0;
static void DemandExpect(bool ok, const std::string& what) { ++demandChecks; std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str()); if (!ok) ++demandFailures; }

// Every CreateCoreWebView2Controller is one page really asked for. The controller never arrives (the tab stays « starting »).
struct DemandEnvironment final : ICoreWebView2Environment {
    LONG refs = 1; int creates = 0;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override { if (!out) return E_POINTER; if (id == IID_IUnknown) { *out = static_cast<IUnknown*>(this); AddRef(); return S_OK; } *out = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override { return (ULONG)InterlockedDecrement(&refs); }   // static lifetime
    HRESULT STDMETHODCALLTYPE CreateCoreWebView2Controller(HWND, ICoreWebView2CreateCoreWebView2ControllerCompletedHandler*) override { ++creates; return S_OK; }
    HRESULT STDMETHODCALLTYPE CreateWebResourceResponse(IStream*, int, LPCWSTR, LPCWSTR, ICoreWebView2WebResourceResponse** r) override { if (r) *r = nullptr; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE get_BrowserVersionString(LPWSTR* v) override {
        if (!v) return E_POINTER; static const wchar_t text[] = L"0.0.0.0 (on-demand test)";
        *v = static_cast<LPWSTR>(CoTaskMemAlloc(sizeof text)); if (*v) std::memcpy(*v, text, sizeof text); return *v ? S_OK : E_OUTOFMEMORY; }
    HRESULT STDMETHODCALLTYPE add_NewBrowserVersionAvailable(ICoreWebView2NewBrowserVersionAvailableEventHandler*, EventRegistrationToken*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE remove_NewBrowserVersionAvailable(EventRegistrationToken) override { return E_NOTIMPL; }
};
static DemandEnvironment demandEngine;

static void DemandPump(int ms) {
    const ULONGLONG end = GetTickCount64() + ms; MSG m;
    do { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(2); } while (GetTickCount64() < end);
}
static std::string DemandFile() { std::ifstream in(std::filesystem::path(sessionFile), std::ios::binary); return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()); }
static void DemandWrite(const std::string& text) { SessionSupersede(); SessionWriterWait(); std::ofstream out(std::filesystem::path(sessionFile), std::ios::binary | std::ios::trunc); out << text; }
static std::string DemandText(const BrowserSession::State& s) { std::ostringstream o; BrowserSession::Write(o, s); return o.str(); }
// The browser starts on the session file: the pages asked for by the start.
static int DemandStart(const std::wstring& link = L"") {
    for (auto& t : pages) t->closed = true;
    pages.clear(); splitGroups.clear(); closedTabs.clear(); current = -1; environment.set(nullptr); sessionReady = false; launchTarget = link;
    const int before = demandEngine.creates; environment.set(&demandEngine); EngineReady(); DemandPump(80); return demandEngine.creates - before;
}
static std::string DemandTabs() { std::string s; for (auto& t : pages) s += (s.empty() ? "" : " ") + (t->home ? std::string("home") : ::Utf8(t->uri)) + (t->loading.IsLoading() ? "*" : ""); return s; }

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 3) { std::fputs("usage: on_demand_test <repo root> <out folder>\n", stderr); return 2; }
    base = argv[1]; const std::wstring out = argv[2]; std::filesystem::create_directories(out);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const std::wstring deskName = L"BrowserOnDemand" + std::to_wstring(GetCurrentProcessId());
    HDESK desk = CreateDesktopW(deskName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk || !SetThreadDesktop(desk)) { std::fprintf(stderr, "FAIL: own desktop (%lu)\n", GetLastError()); return 1; }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); instance = GetModuleHandleW(nullptr);
    dataDir = out + L"\\data"; std::filesystem::remove_all(dataDir); std::filesystem::create_directories(dataDir + L"\\favicons");
    profileDir = dataDir + L"\\profile"; sessionFile = dataDir + L"\\session"; downloadsFile = dataDir + L"\\downloads"; settingsFile = dataDir + L"\\settings";
    logFile = out + L"\\on-demand.log"; std::filesystem::remove(logFile);
    for (auto name : NativeChrome::FontFiles) AddFontResourceExW((base + L"\\assets\\fonts\\" + name).c_str(), FR_PRIVATE, nullptr);
    paper = CreateSolidBrush(BG);
    WNDCLASSW wc{}; wc.lpfnWndProc = WndProc; wc.hInstance = instance; wc.lpszClassName = L"OnDemandTest"; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); RegisterClassW(&wc);
    const UINT sys = GetDpiForSystem();
    CreateWindowW(wc.lpszClassName, L"browser", WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN,
                  MulDiv(120, sys, 96), MulDiv(80, sys, 96), MulDiv(1280, sys, 96), MulDiv(815, sys, 96), nullptr, nullptr, instance, nullptr);
    if (!window) { std::fputs("FAIL: window\n", stderr); return 1; }
    if (FAILED(chrome.Init(window, base))) { std::fputs("FAIL: chrome\n", stderr); return 1; }
    motion.SetReducedMotion(true); chrome.SetMotion(&motion); UpdateFont();
    CreateDownloadPanel(); CreateSuggestions(); CreateSettingsPanel(); CreateHistoryPanel(); CreateBookmarkSurfaces(); CreateElementSurfaces();
    settings.restoreTabs = true; settings.sleepMinutes = 15; ShowWindow(window, SW_SHOWNORMAL); Layout(); DemandPump(60);
    int written = 0; sessionWrittenForTest = [&](const SessionWriteResult&) { ++written; };

    // A remembered icon of one of the sites (any picture shipped for a site).
    for (const auto& f : std::filesystem::directory_iterator(std::filesystem::path(base) / L"assets" / L"sites"))
        if (f.path().extension() == L".png") { std::filesystem::copy_file(f.path(), SiteIconFile(AddressBar::SiteOf(L"https://two.test/")), std::filesystem::copy_options::overwrite_existing); break; }

    BrowserSession::State five; five.urls = {"https://one.test/a", "https://two.test/", "https://three.test/", "", "https://five.test/?q=1"}; five.active = 2;
    five.titles = {"Un « titre »", "Two", "Three", "", "Five"};
    // 1. The start: the tab on screen only; the others in their place, named, their icon there, not « loading ».
    {   DemandWrite(DemandText(five)); written = 0; const int asked = DemandStart();
        DemandExpect(asked == 1 && pages.size() == 5 && current == 2, "5 tabs: one page asked for at the start, the tab on screen (" + std::to_string(asked) + " asked; " + DemandTabs() + ")");
        DemandExpect(pages[2]->loading.IsLoading() && !pages[0]->loading.IsLoading() && !pages[1]->loading.IsLoading() && !pages[4]->loading.IsLoading(), "  … it shows the usual loading bar, the tabs that wait show nothing");
        DemandExpect(pages[0]->title == L"Un « titre »" && pages[1]->title == L"Two" && pages[3]->home && pages[4]->title == L"Five", "  … every tab has its title at once");
        DemandExpect(pages[1]->favicon.image != nullptr, "  … and the icon remembered from its site");
        DemandExpect(!sleepTimerArmed, "  … no tab to put to sleep: the sleep timer is not armed for tabs that have no page");
        const int c = demandEngine.creates; DemandPump(3200);
        DemandExpect(written == 0 && DemandFile() == DemandText(five) && demandEngine.creates == c, "3 s later: nothing more asked for, the session file untouched (a crash now loses nothing; " + std::to_string(written) + " writes)"); }
    // 2. Restarts in a row, nothing opened: the same file each time.
    {   bool same = true; int asked = 0; for (int i = 0; i < 5; ++i) { SaveSession(); same &= DemandFile() == DemandText(five); asked += DemandStart(); }
        DemandExpect(same && asked == 5, "5 restarts without opening the waiting tabs: addresses, titles, order and active tab the same, one page each time (" + std::to_string(asked) + ")"); }
    // 3. Two fast clicks (a click during the start too): one page, the right one; coming back asks for nothing more.
    {   const int c = demandEngine.creates; Command(SelectTabBase + 4); Command(SelectTabBase + 4); DemandPump(60);
        DemandExpect(demandEngine.creates == c + 1 && current == 4 && pages[4]->loading.IsLoading(), "two fast clicks on a waiting tab: one page, that tab's (" + std::to_string(demandEngine.creates - c) + ")");
        Command(SelectTabBase + 2); DemandPump(40); Command(SelectTabBase + 4); DemandPump(40);
        DemandExpect(demandEngine.creates == c + 1, "  … away and back: nothing more asked for");
        Command(SelectTabBase + 0); const bool bar = pages[0]->loading.IsLoading() && chrome.navigationLoading; const int then = demandEngine.creates; Command(SelectTabBase + 1);
        DemandExpect(bar && then == c + 1 && !pages[0]->loading.IsLoading() && pages[1]->loading.IsLoading(), "a waiting tab chosen: its loading bar at once, with the tab; passed through, it keeps none");
        DemandPump(60); DemandExpect(demandEngine.creates == c + 2 && !pages[0]->loading.IsLoading(), "  … and only the tab left on screen loads"); Command(SelectTabBase + 4);
        Navigate(pages[4], L"https://typed.test/"); DemandPump(20);
        DemandExpect(pages[4]->uri == L"https://typed.test/" && demandEngine.creates == c + 2, "an address typed before its page is there: kept, the tab goes there"); }
    // 4. A tab only passed through is not loaded.
    {   DemandWrite(DemandText(five)); DemandStart(); const int c = demandEngine.creates; const auto keep = pages[0];
        for (int i = (int)pages.size() - 1; i >= 0; --i) if (pages[i] != keep) CloseAt(i);   // « Fermer les autres onglets »
        DemandPump(CloseSettleMs + 100);
        DemandExpect(pages.size() == 1 && pages[0] == keep && demandEngine.creates == c + 1, "« Fermer les autres onglets » from a waiting tab: only that tab loads (" + std::to_string(demandEngine.creates - c) + ")"); }
    // 4b. The tab on screen closed ten times in a row, each a message of its own (Ctrl+W, the close button): the ones
    // shown in between load nothing, the last one does. A tab chosen meanwhile does not wait.
    {   BrowserSession::State many; for (int i = 0; i < 14; ++i) { many.urls.push_back("https://m" + std::to_string(i) + ".test/"); many.titles.push_back("M" + std::to_string(i)); } many.active = 1;
        DemandWrite(DemandText(many)); DemandStart(); const int c = demandEngine.creates; bool bars = true;
        for (int i = 0; i < 10; ++i) { PostMessageW(window, Shortcut, 'W', 0); DemandPump(90); bars &= Active()->loading.IsLoading(); }
        const int during = demandEngine.creates - c; DemandPump(CloseSettleMs + 100);
        DemandExpect(during == 0 && demandEngine.creates == c + 1 && pages.size() == 4 && Active()->starting && bars, "ten tabs closed in a row: only the last one left on screen loads (" + std::to_string(during) + " while closing, " + std::to_string(demandEngine.creates - c) + " in all; " + DemandTabs() + ")");
        Command('W'); Command(SelectTabBase); DemandPump(60);
        DemandExpect(demandEngine.creates == c + 2 && pages[0]->starting && current == 0, "  … a tab chosen right after a close loads at once (" + std::to_string(demandEngine.creates - c - 1) + ")"); }
    // 5. Closed, reopened, duplicated, moved: a tab with no page is a tab like the others.
    {   DemandWrite(DemandText(five)); DemandStart(); const int c = demandEngine.creates;
        CloseAt(1); DemandPump(30);
        DemandExpect(demandEngine.creates == c && pages.size() == 4 && closedTabs.size() == 1 && closedTabs.back().uri == L"https://two.test/" && closedTabs.back().title == L"Two", "a waiting tab closed: remembered with its address and title, nothing loaded");
        ReopenTab(); DemandPump(30);
        DemandExpect(demandEngine.creates == c + 1 && pages.size() == 5 && current == 1 && pages[1]->uri == L"https://two.test/", "  … reopened in its place: shown and loaded");
        MoveTab(0, 4); DemandPump(30);
        DemandExpect(demandEngine.creates == c + 1 && pages[4]->uri == L"https://one.test/a" && Active()->uri == L"https://two.test/", "a waiting tab moved: still waiting, the tab on screen the same");
        DuplicateTab(pages[4]); DemandPump(30);
        DemandExpect(demandEngine.creates == c + 2 && pages.size() == 6 && Active()->uri == L"https://one.test/a" && !pages[4]->loading.IsLoading(), "a waiting tab duplicated: the copy is shown and loads, the original still waits (" + DemandTabs() + ")"); }
    // 6. A split view on screen: its two pages, not the others; its group and sizes kept.
    {   BrowserSession::State split = five; split.active = 1; split.groups = {{0, {1, 2}, {1.5f, 1}}}; DemandWrite(DemandText(split)); const int asked = DemandStart();
        DemandExpect(asked == 2 && pages[1]->loading.IsLoading() && pages[2]->loading.IsLoading() && pages[1]->group && pages[1]->group == pages[2]->group, "a split view on screen: both its pages, nothing else (" + std::to_string(asked) + " asked; " + DemandTabs() + ")");
        SaveSession(); DemandExpect(DemandFile() == DemandText(split), "  … its group and sizes saved as they were");
        split.active = 0; DemandWrite(DemandText(split)); const int one = DemandStart(); const int c = demandEngine.creates; Command(SelectTabBase + 2); DemandPump(60);
        DemandExpect(one == 1 && demandEngine.creates == c + 2, "a split view not on screen waits; one of its tabs chosen: both its pages load (" + std::to_string(one) + ", " + std::to_string(demandEngine.creates - c) + ")"); }
    // 7. A link opened with the browser: the link's page only, the saved tab waits; all of them saved.
    {   DemandWrite(DemandText(five)); const int asked = DemandStart(L"https://link.test/");
        DemandExpect(asked == 1 && pages.size() == 6 && current == 5 && pages[5]->uri == L"https://link.test/" && !pages[2]->loading.IsLoading(), "started with a link: the link's page only (" + std::to_string(asked) + " asked; " + DemandTabs() + ")");
        SaveSession(); std::istringstream in(DemandFile()); const auto back = BrowserSession::Read(in);
        DemandExpect(back.urls.size() == 6 && back.urls[0] == five.urls[0] && back.active == 5 && back.titles.size() == 6 && back.titles[4] == "Five", "  … the tabs not opened are saved with it"); }
    // 8. A file of the published version (no titles): names from the history, else the site; written back unchanged.
    {   history.Record(L"https://one.test/a", L"One, from the history", 1000); BrowserSession::State old = five; old.titles.clear(); const std::string text = DemandText(old); DemandWrite(text); DemandStart();
        DemandExpect(pages.size() == 5 && pages[0]->title == L"One, from the history" && pages[1]->title == AddressBar::SiteOf(L"https://two.test/"), "a session of the published version: the tabs named from the history, else by their site");
        SaveSession(); DemandExpect(DemandFile() == text, "  … nothing opened: the file is still the published version's, byte for byte"); }
    // 8b. Windows ends the session (no close) while tabs wait: the title just changed is written, the waiting tabs are not
    // loaded, get no visit, and stay in the session as they were (src/history-save.h HistoryEndSession).
    {   DemandWrite(DemandText(five)); DemandStart(); const int asked = demandEngine.creates; auto t = Active(); history.Record(t->uri, L"Before", 1000);
        TabTitleChanged(t, L"Changed just before the end"); SendMessageW(window, WM_ENDSESSION, TRUE, 0);
        std::ifstream in(std::filesystem::path(HistoryFile()), std::ios::binary); const std::string kept((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        int visited = 0; for (auto& p : pages) if (p != t && !p->home && p->uri != L"https://one.test/a" && kept.find(::Utf8(p->uri)) != std::string::npos) ++visited;
        DemandExpect(kept.find("Changed just before the end") != std::string::npos && !visited, "Windows ends the session: the last title is in the history, no waiting tab is (" + std::to_string(visited) + ")");
        DemandPump(80); DemandExpect(demandEngine.creates == asked && DemandFile() == DemandText(five), "  … no waiting tab loaded, all five in the session as they were"); }
    // 9. 128 tabs, the saved one in the middle, and a link that no longer fits: the saved tab stays on screen.
    {   BrowserSession::State full; for (int i = 0; i < 128; ++i) { full.urls.push_back("https://n" + std::to_string(i) + ".test/"); full.titles.push_back("N" + std::to_string(i)); } full.active = 60; DemandWrite(DemandText(full));
        const int asked = DemandStart(L"https://link.test/"); DemandExpect(asked == 1 && pages.size() == 128 && current == 60, "128 tabs and a link that no longer fits: one page, the saved tab's (" + std::to_string(asked) + " asked, tab " + std::to_string(current) + ")");
        SaveSession(); DemandExpect(DemandFile() == DemandText(full), "  … the 128 tabs saved as they were"); }
    // 10. « Rouvrir les onglets » off: as before.
    {   DemandWrite(DemandText(five)); settings.restoreTabs = false; const int asked = DemandStart(); settings.restoreTabs = true;
        DemandExpect(asked == 1 && pages.size() == 1 && pages[0]->home, "« Rouvrir les onglets » off: one new tab"); }

    DemandExpect(!halted, "the browser never stopped");
    std::printf("%s: %d checks, %d failures\n", demandFailures ? "FAIL" : "PASS", demandChecks, demandFailures);
    // The window and its desktop end with the process at once (as tests/new-tab/new_tab_test.cpp).
    std::fflush(stdout); TerminateProcess(GetCurrentProcess(), demandFailures ? 1 : 0); return demandFailures ? 1 : 0;
}
