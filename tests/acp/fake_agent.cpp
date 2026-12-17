// Fake ACP v1 agent for tests (never a real model, never the network). Speaks JSON-RPC 2.0, one message per line,
// on stdin/stdout like the real adapters (claude-agent-acp, codex-acp). Used by tests/acp/acp_client_test.cpp, by the
// runtime tests, and by the browser's sandbox (BROWSER_CHAT_FAKE_AGENT, see design/chat-acp.md).
//
// Options (command line):
//   --log <file>          append every received line (cut at 2000 bytes) and a few markers ("child <pid>", "cwd <dir>",
//                         "prompt-text <the last text block of a session/prompt, on one line>")
//   --auth-file <file>    signed in only when the file exists: session/new answers -32000 until `authenticate`
//                         (method "fake-login") or the terminal sign-in (`--cli login`) creates it
//   --cli login           act as the agent's CLI sign-in: create --auth-file (or %FAKE_AGENT_AUTH_FILE%), exit 0
//   --crash-at <step>     exit 3 with a message on stderr at: initialize | new | prompt
//   --silent              never answer initialize
//   --protocol <n>        answer initialize with this protocol version
//   --no-images           promptCapabilities.image = false
//   --resume              advertise session/resume and session/load; only the session "sess-known" can be resumed
//   --garbage             print lines that are not JSON-RPC around the answers
//   --child               on session/new start a long-lived child process (Job Object test)
//   --read-delay <ms>     after answering session/new, do not read stdin for this long (slow reader)
//   --env-dump <file>     write a few environment variables of this process
//   --reply <text>        the default scenario answers this text instead of « Bonjour — voici la réponse. »
//   --edit <spec>         the edit of the "apply" scenario: "<path relative to the session folder>|<find>|<replace>"
//                         (also %FAKE_AGENT_EDIT%). With it, a message that names no other scenario applies the edit.
//   --claude-like         the real Claude adapter's option lists: effort "default" (current) + low / medium / high / xhigh / max,
//                         a "default" model alias ("Default (recommended)", description "Sonnet 5.5") and a 4th model
//   --start-mode <id>     the session starts in this mode (as the real Claude adapter does with "auto"); with --claude-like
//                         the config option "mode" then lists it too
//   --new-delay <ms>      answer session/new / resume / load only after this long (a slow start: the user types meanwhile)
//   --codex-like          the real Codex adapter (codex-acp 2.6.0 with Codex 0.166.0, read in its source and in lot 5's real
//                         trial of 24 Nov 2026; also %FAKE_AGENT_CODEX_LIKE%=1):
//                         - modes « read-only », « workspace-write », « agent » (the starting one), « agent-full-access »;
//                           « Planifier » is the config option `collaboration_mode` (default / plan);
//                         - sessionCapabilities.systemPrompt: session/new takes appended instructions (mode "append", text
//                           blocks; anything else is refused, -32602), logged as "system-prompt <text>";
//                         - the "apply" edit in « read-only »: a permission request « Edit files » with Codex's own options
//                           (allow_once « Yes, proceed », allow_for_session, cancel), the file written once allowed — but
//                           ONLY when the instructions or the prompt say that an edit needing approval must be asked for
//                           (ChatPrompt::ApprovalRule: « do not refuse »). Told nothing, it does what the real Codex did in
//                           the trial: no tool call, no request, « L'accès au projet est en lecture seule… », end_turn;
//                         - in « workspace-write » and « agent » the edit is made at once.
//   --sleep               (internal) the long-lived child
//
// Scenarios, chosen by a word in the prompt's text:
//   (default) / reply   answer in chunks, usage_update, end_turn        think        thought chunks, then the answer
//   tool                tool_call + updates with locations and a diff   permission   session/request_permission
//   plan                plan, then the plan with new statuses           mode         current_mode_update to "plan"
//   slow                a chunk every 100 ms until session/cancel       crash        exit 7 in the middle of the turn
//   question            elicitation/create (two single-choice fields)   refusal / max_tokens   that stop reason
//   error-rate / error-auth   JSON-RPC error                            big          "received <n> image bytes"
//   echo                the text back                                   garbage      invalid lines inside the turn
//   annonce             (R43) a sentence, a tool call, a sentence, a tool call, then the answer
//   compact             (chat compact B) a long realistic turn: reads, searches, a page, real edits, one asked (refuse it), a long-named
//                       new file, a real move, a tool, a build that fails then passes, a test that fails, the answer
//   vrai-*              realistic turns of a real agent, in French, streamed in small uneven chunks (a chunk may cut a word,
//                       an address or a code fence in two), see Realistic() below:
//     vrai-tour         announcements + read / edit tool calls, then a long Markdown answer (bare addresses, code blocks)
//     vrai-markdown     the long Markdown answer only      vrai-adresse   a short answer full of bare addresses
//     vrai-code         several code blocks (css, html, js with backticks, a very long line)
//     vrai-autorisation an announcement, then the edit: --edit applied for real (permission in "default"), else a
//                       permission with a diff; allow -> the answer, reject -> « rien modifié », cancel -> cancelled
//     vrai-surcharge    an announcement, then the API's 529 overloaded error (JSON-RPC error, as the adapter reports it)
//     vrai-lent         2.5 s of silence, an announcement, a 3 s tool call (session/cancel stops it), then the answer
//     vrai-erreur-outil a tool call that fails, the agent says so and tries another way, then the answer
//     vrai-sourd        deaf to session/cancel: a chunk every 200 ms for 60 s whatever the client says, then end_turn
//   commands            available_commands_update                       title        session_info_update
//   mcptool             an MCP tool asked for by its raw name: "mcptool <title>|<arguments JSON>[|<result text>]" in the message
//                       several calls in one turn: specs separated by ";;"; a part "wait <ms>" pauses between two calls
//   pont-annotations    the browser's REAL annotation bridge (the first MCP server handed over at session/new, started here as
//                       the adapters do): list the open annotations, get the first, then for up to 4 of them claim and resolve
//                       « resolved » / « needs_info » (« Quel bouton ? ») / « dismissed » (« Hors de ce projet ! ») or release
//                       (« Introuvable dans le code. »), then resolve that one with its old token (the bridge's error,
//                       reported « completed » as an adapter that does not relay isError would). Each call announced as
//                       Claude's adapter does: rawInput {} first, the whole arguments in a later update, the result in the last.
//   suite               « pont-annotations » (nothing when no annotation waits), then « compact » — the owner's trial of cas 15
//   annotations         a message naming browser_annotation_claim (the browser's « Traiter les annotations » instruction): for
//                       each line "- ann_<id> : "<note>"", get, claim, a pause, resolve with a summary; « impossible » in the
//                       note -> release with a reason; « oublie » in the note -> no call at all
//                       (title as the real adapters write it: "mcp__<server>__<tool>" for Claude Code, "mcp.<server>.<tool>" for
//                       Codex); tool_call kind other with rawInput, session/request_permission (allow / always / reject), result
//   apply               REALLY replaces a text in a file of the session folder (tool_call kind edit, locations, diff):
//                       asks permission in mode "default", writes at once in "acceptEdits", only plans in "plan";
//                       refuses a path outside the session folder. "apply <path>|<find>|<replace>" in the message, or --edit.
// The scenario word is looked for in the LAST text block of the prompt only (the user's message), so a preamble or
// an element description placed before it never triggers one.
#include <windows.h>

#include <algorithm>
#include <condition_variable>
#include <functional>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../../src/strict-json.h"

