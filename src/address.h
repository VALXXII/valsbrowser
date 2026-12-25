#pragma once
#include <sstream>
#include "i18n.h"
// Address bar model (issue #20): readable display of the current URL with its
// security state, the visited-sites history and the suggestions shown while
// typing. Pure C++17 (no HWND, Direct2D or WebView2) so tests/address_test.cpp
// exercises it directly. The history is stored as UTF-8 tab-separated lines in
// `history`, next to `session`.
#include <algorithm>
#include <cstdint>
#include <cwctype>
#include <istream>
#include <ostream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "downloads.h" // ToUtf8 / FromUtf8
#include "annotation-sites.h" // « Local »: the same rule as the annotation mode and the chat (ChatLocal::Classify)

namespace AddressBar {

inline std::wstring Lower(std::wstring s) { for (auto& c : s) c = static_cast<wchar_t>(std::towlower(c)); return s; }
inline bool StartsWith(const std::wstring& s, const std::wstring& prefix) { return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0; }
inline std::wstring Trim(const std::wstring& s) {
    const auto first = s.find_first_not_of(L" \t\r\n");
    if (first == std::wstring::npos) return L"";
    return s.substr(first, s.find_last_not_of(L" \t\r\n") - first + 1);
}

// ---- Display ---------------------------------------------------------------
// How the address reads outside editing. Every non-secure state carries an icon
// AND a label: colour is never the only signal.
// Local: a project on this computer (Paper #127 « Adresse · pastille « Local » (validée) »): http(s) on localhost,
// *.localhost, 127.0.0.0/8 or [::1], any port — the pages AnnotationSites::Of calls Place::Local, so the pill and the
// annotation mode never disagree. It replaces « Non sécurisé », the lock and a certificate warning alike: that traffic
// never leaves the machine (a development server's own certificate is the usual « error » there).
enum class Security { Empty, Secure, Insecure, CertificateError, File, Other, Local };
enum class Tone { Primary, Secondary, Danger };
struct Run { std::wstring text; Tone tone = Tone::Secondary; bool strike = false; };
struct Display {
    Security security = Security::Empty;
    std::vector<Run> runs;
    // Leading chip label ("Non sécurisé", "Fichier", "Local"); empty: icon-only slot.
    const wchar_t* chip() const {
        switch (security) {
        case Security::Insecure: case Security::CertificateError: return TR(address_not_secure);
        case Security::File: return TR(download_file_generic);
        case Security::Local: return TR(address_local);
        default: return L"";
        }
    }
    // Icon asset name (assets\icons\<name>-<dpi>.png); « monitor » (Local) is a Phosphor path the chrome draws.
    const wchar_t* icon() const {
        switch (security) {
        case Security::Local: return L"monitor";
        case Security::Secure: return L"lock";
        case Security::Insecure: return L"lock-open";
        case Security::CertificateError: return L"danger";
        case Security::File: return L"file";
        case Security::Other: return L"favicon";
        default: return L"search";
        }
    }
    // Tooltip / accessible description of the indicator.
    const wchar_t* tip() const {
        switch (security) {
        case Security::Secure: return TR(address_secure_tip);
        case Security::Insecure: return TR(address_insecure_tip);
        case Security::CertificateError: return TR(address_cert_error_tip);
        case Security::File: return TR(history_local_file);
        case Security::Local: return TR(address_local_tip);
        default: return L"";
        }
    }
};

struct Parts { std::wstring scheme, host, rest; };
// scheme://[user@]host[:port]/rest — rest keeps path, query and fragment verbatim.
inline bool Split(const std::wstring& uri, Parts& out) {
    const auto colon = uri.find(L"://");
    if (colon == std::wstring::npos || colon == 0) return false;
    out.scheme = Lower(uri.substr(0, colon));
    const auto start = colon + 3;
    auto end = uri.find_first_of(L"/?#", start);
    if (end == std::wstring::npos) end = uri.size();
    std::wstring authority = uri.substr(start, end - start);
    const auto at = authority.rfind(L'@');
    if (at != std::wstring::npos) authority = authority.substr(at + 1);
    out.host = Lower(authority);
    out.rest = uri.substr(end);
    return true;
}
// "www." is noise for reading; the rest of the host (subdomains) stays.
inline std::wstring ReadableHost(const std::wstring& host) { return StartsWith(host, L"www.") && host.size() > 4 ? host.substr(4) : host; }
inline std::wstring ReadableRest(const std::wstring& rest) { return rest == L"/" ? L"" : rest; }
// The site an http(s) URL belongs to, as icons are keyed: lower-case host without "www.".
inline std::wstring SiteOf(const std::wstring& url) {
    Parts p;
    if (!Split(url, p) || (p.scheme != L"https" && p.scheme != L"http")) return L"";
    auto host = ReadableHost(p.host); const auto colon = host.find(L':');
    return colon == std::wstring::npos ? host : host.substr(0, colon);
}
// A site's icon file name without extension (<data>\favicons\<name>.png, assets\sites\<name>.png|.ico).
inline std::wstring SiteFileName(const std::wstring& site) {
    std::wstring name = site;
    for (auto& c : name) if (!(iswalnum(c) || c == L'.' || c == L'-')) c = L'_';
    return name;
}

inline std::wstring PercentDecode(const std::wstring& s) {
    std::string bytes; bytes.reserve(s.size());
    const std::string utf8 = NativeChrome::Downloads::ToUtf8(s);
    auto hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
    for (size_t i = 0; i < utf8.size(); ++i) {
        if (utf8[i] == '%' && i + 2 < utf8.size() && hex(utf8[i + 1]) >= 0 && hex(utf8[i + 2]) >= 0) { bytes += static_cast<char>(hex(utf8[i + 1]) * 16 + hex(utf8[i + 2])); i += 2; }
        else bytes += utf8[i];
    }
    std::wstring out;
    return NativeChrome::Downloads::FromUtf8(bytes, out) ? out : s;
}

// « localhost:5173 » → « localhost » and « :5173 » (an IPv6 literal keeps its brackets: « [::1] », « :8080 »).
inline void SplitPort(const std::wstring& host, std::wstring& name, std::wstring& port) {
    const auto close = host.find(L']');
    const auto colon = host.find(L':', close == std::wstring::npos ? 0 : close);
    name = colon == std::wstring::npos ? host : host.substr(0, colon);
    port = colon == std::wstring::npos ? L"" : host.substr(colon);
}
// A project on this computer (Security::Local): exactly the annotation mode's local pages (AnnotationSites::Place::Local).
inline bool IsLocalProject(const std::wstring& uri) { return AnnotationSites::Of(NativeChrome::Downloads::ToUtf8(uri)) == AnnotationSites::Place::Local; }

// `certificateError`: the engine reported an invalid server certificate for the
// document now shown (ICoreWebView2_14::ServerCertificateErrorDetected).
inline Display Describe(const std::wstring& uri, bool certificateError = false) {
    Display d;
    if (uri.empty()) return d;   // about:blank is described as any other address: only the home tab shows an empty field
    Parts p;
    if (Split(uri, p) && (p.scheme == L"https" || p.scheme == L"http")) {
        if (IsLocalProject(uri)) {
            // Paper 1ZX1-0: the host in the primary tone, its port and the path in the secondary one.
            d.security = Security::Local;
            std::wstring name, port; SplitPort(p.host, name, port);
            d.runs = {{name, Tone::Primary}, {port + ReadableRest(p.rest), Tone::Secondary}};
        } else if (certificateError) {
            d.security = Security::CertificateError;
            d.runs = {{p.scheme, Tone::Danger, p.scheme == L"https"}, {L"://", Tone::Secondary}, {p.host, Tone::Primary}, {ReadableRest(p.rest), Tone::Secondary}};
        } else {
            d.security = p.scheme == L"https" ? Security::Secure : Security::Insecure;
            d.runs = {{ReadableHost(p.host), Tone::Primary}, {ReadableRest(p.rest), Tone::Secondary}};
        }
    } else if (Split(uri, p) && p.scheme == L"file") {
        d.security = Security::File;
        std::wstring path = PercentDecode(uri.substr(uri.find(L"://") + 3));
        if (StartsWith(path, L"/") && path.size() > 2 && path[2] == L':') path = path.substr(1); // /C:/… -> C:/…
        const auto slash = path.find_last_of(L"/\\");
        if (slash == std::wstring::npos) d.runs = {{path, Tone::Primary}};
        else d.runs = {{path.substr(0, slash + 1), Tone::Secondary}, {path.substr(slash + 1), Tone::Primary}};
    } else {
        d.security = Security::Other;
        d.runs = {{uri, Tone::Secondary}};
    }
    d.runs.erase(std::remove_if(d.runs.begin(), d.runs.end(), [](const Run& r) { return r.text.empty(); }), d.runs.end());
    return d;
}

// ---- Text typed and not sent (QA 16/12, Adresse 2) ------------------------------
// The field closes without Enter or Échap (another tab, Alt+Tab, a click on the page or the bar): what was typed
// stays with its tab until Enter, Échap or a new navigation of that tab, and comes back with the field.
// `refocus`: the field had the keyboard when it closed for the bar or another application (not for the page),
// so coming back to the tab or the window gives it the keyboard again, as in other browsers.
struct Draft {
    bool kept = false, refocus = false;
    std::wstring text; unsigned long selStart = 0, selEnd = 0;
};
// `shown`: what the field reads when nothing is typed (the page's address, empty on a new tab).
inline Draft DraftOf(const std::wstring& typed, const std::wstring& shown, unsigned long selStart, unsigned long selEnd, bool refocus) {
    Draft d; if (typed == shown) return d;   // nothing typed (Ctrl+L then away): nothing kept
    d.kept = true; d.refocus = refocus; d.text = typed;
    d.selStart = selStart > typed.size() ? static_cast<unsigned long>(typed.size()) : selStart;
    d.selEnd = selEnd > typed.size() ? static_cast<unsigned long>(typed.size()) : selEnd;
    return d;
}
// What the hidden field holds outside editing: the tab's kept text, else its address.
inline std::wstring FieldText(const Draft& d, const std::wstring& shown) { return d.kept ? d.text : shown; }

// ---- Typed text ------------------------------------------------------------
// A path or link wrapped in double quotes (Explorer's « Copier en tant que chemin d'accès »): the quotes go.
inline std::wstring Unquoted(const std::wstring& typed) {
    const std::wstring s = Trim(typed);
    return s.size() >= 2 && s.front() == L'"' && s.back() == L'"' ? Trim(s.substr(1, s.size() - 2)) : s;
}
// A Windows file path: « C:\dossier\page.html », « C:/dossier/page.html », « \\serveur\partage\page.html »
// (also with the \\?\ prefix). Never a host: « localhost:8080/x » or « a:80 » have no slash after the colon.
inline bool LooksLikeWindowsPath(const std::wstring& typed) {
    std::wstring s = Unquoted(typed);
    if (StartsWith(s, L"\\\\?\\UNC\\")) s = L"\\\\" + s.substr(8);
    else if (StartsWith(s, L"\\\\?\\") || StartsWith(s, L"\\\\.\\")) s = s.substr(4);
    const auto letter = [](wchar_t c) { return (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z'); };
    if (s.size() >= 3 && letter(s[0]) && s[1] == L':' && (s[2] == L'\\' || s[2] == L'/')) return true;
    return s.size() > 2 && s[0] == L'\\' && s[1] == L'\\' && s[2] != L'\\' && s.find(L'\\', 2) != std::wstring::npos;
}
// The file: URL of a Windows path, as the engine expects it: drive « file:///C:/a%20b/c.html », share
// « file://serveur/partage/c.html ». Path characters a URL reserves (space, %, #, ?) and every non-ASCII
// character are percent-encoded (UTF-8), so a name such as « 100% #1.html » opens THAT file.
inline std::wstring FileUrlFromPath(const std::wstring& typed) {
    std::wstring s = Unquoted(typed);
    if (StartsWith(s, L"\\\\?\\UNC\\")) s = L"\\\\" + s.substr(8);
    else if (StartsWith(s, L"\\\\?\\") || StartsWith(s, L"\\\\.\\")) s = s.substr(4);
    for (auto& c : s) if (c == L'\\') c = L'/';
    auto encode = [](const std::wstring& part) {
        std::wstring q;
        for (unsigned char c : NativeChrome::Downloads::ToUtf8(part)) {
            const bool keep = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || std::wstring(L"-._~!$&'()*+,;=:@/").find(static_cast<wchar_t>(c)) != std::wstring::npos;
            if (keep) q += static_cast<wchar_t>(c);
            else { static const wchar_t* digits = L"0123456789ABCDEF"; q += L'%'; q += digits[c >> 4]; q += digits[c & 15]; }
        }
        return q;
    };
    if (StartsWith(s, L"//")) {   // \\serveur\partage\… : the server is the URL's host
        const auto slash = s.find(L'/', 2);
        const std::wstring host = s.substr(2, slash == std::wstring::npos ? std::wstring::npos : slash - 2);
        return L"file://" + Lower(host) + (slash == std::wstring::npos ? L"/" : encode(s.substr(slash)));
    }
    return L"file:///" + encode(s);
}
// An http(s) address the engine accepts: a host with no blank, control or forbidden host character, a port
// that fits and no dotted number it rejects as an IPv4 address ("1.2.3.4.5"). The engine's Navigate refuses the others
// (E_INVALIDARG), so they are searched when typed and dropped from a restored session. Other schemes: not judged here.
inline bool Navigable(const std::wstring& url) {
    const std::wstring low = Lower(url);
    if (!StartsWith(low, L"https://") && !StartsWith(low, L"http://")) return true;
    Parts p;
    if (!Split(url, p)) return false;
    std::wstring host = p.host;
    for (wchar_t c : host) if (c <= 0x20 || c == 0x7f) return false;   // a blank in the path is escaped by the engine
    if (!host.empty() && host[0] == L'[') return host.find(L']') != std::wstring::npos;   // IPv6 literal: kept as typed
    const auto colon = host.rfind(L':');
    if (colon != std::wstring::npos) {
        const std::wstring port = host.substr(colon + 1); host = host.substr(0, colon);
        if (port.size() > 5 || port.find_first_not_of(L"0123456789") != std::wstring::npos || (!port.empty() && std::stol(port) > 65535)) return false;
    }
    if (host.empty() || host.find_first_of(L"<>^|:") != std::wstring::npos) return false;
    if (host.back() == L'.') host.pop_back();
    const auto lastDot = host.rfind(L'.');
    const std::wstring last = lastDot == std::wstring::npos ? host : host.substr(lastDot + 1);
    if (last.empty() || last.find_first_not_of(L"0123456789") != std::wstring::npos) return true;   // a name, not a number
    std::vector<std::wstring> labels;
    for (std::size_t start = 0;;) { const auto dot = host.find(L'.', start); labels.push_back(host.substr(start, dot - start)); if (dot == std::wstring::npos) break; start = dot + 1; }
    if (labels.size() > 4) return false;
    for (std::size_t i = 0; i < labels.size(); ++i) {
        const auto& label = labels[i];
        if (label.empty() || label.size() > 10 || label.find_first_not_of(L"0123456789") != std::wstring::npos || (label.size() > 1 && label[0] == L'0')) return true;   // hex/octal forms: the engine decides
        const unsigned long long value = std::stoull(label);
        if (i + 1 < labels.size() ? value > 255 : value >= (1ull << (8 * (5 - labels.size())))) return false;
    }
    return true;
}
// What the address field (and a link given on the command line) opens: one rule for both.
enum class Typed { Empty, Url, Sandbox, Search };
struct Resolution { Typed kind = Typed::Empty; std::wstring value; };   // Url: the URL; Search: the trimmed words
inline Resolution Resolve(const std::wstring& typed) {
    const std::wstring s = Trim(typed);
    if (s.empty()) return {};
    if (s == L"about:blank") return {Typed::Url, s};
    const std::wstring low = Lower(s);
    if (low == L"browser://debug" || low == L"browser://sandbox") return {Typed::Sandbox, L""};
    if (StartsWith(low, L"https://") || StartsWith(low, L"http://")) return Navigable(s) ? Resolution{Typed::Url, s} : Resolution{Typed::Search, s};
    if (StartsWith(low, L"file:") && s.size() > 5) return {Typed::Url, s};   // file:///C:/… as typed
    if (LooksLikeWindowsPath(s)) return {Typed::Url, FileUrlFromPath(s)};
    if (s.find_first_of(L" \t") == std::wstring::npos && s.find(L"://") == std::wstring::npos && (s.find(L'.') != std::wstring::npos || StartsWith(low, L"localhost")) && Navigable(L"https://" + s))
        return {Typed::Url, L"https://" + s};
    return {Typed::Search, s};
}
// Same rule as Resolve (the host's Destination()): an explicit http(s) or file link, a Windows path, or a single
// word with a dot (or localhost) is an address; anything else searches.
inline bool LooksLikeAddress(const std::wstring& typed) {
    const auto kind = Resolve(typed).kind;
    return kind == Typed::Url;
}
// A typed file link or Windows path (no site, no favicon to look up).
inline bool LooksLikeFile(const std::wstring& typed) { return StartsWith(Lower(Trim(typed)), L"file:") || LooksLikeWindowsPath(typed); }
// RFC 3986 unreserved characters stay; every other UTF-8 byte is %XX.
inline std::wstring PercentEncode(const std::wstring& s) {
    std::wstring q;
    for (unsigned char c : NativeChrome::Downloads::ToUtf8(s)) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') q += static_cast<wchar_t>(c);
        else { static const wchar_t* digits = L"0123456789ABCDEF"; q += L'%'; q += digits[c >> 4]; q += digits[c & 15]; }
    }
    return q;
}

// ---- History ---------------------------------------------------------------
struct Visit {
    std::wstring url, title;
    int visits = 0;
    std::int64_t last = 0; // Unix ms
};
// What a suggestion shows and matches: no scheme, no "www.", no lone root "/".
inline std::wstring MatchText(const std::wstring& url) {
    Parts p;
    if (!Split(url, p) || (p.scheme != L"https" && p.scheme != L"http")) return url;
    return ReadableHost(p.host) + ReadableRest(p.rest);
}
// One entry per page: scheme and host compare case-insensitively, "/" root equals none.
inline std::wstring Key(const std::wstring& url) {
    Parts p;
    if (!Split(url, p)) return url;
    return p.scheme + L"://" + p.host + ReadableRest(p.rest);
}
inline bool Recordable(const std::wstring& url) {
    Parts p;
    return Split(url, p) && (p.scheme == L"https" || p.scheme == L"http" || p.scheme == L"file") && url.size() < 4096 && url.find(L'\0') == std::wstring::npos;
}

// A host a person could mean: dot-separated labels, none empty (so "lemonde..fr" is a
// typo, not a page), letters, digits, '-' or any non-ASCII letter (IDN), an optional
// numeric port; or "localhost". IPv6 literals are bracketed and kept as typed.
inline bool PlausibleHost(const std::wstring& hostPort) {
    if (hostPort.empty()) return false;
    if (hostPort[0] == L'[') return hostPort.find(L']') != std::wstring::npos;
    std::wstring host = hostPort; const auto colon = host.rfind(L':');
    if (colon != std::wstring::npos) {
        const std::wstring port = host.substr(colon + 1); host = host.substr(0, colon);
        if (port.empty() || port.size() > 5 || port.find_first_not_of(L"0123456789") != std::wstring::npos) return false;
    }
    if (host.empty() || host.front() == L'.' || host.back() == L'.' || host.find(L"..") != std::wstring::npos) return false;
    for (wchar_t c : host) if (!(c >= 0x80 || iswalnum(c) || c == L'-' || c == L'.')) return false;
    return host.find(L'.') != std::wstring::npos || Lower(host) == L"localhost";
}
// A bookmark address typed by hand (never a search): trimmed; an explicit scheme must be
// http, https or file; otherwise text that looks like an address gets https://.
// Empty result = refused ("Adresse non valide").
inline std::wstring Normalize(const std::wstring& typed) {
    const std::wstring s = Trim(typed);
    if (s.empty() || s.size() >= 4096 || s.find_first_of(L" \t\r\n") != std::wstring::npos) return L"";
    const std::wstring low = Lower(s);
    if (low.find(L"://") != std::wstring::npos) {
        Parts p; if (!Split(s, p) || !Recordable(s)) return L"";
        if (p.scheme == L"file") return s.size() > 8 ? s : L"";
        return PlausibleHost(p.host) ? s : L"";
    }
    const auto colon = low.find(L':');
    // "mailto:x", "javascript:…": a scheme without "//" is never an address. "host:port" is.
    if (colon != std::wstring::npos && !StartsWith(low, L"localhost") && low.find(L'.') > colon && low.find(L'/') > colon) {
        const auto after = low.substr(colon + 1);
        if (after.empty() || !iswdigit(after[0])) return L"";
    }
    const auto end = s.find_first_of(L"/?#");
    if (!PlausibleHost(s.substr(0, end))) return L"";
    return L"https://" + s;
}

class History {
public:
    static constexpr size_t Limit = 1000, KeptMostVisited = 50;   // the most visited pages never leave a full history…
    static constexpr int KeptMinVisits = 5;                        // …from this number of visits on
    const std::vector<Visit>& Items() const { return items_; }
    // A completed top-level navigation. Returns false when nothing was recorded.
    bool Record(const std::wstring& url, const std::wstring& title, std::int64_t now) {
        if (!Recordable(url)) return false;
        auto* v = Find(url);
        if (!v) {
            Evict(Limit - 1);
            v = Add({url, L"", 0, 0});
        }
        ++v->visits; v->last = now; // the first spelling of the URL is kept
        if (!title.empty()) v->title = title;
        return true;
    }
    // A page brought from another browser (src/browser-import.h). Never evicts and never replaces:
    // an existing page keeps its first spelling and title, its count/last visit become the max of
    // both (so importing the same source twice changes nothing); a new page needs free room.
    enum class Imported { Added, Present, Full, Refused };
    Imported Import(const std::wstring& url, const std::wstring& title, int visits, std::int64_t last) {
        if (!Recordable(url) || last <= 0) return Imported::Refused;
        if (auto* v = Find(url)) {
            v->visits = std::max(v->visits, std::max(1, visits)); v->last = std::max(v->last, last);
            if (v->title.empty() && !title.empty()) v->title = Clean(title);
            return Imported::Present;
        }
        if (items_.size() >= Limit) return Imported::Full;
        Add({url, Clean(title), std::max(1, visits), last});
        return Imported::Added;
    }
    bool SetTitle(const std::wstring& url, const std::wstring& title) {
        auto* v = Find(url);
        if (!v || title.empty() || v->title == title) return false;
        v->title = title; return true;
    }
    bool Remove(const std::wstring& url) {
        const auto at = index_.find(Key(url));
        if (at == index_.end()) return false;
        EraseAt(at->second); return true;
    }
    // Removes every page of a host (the aggregated "github.com" suggestion).
    bool RemoveHost(const std::wstring& host) {
        return EraseIf([&](size_t i) { Parts p; return Split(items_[i].url, p) && ReadableHost(p.host) == host; });
    }
    // QA Adresse 3: the pages a removal takes (to put back with « Annuler »), then removed.
    std::vector<Visit> TakePage(const std::wstring& url) { std::vector<Visit> out; if (auto* v = Find(url)) { out.push_back(*v); Remove(url); } return out; }
    std::vector<Visit> TakeHost(const std::wstring& host) {
        std::vector<Visit> out; for (const auto& v : items_) { Parts p; if (Split(v.url, p) && ReadableHost(p.host) == host) out.push_back(v); }
        if (!out.empty()) RemoveHost(host);
        return out;
    }
    // A taken page put back as it was (visits, last visit, title). Visited again meanwhile: both counts, the latest date.
    void Restore(const Visit& page) {
        if (auto* v = Find(page.url)) { v->visits += page.visits; v->last = std::max(v->last, page.last); if (v->title.empty()) v->title = page.title; return; }
        Evict(Limit - 1);
        Add(page);
    }
    // The remembered title of a page, empty when unknown (a restored tab saved without its title).
    std::wstring TitleOf(const std::wstring& url) const { const auto* v = FindKey(Key(url)); return v ? v->title : std::wstring(); }
    // Whether any remembered page still belongs to `site` (see SiteOf).
    bool HasSite(const std::wstring& site) const { for (auto& v : items_) if (SiteOf(v.url) == site) return true; return false; }
    void Clear() { items_.clear(); keys_.clear(); index_.clear(); }
    bool operator==(const History& o) const {
        if (items_.size() != o.items_.size()) return false;
        for (size_t i = 0; i < items_.size(); ++i) { const auto& a = items_[i]; const auto& b = o.items_[i]; if (a.url != b.url || a.title != b.title || a.visits != b.visits || a.last != b.last) return false; }
        return true;
    }
    // Three-way merge for the interprocess store (src/profile-store.h): visits counted here since
    // `base` are added to the file's counts; a page removed here is removed there; a page removed in
    // another window comes back only with visits made after its removal (never its old count).
    static History Merge(const History& base, const History& mine, const History& theirs) {
        History r = theirs;
        // Keys are indexed (PERF-01): one hash lookup per page instead of a scan of every page.
        std::unordered_set<std::wstring> gone;
        for (const auto& k : base.keys_) if (!mine.index_.count(k)) gone.insert(k);
        if (!gone.empty()) r.EraseIf([&](size_t i) { return gone.count(r.keys_[i]) != 0; });
        for (size_t i = 0; i < mine.items_.size(); ++i) {
            const Visit& m = mine.items_[i]; const std::wstring& key = mine.keys_[i];
            const Visit* b = base.FindKey(key);
            const int fresh = b ? std::max(0, m.visits - b->visits) : m.visits;
            Visit* v = r.FindKey(key);
            if (v) { v->visits += fresh; if (m.last > v->last) { v->last = m.last; if (!m.title.empty()) v->title = m.title; } else if (b && m.title != b->title && !m.title.empty()) v->title = m.title; }
            else if (fresh > 0) r.Add({m.url, m.title, fresh, m.last}, key);
        }
        r.Evict(Limit);   // once every page is in, with its visits: the same pages stay whichever window saves last
        return r;
    }
    void Write(std::ostream& out) const {
        out << "browser-history 1\n";
        for (auto& v : items_) out << v.visits << '\t' << v.last << '\t' << NativeChrome::Downloads::ToUtf8(v.url) << '\t' << NativeChrome::Downloads::ToUtf8(Clean(v.title)) << '\n';
    }
    static History Read(std::istream& in) {
        History h; std::string line;
        if (!std::getline(in, line)) return h;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line != "browser-history 1") return h;
        while (std::getline(in, line) && h.items_.size() < Limit) {
            Visit v; if (!ParseLine(line, v)) continue;
            std::wstring key = Key(v.url);
            if (h.index_.count(key)) continue;
            h.Add(std::move(v), std::move(key));
        }
        return h;
    }
    // Every page that can still be read in a damaged file, its first line included (src/history-file.h).
    static History Recover(const std::string& bytes) {
        History h; std::istringstream in(bytes);
        for (std::string line; std::getline(in, line);) {
            Visit v; if (!ParseLine(line, v)) continue;
            if (auto* known = h.Find(v.url)) { known->visits = std::max(known->visits, v.visits); known->last = std::max(known->last, v.last); } else h.Add(std::move(v));
        }
        h.Evict(Limit); return h;
    }
    const Visit* At(const std::wstring& url) const { return FindKey(Key(url)); }
    template <class F> bool RemoveWhere(F drop) { return EraseIf([&](size_t i) { return drop(items_[i]); }); }
private:
    std::vector<Visit> items_;
    // PERF-01: keys_[i] is Key(items_[i].url), computed once; index_ maps each key to its position
    // (keys are unique: a page is never added twice), so a lookup no longer re-keys every page.
    std::vector<std::wstring> keys_;
    std::unordered_map<std::wstring, size_t> index_;
    static std::wstring Clean(std::wstring s) { for (auto& c : s) if (c == L'\t' || c == L'\n' || c == L'\r' || c == L'\0') c = L' '; return s; }
    // One line of the file; false: not a page. A title is cut at a zero byte (the end of a file that was never written).
    static bool ParseLine(std::string& line, Visit& v) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<std::string> f; size_t start = 0;
        for (size_t tab; (tab = line.find('\t', start)) != std::string::npos; start = tab + 1) f.push_back(line.substr(start, tab - start));
        f.push_back(line.substr(start));
        if (f.size() != 4) return false;
        try { v.visits = std::max(1, std::stoi(f[0])); v.last = std::stoll(f[1]); } catch (...) { return false; }
        f[3].resize(std::min(f[3].size(), f[3].find('\0')));
        return NativeChrome::Downloads::FromUtf8(f[2], v.url) && NativeChrome::Downloads::FromUtf8(f[3], v.title) && Recordable(v.url);
    }
    Visit* Find(const std::wstring& url) { return FindKey(Key(url)); }
    Visit* FindKey(const std::wstring& key) { const auto at = index_.find(key); return at == index_.end() ? nullptr : &items_[at->second]; }
    const Visit* FindKey(const std::wstring& key) const { const auto at = index_.find(key); return at == index_.end() ? nullptr : &items_[at->second]; }
    Visit* Add(Visit v) { std::wstring key = Key(v.url); return Add(std::move(v), std::move(key)); }
    Visit* Add(Visit v, std::wstring key) {
        index_.emplace(key, items_.size()); keys_.push_back(std::move(key)); items_.push_back(std::move(v));
        return &items_.back();
    }
    void EraseAt(size_t i) {
        index_.erase(keys_[i]); items_.erase(items_.begin() + static_cast<std::ptrdiff_t>(i)); keys_.erase(keys_.begin() + static_cast<std::ptrdiff_t>(i));
        for (auto& e : index_) if (e.second > i) --e.second;
    }
    // Erases every page for which `drop(i)` holds, keeping the order of the others; one pass.
    template <class F> bool EraseIf(F drop) {
        size_t out = 0; const size_t before = items_.size();
        for (size_t i = 0; i < before; ++i) {
            if (drop(i)) continue;
            if (out != i) { items_[out] = std::move(items_[i]); keys_[out] = std::move(keys_[i]); }
            ++out;
        }
        if (out == before) return false;
        items_.resize(out); keys_.resize(out); index_.clear();
        for (size_t i = 0; i < out; ++i) index_.emplace(keys_[i], i);
        return true;
    }
    // Down to `room` pages: the ones whose last visit is the oldest leave (the same date: the fewest visits). The
    // KeptMostVisited most visited pages are no candidates: a site opened often, then left alone, stays suggested (item 447).
    void Evict(size_t room) {
        if (items_.size() <= room) return;
        std::vector<size_t> often, leaving;
        for (size_t i = 0; i < items_.size(); ++i) (items_[i].visits >= KeptMinVisits ? often : leaving).push_back(i);
        if (often.size() > KeptMostVisited) {
            const auto rest = often.begin() + static_cast<std::ptrdiff_t>(KeptMostVisited);
            std::nth_element(often.begin(), rest, often.end(), [&](size_t a, size_t b) { const Visit &x = items_[a], &y = items_[b]; return x.visits != y.visits ? x.visits > y.visits : x.last != y.last ? x.last > y.last : keys_[a] < keys_[b]; });
            leaving.insert(leaving.end(), rest, often.end());
        }
        const size_t count = std::min(items_.size() - room, leaving.size()); if (!count) return;
        std::nth_element(leaving.begin(), leaving.begin() + static_cast<std::ptrdiff_t>(count - 1), leaving.end(), [&](size_t a, size_t b) { const Visit &x = items_[a], &y = items_[b]; return x.last != y.last ? x.last < y.last : x.visits != y.visits ? x.visits < y.visits : keys_[a] < keys_[b]; });
        if (count == 1) { EraseAt(leaving[0]); return; }
        std::vector<bool> out(items_.size()); for (size_t i = 0; i < count; ++i) out[leaving[i]] = true;
        EraseIf([&](size_t i) { return out[i]; });
    }
};

