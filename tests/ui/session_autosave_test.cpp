// Quality review 16/12, zone « Onglets », lot 3 first point: a crash must not lose the open tabs (src/tabs-integration.h,
// « Lot 3, first point »). src/main.cpp's own window procedure, timers and BuildChrome, on a window of a Windows desktop
// of its own that is never displayed (nothing reaches the user's screen, mouse, keyboard or foreground). Tabs carry no
// WebView2 controller; every file goes to <out>.
//  - grouped: one write about 2 s after the last change, at most 15 s after the first one;
//  - nothing written when the text equals the last one written (no change, a change undone, the session as restored);
//  - the close during a write: SaveSession supersedes it and is the last one written; nothing after the close;
//  - a stuck disk: a write still under way at the close gives up before its replace (never over the closing save,
//    never a file the close removed brought back), its temporary file is no window session and is removed;
//  - a file held an instant (an antivirus): replaced after a silent retry; held longer: the toast once, then tried
//    again by itself with no new change;
//  - a private window and a smoke run never write; another profile's / window's file is never touched;
//  - a title that changes alone (a counter, a clock) writes nothing; the next write carries the titles of that moment;
//  - restored tabs that wait for their first click are saved as they are, title included;
//  - a failure shows the toast once, until a save works again;
//  - the write's time on 128 tabs (on the UI thread it would be; here it runs on a worker thread).
// Usage: session_autosave_test.exe <repo root> <out folder>
#ifndef BROWSER_MAIN_HOST_TESTS   // tests/main-host/main_host_tests.cpp includes src/main.cpp once for several tests
#include "../../src/main.cpp"
#endif
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <thread>