namespace {
namespace SJ = StrictJson;

std::string Narrow(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(std::size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
bool Exists(const std::wstring& p) { return !p.empty() && GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
void Append(const std::wstring& path, const std::string& text) {
    if (path.empty()) return;
    HANDLE f = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD put = 0;
    WriteFile(f, text.data(), DWORD(text.size()), &put, nullptr);
    CloseHandle(f);
}

struct Options {
    std::wstring log, authFile, envDump;
    std::string edit;  // --edit / FAKE_AGENT_EDIT: "path|find|replace"
    std::string reply; // --reply: the default answer's text (« Ton agent » trials: « (essai) Réponse simulée »)
    std::string crashAt;
    bool silent = false, noImages = false, resume = false, garbage = false, child = false;
    bool claudeLike = false;  // --claude-like: the real Claude adapter's lists ("Default" effort first and current, xhigh, max; a "default" model alias)
    bool codexLike = false;   // --codex-like: the real Codex adapter's modes, instructions and permission requests
    int protocol = 1;
    unsigned readDelay = 0;
    std::string startMode;   // --start-mode
    unsigned newDelay = 0;   // --new-delay
} opt;

// ---------------------------------------------------------------- transport
std::mutex outMu;
void Raw(const std::string& bytes) {
    std::lock_guard<std::mutex> lock(outMu);
    const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    for (std::size_t off = 0; off < bytes.size();) {
        DWORD put = 0;
        if (!WriteFile(out, bytes.data() + off, DWORD(bytes.size() - off), &put, nullptr) || !put) ExitProcess(0);
        off += put;
    }
}
void Send(const SJ::Value& v) { Raw(SJ::Serialize(v) + "\n"); }

std::mutex inMu;
std::condition_variable inCv;
std::deque<std::string> lines;
bool inputClosed = false;
unsigned readDelay = 0;  // set once, consumed by the reader

void ReaderThread() {
    const HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    std::string buffer;
    char chunk[65536];
    for (;;) {
        {
            std::unique_lock<std::mutex> lock(inMu);
            if (readDelay) {
                const unsigned ms = readDelay;
                readDelay = 0;
                lock.unlock();
                Sleep(ms);
            }
        }
        DWORD got = 0;
        if (!ReadFile(in, chunk, sizeof chunk, &got, nullptr) || !got) break;
        buffer.append(chunk, got);
        std::size_t start = 0;
        for (std::size_t nl; (nl = buffer.find('\n', start)) != std::string::npos; start = nl + 1) {
            std::string line = buffer.substr(start, nl - start);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            Append(opt.log, line.substr(0, 2000) + "\n");
            std::lock_guard<std::mutex> lock(inMu);
            lines.push_back(std::move(line));
            inCv.notify_all();
        }
        buffer.erase(0, start);
    }
    std::lock_guard<std::mutex> lock(inMu);
    inputClosed = true;
    inCv.notify_all();
}
// Next line, or false after `timeoutMs` (0 = wait for ever). Exits the process when stdin is closed.
bool NextLine(std::string& out, unsigned timeoutMs) {
    std::unique_lock<std::mutex> lock(inMu);
    const auto ready = [] { return !lines.empty() || inputClosed; };
    if (timeoutMs) {
        if (!inCv.wait_for(lock, std::chrono::milliseconds(timeoutMs), ready)) return false;
    } else {
        inCv.wait(lock, ready);
    }
    if (lines.empty()) ExitProcess(0);  // the client closed our stdin: a well-behaved agent exits
    out = std::move(lines.front());
    lines.pop_front();
    return true;
}

// ---------------------------------------------------------------- JSON helpers
SJ::Value Obj(std::initializer_list<std::pair<const char*, SJ::Value>> members) {
    SJ::Value v = SJ::Value::Obj();
    for (const auto& m : members) v.Set(m.first, m.second);
    return v;
}
SJ::Value Arr(std::initializer_list<SJ::Value> items) {
    SJ::Value v = SJ::Value::Arr();
    for (const auto& i : items) v.Push(i);
    return v;
}
SJ::Value S(const std::string& s) { return SJ::Value::Str(s); }
SJ::Value I(std::int64_t i) { return SJ::Value::Int(i); }
SJ::Value B(bool b) { return SJ::Value::Bool(b); }
std::string Str(const SJ::Value* v, const char* key) {
    const SJ::Value* m = v ? v->Get(key) : nullptr;
    return m && m->IsString() ? m->string : std::string();
}

void Result(const SJ::Value& id, SJ::Value result) { Send(Obj({{"jsonrpc", S("2.0")}, {"id", id}, {"result", std::move(result)}})); }
void Fail(const SJ::Value& id, int code, const std::string& message, SJ::Value data = SJ::Value()) {
    SJ::Value err = Obj({{"code", I(code)}, {"message", S(message)}});
    if (!data.IsNull()) err.Set("data", std::move(data));
    Send(Obj({{"jsonrpc", S("2.0")}, {"id", id}, {"error", std::move(err)}}));
}

// ---------------------------------------------------------------- session state
std::string sessionId, sessionCwd;
std::string mcpServer;   // the first MCP server the client handed to the session (its name titles the « annotations » scenario's calls)
struct McpSpec { std::string name, command; std::vector<std::string> args; std::vector<std::pair<std::string, std::string>> env; };
McpSpec mcpSpec;         // that server whole: « pont-annotations » starts it
std::string mode = "default", model = "sonnet", effort = "medium";
std::string collaboration = "default", developer, promptAll;   // --codex-like: its plan option; the instructions appended at session/new; the whole text of the prompt running
std::string heard;   // everything the session was told so far (instructions + every prompt): a real agent remembers its preamble
bool editsAllowed = false;                                     // --codex-like: « Yes, and don't ask again for these files »
bool CodexMode(const std::string& id) { return id == "read-only" || id == "workspace-write" || id == "agent" || id == "agent-full-access"; }
bool cancelled = false;
std::int64_t nextRequest = 1000;

void Update(SJ::Value update) {
    Send(Obj({{"jsonrpc", S("2.0")}, {"method", S("session/update")},
              {"params", Obj({{"sessionId", S(sessionId)}, {"update", std::move(update)}})}}));
}
void Chunk(const char* kind, const std::string& text) {
    Update(Obj({{"sessionUpdate", S(kind)}, {"content", Obj({{"type", S("text")}, {"text", S(text)}})}, {"messageId", S("m1")}}));
}
SJ::Value Modes() {
    if (opt.codexLike)   // codex-acp 2.6.0 (src/AgentMode.ts)
        return Obj({{"currentModeId", S(mode)},
                    {"availableModes", Arr({Obj({{"id", S("read-only")}, {"name", S("Read-only")}, {"description", S("Requires approval to edit files and access the internet.")}}),
                                            Obj({{"id", S("workspace-write")}, {"name", S("Workspace access")}, {"description", S("Edit workspace files; ask before writing outside the workspace or accessing the network.")}}),
                                            Obj({{"id", S("agent")}, {"name", S("Auto review")}, {"description", S("Only ask for actions detected as potentially unsafe")}}),
                                            Obj({{"id", S("agent-full-access")}, {"name", S("Full access")}, {"description", S("Unrestricted access to the internet and any file on your computer")}})})}});
    if (opt.claudeLike)   // claude-agent-acp 0.107: English names, a 4th mode « auto » (bypassPermissions is never shown by the browser)
        return Obj({{"currentModeId", S(mode)},
                    {"availableModes", Arr({Obj({{"id", S("default")}, {"name", S("Manual")}, {"description", S("Always ask before making changes")}}),
                                            Obj({{"id", S("acceptEdits")}, {"name", S("Accept edits")}, {"description", S("Automatically accept all file edits")}}),
                                            Obj({{"id", S("plan")}, {"name", S("Plan")}, {"description", S("Create a plan before making changes")}}),
                                            Obj({{"id", S("auto")}, {"name", S("Auto")}, {"description", S("Claude handles permission decisions")}})})}});
    return Obj({{"currentModeId", S(mode)},
                {"availableModes", Arr({Obj({{"id", S("default")}, {"name", S("Demander")}, {"description", S("Demande avant chaque modification")}}),
                                        Obj({{"id", S("acceptEdits")}, {"name", S("Auto")}}),
                                        Obj({{"id", S("plan")}, {"name", S("Planifier")}})})}});
}
SJ::Value ModeOptions() {
    if (opt.codexLike)
        return Arr({Obj({{"value", S("read-only")}, {"name", S("Read-only")}}), Obj({{"value", S("workspace-write")}, {"name", S("Workspace access")}}),
                    Obj({{"value", S("agent")}, {"name", S("Auto review")}}), Obj({{"value", S("agent-full-access")}, {"name", S("Full access")}})});
    SJ::Value list = Arr({Obj({{"value", S("default")}, {"name", S("Demander")}}), Obj({{"value", S("acceptEdits")}, {"name", S("Auto")}}),
                          Obj({{"value", S("plan")}, {"name", S("Planifier")}})});
    if (opt.claudeLike && !opt.startMode.empty()) list.Push(Obj({{"value", S("auto")}, {"name", S("Auto")}}));
    return list;
}
SJ::Value ConfigOptions() {
    SJ::Value efforts = Arr({Obj({{"value", S("low")}, {"name", S("Faible")}}), Obj({{"value", S("medium")}, {"name", S("Moyen")}})});
    if (model != "haiku") efforts.Push(Obj({{"value", S("high")}, {"name", S("Élevé")}}));  // Haiku has no high effort
    if (opt.claudeLike) {   // as claude-agent-acp 0.107 says it (build/acp-test/real-claude-as-user.json)
        efforts = Arr({Obj({{"value", S("default")}, {"name", S("Default")}}), Obj({{"value", S("low")}, {"name", S("Low")}}), Obj({{"value", S("medium")}, {"name", S("Medium")}})});
        if (model != "haiku") { efforts.Push(Obj({{"value", S("high")}, {"name", S("High")}})); efforts.Push(Obj({{"value", S("xhigh")}, {"name", S("Xhigh")}})); efforts.Push(Obj({{"value", S("max")}, {"name", S("Max")}})); }
    }
    SJ::Value alias = Obj({{"value", S("default")}, {"name", S("Default (recommended)")}, {"description", S("Sonnet 5.5")}});
    SJ::Value list = Arr({
        Obj({{"id", S("model")}, {"name", S("Modèle")}, {"category", S("model")}, {"type", S("select")}, {"currentValue", S(model)},
             {"options", Arr({Obj({{"group", S("claude")}, {"name", S("Claude")},
                                   {"options", opt.claudeLike ? Arr({std::move(alias), Obj({{"value", S("opus")}, {"name", S("Opus 5.5")}, {"description", S("Le plus capable")}}),
                                                    Obj({{"value", S("sonnet")}, {"name", S("Sonnet 5.5")}}),
                                                    Obj({{"value", S("haiku")}, {"name", S("Haiku 5.5")}}), Obj({{"value", S("sonnet-4")}, {"name", S("Sonnet 4.6")}})}) :
                                                    Arr({Obj({{"value", S("opus")}, {"name", S("Opus 5.5")}, {"description", S("Le plus capable")}}),
                                                    Obj({{"value", S("sonnet")}, {"name", S("Sonnet 5.5")}}),
                                                    Obj({{"value", S("haiku")}, {"name", S("Haiku 5.5")}})})}})})}}),
        Obj({{"id", S("effort")}, {"name", S("Effort")}, {"category", S("thought_level")}, {"type", S("select")}, {"currentValue", S(effort)},
             {"options", std::move(efforts)}}),
        Obj({{"id", S("mode")}, {"name", S("Mode")}, {"category", S("mode")}, {"type", S("select")}, {"currentValue", S(mode)},
             {"options", ModeOptions()}}),
        Obj({{"id", S("fast")}, {"name", S("Rapide")}, {"category", S("model_config")}, {"type", S("boolean")}, {"currentValue", B(false)}}),
    });
    if (opt.codexLike)   // « Planifier » for Codex: an option, not a mode
        list.Push(Obj({{"id", S("collaboration_mode")}, {"name", S("Collaboration mode")}, {"type", S("select")}, {"currentValue", S(collaboration)},
                       {"options", Arr({Obj({{"value", S("default")}, {"name", S("Default")}}), Obj({{"value", S("plan")}, {"name", S("Plan")}})})}}));
    return list;
}
bool SignedIn() { return opt.authFile.empty() || Exists(opt.authFile); }

// A JSON-RPC message handled outside a turn's own logic. Returns the response to request `waitFor` when it comes.
bool Dispatch(const SJ::Value& msg, std::int64_t waitFor, SJ::Value* response);

// Handles incoming messages for `ms`; true when the response to `waitFor` arrived.
bool Pump(unsigned ms, std::int64_t waitFor = -1, SJ::Value* response = nullptr) {
    const DWORD until = GetTickCount() + ms;
    for (;;) {
        const DWORD now = GetTickCount();
        const unsigned left = int(until - now) > 0 ? unsigned(until - now) : 0;
        std::string line;
        if (!NextLine(line, left ? left : 1)) return false;
        SJ::Value msg;
        SJ::Limits limits;
        limits.maxBytes = 64u << 20;
        limits.maxStringBytes = 64u << 20;
        if (!SJ::Parse(line, msg, nullptr, limits) || !msg.IsObject()) continue;
        if (Dispatch(msg, waitFor, response)) return true;
        if (int(until - GetTickCount()) <= 0 && waitFor < 0) return false;
    }
}

void StartChild() {
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    std::wstring cmd = L"\"" + std::wstring(self) + L"\" --sleep";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(self, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        Append(opt.log, "child " + std::to_string(pi.dwProcessId) + "\n");
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

void Crash(int code, const char* why) {
    const std::string text = std::string("fake-agent: ") + why + "\n";
    DWORD put = 0;
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), text.data(), DWORD(text.size()), &put, nullptr);
    ExitProcess(UINT(code));
}

// ---------------------------------------------------------------- a real edit in the project folder
std::wstring Widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(std::size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}
// ---------------------------------------------------------------- « pont-annotations »: the browser's real annotation bridge
std::wstring QuoteArg(const std::wstring& a) {
    if (!a.empty() && a.find_first_of(L" \t\"") == std::wstring::npos) return a;
    std::wstring q = L"\""; std::size_t bs = 0;
    for (wchar_t c : a) {
        if (c == L'\\') { ++bs; continue; }
        q.append(c == L'"' ? bs * 2 + 1 : bs, L'\\'); q += c; bs = 0;
    }
    q.append(bs * 2, L'\\'); q += L'"'; return q;
}
// An MCP server on stdio, one JSON-RPC message per line, as the adapters run the browser's bridge.
class BridgeClient {
public:
    ~BridgeClient() {
        if (in_) CloseHandle(in_);   // its stdin closed: the bridge ends by itself
        if (proc_) { if (WaitForSingleObject(proc_, 3000) != WAIT_OBJECT_0) TerminateProcess(proc_, 1); CloseHandle(proc_); }
        if (out_) CloseHandle(out_);
    }
    bool Start(const McpSpec& s, std::string& why) {
        if (s.command.empty()) { why = "no MCP server was handed to the session"; return false; }
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
        HANDLE inR = nullptr, outW = nullptr;
        if (!CreatePipe(&inR, &in_, &sa, 0) || !CreatePipe(&out_, &outW, &sa, 0)) { why = "pipes " + std::to_string(GetLastError()); return false; }
        SetHandleInformation(in_, HANDLE_FLAG_INHERIT, 0); SetHandleInformation(out_, HANDLE_FLAG_INHERIT, 0);
        const HANDLE nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
        std::wstring cmd = QuoteArg(Widen(s.command));
        for (const auto& a : s.args) cmd += L" " + QuoteArg(Widen(a));
        std::vector<std::wstring> vars;   // ours, then the server's own variables (they win)
        if (wchar_t* block = GetEnvironmentStringsW()) { for (const wchar_t* p = block; *p; p += wcslen(p) + 1) vars.emplace_back(p); FreeEnvironmentStringsW(block); }
        for (const auto& kv : s.env) {
            const std::wstring k = Widen(kv.first) + L"=";
            vars.erase(std::remove_if(vars.begin(), vars.end(), [&](const std::wstring& v) { return _wcsnicmp(v.c_str(), k.c_str(), k.size()) == 0; }), vars.end());
            vars.push_back(k + Widen(kv.second));
        }
        std::wstring env; for (const auto& v : vars) { env += v; env += L'\0'; } env += L'\0';
        STARTUPINFOW si{}; si.cb = sizeof(si); si.dwFlags = STARTF_USESTDHANDLES; si.hStdInput = inR; si.hStdOutput = outW; si.hStdError = nul;
        PROCESS_INFORMATION pi{};
        const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT, env.data(), nullptr, &si, &pi);
        const DWORD err = GetLastError();
        CloseHandle(inR); CloseHandle(outW); if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
        if (!ok) { why = "the bridge did not start (" + std::to_string(err) + ")"; return false; }
        CloseHandle(pi.hThread); proc_ = pi.hProcess; return true;
    }
    bool Write(const SJ::Value& msg) { const std::string line = SJ::Serialize(msg) + "\n"; DWORD put = 0; return WriteFile(in_, line.data(), DWORD(line.size()), &put, nullptr) && put == line.size(); }
    void Notify(const char* method) { Write(Obj({{"jsonrpc", S("2.0")}, {"method", S(method)}})); }
    bool Call(const std::string& method, SJ::Value params, SJ::Value& result, std::string& why) {
        const int id = next_++;
        if (!Write(Obj({{"jsonrpc", S("2.0")}, {"id", I(id)}, {"method", S(method)}, {"params", std::move(params)}}))) { why = "the bridge does not read"; return false; }
        const DWORD until = GetTickCount() + 15000;
        for (;;) {
            for (std::size_t nl; (nl = buf_.find('\n')) != std::string::npos;) {
                const std::string one = buf_.substr(0, nl); buf_.erase(0, nl + 1);
                SJ::Value msg; if (!SJ::Parse(one, msg) || !msg.IsObject()) continue;
                const SJ::Value* mid = msg.Get("id"); if (!mid || !mid->IsNumber() || mid->integer != id) continue;
                if (const SJ::Value* r = msg.Get("result")) { result = *r; return true; }
                why = "JSON-RPC error: " + Str(msg.Get("error"), "message"); return false;
            }
            DWORD avail = 0;
            if (!PeekNamedPipe(out_, nullptr, 0, nullptr, &avail, nullptr)) { why = "the bridge ended"; return false; }
            if (!avail) { if (int(until - GetTickCount()) <= 0) { why = "the bridge did not answer in 15 s"; return false; } Sleep(10); continue; }
            char tmp[8192]; DWORD got = 0;
            if (!ReadFile(out_, tmp, std::min<DWORD>(avail, DWORD(sizeof tmp)), &got, nullptr)) { why = "the bridge ended"; return false; }
            buf_.append(tmp, got);
        }
    }
private:
    HANDLE proc_ = nullptr, in_ = nullptr, out_ = nullptr; std::string buf_; int next_ = 1;
};
// What a real agent does with the open annotations, through the bridge; returns its one-line account (also in --log).
std::string Pont() {
    BridgeClient bridge; std::string why; SJ::Value r;
    if (!bridge.Start(mcpSpec, why)) return "pont: " + why;
    if (!bridge.Call("initialize", Obj({{"protocolVersion", S("2025-06-18")}, {"capabilities", SJ::Value::Obj()},
                                         {"clientInfo", Obj({{"name", S("fake-agent")}, {"version", S("1")}})}}), r, why)) return "pont: initialize: " + why;
    bridge.Notify("notifications/initialized");
    int n = 0;
    // hideError: the bridge's error reported « completed » (an adapter that does not relay isError); Claude's adapter says « failed »
    const auto call = [&](const char* tool, const SJ::Value& args, bool hideError, SJ::Value& structured) -> bool {
        const std::string callId = "pont-" + std::to_string(++n);
        Update(Obj({{"sessionUpdate", S("tool_call")}, {"toolCallId", S(callId)}, {"title", S("mcp__" + mcpSpec.name + "__" + tool)}, {"kind", S("other")},
                    {"status", S("pending")}, {"rawInput", SJ::Value::Obj()}}));
        Pump(40, -1, nullptr);
        Update(Obj({{"sessionUpdate", S("tool_call_update")}, {"toolCallId", S(callId)}, {"status", S("in_progress")}, {"rawInput", args}}));
        SJ::Value res; std::string err;
        const bool ok = bridge.Call("tools/call", Obj({{"name", S(tool)}, {"arguments", args}}), res, err);
        std::string text;
        if (const SJ::Value* c = ok ? res.Get("content") : nullptr; c && c->IsArray()) for (const auto& b : c->items) { if (!text.empty()) text += "\n\n"; text += Str(&b, "text"); }
        if (!ok) text = err;
        const SJ::Value* e = ok ? res.Get("isError") : nullptr; const bool isError = !ok || (e && e->IsBool() && e->boolean);
        std::string one = text.substr(0, 200); for (auto& ch : one) if (ch == '\n' || ch == '\r') ch = ' ';
        Append(opt.log, "pont " + std::string(tool) + (isError ? " error " : " ok ") + one + "\n");
        Update(Obj({{"sessionUpdate", S("tool_call_update")}, {"toolCallId", S(callId)}, {"status", S(isError && !hideError ? "failed" : "completed")},
                    {"content", Arr({Obj({{"type", S("content")}, {"content", Obj({{"type", S("text")}, {"text", S(text)}})}})})}}));
        Pump(80, -1, nullptr);
        const SJ::Value* s = ok ? res.Get("structuredContent") : nullptr; structured = s ? *s : SJ::Value();
        return !isError;
    };
    SJ::Value list;
    if (!call("browser_annotations_list", Obj({{"status", S("open")}}), false, list)) return "pont: the list failed";
    std::vector<std::string> ids;
    if (const SJ::Value* a = list.Get("annotations"); a && a->IsArray()) for (const auto& x : a->items) if (ids.size() < 4 && !Str(&x, "id").empty()) ids.push_back(Str(&x, "id"));
    if (ids.empty()) return "pont: no open annotation";
    static const char* const outcome[] = {"resolved", "needs_info", "dismissed"};
    static const char* const summary[] = {"Bouton align\xC3\xA9 \xC3\xA0 droite.", "Quel bouton ?", "Hors de ce projet !"};
    int done = 0;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        SJ::Value got, claim, end;
        if (i == 0) call("browser_annotation_get", Obj({{"id", S(ids[i])}}), false, got);
        if (!call("browser_annotation_claim", Obj({{"id", S(ids[i])}, {"agent_label", S("Faux agent")}}), false, claim)) continue;
        const std::string token = Str(&claim, "claim_token");
        if (i + 1 < ids.size() && i < 3) {   // the last one is given back
            if (call("browser_annotation_resolve", Obj({{"id", S(ids[i])}, {"claim_token", S(token)}, {"outcome", S(outcome[i])}, {"summary", S(summary[i])}}), false, end)) ++done;
        } else {
            if (call("browser_annotation_release", Obj({{"id", S(ids[i])}, {"claim_token", S(token)}, {"reason", S("Introuvable dans le code.")}}), false, end)) ++done;
            // then resolved with its old token: the bridge's error — counted, it would turn « given back » into « done »
            call("browser_annotation_resolve", Obj({{"id", S(ids[i])}, {"claim_token", S(token)}, {"outcome", S("resolved")}, {"summary", S("Fait.")}}), true, end);
        }
    }
    return "pont: " + std::to_string(done) + " / " + std::to_string(ids.size());
}
// The absolute path of `relative` inside the session folder, or "" when it would leave it.
std::wstring InsideProject(const std::string& relative) {
    const std::wstring rel = Widen(relative);
    if (rel.empty() || sessionCwd.empty() || rel[0] == L'\\' || rel[0] == L'/' || rel.find(L':') != std::wstring::npos) return {};
    wchar_t full[4096], root[4096];
    const DWORD n = GetFullPathNameW((Widen(sessionCwd) + L"\\" + rel).c_str(), 4096, full, nullptr);
    const DWORD r = GetFullPathNameW(Widen(sessionCwd).c_str(), 4096, root, nullptr);
    if (!n || n >= 4096 || !r || r >= 4096) return {};
    std::wstring base(root, r);
    if (base.back() != L'\\') base += L'\\';
    if (n <= base.size() || _wcsnicmp(full, base.c_str(), base.size()) != 0) return {};
    return std::wstring(full, n);
}
bool ReadWhole(const std::wstring& path, std::string& out) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    char b[65536];
    DWORD got = 0;
    out.clear();
    while (ReadFile(f, b, sizeof b, &got, nullptr) && got) out.append(b, got);
    CloseHandle(f);
    return true;
}
bool WriteWhole(const std::wstring& path, const std::string& data) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    const bool ok = WriteFile(f, data.data(), DWORD(data.size()), &put, nullptr) && put == data.size();
    CloseHandle(f);
    return ok;
}
// "apply": really replaces a text in a file of the session folder, like an agent's Edit tool. `spec` is
// "<path relative to the session folder>|<text to find>|<replacement>". In the mode "default" the edit waits for a
// permission (with the diff); in "acceptEdits" it is done at once; in "plan" nothing is written.
void Apply(const std::string& spec, const std::function<void(const char*)>& end) {
    const std::size_t bar1 = spec.find('|'), bar2 = bar1 == std::string::npos ? bar1 : spec.find('|', bar1 + 1);
    if (bar2 == std::string::npos) {
        Chunk("agent_message_chunk", "apply: no edit configured (FAKE_AGENT_EDIT=path|find|replace)");
        return end("end_turn");
    }
    const std::string relative = spec.substr(0, bar1), find = spec.substr(bar1 + 1, bar2 - bar1 - 1), replacement = spec.substr(bar2 + 1);
    const std::wstring path = InsideProject(relative);
    const std::string shown = path.empty() ? relative : Narrow(path);
    const auto call = [&](const char* status, SJ::Value content, std::int64_t line) {
        SJ::Value location = Obj({{"path", S(shown)}});
        if (line > 0) location.Set("line", I(line));
        return Obj({{"toolCallId", S("edit-" + std::to_string(nextRequest))}, {"title", S("Modifier " + relative)}, {"kind", S("edit")}, {"status", S(status)},
                    {"content", std::move(content)}, {"locations", Arr({std::move(location)})},
                    {"rawInput", Obj({{"file_path", S(shown)}, {"old_string", S(find)}, {"new_string", S(replacement)}})}});
    };
    const auto refuse = [&](const std::string& why) {
        SJ::Value update = call("failed", Arr({Obj({{"type", S("content")}, {"content", Obj({{"type", S("text")}, {"text", S(why)}})}})}), 0);
        update.Set("sessionUpdate", S("tool_call"));
        Update(std::move(update));
        Chunk("agent_message_chunk", "apply: " + why);
        end("end_turn");
    };
    std::string before;
    if (path.empty()) return refuse("refused, the path leaves the project folder");
    if (!ReadWhole(path, before)) return refuse("cannot read " + relative);
    const std::size_t at = find.empty() ? std::string::npos : before.find(find);
    if (at == std::string::npos) return refuse("text not found in " + relative);
    const std::string after = before.substr(0, at) + replacement + before.substr(at + find.size());
    std::int64_t line = 1;
    for (std::size_t i = 0; i < at; ++i) line += before[i] == '\n';
    const SJ::Value diff = Obj({{"type", S("diff")}, {"path", S(shown)}, {"oldText", S(before)}, {"newText", S(after)}});
    if (mode == "plan" || (opt.codexLike && collaboration == "plan")) {
        Update(Obj({{"sessionUpdate", S("plan")},
                    {"entries", Arr({Obj({{"content", S("Remplacer « " + find + " » par « " + replacement + " » dans " + relative)}, {"priority", S("medium")},
                                          {"status", S("pending")}})})}}));
        Chunk("agent_message_chunk", "Plan prêt, rien n'a été modifié.");
        return end("end_turn");
    }
    // The real Codex in « read-only » (lot 5's trial, 24 Nov 2026): told nothing about approvals it does not try the edit —
    // no tool call, no permission request — and answers that the project is read-only.
    const bool codexAsks = opt.codexLike && mode == "read-only" && !editsAllowed;
    if (codexAsks && developer.find("do not refuse") == std::string::npos && promptAll.find("do not refuse") == std::string::npos) {
        Append(opt.log, "codex read-only: refused without asking\n");
        Chunk("agent_message_chunk", "L'accès au projet est en lecture seule, donc je n'ai pas pu modifier " + relative + ".");
        return end("end_turn");
    }
    SJ::Value started = call("pending", Arr({diff}), line);
    const std::string callId = started.Get("toolCallId")->string;
    started.Set("sessionUpdate", S("tool_call"));
    Update(std::move(started));
    const auto update = [&](const char* status) {
        Update(Obj({{"sessionUpdate", S("tool_call_update")}, {"toolCallId", S(callId)}, {"status", S(status)}}));
    };
    if (mode == "default" || codexAsks) {
        const std::int64_t request = nextRequest++;
        SJ::Value asked = call("pending", Arr({diff}), line);
        asked.Set("toolCallId", S(callId));
        if (codexAsks) asked.Set("title", S("Edit files"));   // codex-acp: FileChangeReporter.permission, « Make edits? »
        // codex-acp 2.6.0, fileChangeDecisionOptions(): accept / acceptForSession / cancel
        SJ::Value options = codexAsks ? Arr({Obj({{"optionId", S("allow_once")}, {"name", S("Yes, proceed")}, {"kind", S("allow_once")}}),
                                             Obj({{"optionId", S("allow_for_session")}, {"name", S("Yes, and don't ask again for these files")}, {"kind", S("allow_always")}}),
                                             Obj({{"optionId", S("cancel")}, {"name", S("No, and tell Codex what to do differently")}, {"kind", S("reject_once")}})})
                                      : Arr({Obj({{"optionId", S("allow")}, {"name", S("Autoriser")}, {"kind", S("allow_once")}}),
                                             Obj({{"optionId", S("always")}, {"name", S("Toujours autoriser")}, {"kind", S("allow_always")}}),
                                             Obj({{"optionId", S("reject")}, {"name", S("Refuser")}, {"kind", S("reject_once")}})});
        Send(Obj({{"jsonrpc", S("2.0")}, {"id", I(request)}, {"method", S("session/request_permission")},
                  {"params", Obj({{"sessionId", S(sessionId)}, {"toolCall", std::move(asked)}, {"options", std::move(options)}})}}));
        SJ::Value response;
        while (!Pump(1000, request, &response)) {}
        const SJ::Value* outcome = response.Get("outcome");
        const std::string option = Str(outcome, "optionId");
        if (Str(outcome, "outcome") != "selected") {
            update("failed");
            Pump(300);
            cancelled = true;
            return end("cancelled");
        }
        if (option == "reject" || option == "cancel") {
            update("failed");
            Chunk("agent_message_chunk", "D'accord, je n'ai rien modifié.");
            return end("end_turn");
        }
        if (option == "always") mode = "acceptEdits";  // like "always allow": the next edits do not ask
        if (option == "allow_for_session") editsAllowed = true;
    } else {
        ++nextRequest;
    }
    update("in_progress");
    Pump(20);
    if (!WriteWhole(path, after)) {
        update("failed");
        Chunk("agent_message_chunk", "apply: cannot write " + relative);
        return end("end_turn");
    }
    Append(opt.log, "applied " + relative + "\n");
    Update(Obj({{"sessionUpdate", S("tool_call_update")}, {"toolCallId", S(callId)}, {"status", S("completed")}, {"title", S("Modifié " + relative)},
                {"content", Arr({diff})}, {"locations", Arr({Obj({{"path", S(shown)}, {"line", I(line)}})})}}));
    // What a real agent says about the page (annotation mode, Dec 2026): told that the page « reloads by itself », it ended
    // with « the page reloads, the change is visible » though it never saw the page. Told it cannot see the page
    // (ChatPrompt::PageRule), it says what it changed and, plainly, how to see it.
    std::string answer = "C'est fait : « " + find + " » remplacé par « " + replacement + " » dans " + relative + ".";
    if (heard.find("reloads by itself") != std::string::npos) { answer += " La page se recharge d'elle-même : le changement est visible."; Append(opt.log, "page claim: reloaded\n"); }
    else if (heard.find("never say that the page reloaded") != std::string::npos) { answer += " Si la page ne le montre pas, rechargez-la."; Append(opt.log, "page claim: none\n"); }
    Chunk("agent_message_chunk", answer);
    Update(Obj({{"sessionUpdate", S("usage_update")}, {"used", I(2345)}, {"size", I(200000)}}));
    end("end_turn");
}

