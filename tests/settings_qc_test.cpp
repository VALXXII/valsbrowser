// QC 16/12 « Réglages » (controle-qualite-2026-12-16.md, drawings qc-dessins/reglages/valeurs-reglages.md) on the real
// drawer with SYNTHETIC hooks: search finds « Profils » / « Gérer les mots de passe » (2), the two custom search errors (7),
// the texts of 6 / 13 / 14, the card's exit (5) and its place in a short drawer (18), « Tout retirer » removed at once
// with « Annuler » (1), Confidentialité › « Adresses e‑mail » (3). Captures (96 / 192 dpi, FR and EN) go to <capture
// folder>. Nothing on the machine is read or written (the hooks are fakes); the owner window sits off-screen.
// Usage: settings_qc_test.exe <repo root> <capture folder>
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include "../src/chrome.h"
#include "../src/settings-panel.h"

using namespace NativeChrome;
using SettingsUI::Kind;
static int failures = 0, checks = 0;
static void Check(bool ok, const char* what) { ++checks; if (!ok) { ++failures; std::printf("FAIL %s\n", what); } else std::printf("ok   %s\n", what); }
static const SettingsUI::Slot* Hit(const std::vector<SettingsUI::Slot>& slots, int hit) { for (auto& s : slots) if (s.hit == hit) return &s; return nullptr; }
static const SettingsUI::Slot* OfKind(const std::vector<SettingsUI::Slot>& slots, Kind k) { for (auto& s : slots) if (s.kind == k) return &s; return nullptr; }
static const Accessibility::Node* Node(const std::vector<Accessibility::Node>& nodes, int hit) { const long long key = SettingsUI::Drawer::UiaKey(hit); for (auto& n : nodes) if (n.key == key) return &n; return nullptr; }
static bool Finds(const std::wstring& q, int hit, bool profiles, bool vault) {
    for (const auto& r : SettingsUI::SearchSettings(q, false, true, false, profiles, vault)) if (r.entry->hit == hit) return true;
    return false;
}
static bool InOrder(const SettingsUI::Drawer& dr, int hit) { const auto o = dr.FocusOrderForTest(); return std::find(o.begin(), o.end(), hit) != o.end(); }
static std::wstring Joined(const SettingsUI::Slot& s) { std::wstring t; for (const auto& l : s.lines) t += (t.empty() ? L"" : L" ") + l; return t.empty() ? s.text : t; }

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) { std::printf("usage: settings_qc_test <repo root> <capture folder>\n"); return 2; }
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) { std::printf("FAIL native COM initialization\n"); return 1; }
    const std::wstring root = argv[1], shots = argv[2];
    CreateDirectoryW(shots.c_str(), nullptr);
    I18n::SetForProcess(I18n::Locale::Fr);
    HINSTANCE hi = GetModuleHandleW(nullptr);
    WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = hi; wc.lpszClassName = L"SettingsQcOwner"; RegisterClassW(&wc);
    HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"owner", WS_POPUP | WS_VISIBLE, -32000, -32000, 1100, 1060, nullptr, nullptr, hi, nullptr);

    // ---- Texts (no window) ----------------------------------------------------------------------------------------
    Check(Finds(L"profil", SettingsUI::CatProfiles, true, false) && !Finds(L"profil", SettingsUI::CatProfiles, false, false), "2: « profil » finds « Profils » (only when the root lists it)");
    Check(Finds(L"mots de passe", SettingsUI::ManagePasswords, true, true) && !Finds(L"mots de passe", SettingsUI::ManagePasswords, true, false), "2: « Gérer les mots de passe » found only while the vault is active");
    Check(std::wstring(SettingsUI::CustomSearchError(L"https://exemple.fr/?q=")) == TR(settings_custom_search_error), "7: no %s: the « %s » message");
    Check(std::wstring(SettingsUI::CustomSearchError(L"exemple fr/?q=%s")) == TR(settings_custom_search_invalid) && std::wstring(TR(settings_custom_search_invalid)).find(L"https://") != std::wstring::npos, "7: %s there but not an address: what to fix");
    Check(std::wstring(TR(language_pending)) == L"Fermez toutes les fenêtres de Browser pour l’appliquer.", "13: « Fermez toutes les fenêtres de Browser pour l’appliquer. »");
    Check(std::wstring(TR(settings_no_sites)) == L"Aucun site n’a demandé d’accès.", "14: « Aucun site n’a demandé d’accès. »");
    Check(std::wstring(TR(language_save_failed)).find(L"disque") != std::wstring::npos, "6: the language failure says why (the disk) and what to do");
    I18n::SetForProcess(I18n::Locale::En);
    Check(std::wstring(TR(language_pending)) == L"Close all Browser windows to apply it." && std::wstring(TR(settings_no_sites)) == L"No site has asked for access.", "13 / 14 in English");
    I18n::SetForProcess(I18n::Locale::Fr);

    // ---- The drawer --------------------------------------------------------------------------------------------------
    int status = 0; bool reduced = false;
    std::vector<BrowserSettings::Site> sites;
    { using namespace BrowserSettings;
      sites = {{L"https://meet.google.com", {{Permission::Camera, PermissionState::Allow}, {Permission::Microphone, PermissionState::Allow}}},
               {L"https://maps.example.com", {{Permission::Location, PermissionState::Allow}}},
               {L"https://news.example.com", {{Permission::Notifications, PermissionState::Block}}}}; }
    std::vector<std::pair<std::wstring, std::size_t>> removedPermissions; int loads = 0;
    std::vector<std::wstring> emails = {L"val@atelier-lumen.fr", L"valentin.m@example.com", L"contact@atelier-lumen.fr", L"v.martin@studio-nord.fr"};
    std::vector<std::vector<std::wstring>> removedEmails; int toastFocus = 0;
    auto hooks = [&] {
        SettingsUI::Drawer::Hooks h;
        h.savedLanguage = [] { return I18n::Current(); };
        h.saveLanguage = [](I18n::Locale) { return true; };
        h.defaultBrowser = [&] { return status; };
        h.setDefaultBrowser = [] {};
        h.now = [] { return 1'800'000'000LL; };
        h.reducedMotion = [&] { return reduced; };
        h.version = [] { SettingsUI::Drawer::Version v; v.text = L"Browser 0.3.79 · À jour"; v.canCheck = true; return v; };
        h.loadSites = [&](std::function<void(std::vector<BrowserSettings::Site>)> done) { ++loads; done(sites); };
        h.removePermissions = [&](const std::wstring& origin, std::size_t n) {
            removedPermissions.push_back({origin, n});
            sites.erase(std::remove_if(sites.begin(), sites.end(), [&](const BrowserSettings::Site& s) { return origin.empty() || s.origin == origin; }), sites.end()); };
        h.undoPermissions = [] {};
        h.emails = [&](std::vector<std::wstring>& out) { out = emails; return true; };
        h.removeEmails = [&](const std::vector<std::wstring>& v) { removedEmails.push_back(v); for (const auto& e : v) emails.erase(std::remove(emails.begin(), emails.end(), e), emails.end()); return true; };
        h.undoEmails = [] {};
        h.focusToast = [&] { ++toastFocus; return true; };
        return h;
    };
    auto shot = [&](SettingsUI::Drawer& dr, const std::wstring& name, float height = 731) {
        dr.SettleForTest();
        const bool a = dr.RenderForTest(shots + L"\\" + name + L"-96.png", 96, height, root), b = dr.RenderForTest(shots + L"\\" + name + L"-192.png", 192, height, root);
        Check(a && b, "capture rendered (96 and 192 dpi)");
    };
    BrowserSettings::State st;

    for (const auto lang : {I18n::Locale::Fr, I18n::Locale::En}) {
        I18n::SetForProcess(lang); const std::wstring L = lang == I18n::Locale::Fr ? L"fr" : L"en";
        // 18: the card in a short drawer — the root list's last row under 554 DIP, the footer's above.
        status = 0; st.defaultBrowserLaterAt = 0;   // the other language's « Plus tard » forgotten
        SettingsUI::Drawer dr; Check(dr.Create(hi, owner, root, &st, hooks()), "drawer created"); dr.Show(); dr.SettleForTest();
        for (const float h : {300.f, 400.f, 553.f, 554.f, 920.f}) {
            dr.HeightOverrideForTest(h); dr.SettleForTest();
            const bool inList = h < 554; const auto slots = dr.SlotsForTest(); const auto* card = OfKind(slots, Kind::Card);
            char what[160]; std::snprintf(what, sizeof what, "18: %.0f DIP: the card %s", h, inList ? "is the list's last row" : "sits in the footer");
            Check(dr.CardInListForTest() == inList && (card != nullptr) == inList, what);
            if (inList && card) {
                const auto* agents = Hit(slots, SettingsUI::CatDisplay); Check(agents && card->top >= agents->top + agents->height + 32 - .5f, "18: 32 DIP under the last rubric");
                const auto order = dr.FocusOrderForTest(); const auto later = std::find(order.begin(), order.end(), SettingsUI::DefaultLater), display = std::find(order.begin(), order.end(), SettingsUI::CatDisplay);
                Check(later != order.end() && display != order.end() && later > display, "18: Tab reaches « Plus tard » after the rubrics");
            }
            shot(dr, L + L"-18-card-" + std::to_wstring(static_cast<int>(h)), h);
        }
        {   // « DuckDuckGo » next to « Moteur de recherche »: right-aligned at the same edge as its neighbours' values.
            dr.HeightOverrideForTest(920); dr.SettleForTest(); const auto slots = dr.SlotsForTest();
            const auto* engine = Hit(slots, SettingsUI::CatEngine); const auto* home = Hit(slots, SettingsUI::HomePageHit); const auto* tabs = Hit(slots, SettingsUI::CatTabs);
            if (engine && home && tabs) {
                const auto e = dr.TrailingForTest(*engine), h = dr.TrailingForTest(*home), t = dr.TrailingForTest(*tabs);
                const float labelEnd = e.labelLeft + dr.TextWidthForTest(engine->text, 16), valueW = dr.TextWidthForTest(engine->value, 14);
                std::printf("     engine row: label %.1f..%.1f, value %.1f..%.1f (natural %.1f), neighbours' value right %.1f / %.1f\n", e.labelLeft, labelEnd, e.valueLeft, e.valueRight, valueW, h.valueRight, t.valueRight);
                Check(std::abs(e.valueRight - h.valueRight) < .01f && std::abs(e.valueRight - t.valueRight) < .01f, "DuckDuckGo: its value ends where its neighbours' do (right-aligned)");
                Check(e.valueLeft - labelEnd >= 8 - .01f, "DuckDuckGo: at least 8 DIP between the label and the value");
            } else Check(false, "engine, home page and tabs rows found");
            shot(dr, L + L"-engine-row", 920);
        }
        // 5: « Plus tard » — the card goes, nothing left in the list.
        dr.HeightOverrideForTest(400); dr.ActivateForTest(SettingsUI::DefaultLater, true); dr.SettleForTest();
        Check(!dr.CardShownForTest() && !OfKind(dr.SlotsForTest(), Kind::Card), "5: « Plus tard »: the card has gone (list mode too)");
        dr.HeightOverrideForTest(0); dr.Hide(false, false); dr.Dispose();
    }
    I18n::SetForProcess(I18n::Locale::Fr);

    {   // 1: « Tout retirer » — removed at once, the sentence in the drawer, « Annuler » in the host's toast.
        status = 1; SettingsUI::Drawer dr; dr.Create(hi, owner, root, &st, hooks()); dr.ShowSites(); dr.SettleForTest();
        Check(dr.SlotsForTest().size() >= 4 && Hit(dr.SlotsForTest(), SettingsUI::SiteBase + 2), "1: three sites listed");
        shot(dr, L"fr-01-before");
        dr.ActivateForTest(SettingsUI::ResetAll, false);
        Check(removedPermissions.size() == 1 && removedPermissions[0].first.empty() && removedPermissions[0].second == 3, "1: « Tout retirer »: removed at once, the host told 3 sites (its toast)");
        Check(dr.RemovalPendingForTest(), "1: « Annuler » stands");
        dr.SettleForTest(); auto slots = dr.SlotsForTest();
        const auto* note = OfKind(slots, Kind::Note);
        Check(note && Joined(*note) == L"Autorisations retirées pour 3 sites." && !Hit(slots, SettingsUI::SiteBase), "1: the drawer says only « Autorisations retirées pour 3 sites. »");
        Check(!InOrder(dr, SettingsUI::ResetAll), "1: « Tout retirer » inactive while the list is empty");
        shot(dr, L"fr-01-after");
        dr.PermissionsUndoEnded(false); dr.SettleForTest(); slots = dr.SlotsForTest(); note = OfKind(slots, Kind::Note);
        Check(!dr.RemovalPendingForTest() && note && Joined(*note) == L"Aucun site n’a demandé d’accès.", "1: 10 s later: the normal empty state");
        shot(dr, L"fr-01-empty");
        dr.Hide(false, false); dr.Dispose();
    }
    {   // 1: one site — back to the list of 2 with the sentence above it.
        using namespace BrowserSettings;
        sites = {{L"https://meet.google.com", {{Permission::Camera, PermissionState::Allow}}}, {L"https://maps.example.com", {{Permission::Location, PermissionState::Allow}}}, {L"https://news.example.com", {{Permission::Notifications, PermissionState::Block}}}};
        removedPermissions.clear();
        SettingsUI::Drawer dr; dr.Create(hi, owner, root, &st, hooks()); dr.ShowSites(); dr.SettleForTest();
        dr.ActivateForTest(SettingsUI::SiteBase, false); dr.SettleForTest();
        dr.ActivateForTest(SettingsUI::ResetSite, false); dr.SettleForTest();
        Check(removedPermissions.size() == 1 && removedPermissions[0].first == L"https://meet.google.com" && removedPermissions[0].second == 1, "1: « Retirer les autorisations »: that site, at once");
        const auto slots = dr.SlotsForTest(); const auto* note = OfKind(slots, Kind::Note);
        Check(dr.CurrentViewForTest() == SettingsUI::View::Sites && note && Joined(*note) == L"Autorisations retirées pour meet.google.com." && Hit(slots, SettingsUI::SiteBase + 1) && !Hit(slots, SettingsUI::SiteBase + 2),
              "1: back on the list of 2 sites, the sentence above it");
        shot(dr, L"fr-01-one-site");
        const int before = loads; dr.PermissionsUndoEnded(true); Check(loads == before + 1 && !dr.RemovalPendingForTest(), "1: « Annuler »: the list read again (the rows come back)");
        dr.Hide(false, false); dr.Dispose();
    }
    {   // 1: the page of the removed site keeps reading THAT site while it slides away (first, middle, last), even interrupted.
        using namespace BrowserSettings;
        const std::vector<Site> three = {{L"https://meet.google.com", {{Permission::Camera, PermissionState::Allow}}}, {L"https://maps.example.com", {{Permission::Location, PermissionState::Allow}}}, {L"https://news.example.com", {{Permission::Notifications, PermissionState::Block}}}};
        const wchar_t* hosts[] = {L"meet.google.com", L"maps.example.com", L"news.example.com"};
        const wchar_t* names[] = {L"Caméra", L"Position", L"Notifications"};
        for (int i = 0; i < 3; ++i) {
            sites = three; removedPermissions.clear();
            SettingsUI::Drawer dr; dr.Create(hi, owner, root, &st, hooks()); dr.ShowSites(); dr.SettleForTest();
            dr.ActivateForTest(SettingsUI::SiteBase + i, false); dr.SettleForTest();
            dr.ActivateForTest(SettingsUI::ResetSite, false);   // no settle: mid-slide
            const auto page = dr.SitePageSlotsForTest(); const auto* perm = Hit(page, SettingsUI::PermissionBase);
            std::printf("     site %d leaving: title %ls, row %ls, page moving %d\n", i, dr.SitePageTitleForTest().c_str(), perm ? perm->text.c_str() : L"none", dr.PageMovingForTest(Motion::Now()) ? 1 : 0);
            Check(dr.CurrentViewForTest() == SettingsUI::View::Sites && dr.SitePageTitleForTest() == hosts[i] && perm && perm->text == names[i] && !Hit(page, SettingsUI::PermissionBase + 1),
                  i == 0 ? "1: mid-slide, the first site's page still reads that site" : i == 1 ? "1: mid-slide, the middle site's page still reads that site" : "1: mid-slide, the last site's page still reads that site (never empty)");
            Check(!Hit(dr.SlotsForTest(), SettingsUI::SiteBase + 2), "1: the list underneath has already lost it");
            if (i == 1) {   // interrupted: another site opened mid-slide reads its own name at once
                dr.ActivateForTest(SettingsUI::SiteBase, false);
                Check(dr.SitePageTitleForTest() == hosts[0], "1: interrupted by opening another site: that page reads the new site");
            }
            dr.SettleForTest(); dr.Hide(false, false); dr.Dispose();
        }
    }

    for (const auto lang : {I18n::Locale::Fr, I18n::Locale::En}) {   // 3: Confidentialité › « Adresses e‑mail »
        I18n::SetForProcess(lang); const std::wstring L = lang == I18n::Locale::Fr ? L"fr" : L"en"; const bool fr = lang == I18n::Locale::Fr;
        emails = {L"val@atelier-lumen.fr", L"valentin.m@example.com", L"contact@atelier-lumen.fr", L"v.martin@studio-nord.fr"}; removedEmails.clear();
        st.autofill = true; status = 1;
        SettingsUI::Drawer dr; dr.Create(hi, owner, root, &st, hooks()); dr.Show(SettingsUI::View::Privacy); dr.SettleForTest();
        const auto* row = Hit(dr.SlotsForTest(), SettingsUI::EmailsHit);
        Check(row && row->kind == Kind::Nav && row->value == L"4", "3: Confidentialité lists « Adresses e‑mail · 4 › »");
        shot(dr, L + L"-03-privacy", 920);
        dr.ActivateForTest(SettingsUI::EmailsHit, false); dr.SettleForTest();
        auto slots = dr.SlotsForTest();
        Check(dr.CurrentViewForTest() == SettingsUI::View::Emails && dr.DepthForTest() == 2, "3: the row opens the sub-view (Retour: Confidentialité)");
        int rows = 0; for (const auto& s : slots) rows += s.kind == Kind::EmailRow && s.hit ? 1 : 0;
        const auto* first = Hit(slots, SettingsUI::EmailBase);
        Check(rows == 4 && first && first->text == L"val@atelier-lumen.fr" && std::abs(first->height - 36) < .01f, "3: four 36 DIP rows, in the host's order (most recent first)");
        const auto* count = OfKind(slots, Kind::Label); Check(count && count->text == (fr ? L"4 adresses" : L"4 addresses"), "3: « 4 adresses »");
        const auto nodes = dr.AccessibleNodesForTest(); const auto* n = Node(nodes, SettingsUI::EmailBase);
        Check(n && n->name == L"val@atelier-lumen.fr" && n->help == (fr ? L"adresse, 1 sur 4, Suppr pour retirer" : L"address, 1 of 4, press Delete to remove"), "3: read « adresse, 1 sur 4, Suppr pour retirer »");
        const auto x = SettingsUI::Layout::EmailRemoveBox(first->top);
        Check(dr.HitForTest((x.left + x.right) / 2, (x.top + x.bottom) / 2) == SettingsUI::EmailRemoveBase, "3: the ✕ answers the pointer");
        dr.HoverForTest(SettingsUI::EmailRemoveBase); shot(dr, L + L"-03-hover", 920);
        const auto tip = dr.TipForTest(SettingsUI::EmailRemoveBase); Check(tip.second == (fr ? L"Retirer" : L"Remove"), "3: the ✕'s tip « Retirer »");
        dr.HoverForTest(0);
        dr.FocusForTest(SettingsUI::EmailBase, true); dr.KeyForTest(VK_DELETE);
        Check(removedEmails.size() == 1 && removedEmails[0] == std::vector<std::wstring>{L"val@atelier-lumen.fr"}, "3: Suppr removes that address at once (the host keeps the copy)");
        Check(dr.FocusForTest() == SettingsUI::EmailBase, "3: the focus moves to the next address");
        { const int f = toastFocus; dr.KeyForTest(VK_F6); Check(toastFocus == f + 1, "3: F6 goes to the e-mail notice (« Annuler »), as for the permissions"); }
        Check(dr.AnnouncedForTest() == (fr ? L"Adresse retirée. Ctrl+Z pour annuler." : L"Address removed. Press Ctrl+Z to undo."), "3: removing says Ctrl+Z once, in the drawer's words (the notice stays silent)");
        {   // the search finds « Adresses e‑mail » (normal or no-break hyphen), only where the row is shown
            auto found = [](const std::wstring& q, bool shown) { for (const auto& r : SettingsUI::SearchSettings(q, false, true, false, true, false, shown)) if (r.entry->hit == SettingsUI::EmailsHit) return true; return false; };
            Check(found(L"e-mail", true) && found(L"e\u2011mail", true) && found(fr ? L"adresses" : L"email", true) && found(L"courriel", true) == fr, "3: search: « Adresses e‑mail » found, typed with a normal or a no-break hyphen");
            Check(!found(L"e-mail", false), "3: search: no row (private window), no result");
            const auto r = SettingsUI::SearchSettings(L"e-mail", false, true, false, true, false, true); bool path = false;
            for (const auto& x : r) if (x.entry->hit == SettingsUI::EmailsHit) path = std::wstring(I18n::T(x.entry->path.id)) == (fr ? L"Confidentialité › Formulaires" : L"Privacy › Forms");
            Check(path, "3: search: its path is Confidentialité › Formulaires");
        }
        dr.SettleForTest(); rows = 0; for (const auto& s : dr.SlotsForTest()) rows += s.kind == Kind::EmailRow && s.hit ? 1 : 0;
        Check(rows == 3, "3: three addresses left");
        shot(dr, L + L"-03-after-remove", 920);
        st.autofill = false; dr.Changed(); dr.SettleForTest();
        const auto offSlots = dr.SlotsForTest(); const auto* off = OfKind(offSlots, Kind::Note); int kept = 0; for (const auto& s : offSlots) kept += s.kind == Kind::EmailRow && s.hit ? 1 : 0;
        if (off) std::printf("     off note: %ls\n", Joined(*off).c_str()); else std::printf("     off note: none (view %d)\n", static_cast<int>(dr.CurrentViewForTest()));
        const auto* firstRow = Hit(offSlots, SettingsUI::EmailBase);
        Check(off && firstRow && off->top < firstRow->top && Joined(*off).find(fr ? L"La saisie automatique est éteinte" : L"Autofill is off") == 0 && kept == 3, "3: switch off: the note above the list, the list stays");
        shot(dr, L + L"-03-switch-off", 920);
        st.autofill = true; dr.Changed();
        dr.ActivateForTest(SettingsUI::EmailsResetAll, false); dr.SettleForTest();
        Check(removedEmails.size() == 2 && removedEmails[1].size() == 3, "3: « Tout retirer »: all three at once");
        slots = dr.SlotsForTest(); bool empty = false; for (const auto& s : slots) empty = empty || (s.kind == Kind::EmailRow && s.text == TR(settings_emails_empty));
        Check(empty && !InOrder(dr, SettingsUI::EmailsResetAll), "3: empty: « Aucune adresse retenue », « Tout retirer » inactive");
        shot(dr, L + L"-03-empty", 920);
        dr.Hide(false, false); dr.Dispose();
    }
    {   // 3: a private window (no hook): no row, nothing kept.
        I18n::SetForProcess(I18n::Locale::Fr);
        auto h = hooks(); h.emails = nullptr; h.removeEmails = nullptr; h.undoEmails = nullptr;
        SettingsUI::Drawer dr; dr.Create(hi, owner, root, &st, h); dr.Show(SettingsUI::View::Privacy); dr.SettleForTest();
        Check(!Hit(dr.SlotsForTest(), SettingsUI::EmailsHit), "3: no hook (private window): no « Adresses e‑mail » row");
        dr.Hide(false, false); dr.Dispose();
    }
    for (const auto lang : {I18n::Locale::Fr, I18n::Locale::En}) {   // 3 (Designer 17/12): the e-mail file unusable — damaged, newer
        I18n::SetForProcess(lang); const std::wstring L = lang == I18n::Locale::Fr ? L"fr" : L"en"; const bool fr = lang == I18n::Locale::Fr;
        for (int trouble = 1; trouble <= 2; ++trouble) {
            int started = 0, checked = 0; const std::wstring tip = trouble == 1 ? L"form-entries \u00B7 code 1 (damaged)" : L"form-entries \u00B7 code 2 (version 2)";
            auto h = hooks(); h.emails = [&](std::vector<std::wstring>& out) { out.clear(); return started > 0; };   // after the new start: a readable empty list
            h.emailsTrouble = [&](std::wstring& t) { t = tip; return started ? 0 : trouble; };
            h.emailsStartEmpty = [&] { ++started; };
            h.checkUpdates = [&] { ++checked; };
            st.autofill = true;
            SettingsUI::Drawer dr; dr.Create(hi, owner, root, &st, h); dr.Show(SettingsUI::View::Privacy); dr.SettleForTest();
            const auto* row = Hit(dr.SlotsForTest(), SettingsUI::EmailsHit);
            Check(row && row->value == (fr ? L"Illisible" : L"Can\u2019t be read"), "3: unusable file: the row stays, « Illisible » in place of the count");
            if (trouble == 1) shot(dr, L + L"-03-privacy-unreadable", 920);
            dr.ActivateForTest(SettingsUI::EmailsHit, false); dr.SettleForTest();
            const auto slots = dr.SlotsForTest(); const SettingsUI::Slot* title = nullptr; const SettingsUI::Slot* note = nullptr;
            for (const auto& s : slots) { if (s.kind == Kind::EmailRow && s.tall) title = &s; if (s.kind == Kind::Note && s.index == SettingsUI::EmailsTroubleTip) note = &s; }
            const int button = trouble == 1 ? SettingsUI::EmailsStartEmpty : SettingsUI::CheckUpdates; const auto* b = Hit(slots, button);
            const std::wstring wantTitle = trouble == 1 ? (fr ? L"Les adresses retenues sont illisibles" : L"Saved addresses can\u2019t be read") : (fr ? L"Ces adresses viennent d\u2019une version plus récente de Browser" : L"These addresses come from a newer version of Browser");
            std::printf("     %ls trouble %d: title %zu line(s), note %zu line(s), button %ls\n", L.c_str(), trouble, title ? title->lines.size() : 0, note ? note->lines.size() : 0, b ? b->text.c_str() : L"none");
            Check(title && title->text == wantTitle && !title->lines.empty() && title->lines.size() <= 2, trouble == 1 ? "3: damaged: « Les adresses retenues sont illisibles », fits in 2 lines" : "3: newer: « Ces adresses viennent d’une version plus récente de Browser », fits in 2 lines");
            Check(note && title && note->lines.size() <= 3 && note->top > title->top, "3: its sentence under the title, at most 3 lines");
            Check(b && note && b->kind == Kind::Button && b->top > note->top && InOrder(dr, button), trouble == 1 ? "3: damaged: the neutral button « Repartir d’une liste vide »" : "3: newer: the existing « Rechercher une mise à jour », nothing that erases");
            Check(!Hit(slots, trouble == 1 ? SettingsUI::CheckUpdates : SettingsUI::EmailsStartEmpty), "3: never the other case's button");
            Check(!InOrder(dr, SettingsUI::EmailsResetAll), "3: « Tout retirer » inactive");
            Check(dr.TipForTest(SettingsUI::EmailsTroubleTip).second == tip, "3: the raw detail (file name, code) in the sentence's tooltip only");
            bool raw = false; for (const auto& s : slots) raw = raw || s.text.find(L"form-entries") != std::wstring::npos || Joined(s).find(L"code") != std::wstring::npos; Check(!raw, "3: no file name or code in the text");
            shot(dr, L + (trouble == 1 ? L"-03-damaged" : L"-03-newer"), 920);
            dr.ActivateForTest(button, false); dr.SettleForTest();
            if (trouble == 1) {
                bool emptyState = false; for (const auto& s : dr.SlotsForTest()) emptyState = emptyState || (s.kind == Kind::EmailRow && s.text == TR(settings_emails_empty));
                Check(started == 1 && emptyState, "3: « Repartir d’une liste vide »: the host asked once, then the empty state");
            } else Check(checked == 1, "3: newer: the button runs the existing update check");
            dr.Hide(false, false); dr.Dispose();
        }
    }
    I18n::SetForProcess(I18n::Locale::Fr);
    DestroyWindow(owner);
    std::printf("%s Réglages QC 16/12: %d checks, %d failed\n", failures ? "FAIL" : "PASS", checks, failures);
    CoUninitialize();
    return failures ? 1 : 0;
}
