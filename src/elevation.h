#pragma once
// Elevation of the running process, and starting the browser at the desktop user's level from an elevated setup
// or update helper. Silent by design: nothing here shows anything; callers only log.
//
// Why: an elevated (administrator) browser is bad practice and a documented source of trouble for the Windows
// credential dialog (passkeys / Windows Hello). Nothing in our code elevates (every manifest is asInvoker), but
// a token is inherited by every child: Setup run « as administrator » (or from an admin terminal) started an
// elevated browser, which started an elevated update helper, which relaunched an elevated browser after the update.
//
// How (the usual de-elevation of installers): the desktop shell (explorer, GetShellWindow) runs with the person's
// standard token; we duplicate it and start the browser with CreateProcessWithTokenW, which an elevated
// administrator may call (it holds SeImpersonatePrivilege). Only when the shell runs as the SAME user, in the
// same session, unelevated: when another account elevated us (over-the-shoulder credentials), its profile and
// install are that account's, so nothing changes. Any failure falls back to today's CreateProcessW (inherited
// token). Our own environment block is passed on, as CreateProcessW would (test switches stay, e.g. the agent
// guard's BROWSER_ANNOTATIONS_TEST).
//
// Header-only, kernel32 / advapi32 / user32: compiled into browser.exe, update-helper.exe and the setup.
#include <windows.h>

#include <string>

namespace Elevation {

// TokenElevation of a token (the current process's by default). False when it cannot be read.
inline bool IsElevated(HANDLE token = nullptr) {
    HANDLE own = nullptr;
    if (!token) {
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &own)) return false;
        token = own;
    }
    TOKEN_ELEVATION e{};
    DWORD size = 0;
    const bool ok = GetTokenInformation(token, TokenElevation, &e, sizeof(e), &size) && e.TokenIsElevated;
    if (own) CloseHandle(own);
    return ok;
}

// What the desktop shell's token says, as far as the decision is concerned.
struct Shell {
    bool found = false;      // a shell window, its process and its token could be opened
    bool elevated = true;    // the shell itself runs elevated (UAC off, or an elevated explorer): nothing to gain
    bool sameUser = false;   // the shell runs as this process's user
    bool sameSession = false;
};
enum class Path { Inherit, DesktopUser };
// Pure decision: start with the shell's token only when we are elevated and the shell is the same person, same
// session, unelevated. Everything else keeps today's inherited token.
inline Path Decide(bool selfElevated, const Shell& shell) {
    if (!selfElevated) return Path::Inherit;
    if (!shell.found || shell.elevated || !shell.sameUser || !shell.sameSession) return Path::Inherit;
    return Path::DesktopUser;
}
inline const char* Reason(bool selfElevated, const Shell& shell) {
    if (!selfElevated) return "not elevated";
    if (!shell.found) return "no desktop shell token";
    if (shell.elevated) return "the desktop shell is elevated too";
    if (!shell.sameUser) return "the desktop shell is another user";
    if (!shell.sameSession) return "the desktop shell is in another session";
    return "desktop user";
}

inline bool SameUser(HANDLE a, HANDLE b) {
    BYTE ba[SECURITY_MAX_SID_SIZE + sizeof(TOKEN_USER)], bb[SECURITY_MAX_SID_SIZE + sizeof(TOKEN_USER)];
    DWORD size = 0;
    if (!GetTokenInformation(a, TokenUser, ba, sizeof(ba), &size) || !GetTokenInformation(b, TokenUser, bb, sizeof(bb), &size)) return false;
    return EqualSid(reinterpret_cast<TOKEN_USER*>(ba)->User.Sid, reinterpret_cast<TOKEN_USER*>(bb)->User.Sid) != FALSE;
}
inline bool SameSession(HANDLE a, HANDLE b) {
    DWORD sa = 0, sb = 0, size = 0;
    return GetTokenInformation(a, TokenSessionId, &sa, sizeof(sa), &size) && GetTokenInformation(b, TokenSessionId, &sb, sizeof(sb), &size) && sa == sb;
}

// The shell's primary token, duplicated for CreateProcessWithTokenW (null if unusable); `shell` describes it.
inline HANDLE ShellToken(Shell& shell) {
    shell = Shell{};
    HWND w = GetShellWindow();
    DWORD pid = 0;
    if (!w || !GetWindowThreadProcessId(w, &pid) || !pid) return nullptr;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return nullptr;
    HANDLE token = nullptr, own = nullptr, primary = nullptr;
    if (OpenProcessToken(process, TOKEN_DUPLICATE | TOKEN_QUERY, &token) && OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &own)) {
        shell.found = true;
        shell.elevated = IsElevated(token);
        shell.sameUser = SameUser(token, own);
        shell.sameSession = SameSession(token, own);
        if (!DuplicateTokenEx(token, TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY | TOKEN_ADJUST_DEFAULT | TOKEN_ADJUST_SESSIONID, nullptr,
                              SecurityImpersonation, TokenPrimary, &primary)) {
            shell.found = false;
            primary = nullptr;
        }
    }
    if (own) CloseHandle(own);
    if (token) CloseHandle(token);
    CloseHandle(process);
    return primary;
}

// CreateProcessW with no inheritance and default security, started at the desktop user's level when this
// process is elevated (see the header). `how` tells the log what happened; on false, GetLastError() is the
// fallback CreateProcessW's.
inline bool StartAsDesktopUser(const std::wstring& exe, std::wstring command, const std::wstring& dir, PROCESS_INFORMATION& pi, std::string& how) {
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    const bool elevated = IsElevated();
    Shell shell;
    HANDLE token = elevated ? ShellToken(shell) : nullptr;
    if (token && Decide(elevated, shell) == Path::DesktopUser) {
        LPWCH env = GetEnvironmentStringsW();
        std::wstring line = command;   // CreateProcessWithTokenW may write into it, like CreateProcessW
        const BOOL ok = CreateProcessWithTokenW(token, 0, exe.c_str(), line.data(), CREATE_UNICODE_ENVIRONMENT, env, dir.c_str(), &si, &pi);
        const DWORD error = ok ? 0 : GetLastError();
        if (env) FreeEnvironmentStringsW(env);
        CloseHandle(token);
        if (ok) return how = "started at the desktop user's level (was elevated)", true;
        how = "elevated; de-elevation failed (error " + std::to_string(error) + "), started with the inherited token";
    } else {
        if (token) CloseHandle(token);
        how = elevated ? std::string("elevated; ") + Reason(elevated, shell) + ", started with the inherited token" : "not elevated";
    }
    return CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &si, &pi) != FALSE;
}

}  // namespace Elevation
