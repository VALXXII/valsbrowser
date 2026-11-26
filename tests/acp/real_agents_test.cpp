// This computer's own agents (src/real-agents.h): the public release channel looks for them and runs them as before; any
// other build does not, unless BROWSER_CHAT_REAL_AGENT=1; the test switch keeps its own guard. Compiled twice by
// tests/acp/run_tests.py, each time as tools/release/build.py compiles the browser (BROWSER_HAS_BUILD_INFO and the
// build-info.h it generates — so src/agent-install.cpp, which does not include it, sees no channel, as in a real build):
//   real_agents_test_release.exe  build-info.h of --channel release (it defines BROWSER_CHANNEL_RELEASE)
//   real_agents_test_dev.exe      build-info.h of the default channel (dev, preview)
//   real_agents_test_<channel>.exe <fake-cli.exe> <fake-acp-agent.exe> <temporary folder>
//
// Never the real CLIs. Every case runs on a sealed process environment (PATH, USERPROFILE, APPDATA, LOCALAPPDATA under the
// temporary folder) where FAKE, signed-in claude.exe / codex.exe wait (tests/acp/fake_cli.cpp: every call is written down
// in <exe>.calls), and a Claude Desktop configuration folder sits in the sealed APPDATA.
// One thing is by design never executed against the machine: where the rule ALLOWS this computer's agents (release
// channel, or the opt-in), FromProcess rebuilds the user's real environment from the registry (CreateEnvironmentBlock,
// no process started). The test only reads that FromProcess did so and refused nothing, then runs the detection on the
// SAME environment with its folders replaced by the sealed ones: the real detection code, on the fakes.
#include <cstring>
#include <vector>

#include "../../src/agent-install.h"
#include "../../src/agent-runtime.h"
#include "../../src/agent-status.h"
#include "../../src/real-agents.h"
#include "acp_test_util.h"

using namespace AcpTest;
namespace AR = AgentRuntime;
namespace AS = AgentStatus;
namespace AI = AgentInstall;

