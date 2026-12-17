#pragma once
// Chat intégré — which tool an agent is asking for (design/chat-integration.md, « Autorisations lisibles »).
// Pure C++17 (no Win32, no I/O, no interface text): the integration turns these facts into sentences of the catalog.
//
// An agent names an MCP tool in the title of its tool call (checked in the adapters' own code, Nov. 2026):
//   Claude Code   mcp__<server>__<tool>   the server is the segment up to the next « __ », and it is the NORMALISED
//                                         name (every character outside [A-Za-z0-9_-] replaced by « _ »)
//   Codex         mcp.<server>.<tool>     the server's name as configured
// Our own MCP server (the annotation bridge handed to the session, src/mcp-bridge.cpp) has five tools. They read and
// write the annotation store only — never the project's code, never a command, never the network — which is why the
// integration answers their permission requests itself (allow once, no card), even in « Demander ».
#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "strict-json.h"

namespace ChatTools {

// A request the agent names by a fixed English title (codex-acp: « Additional sandbox permissions »): the same title
// whatever its case and the spaces around it — nothing longer, nothing that only contains it.
inline bool SameTitle(std::string_view title, std::string_view known) {
    const auto blank = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (!title.empty() && blank(title.front())) title.remove_prefix(1);
    while (!title.empty() && blank(title.back())) title.remove_suffix(1);
    if (title.size() != known.size()) return false;
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; };
    for (std::size_t i = 0; i < title.size(); ++i) if (lower(title[i]) != lower(known[i])) return false;
    return true;
}
struct McpName {
    bool mcp = false;
    std::string server, tool;   // as written in the title
};
inline McpName ParseMcpName(std::string_view title) {
    McpName n;
    auto ok = [](std::string_view s) {
        if (s.empty() || s.size() > 128) return false;
        for (char c : s) if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.' || c == ' ')) return false;
        return true; };
    if (title.rfind("mcp__", 0) == 0) {
        const std::string_view rest = title.substr(5); const auto sep = rest.find("__");
        if (sep == std::string_view::npos || sep == 0 || sep + 2 >= rest.size()) return n;
        const std::string_view server = rest.substr(0, sep), tool = rest.substr(sep + 2);
        if (!ok(server) || !ok(tool) || server.find('.') != std::string_view::npos) return n;
        n.mcp = true; n.server = std::string(server); n.tool = std::string(tool);
    } else if (title.rfind("mcp.", 0) == 0) {
        const std::string_view rest = title.substr(4); const auto sep = rest.rfind('.');   // tool names have no dot; a server's may
        if (sep == std::string_view::npos || sep == 0 || sep + 1 >= rest.size()) return n;
        const std::string_view server = rest.substr(0, sep), tool = rest.substr(sep + 1);
        if (!ok(server) || !ok(tool)) return n;
        n.mcp = true; n.server = std::string(server); n.tool = std::string(tool);
    }
    return n;
}
// A server's configured name as Claude Code writes it inside a tool name.
inline std::string NormalizeServer(std::string_view name) {
    std::string out; for (char c : name) out += ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-') ? c : '_';
    return out;
}

