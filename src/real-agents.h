#pragma once
// This computer's own agents (Claude Code, Codex): the ONE rule for looking for them and running them.
// Owner's decision of 26 Nov 2026, after test scripts that started a built browser without the agent guard made it
// rebuild the user's real environment and ask the real CLIs their version (« AGENTS claude: ready <version> »).
//
//   - The public release channel (tools/release/build.py --channel release, which defines BROWSER_CHANNEL_RELEASE in
//     build-info.h) looks for them and runs them exactly as before: Allowed() is a compile-time true there.
//   - Any other build (dev, preview, test hosts, unstamped builds) never looks for them, never asks them their version,
//     never prepares, downloads, installs or runs them, unless the process was started with BROWSER_CHAT_REAL_AGENT=1 in
//     its environment: the opt-in (the owner's shortcut: tools/dev/launch-with-real-agents.ps1). Only this process's
//     environment is read — a web page, a profile file or the user's registry settings read later cannot turn it on.
//     The browser's own relaunches (private window, another profile's window, the WebView2 recovery) inherit it.
//   - Under the test switch BROWSER_ANNOTATIONS_TEST the test guard of src/agent-runtime.cpp decides, as before: the fake
//     agent named by BROWSER_CHAT_FAKE_AGENT, or nothing — BROWSER_CHAT_REAL_AGENT=1 asks for this computer's agents by
//     name there too (the sandboxes and the real-agent QA, run by hand).
//
// Used by AgentRuntime::Environment::FromProcess (detection, preparation, chat launch, sign-in console),
// AgentStatus::Install (the official installers) and the annotation connection's Codex CLI (src/annotation-mode.h
// ConnectEnv). Header only: every file that includes it sees the channel of the build it is compiled into.
#include <windows.h>

#ifdef BROWSER_HAS_BUILD_INFO
#include "build-info.h"
#endif

namespace RealAgents {

#ifdef BROWSER_CHANNEL_RELEASE
inline constexpr bool ReleaseChannel = true;
#else
inline constexpr bool ReleaseChannel = false;
#endif

inline constexpr const wchar_t* OptInName = L"BROWSER_CHAT_REAL_AGENT";

// The opt-in: exactly "1" in this process's environment.
inline bool OptedIn() {
    wchar_t value[4] = L"";
    const DWORD n = GetEnvironmentVariableW(OptInName, value, 4);
    return n == 1 && value[0] == L'1';
}

// May this build look for and run this computer's agents (outside the test switch)?
inline bool Allowed() {
    if constexpr (ReleaseChannel) return true;
    else return OptedIn();
}

// The reason, for the browser's log (English, one line).
inline const char* OffWhy() {
    return "real agents off in this build (not the public release): set BROWSER_CHAT_REAL_AGENT=1 to use this computer's agents";
}

}  // namespace RealAgents
