#pragma once
// QA Fenêtres 18 (Paper « QC Fenêtres 18 · Onglet bloqué, puce »): a tab a page asks for without a click
// (NewWindowRequested with IsUserInitiated false) is refused, unless the site is in this list: « Toujours autoriser ce
// site » in the site's status popover adds it, Réglages › Confidentialité › Autorisations des sites shows it as
// « Onglets · Autorisés » and takes it out again (« Bloqués » or « Retirer les autorisations »). Browser keeps the list
// itself, one file per profile (<profile data>\popups-allowed), in the screen-share list's format
// (src/screen-share-blocks.h: Normalize, Set, Contains, MergeInto) with its own header line. A private window keeps it
// for its session only.
#include "screen-share-blocks.h"

namespace NativeChrome {
namespace PopupAllows {
inline constexpr const char* Header = "browser-popups-allowed 1";
inline constexpr const wchar_t* FileName = L"popups-allowed";
inline std::vector<std::wstring> Parse(const std::string& bytes) { return ScreenShareBlocks::Parse(bytes, Header); }
inline std::string Serialize(const std::vector<std::wstring>& list) { return ScreenShareBlocks::Serialize(list, Header); }
inline bool Contains(const std::vector<std::wstring>& list, const std::wstring& origin) { return ScreenShareBlocks::Contains(list, origin); }
// true when the list changed.
inline bool Set(std::vector<std::wstring>& list, const std::wstring& origin, bool allowed) { return ScreenShareBlocks::Set(list, origin, allowed); }
// The addresses the status popover lists: the most recent first, at most `keep` (Paper: 3), each once.
inline constexpr std::size_t Kept = 3;
inline void Remember(std::vector<std::wstring>& recent, const std::wstring& uri, std::size_t keep = Kept) {
    if (uri.empty()) return;
    recent.erase(std::remove(recent.begin(), recent.end(), uri), recent.end());
    recent.insert(recent.begin(), uri);
    if (recent.size() > keep) recent.resize(keep);
}
} // namespace PopupAllows
} // namespace NativeChrome