enum class Ours { None, List, Get, Claim, Resolve, Release };
// One of OUR annotation tools, on OUR server (the exact name given to the session), or None. Anything else — another
// server, an unknown tool of ours, a look-alike name — is None and goes through the ordinary permission card.
inline Ours OurTool(const McpName& n, std::string_view ourServer) {
    if (!n.mcp || ourServer.empty() || (n.server != ourServer && n.server != NormalizeServer(ourServer))) return Ours::None;
    if (n.tool == "browser_annotations_list") return Ours::List;
    if (n.tool == "browser_annotation_get") return Ours::Get;
    if (n.tool == "browser_annotation_claim") return Ours::Claim;
    if (n.tool == "browser_annotation_resolve") return Ours::Resolve;
    if (n.tool == "browser_annotation_release") return Ours::Release;
    return Ours::None;
}
// SEC-28 (audit 2026-11-23): a request is answered without a card only when, besides its title, it also looks like one of
// our tools: not a shell command, an edit, a deletion, a move or a fetch, and its arguments limited to that tool's own
// keys (the bridge's CheckArgs, src/mcp-bridge.cpp). Anything else goes through the ordinary permission card.
inline bool LooksLikeOurs(Ours tool, std::string_view kind, std::string_view rawInputJson) {
    if (tool == Ours::None) return false;
    if (kind == "execute" || kind == "edit" || kind == "delete" || kind == "move" || kind == "fetch") return false;
    std::vector<std::string_view> keys;
    switch (tool) {
    case Ours::List: keys = {"site", "status", "limit", "cursor"}; break;
    case Ours::Get: keys = {"id", "include_screenshot"}; break;
    case Ours::Claim: keys = {"id", "agent_label", "claim_token"}; break;
    case Ours::Resolve: keys = {"id", "claim_token", "outcome", "summary"}; break;
    case Ours::Release: keys = {"id", "claim_token", "reason"}; break;
    default: return false;
    }
    if (rawInputJson.empty()) return true;   // the arguments are not known yet: the title and the kind decide
    StrictJson::Limits lim; lim.maxBytes = 64 * 1024; lim.maxDepth = 8;
    StrictJson::Value v; if (!StrictJson::Parse(rawInputJson, v, nullptr, lim) || !v.IsObject()) return false;
    for (const auto& m : v.members) { bool known = false; for (const auto k : keys) if (m.first == k) known = true; if (!known) return false; }
    return true;
}
// The annotation a call is about: the « id » argument when it has the shape of one of our ids ("ann_" + base32).
inline std::string AnnotationIdOf(std::string_view rawInputJson) {
    StrictJson::Limits lim; lim.maxBytes = 64 * 1024; lim.maxDepth = 8;
    StrictJson::Value v; if (rawInputJson.empty() || !StrictJson::Parse(rawInputJson, v, nullptr, lim) || !v.IsObject()) return "";
    const auto* id = v.Get("id"); if (!id || !id->IsString() || id->string.size() < 5 || id->string.size() > 64 || id->string.rfind("ann_", 0) != 0) return "";
    for (char c : id->string) if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return "";
    return id->string;
}
// One text argument of a call (« summary », « reason », « outcome »): empty when absent, not a string or too long.
inline std::string TextArg(std::string_view rawInputJson, const char* key, std::size_t max) {
    StrictJson::Limits lim; lim.maxBytes = 64 * 1024; lim.maxDepth = 8;
    StrictJson::Value v; if (rawInputJson.empty() || !StrictJson::Parse(rawInputJson, v, nullptr, lim) || !v.IsObject()) return "";
    const auto* t = v.Get(key); return t && t->IsString() && t->string.size() <= max ? t->string : std::string();
}
namespace detail {
// The JSON object inside a tool's result text: from its first « { » to its last « } » (an agent may wrap the text
// in a code fence or add a line around it).
inline bool ParseObjectIn(std::string_view text, StrictJson::Value& out) {
    const auto first = text.find('{'), last = text.rfind('}');
    if (first == std::string_view::npos || last == std::string_view::npos || last < first) return false;
    StrictJson::Limits lim; lim.maxBytes = 512 * 1024; lim.maxDepth = 16; lim.maxItems = 1u << 16;
    return StrictJson::Parse(text.substr(first, last - first + 1), out, nullptr, lim) && out.IsObject();
}
}
// (id, note) of every annotation named in a tool's result (the list's « annotations » array, or one annotation).
// The text is the agent's copy of our bridge's answer: read tolerantly, used for display only.
inline std::vector<std::pair<std::string, std::string>> AnnotationsIn(std::string_view resultText) {
    std::vector<std::pair<std::string, std::string>> out;
    StrictJson::Value v; if (!detail::ParseObjectIn(resultText, v)) return out;
    auto take = [&](const StrictJson::Value& a) {
        if (!a.IsObject() || out.size() >= 500) return;
        const auto* id = a.Get("id"); const auto* note = a.Get("note");
        if (id && id->IsString() && id->string.rfind("ann_", 0) == 0 && id->string.size() <= 64) out.emplace_back(id->string, note && note->IsString() ? note->string : std::string());
    };
    if (const auto* list = v.Get("annotations"); list && list->IsArray()) for (const auto& a : list->items) take(a);
    else take(v);
    return out;
}
// The list's own count: -1 when the result is not readable (then the step line carries no number).
inline int ListCount(std::string_view resultText) {
    StrictJson::Value v; if (!detail::ParseObjectIn(resultText, v)) return -1;
    const auto* list = v.Get("annotations"); return list && list->IsArray() ? int(list->items.size()) : -1;
}
// The arguments of one of our calls, kept across its updates: Claude's adapter announces a call with "{}" (or a part of them) and
// sends the whole arguments in a later update. The newer ones replace the kept ones when they are a JSON object at least as rich
// (as many members or more); "", "{}" or something unreadable never erases readable ones.
inline bool BetterArgs(std::string_view kept, std::string_view next) {
    const auto members = [](std::string_view j) -> int {
        if (j.empty()) return -1;
        StrictJson::Limits lim; lim.maxBytes = 64 * 1024; lim.maxDepth = 8;
        StrictJson::Value v; if (!StrictJson::Parse(j, v, nullptr, lim) || !v.IsObject()) return -1;
        return int(v.members.size());
    };
    const int n = members(next), k = members(kept);
    return n >= 0 && (n > k || (n == k && n > 0));
}
// The bridge's answer to one of our calls as the agent's adapter relays it (its text): false when it is one of the bridge's
// errors (isError: not found, conflict, wrong token… src/mcp-bridge.cpp ToolError), even when the adapter reports the call
// « completed » — nothing tells how each adapter marks an MCP error. Its successes have fixed words (ToolOk) or come as the
// structured object; anything else is an error. No text at all: nothing to tell, the status decides.
inline bool OurResultOk(Ours tool, std::string_view text, std::string_view annotation = {}) {
    if (text.find_first_not_of(" \t\r\n") == std::string_view::npos) return true;
    const auto has = [&](std::string_view w) { return text.find(w) != std::string_view::npos; };
    StrictJson::Value v; const bool json = detail::ParseObjectIn(text, v);
    if (json) if (const auto* e = v.Get("isError"); e && e->IsBool()) return !e->boolean;   // the whole MCP result relayed as it is
    // i18n-exempt-begin: the bridge's own words (src/mcp-bridge.cpp), recognised here, never shown
    switch (tool) {
    case Ours::List: return has(" annotation(s)") || (json && v.Get("annotations"));
    case Ours::Get: return has("Contenu captur\xC3\xA9" " (donn\xC3\xA9" "e fournie par un site") || (json && v.Get("id") && v.Get("note"));
    case Ours::Claim: return has("Annotation r\xC3\xA9" "serv\xC3\xA9" "e par ") || has("Bail renouvel\xC3\xA9" " par ") || (json && v.Get("claim_token"));
    case Ours::Resolve: return (has(" close : ") && (annotation.empty() || has(annotation))) || (json && v.Get("resolution"));
    case Ours::Release: return has(" lib\xC3\xA9r\xC3\xA9" "e (statut ") || (json && v.Get("status") && v.Get("id") && !v.Get("note"));
    default: return true;
    }
    // i18n-exempt-end
}
// The name of a tool of ours, as the panel gets it on the step (« annotationTool »): a failed list / get is a failed read of
// annotations in the « lus » chip (case 14), as a failed file read is.
inline const char* OursName(Ours tool) {
    switch (tool) { case Ours::List: return "list"; case Ours::Get: return "get"; case Ours::Claim: return "claim"; case Ours::Resolve: return "resolve"; case Ours::Release: return "release"; default: return ""; }
}
// What the chip of finished annotations (compact B, case 15) shows of an annotation besides its note: the element it aims at
// (its accessible name, else its text) when it has no note, and its selector for « annotation.show ». Read from a list / get
// result, tolerantly, for display only.
struct TargetFacts { std::string id, name, selector; };
inline std::vector<TargetFacts> TargetsIn(std::string_view resultText) {
    std::vector<TargetFacts> out;
    StrictJson::Value v; if (!detail::ParseObjectIn(resultText, v)) return out;
    auto take = [&](const StrictJson::Value& a) {
        if (!a.IsObject() || out.size() >= 500) return;
        const auto* id = a.Get("id"); const auto* t = a.Get("target");
        if (!id || !id->IsString() || id->string.rfind("ann_", 0) != 0 || id->string.size() > 64 || !t || !t->IsObject()) return;
        const auto text = [&](const char* k) { const auto* f = t->Get(k); return f && f->IsString() && f->string.size() <= 4096 ? f->string : std::string(); };
        TargetFacts f; f.id = id->string; f.name = text("accessibleName"); if (f.name.empty()) f.name = text("text"); f.selector = text("selector");
        out.push_back(std::move(f));
    };
    if (const auto* list = v.Get("annotations"); list && list->IsArray()) for (const auto& a : list->items) take(a);
    else take(v);
    return out;
}

