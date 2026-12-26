// Ticket 255: a damaged history file. The browser's own reading and writing (src/history-save.h, src/profile-store.h,
// src/trace-erase.h) on made-up files in a throwaway folder; what src/main.cpp gives them (the window, the drawer) is
// replaced below. No window, no WebView2, never a real profile. Every fact is printed, on the code before as on the code
// after; the program ends in error when one is wrong.
//   history_damaged_test.exe
#include <windows.h>
#include <cstdio>
static DWORD failWrites = 0;   // the error every write gives (a full disk), 0: the writes go through
static int killAt = 0, step = 0, reads = 0, writes = 0;   // killAt: this process ends for good at that step of its writing
static void Step() { if (killAt && ++step == killAt) TerminateProcess(GetCurrentProcess(), 77); }
static BOOL TestWriteFile(HANDLE f, LPCVOID data, DWORD size, LPDWORD written, LPOVERLAPPED o) {
    ++writes; if (failWrites) { if (written) *written = 0; SetLastError(failWrites); return FALSE; }
    Step(); if (killAt && step + 1 == killAt) { ::WriteFile(f, data, size / 2, written, o); Step(); }
    const BOOL ok = ::WriteFile(f, data, size, written, o); Step(); return ok;
}
static BOOL TestMove(LPCWSTR a, LPCWSTR b, DWORD how) { Step(); const BOOL ok = ::MoveFileExW(a, b, how); const DWORD e = GetLastError(); Step(); SetLastError(e); return ok; }
static BOOL TestDelete(LPCWSTR a) { Step(); const BOOL ok = ::DeleteFileW(a); const DWORD e = GetLastError(); Step(); SetLastError(e); return ok; }
static BOOL TestReadFile(HANDLE f, LPVOID b, DWORD n, LPDWORD got, LPOVERLAPPED o) { ++reads; return ::ReadFile(f, b, n, got, o); }
#define WriteFile TestWriteFile
#define ReadFile TestReadFile
#define MoveFileExW TestMove
#define DeleteFileW TestDelete
#include "../src/address.h"
#include "../src/profile-store.h"
#include "../src/trace-erase.h"
#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>

// ---- What src/main.cpp holds around src/history-save.h ----
HWND window = nullptr; bool smoke = false, privateWindow = false; std::wstring dataDir;
AddressBar::History history, historyBase; ProfileStore::Stamp historySeen;
std::wstring HistoryFile() { return dataDir + L"\\history"; }
std::vector<std::wstring> logged; std::mutex loggedLock;
void Log(const std::wstring& s) { std::lock_guard<std::mutex> guard(loggedLock); logged.push_back(s); }
bool WorkspaceParked() { return false; }
int listsTold = 0; void HistoryChanged() { ++listsTold; }
struct { void Changed() { ++listsTold; } } historyDrawer;
void LoadPopularSites() {}
void SaveHistory(DWORD waitMs = 5000);
namespace NativeChrome { namespace DownloadsUI { std::int64_t UnixNowMs() { FILETIME t; GetSystemTimeAsFileTime(&t); return static_cast<std::int64_t>((static_cast<unsigned long long>(t.dwHighDateTime) << 32 | t.dwLowDateTime) / 10000 - 11644473600000ull); } } }
int toast = -1, toasts = 0;   // the reason on screen
bool HistoryNotSaved(int why) { toast = why; ++toasts; return true; }
void HistorySavedAgain() { toast = -1; }
#include "../src/history-save.h"
void EachHistory(void (*f)()) { f(); }
// The start as it was before, for the time it takes.
static void LoadBefore() { std::string bytes; { ProfileStore::Lock lock(dataDir); ProfileStore::ReadAll(HistoryFile(), bytes); } std::istringstream in(bytes); history = AddressBar::History::Read(in); historyBase = history; historySeen = {}; }

namespace fs = std::filesystem;
static int failures = 0;
static void Expect(bool ok, const std::string& what) { std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str()); if (!ok) ++failures; }
static std::string N(long long n) { return std::to_string(n); }
constexpr std::int64_t Now = 1766500000000;
static std::wstring root;

