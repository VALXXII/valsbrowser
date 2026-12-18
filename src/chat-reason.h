#pragma once
// Chat compact B — the reason of a failed step (Chief, 16 Dec 2026; Designer's « Échec · {raison} »).
// What the agent said when one of its steps failed (the tool call's text, ACP `content`, up to 256 KiB) is untrusted: it can
// hold the paths of this PC, the user's name, tokens and keys printed by a command, whole outputs and stack traces. The host
// sends the panel a reason only after this cleaning: one short line, never a path of the PC (Windows, UNC, WSL, file://,
// absolute Unix), a user name, an e-mail, a URL, a token, key or secret-looking text, an assignment, code or markup, control
// or bidirectional characters. When the cleaning leaves any doubt it returns "" and the panel shows its fallback
// (« Échec · raison inconnue »). Pure functions, no Windows header: tests/chat/chat_units_test.cpp.
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ChatReason {

constexpr std::size_t MaxChars = 120;       // what is kept: one short line (code points)
constexpr std::size_t NoteReasonChars = 280;   // cas 15: why an annotation was given back or not done (the bridge's « reason », at most 280)
constexpr std::size_t ScanBytes = 4096;     // only the start of the text is read: the first line is the reason

namespace detail {
inline char Lower(char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; }
inline bool Alnum(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
inline std::string LowerAscii(std::string_view s) { std::string o(s); for (auto& c : o) c = Lower(c); return o; }
inline bool Has(std::string_view lower, std::string_view needle) { return lower.find(needle) != std::string_view::npos; }
// UTF-8 decoded to code points; false when it is not valid UTF-8 (overlong, surrogate, out of range, cut).
inline bool Decode(std::string_view s, std::vector<char32_t>& out) {
    for (std::size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) { out.push_back(c); ++i; continue; }
        int n = c >= 0xF5 ? -1 : c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC2 ? 1 : -1;   // 0x80-0xC1 and 0xF5-0xFF start nothing
        if (n < 0 || i + std::size_t(n) >= s.size()) return false;   // a sequence cut short
        char32_t cp = c & (n == 1 ? 0x1F : n == 2 ? 0x0F : 0x07);
        for (int k = 1; k <= n; ++k) { const unsigned char d = static_cast<unsigned char>(s[i + std::size_t(k)]); if ((d & 0xC0) != 0x80) return false; cp = (cp << 6) | (d & 0x3F); }
        if ((n == 2 && cp < 0x800) || (n == 3 && (cp < 0x10000 || cp > 0x10FFFF)) || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
        out.push_back(cp); i += std::size_t(n) + 1;
    }
    return true;
}
inline void Encode(char32_t cp, std::string& o) {
    if (cp < 0x80) o += char(cp);
    else if (cp < 0x800) { o += char(0xC0 | (cp >> 6)); o += char(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) { o += char(0xE0 | (cp >> 12)); o += char(0x80 | ((cp >> 6) & 0x3F)); o += char(0x80 | (cp & 0x3F)); }
    else { o += char(0xF0 | (cp >> 18)); o += char(0x80 | ((cp >> 12) & 0x3F)); o += char(0x80 | ((cp >> 6) & 0x3F)); o += char(0x80 | (cp & 0x3F)); }
}
// control characters (C0 but tab, DEL, C1) and the invisible / bidirectional ones that can reorder or hide what is read
inline bool Hidden(char32_t c) {
    return (c < 0x20 && c != '\t') || (c >= 0x7F && c <= 0x9F) || c == 0x061C || (c >= 0x200B && c <= 0x200F) || (c >= 0x202A && c <= 0x202E)
        || (c >= 0x2060 && c <= 0x2069) || c == 0xFEFF || (c >= 0xFFF9 && c <= 0xFFFB) || c == 0x2028 || c == 0x2029 || c == 0x00AD || c == 0x180E
        || (c >= 0xE0000 && c <= 0xE007F);
}
// The words of the line (split on spaces and the quotes / brackets around a path or a value).
inline std::vector<std::string_view> Tokens(std::string_view s) {
    std::vector<std::string_view> out; std::size_t i = 0;
    auto sep = [](char c) { return c == ' ' || c == '\t' || c == '"' || c == '\'' || c == '(' || c == ')' || c == '[' || c == ']' || c == ',' || c == '`'; };
    while (i < s.size()) { while (i < s.size() && sep(s[i])) ++i; std::size_t j = i; while (j < s.size() && !sep(s[j])) ++j; if (j > i) out.push_back(s.substr(i, j - i)); i = j; }
    return out;
}
}  // namespace detail

// The reason to show and say, or "" (doubt). `userName`: this PC's user (never shown; "" when unknown). `maxChars`: longer is a
// doubt (a failed step's reason: 120; an annotation given back, to precise or dismissed: NoteReasonChars, it wraps).
inline std::string Clean(std::string_view raw, std::string_view userName = {}, std::size_t maxChars = MaxChars) {
    using namespace detail;
    std::string_view head = raw.substr(0, raw.size() < ScanBytes ? raw.size() : ScanBytes);
    // 1. the colour codes of a terminal (ESC [ … letter) go; any other escape is a doubt
    std::string plain; plain.reserve(head.size());
    for (std::size_t i = 0; i < head.size(); ++i) {
        if (head[i] != '\x1b') { plain += head[i]; continue; }
        if (i + 1 < head.size() && head[i + 1] == '[') { std::size_t j = i + 2; while (j < head.size() && ((head[j] >= '0' && head[j] <= '9') || head[j] == ';')) ++j;
            if (j < head.size() && head[j] >= '@' && head[j] <= '~') { i = j; continue; } }
        return "";
    }
    // 2. its first line with words (a line that is cut by the 4 KiB scan is not complete: a doubt)
    std::size_t at = 0; std::string_view line;
    while (at < plain.size()) {
        std::size_t end = plain.find_first_of("\r\n", at);
        if (end == std::string::npos) { if (raw.size() > ScanBytes) return ""; end = plain.size(); }
        std::string_view l = std::string_view(plain).substr(at, end - at);
        if (l.find_first_not_of(" \t") != std::string_view::npos) { line = l; break; }
        at = end + 1;
    }
    if (line.empty()) return "";
    // 3. the markup some adapters wrap their errors in (<tool_use_error>…</tool_use_error>) goes; any other < or > is a doubt
    std::string text; text.reserve(line.size());
    for (std::size_t i = 0; i < line.size(); ++i) {
        if (line[i] == '<') { std::size_t j = i + 1; if (j < line.size() && line[j] == '/') ++j; std::size_t k = j;
            while (k < line.size() && (Alnum(line[k]) || line[k] == '_' || line[k] == '-')) ++k;
            const std::string name = LowerAscii(line.substr(j, k - j));   // only the adapters' own wrappers; any other tag: a doubt
            if (k < line.size() && line[k] == '>' && (name == "tool_use_error" || name == "error" || name == "stderr" || name == "stdout" || name == "output")) { i = k; text += ' '; continue; }
            return ""; }
        if (line[i] == '>') return "";
        text += line[i];
    }
    // 4. code points: valid UTF-8, nothing hidden, spaces collapsed, short
    std::vector<char32_t> cps; if (!Decode(text, cps)) return "";
    std::string out; std::size_t n = 0; bool space = true;
    for (char32_t c : cps) {
        if (Hidden(c)) return "";
        if (c == ' ' || c == '\t' || c == 0xA0 || c == 0x202F) { if (!space) { out += ' '; ++n; } space = true; continue; }
        Encode(c, out); ++n; space = false;
    }
    while (!out.empty() && out.back() == ' ') { out.pop_back(); --n; }
    // « Error: » / « error: » before the words: the panel's « Échec · » says it already
    for (std::string_view p : {"error: ", "erreur : ", "erreur: "})
        if (LowerAscii(out.substr(0, p.size())) == p) { out.erase(0, p.size()); n -= p.size(); break; }
    if (out.empty() || n > maxChars) return "";
    // 5. what must never be shown
    const std::string low = LowerAscii(out);
    if (out.find('\\') != std::string::npos || Has(low, ":/") || Has(low, "../") || Has(low, "~/") || Has(low, "%userprofile%") || Has(low, "%appdata%")
        || Has(low, "%username%") || Has(low, "$home") || Has(low, "$env:")) return "";                                            // paths of the PC
    for (char c : {'{', '}', ';', '`', '=', '|', '$'}) if (out.find(c) != std::string::npos) return "";                         // code, assignments
    for (std::size_t i = 0; i + 2 < low.size(); ++i)                                                                             // « x:C:… », « x=D:… »
        if ((low[i] == ':' || low[i] == '=') && low[i + 1] >= 'a' && low[i + 1] <= 'z' && low[i + 2] == ':') return "";
    for (std::string_view w : {"password", "passwd", "secret", "token", "apikey", "api_key", "api-key", "authorization", "bearer ", "basic ", "credential",
                               "private key", "-----begin", "cookie", "session id", "ssh-rsa", "ssh-ed25519", "traceback", "stack trace",
                               "mot de passe", "passphrase", "pwd", "jeton", "clé privée", "clé api", "clÉ privÉe", "clÉ api"})   // i18n-exempt: words looked for in the agent's text, never shown
        if (Has(low, w)) return "";                                                                                                  // secrets, dumps
    if (low.rfind("at ", 0) == 0 || low.rfind("file \"", 0) == 0) return "";
    const std::string user = LowerAscii(userName);
    for (std::string_view tok : Tokens(out)) {
        const std::string t = LowerAscii(tok);
        if (t.size() >= 2 && t[1] == ':' && t[0] >= 'a' && t[0] <= 'z') return "";                                              // C: C:/… C:secret.txt
        if (t[0] == '/' && t.find_first_of("abcdefghijklmnopqrstuvwxyz", 1) != std::string::npos) return "";                     // /root /etc: /mnt/c/…
        if (t.find('@') != std::string::npos && t.find('@') > 0 && t.find('@') + 1 < t.size()) return "";                       // e-mail, user@host
        for (std::string_view p : {"sk-", "sk_", "pk_", "rk_", "ghp_", "gho_", "ghu_", "ghs_", "ghr_", "github_pat_", "glpat-", "xoxb-", "xoxp-", "xoxa-", "xoxr-",
                                   "xoxs-", "akia", "asia", "aiza", "npm_", "pypi-", "hf_"})
            if (t.rfind(p, 0) == 0 && t.size() > p.size() + 3) return "";                                                       // key prefixes
        if (tok.rfind("eyJ", 0) == 0) return "";                                                                                 // a JWT
        if (!user.empty() && user.size() >= 3 && Has(t, user)) return "";                                                       // the PC's user
        // a key-looking run: 16 letters and digits mixed with no separator, or 24 with - _ + (an unusual file name may fall to the
        // fallback: a doubt gives no reason)
        std::size_t run = 0, wide = 0; bool rd = false, rl = false, wd = false, wl = false;
        for (char c : tok) {
            const bool dg = c >= '0' && c <= '9', lt = Alnum(c) && !dg;
            if (Alnum(c)) { ++run; rd |= dg; rl |= lt; if (run >= 16 && rd && rl) return ""; } else { run = 0; rd = rl = false; }
            if (Alnum(c) || c == '-' || c == '_' || c == '+') { ++wide; wd |= dg; wl |= lt; if (wide >= 24 && wd && wl) return ""; } else { wide = 0; wd = wl = false; }
        }
    }
    return out;
}

// The kind of a failure, read from the agent's raw text even when Clean refuses it (a path in it): only its clear forms, never
// a guess (Designer, 16 Dec 2026). Only the first line with words is read (the one Clean looks at: a build's output may say
// « Module not found » on line 30), and the exit code is looked for first. « accessWindows » only for Windows' own words
// (« access is denied »); any other refusal by the system (EACCES, EPERM, « Permission denied »: maybe a shell, maybe WSL —
// the host does not know where the agent runs) is « access ». Never when the user, the agent or a web page refused (403).
// The panel says it in its own words (« Accès refusé par Windows », « Accès refusé », « Introuvable », « Délai dépassé »,
// « La commande s'est arrêtée (code 1) »); the text itself is never sent unless Clean keeps it.
enum class Kind { None, Access, AccessWindows, NotFound, Timeout, Exit };
struct Known { Kind kind = Kind::None; int code = 0; };
inline const char* KindName(Kind k) {
    switch (k) { case Kind::Access: return "access"; case Kind::AccessWindows: return "accessWindows"; case Kind::NotFound: return "notFound"; case Kind::Timeout: return "timeout"; case Kind::Exit: return "exit"; default: return ""; }
}
inline Known KindOf(std::string_view raw) {
    using namespace detail;
    const std::string_view head = raw.substr(0, raw.size() < ScanBytes ? raw.size() : ScanBytes);
    std::string_view line;   // its first line with words
    for (std::size_t at = 0; at < head.size();) {
        std::size_t end = head.find_first_of("\r\n", at); if (end == std::string_view::npos) end = head.size();
        const std::string_view l = head.substr(at, end - at);
        if (l.find_first_not_of(" \t") != std::string_view::npos) { line = l; break; }
        at = end + 1;
    }
    const std::string low = LowerAscii(line);
    // a whole word or code: not inside a longer word (« eperm » in « deperm… »)
    auto word = [&](std::string_view w) {
        for (std::size_t at = low.find(w); at != std::string::npos; at = low.find(w, at + 1)) {
            const bool before = at == 0 || !Alnum(low[at - 1]), after = at + w.size() >= low.size() || !Alnum(low[at + w.size()]);
            if (before && after) return true;
        }
        return false;
    };
    const bool refusedByUser = word("user denied") || word("by the user") || word("user rejected") || word("user refused") || word("user declined")
        || word("has been denied") || word("was denied by") || word("not allowed") || word("403") || word("forbidden");
    for (std::size_t at = low.find("exit code"); at != std::string::npos; at = low.find("exit code", at + 1)) {   // first: « exit code 1 », « exit code: 127 »
        std::size_t i = at + 9; while (i < low.size() && (low[i] == ' ' || low[i] == ':')) ++i;
        std::size_t j = i; int code = 0; while (j < low.size() && j - i < 5 && low[j] >= '0' && low[j] <= '9') { code = code * 10 + (low[j] - '0'); ++j; }
        if (j > i && (j == low.size() || !Alnum(low[j])) && (at == 0 || !Alnum(low[at - 1]))) return {Kind::Exit, code};
    }
    if (!refusedByUser && word("access is denied")) return {Kind::AccessWindows, 0};
    if (!refusedByUser && (word("eacces") || word("eperm") || word("permission denied"))) return {Kind::Access, 0};
    if (word("enoent") || word("no such file") || word("not found")) return {Kind::NotFound, 0};
    if (word("etimedout") || word("timed out")) return {Kind::Timeout, 0};
    return {};
}

}  // namespace ChatReason