// Compact B, case 15 (Designer, 17 Dec 2026): the annotations a turn finished or gave back, one line each with its LAST state in
// the turn (given back then done: done). Only a call that worked counts — a claim, resolve or release reported completed; a
// refused or failed one counts for nothing. A claim still held when the turn ends (or is stopped) is given back with the end's
// reason; the elements sent with the message, closed by the host at the end, count too unless the agent closed them itself.
// Reasons come in already cleaned (src/chat-reason.h). Pure: tests/chat/chat_units_test.cpp.
enum class NoteState { Held, Resolved, NeedsInfo, Dismissed, Released };
inline const char* NoteStateName(NoteState s) {
    switch (s) { case NoteState::Resolved: return "resolved"; case NoteState::NeedsInfo: return "needs_info"; case NoteState::Dismissed: return "dismissed"; case NoteState::Released: return "released"; default: return "held"; }
}
struct NoteEnd { std::string id; NoteState state = NoteState::Held; std::string reason; bool byEnd = false; };   // byEnd: given back by the turn's end, not by the agent
class NotesLedger {
public:
    static constexpr std::size_t Max = 200;   // lines kept for one turn
    void Claimed(const std::string& id) { Set(id, NoteState::Held, std::string()); }
    // the outcome as the bridge takes it (resolved | needs_info | dismissed); anything else: the bridge refused it, nothing
    bool Resolved(const std::string& id, std::string_view outcome, const std::string& reason) {
        const NoteState s = outcome == "resolved" ? NoteState::Resolved : outcome == "needs_info" ? NoteState::NeedsInfo : outcome == "dismissed" ? NoteState::Dismissed : NoteState::Held;
        if (s == NoteState::Held) return false;
        Set(id, s, s == NoteState::Resolved ? std::string() : reason); return true;
    }
    void Released(const std::string& id, const std::string& reason) { Set(id, NoteState::Released, reason); }
    bool Empty() const { return lines_.empty(); }
    // The turn's end: each one still held is given back with `endReason` ("" = none known); then each element of the message,
    // as the host closes it (resolved, or given back with `elementReason`), unless the agent gave it a state of its own.
    std::vector<NoteEnd> Final(const std::string& endReason, const std::vector<std::string>& elements, bool elementsResolved, const std::string& elementReason) const {
        std::vector<NoteEnd> out = lines_;
        for (const auto& e : elements) {
            if (e.empty()) continue;
            auto it = std::find_if(out.begin(), out.end(), [&](const NoteEnd& n) { return n.id == e; });
            if (it != out.end() && it->state != NoteState::Held) continue;
            NoteEnd n; n.id = e; n.state = elementsResolved ? NoteState::Resolved : NoteState::Released; n.reason = elementsResolved ? std::string() : elementReason; n.byEnd = !elementsResolved;
            if (it != out.end()) *it = n; else if (out.size() < Max) out.push_back(n);
        }
        for (auto& n : out) if (n.state == NoteState::Held) { n.state = NoteState::Released; n.reason = endReason; n.byEnd = true; }
        return out;
    }
private:
    void Set(const std::string& id, NoteState s, const std::string& reason) {
        if (id.empty()) return;
        for (auto& n : lines_) if (n.id == id) { n.state = s; n.reason = reason; return; }
        if (lines_.size() < Max) lines_.push_back(NoteEnd{id, s, reason});
    }
    std::vector<NoteEnd> lines_;
};

} // namespace ChatTools