// ---- Suggestions -----------------------------------------------------------
enum class Kind { Site, Address, Search };
struct Suggestion {
    Kind kind = Kind::Search;
    std::wstring url;   // Site: the page; Address/Search: empty (the host resolves them)
    std::wstring text;  // main label (MatchText for sites, the typed text otherwise)
    std::wstring title; // Site: page title, may be empty
    size_t match = std::wstring::npos, matchLength = 0; // highlighted range of `text`
    bool host = false;  // Site row aggregating every page of one host
    int pages = 0;      // host row: how many pages it takes away (QA Adresse 3: « gitlab.com · 12 pages »)
    std::wstring site;  // Site/Address: the site whose remembered favicon the row shows
    bool popular = false; // from the bundled list (never visited): not removable
    std::wstring alias;   // popular row matched by this alias ("gmail" -> mail.google.com)
};
struct Suggestions {
    std::vector<Suggestion> rows;
    std::wstring completion; // inline completion appended after the typed text (selected)
};
constexpr size_t MaxSites = 4;

// Bundled list of popular sites (assets\popular-sites.txt), so a site never visited
// is still offered by name: "yout" -> youtube.com. Read once; no network, ever.
struct PopularSite { std::wstring host, name; std::vector<std::wstring> aliases; };
inline std::vector<PopularSite> ReadPopular(std::istream& in) {
    std::vector<PopularSite> sites; std::string line;
    if (!std::getline(in, line)) return sites;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.rfind("\xEF\xBB\xBF", 0) == 0) line.erase(0, 3);
    if (line != "# browser popular sites 1") return sites;   // i18n-exempt: file format header
    while (std::getline(in, line) && sites.size() < 5000) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        std::wstring wide; if (!NativeChrome::Downloads::FromUtf8(line, wide)) continue;
        std::vector<std::wstring> f; size_t start = 0;
        for (size_t tab; (tab = wide.find(L'\t', start)) != std::wstring::npos; start = tab + 1) f.push_back(wide.substr(start, tab - start));
        f.push_back(wide.substr(start));
        PopularSite site; site.host = Lower(Trim(f[0]));
        if (site.host.empty() || site.host.find_first_of(L" /:?#") != std::wstring::npos) continue;
        site.name = f.size() > 1 ? Trim(f[1]) : L"";
        if (f.size() > 2) { std::wstring a; for (wchar_t c : Lower(f[2]) + L" ") { if (c == L' ') { if (!a.empty()) site.aliases.push_back(a); a.clear(); } else a += c; } }
        sites.push_back(std::move(site));
    }
    return sites;
}