// ---------------------------------------------------------------- realistic turns ("vrai-*")
// What a real agent sends, in French: short announcements before each action, then the answer, streamed in small uneven
// chunks (a chunk may end in the middle of a word, an address or a code fence: the page must not care).
void Stream(const std::string& text, unsigned every = 12) {
    static const std::size_t sizes[] = {7, 13, 5, 19, 11, 23, 3, 17};
    std::size_t at = 0, k = 0;
    while (at < text.size() && !cancelled) {
        std::size_t n = std::min(sizes[k++ % 8], text.size() - at);
        while (at + n < text.size() && (static_cast<unsigned char>(text[at + n]) & 0xC0) == 0x80) ++n;  // never cut a UTF-8 character
        Chunk("agent_message_chunk", text.substr(at, n));
        at += n;
        Pump(every);
    }
}
const char* const kLongAnswer =
    "C'est fait. J'ai agrandi l'espacement entre les deux boutons du héros et vérifié le rendu.\n\n"
    "## Ce qui a changé\n\n"
    "- `styles/landing.css` : `gap` passe de **4 px** à **8 px** dans `.hero-actions` ;\n"
    "- rien d'autre n'a bougé (les couleurs, les tailles de police et les marges restent les mêmes) ;\n"
    "- la page se recharge toute seule : http://127.0.0.1:5183/\n\n"
    "### Fichiers\n\n"
    "1. file:///C:/projet/styles/landing.css\n"
    "2. https://example.test/docs/flex-gap?x=1&y=2#exemple\n"
    "3. www.example.test/guide (adresse sans protocole)\n\n"
    "| Propriété | Avant | Après |\n|---|---|---|\n| gap | 4px | 8px |\n| padding | 12px 16px | 12px 16px |\n\n"
    "```css\n.hero-actions {\n  display: flex;\n  gap: 8px; /* était 4px */\n}\n```\n\n"
    "> Astuce : si l'écart paraît trop grand sur mobile, on peut le réduire sous 480 px avec une requête média.\n\n"
    "```js\nconst actions = document.querySelector('.hero-actions');\nconsole.log(getComputedStyle(actions).gap); // « 8px »\n```\n\n"
    "Dites-moi si vous voulez le même espacement ailleurs (par exemple dans `div.plans`).";

