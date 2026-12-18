// QA Fenêtres 18 « Toujours autoriser ce site » (src/popup-allows.h): the sites whose tabs opened without a click are
// not refused, their per-profile file, the latest addresses the status popover lists, and the Réglages › Autorisations
// des sites row that shows and forgets them (src/settings.h Permission::Tabs).
#include "../src/popup-allows.h"
#include "../src/settings.h"
#include <cstdio>

namespace PA = NativeChrome::PopupAllows;
static int failures = 0, checks = 0;
static void Require(bool ok, const char* what) { ++checks; if (!ok) { std::fprintf(stderr, "FAIL: %s\n", what); ++failures; } }

int main() {
    std::vector<std::wstring> list;
    Require(PA::Set(list, L"https://www.lemonde.fr/", true) && list.size() == 1, "site added");
    Require(!PA::Set(list, L"HTTPS://WWW.LEMONDE.FR", true) && list.size() == 1, "same site, other spelling: not added twice");
    Require(PA::Contains(list, L"https://www.lemonde.fr") && !PA::Contains(list, L"http://www.lemonde.fr") && !PA::Contains(list, L"https://lemonde.fr"), "only that origin");
    Require(!PA::Set(list, L"file:///C:/x", true) && !PA::Set(list, L"", true) && !PA::Set(list, L"https://user@a.test", true) && list.size() == 1, "no entry without a web site");
    // The file: its own header, the screen-share list's format.
    PA::Set(list, L"http://127.0.0.1:5207", true);
    const std::string bytes = PA::Serialize(list);
    Require(bytes == "browser-popups-allowed 1\nhttp://127.0.0.1:5207\nhttps://www.lemonde.fr\n", "file format");
    Require(PA::Parse(bytes) == list, "round trip");
    Require(PA::Parse("browser-screen-share-blocked 1\nhttps://www.lemonde.fr\n").empty() && NativeChrome::ScreenShareBlocks::Parse(bytes).empty(),
            "the two lists never read each other's file");
    Require(NativeChrome::ScreenShareBlocks::Serialize({L"https://meet.google.com"}) == "browser-screen-share-blocked 1\nhttps://meet.google.com\n", "the screen-share list unchanged");
    Require(PA::Set(list, L"https://www.lemonde.fr", false) && list.size() == 1 && !PA::Set(list, L"https://www.lemonde.fr", false), "site removed once");

    // The addresses the popover lists: the most recent first, each once, 3 at most.
    std::vector<std::wstring> recent;
    PA::Remember(recent, L"https://a.test/1"); PA::Remember(recent, L"https://b.test/2"); PA::Remember(recent, L"https://a.test/1"); PA::Remember(recent, L"");
    Require(recent == std::vector<std::wstring>{L"https://a.test/1", L"https://b.test/2"}, "a repeated address moves to the top, once");
    PA::Remember(recent, L"https://c.test/3"); PA::Remember(recent, L"https://d.test/4");
    Require(recent == std::vector<std::wstring>{L"https://d.test/4", L"https://c.test/3", L"https://a.test/1"}, "the 3 most recent");

    // Réglages › Autorisations des sites: « Onglets · Autorisés », choices « Autorisés » / « Bloqués » (Bloqués forgets).
    using BrowserSettings::Permission; using BrowserSettings::PermissionState;
    Require(std::wstring(BrowserSettings::PermissionName(Permission::Tabs)) == L"Onglets" && BrowserSettings::PermissionValue(Permission::Tabs, PermissionState::Allow) == L"Autorisés",
            "row: « Onglets · Autorisés » (masculine plural)");
    std::vector<BrowserSettings::Site> sites{{L"https://www.lemonde.fr/", {{Permission::Camera, PermissionState::Allow}}}};
    NativeChrome::ScreenShareBlocks::MergeInto(sites, std::vector<std::wstring>{L"https://www.lemonde.fr", L"https://pub.exemple.test"}, BrowserSettings::SitePermission{Permission::Tabs, PermissionState::Allow});
    Require(sites.size() == 2 && sites[1].origin == L"https://www.lemonde.fr/" && sites[1].permissions.size() == 2 && sites[1].permissions[1].kind == Permission::Tabs, "joins the site's engine row; a site with only it is listed");
    std::vector<std::wstring> labels; std::vector<PermissionState> states;
    for (const auto& c : BrowserSettings::PermissionChoices(Permission::Tabs)) { labels.push_back(c.label); states.push_back(c.state); }
    Require(labels == std::vector<std::wstring>{L"Autorisés", L"Bloqués"} && states == std::vector<PermissionState>{PermissionState::Allow, PermissionState::Block}, "menu: « Autorisés » / « Bloqués »");
    I18n::SetForProcess(I18n::Locale::En);
    Require(std::wstring(BrowserSettings::PermissionName(Permission::Tabs)) == L"Tabs" && BrowserSettings::PermissionValue(Permission::Tabs, PermissionState::Block) == L"Blocked", "English: Tabs · Blocked");
    I18n::SetForProcess(I18n::Locale::Fr);

    std::printf("popup_allows_test: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