static std::string Line(int i) { return N(1 + i % 7) + "\t" + N(Now - 86400000 + i * 1000) + "\thttps://saved.example/p" + N(i) + "\tPage " + N(i) + "\n"; }
static std::string Healthy(int n) { std::string s = "browser-history 1\n"; for (int i = 0; i < n; ++i) s += Line(i); return s; }
static std::string OnDisk() { std::string b; ProfileStore::ReadAll(HistoryFile(), b); return b; }
static void Put(const std::string& bytes) { ProfileStore::WriteAtomic(HistoryFile(), bytes); }
static bool Has(const std::string& part) { return OnDisk().find(part) != std::string::npos; }
static int Pages(const wchar_t* host) { int n = 0; for (const auto& v : history.Items()) n += v.url.find(host) != std::wstring::npos; return n; }
static std::vector<std::wstring> Copies() { std::vector<std::wstring> out; for (const auto& e : fs::directory_iterator(dataDir)) if (e.path().filename().wstring().rfind(L"history.damaged-", 0) == 0) out.push_back(e.path().wstring()); return out; }
static bool CopyHolds(const std::string& bytes) { for (const auto& c : Copies()) { std::string b; if (ProfileStore::ReadAll(c, b) && b == bytes) return true; } return false; }
static void Folder(const std::wstring& name) { dataDir = root + L"\\" + name; std::error_code ec; fs::create_directories(dataDir, ec); history.Clear(); historyBase.Clear(); historySeen = {}; historyWrite = {}; logged.clear(); toast = -1; toasts = 0; historyTicksForTest = 0; }
static void Restart() { history.Clear(); historyBase.Clear(); historySeen = {}; historyWrite = {}; LoadHistory(); }
static void Visit(int i) { history.Record(L"https://new.example/n" + std::to_wstring(i), L"New " + std::to_wstring(i), Now + i); SaveHistory(); }

// One life of the browser on a file: the start, two pages visited, the close, the next start.
struct Life { int shown = 0, saved = 0, after = 0, afterNew = 0, copies = 0; bool untouched = false; };
static Life Live(const std::string& name, const std::string* bytes) {
    Folder(std::wstring(name.begin(), name.end())); if (bytes) Put(*bytes);
    Life l; LoadHistory(); l.shown = Pages(L"saved.example");
    Visit(1); Visit(2); l.saved = Has("new.example/n1") + Has("new.example/n2");
    HistoryFlush(); l.untouched = bytes && OnDisk() == *bytes;
    for (int i = 0; i < 3; ++i) Restart();
    l.after = Pages(L"saved.example"); l.afterNew = Pages(L"new.example"); l.copies = static_cast<int>(Copies().size());
    std::printf("%s: %d old pages shown, %d of 2 new ones in the file, after the restarts %d old and %d new, %d copies aside, file %s\n", name.c_str(), l.shown, l.saved, l.after, l.afterNew, l.copies, l.untouched ? "as it was" : "written");
    return l;
}
static void Damaged(const std::string& name, const std::string& bytes, int readable) {
    const Life l = Live(name, &bytes);
    Expect(l.shown == readable, "the " + N(readable) + " pages still readable are shown");
    Expect(l.saved == 2 && l.afterNew == 2, "the new pages are recorded, there after a restart");
    Expect(l.after == readable, "the readable pages are there after a restart");
    if (!bytes.empty()) Expect(CopyHolds(bytes), "the damaged file is set aside byte for byte");
    Expect(l.copies == (bytes.empty() ? 0 : 1), "one damage, one copy however many starts: " + N(l.copies));
}

// Five more starts, a page visited at each: no copy more; then a start with nothing new, which writes nothing.
static void Settled() {
    const auto copies = Copies(); for (int i = 0; i < 5; ++i) { Restart(); Visit(1); }
    const std::string bytes = OnDisk(); writes = 0; Restart();
    Expect(Copies() == copies && writes == 0 && OnDisk() == bytes, "five more starts and visits: not one copy more, the next start writes nothing");
}

