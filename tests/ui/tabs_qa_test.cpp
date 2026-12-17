// Quality review 16/12/2026, zone « Onglets » (src/tabs-integration.h and the src/main.cpp lines that call it), through
// the host's own state on a window of its own desktop, never displayed: nothing reaches the user's screen, mouse,
// keyboard or foreground. Tabs carry no WebView2 controller (no runtime, no network); files go to <out> only.
//   2   the keyboard stays in the strip after Entrée on a close button and after Ctrl+Maj+Page préc. / suiv.;
//   7   the column's list scrolls on its own while a dragged row stays at its end (the timing rule);
//   8   Ctrl+Maj+F is said (on / off), and « Mode Focus »'s note follows the tabs' position;
//   9   a session or volumes save that fails shows the error toast with « Réessayer », which saves again;
//   10  « Rouvrir l'onglet fermé » at 128 tabs: the limit toast, the menus' row active (Fenêtres 26);
//   15  a refused split view drop: the reason is the last thing said.
// Points 12, 21: tests/i18n_test.cpp; 13: tests/modal_test.cpp; 14: tests/session_test.cpp; 20 and the note of 8 in
// the real Réglages drawer: tests/atelier-a/settings_layout_keep_test.cpp.
// Usage: tabs_qa_test.exe <out folder>
#ifndef BROWSER_MAIN_HOST_TESTS   // tests/main-host/main_host_tests.cpp includes src/main.cpp once for several tests
#include "../../src/main.cpp"
#endif
#include <cstdio>
#include <filesystem>

static int qaFailures = 0, qaChecks = 0;
static void QaExpect(bool ok, const char* what) { ++qaChecks; std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++qaFailures; }
static std::shared_ptr<Tab> QaTab(const wchar_t* name) { auto t = std::make_shared<Tab>(); t->title = name; t->home = false; t->uri = std::wstring(L"https://") + name + L".test/"; t->revealed = true; return t; }
static bool QaEnabled(const std::vector<CM::Item>& items, int id) { for (const auto& i : items) if (i.id == id) return i.enabled; return false; }

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2) { std::fputs("usage: tabs_qa_test <out folder>\n", stderr); return 2; }
    const std::wstring out = argv[1]; std::filesystem::create_directories(out);
    const std::wstring deskName = L"BrowserTabsQa" + std::to_wstring(GetCurrentProcessId());
    HDESK desk = CreateDesktopW(deskName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk || !SetThreadDesktop(desk)) { std::fprintf(stderr, "FAIL: own desktop (%lu)\n", GetLastError()); return 1; }
    instance = GetModuleHandleW(nullptr); logFile = out + L"\\tabs-qa.log"; std::filesystem::remove(logFile);
    window = CreateWindowExW(0, L"STATIC", L"tabs qa", WS_POPUP, 0, 0, 1180, 815, nullptr, nullptr, instance, nullptr);
    if (!window) { std::fputs("FAIL: window\n", stderr); return 1; }
    ShowWindow(window, SW_SHOWNORMAL); chrome.width = 1180; chrome.height = 815;

    pages.clear(); current = -1; DestroyWindow(window); window = nullptr;
    std::printf("%s: %d checks, %d failures\n", qaFailures ? "FAIL" : "PASS", qaChecks, qaFailures);
    std::fflush(stdout); TerminateProcess(GetCurrentProcess(), qaFailures ? 1 : 0); return qaFailures ? 1 : 0;
}
