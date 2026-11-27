#pragma once
// « Toujours autoriser ce site à ouvrir les liens <application> » (the « Ouvrir une application ? » question, src/origin-prompt.h
// ExternalApp): the site + scheme pairs whose application links open without the question (figma.com → figma://).
// WebView2 (SDK 1.0.4314.35) has no permission kind and no store for external protocols, so Browser keeps the list
// itself, one file per profile (<profile data>\external-apps-allowed), like the screen-share blocks
// (src/screen-share-blocks.h). A private window keeps its pairs for its session only (nothing written). Réglages ›
// Confidentialité › Autorisations des sites shows a site's pairs as one row « Applications externes · Autorisées »
// (MergeInto, the same as the screen-share row); « Demander » there, or « Retirer les autorisations », forgets them.
// Only « Ouvrir » with the box ticked is remembered, never « Annuler », never for an embedded third-party frame.
// Format: the header line, then « <origin> <scheme> » per line (origin as ScreenShareBlocks::Normalize, scheme lower-case
// [a-z][a-z0-9+.-]*), UTF-8. Anything else is dropped on reading; the list is bounded.
#include "screen-share-blocks.h"
#include <algorithm>
#include <string>
#include <vector>

namespace NativeChrome {
namespace ExternalAppGrants {
inline constexpr const char* Header = "browser-external-apps-allowed 1";
inline constexpr std::size_t MaxGrants = 10000, MaxSchemeLength = 64;

struct Grant {
    std::wstring origin, scheme;
    bool operator==(const Grant& o) const { return origin == o.origin && scheme == o.scheme; }
    bool operator<(const Grant& o) const { return origin != o.origin ? origin < o.origin : scheme < o.scheme; }
};

inline std::wstring NormalizeOrigin(const std::wstring& origin) { return ScreenShareBlocks::Normalize(origin); }
// « FIGMA » and « figma: » are « figma »; empty when it is not a scheme ([a-z][a-z0-9+.-]*, two characters at least).
inline std::wstring NormalizeScheme(std::wstring s) {
    if (!s.empty() && s.back() == L':') s.pop_back();
    if (s.size() < 2 || s.size() > MaxSchemeLength) return L"";
    for (wchar_t& c : s) if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    if (s[0] < L'a' || s[0] > L'z') return L"";
    for (wchar_t c : s) if (!((c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'+' || c == L'.' || c == L'-')) return L"";
    return s;
}
// The scheme of a link (« figma://file/x » → « figma »), normalized; empty when none.
inline std::wstring SchemeOf(const std::wstring& uri) {
    const auto colon = uri.find(L':');
    return colon == std::wstring::npos ? std::wstring() : NormalizeScheme(uri.substr(0, colon));
}
inline bool Contains(const std::vector<Grant>& list, const std::wstring& origin, const std::wstring& scheme) {
    const Grant g{NormalizeOrigin(origin), NormalizeScheme(scheme)};
    return !g.origin.empty() && !g.scheme.empty() && std::find(list.begin(), list.end(), g) != list.end();
}
// true when the list changed.
inline bool Allow(std::vector<Grant>& list, const std::wstring& origin, const std::wstring& scheme) {
    const Grant g{NormalizeOrigin(origin), NormalizeScheme(scheme)};
    if (g.origin.empty() || g.scheme.empty() || list.size() >= MaxGrants || std::find(list.begin(), list.end(), g) != list.end()) return false;
    list.push_back(g); std::sort(list.begin(), list.end()); return true;
}
// Every pair of `origin` (empty: every site). true when the list changed.
inline bool Forget(std::vector<Grant>& list, const std::wstring& origin) {
    if (origin.empty()) { const bool had = !list.empty(); list.clear(); return had; }
    const std::wstring o = NormalizeOrigin(origin); if (o.empty()) return false;
    const auto before = list.size();
    list.erase(std::remove_if(list.begin(), list.end(), [&](const Grant& g) { return g.origin == o; }), list.end());
    return list.size() != before;
}
// The sites that have at least one pair, sorted, once each.
inline std::vector<std::wstring> Origins(const std::vector<Grant>& list) {
    std::vector<std::wstring> out;
    for (const auto& g : list) if (out.empty() || out.back() != g.origin) out.push_back(g.origin);
    return out;
}
// The origin of a page or frame address (« https://www.figma.com/design/x?y » → « https://www.figma.com »), normalized.
inline std::wstring OriginOfAddress(const std::wstring& address) {
    const auto sep = address.find(L"://"); if (sep == std::wstring::npos) return L"";
    const auto end = address.find_first_of(L"/?#", sep + 3);
    return NormalizeOrigin(address.substr(0, end == std::wstring::npos ? address.size() : end));
}
// The question is skipped only for the page itself: a remembered pair of the page's origin, and the link not asked by an
// embedded frame of another origin (that question never offers remembering either). `page` / `frame`: addresses or
// origins (`frame` empty: the page itself asked).
inline bool SkipsQuestion(const std::vector<Grant>& list, const std::wstring& page, const std::wstring& frame, const std::wstring& uri) {
    const std::wstring origin = OriginOfAddress(page);
    if (origin.empty() || (!frame.empty() && OriginOfAddress(frame) != origin)) return false;
    return Contains(list, origin, SchemeOf(uri));
}
inline std::vector<Grant> Parse(const std::string& bytes) {
    std::vector<Grant> out; std::size_t at = 0; bool first = true;
    while (at < bytes.size() && out.size() < MaxGrants) {
        std::size_t end = bytes.find('\n', at); if (end == std::string::npos) end = bytes.size();
        std::string line = bytes.substr(at, end - at); at = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (first) { first = false; if (line != Header) return {}; continue; }
        const auto space = line.find(' ');
        if (space == std::string::npos || line.size() > ScreenShareBlocks::MaxOriginLength * 4 + MaxSchemeLength + 1) continue;
        const Grant g{NormalizeOrigin(ScreenShareBlocks::Wide(line.substr(0, space))), NormalizeScheme(ScreenShareBlocks::Wide(line.substr(space + 1)))};
        if (!g.origin.empty() && !g.scheme.empty() && std::find(out.begin(), out.end(), g) == out.end()) out.push_back(g);
    }
    std::sort(out.begin(), out.end());
    return out;
}
inline std::string Serialize(const std::vector<Grant>& list) {
    std::string s = std::string(Header) + "\n";
    for (const auto& g : list) {
        const std::wstring o = NormalizeOrigin(g.origin), sc = NormalizeScheme(g.scheme);
        if (!o.empty() && !sc.empty()) s += ScreenShareBlocks::Utf8(o) + " " + ScreenShareBlocks::Utf8(sc) + "\n";
    }
    return s;
}
} // namespace ExternalAppGrants
} // namespace NativeChrome