static int saveFailures = 0, saveChecks = 0;
static void SaveExpect(bool ok, const std::string& what) { ++saveChecks; std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str()); if (!ok) ++saveFailures; }
static void SavePump(int ms) {
    const ULONGLONG end = GetTickCount64() + ms; MSG m;
    do { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(5); } while (GetTickCount64() < end);
}
static std::shared_ptr<Tab> SaveTab(const std::wstring& name) { auto t = std::make_shared<Tab>(); t->title = t->sessionTitle = name; t->home = false; t->uri = L"https://" + name + L".test/"; t->revealed = true; return t; }
static std::string SaveRead(const std::wstring& file) { std::ifstream in(std::filesystem::path(file), std::ios::binary); return in ? std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()) : std::string(); }
struct SaveWrite { double at; std::wstring file; std::string text; int why; double ms; };
static std::vector<SaveWrite> saveWrites;
// A change of the tab list as the browser makes it: the state changes, then the chrome is rebuilt.
static void SaveChange(int tab, const std::wstring& uri) { pages[tab]->uri = uri; BuildChrome(); }
static double SaveNow() { return SidebarNowMs(); }

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 3) { std::fputs("usage: session_autosave_test <repo root> <out folder>\n", stderr); return 2; }
    base = argv[1]; const std::wstring out = argv[2]; std::filesystem::create_directories(out);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const std::wstring deskName = L"BrowserSessionSave" + std::to_wstring(GetCurrentProcessId());
    HDESK desk = CreateDesktopW(deskName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk || !SetThreadDesktop(desk)) { std::fprintf(stderr, "FAIL: own desktop (%lu)\n", GetLastError()); return 1; }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); instance = GetModuleHandleW(nullptr);
    dataDir = out + L"\\data"; std::filesystem::remove_all(dataDir); std::filesystem::create_directories(dataDir); logFile = out + L"\\session-save.log"; std::filesystem::remove(logFile);
    for (auto name : NativeChrome::FontFiles) AddFontResourceExW((base + L"\\assets\\fonts\\" + name).c_str(), FR_PRIVATE, nullptr);
    paper = CreateSolidBrush(BG);
    WNDCLASSW wc{}; wc.lpfnWndProc = WndProc; wc.hInstance = instance; wc.lpszClassName = L"SessionSaveTest"; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); RegisterClassW(&wc);
    CreateWindowW(wc.lpszClassName, L"browser", WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_CLIPCHILDREN, 100, 100, 1180, 740, nullptr, nullptr, instance, nullptr);
    if (!window) { std::fputs("FAIL: window\n", stderr); return 1; }
    if (FAILED(chrome.Init(window, base))) { std::fputs("FAIL: chrome\n", stderr); return 1; }
    motion.SetReducedMotion(true); chrome.SetMotion(&motion); UpdateFont();
    pages = {SaveTab(L"alpha"), SaveTab(L"beta"), SaveTab(L"gamma")}; current = 1;
    settings.tabsPosition = BrowserSettings::TabsPosition::Top; ApplyLayout(); ShowWindow(window, SW_SHOWNORMAL); Layout(); SavePump(200);
    sessionWrittenForTest = [](const SessionWriteResult& r) { saveWrites.push_back({SaveNow(), r.file, r.text, r.why, r.ms}); };
    const std::wstring fileA = dataDir + L"\\session-a", fileB = dataDir + L"\\session-b";
    sessionFile = fileA; sessionReady = true;

    // ---- A new window: its first tab list is written ~2 s after it is seen ----------------------------------------
    {   saveWrites.clear(); const double t0 = SaveNow(); BuildChrome(); SavePump(3000);
        SaveExpect(saveWrites.size() == 1 && saveWrites[0].why < 0 && saveWrites[0].file == fileA && SaveRead(fileA) == SessionStateText(),
                   "a new window's tabs are written once, " + (saveWrites.empty() ? std::string("never") : std::to_string((int)(saveWrites[0].at - t0)) + " ms") + " after they are seen");
        if (!saveWrites.empty()) SaveExpect(saveWrites[0].at - t0 >= 1900 && saveWrites[0].at - t0 <= 2600, "  … about 2 s after (the check is at most 250 ms late)"); }
    // ---- Grouped: changes 500 ms apart for 1.5 s, one write ~2 s after the last ------------------------------------
    {   saveWrites.clear(); double last = 0;
        for (int i = 0; i < 4; ++i) { SaveChange(0, L"https://alpha.test/page" + std::to_wstring(i)); last = SaveNow(); SavePump(500); }
        SavePump(2600);
        SaveExpect(saveWrites.size() == 1 && SaveRead(fileA) == SessionStateText(), "four changes 500 ms apart: one write (" + std::to_string(saveWrites.size()) + "), the last state");
        if (!saveWrites.empty()) SaveExpect(saveWrites[0].at - last >= 1600 && saveWrites[0].at - last <= 2600, "  … about 2 s after the last change (" + std::to_string((int)(saveWrites[0].at - last)) + " ms)"); }
    // ---- At most 15 s after the first change, even when changes never stop ----------------------------------------
    {   saveWrites.clear(); const double first = SaveNow();
        for (int i = 0; i < 17; ++i) { SaveChange(1, L"https://beta.test/step" + std::to_wstring(i)); SavePump(1000); }
        SavePump(2600);
        SaveExpect(!saveWrites.empty() && saveWrites[0].at - first >= 14500 && saveWrites[0].at - first <= 15700,
                   "a change every second: the first write 15 s after the first change (" + (saveWrites.empty() ? std::string("never") : std::to_string((int)(saveWrites[0].at - first)) + " ms") + ")");
        SaveExpect(saveWrites.size() == 2 && SaveRead(fileA) == SessionStateText(), "  … then one more 2 s after the last change, the last state (" + std::to_string(saveWrites.size()) + " writes)"); }
    // ---- Nothing new: no write ------------------------------------------------------------------------------------
    {   saveWrites.clear(); for (int i = 0; i < 10; ++i) { BuildChrome(); SavePump(300); }
        SaveExpect(saveWrites.empty(), "the chrome rebuilt ten times, nothing changed: no write");
        const std::wstring was = pages[2]->uri; SaveChange(2, L"https://gamma.test/elsewhere"); SavePump(500); SaveChange(2, was); SavePump(3000);
        SaveExpect(saveWrites.empty(), "a change undone before its write: no write (the text equals the last one written)"); }
    // ---- 128 tabs: the write's time ---------------------------------------------------------------------------------
    {   std::vector<std::shared_ptr<Tab>> many; for (int i = 0; i < 128; ++i) many.push_back(SaveTab(L"site" + std::to_wstring(i) + L"-with-a-rather-long-address.example/path/to/a/page?query=" + std::to_wstring(i * 7919)));
        auto keep = pages; pages = many; current = 64; const std::string text = SessionStateText(); std::vector<double> ms;
        for (int i = 0; i < 25; ++i) { const auto a = std::chrono::steady_clock::now(); const int why = SessionWriteFile(dataDir + L"\\session-128", text); ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count()); if (why >= 0) ms.back() = -1; }
        std::sort(ms.begin(), ms.end()); char b[200]; std::snprintf(b, sizeof b, "128 tabs (%d bytes): write + write-through replace, median %.2f ms, worst %.2f ms (25 writes, on a worker thread)", (int)text.size(), ms[ms.size() / 2], ms.back());
        SaveExpect(ms.front() >= 0, b);
        saveWrites.clear(); BuildChrome(); SavePump(3000);
        SaveExpect(saveWrites.size() == 1 && saveWrites[0].why < 0 && SaveRead(fileA) == text, "128 tabs: written through the worker (" + (saveWrites.empty() ? std::string("none") : std::to_string(saveWrites[0].ms).substr(0, 5) + " ms there") + ")");
        pages = keep; current = 1; BuildChrome(); SavePump(3000); }
    // ---- The close during a write: SaveSession waits and is the last one; nothing after the close -------------------
    {   saveWrites.clear(); SaveChange(0, L"https://alpha.test/before-close"); SessionCheckTick(); SessionSaveTick();   // a write under way
        const bool started = sessionWriter.busy.load() || !saveWrites.empty();
        SaveChange(0, L"https://alpha.test/at-close"); const std::string last = SessionStateText();
        windowClosing = true; SaveSession(); SessionWriterWait(); SessionWriteCollect();
        SaveExpect(started && !sessionWriter.busy.load() && SaveRead(fileA) == last && !std::filesystem::exists(SessionAutoTemp(fileA)), "the close during an automatic write: the last state is the one on disk, no temporary file left");
        SaveChange(0, L"https://alpha.test/after-close"); SavePump(3000);
        SaveExpect(SaveRead(fileA) == last && !sessionAuto.checkArmed, "after the close: nothing written, nothing watched");
        std::filesystem::remove(fileA); SessionSaveTick(); SessionCheckTick(); SavePump(300);
        SaveExpect(!std::filesystem::exists(fileA), "a session file the close removed is never written again");
        windowClosing = false; }
    // ---- A stuck disk: the write under way at the close gives up; the file the close removed stays removed -----------
    {   std::filesystem::create_directories(WindowSessions::Dir(dataDir)); const std::wstring fileW = WindowSessions::File(dataDir, L"wstuck1");
        sessionFile = fileW; SaveChange(0, L"https://alpha.test/stuck-start"); SavePump(3000);
        std::atomic<bool> hold{true}, held{false};
        sessionWriterPauseForTest = [&] { held = true; while (hold.load()) Sleep(5); };
        saveWrites.clear(); SaveChange(0, L"https://alpha.test/stuck-auto"); SessionCheckTick(); SessionSaveTick();
        for (int i = 0; i < 400 && !held.load(); ++i) Sleep(5);
        std::vector<std::wstring> listed; for (const auto& e : WindowSessions::List(dataDir)) listed.push_back(e.id);
        SaveExpect(held.load() && std::filesystem::exists(SessionAutoTemp(fileW)) && listed == std::vector<std::wstring>{L"wstuck1"},
                   "a write stuck before its replace: its temporary file is there, and no window session (List: " + std::to_string(listed.size()) + ")");
        SaveChange(0, L"https://alpha.test/stuck-close"); const std::string closing = SessionStateText();
        windowClosing = true; const auto a = std::chrono::steady_clock::now(); SaveSession();
        const double closeMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
        SaveExpect(SaveRead(fileW) == closing && closeMs < 1000, "the close does not wait for the stuck write: its own save written (" + std::to_string((int)closeMs) + " ms)");
        DeleteFileW(fileW.c_str());   // as WindowSessions::Release does when another window stays open
        hold = false; SessionWriterWait(); SessionWriteCollect(); sessionWriterPauseForTest = nullptr;
        SaveExpect(!std::filesystem::exists(fileW) && !std::filesystem::exists(SessionAutoTemp(fileW)) && saveWrites.size() == 1 && saveWrites[0].why == SessionWriteSuperseded,
                   "the late write gave up: the removed session stays removed (no ghost window), its temporary file is gone, no toast");
        SaveExpect(tabsToastShown.id != L"TabsNotSavedToast", "  … and no « Onglets non enregistrés » for it");
        windowClosing = false; sessionFile = fileA; SaveChange(0, L"https://alpha.test/back"); SavePump(3000); }
    // ---- A file held an instant (an antivirus): replaced after a silent retry -----------------------------------------
    {   const std::string text = SessionStateText() + "\n";
        HANDLE h = CreateFileW(fileA.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        std::thread release([h] { Sleep(120); CloseHandle(h); });
        const auto a = std::chrono::steady_clock::now(); const int why = SessionWriteFile(fileA, text); release.join();
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
        SaveExpect(h != INVALID_HANDLE_VALUE && why < 0 && SaveRead(fileA) == text && ms >= 100, "a file held 120 ms: replaced after a silent retry (" + std::to_string((int)ms) + " ms), no failure");
        SaveChange(0, L"https://alpha.test/held"); SavePump(3000); }
    // ---- Held longer: the toast once, then tried again by itself with no new change -----------------------------------
    {   saveWrites.clear(); tabsToastShown = {}; tabsToastCleared.clear();
        HANDLE h = CreateFileW(fileA.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        SaveChange(0, L"https://alpha.test/held-long"); const std::string wanted = SessionStateText(); SavePump(3000);
        const bool failed = saveWrites.size() == 1 && saveWrites[0].why >= 0 && tabsToastShown.id == L"TabsNotSavedToast";
        CloseHandle(h); const double freed = SaveNow(); SavePump(6500);
        SaveExpect(failed, "a file held for seconds: the write fails, the toast shows once");
        SaveExpect(saveWrites.size() == 2 && saveWrites[1].why < 0 && SaveRead(fileA) == wanted && tabsToastCleared == L"TabsNotSavedToast",
                   "  … tried again by itself about 5 s later with no new change: written, the toast taken away (" + (saveWrites.size() > 1 ? std::to_string((int)(saveWrites[1].at - freed)) + " ms after the file was freed" : std::string("no retry")) + ")"); }
    // ---- Titles: kept with the tabs, never the reason of a write -----------------------------------------------------
    {   sessionFile = fileA; SaveChange(0, L"https://alpha.test/titles"); SavePump(3000); saveWrites.clear(); const std::string before = SaveRead(fileA);
        for (int i = 0; i < 20; ++i) { pages[0]->title = L"(" + std::to_wstring(i) + L") alpha"; BuildChrome(); SavePump(150); }
        SavePump(2500);
        SaveExpect(saveWrites.empty() && SaveRead(fileA) == before, "a title that changes for 3 s, the address the same: no write (" + std::to_string(saveWrites.size()) + ")");
        SaveChange(0, L"https://alpha.test/titles-2"); SavePump(3000);
        std::istringstream in(SaveRead(fileA)); const auto back = BrowserSession::Read(in);
        SaveExpect(saveWrites.size() == 1 && back.titles.size() == 3 && back.titles[0] == "(19) alpha" && back.titles[1] == "beta", "the next write carries the titles of that moment");
        // A restored tab waiting for its first click: its address and its title stay in the file, whatever the others do.
        auto waiting = SaveTab(L"waiting"); waiting->revealed = false; waiting->waiting = true; waiting->title = L"shown title"; waiting->sessionTitle = L"kept title";
        const auto keep = pages; pages.push_back(waiting); SaveChange(0, L"https://alpha.test/titles-3"); SavePump(3000);
        {   std::istringstream i2(SaveRead(fileA)); const auto b2 = BrowserSession::Read(i2);
            SaveExpect(b2.urls.size() == 4 && b2.urls[3] == "https://waiting.test/" && b2.titles.size() == 4 && b2.titles[3] == "kept title" && waiting->waiting, "a tab not loaded yet is saved with its address and the title it came back with"); }
        pages = keep; pages[0]->title = L"alpha"; SaveChange(0, L"https://alpha.test/titles-4"); SavePump(3000); }
    // ---- A private window, a smoke run: never -----------------------------------------------------------------------
    {   sessionFile = fileA; SaveChange(1, L"https://beta.test/again"); SavePump(3000); const std::string before = SaveRead(fileA);
        saveWrites.clear(); privateWindow = true; SaveChange(1, L"https://beta.test/private"); SavePump(3000); privateWindow = false;
        SaveExpect(saveWrites.empty() && SaveRead(fileA) == before, "a private window: nothing written");
        smoke = true; SaveChange(1, L"https://beta.test/smoke"); SavePump(3000); smoke = false;
        SaveExpect(saveWrites.empty() && SaveRead(fileA) == before, "a smoke run: nothing written"); }
    // ---- Another profile / window: its own file -----------------------------------------------------------------------
    {   const std::string a = SaveRead(fileA); { std::ofstream f(std::filesystem::path(fileB), std::ios::binary); f << "browser-session-2\n0\n1\n\"https://other.test/\"\n0\n"; } const std::string b = SaveRead(fileB);
        sessionFile = fileB; saveWrites.clear(); SaveChange(2, L"https://gamma.test/profile-b"); SavePump(3000);
        SaveExpect(saveWrites.size() == 1 && saveWrites[0].file == fileB && SaveRead(fileB) == SessionStateText() && SaveRead(fileB) != b && SaveRead(fileA) == a, "another profile's file: written there only, the first one untouched");
        sessionFile = fileA; SavePump(300); }
    // ---- A failure: the toast once, until a save works again ----------------------------------------------------------
    {   const std::wstring bad = dataDir + L"\\missing-folder\\session"; sessionFile = bad; saveWrites.clear(); tabsToastShown = {}; tabsToastCleared.clear();
        SaveChange(0, L"https://alpha.test/fail1"); SavePump(3000);
        const bool shown = tabsToastShown.id == L"TabsNotSavedToast"; tabsToastShown = {};
        SaveChange(0, L"https://alpha.test/fail2"); SavePump(3000);
        SaveExpect(saveWrites.size() == 2 && saveWrites[0].why >= 0 && saveWrites[1].why >= 0 && shown && tabsToastShown.id.empty(), "two failed writes: the toast once, not at each try");
        sessionFile = fileA; tabsToastShown.id = L"TabsNotSavedToast"; SaveChange(0, L"https://alpha.test/works"); SavePump(3000);
        SaveExpect(!saveWrites.empty() && saveWrites.back().why < 0 && tabsToastCleared == L"TabsNotSavedToast" && !sessionAuto.failShown, "a save that works takes the toast away; a later failure may show it again"); }
    std::printf("%s: %d checks, %d failures\n", saveFailures ? "FAIL" : "PASS", saveChecks, saveFailures);
    std::fflush(stdout); TerminateProcess(GetCurrentProcess(), saveFailures ? 1 : 0); return saveFailures ? 1 : 0;
}