// Another process: one start on the folder, one page visited; killed at a step, or let go with others at a signal.
static DWORD Child(const std::wstring& args, bool wait = true, HANDLE* out = nullptr) {
    wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH); std::wstring line = L"\"" + std::wstring(exe) + L"\" " + args;
    STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{}; if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return 1;
    CloseHandle(pi.hThread); if (!wait) { *out = pi.hProcess; return 0; }
    WaitForSingleObject(pi.hProcess, 30000); DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code); CloseHandle(pi.hProcess); return code;
}
static bool Anywhere(const std::string& text) { for (const auto& e : fs::directory_iterator(dataDir)) { std::string b; if (e.is_regular_file() && (!ProfileStore::ReadAll(e.path().wstring(), b) || b.find(text) != std::string::npos)) return true; } return false; }
static void Raw(const std::wstring& name, const std::string& bytes) { ProfileStore::WriteAtomic(dataDir + L"\\" + name, bytes); }
static HANDLE Hold(DWORD share = 0) { return CreateFileW(HistoryFile().c_str(), GENERIC_READ, share, nullptr, OPEN_EXISTING, 0, nullptr); }
static int Visits(const wchar_t* url) { const auto* v = history.At(url); return v ? v->visits : 0; }
static void Took(const std::wstring& url, unsigned gen = 1) { history.TakePage(url); HistoryRemoved(HistoryStore::Removal::Kind::Page, url, gen); SaveHistory(); }   // as TookFromHistory (src/main.cpp)
static void Tick() { HistorySaveTick(); for (int i = 0; historyWrite.job && i < 3000; ++i) { { std::lock_guard<std::mutex> g(historyWrite.job->m); if (historyWrite.job->done) break; } Sleep(1); } HistoryWritten(); }
static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) { if (m == WM_TIMER && w == HistorySaveTimerId) { HistorySaveTick(); return 0; } if (m == HistoryWrittenMessage) { HistoryWritten(); return 0; } return DefWindowProcW(h, m, w, l); }
static void Pump(int ms) { const auto end = GetTickCount64() + ms; MSG m; do { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m); Sleep(5); } while (GetTickCount64() < end); }

static void Killed(const std::string& damaged) {
    std::printf("killed at each step of the repair\n"); int steps = 0, bad = 0;
    for (int k = 1; k < 200; ++k) {
        Folder(L"killed-" + std::to_wstring(k)); Put(damaged);
        const DWORD code = Child(L"start " + std::to_wstring(k) + L" \"" + dataDir + L"\""); if (code != 77) { if (code) ++bad; break; }
        ++steps; const std::string now = OnDisk(); const bool whole = now == damaged || now.rfind("browser-history 1\n", 0) == 0;
        Restart(); const auto copies = Copies(); if (!whole || Pages(L"saved.example") != 19 || copies.size() != 1 || !CopyHolds(damaged)) { ++bad; std::printf("  step %d: %d pages, %d copies\n", k, Pages(L"saved.example"), static_cast<int>(copies.size())); }
    }
    Expect(steps >= 8 && !bad, "killed at " + N(steps) + " steps, half-written files included: the next start always shows the 19 readable pages, one copy, the exact one: " + N(bad) + " wrong");
    steps = bad = 0;
    for (int k = 1; k < 200; ++k) {
        Folder(L"killed-join-" + std::to_wstring(k)); Put(Healthy(20)); Raw(L"history.waiting", "-\t" + N(Now) + "\thttps://saved.example/p2\n+\t2\t" + N(Now) + "\thttps://new.example/w\tW\n+\t1\t" + N(Now) + "\thttps://saved.example/p0\tP\n");
        const DWORD code = Child(L"start " + std::to_wstring(k) + L" \"" + dataDir + L"\""); if (code != 77) { if (code) ++bad; break; }
        ++steps; Restart(); if (Pages(L"saved.example") != 19 || Visits(L"https://new.example/w") != 2 || Visits(L"https://saved.example/p0") != 2 || Visits(L"https://saved.example/p2")) { ++bad; std::printf("  join, step %d\n", k); }
    }
    Expect(steps >= 4 && !bad, "killed at " + N(steps) + " steps while what waited is joined: every page once, no visit counted twice, the removed one gone: " + N(bad) + " wrong");
    bad = 0;
    for (int turn = 0; turn < 12; ++turn) {
        Folder(L"two-" + std::to_wstring(turn)); Put(damaged); const std::wstring go = L"history-damaged-go-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(turn);
        HANDLE signal = CreateEventW(nullptr, TRUE, FALSE, go.c_str()), p[2]{}; for (int i = 0; i < 2; ++i) Child(L"together " + std::to_wstring(i + 1) + L" \"" + dataDir + L"\" " + go, false, &p[i]);
        Sleep(80); SetEvent(signal); WaitForMultipleObjects(2, p, TRUE, 30000); for (HANDLE h : p) CloseHandle(h); CloseHandle(signal);
        Restart(); if (Pages(L"saved.example") != 19 || Pages(L"new.example") != 2 || Copies().size() != 1 || !CopyHolds(damaged)) { ++bad; std::printf("  turn %d: %d old, %d new, %d copies\n", turn, Pages(L"saved.example"), Pages(L"new.example"), static_cast<int>(Copies().size())); }
    }
    Expect(!bad, "two windows start at once on the damaged file, 12 times: one repair, one copy, the pages of both: " + N(bad) + " wrong");
}

