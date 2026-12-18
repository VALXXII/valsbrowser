#pragma once
// Script-opened windows (window.open, target=_blank): the request's lifecycle, independent of COM so native
// fakes can test it (tests/popup/popup_host_test.cpp). design/popup-window-target-report.md.
//
// One Request per NewWindowRequested the host accepts. The engine's deferral is held from the event until the
// target is assigned (put_NewWindow) and its post-assignment hooks are installed, or until the request fails.
// Finish() is the ONLY way out, and it runs exactly once whatever ends the request (success, any failure, the
// opener or target tab closing, the owning profile going cold/disposed, window close, terminal halt):
//   terminal flag first (reentrancy: a completion that runs nested code cannot finish twice), out of the
//   registry, the deferral completed, then the request arguments/environment released; on failure the target
//   placeholder is dropped (never a recently-closed entry, never the window's last-tab close).
// A late controller or script completion arriving after Finish sees `terminal` and only cleans up.
#include <algorithm>
#include <functional>
#include <optional>
#include <memory>
#include <string>
#include <vector>

namespace PopupHost {

struct Request {
    const void* owner = nullptr;       // the opener's workspace (profile) — the target is created there, always
    unsigned opener = 0, target = 0;   // tab serials (identity; indexes move)
    bool terminal = false, assigned = false, userInitiated = false, blank = false, qaHeld = false;
    int waits = 0;                     // readiness barrier: controller setup + each initial document script
    std::function<void()> complete;    // completes and releases the engine deferral (called exactly once)
    std::function<void()> release;     // releases the retained args / captured environment
    std::function<void()> dropTarget;  // failure: removes the placeholder / closes the unassigned or failed target
    std::function<void()> ready;       // barrier reached zero: revalidate, assign, post-assignment hooks, Finish
    std::shared_ptr<void> com;         // the host's COM state (args, deferral guard, environment): released by Finish
};
using RequestPtr = std::shared_ptr<Request>;

class Registry {
public:
    void Add(const RequestPtr& r) { items_.push_back(r); }
    std::size_t Size() const { return items_.size(); }
    bool Pending(const void* owner) const {
        for (const auto& r : items_) if (r->owner == owner) return true;
        return false;
    }
    // Exactly once. success=false drops the target. Returns false when the request had already finished.
    bool Finish(const RequestPtr& r, bool success) {
        if (!r || r->terminal) return false;
        r->terminal = true;
        for (auto it = items_.begin(); it != items_.end(); ++it) if (*it == r) { items_.erase(it); break; }
        ++finished_;
        if (auto c = std::move(r->complete)) c();
        r->complete = nullptr;
        if (!success) { if (auto d = std::move(r->dropTarget)) d(); }
        r->dropTarget = nullptr; r->ready = nullptr;
        if (auto rel = std::move(r->release)) rel();
        r->release = nullptr;
        r->com.reset();   // last: its deferral guard completes in its destructor if `complete` was never set
        return true;
    }
    // Cancels (failure) every pending request matching `pred`; a snapshot, so Finish may run nested code safely.
    template <class P> int CancelIf(P pred) {
        std::vector<RequestPtr> victims;
        for (const auto& r : items_) if (pred(*r)) victims.push_back(r);
        int n = 0;
        for (auto& r : victims) n += Finish(r, false) ? 1 : 0;
        return n;
    }
    int CancelOwner(const void* owner) { return CancelIf([owner](const Request& r) { return r.owner == owner; }); }
    int CancelTab(unsigned serial) { return CancelIf([serial](const Request& r) { return serial && (r.opener == serial || r.target == serial); }); }
    int CancelAll() { return CancelIf([](const Request&) { return true; }); }
    unsigned Finished() const { return finished_; }