// Visits per http(s) host (readable, without "www."), summing its pages; `url` is the
// visited root page when there is one, else the host's root. Shared by the address
// suggestions' host rows and the new tab page's most visited sites.
struct HostTotal { std::wstring host, title, url; int visits = 0, pages = 0; std::int64_t last = 0; bool root = false; };
inline std::vector<HostTotal> HostTotals(const History& history) {
    std::vector<HostTotal> hosts;
    for (auto& v : history.Items()) {
        Parts p;
        if (!Split(v.url, p) || (p.scheme != L"https" && p.scheme != L"http")) continue;
        const std::wstring host = ReadableHost(p.host);
        auto it = std::find_if(hosts.begin(), hosts.end(), [&](const HostTotal& h) { return h.host == host; });
        if (it == hosts.end()) { hosts.push_back({host, L"", p.scheme + L"://" + p.host + L"/", 0, 0, false}); it = hosts.end() - 1; }
        it->visits += v.visits; ++it->pages; it->last = std::max(it->last, v.last);
        if (ReadableRest(p.rest).empty()) { it->root = true; it->title = v.title; it->url = v.url; }
    }
    return hosts;
}
// Most visited sites, best first (visits, then most recent): the new tab page's tiles.
inline std::vector<HostTotal> TopSites(const History& history, size_t max) {
    auto hosts = HostTotals(history);
    std::stable_sort(hosts.begin(), hosts.end(), [](const HostTotal& a, const HostTotal& b) { return a.visits != b.visits ? a.visits > b.visits : a.last > b.last; });
    if (hosts.size() > max) hosts.resize(max);
    return hosts;
}

