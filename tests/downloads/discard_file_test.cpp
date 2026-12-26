// « Supprimer » on a download whose file another program holds (src/discard-file.h). Windowless: its own files in a folder
// under the output folder, no browser, no engine. The test is its own « other program ».
//   discard_file_test.exe <output folder>
//   discard_file_test.exe --leave <file>    (started by the test: a process that ends while its tries go on)
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <cstdio>
#include <string>
#include "../../src/discard-file.h"

using DiscardFile::End;
static int failures = 0;
static std::wstring dir;
static void Expect(bool ok, const char* what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); std::fflush(stdout); if (!ok) ++failures; }
static std::wstring Put(const wchar_t* name, const std::string& bytes, DWORD how = CREATE_ALWAYS) {
    const std::wstring p = dir + L"\\" + name; HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, DiscardFile::ShareAll, nullptr, how, 0, nullptr); DWORD n = 0;
    WriteFile(h, bytes.data(), (DWORD)bytes.size(), &n, nullptr); CloseHandle(h); return p;
}
static std::string Get(const std::wstring& p) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, DiscardFile::ShareAll, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return "(none)";
    char b[256]; DWORD n = 0; ReadFile(h, b, sizeof b, &n, nullptr); CloseHandle(h); return std::string(b, n);
}
static bool There(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
// Another program reading the file: without FILE_SHARE_DELETE, Windows refuses its removal.
static HANDLE Hold(const std::wstring& p, DWORD share = FILE_SHARE_READ | FILE_SHARE_WRITE) { return CreateFileW(p.c_str(), GENERIC_READ, share, nullptr, OPEN_EXISTING, 0, nullptr); }
static std::shared_ptr<DiscardFile::Job> Go(const std::wstring& p, int after = 0, int limit = DiscardFile::LimitMs) { return DiscardFile::Start(p, DiscardFile::Of(p), after, limit); }
static int Until(DiscardFile::Job& j, int most = 5000) { const auto t = GetTickCount64(); while (j.end == End::Trying && GetTickCount64() - t < (ULONGLONG)most) Sleep(5); return (int)(GetTickCount64() - t); }

int wmain(int argc, wchar_t** argv) {
    if (argc == 3 && std::wstring(argv[1]) == L"--leave") { auto j = Go(argv[2]); Sleep(300); return j && j->end == End::Trying && j->tries > 0 ? 7 : 8; }   // main returns: the process ends with its thread
    if (argc != 2) return 2;
    dir = std::wstring(argv[1]) + L"\\discard-file-" + std::to_wstring(GetCurrentProcessId()); CreateDirectoryW(argv[1], nullptr);
    if (!CreateDirectoryW(dir.c_str(), nullptr)) { std::printf("FAIL no folder\n"); return 1; }

    {   const auto p = Put(L"free.exe", "program"), other = Put(L"free (1).exe", "program"); auto j = Go(p); Until(*j);
        Expect(j->end == End::Removed && j->tries == 1 && !There(p) && Get(other) == "program", "a file nobody holds goes at the first try, and only it"); DeleteFileW(other.c_str()); }
    {   const auto p = Put(L"one-second.exe", "program"); HANDLE h = Hold(p); const auto t = GetTickCount64(); auto j = Go(p); const auto asked = GetTickCount64() - t;
        Sleep(1000); const bool still = j->end == End::Trying && There(p); CloseHandle(h); const int after = Until(*j);
        Expect(asked < 100, "the caller waits for nothing");
        Expect(still && j->end == End::Removed && !There(p) && after < 500 && j->error == ERROR_SHARING_VIOLATION, "held for 1 s, then let go: removed within half a second"); }
    {   const auto p = Put(L"to-the-end.exe", "program"); HANDLE h = Hold(p); auto j = Go(p, 0, 1200); const int ms = Until(*j);
        Expect(j->end == End::Held && ms >= 1100 && ms < 2500 && j->error == ERROR_SHARING_VIOLATION && Get(p) == "program", "held to the end: given up at the limit, the file whole, why is known");
        CloseHandle(h); Sleep(300); Expect(There(p), "given up means given up: not removed later"); DeleteFileW(p.c_str()); }
    {   const auto p = Put(L"shared.exe", "program"); HANDLE h = Hold(p, DiscardFile::ShareAll); auto j = Go(p); Until(*j);
        Expect(j->end == End::Removed, "a reader that allows it does not delay the removal"); CloseHandle(h); Sleep(50); Expect(!There(p), "and the file is gone"); }
    {   // the same length, the same name, within the seconds in which Windows gives a new file the creation date of the one before
        const auto p = Put(L"replaced.exe", "program"), aside = dir + L"\\moved.exe"; HANDLE h = Hold(p, DiscardFile::ShareAll); auto j = Go(p, 400);
        MoveFileExW(p.c_str(), aside.c_str(), 0); Put(L"replaced.exe", "another"); CloseHandle(h); Until(*j);
        Expect(j->end == End::Another && Get(p) == "another" && Get(aside) == "program", "another file has taken the name: neither it nor the one moved away is touched"); DeleteFileW(p.c_str()); DeleteFileW(aside.c_str()); }
    {   const auto p = Put(L"replaced-held.exe", "program"), aside = dir + L"\\moved-held.exe"; HANDLE first = Hold(p); auto j = Go(p); Sleep(250); const bool tried = j->end == End::Trying && j->tries > 0;
        const auto file = j->file; CloseHandle(first); MoveFileExW(p.c_str(), aside.c_str(), 0); Until(*j);   // (our try may win that race: the check below is made anew)
        Put(L"replaced-held.exe", "another"); HANDLE second = Hold(p); DWORD error = 0; const End now = DiscardFile::Try(p, file, true, error);
        Expect(tried && now == End::Another && Get(p) == "another", "replaced by a file that is itself held: seen at once, not waited for"); CloseHandle(second); DeleteFileW(p.c_str()); DeleteFileW(aside.c_str()); }
    {   const auto p = Put(L"rewritten.exe", "program"); auto j = Go(p, 300); Put(L"rewritten.exe", "longer than before", TRUNCATE_EXISTING); Until(*j);
        Expect(j->end == End::Another && Get(p) == "longer than before", "the same file with another content is not the download any more"); DeleteFileW(p.c_str()); }
    {   const auto p = Put(L"marked.exe", "program"); auto j = Go(p, 300); Sleep(50); Put(L"marked.exe:Zone.Identifier", "[ZoneTransfer]\r\nZoneId=3\r\n"); Until(*j);
        Expect(j->end == End::Removed && !There(p), "the zone mark written meanwhile does not make it another file"); }
    {   const auto p = Put(L"stub.exe", "program"); auto j = Go(p, 300); DeleteFileW(p.c_str()); Put(L"stub.exe", ""); Until(*j);
        Expect(j->end == End::Removed && !There(p), "the empty file the engine leaves at the path goes too");
        Put(L"stub.exe", "program"); j = Go(p, 300); j->nameTaken = true; DeleteFileW(p.c_str()); Put(L"stub.exe", ""); Until(*j);
        Expect(j->end == End::Another && There(p), "but not once another download has the name"); j = DiscardFile::Start(p, j->file, 0, 0, true); Until(*j);
        Expect(j->end == End::Another && There(p), "nor when it is tried again after that"); DeleteFileW(p.c_str()); }
    {   const auto p = Put(L"gone.exe", "program"); auto j = Go(p, 300); DeleteFileW(p.c_str()); Until(*j); Expect(j->end == End::Gone && j->tries == 1, "removed by the engine meanwhile: nothing to do");
        const auto none = DiscardFile::Of(p); Put(L"gone.exe", "later"); Expect(!DiscardFile::Start(p, none, 0) && Get(p) == "later", "nothing was at the path at the click: a file that comes later stays"); DeleteFileW(p.c_str()); }
    {   const auto p = Put(L"folder.exe", "program"); auto j = Go(p, 300); DeleteFileW(p.c_str()); CreateDirectoryW(p.c_str(), nullptr); Until(*j);
        Expect(j->end != End::Removed && There(p), "a folder of that name is never removed"); RemoveDirectoryW(p.c_str()); }
    {   const auto p = Put(L"read-only.exe", "program"); SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_READONLY); auto j = Go(p, 0, 300); Until(*j);
        const bool kept = There(p); Expect(kept ? j->end == End::Held && j->error == ERROR_ACCESS_DENIED : j->end == End::Removed, kept ? "a read-only file: refused, said" : "a read-only file: this Windows removes it"); SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_NORMAL); DeleteFileW(p.c_str()); }
    {   const auto p = Put(L"hurry.exe", "program"); auto j = Go(p, 5000); Sleep(100); const bool waiting = j->end == End::Trying && !j->tries; j->Hurry(); const int ms = Until(*j);
        Expect(waiting && j->end == End::Removed && ms < 500, "the window closes: the first try comes at once"); }
    {   const auto p = Put(L"leaving.exe", "program"); HANDLE h = Hold(p); wchar_t self[MAX_PATH]; GetModuleFileNameW(nullptr, self, MAX_PATH);
        std::wstring line = L"\"" + std::wstring(self) + L"\" --leave \"" + p + L"\""; STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{}; const auto t = GetTickCount64(); DWORD code = 0;
        const bool ran = CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi) != FALSE;
        const bool ended = ran && WaitForSingleObject(pi.hProcess, 10000) == WAIT_OBJECT_0; const auto ms = GetTickCount64() - t; if (ran) { GetExitCodeProcess(pi.hProcess, &code); if (!ended) TerminateProcess(pi.hProcess, 1); CloseHandle(pi.hProcess); CloseHandle(pi.hThread); }
        Expect(ended && code == 7 && ms < 5000, "the program ends during the tries without waiting for them (15 s)"); Expect(Get(p) == "program", "and the held file stays, whole");
        CloseHandle(h); DeleteFileW(p.c_str()); }

    if (!RemoveDirectoryW(dir.c_str())) Expect(false, "the test left something in its folder");
    if (failures) std::printf("%d failure(s)\n", failures); else std::printf("discard file checks passed\n");
    return failures ? 1 : 0;
}