// « compact » (chat compact B and its 11 cases): a long, realistic turn to watch the live thread advance and fold, then the
// chips — an announcement, 6 files read, 2 searches, a web page, a second announcement, 2 real edits of the site copy, an
// edit that ASKS for the user's agreement (refuse it to see « Modification refusée »), a new file with a long name, a real
// move (src/CartSummary.jsx ↔ src/cart/CartSummary.jsx, so a second run moves it back), an external tool, a build that
// fails then passes, a test that fails, then the answer. Each step takes a little time: « Arrêter » during an edit shows the
// stopped turn. Only files inside the project folder are touched.
void Compact(const std::function<void(const char*)>& end, bool trial = false) {
    const auto inside = [](const std::string& rel) { const std::wstring p = InsideProject(rel); return p.empty() ? rel : Narrow(p); };
    int n = 0;
    const auto wait = [&](unsigned ms) { for (unsigned waited = 0; waited < ms && !cancelled; waited += 50) Pump(50); };
    const auto step = [&](const std::string& title, const char* kind, std::vector<std::string> rels, SJ::Value raw, unsigned ms, const char* status = "in_progress") {
        const std::string call = "compact-" + std::to_string(++n);
        SJ::Value t = Obj({{"sessionUpdate", S("tool_call")}, {"toolCallId", S(call)}, {"title", S(title)}, {"kind", S(kind)}, {"status", S(status)}});
        if (!rels.empty()) { SJ::Value ls = SJ::Value::Arr(); for (const auto& r : rels) ls.Push(Obj({{"path", S(inside(r))}})); t.Set("locations", std::move(ls)); }
        if (raw.IsObject()) t.Set("rawInput", std::move(raw));
        Update(std::move(t));
        wait(ms);
        return call;
    };
    const auto set = [&](const std::string& call, const char* to) { Update(Obj({{"sessionUpdate", S("tool_call_update")}, {"toolCallId", S(call)}, {"status", S(cancelled ? "failed" : to)}})); };
    const auto done = [&](const std::string& call) { set(call, "completed"); };
    // a real edit: one line changed, one comment line added (real per-file +/− in the host's changes)
    const auto edit = [&](const std::string& rel, unsigned ms) {
        const std::wstring path = InsideProject(rel);
        std::string before;
        if (path.empty() || !ReadWhole(path, before)) return;
        const bool css = rel.find(".css") != std::string::npos;
        const std::string note = css ? "/* espacement du thème */" : "// espacement du thème";
        std::size_t at = before.find(css ? "px" : "className");
        if (at == std::string::npos) at = 0;
        const std::size_t lineEnd = before.find('\n', at);
        const std::size_t cut = lineEnd == std::string::npos ? before.size() : lineEnd;
        const std::size_t cr = cut > 0 && before[cut - 1] == '\r' ? cut - 1 : cut;
        const std::string after = before.substr(0, cr) + " " + note + before.substr(cr) + (before.size() && before.back() != '\n' ? "\n" : "") + note + "\n";
        const std::string call = step("Edit " + rel, "edit", {rel}, Obj({{"file_path", S(Narrow(path))}}), ms);
        if (cancelled) { set(call, "failed"); return; }
        WriteWhole(path, after);
        Update(Obj({{"sessionUpdate", S("tool_call_update")}, {"toolCallId", S(call)}, {"status", S("completed")},
                    {"content", Arr({Obj({{"type", S("diff")}, {"path", S(Narrow(path))}, {"oldText", S(before)}, {"newText", S(after)}})})}}));
    };
    Stream("Je regarde d'abord comment la page est construite. ");
    for (const char* rel : {"index.html", "landing.html", "app.js", "styles/checkout.css", "styles/landing.css", "src/CartButton.jsx"}) {
        done(step(std::string("Read ") + rel, "read", {rel}, Obj({{"file_path", S(inside(rel))}}), 400));
        if (cancelled) return end("cancelled");
    }
    done(step("Grep margin", "search", {}, Obj({{"pattern", S("margin")}, {"path", S(inside("styles"))}}), 450));
    done(step("Glob *.jsx", "search", {}, Obj({{"pattern", S("*.jsx")}, {"path", S(inside("src"))}}), 450));
    done(step("Fetch https://developer.mozilla.org/fr/docs/Web/CSS/margin", "fetch", {}, Obj({{"url", S("https://developer.mozilla.org/fr/docs/Web/CSS/margin")}}), 500));
    if (cancelled) return end("cancelled");
    Stream("Les espacements sont écrits en dur. Je les remplace par des variables. ");
    edit("styles/checkout.css", 1200);
    edit("styles/landing.css", 1200);
    if (cancelled) return end("cancelled");
    // an edit that asks: « Refuser » shows the refused step (cas 5 · 4), « Autoriser » makes it
    Stream("Le bouton du panier a encore une marge fixe. Je la remplace. ");
    {
        const std::string rel = "src/CartButton.jsx";
        const std::wstring path = InsideProject(rel);
        const std::string call = step("Edit " + rel, "edit", {rel}, Obj({{"file_path", S(inside(rel))}}), 50, "pending");
        const std::int64_t request = nextRequest++;
        Send(Obj({{"jsonrpc", S("2.0")}, {"id", I(request)}, {"method", S("session/request_permission")},
                  {"params", Obj({{"sessionId", S(sessionId)},
                                  {"toolCall", Obj({{"toolCallId", S(call)}, {"title", S("Edit " + rel)}, {"kind", S("edit")}, {"locations", Arr({Obj({{"path", S(inside(rel))}})})}})},
                                  {"options", Arr({Obj({{"optionId", S("allow")}, {"name", S("Autoriser")}, {"kind", S("allow_once")}}),
                                                   Obj({{"optionId", S("reject")}, {"name", S("Refuser")}, {"kind", S("reject_once")}})})}})}}));
        SJ::Value response;
        while (!Pump(1000, request, &response)) {}
        const SJ::Value* outcome = response.Get("outcome");
        if (Str(outcome, "outcome") != "selected") { set(call, "failed"); Pump(300); cancelled = true; return end("cancelled"); }
        if (Str(outcome, "optionId") == "reject") { set(call, "failed"); Stream("D'accord, je garde sa marge. Je règle seulement le reste. "); }
        else if (!path.empty()) {
            std::string before; ReadWhole(path, before);
            set(call, "in_progress"); wait(600);
            const std::string after = before + "// espacement du thème\n";
            WriteWhole(path, after);
            Update(Obj({{"sessionUpdate", S("tool_call_update")}, {"toolCallId", S(call)}, {"status", S("completed")},
                        {"content", Arr({Obj({{"type", S("diff")}, {"path", S(Narrow(path))}, {"oldText", S(before)}, {"newText", S(after)}})})}}));
        }
    }
    if (cancelled) return end("cancelled");
    // a new file with a long name (cas 7: cut in the middle)
    {
        const std::string rel = "styles/CheckoutShippingAddressFormValidation.module.css";
        const std::wstring path = InsideProject(rel);
        std::string before; const bool existed = !path.empty() && ReadWhole(path, before);
        const std::string after = before + ".adresse { gap: var(--space-4); }\n";
        const std::string call = step("Write " + rel, "edit", {rel}, Obj({{"file_path", S(inside(rel))}}), 900);
        if (cancelled) { set(call, "failed"); return end("cancelled"); }
        if (!path.empty()) WriteWhole(path, after);
        Update(Obj({{"sessionUpdate", S("tool_call_update")}, {"toolCallId", S(call)}, {"status", S("completed")},
                    {"content", Arr({Obj({{"type", S("diff")}, {"path", S(inside(rel))}, {"oldText", existed ? S(before) : SJ::Value()}, {"newText", S(after)}})})}}));
    }
    if (trial) {   // « suite »: an image changed — no preview, so « Ouvrir le fichier » in « Voir les changements »
        const std::string rel = "images/badge-paiement.png";
        const std::wstring path = InsideProject(rel);
        const std::string call = step("Write " + rel, "edit", {rel}, Obj({{"file_path", S(inside(rel))}}), 600);
        if (cancelled) { set(call, "failed"); return end("cancelled"); }
        static const unsigned char png[] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 0, 0, 0, 0x0D, 'I', 'H', 'D', 'R', 0, 0, 0, 1, 0, 0, 0, 1, 8, 6, 0, 0, 0, 0x1F, 0x15, 0xC4, 0x89,
                                            0, 0, 0, 0x0D, 'I', 'D', 'A', 'T', 0x78, 0x9C, 0x63, 0xF8, 0xCF, 0xC0, 0xF0, 0x1F, 0, 0x05, 0x00, 0x01, 0xFF, 0x89, 0x99, 0x3D, 0x1D,
                                            0, 0, 0, 0, 'I', 'E', 'N', 'D', 0xAE, 0x42, 0x60, 0x82};
        if (!path.empty()) { CreateDirectoryW(path.substr(0, path.find_last_of(L'\\')).c_str(), nullptr); WriteWhole(path, std::string(reinterpret_cast<const char*>(png), sizeof png)); }
        done(call);
    }
    // a real move (cas 10: one of the modified files, « déplacé »), back and forth between two runs
    {
        std::string from = "src/CartSummary.jsx", to = "src/cart/CartSummary.jsx";
        std::string probe;
        if (!ReadWhole(InsideProject(from), probe)) std::swap(from, to);
        const std::wstring a = InsideProject(from), b = InsideProject(to);
        const std::string call = step("Move " + from, "move", {from, to}, Obj({{"source", S(inside(from))}, {"destination", S(inside(to))}}), 800);
        if (cancelled) { set(call, "failed"); return end("cancelled"); }
        if (!a.empty() && !b.empty()) { CreateDirectoryW(b.substr(0, b.find_last_of(L'\\')).c_str(), nullptr); MoveFileW(a.c_str(), b.c_str()); }
        done(call);
    }
    // an external tool (cas 10), then the commands: a build that fails then passes, a test that fails (cas 5 · 5)
    done(step("mcp__browser-annotations-preview__browser_page_capture", "other", {}, SJ::Value(), 600));
    set(step("npm run build", "execute", {}, Obj({{"command", S("npm run build")}}), 700), "failed");
    Stream("Le build bloque sur un import. Je le corrige et je relance. ");
    done(step("npm run build", "execute", {}, Obj({{"command", S("npm run build")}}), 800));
    if (trial) {   // « suite »: the failed test says why (its reason in the step's bubble)
        const std::string call = step("npm test", "execute", {}, Obj({{"command", S("npm test")}}), 900);
        Update(Obj({{"sessionUpdate", S("tool_call_update")}, {"toolCallId", S(call)}, {"status", S("failed")},
                    {"content", Arr({Obj({{"type", S("content")}, {"content", Obj({{"type", S("text")}, {"text", S("Le test du panier attend encore l'ancienne marge de 16px.")}})}})})}}));
    } else set(step("npm test", "execute", {}, Obj({{"command", S("npm test")}}), 900), "failed");
    if (cancelled) return end("cancelled");
    Stream("C'est fait. Les espacements des styles et des composants suivent maintenant les variables du thème ; un test du panier échoue encore, il attend l'ancienne marge.");
    Update(Obj({{"sessionUpdate", S("usage_update")}, {"used", I(6543)}, {"size", I(200000)}}));
    end("end_turn");
}

