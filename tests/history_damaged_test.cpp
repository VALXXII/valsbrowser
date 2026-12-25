// Ticket 255: a damaged history file. The browser's own reading and writing (src/history-save.h, src/profile-store.h,
// src/trace-erase.h) on made-up files in a throwaway folder; what src/main.cpp gives them (the window, the drawer) is
// replaced below. No window, no WebView2, never a real profile. Every fact is printed, on the code before as on the code
// after; the program ends in error when one is wrong.
//   history_damaged_test.exe
#include <windows.h>
#include <cstdio>
static DWORD failWrites = 0;   // the error every write gives (a full disk), 0: the writes go through
static BOOL TestWriteFile(HANDLE f, LPCVOID data, DWORD size, LPDWORD written, LPOVERLAPPED o) {
    if (!failWrites) return ::WriteFile(f, data, size, written, o);
    if (written) *written = 0;
    SetLastError(failWrites); return FALSE;
}
#define WriteFile TestWriteFile
#include "../src/address.h"
#include "../src/profile-store.h"
#include "../src/trace-erase.h"
#undef WriteFile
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
struct { void Changed() {} } historyDrawer;
void LoadPopularSites() {}
void SaveHistory(DWORD waitMs = 5000);
#include "../src/history-save.h"
void EachHistory(void (*f)()) { f(); }
#ifndef HISTORY_REPAIRS   // the code before: LoadHistory as it was in src/main.cpp, word for word
void LoadHistory(){LoadPopularSites();if(smoke||privateWindow)return; /* point 8: a private window shows no history, normal or private */std::string bytes;{ProfileStore::Lock lock(dataDir);ProfileStore::ReadAll(HistoryFile(),bytes);}std::istringstream in(bytes);history=AddressBar::History::Read(in);historyBase=history;historySeen={};}
#endif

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
static void Folder(const std::wstring& name) { dataDir = root + L"\\" + name; std::error_code ec; fs::create_directories(dataDir, ec); history.Clear(); historyBase.Clear(); historySeen = {}; historyWrite = {}; logged.clear(); }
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
    Expect(l.copies <= 2, "one damage, one copy (and its marker) however many starts: " + N(l.copies));
}

int main() {
    wchar_t tmp[MAX_PATH]; GetTempPathW(MAX_PATH, tmp); root = std::wstring(tmp) + L"history-damaged-test-" + std::to_wstring(GetCurrentProcessId());
    std::error_code ec; fs::create_directories(root, ec);
    const std::string good = Healthy(20);
    { const Life l = Live("absent", nullptr); Expect(l.saved == 2 && l.afterNew == 2 && l.copies == 0, "no file yet: the pages are recorded, nothing set aside"); }
    { const Life l = Live("healthy", &good); Expect(l.shown == 20 && l.saved == 2 && l.after == 20 && l.afterNew == 2 && l.copies == 0, "a healthy file: as before, nothing set aside"); }
    Damaged("empty", "", 0);
    { std::string s = good; for (int i = 0; i < 8; ++i) s[i] = '#'; Damaged("start-header", s, 20); }
    { std::string s = good; for (int i = 0; i < 40; ++i) s[i] = '\0'; Damaged("start-zeros", s, 19); }
    { const std::string s = good.substr(30); Damaged("start-missing", s, 19); }
    { std::string s = good; const auto at = s.find("p10\t"); s[at - 30] = '\xFF'; s.replace(s.find("\tPage 9\n"), 8, "Page 9\n"); Damaged("middle", s, 18); }
    { std::string s = good; const auto a = s.find("saved.example/p7"), b = s.find("saved.example/p9"); for (auto i = a; i < b; ++i) s[i] = '\0'; Damaged("middle-zeros", s, 17); }
    { const std::string s = good.substr(0, good.size() - 15); Damaged("end-cut", s, 19); }
    { const std::string s = good + std::string(512, '\0'); Damaged("end-zeros", s, 20); }
    { std::string s = good; for (size_t i = s.size() - 3; i < s.size(); ++i) s[i] = '\0'; s += std::string(200, '\0'); Damaged("end-zeros-in-title", s, 20); }
    Damaged("all-zeros", std::string(600, '\0'), 0);
    { std::string s = "browser-history 2\n" + good.substr(18); const Life l = Live("newer", &s); Expect(l.untouched && l.copies == 0, "a newer version's file is left as it is, nothing set aside"); }

    std::printf("held by another program\n"); Folder(L"held"); Put(good);
    { HANDLE h = CreateFileW(HistoryFile().c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
      LoadHistory(); std::printf("  %d pages shown while held\n", Pages(L"saved.example")); Visit(1); Expect(Pages(L"new.example") == 1, "the new page is kept in memory"); CloseHandle(h);
      Expect(OnDisk() == good && Copies().empty(), "the file is as it was, nothing set aside");
      SaveHistory(); Expect(Has("new.example/n1") && Pages(L"saved.example") == 20, "once free, the next save joins the new page to the 20 of the file"); }
    { Folder(L"held-to-the-end"); Put(good); HANDLE h = CreateFileW(HistoryFile().c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
      LoadHistory(); Visit(1); const auto t0 = GetTickCount64(); HistoryFlush(); std::printf("  the close took %llu ms\n", GetTickCount64() - t0); CloseHandle(h);
      Restart(); std::printf("  held until the close: %d old pages, %d new after a restart\n", Pages(L"saved.example"), Pages(L"new.example")); Expect(Pages(L"saved.example") == 20, "the file's pages are all there"); }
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
      Expect(Pages(L"saved.example") == 19 && Pages(L"new.example") == 2 && Pages(L"other.example") == 1 && Pages(L"saved.example/p20") == 0, "cut: this window's pages, another window's page kept, a page removed here stays removed: " + N(Pages(L"saved.example")) + " old, " + N(Pages(L"new.example")) + " new, " + N(Pages(L"other.example")) + " of the other window"); }

    std::printf("erasing\n");
    for (const std::int64_t since : {std::int64_t(0), Now}) {
        Folder(since ? L"erase-hour" : L"erase-all"); const std::string s = good.substr(0, good.size() - 15); Put(s); LoadHistory(); Visit(1);
        const auto o = TraceErase::History(dataDir, HistoryFile(), since, history, historyBase);
        Expect(o == TraceErase::Outcome::Done && !Has("new.example") && Has("saved.example") == (since != 0) && Copies().empty(), std::string(since ? "the last hour" : "everything") + " erased, the copies set aside too: outcome " + N(static_cast<int>(o)) + ", " + N(static_cast<long long>(Copies().size())) + " copies left");
    }
    { Folder(L"private"); const std::string s = good.substr(0, good.size() - 15); Put(s); privateWindow = true; LoadHistory(); Visit(1); HistoryFlush(); privateWindow = false; Expect(OnDisk() == s && Copies().empty(), "a private window reads and writes nothing, repairs nothing"); }
    fs::remove_all(root, ec);
    std::printf("history_damaged_test: %s\n", failures ? ("FAILED (" + N(failures) + ")").c_str() : "OK");
    return failures ? 1 : 0;
}