    // Readiness barrier. Arm(n) before starting n asynchronous steps; Step(ok) when each ends.
    static void Arm(const RequestPtr& r, int n) { if (r && !r->terminal) r->waits += n; }
    void Step(const RequestPtr& r, bool ok) {
        if (!r || r->terminal) return;
        if (!ok) { Finish(r, false); return; }
        if (--r->waits == 0 && r->ready) { auto go = r->ready; go(); }
    }

private:
    std::vector<RequestPtr> items_;
    unsigned finished_ = 0;
};

// Initial target the host admits (unchanged HTTP(S) admission, plus the exact blank document). Everything else is
// refused while still marked handled: file:, data:, javascript:, internal/debug pages, other schemes.
inline bool AdmitInitialUri(const std::wstring& uri, bool (*isSandbox)(const std::wstring&)) {
    if (uri == L"about:blank") return true;
    const bool web = uri.rfind(L"https://", 0) == 0 || uri.rfind(L"http://", 0) == 0;
    return web && !(isSandbox && isSandbox(uri));
}

// `uri` starts with `prefix` (lower case ASCII), whatever the case of its letters.
inline bool StartsNoCase(const std::wstring& uri, const wchar_t* prefix) {
    size_t i = 0;
    for (; prefix[i]; ++i) { if (i >= uri.size()) return false; wchar_t c = uri[i]; if (c >= L'A' && c <= L'Z') c = wchar_t(c - L'A' + L'a'); if (c != prefix[i]) return false; }
    return true;
}
// The origin of an http(s) address: « scheme://host[:port] », lower case, without user info; empty for anything else.
inline std::wstring WebOrigin(const std::wstring& uri) {
    std::wstring scheme;
    if (StartsNoCase(uri, L"https://")) scheme = L"https://";
    else if (StartsNoCase(uri, L"http://")) scheme = L"http://";
    else return L"";
    std::wstring host = uri.substr(scheme.size());
    host = host.substr(0, host.find_first_of(L"/?#\\"));
    if (const auto at = host.rfind(L'@'); at != std::wstring::npos) host = host.substr(at + 1);
    if (host.empty()) return L"";
    for (auto& c : host) if (c >= L'A' && c <= L'Z') c = wchar_t(c - L'A' + L'a');
    return scheme + host;
}

// A document the page made itself and opens in a new tab (QA Fenêtres 17: an invoice or a statement as a PDF,
// window.open(URL.createObjectURL(blob))): admitted when it is a blob: of the opener page's OWN origin, and, when the
// engine says which frame asked, of that frame's origin too. Never another origin's blob (an ad frame of another site),
// never blob:null (a sandboxed or opaque document), never data: or any other scheme (still refused, as before).
inline bool AdmitOwnBlob(const std::wstring& uri, const std::wstring& openerPage, const std::wstring& sourceFrame) {
    if (uri.size() < 6 || !StartsNoCase(uri, L"blob:")) return false;
    const std::wstring made = WebOrigin(uri.substr(5));
    if (made.empty() || made != WebOrigin(openerPage)) return false;
    return sourceFrame.empty() || made == WebOrigin(sourceFrame);
}

// A refused window toward an application rather than a page (figma://…, zoommtg:, mailto: in a new tab or a
// window.open): never a tab of ours, but Chrome and Edge still ask « Ouvrir l'application ? » for it, as for the same
// link opened in the page. WebView2 raises no LaunchingExternalUriScheme for it (no navigation ever starts once the
// window is refused), so the host asks itself. Only for a link the person clicked (IsUserInitiated: their popup
// blocker drops the others), never for the engine's own schemes. The host then applies its security denylist
// (ExternalSchemeRefused) and asks only when Windows has an application for the scheme.
inline bool ExternalAppWindow(const std::wstring& uri, bool userInitiated) {
    if (!userInitiated) return false;
    const auto colon = uri.find(L':');
    if (colon == std::wstring::npos || colon < 2) return false;
    std::wstring scheme = uri.substr(0, colon);
    for (auto& c : scheme) if (c >= L'A' && c <= L'Z') c = wchar_t(c - L'A' + L'a');
    for (const wchar_t* own : {L"http", L"https", L"about", L"blob", L"data", L"file", L"filesystem", L"javascript", L"chrome",
                               L"chrome-extension", L"chrome-untrusted", L"chrome-error", L"devtools", L"edge", L"view-source", L"ws", L"wss"})
        if (scheme == own) return false;
    return true;
}

// QA Fenêtres 17: a refused window the person clicked for, as the « Document non ouvert » card tells it.
//   Data: a data: document (its content is in the address): the card offers « Enregistrer le document ».
//   OtherSite: a blob: made by another site than the page.
//   Other: file:, javascript:, blob:null, a blob: of the page's site asked by a frame of another site, an internal page.
//   None: no card (a web address, the blank document, a link toward an application: those have their own paths).
enum class RefusedDocument { None, Data, OtherSite, Other };
inline RefusedDocument ClassifyRefused(const std::wstring& uri, const std::wstring& openerPage) {
    if (StartsNoCase(uri, L"data:")) return RefusedDocument::Data;
    if (StartsNoCase(uri, L"blob:")) {
        const std::wstring made = WebOrigin(uri.substr(5));
        return made.empty() || made == WebOrigin(openerPage) ? RefusedDocument::Other : RefusedDocument::OtherSite;
    }
    if (StartsNoCase(uri, L"about:blank")) return RefusedDocument::None;
    for (const wchar_t* p : {L"file:", L"javascript:", L"filesystem:", L"about:", L"chrome:", L"chrome-untrusted:", L"chrome-error:",
                             L"chrome-extension:", L"edge:", L"devtools:", L"view-source:"})
        if (StartsNoCase(uri, p)) return RefusedDocument::Other;
    return RefusedDocument::None;
}
// The refused address as the card's tooltip shows it: its first `most` characters, then « … » when it was longer (never
// between a surrogate pair), control characters as spaces. Empty for file: (a path on this computer is never shown).
inline std::wstring RefusedAddressShown(const std::wstring& uri, size_t most = 60) {
    if (StartsNoCase(uri, L"file:")) return L"";
    size_t n = std::min(uri.size(), most);
    if (n < uri.size() && n > 0 && uri[n] >= 0xDC00 && uri[n] <= 0xDFFF) --n;
    std::wstring shown = uri.substr(0, n);
    for (auto& c : shown) if (c < 0x20 || c == 0x7F) c = L' ';
    return n < uri.size() ? shown + L"…" : shown;
}
inline int HexDigit(wchar_t c) { return c >= L'0' && c <= L'9' ? c - L'0' : c >= L'a' && c <= L'f' ? c - L'a' + 10 : c >= L'A' && c <= L'F' ? c - L'A' + 10 : -1; }
// A data: address's media type, lower case, without its parameters (« application/pdf »); « text/plain » when it names
// none, as the standard reads it; empty when it is not a data: address.
inline std::wstring DataUriMime(const std::wstring& uri) {
    if (!StartsNoCase(uri, L"data:")) return L"";
    const auto comma = uri.find(L',');
    std::wstring head = uri.substr(5, comma == std::wstring::npos ? std::wstring::npos : comma - 5);
    head = head.substr(0, head.find(L';'));
    while (!head.empty() && head.back() == L' ') head.pop_back();
    while (!head.empty() && head.front() == L' ') head.erase(head.begin());
    for (auto& c : head) if (c >= L'A' && c <= L'Z') c = wchar_t(c - L'A' + L'a');
    return head.empty() ? L"text/plain" : head;
}
// The size of a data: address's content in bytes (base64 decoded, or percent-decoded as UTF-8); -1 when it is not one.
inline long long DataUriBytes(const std::wstring& uri) {
    if (!StartsNoCase(uri, L"data:")) return -1;
    const auto comma = uri.find(L',');
    if (comma == std::wstring::npos) return 0;
    std::wstring head = uri.substr(5, comma - 5);
    for (auto& c : head) if (c >= L'A' && c <= L'Z') c = wchar_t(c - L'A' + L'a');
    while (!head.empty() && head.back() == L' ') head.pop_back();
    const bool base64 = head.size() >= 7 && head.compare(head.size() - 7, 7, L";base64") == 0;
    long long n = 0;
    for (size_t i = comma + 1; i < uri.size(); ++i) {
        wchar_t c = uri[i];
        if (c == L'%' && i + 2 < uri.size() && HexDigit(uri[i + 1]) >= 0 && HexDigit(uri[i + 2]) >= 0) { c = wchar_t(HexDigit(uri[i + 1]) * 16 + HexDigit(uri[i + 2])); i += 2; if (!base64) { ++n; continue; } }
        if (base64) { if ((c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'+' || c == L'/' || c == L'-' || c == L'_') ++n; continue; }
        if (c < 0x80) ++n; else if (c < 0x800) n += 2; else if (c >= 0xD800 && c <= 0xDBFF) { n += 4; if (i + 1 < uri.size()) ++i; } else n += 3;
    }
    return base64 ? n * 3 / 4 : n;
}
// The name « Enregistrer le document » gives a data: document, from its media type (« document.pdf »); « document »
// for a type it does not know.
inline std::wstring DocumentFileName(const std::wstring& mime) {
    static const struct { const wchar_t* mime; const wchar_t* ext; } known[] = {
        {L"application/pdf", L"pdf"}, {L"image/png", L"png"}, {L"image/jpeg", L"jpg"}, {L"image/jpg", L"jpg"}, {L"image/gif", L"gif"},
        {L"image/webp", L"webp"}, {L"image/svg+xml", L"svg"}, {L"text/plain", L"txt"}, {L"text/csv", L"csv"}, {L"text/html", L"html"},
        {L"application/json", L"json"}, {L"application/zip", L"zip"},
        {L"application/vnd.openxmlformats-officedocument.wordprocessingml.document", L"docx"},
        {L"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet", L"xlsx"}};
    for (const auto& k : known) if (mime == k.mime) return std::wstring(L"document.") + k.ext;
    return L"document";
}

}  // namespace PopupHost