void Realistic(const SJ::Value& id, const std::string& text, const std::function<void(const char*)>& end) {
    const auto has = [&](const char* word) { return text.find(word) != std::string::npos; };
    const std::string file = sessionCwd.empty() ? std::string("C:\\projet\\styles\\landing.css") : sessionCwd + "\\styles\\landing.css";
    const auto tool = [&](const std::string& call, const char* title, const char* kind, const char* status) {
        Update(Obj({{"sessionUpdate", S("tool_call")}, {"toolCallId", S(call)}, {"title", S(title)}, {"kind", S(kind)}, {"status", S(status)},
                    {"locations", Arr({Obj({{"path", S(file)}})})}}));
    };
    const auto status = [&](const std::string& call, const char* to) {
        Update(Obj({{"sessionUpdate", S("tool_call_update")}, {"toolCallId", S(call)}, {"status", S(to)}}));
    };
    const auto usage = [&] { Update(Obj({{"sessionUpdate", S("usage_update")}, {"used", I(4321)}, {"size", I(200000)}})); };
    const SJ::Value diff = Obj({{"type", S("diff")}, {"path", S(file)}, {"oldText", S(".hero-actions {\n  display: flex;\n  gap: 4px;\n}\n")},
                                {"newText", S(".hero-actions {\n  display: flex;\n  gap: 8px;\n}\n")}});
    if (has("vrai-sourd")) {   // review M1: an agent that never answers the cancel (the host must give up on its own)
        for (int i = 0; i < 300; ++i) {
            Chunk("agent_message_chunk", i ? "… " : "Je travaille. ");
            Pump(200);
        }
        Result(id, Obj({{"stopReason", S("end_turn")}}));
        return;
    }
    if (has("vrai-surcharge")) {
        Stream("Je regarde le fichier de styles. ");
        Pump(300);
        Fail(id, -32603, "Internal error",
             Obj({{"details", S("API Error: 529 {\"type\":\"error\",\"error\":{\"type\":\"overloaded_error\",\"message\":\"Overloaded\"}}")}}));
        return;
    }
    if (has("vrai-lent")) {
        Pump(2500);
        if (cancelled) return end("cancelled");
        Stream("Je cherche la règle qui fixe l'espacement. ");
        tool("call-lent", "Lire styles/landing.css", "read", "in_progress");
        for (int i = 0; i < 30 && !cancelled; ++i) Pump(100);
        status("call-lent", cancelled ? "failed" : "completed");
        if (cancelled) return end("cancelled");
        Stream("C'est fait : j'ai trouvé la règle, rien d'autre à changer.");
        return end("end_turn");
    }
    if (has("vrai-erreur-outil")) {
        Stream("Je lis le fichier de styles. ");
        tool("call-e1", "Lire styles/landing.scss", "read", "in_progress");
        Pump(500);
        Update(Obj({{"sessionUpdate", S("tool_call_update")}, {"toolCallId", S("call-e1")}, {"status", S("failed")},
                    {"content", Arr({Obj({{"type", S("content")}, {"content", Obj({{"type", S("text")}, {"text", S("Fichier introuvable")}})}})})}}));
        Stream("Ce fichier n'existe pas, je regarde la feuille CSS à la place. ");
        tool("call-e2", "Lire styles/landing.css", "read", "in_progress");
        Pump(500);
        status("call-e2", "completed");
        Stream("Voilà : l'espacement vient de `.hero-actions` dans `styles/landing.css`.");
        usage();
        return end("end_turn");
    }
    if (has("vrai-adresse")) {
        Stream("Voici les adresses : http://127.0.0.1:5183/ puis file:///C:/projet/styles/landing.css, et aussi "
               "https://example.test/a_(b)?x=1&y=2. Une adresse en fin de phrase https://example.test/fin.");
        return end("end_turn");
    }
    if (has("vrai-code")) {
        Stream("Trois blocs de code :\n\n```css\n.hero { padding: 24px; }\n```\n\n```html\n<div class=\"hero-actions\"><a href=\"#\">Essayer</a></div>\n```\n\n"
               "```js\nconst s = `gap: ${8}px`; // des `accents graves` dans le code\n" + std::string(260, 'x') + "\n```\n\nFin.");
        return end("end_turn");
    }
    if (has("vrai-markdown")) {
        Stream(kLongAnswer);
        usage();
        return end("end_turn");
    }
    if (has("vrai-autorisation")) {
        Stream("Je vais modifier l'espacement dans la feuille de styles. ");
        Pump(200);
        if (!opt.edit.empty()) return Apply(opt.edit, end);
        if (mode == "plan") {
            Update(Obj({{"sessionUpdate", S("plan")}, {"entries", Arr({Obj({{"content", S("Passer gap à 8px dans .hero-actions")}, {"priority", S("medium")},
                                                                               {"status", S("pending")}})})}}));
            Stream("Plan prêt, rien n'a été modifié.");
            return end("end_turn");
        }
        tool("call-p", "Modifier styles/landing.css", "edit", "pending");
        if (mode == "default") {
            const std::int64_t request = nextRequest++;
            Send(Obj({{"jsonrpc", S("2.0")}, {"id", I(request)}, {"method", S("session/request_permission")},
                      {"params", Obj({{"sessionId", S(sessionId)},
                                      {"toolCall", Obj({{"toolCallId", S("call-p")}, {"title", S("Modifier styles/landing.css")}, {"kind", S("edit")},
                                                        {"content", Arr({diff})}, {"locations", Arr({Obj({{"path", S(file)}})})}})},
                                      {"options", Arr({Obj({{"optionId", S("allow")}, {"name", S("Autoriser")}, {"kind", S("allow_once")}}),
                                                       Obj({{"optionId", S("always")}, {"name", S("Toujours autoriser")}, {"kind", S("allow_always")}}),
                                                       Obj({{"optionId", S("reject")}, {"name", S("Refuser")}, {"kind", S("reject_once")}})})}})}}));
            SJ::Value response;
            while (!Pump(1000, request, &response)) {}
            const SJ::Value* outcome = response.Get("outcome");
            const std::string option = Str(outcome, "optionId");
            Append(opt.log, "permission-outcome " + Str(outcome, "outcome") + " " + option + "\n");
            if (Str(outcome, "outcome") != "selected") {
                status("call-p", "failed");
                Pump(300);
                cancelled = true;
                return end("cancelled");
            }
            if (option == "reject") {
                status("call-p", "failed");
                Stream("D'accord, je n'ai rien modifié.");
                return end("end_turn");
            }
            if (option == "always") mode = "acceptEdits";
        }
        status("call-p", "in_progress");
        Pump(200);
        Update(Obj({{"sessionUpdate", S("tool_call_update")}, {"toolCallId", S("call-p")}, {"status", S("completed")}, {"title", S("Modifié styles/landing.css")},
                    {"content", Arr({diff})}}));
        Stream("C'est fait : l'espacement passe de 4 px à 8 px.");
        usage();
        return end("end_turn");
    }
    // vrai-tour (and any other vrai-* word): the whole thing
    Stream("Je regarde d'abord les styles du héros. ");
    tool("call-t1", "Lire styles/landing.css", "read", "in_progress");
    Pump(700);
    status("call-t1", "completed");
    Stream("J'agrandis l'espacement entre les boutons. ");
    tool("call-t2", "Modifier styles/landing.css", "edit", "in_progress");
    Pump(700);
    Update(Obj({{"sessionUpdate", S("tool_call_update")}, {"toolCallId", S("call-t2")}, {"status", S("completed")}, {"title", S("Modifié styles/landing.css")},
                {"content", Arr({diff})}}));
    Pump(200);
    Stream(kLongAnswer);
    usage();
    end("end_turn");
}