namespace {

std::wstring g_cli, g_agent, g_tmp;
#ifdef BROWSER_CHANNEL_RELEASE
constexpr bool kRelease = true;
#else
constexpr bool kRelease = false;
#endif

struct SavedVar {
    std::wstring name, value;
    bool set = false;
};
SavedVar SaveVar(const wchar_t* name) {
    std::vector<wchar_t> b(32768);
    SetLastError(ERROR_SUCCESS);
    const DWORD n = GetEnvironmentVariableW(name, b.data(), DWORD(b.size()));
    SavedVar v;
    v.name = name;
    v.set = n != 0 || GetLastError() != ERROR_ENVVAR_NOT_FOUND;
    if (n && n < b.size()) v.value.assign(b.data(), n);
    return v;
}
void RestoreVar(const SavedVar& v) { SetEnvironmentVariableW(v.name.c_str(), v.set ? v.value.c_str() : nullptr); }

struct Sealed {
    std::wstring root, bin, profile, local, roaming, data;
    std::wstring claudeOnPath, claudeInstalled, codex;
};
bool CopyFake(const std::wstring& to, const std::string& version) {
    if (!CopyFileW(g_cli.c_str(), to.c_str(), FALSE)) return false;
    DeleteFileW((to + L".calls").c_str());
    return WriteFileText(to + L".version", version) && WriteFileText(to + L".login", "0");   // working and signed in
}
// A sealed « computer » with working, signed-in fake CLIs at every place the detection looks, and Claude Desktop's
// configuration folder; the process environment points there.
Sealed Seal(const wchar_t* name) {
    Sealed s;
    s.root = g_tmp + L"\\" + name;
    RemoveTree(s.root);
    s.bin = s.root + L"\\bin";
    s.profile = s.root + L"\\profile";
    s.local = s.root + L"\\local";
    s.roaming = s.root + L"\\roaming";
    s.data = s.root + L"\\data";
    for (const auto& d : {s.bin, s.profile + L"\\.local\\bin", s.local, s.roaming + L"\\Claude"}) CHECK(MakeDirs(d));
    const AR::Pins& pins = AR::BuiltInPins();
    const std::string claude = std::string(pins.claude.cliLine) + " (Claude Code)", codex = std::string("codex-cli ") + pins.codex.minCliVersion;
    s.claudeOnPath = s.bin + L"\\claude.exe";
    s.claudeInstalled = s.profile + L"\\.local\\bin\\claude.exe";
    s.codex = s.bin + L"\\codex.exe";
    CHECK(CopyFake(s.claudeOnPath, claude) && CopyFake(s.claudeInstalled, claude) && CopyFake(s.codex, codex));
    SetEnvironmentVariableW(L"PATH", s.bin.c_str());
    SetEnvironmentVariableW(L"USERPROFILE", s.profile.c_str());
    SetEnvironmentVariableW(L"LOCALAPPDATA", s.local.c_str());
    SetEnvironmentVariableW(L"APPDATA", s.roaming.c_str());
    return s;
}
bool Called(const Sealed& s) { return Exists(s.claudeOnPath + L".calls") || Exists(s.claudeInstalled + L".calls") || Exists(s.codex + L".calls"); }
// The environment FromProcess gave, with its folders replaced by the sealed ones (see the file's header).
AR::Environment OnSealed(AR::Environment env, const Sealed& s) {
    env.path = s.bin;
    env.userProfile = s.profile;
    env.localAppData = s.local;
    env.appData = s.roaming;
    env.freshUserEnvironment = false;
    return env;
}
void Switches(const wchar_t* test, const wchar_t* fake, const wchar_t* real) {
    SetEnvironmentVariableW(L"BROWSER_ANNOTATIONS_TEST", test);
    SetEnvironmentVariableW(L"BROWSER_CHAT_FAKE_AGENT", fake);
    SetEnvironmentVariableW(L"BROWSER_CHAT_REAL_AGENT", real);
}

// The hub as the browser runs it (synchronous here), its log kept.
std::vector<std::wstring> g_log;
void StartHub(const Sealed& s, std::function<AR::Environment()> environment = nullptr) {
    AS::Shutdown();
    g_log.clear();
    AS::Host h;
    h.dataRoot = s.data;
    h.log = [](const std::wstring& line) { g_log.push_back(line); };
    h.environment = std::move(environment);   // empty: Environment::FromProcess(dataRoot), the browser's own
    AS::Init(h);
}
int LogCount(const std::wstring& part) {
    int n = 0;
    for (const auto& l : g_log) n += l.find(part) != std::wstring::npos;
    return n;
}
void PrintLog(const char* label) {
    std::printf("  [%s] hub log:\n", label);
    for (const auto& l : g_log) std::printf("    %s\n", Narrow(l).c_str());
}
const std::wstring kOffLine = std::wstring(L"AGENTS ") + std::wstring(RealAgents::OffWhy(), RealAgents::OffWhy() + std::strlen(RealAgents::OffWhy()));

// Everything a refused environment must not do, for both agents: no lookup, no version asked, no download, no console,
// no launch (the chat's start ends « not installed » before any process exists).
void ExpectNothingRuns(const AR::Environment& env, const Sealed& s) {
    for (const AR::Agent agent : {AR::Agent::Claude, AR::Agent::Codex}) {
        const AR::Detection d = AR::Detect(env, agent);
        CHECK(d.cli.state == AR::CliState::Missing && !d.Usable() && d.cli.source == "refused" && d.cli.path.empty());
        const Acp::Resolution r = AR::ResolveLaunch(env, agent, {});
        CHECK(r.error.code == Acp::ErrorCode::NotInstalled && r.launch.exe.empty());
        CHECK(AR::Prepare(env, agent).error == AR::PrepareError::Refused);
        std::string why;
        CHECK(!AR::RunTerminalSignIn(env, agent, AR::DefaultTerminalSignIn(agent), &why).Started() && why == "refused");
    }
    Acp::Session session;
    Acp::StartOptions o;
    o.resolve = AR::MakeResolver(env, AR::Agent::Claude);
    o.cwd = Narrow(s.root);
    CHECK(session.Start(o));
    bool notInstalled = false;
    std::vector<Acp::Event> events;
    for (int i = 0; i < 100 && !notInstalled; ++i) {
        session.WaitForEvents(100);
        session.Poll(events);
        for (const auto& e : events)
            if (e.type == Acp::Event::Type::Started) notInstalled = e.started.state == Acp::StartState::NotInstalled;
        events.clear();
    }
    CHECK(notInstalled);
    session.Dispose();
    CHECK(session.WaitStopped(10000));
    CHECK(!Exists(env.dataRoot));   // nothing downloaded or written
    CHECK(!Called(s));              // no fake CLI was even asked its version
}

// ---------------------------------------------------------------- 1. the browser started as a user starts it
void NoSwitch() {
    const Sealed s = Seal(L"no-switch");
    Switches(nullptr, nullptr, nullptr);
    const AR::Environment env = AR::Environment::FromProcess(s.data);
    CHECK(AR::ReleaseChannelBuild() == kRelease);
    if (kRelease) {
        // Exactly as before: the user's environment rebuilt, nothing refused, the detection runs (here on the fakes).
        CHECK(!env.agentsRefused && !env.realAgentsOff && env.refusedWhy.empty() && env.freshUserEnvironment);
        const AR::Detection d = AR::Detect(OnSealed(env, s), AR::Agent::Claude);
        CHECK(d.Usable() && d.cli.path == s.claudeInstalled && d.login == AR::Login::SignedIn && Exists(s.claudeInstalled + L".calls"));
        CHECK(AS::DesktopInstalled(OnSealed(env, s)));   // Claude Desktop's folder is seen, as before
        StartHub(s, [&s] { return OnSealed(AR::Environment::FromProcess(s.data), s); });
        CHECK(AS::Get(AR::Agent::Claude).Ready() && AS::Get(AR::Agent::Codex).Ready() && LogCount(L"real agents off") == 0);
        PrintLog("release, no switch");
        return;
    }
    // Not the public release: every agent refused before anything is looked for; the user's environment not rebuilt.
    CHECK(env.agentsRefused && env.realAgentsOff && !env.freshUserEnvironment && env.refusedWhy == RealAgents::OffWhy());
    CHECK(env.path == s.bin && env.appData == s.roaming);   // this process's own environment (sealed here)
    CHECK(!AS::DesktopInstalled(env));                     // not even Claude Desktop's folder is looked at
    ExpectNothingRuns(env, s);
    // The « Ton agent » screens: what a computer without any agent shows (NotInstalled, no reason, no Claude Desktop note),
    // the reason said ONCE in the log, no « ready », and « Installer » downloads and runs nothing.
    StartHub(s);
    for (const AR::Agent a : {AR::Agent::Claude, AR::Agent::Codex}) {
        const AS::Status& st = AS::Get(a);
        CHECK(st.state == AS::State::NotInstalled && st.reason == AS::Reason::None && !st.desktop && st.version.empty() && st.path.empty());
    }
    AS::Refresh();
    CHECK(LogCount(kOffLine) == 1 && LogCount(L": ready") == 0);
    CHECK(!AS::Install(AS::UserClicked(AR::Agent::Claude)) && AS::Get(AR::Agent::Claude).state == AS::State::NotInstalled);
    CHECK(LogCount(L"claude: install refused") == 1);
    PrintLog("dev, no switch");
    CHECK(!Called(s) && !Exists(s.data));
}

// ---------------------------------------------------------------- 2. the opt-in BROWSER_CHAT_REAL_AGENT=1
void OptIn() {
    const Sealed s = Seal(L"opt-in");
    Switches(nullptr, nullptr, L"1");
    CHECK(RealAgents::OptedIn() && RealAgents::Allowed());
    // Both channels: today's real behaviour (the user's environment rebuilt, nothing refused).
    const AR::Environment env = AR::Environment::FromProcess(s.data);
    CHECK(!env.agentsRefused && !env.realAgentsOff && env.refusedWhy.empty() && env.freshUserEnvironment);
    const AR::Detection d = AR::Detect(OnSealed(env, s), AR::Agent::Codex);
    CHECK(d.Usable() && d.cli.path == s.codex && Exists(s.codex + L".calls"));
    StartHub(s, [&s] { return OnSealed(AR::Environment::FromProcess(s.data), s); });
    CHECK(AS::Get(AR::Agent::Claude).Ready() && AS::Get(AR::Agent::Codex).Ready() && LogCount(L"real agents off") == 0);
    PrintLog("opt-in");
    // Only "1" opts in: anything else is no opt-in.
    for (const wchar_t* v : {L"0", L"yes", L"11", L" 1", L""}) {
        SetEnvironmentVariableW(L"BROWSER_CHAT_REAL_AGENT", v);
        CHECK(!RealAgents::OptedIn() && RealAgents::Allowed() == kRelease);
    }
}

// ---------------------------------------------------------------- 3. the test switch keeps its own guard
void TestSwitch() {
    {   // no fake agent: every agent refused (the guard's reason, not the build's), in both channels
        const Sealed s = Seal(L"test-none");
        Switches(L"1", nullptr, nullptr);
        const AR::Environment env = AR::Environment::FromProcess(s.data);
        CHECK(env.agentsRefused && !env.realAgentsOff && !env.freshUserEnvironment && Contains(env.refusedWhy, "BROWSER_CHAT_REAL_AGENT=1"));
        ExpectNothingRuns(env, s);
        if (!kRelease) {   // outside the release channel « Installer » is refused too (it used to run the official installer)
            StartHub(s);
            CHECK(!AS::Install(AS::UserClicked(AR::Agent::Codex)) && LogCount(L"codex: install refused") == 1);
            CHECK(LogCount(L"real agents off") == 0);
            PrintLog("test switch, no fake agent");
        }
        CHECK(!Called(s));
    }
    {   // the fake agent: it stands for both agents (dev); a release build has no fake-agent hook and refuses
        const Sealed s = Seal(L"test-fake");
        Switches(L"1", (L"\"" + g_agent + L"\" --resume").c_str(), nullptr);
        const AR::Environment env = AR::Environment::FromProcess(s.data);
        if (kRelease) {
            CHECK(env.agentsRefused && env.fakeAgentExe.empty() && Contains(env.refusedWhy, "release build has no fake-agent hook"));
        } else {
            CHECK(!env.agentsRefused && !env.realAgentsOff && env.fakeAgentExe == g_agent);
            CHECK(AR::ResolveLaunch(env, AR::Agent::Claude, {}).launch.exe == g_agent && AR::Detect(env, AR::Agent::Codex).cli.source == "test");
            StartHub(s);
            CHECK(AS::Get(AR::Agent::Claude).Ready() && AS::Get(AR::Agent::Codex).Ready() && LogCount(L"real agents off") == 0);
            PrintLog("test switch, fake agent");
        }
        CHECK(!Called(s));
    }
    {   // asked for by name under the test switch (the sandboxes): this process's environment as it is, not refused
        const Sealed s = Seal(L"test-real");
        Switches(L"1", nullptr, L"1");
        const AR::Environment env = AR::Environment::FromProcess(s.data);
        CHECK(!env.agentsRefused && !env.realAgentsOff && !env.freshUserEnvironment);
        AR::DetectOptions quick;
        quick.checkLogin = false;
        const AR::Detection d = AR::Detect(env, AR::Agent::Claude, quick);   // the sealed folders themselves: no substitution needed
        CHECK(d.Usable() && d.cli.path == s.claudeInstalled && Exists(s.claudeInstalled + L".calls"));
    }
}

// ---------------------------------------------------------------- 4. the installer's test hooks: never in the public release
// src/agent-install.cpp has test hooks « never in a release » (BROWSER_AGENT_INSTALL_SCRIPT: a local .ps1 instead of the
// official installer; BROWSER_AGENT_PATH_KEY: a registry key of the test's instead of HKCU\Environment; Run's local
// script). That file does not include build-info.h: until 26 Nov 2026 the release define never reached it and the hooks
// were live in release builds under the test switch. Now it asks AgentRuntime::ReleaseChannelBuild().
void InstallerHooks() {
    const Sealed s = Seal(L"installer-hooks");
    const std::wstring script = s.root + L"\\local-install.ps1", marker = s.root + L"\\local-install-ran.txt";
    CHECK(WriteFileText(script, "'ran' | Set-Content -LiteralPath '" + Narrow(marker) + "'\r\n"));   // harmless: writes a marker
    const std::wstring key = L"Software\\BrowserTests\\RealAgents-" + std::to_wstring(GetCurrentProcessId());
    Switches(L"1", nullptr, nullptr);
    SetEnvironmentVariableW(L"BROWSER_AGENT_INSTALL_SCRIPT", script.c_str());
    SetEnvironmentVariableW(L"BROWSER_AGENT_PATH_KEY", key.c_str());
    AR::Environment env;
    env.dataRoot = s.data;
    env.userProfile = s.profile;
    const AI::Options o = AI::DefaultOptions(AR::Agent::Claude, env);
    if (kRelease) {
        // the official installer, the real user PATH key: the hooks are not read
        CHECK(o.scriptFile.empty() && o.environment.empty() && o.path.key == L"Environment" && o.path.broadcast);
        CHECK(o.scriptUrl == AI::OfficialScriptUrl(AR::Agent::Claude));
        // and Run ignores a local script even when it is given: with the official address unreachable, it fails on the
        // download (nothing is run; the local script would have written its marker)
        AI::Options run = o;
        run.scriptFile = script;
        run.scriptUrl = L"https://127.0.0.1:9/install.ps1";
        run.workDir = s.root + L"\\work";
        run.userBinDir.clear();
        const AI::Result r = AI::Run(run);
        CHECK(!r.Ok() && r.error == AI::Error::Network && !Exists(marker));
    } else {
        CHECK(o.scriptFile == script && o.path.key == key && !o.path.broadcast);   // the test hooks, as the trials use them
    }
    SetEnvironmentVariableW(L"BROWSER_AGENT_INSTALL_SCRIPT", nullptr);
    SetEnvironmentVariableW(L"BROWSER_AGENT_PATH_KEY", nullptr);
    CHECK(!Called(s));
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 4) {
        std::printf("usage: real_agents_test_<channel> <fake-cli.exe> <fake-acp-agent.exe> <tmp dir>\n");
        return 2;
    }
    SetConsoleOutputCP(CP_UTF8);
    g_cli = FullPath(argv[1]);
    g_agent = FullPath(argv[2]);
    g_tmp = FullPath(argv[3]);
    RemoveTree(g_tmp);
    if (!MakeDirs(g_tmp) || !Exists(g_cli) || !Exists(g_agent)) {
        std::printf("cannot prepare %s\n", Narrow(g_tmp).c_str());
        return 2;
    }
    std::vector<SavedVar> saved;
    for (const wchar_t* name : {L"PATH", L"USERPROFILE", L"LOCALAPPDATA", L"APPDATA", L"BROWSER_ANNOTATIONS_TEST", L"BROWSER_CHAT_FAKE_AGENT",
                                L"BROWSER_CHAT_REAL_AGENT", L"BROWSER_CHAT_FAKE_AGENT_LAUNCH_ONLY", L"BROWSER_AGENT_INSTALL_SCRIPT",
                                L"BROWSER_AGENT_PATH_KEY"})
        saved.push_back(SaveVar(name));
    SetEnvironmentVariableW(L"BROWSER_CHAT_FAKE_AGENT_LAUNCH_ONLY", nullptr);
    std::printf("channel: %s\n", kRelease ? "release (BROWSER_CHANNEL_RELEASE)" : "not the release (dev, preview, test builds)");
    struct {
        const char* name;
        void (*run)();
    } tests[] = {{"no switch (a user's start)", NoSwitch}, {"opt-in BROWSER_CHAT_REAL_AGENT=1", OptIn}, {"test switch", TestSwitch},
                 {"installer test hooks", InstallerHooks}};
    for (const auto& t : tests) {
        const int before = Failures();
        t.run();
        std::printf("%s %s\n", Failures() == before ? "ok  " : "FAIL", t.name);
        std::fflush(stdout);
    }
    AS::Shutdown();
    for (const auto& v : saved) RestoreVar(v);
    std::printf("%d checks, %d failed\n", Checks(), Failures());
    return Failures() ? 1 : 0;
}