static void Erasing(const std::string& good) {
    std::printf("erasing a damaged file\n");
    std::string header = good, lines = good; for (int i = 0; i < 8; ++i) header[i] = '#'; lines.replace(lines.find("\tPage 9\n"), 8, "Page 9\n");
    for (const bool head : {true, false}) for (const std::int64_t since : {std::int64_t(0), Now}) for (const bool later : {false, true}) {
        const std::string recent = "1\t" + N(Now + 5) + "\thttps://recent.example/r\tR\n", broken = N(Now + 5) + "\thttps://recent.example/unreadable\n", s = (head ? header : lines) + recent + broken;
        Folder(L"erase-" + std::to_wstring(head) + std::to_wstring(since != 0) + std::to_wstring(later)); Put(later ? good : s); LoadHistory(); if (later) Put(s);   // damaged while the browser runs
        for (const wchar_t* old : {L"history.damaged-20261201-101010", L"history.damaged-last", L"history.tmp4321", L"history.waiting.tmp4321"}) Raw(old, s);   // an older build's copies, killed writes
        Raw(L"history.waiting", "+\t1\t" + N(Now + 6) + "\thttps://recent.example/waited\tW\n"); Raw(L"bookmarks", "kept");
        const auto o = TraceErase::History(dataDir, HistoryFile(), since, history, historyBase, 5000, nullptr, &historyWrite.removals);
        const bool gone = !Anywhere("recent.example"), old = Has("saved.example/p3\t"); int files = 0; for ([[maybe_unused]] const auto& e : fs::directory_iterator(dataDir)) ++files;
        Expect(o == TraceErase::Outcome::Done && gone && old == (since != 0) && (since || !Anywhere("saved.example")) && files == 2, std::string(head ? "header" : "lines") + (later ? ", damaged since the start" : "") + (since ? ", the last hour" : ", everything") + ": done, nothing erased left in any file, " + (since ? "older pages kept" : "nothing kept"));
    }
    { Folder(L"erase-copy-held"); Put(lines); LoadHistory(); HANDLE h = CreateFileW(Copies()[0].c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
      const auto o = TraceErase::History(dataDir, HistoryFile(), 0, history, historyBase); CloseHandle(h); Expect(o == TraceErase::Outcome::Failed, "a copy that cannot be deleted: said as a failure");
      Expect(TraceErase::History(dataDir, HistoryFile(), 0, history, historyBase) == TraceErase::Outcome::Done && Copies().empty(), "  … and done when tried again"); }
    { Folder(L"erase-held"); Put(good); LoadHistory(); HANDLE h = Hold(); const auto o = TraceErase::History(dataDir, HistoryFile(), 0, history, historyBase); CloseHandle(h); Expect(o == TraceErase::Outcome::Failed && OnDisk() == good && Pages(L"saved.example") == 20, "the file held: a failure, nothing half erased"); }
    { Folder(L"remove-one"); Put(lines); Raw(L"history.damaged-20261201-101010", lines); LoadHistory(); const auto before = Copies().size(); Took(L"https://saved.example/p3"); Expect(before == 1 && Copies().empty() && !Anywhere("saved.example/p3\t") && Has("saved.example/p4\t"), "one page removed: the copies go, an older build's too"); }
    { Folder(L"erase-newer"); const std::string s = "browser-history 2\nx\n"; Put(s); LoadHistory(); Expect(TraceErase::History(dataDir, HistoryFile(), 0, history, historyBase) == TraceErase::Outcome::UnknownFormat && OnDisk() == s, "a newer version's file: refused as before"); }
}

static void Held(const std::string& good) {
    std::printf("held by another program, then the close\n");
    auto close = [](HANDLE h) { HistoryFlush(); CloseHandle(h); Restart(); };
    { Folder(L"held-remove"); Put(good); HANDLE h = Hold(); LoadHistory(); history.Record(L"https://saved.example/p3", L"", Now); SaveHistory(); Took(L"https://saved.example/p3"); Visit(1); close(h);
      Expect(!Visits(L"https://saved.example/p3") && Pages(L"saved.example") == 19 && Pages(L"new.example") == 1, "held since the start: a page removed stays removed though the file held older visits"); }
    { Folder(L"held-remove-live"); Put(good); HANDLE h = Hold(); LoadHistory(); history.Record(L"https://saved.example/p3", L"", Now); SaveHistory(); Took(L"https://saved.example/p3"); CloseHandle(h); SaveHistory();
      Expect(!Visits(L"https://saved.example/p3") && !Has("saved.example/p3\t") && Pages(L"saved.example") == 19, "held since the start, freed in the same session: the page removed leaves the file too"); }
    { Folder(L"held-remove-known"); Put(good); LoadHistory(); HANDLE h = Hold(); Took(L"https://saved.example/p4"); close(h); Expect(!Visits(L"https://saved.example/p4") && Pages(L"saved.example") == 19, "held since later: the same"); }
    { Folder(L"held-site"); Put(good); HANDLE h = Hold(); LoadHistory(); Visit(1); history.Record(L"https://saved.example/p3", L"", Now); history.TakeHost(L"saved.example"); HistoryRemoved(HistoryStore::Removal::Kind::Host, L"saved.example", 1); SaveHistory(); close(h);
      Expect(!Pages(L"saved.example") && Pages(L"new.example") == 1, "a site removed: all its pages, those of the file too"); }
    { Folder(L"held-undo"); Put(good); LoadHistory(); HANDLE h = Hold(); const auto taken = history.TakePage(L"https://saved.example/p5"); HistoryRemoved(HistoryStore::Removal::Kind::Page, L"https://saved.example/p5", 7); SaveHistory();
      for (const auto& v : taken) history.Restore(v); HistoryRemovalUndone(7); SaveHistory(); close(h); Expect(Visits(L"https://saved.example/p5") == 6 && Pages(L"saved.example") == 20, "« Annuler »: the page is back with its visits"); }
    { Folder(L"held-again"); Put(good); LoadHistory(); HANDLE h = Hold(); Took(L"https://saved.example/p6"); Sleep(5); history.Record(L"https://saved.example/p6", L"Again", NativeChrome::DownloadsUI::UnixNowMs()); SaveHistory(); close(h); Expect(Visits(L"https://saved.example/p6") == 1, "removed, then visited again: one visit, the old ones do not come back: " + N(Visits(L"https://saved.example/p6"))); }
    { Folder(L"held-exit"); Put(good); LoadHistory(); Visit(1); HANDLE h = Hold(); Visit(2); HistoryFlush(); history.Clear(); historyWrite.pending = true; HistoryRemoved(HistoryStore::Removal::Kind::All, L"", 0); HistoryFlush();   // as WipeLocalTraceFiles refused, at « Effacer en quittant »
      const bool none = !fs::exists(HistoryFile() + L".waiting") ? false : [&] { std::string b; ProfileStore::ReadAll(HistoryFile() + L".waiting", b); return b.find("example") == std::string::npos; }(); CloseHandle(h); Restart();
      Expect(none && history.Items().empty() && !Anywhere("example"), "everything erased at the close: no page waits beside the file, and the next start erases before it shows anything"); }
    { Folder(L"held-twice"); Put(good); HANDLE h = Hold(); LoadHistory(); Visit(1); HistoryFlush(); Restart(); Visit(2); history.Record(L"https://new.example/n1", L"", Now + 9); SaveHistory(); close(h); Expect(Pages(L"new.example") == 2 && Visits(L"https://new.example/n1") == 2 && Pages(L"saved.example") == 20, "held during two whole sessions: the pages of both, each visit once"); }
    { Folder(L"waiting-damaged"); Put(good); Raw(L"history.waiting", std::string(2, '\0') + "garbage\n+\tx\ty\n-\t\n+\t1\t" + N(Now) + "\thttps://new.example/ok\tOk\n=\t99999999999999999999999\tsaved.example\n-\t" + N(Now) + "\thttps://saved.example/p1"); LoadHistory();
      Expect(Pages(L"saved.example") == 20 && Pages(L"new.example") == 1 && !fs::exists(HistoryFile() + L".waiting"), "a damaged waiting file: its unreadable lines are ignored, the rest joined, the start goes on"); }
    { Folder(L"waiting-on-damaged"); Put(good.substr(0, good.size() - 15)); Raw(L"history.waiting", "+\t1\t" + N(Now) + "\thttps://new.example/ok\tOk\n"); LoadHistory(); Expect(Pages(L"saved.example") == 19 && Pages(L"new.example") == 1 && Copies().size() == 1, "both: repaired, then joined"); }
    { Folder(L"waiting-held"); Put(good); Raw(L"history.waiting", "+\t1\t" + N(Now) + "\thttps://new.example/ok\tOk\n"); HANDLE h = CreateFileW((HistoryFile() + L".waiting").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); LoadHistory(); const int shown = Pages(L"saved.example"); CloseHandle(h); SaveHistory(); Expect(shown == 20 && Pages(L"new.example") == 1, "the waiting file itself held: the start goes on, joined later"); }

    std::printf("trying again, and the message\n");
    { Folder(L"retry"); Put(good); LoadHistory(); HANDLE h = Hold(); Visit(1); int tries = 0; std::string when; size_t said = 0;
      for (int s = 1; s <= 95; ++s) { historyTicksForTest += 1000; const int before = historyWrite.tries; Tick(); if (historyWrite.tries != before) { ++tries; when += " " + N(s); } if (!said && toast == 0) said = s; }
      std::printf("  tried again after%s s\n", when.c_str()); Expect(tries == 6 && said == 30 && toasts == 1, "held 95 s: " + N(tries) + " tries, said once, after " + N(static_cast<long long>(said)) + " s");
      CloseHandle(h); historyTicksForTest += 31000; Tick(); Expect(Has("new.example/n1") && toast == -1 && !historyWrite.pending && !historyWrite.since, "free again: saved by itself, the message goes, nothing pending");
      Tick(); Expect(!historyWrite.job, "nothing pending: nothing is tried"); }
    { Folder(L"retry-start"); Put(good); HANDLE h = Hold(); LoadHistory(); CloseHandle(h); historyTicksForTest += 3100; Tick(); Expect(Pages(L"saved.example") == 20 && !historyWrite.pending, "held at the start only: the pages appear without a visit"); }
    { Folder(L"timer"); Put(good); WNDCLASSW c{}; c.lpfnWndProc = Proc; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"HistoryDamagedTest"; RegisterClassW(&c); window = CreateWindowExW(0, c.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, c.hInstance, nullptr);
      LoadHistory(); const bool quiet = !historySaveArmed; HANDLE h = Hold(); Visit(1); const bool armed = historySaveArmed; Pump(1000); CloseHandle(h); Pump(3500); const bool saved = Has("new.example/n1"); const bool rest = !historySaveArmed;
      Expect(window && quiet && armed && saved && rest, "the real timer: none at rest, one while something is pending, saved at its first turn, none after"); DestroyWindow(window); window = nullptr; }
    { Folder(L"replace-held"); Put(good); LoadHistory(); HANDLE h = Hold(FILE_SHARE_READ); Visit(1); const bool kept = OnDisk() == good; close(h); Expect(kept && Pages(L"saved.example") == 20 && Pages(L"new.example") == 1, "readable but not replaceable: the page waits beside, then is joined"); }
    { Folder(L"say-full"); Put(good); LoadHistory(); failWrites = ERROR_DISK_FULL; Visit(1); const int why = toast; failWrites = 0; SaveHistory(); Expect(why == 1 && toast == -1, "disk full: said at once, gone once saved"); }
    { Folder(L"say-protected"); Put(good); LoadHistory(); const std::wstring d = L"\"" + dataDir + L"\""; _wsystem((L"icacls " + d + L" /deny *S-1-1-0:(WD) >nul").c_str()); Visit(1); const int why = toast; _wsystem((L"icacls " + d + L" /remove:d *S-1-1-0 >nul").c_str()); SaveHistory(); Expect(why == 2 && toast == -1 && Has("new.example/n1"), "the folder protected: said at once: " + N(why)); }
    { Folder(L"try-again"); Put(good); HANDLE h = Hold(); LoadHistory(); Visit(1); CloseHandle(h); listsTold = 0; HistoryTryAgain(); Expect(listsTold == 1 && Pages(L"saved.example") == 20 && Has("new.example/n1"), "« Réessayer »: saved, and the open lists are told once"); }
    { Folder(L"say-newer"); Put("browser-history 12\n"); LoadHistory(); Visit(1); const bool first = toast == 4 && !historyWrite.pending; Visit(2); Expect(first && toasts <= 2 && !fs::exists(HistoryFile() + L".waiting"), "a newer version's file: said at once, no other try, no page beside it"); }
    { Folder(L"busy-profile"); Put(good); LoadHistory(); std::atomic<bool> taken{false}, leave{false}; std::thread other([&] { ProfileStore::Lock l(dataDir); taken = l.Held(); while (!leave) Sleep(1); }); while (!taken) Sleep(1);
      history.Record(L"https://new.example/n1", L"", Now); SaveHistory(50); const bool waits = historyWrite.pending && toast == -1; historyTicksForTest += 30000; SaveHistory(50); const int why = toast; leave = true; other.join(); SaveHistory(); Expect(waits && why == 3 && Has("new.example/n1"), "another window keeps the profile: its own reason after 30 s, saved after"); }
}

static void Time() {
    Folder(L"time"); Put(Healthy(1000)); auto best = [](void (*f)()) { double ms = 1e9; for (int i = 0; i < 60; ++i) { const auto a = std::chrono::steady_clock::now(); f(); ms = std::min(ms, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count()); } return ms; };
    const double before = best(LoadBefore), after = best(LoadHistory), before2 = best(LoadBefore), after2 = best(LoadHistory);
    const auto stamp = ProfileStore::StampOf(HistoryFile()); reads = writes = 0; LoadHistory();
    std::printf("the start, healthy file of 1 000 pages: before %.2f ms, now %.2f ms (again: %.2f, %.2f)\n", before, after, before2, after2);
    Expect(reads == 1 && writes == 0 && Copies().empty() && ProfileStore::StampOf(HistoryFile()) == stamp && history.Items().size() == 1000, "one reading, no write, no copy");
    Expect(std::min(after, after2) < std::min(before, before2) * 1.3 + .2, "no slower than before (30 % and 0.2 ms allowed)");
}

int wmain(int argc, wchar_t** argv) {
    if (argc > 3) {   // a child
        dataDir = argv[3]; if (std::wstring(argv[1]) == L"start") killAt = _wtoi(argv[2]);
        else { HANDLE go = OpenEventW(SYNCHRONIZE, FALSE, argv[4]); WaitForSingleObject(go, 20000); }
        LoadHistory(); if (!killAt) Visit(_wtoi(argv[2])); return 0;
    }
    wchar_t tmp[MAX_PATH]; GetTempPathW(MAX_PATH, tmp); root = std::wstring(tmp) + L"history-damaged-test-" + std::to_wstring(GetCurrentProcessId());
    std::error_code ec; fs::create_directories(root, ec);
    const std::string good = Healthy(20);
    { const Life l = Live("absent", nullptr); Expect(l.saved == 2 && l.afterNew == 2 && l.copies == 0, "no file yet: the pages are recorded, nothing set aside"); }
    { const Life l = Live("healthy", &good); Expect(l.shown == 20 && l.saved == 2 && l.after == 20 && l.afterNew == 2 && l.copies == 0, "a healthy file: as before, nothing set aside"); }
    Damaged("empty", "", 0);
    { std::string s = good; for (int i = 0; i < 8; ++i) s[i] = '#'; Damaged("start-header", s, 20); }
    { std::string s = good; for (int i = 0; i < 40; ++i) s[i] = '\0'; Damaged("start-zeros", s, 19); }
    { const std::string s = good.substr(30); Damaged("start-missing", s, 19); }
    { std::string s = good; const auto at = s.find("p10\t"); s[at - 5] = '\xFF'; s.replace(s.find("\tPage 9\n"), 8, "Page 9\n"); Damaged("middle", s, 18); }
    { std::string s = good; const auto a = s.find("saved.example/p7"), b = s.find("saved.example/p9"); for (auto i = a; i < b; ++i) s[i] = '\0'; Damaged("middle-zeros", s, 17); }
    { const std::string s = good.substr(0, good.size() - 15); Damaged("end-cut", s, 19); }
    { const std::string s = good + std::string(512, '\0'); Damaged("end-zeros", s, 20); }
    { std::string s = good; for (size_t i = s.size() - 3; i < s.size(); ++i) s[i] = '\0'; s += std::string(200, '\0'); Damaged("end-zeros-in-title", s, 20); }
    Damaged("all-zeros", std::string(600, '\0'), 0);
    // Whole lines, but fewer pages than lines: taken as damage once, never again at the next starts.
    { const std::string s = good + "9\t" + N(Now) + "\thttps://saved.example/p3\tPage 3\n"; Damaged("same-page-twice", s, 20); Expect(Visits(L"https://saved.example/p3") == 9 && ProfileStore::RecordLines(OnDisk()) == 22, "the page written twice is there once, with its highest count"); Settled(); }
    { const std::string s = Healthy(1005); const Life l = Live("over-the-limit", &s); Expect(l.shown == 1000 && l.after == 998 && l.afterNew == 2 && l.copies == 1 && CopyHolds(s), "1 005 lines: the 1 000 pages of a full history, one copy"); Settled(); }
    { std::string s = "browser-history 2\n" + good.substr(18); const Life l = Live("newer", &s); Expect(l.untouched && l.copies == 0, "a newer version's file is left as it is, nothing set aside"); }

    for (const char* first : {"browser-history 0", "browser-history 01", "browser-history 2x", "browser-history", "browser-history -3"}) { const std::string head = first; Folder(L"header"); Put(head + "\n" + good.substr(18)); LoadHistory(); Expect(Pages(L"saved.example") == 20 && Copies().size() == 1, "« " + head + " » is damage, not a newer version"); std::error_code e2; fs::remove_all(dataDir, e2); }
    std::printf("held by another program\n"); Folder(L"held"); Put(good);
    { HANDLE h = CreateFileW(HistoryFile().c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
      LoadHistory(); std::printf("  %d pages shown while held\n", Pages(L"saved.example")); Visit(1); Expect(Pages(L"new.example") == 1, "the new page is kept in memory"); CloseHandle(h);
      Expect(OnDisk() == good && Copies().empty(), "the file is as it was, nothing set aside");
      SaveHistory(); Expect(Has("new.example/n1") && Pages(L"saved.example") == 20, "once free, the next save joins the new page to the 20 of the file"); }
    { Folder(L"held-to-the-end"); Put(good); HANDLE h = CreateFileW(HistoryFile().c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
      LoadHistory(); Visit(1); const auto t0 = GetTickCount64(); HistoryFlush(); std::printf("  the close took %llu ms\n", GetTickCount64() - t0); CloseHandle(h);
      Restart(); std::printf("  held until the close: %d old pages, %d new after a restart\n", Pages(L"saved.example"), Pages(L"new.example")); Expect(Pages(L"saved.example") == 20 && Pages(L"new.example") == 1 && !fs::exists(HistoryFile() + L".waiting"), "the file's pages are all there, and the page that waited"); }
    { Folder(L"refused"); Put(good); const std::wstring f = L"\"" + HistoryFile() + L"\"";
      _wsystem((L"icacls " + f + L" /deny *S-1-1-0:(RD) >nul").c_str()); LoadHistory(); const int shown = Pages(L"saved.example"); Visit(1); const bool aside = !Copies().empty();
      _wsystem((L"icacls " + f + L" /remove:d *S-1-1-0 >nul").c_str());
      std::printf("reading refused: %d pages shown\n", shown); Expect(shown == 0 && OnDisk() == good && !aside, "the file is as it was, nothing set aside"); }

    std::printf("disk full\n");
    { Folder(L"full-healthy"); Put(good); LoadHistory(); failWrites = ERROR_DISK_FULL; Visit(1); Expect(OnDisk() == good, "a healthy file is as it was"); failWrites = 0; SaveHistory(); Expect(Has("new.example/n1"), "once there is room, the page kept in memory is recorded"); }
    { Folder(L"full-damaged"); const std::string s = good.substr(0, good.size() - 15); Put(s); failWrites = ERROR_DISK_FULL; LoadHistory(); Visit(1); Expect(OnDisk() == s && Pages(L"saved.example") == 19, "a damaged file that cannot be copied is as it was, its readable pages shown");
      failWrites = 0; SaveHistory(); Expect(Has("new.example/n1") && Has("saved.example/p3\t") && CopyHolds(s), "once there is room, it is repaired, copy first"); }

    std::printf("damaged while the browser runs\n");
    { Folder(L"during-empty"); Put(good); LoadHistory(); Visit(1); { HANDLE h = CreateFileW(HistoryFile().c_str(), GENERIC_WRITE, 0, nullptr, TRUNCATE_EXISTING, 0, nullptr); CloseHandle(h); } Visit(2); Restart(); Expect(Pages(L"saved.example") == 20 && Pages(L"new.example") == 2, "emptied: what the window knew is written back: " + N(Pages(L"saved.example")) + " old, " + N(Pages(L"new.example")) + " new"); }
    { Folder(L"during-cut"); Put(good); LoadHistory(); Visit(1); std::string s = OnDisk(); s = s.substr(0, s.find("p15\t")) ; s.insert(18, "1\t5\thttps://other.example/w\tOther window\n"); Put(s); history.Remove(L"https://saved.example/p2"); Visit(2); Restart();
      Expect(Pages(L"saved.example") == 19 && Pages(L"new.example") == 2 && Pages(L"other.example") == 1 && !Has("saved.example/p2\t"), "cut: this window's pages, another window's page kept, a page removed here stays removed: " + N(Pages(L"saved.example")) + " old, " + N(Pages(L"new.example")) + " new, " + N(Pages(L"other.example")) + " of the other window"); }

    Killed(good.substr(0, good.size() - 15)); Erasing(good); Held(good); Time();
    { Folder(L"private"); const std::string s = good.substr(0, good.size() - 15); Put(s); privateWindow = true; LoadHistory(); Visit(1); HistoryFlush(); privateWindow = false; Expect(OnDisk() == s && Copies().empty(), "a private window reads and writes nothing, repairs nothing"); }
    fs::remove_all(root, ec);
    std::printf("history_damaged_test: %s\n", failures ? ("FAILED (" + N(failures) + ")").c_str() : "OK");
    return failures ? 1 : 0;
}