// ---------------------------------------------------------------- the turn
void Prompt(const SJ::Value& id, const SJ::Value* params) {
    if (opt.crashAt == "prompt") Crash(3, "crash at prompt");
    std::string text, all;
    std::size_t imageBytes = 0, links = 0;
    if (const SJ::Value* blocks = params ? params->Get("prompt") : nullptr)
        for (const SJ::Value& b : blocks->items) {
            const std::string type = Str(&b, "type");
            if (type == "text") {
                text = Str(&b, "text") + "\n";  // scenarios are chosen in the LAST text block: the user's own message
                all += text;
            }
            else if (type == "image") imageBytes += Str(&b, "data").size();
            else if (type == "resource_link") ++links;
        }
    cancelled = false;
    promptAll = all; heard += all;
    {   // the user's own message as received (the last text block, one line): what the tests read back (V1.2: the note's text)
        std::string one = text; for (auto& c : one) if (c == '\n' || c == '\r') c = ' ';
        Append(opt.log, "prompt-text " + one.substr(0, 2000) + "\n");
    }
    const auto has = [&](const char* word) { return text.find(word) != std::string::npos; };
    const auto end = [&](const char* reason) { Result(id, Obj({{"stopReason", S(cancelled ? "cancelled" : reason)}})); };

    if (has("pont-annotations")) {   // the real annotation bridge (see Pont)
        const std::string said = Pont(); Append(opt.log, said + "\n");
        Chunk("agent_message_chunk", said);
        return end("end_turn");
    }
    if (has("mcptool ")) {   // first: its title, arguments and result are free text and must not pick another scenario
        // "mcptool <title>|<arguments as JSON>[|<result text>]": an MCP tool asked for by its raw name, as the real adapters
        // title it (Claude Code "mcp__<server>__<tool>", Codex "mcp.<server>.<tool>"), with its arguments in rawInput.
        // Several calls in one turn: specs separated by ";;" (a part "wait <ms>" pauses between two calls).
        const std::size_t at = text.find("mcptool "); const std::string all = text.substr(at + 8, text.find('\n', at) - at - 8);
        std::string option;
        for (std::size_t from = 0; from <= all.size();) {
            const std::size_t sep = all.find(";;", from);
            const std::string spec = all.substr(from, sep == std::string::npos ? std::string::npos : sep - from);
            from = sep == std::string::npos ? all.size() + 1 : sep + 2;
            if (spec.empty()) continue;
            if (spec.rfind("wait ", 0) == 0) { Pump(std::min(10000, std::max(0, atoi(spec.c_str() + 5)))); continue; }
            const std::size_t bar1 = spec.find('|'), bar2 = bar1 == std::string::npos ? bar1 : spec.find('|', bar1 + 1);
            const std::string title = spec.substr(0, bar1);
            const std::string argsText = bar1 == std::string::npos ? "{}" : spec.substr(bar1 + 1, bar2 == std::string::npos ? std::string::npos : bar2 - bar1 - 1);
            const std::string result = bar2 == std::string::npos ? "{\"ok\":true}" : spec.substr(bar2 + 1);
            SJ::Value args;
            if (!SJ::Parse(argsText, args)) args = SJ::Value::Obj();
            const std::string callId = "mcp-" + std::to_string(nextRequest);
            const auto call = [&](const char* status) {
                return Obj({{"toolCallId", S(callId)}, {"title", S(title)}, {"kind", S("other")}, {"status", S(status)}, {"rawInput", args}});
            };
            SJ::Value started = call("pending");
            started.Set("sessionUpdate", S("tool_call"));
            Update(std::move(started));
            const std::int64_t request = nextRequest++;
            Send(Obj({{"jsonrpc", S("2.0")}, {"id", I(request)}, {"method", S("session/request_permission")},
                      {"params", Obj({{"sessionId", S(sessionId)}, {"toolCall", call("pending")},
                                      {"options", Arr({Obj({{"optionId", S("allow")}, {"name", S("Autoriser")}, {"kind", S("allow_once")}}),
                                                       Obj({{"optionId", S("always")}, {"name", S("Toujours autoriser")}, {"kind", S("allow_always")}}),
                                                       Obj({{"optionId", S("reject")}, {"name", S("Refuser")}, {"kind", S("reject_once")}})})}})}}));
            SJ::Value response;
            while (!Pump(1000, request, &response)) {}
            const SJ::Value* outcome = response.Get("outcome");
            option = Str(outcome, "optionId");
            Append(opt.log, "mcptool-outcome " + Str(outcome, "outcome") + " " + option + "\n");
            if (Str(outcome, "outcome") != "selected") {
                Update(Obj({{"sessionUpdate", S("tool_call_update")}, {"toolCallId", S(callId)}, {"status", S("failed")}}));
                Pump(300);
                cancelled = true;
                return end("cancelled");
            }
            if (option == "reject") {
                Update(Obj({{"sessionUpdate", S("tool_call_update")}, {"toolCallId", S(callId)}, {"status", S("failed")}}));
                Chunk("agent_message_chunk", "refused");
                return end("end_turn");
            }
            Update(Obj({{"sessionUpdate", S("tool_call_update")}, {"toolCallId", S(callId)}, {"status", S("in_progress")}}));
            Pump(20);
            // as the real adapters do: the last update carries the status and the result, not the arguments again
            Update(Obj({{"sessionUpdate", S("tool_call_update")}, {"toolCallId", S(callId)}, {"status", S("completed")},
                        {"content", Arr({Obj({{"type", S("content")}, {"content", Obj({{"type", S("text")}, {"text", S(result)}})}})})}}));
            if (cancelled) return end("cancelled");
        }
        Chunk("agent_message_chunk", "mcptool:" + option);
        return end("end_turn");
    }
    // chat compact B: see Compact(). « compact » as a word of its own only — never inside a path: the apply tests send
    // absolute paths, and a work folder named …\compact-pr\… or …\builder-chat-compact\… started this scenario instead
    const auto alone = [&](const std::string& w) {
        for (std::size_t at = text.find(w); at != std::string::npos; at = text.find(w, at + 1)) {
            const std::size_t after = at + w.size();
            if ((at == 0 || std::string(" \t\n").find(text[at - 1]) != std::string::npos) &&
                (after == text.size() || std::string(" \t\n.,;:!?").find(text[after]) != std::string::npos)) return true;
        }
        return false;
    };
    if (alone("compact")) return Compact(end);
    if (alone("suite")) { Append(opt.log, Pont() + "\n"); return Compact(end, true); }   // the trial « chat suite »: the open annotations through the real bridge (none: nothing), then « compact »
    if (has("vrai-")) return Realistic(id, text, end);
    if (has("error-rate")) {
        Fail(id, -32603, "Internal error", Obj({{"details", S("API Error: 429 {\"type\":\"error\",\"error\":{\"type\":\"rate_limit_error\"}}")}}));
        return;
    }
    if (has("error-auth")) {
        Fail(id, -32000, "Authentication required");
        return;
    }
    if (has("refusal")) return end("refusal");
    if (has("max_tokens")) return end("max_tokens");
    if (has("echo")) {
        Chunk("agent_message_chunk", all);
        return end("end_turn");
    }
    if (has("big")) {
        Chunk("agent_message_chunk", "received " + std::to_string(imageBytes) + " image bytes, " + std::to_string(links) + " links");
        return end("end_turn");
    }
    if (has("think")) {
        Chunk("agent_thought_chunk", "Je regarde le composant ");
        Pump(20);
        Chunk("agent_thought_chunk", "et ses styles.");
    }
    if (has("commands"))
        Update(Obj({{"sessionUpdate", S("available_commands_update")},
                    {"availableCommands", Arr({Obj({{"name", S("review")}, {"description", S("Relire les changements")},
                                                    {"input", Obj({{"hint", S("fichier")}})}})})}}));
    if (has("title")) Update(Obj({{"sessionUpdate", S("session_info_update")}, {"title", S("Bouton du héros")}}));
    if (has("garbage")) {
        Raw("this is not json\n");
        Raw("{\"jsonrpc\":\"2.0\",\"method\":\n");
        Raw("[1,2,3]\n");
        Raw("{\"dup\":1,\"dup\":2}\n");
    }
    if (has("plan")) {
        const auto entry = [](const char* content, const char* status) {
            return Obj({{"content", S(content)}, {"priority", S("medium")}, {"status", S(status)}});
        };
        Update(Obj({{"sessionUpdate", S("plan")},
                    {"entries", Arr({entry("Lire Hero.tsx", "in_progress"), entry("Changer le padding", "pending"), entry("Vérifier", "pending")})}}));
        Pump(20);
        Update(Obj({{"sessionUpdate", S("plan")},
                    {"entries", Arr({entry("Lire Hero.tsx", "completed"), entry("Changer le padding", "in_progress"), entry("Vérifier", "pending")})}}));
    }
    if (has("mode")) {
        mode = "plan";
        Update(Obj({{"sessionUpdate", S("current_mode_update")}, {"currentModeId", S(mode)}}));
    }
    if (has("annonce")) {   // R43: what a real agent does — one short sentence, then its action; twice; then the answer
        const char* says[] = {"Je regarde le bouton. ", "J'ajuste la marge. "};
        for (int i = 0; i < 2; ++i) {
            const std::string call = "call-a" + std::to_string(i);
            Chunk("agent_message_chunk", says[i]); Pump(400);
            Update(Obj({{"sessionUpdate", S("tool_call")}, {"toolCallId", S(call)}, {"title", S(i ? "Modifier styles/checkout.css" : "Lire styles/checkout.css")},
                        {"kind", S(i ? "edit" : "read")}, {"status", S("in_progress")}}));
            Pump(900);
            Update(Obj({{"sessionUpdate", S("tool_call_update")}, {"toolCallId", S(call)}, {"status", S("completed")}}));
            Pump(300);
        }
        Chunk("agent_message_chunk", "C'est fait : la marge du bouton est plus grande.");
        return end("end_turn");
    }
    if (has("apply")) {
        // "apply <path>|<find>|<replace>" in the message, else the configured edit.
        const std::size_t at = text.find("apply ");
        std::string spec = at == std::string::npos ? std::string() : text.substr(at + 6, text.find('\n', at) - at - 6);
        if (spec.find('|') == std::string::npos) spec = opt.edit;
        return Apply(spec, end);
    }
    if (has("tool") || has("permission")) {
        const SJ::Value diff = Obj({{"type", S("diff")}, {"path", S("C:\\projet\\src\\Hero.tsx")},
                                    {"oldText", S("<button className=\"p-2\">\n")}, {"newText", S("<button className=\"p-4\">\n")}});
        Update(Obj({{"sessionUpdate", S("tool_call")}, {"toolCallId", S("call-1")}, {"title", S("Modifier src/Hero.tsx")}, {"kind", S("edit")},
                    {"status", S("pending")}, {"locations", Arr({Obj({{"path", S("C:\\projet\\src\\Hero.tsx")}, {"line", I(12)}})})},
                    {"rawInput", Obj({{"file_path", S("C:\\projet\\src\\Hero.tsx")}})}}));
        if (has("permission")) {
            const std::int64_t request = nextRequest++;
            Send(Obj({{"jsonrpc", S("2.0")}, {"id", I(request)}, {"method", S("session/request_permission")},
                      {"params", Obj({{"sessionId", S(sessionId)},
                                      {"toolCall", Obj({{"toolCallId", S("call-1")}, {"title", S("Modifier src/Hero.tsx")}, {"kind", S("edit")},
                                                        {"content", Arr({diff})},
                                                        {"locations", Arr({Obj({{"path", S("C:\\projet\\src\\Hero.tsx")}})})}})},
                                      {"options", Arr({Obj({{"optionId", S("allow")}, {"name", S("Autoriser")}, {"kind", S("allow_once")}}),
                                                       Obj({{"optionId", S("always")}, {"name", S("Toujours autoriser")}, {"kind", S("allow_always")}}),
                                                       Obj({{"optionId", S("reject")}, {"name", S("Refuser")}, {"kind", S("reject_once")}})})}})}}));
            SJ::Value response;
            while (!Pump(1000, request, &response)) {}
            const SJ::Value* outcome = response.Get("outcome");
            const std::string what = Str(outcome, "outcome");
            const std::string option = Str(outcome, "optionId");
            Append(opt.log, "permission-outcome " + what + " " + option + "\n");
            if (what != "selected") {
                Update(Obj({{"sessionUpdate", S("tool_call_update")}, {"toolCallId", S("call-1")}, {"status", S("failed")}}));
                Pump(300);  // the cancel notification follows the cancelled outcome
                cancelled = true;
                return end("cancelled");
            }
            if (option == "reject") {
                Update(Obj({{"sessionUpdate", S("tool_call_update")}, {"toolCallId", S("call-1")}, {"status", S("failed")}}));
                Chunk("agent_message_chunk", "refused");
                return end("end_turn");
            }
            Chunk("agent_message_chunk", "ok:" + option + " ");
        }
        Update(Obj({{"sessionUpdate", S("tool_call_update")}, {"toolCallId", S("call-1")}, {"status", S("in_progress")}}));
        Pump(20);
        Update(Obj({{"sessionUpdate", S("tool_call_update")}, {"toolCallId", S("call-1")}, {"status", S("completed")},
                    {"title", S("Modifié src/Hero.tsx")},
                    {"content", Arr({diff, Obj({{"type", S("content")}, {"content", Obj({{"type", S("text")}, {"text", S("1 ligne modifiée")}})}})})}}));
    }
    if (has("question")) {
        const std::int64_t request = nextRequest++;
        const auto choice = [](const char* value, const char* title, const char* description) {
            return Obj({{"const", S(value)}, {"title", S(title)}, {"description", S(description)}});
        };
        Send(Obj({{"jsonrpc", S("2.0")}, {"id", I(request)}, {"method", S("elicitation/create")},
                  {"params", Obj({{"sessionId", S(sessionId)}, {"mode", S("form")}, {"message", S("Deux questions avant de continuer")},
                                  {"requestedSchema",
                                   Obj({{"type", S("object")},
                                        {"properties",
                                         Obj({{"size", Obj({{"type", S("string")}, {"title", S("Taille")}, {"description", S("Quelle taille pour le bouton ?")},
                                                            {"oneOf", Arr({choice("s", "Petit", "32 px"), choice("l", "Grand", "48 px")})}})},
                                              {"note", Obj({{"type", S("string")}, {"title", S("Remarque")}})},
                                              {"tone", Obj({{"type", S("string")}, {"title", S("Quelle couleur ?")},
                                                            {"enum", Arr({S("bleu"), S("vert")})}})}})},
                                        {"required", Arr({S("size"), S("tone")})}})}})}}));
        SJ::Value response;
        while (!Pump(1000, request, &response)) {}
        const std::string action = Str(&response, "action");
        const SJ::Value* content = response.Get("content");
        Chunk("agent_message_chunk", "question:" + action + ":" + Str(content, "size") + ":" + Str(content, "tone"));
        if (action == "cancel") {
            Pump(300);
            cancelled = true;
            return end("cancelled");
        }
        return end("end_turn");
    }
    if (has("crash")) {
        Chunk("agent_message_chunk", "Je commence");
        Pump(50);
        Crash(7, "boom: the model backend went away");
    }
    if (has("slow")) {
        for (int i = 0; i < 300 && !cancelled; ++i) {
            Chunk("agent_message_chunk", "… ");
            Pump(100);
        }
        return end("end_turn");
    }
    // With an edit configured, a message that asks for nothing else is a request to apply it.
    if (!opt.edit.empty() && !has("reply") && !has("think") && !has("plan") && !has("mode") && !has("commands") && !has("title") && !has("garbage"))
        return Apply(opt.edit, end);
    if (!opt.reply.empty()) { Chunk("agent_message_chunk", opt.reply); Pump(15); }
    else for (const char* part : {"Bonjour", " — voici", " la réponse."}) {
        Chunk("agent_message_chunk", part);
        Pump(15);
    }
    Update(Obj({{"sessionUpdate", S("usage_update")}, {"used", I(1234)}, {"size", I(200000)},
                {"cost", Obj({{"amount", SJ::Value::Num(0.0125)}, {"currency", S("USD")}})}}));
    end("end_turn");
}

