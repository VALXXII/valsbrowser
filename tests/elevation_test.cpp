// Elevation detection and the de-elevated start of the browser by the setup / update helper (src/elevation.h).
// Off-screen: the only process started is this test's own console child, which shows nothing and exits at once.
// The real elevated path (a setup run as administrator) needs a UAC prompt: it is a night on-screen check.
#include "../src/elevation.h"

#include <cstdio>
#include <string>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

namespace E = Elevation;

static void Decision() {
    E::Shell good; good.found = true; good.elevated = false; good.sameUser = true; good.sameSession = true;
    // Not elevated: exactly today's CreateProcessW, whatever the shell.
    CHECK(E::Decide(false, good) == E::Path::Inherit);
    CHECK(std::string(E::Reason(false, good)) == "not elevated");
    // Elevated, the shell is the same person, unelevated, same session: the desktop user's token.
    CHECK(E::Decide(true, good) == E::Path::DesktopUser);
    // Anything else keeps the inherited token (today's behaviour).
    E::Shell s = good; s.found = false;
    CHECK(E::Decide(true, s) == E::Path::Inherit && std::string(E::Reason(true, s)) == "no desktop shell token");
    s = good; s.elevated = true;      // UAC off, or an elevated explorer: nothing to gain
    CHECK(E::Decide(true, s) == E::Path::Inherit && std::string(E::Reason(true, s)).find("elevated") != std::string::npos);
    s = good; s.sameUser = false;     // over-the-shoulder elevation: the install and profile are the admin account's
    CHECK(E::Decide(true, s) == E::Path::Inherit && std::string(E::Reason(true, s)).find("another user") != std::string::npos);
    s = good; s.sameSession = false;
    CHECK(E::Decide(true, s) == E::Path::Inherit && std::string(E::Reason(true, s)).find("another session") != std::string::npos);
    CHECK(E::Decide(true, E::Shell{}) == E::Path::Inherit);   // the default answer is never « de-elevate »
}

// Elevation read from the token, compared with an independent reading (TokenElevationType).
static void Detection() {
    HANDLE token = nullptr;
    CHECK(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token));
    TOKEN_ELEVATION_TYPE type{}; DWORD size = 0;
    CHECK(GetTokenInformation(token, TokenElevationType, &type, sizeof(type), &size));
    const bool self = E::IsElevated();
    CHECK(self == E::IsElevated(token));
    if (type == TokenElevationTypeFull) CHECK(self);        // split token, elevated half
    if (type == TokenElevationTypeLimited) CHECK(!self);    // split token, filtered half (the normal case)
    // A token without TOKEN_QUERY cannot be read: « not elevated », no crash.
    HANDLE blind = nullptr;
    if (DuplicateHandle(GetCurrentProcess(), token, GetCurrentProcess(), &blind, TOKEN_DUPLICATE, FALSE, 0)) {
        CHECK(!E::IsElevated(blind));
        CloseHandle(blind);
    }
    CloseHandle(token);
    // The desktop shell, when there is one (a service session has none): an unelevated test is the shell's user.
    E::Shell shell;
    HANDLE primary = E::ShellToken(shell);
    if (primary) CloseHandle(primary);
    std::printf("elevated=%d shell found=%d elevated=%d sameUser=%d sameSession=%d\n", self, shell.found, shell.elevated, shell.sameUser, shell.sameSession);
    if (shell.found && !self && !shell.elevated) CHECK(shell.sameUser && shell.sameSession);
    if (!shell.found) CHECK(!primary);
}

// StartAsDesktopUser starts a real child (this exe, « --child »): it reports its own elevation by exit code and
// checks that the parent's environment reached it (the agent guard's switches must survive a de-elevated start).
static void Start() {
    SetEnvironmentVariableW(L"BROWSER_ELEVATION_TEST_MARK", L"kept");
    wchar_t exe[MAX_PATH]; const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    CHECK(n > 0 && n < MAX_PATH);
    std::wstring dir(exe); dir = dir.substr(0, dir.find_last_of(L'\\'));
    PROCESS_INFORMATION pi{}; std::string how;
    const bool ok = E::StartAsDesktopUser(exe, L"\"" + std::wstring(exe) + L"\" --child", dir, pi, how);
    CHECK(ok);
    std::printf("start: %s\n", how.c_str());
    const bool self = E::IsElevated();
    CHECK(self || how == "not elevated");
    if (!ok) return;
    CHECK(WaitForSingleObject(pi.hProcess, 30000) == WAIT_OBJECT_0);
    DWORD code = 99; GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    CHECK(code == 0 || code == 1);                       // 2: the environment did not arrive
    if (!self) CHECK(code == 0);                         // never MORE rights than the parent
    if (how.rfind("started at the desktop user's level", 0) == 0) CHECK(code == 0);   // de-elevated for real
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--child") {
        wchar_t mark[16]{};
        if (!GetEnvironmentVariableW(L"BROWSER_ELEVATION_TEST_MARK", mark, 16) || std::wstring(mark) != L"kept") return 2;
        return E::IsElevated() ? 1 : 0;
    }
    Decision();
    Detection();
    Start();
    std::printf("elevation_test: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
