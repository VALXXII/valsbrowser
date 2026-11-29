// « Toujours autoriser ce site à ouvrir les liens … » (src/external-app-grants.h): the site + scheme pairs whose
// application links open without « Ouvrir une application ? », their per-profile file, the question skipped only for the
// page's own site, and the Réglages › Autorisations des sites row that shows and forgets them (src/settings.h).
#include "../src/external-app-grants.h"
#include "../src/settings.h"
#include <cstdio>

namespace EG = NativeChrome::ExternalAppGrants;
static int failures = 0, checks = 0;
static void Require(bool ok, const char* what) { ++checks; if (!ok) { std::fprintf(stderr, "FAIL: %s\n", what); ++failures; } }

int main() {
    // Keys: the site as an origin, the scheme lower-case.
    Require(EG::NormalizeScheme(L"FIGMA") == L"figma" && EG::NormalizeScheme(L"figma:") == L"figma" && EG::NormalizeScheme(L"web+app.v2") == L"web+app.v2", "scheme normalized");
    Require(EG::NormalizeScheme(L"").empty() && EG::NormalizeScheme(L"f").empty() && EG::NormalizeScheme(L"1app").empty() && EG::NormalizeScheme(L"a b").empty() && EG::NormalizeScheme(L"fig/ma").empty(), "not a scheme");
    Require(EG::SchemeOf(L"figma://file/abc") == L"figma" && EG::SchemeOf(L"MailTo:a@b.test") == L"mailto" && EG::SchemeOf(L"no-colon").empty(), "scheme of a link");

    // Allow / Contains / Forget.
    std::vector<EG::Grant> list;
    Require(EG::Allow(list, L"https://www.figma.com", L"figma") && list.size() == 1, "pair added");
    Require(!EG::Allow(list, L"HTTPS://WWW.FIGMA.COM/", L"FIGMA") && list.size() == 1, "same pair, other spelling: not added twice");
    Require(EG::Contains(list, L"https://www.figma.com/", L"figma") && EG::Contains(list, L"https://www.figma.com", L"FIGMA"), "pair found whatever the spelling");
    Require(!EG::Contains(list, L"https://www.figma.com", L"zoommtg") && !EG::Contains(list, L"https://figma.com", L"figma") && !EG::Contains(list, L"http://www.figma.com", L"figma"), "another scheme or another site is not allowed");
    Require(!EG::Allow(list, L"file:///C:/x", L"figma") && !EG::Allow(list, L"https://a.test", L"") && !EG::Allow(list, L"", L"figma") && !EG::Allow(list, L"https://user@a.test", L"figma"), "no pair without a web site and a scheme");
    Require(EG::Allow(list, L"https://www.figma.com", L"zoommtg") && EG::Allow(list, L"https://meet.exemple.test", L"zoommtg") && list.size() == 3, "several pairs");
    Require(EG::Origins(list) == std::vector<std::wstring>{L"https://meet.exemple.test", L"https://www.figma.com"}, "sites with a pair, once each, sorted");
    Require(EG::Forget(list, L"https://www.figma.com/") && list.size() == 1 && !EG::Contains(list, L"https://www.figma.com", L"figma") && EG::Contains(list, L"https://meet.exemple.test", L"zoommtg"), "a site forgotten: every scheme of it, only it");
    Require(!EG::Forget(list, L"https://www.figma.com"), "forgetting a site without pairs changes nothing");
    Require(EG::Forget(list, L"") && list.empty() && !EG::Forget(list, L""), "every site forgotten");

    // The question is skipped only for the page's own site, and never for a third-party frame.
    std::vector<EG::Grant> g; EG::Allow(g, L"https://www.figma.com", L"figma");
    Require(EG::SkipsQuestion(g, L"https://www.figma.com", L"", L"figma://file/abc"), "remembered pair: no question");
    Require(EG::SkipsQuestion(g, L"https://www.figma.com", L"https://www.figma.com/design/x", L"figma://file/abc"), "the page's own frame: no question");
    Require(!EG::SkipsQuestion(g, L"https://www.figma.com", L"https://embed.exemple.test/", L"figma://file/abc"), "a third-party frame: the question again");
    Require(!EG::SkipsQuestion(g, L"https://evil.exemple.test", L"", L"figma://file/abc"), "another site: the question");
    Require(!EG::SkipsQuestion(g, L"https://www.figma.com", L"", L"zoommtg://join"), "another application: the question");
    Require(!EG::SkipsQuestion(g, L"", L"", L"figma://file/abc") && !EG::SkipsQuestion({}, L"https://www.figma.com", L"", L"figma://x"), "no site, or nothing remembered: the question");

    // The profile's file: header, one pair per line, junk dropped, bounded, round trip.
    std::vector<EG::Grant> two; EG::Allow(two, L"https://www.figma.com", L"figma"); EG::Allow(two, L"http://127.0.0.1:5207", L"zoommtg");
    const std::string bytes = EG::Serialize(two);
    Require(bytes == "browser-external-apps-allowed 1\nhttp://127.0.0.1:5207 zoommtg\nhttps://www.figma.com figma\n", "file format");
    Require(EG::Parse(bytes) == two, "round trip");
    Require(EG::Parse("browser-external-apps-allowed 1\r\nhttps://www.figma.com figma\r\n") == std::vector<EG::Grant>{{L"https://www.figma.com", L"figma"}}, "CRLF read");
    Require(EG::Parse("other header\nhttps://www.figma.com figma\n").empty() && EG::Parse("").empty(), "another file or an empty one: nothing allowed");
    Require(EG::Parse("browser-external-apps-allowed 1\nhttps://www.figma.com\njavascript:x figma\nhttps://a.test 1bad\n\nhttps://A.test/ FIGMA\nhttps://a.test figma\n")
                == std::vector<EG::Grant>{{L"https://a.test", L"figma"}}, "junk lines dropped, duplicates once");
    {
        std::string big = std::string(EG::Header) + "\n";
        for (int i = 0; i < 10050; ++i) big += "https://s" + std::to_string(i) + ".test figma\n";
        auto parsed = EG::Parse(big);
        Require(parsed.size() == EG::MaxGrants && !EG::Allow(parsed, L"https://one-more.test", L"figma"), "bounded list");
    }

    // Réglages › Autorisations des sites: one « Applications externes · Autorisées » row per site, beside the engine's.
    using BrowserSettings::Permission; using BrowserSettings::PermissionState;
    Require(std::wstring(BrowserSettings::PermissionName(Permission::ExternalApp)) == L"Applications externes", "row name");
    Require(BrowserSettings::PermissionValue(Permission::ExternalApp, PermissionState::Allow) == L"Autorisées", "row value agrees (feminine plural)");
    std::vector<BrowserSettings::Site> sites{{L"https://www.figma.com/", {{Permission::Camera, PermissionState::Allow}}}};
    std::vector<EG::Grant> pairs; EG::Allow(pairs, L"https://www.figma.com", L"figma"); EG::Allow(pairs, L"https://www.figma.com", L"zoommtg"); EG::Allow(pairs, L"https://meet.exemple.test", L"zoommtg");
    NativeChrome::ScreenShareBlocks::MergeInto(sites, EG::Origins(pairs), BrowserSettings::SitePermission{Permission::ExternalApp, PermissionState::Allow});
    Require(sites.size() == 2 && sites[0].origin == L"https://meet.exemple.test" && sites[1].permissions.size() == 2 && sites[1].permissions[1].kind == Permission::ExternalApp,
            "a site's pairs join its engine row once; a site with only pairs is listed (so it can be cleared)");
    Require(BrowserSettings::SiteSummary(sites[1]) == L"Caméra, applications externes", "summary line");
    {
        std::vector<BrowserSettings::Site> none{{L"https://www.figma.com/", {{Permission::Camera, PermissionState::Allow}}}};
        NativeChrome::ScreenShareBlocks::MergeInto(none, EG::Origins({}), BrowserSettings::SitePermission{Permission::ExternalApp, PermissionState::Allow});
        Require(none.size() == 1 && none[0].permissions.size() == 1, "no remembered pair: no « Applications externes » row, no extra site");
    }

    // The row's menu (Designer, 27/11): two states, not actions, no notes: « Autorisées » / « Demander à chaque fois ».
    auto labels = [](Permission p) { std::vector<std::wstring> out; for (const auto& c : BrowserSettings::PermissionChoices(p)) out.push_back(c.label); return out; };
    auto states = [](Permission p) { std::vector<PermissionState> out; for (const auto& c : BrowserSettings::PermissionChoices(p)) out.push_back(c.state); return out; };
    Require(labels(Permission::ExternalApp) == std::vector<std::wstring>{L"Autorisées", L"Demander à chaque fois"}, "external apps: « Autorisées » / « Demander à chaque fois »");
    Require(states(Permission::ExternalApp) == std::vector<PermissionState>{PermissionState::Allow, PermissionState::Ask}, "external apps: Allow then Ask (Ask forgets), never Block");
    {
        bool noNotes = true; for (const auto& c : BrowserSettings::PermissionChoices(Permission::ExternalApp)) noNotes = noNotes && std::wstring(c.note).empty();
        Require(noNotes, "external apps: no description line");
    }
    Require(labels(Permission::Camera) == std::vector<std::wstring>{L"Autoriser", L"Demander", L"Bloquer"} && states(Permission::Camera) == std::vector<PermissionState>{PermissionState::Allow, PermissionState::Ask, PermissionState::Block}, "camera: unchanged");
    Require(labels(Permission::ScreenShare) == std::vector<std::wstring>{L"Demander", L"Bloquer"}, "screen sharing: unchanged (no Autoriser)");
    I18n::SetForProcess(I18n::Locale::En);
    Require(std::wstring(BrowserSettings::PermissionName(Permission::ExternalApp)) == L"External apps" && BrowserSettings::PermissionValue(Permission::ExternalApp, PermissionState::Allow) == L"Allowed", "English row: External apps · Allowed");
    Require(labels(Permission::ExternalApp) == std::vector<std::wstring>{L"Allowed", L"Ask every time"}, "English menu: Allowed / Ask every time");
    I18n::SetForProcess(I18n::Locale::Fr);

    std::printf("external_app_grants_test: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