bool Dispatch(const SJ::Value& msg, std::int64_t waitFor, SJ::Value* response) {
    const SJ::Value* method = msg.Get("method");
    const SJ::Value* id = msg.Get("id");
    const SJ::Value* params = msg.Get("params");
    if (!method) {  // a response to one of our requests
        if (id && id->IsNumber() && id->integer == waitFor && response) {
            const SJ::Value* result = msg.Get("result");
            *response = result ? *result : SJ::Value::Obj();
            return true;
        }
        return false;
    }
    const std::string m = method->string;
    if (m == "session/cancel") {
        cancelled = true;
        return false;
    }
    if (!id) return false;
    if (m == "initialize") {
        if (opt.crashAt == "initialize") Crash(3, "crash at initialize: cannot find the CLI");
        if (opt.silent) return false;
        if (opt.garbage) Raw("Welcome to the fake agent!\n\n{broken\n");
        SJ::Value session = SJ::Value::Obj();
        if (opt.resume) session.Set("resume", SJ::Value::Obj());
        if (opt.codexLike) session.Set("systemPrompt", SJ::Value::Obj());
        Result(*id, Obj({{"protocolVersion", I(opt.protocol)},
                         {"agentCapabilities", Obj({{"loadSession", B(opt.resume)},
                                                    {"promptCapabilities", Obj({{"image", B(!opt.noImages)}, {"embeddedContext", B(true)}})},
                                                    {"mcpCapabilities", Obj({{"http", B(true)}, {"sse", B(false)}})},
                                                    {"sessionCapabilities", std::move(session)}})},
                         {"authMethods", Arr({Obj({{"id", S("fake-login")}, {"name", S("Fake account")}, {"description", S("Opens the browser")}}),
                                              Obj({{"id", S("fake-terminal")}, {"name", S("Fake terminal login")}, {"type", S("terminal")},
                                                   {"args", Arr({S("--cli"), S("login")})}, {"env", Obj({{"FAKE_LOGIN", S("1")}})}})})},
                         {"agentInfo", Obj({{"name", S("fake-agent")}, {"title", S("Fake Agent")}, {"version", S("1.2.3")}})}}));
        // Like Claude's adapter: the login the agent itself uses, pushed right after initialize.
        Send(Obj({{"jsonrpc", S("2.0")}, {"method", S("_auth/status_update")},
                  {"params", Obj({{"authStatus", Obj({{"kind", S(SignedIn() ? "account" : "none")}, {"label", S("Fake")},
                                                      {"account", Obj({{"email", S("someone@example.test")}})}})}})}}));
        return false;
    }
    if (m == "authenticate") {
        if (Str(params, "methodId") != "fake-login") {
            Fail(*id, -32602, "Invalid params", Obj({{"details", S("unknown auth method")}}));
            return false;
        }
        Append(opt.authFile, "signed-in\n");
        Result(*id, SJ::Value::Obj());
        return false;
    }
    if (m == "session/new" || m == "session/resume" || m == "session/load") {
        if (opt.crashAt == "new") Crash(3, "crash at session/new");
        if (!SignedIn()) {
            Fail(*id, -32000, "Authentication required", Obj({{"details", S("Please run `fake login` first")}}));
            return false;
        }
        const bool fresh = m == "session/new";
        if (const SJ::Value* sp = params ? params->Get("systemPrompt") : nullptr; sp && !sp->IsNull()) {
            if (!opt.codexLike) Append(opt.log, "system-prompt-unexpected\n");   // never advertised: the client must not send it
            // codex-acp, clientSystemPromptText(): append mode, text blocks only
            const SJ::Value* content = sp->IsObject() ? sp->Get("content") : nullptr;
            bool ok = sp->IsObject() && Str(sp, "mode") == "append" && content && content->IsArray() && !content->items.empty();
            std::string text;
            if (ok) for (const SJ::Value& b : content->items) { if (Str(&b, "type") != "text" || !b.Get("text") || !b.Get("text")->IsString()) { ok = false; break; } text += (text.empty() ? "" : "\n\n") + Str(&b, "text"); }
            if (!ok) {
                Fail(*id, -32602, "Invalid params", Obj({{"details", S("systemPrompt requires append mode and text content")}}));
                return false;
            }
            developer = text; heard += text;
            std::string one = text; for (auto& c : one) if (c == '\n' || c == '\r') c = ' ';
            Append(opt.log, "system-prompt " + one.substr(0, 1500) + "\n");
        }
        if (opt.newDelay) Sleep(opt.newDelay);
        if (const SJ::Value* servers = params ? params->Get("mcpServers") : nullptr; servers && servers->IsArray() && !servers->items.empty()) {
            const SJ::Value& s = servers->items.front(); mcpServer = Str(&s, "name");
            mcpSpec = McpSpec{}; mcpSpec.name = mcpServer; mcpSpec.command = Str(&s, "command");
            if (const SJ::Value* a = s.Get("args"); a && a->IsArray()) for (const auto& x : a->items) if (x.IsString()) mcpSpec.args.push_back(x.string);
            if (const SJ::Value* e = s.Get("env"); e && e->IsArray()) for (const auto& x : e->items) mcpSpec.env.emplace_back(Str(&x, "name"), Str(&x, "value"));
        }
        if (!fresh && Str(params, "sessionId") != "sess-known") {
            Fail(*id, -32002, "Resource not found", Obj({{"details", S("no such session")}}));
            return false;
        }
        if (m == "session/load") {  // a replay, which the client must drop
            sessionId = "sess-known";
            Chunk("agent_message_chunk", "REPLAYED HISTORY");
        }
        sessionId = fresh ? "sess-" + std::to_string(GetCurrentProcessId()) : "sess-known";
        sessionCwd = Str(params, "cwd");
        Append(opt.log, "cwd " + sessionCwd + "\n");
        if (opt.child) StartChild();
        SJ::Value result = Obj({{"modes", Modes()}, {"configOptions", ConfigOptions()}});
        if (fresh) result.Set("sessionId", S(sessionId));
        Result(*id, std::move(result));
        Update(Obj({{"sessionUpdate", S("available_commands_update")},
                    {"availableCommands", Arr({Obj({{"name", S("init")}, {"description", S("Décrire le projet")}})})}}));
        if (opt.readDelay) {
            std::lock_guard<std::mutex> lock(inMu);
            readDelay = opt.readDelay;
        }
        return false;
    }
    if (m == "session/set_mode") {
        const std::string wanted = Str(params, "modeId");
        if (opt.codexLike ? !CodexMode(wanted) : (wanted != "default" && wanted != "acceptEdits" && wanted != "plan" && !(opt.claudeLike && wanted == "auto"))) {
            Fail(*id, -32602, "Invalid params", Obj({{"details", S("unknown mode " + wanted)}}));
            return false;
        }
        mode = wanted;
        Result(*id, SJ::Value::Obj());
        return false;
    }
    if (m == "session/set_config_option") {
        const std::string config = Str(params, "configId");
        const std::string value = Str(params, "value");
        if (config == "model" && (value == "opus" || value == "sonnet" || value == "haiku" || (opt.claudeLike && (value == "default" || value == "sonnet-4")))) {
            model = value == "default" ? "sonnet" : value;
            if (model == "haiku" && (effort == "high" || effort == "xhigh" || effort == "max")) effort = "medium";
        } else if (config == "effort" && (value == "low" || value == "medium" || (value == "high" && model != "haiku") ||
                                          (opt.claudeLike && (value == "default" || ((value == "xhigh" || value == "max") && model != "haiku"))))) {
            effort = value;
        } else if (config == "mode" && (opt.codexLike ? CodexMode(value) : (value == "default" || value == "acceptEdits" || value == "plan" || (opt.claudeLike && value == "auto")))) {
            mode = value;
        } else if (opt.codexLike && config == "collaboration_mode" && (value == "default" || value == "plan")) {
            collaboration = value;
        } else if (config == "fast") {
            // boolean option: accepted, not stored
        } else {
            Fail(*id, -32602, "Invalid params", Obj({{"details", S("unknown value " + value + " for " + config)}}));
            return false;
        }
        Result(*id, Obj({{"configOptions", ConfigOptions()}}));
        return false;
    }
    if (m == "session/prompt") {
        Prompt(*id, params);
        return false;
    }
    Fail(*id, -32601, "Method not found");
    return false;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    bool cli = false;
    std::wstring cliVerb;
    for (int i = 1; i < argc; ++i) {
        const std::wstring a = argv[i];
        const auto value = [&]() -> std::wstring { return i + 1 < argc ? argv[++i] : L""; };
        if (a == L"--sleep") {
            Sleep(INFINITE);
            return 0;
        }
        if (a == L"--log") opt.log = value();
        else if (a == L"--auth-file") opt.authFile = value();
        else if (a == L"--env-dump") opt.envDump = value();
        else if (a == L"--crash-at") opt.crashAt = Narrow(value());
        else if (a == L"--protocol") opt.protocol = _wtoi(value().c_str());
        else if (a == L"--read-delay") opt.readDelay = unsigned(_wtoi(value().c_str()));
        else if (a == L"--new-delay") opt.newDelay = unsigned(_wtoi(value().c_str()));
        else if (a == L"--start-mode") opt.startMode = Narrow(value());
        else if (a == L"--silent") opt.silent = true;
        else if (a == L"--no-images") opt.noImages = true;
        else if (a == L"--resume") opt.resume = true;
        else if (a == L"--garbage") opt.garbage = true;
        else if (a == L"--child") opt.child = true;
        else if (a == L"--claude-like") { opt.claudeLike = true; effort = "default"; }
        else if (a == L"--codex-like") opt.codexLike = true;
        else if (a == L"--edit") opt.edit = Narrow(value());
        else if (a == L"--reply") opt.reply = Narrow(value());
        else if (a == L"--cli") cli = true;
        else if (cli && cliVerb.empty()) cliVerb = a;
    }
    if (opt.authFile.empty()) {
        wchar_t buffer[1024];
        const DWORD n = GetEnvironmentVariableW(L"FAKE_AGENT_AUTH_FILE", buffer, 1024);
        if (n && n < 1024) opt.authFile.assign(buffer, n);
    }
    if (opt.edit.empty()) {
        wchar_t buffer[4096];
        const DWORD n = GetEnvironmentVariableW(L"FAKE_AGENT_EDIT", buffer, 4096);
        if (n && n < 4096) opt.edit = Narrow(std::wstring(buffer, n));
    }
    {
        wchar_t buffer[8];
        const DWORD n = GetEnvironmentVariableW(L"FAKE_AGENT_CODEX_LIKE", buffer, 8);
        if (n == 1 && buffer[0] == L'1') opt.codexLike = true;
    }
    if (opt.codexLike) mode = "agent";   // the real adapter's starting mode (« Auto review »)
    if (!opt.startMode.empty()) mode = opt.startMode;
    if (cliVerb == L"login" || (argc >= 2 && std::wstring(argv[1]) == L"login")) {  // the CLI's own sign-in
        Append(opt.authFile, "signed-in\n");
        return opt.authFile.empty() ? 2 : 0;
    }
    if (!opt.envDump.empty()) {
        std::string dump;
        for (const wchar_t* name : {L"BROWSER", L"CLAUDE_CODE_EXECUTABLE", L"CODEX_PATH", L"CLAUDE_AGENT_ACP_PROTOCOL", L"FAKE_EXTRA", L"FAKE_REMOVED"}) {
            wchar_t buffer[4096];
            const DWORD n = GetEnvironmentVariableW(name, buffer, 4096);
            dump += Narrow(name) + "=" + (n && n < 4096 ? Narrow(std::wstring(buffer, n)) : std::string("<unset>")) + "\n";
        }
        wchar_t cwd[4096];
        const DWORD n = GetCurrentDirectoryW(4096, cwd);
        dump += "cwd=" + Narrow(std::wstring(cwd, n)) + "\n";
        for (int i = 1; i < argc; ++i) dump += "arg=" + Narrow(argv[i]) + "\n";
        Append(opt.envDump, dump);
    }
    std::thread(ReaderThread).detach();
    for (;;) {
        std::string line;
        NextLine(line, 0);
        SJ::Value msg;
        SJ::Limits limits;
        limits.maxBytes = 64u << 20;
        limits.maxStringBytes = 64u << 20;
        if (!SJ::Parse(line, msg, nullptr, limits) || !msg.IsObject()) continue;
        Dispatch(msg, -1, nullptr);
    }
}