// `typed` is what the user typed (without any inline completion). `inlineAllowed`
// is false right after a deletion, so Backspace can remove the completion.
// `popular` (optional) ranks after the history: visited sites always come first.
inline Suggestions Suggest(const std::wstring& typed, const History& history, bool inlineAllowed = true, const std::vector<PopularSite>* popular = nullptr) {
    Suggestions out;
    const std::wstring query = Trim(typed);
    if (query.empty()) return out;
    const std::wstring q = Lower(query);
    struct Candidate { Suggestion row; int tier; int visits; std::int64_t last; };
    std::vector<Candidate> found;
    auto consider = [&](Suggestion row, const std::wstring& title, int visits, std::int64_t last) {
        const std::wstring text = Lower(row.text);
        const auto at = text.find(q);
        int tier = -1;
        if (at == 0) tier = 0;
        else if (at != std::wstring::npos) tier = (text[at - 1] == L'.' || text[at - 1] == L'/') ? 1 : 2;
        else if (Lower(title).find(q) != std::wstring::npos) tier = 3;
        if (tier < 0) return;
        if (at != std::wstring::npos) { row.match = at; row.matchLength = q.size(); }
        found.push_back({std::move(row), tier * 2, visits, last}); // history: even tiers
    };
    // Host rows: one per visited host, summing its pages, so "git" offers github.com
    // even when only deep pages were visited (two or more). A visited root page becomes that row.
    for (auto& h : HostTotals(history)) {
        if (!h.root && h.pages < 2) continue; // a single deep page is its own row
        Suggestion row; row.kind = Kind::Site; row.url = h.url; row.text = h.host; row.title = h.title; row.host = !h.root; row.pages = h.pages; row.site = SiteOf(h.url);
        consider(row, h.title, h.visits, h.last);
    }
    for (auto& v : history.Items()) {
        const std::wstring text = MatchText(v.url);
        Parts p;
        if (Split(v.url, p) && (p.scheme == L"https" || p.scheme == L"http") && ReadableRest(p.rest).empty()) continue; // the host row
        Suggestion row; row.kind = Kind::Site; row.url = v.url; row.text = text; row.title = v.title; row.site = SiteOf(v.url);
        consider(row, v.title, v.visits, v.last);
    }
    // Popular sites interleave one step below the history at each match quality (odd
    // tiers), in list order; a host the history already offers is not repeated.
    if (popular) {
        for (size_t i = 0; i < popular->size(); ++i) {
            const auto& p = (*popular)[i];
            if (std::any_of(found.begin(), found.end(), [&](const Candidate& c) { return c.row.text == p.host; })) continue;
            Suggestion row; row.kind = Kind::Site; row.url = L"https://" + p.host + L"/"; row.text = p.host; row.title = p.name;
            row.site = SiteOf(row.url); row.popular = true;
            const auto at = p.host.find(q);
            int tier = -1;
            if (at == 0) tier = 0;
            else if (at != std::wstring::npos) tier = (p.host[at - 1] == L'.' || p.host[at - 1] == L'/') ? 1 : 2;
            if (tier != 0) for (auto& a : p.aliases) if (StartsWith(a, q)) { tier = 0; row.alias = a; break; } // "gma" -> Gmail
            if (tier < 0 && Lower(p.name).find(q) != std::wstring::npos) tier = 3;
            if (tier < 0) continue;
            if (at != std::wstring::npos && row.alias.empty()) { row.match = at; row.matchLength = q.size(); }
            found.push_back({std::move(row), tier * 2 + 1, 0, -static_cast<std::int64_t>(i)});
        }
    }
    std::stable_sort(found.begin(), found.end(), [](const Candidate& a, const Candidate& b) {
        if (a.tier != b.tier) return a.tier < b.tier;
        if (a.visits != b.visits) return a.visits > b.visits;
        if (a.last != b.last) return a.last > b.last;
        return a.row.text.size() < b.row.text.size();
    });
    for (auto& c : found) { if (out.rows.size() == MaxSites) break; out.rows.push_back(std::move(c.row)); }

    const bool address = LooksLikeAddress(query);
    // Inline completion: only to a whole host, so Enter opens what the field shows. A
    // popular site needs two typed characters; an alias completes as the alias.
    const Suggestion* top = out.rows.empty() ? nullptr : &out.rows.front();
    const bool plain = top && query == typed && (!top->popular || query.size() >= 2);
    if (inlineAllowed && plain && !top->alias.empty() && query.size() < top->alias.size())
        out.completion = top->alias.substr(query.size());
    else if (inlineAllowed && plain && top->alias.empty() && top->match == 0 && query.size() < top->text.size() && top->text.find_first_of(L"/?#") == std::wstring::npos)
        out.completion = top->text.substr(query.size());
    const bool exact = top && (Lower(top->text) == q || (!top->alias.empty() && top->alias == q));
    if (address && out.completion.empty() && !exact) {
        Suggestion go; go.kind = Kind::Address; go.text = query;
        if (!LooksLikeFile(query)) go.site = SiteOf(StartsWith(Lower(query), L"http://") || StartsWith(Lower(query), L"https://") ? query : L"https://" + query);
        out.rows.insert(out.rows.begin(), go);
    }
    Suggestion search; search.kind = Kind::Search; search.text = query;
    // Row 0 is what Enter opens. Without an inline completion (or an exact site, or an
    // address) that must be what the field shows: a search for the typed words.
    if (out.completion.empty() && !exact && !address) out.rows.insert(out.rows.begin(), search);
    else out.rows.push_back(search);
    return out;
}

} // namespace AddressBar
