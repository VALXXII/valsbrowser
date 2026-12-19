// Lot B: sandbox bridge (allowlist, token, malformed / oversized JSON, ResultScript escaping,
// catalogue completeness) and a native harness for the B components (find bar, context toast,
// tooltip, full-screen hint, shortcuts panel): real windows on an off-screen test owner, real
// hooks, shadowless styles, callbacks exactly once, Échap / Entrée paths, Paper geometry.
// Built and run by test-sandbox.ps1 (no WebView2, no browser).
#include "../src/debug-sandbox.h"
#include "../src/find-bar.h"
#include "../src/context-toast.h"
#include "../src/fullscreen-hint.h"
#include "../src/shortcuts-panel.h"
#include <cstdio>
#include <cstdlib>
#include <set>

using namespace NativeChrome;
static int checks = 0;
static void Require(bool ok, const char* what) { ++checks; if (!ok) { std::fprintf(stderr, "FAIL: %s\n", what); std::exit(1); } }
static bool Has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }
static size_t Count(const std::string& s, const std::string& part) { size_t n = 0; for (size_t i = s.find(part); i != std::string::npos; i = s.find(part, i + 1)) ++n; return n; }
static std::wstring Cmd(const std::wstring& token, const std::wstring& name, const std::wstring& variant) { return L"{\"token\":\"" + token + L"\",\"command\":\"" + name + L"\",\"variant\":\"" + variant + L"\"}"; }
// Decodes the JS string literal ResultScript produced (\\ \" \' \uXXXX only): must round-trip.
static bool Unescape(const std::wstring& js, std::wstring& out) {
    const std::wstring head = L"window.__sandboxLog&&window.__sandboxLog(\"", tail = L"\",\"natif\");";
    if (js.compare(0, head.size(), head) != 0 || js.size() < head.size() + tail.size() || js.compare(js.size() - tail.size(), tail.size(), tail) != 0) return false;
    const std::wstring body = js.substr(head.size(), js.size() - head.size() - tail.size()); out.clear();
    for (size_t i = 0; i < body.size(); ++i) {
        const wchar_t c = body[i];
        if (c == L'"' || c == L'\n' || c == L'\r' || c == 0x2028 || c == 0x2029 || c == L'<' || c == L'>') return false; // must never appear raw
        if (c != L'\\') { out += c; continue; }
        if (++i >= body.size()) return false;
        if (body[i] == L'\\' || body[i] == L'"' || body[i] == L'\'') { out += body[i]; continue; }
        if (body[i] != L'u' || i + 4 >= body.size()) return false;
        out += static_cast<wchar_t>(std::wcstoul(body.substr(i + 1, 4).c_str(), nullptr, 16)); i += 4;
    }
    return true;
}

static void BridgeTests() {
    const std::wstring token = L"{2F0C1D6E-7A3B-4C59-8E21-90AB12CD34EF}";
    // Allowlist: unique names, every catalogue trigger allowed, and nothing destructive by name.
    std::set<std::wstring> names(DebugSandbox::AllowedCommands().begin(), DebugSandbox::AllowedCommands().end());
    Require(names.size() == DebugSandbox::AllowedCommands().size() && names.size() >= 30, "unique command names");
    for (auto& e : DebugSandbox::Catalogue()) for (auto& t : e.triggers) if (t.command) Require(DebugSandbox::Allowed(t.command, t.variant ? t.variant : L""), "every catalogue trigger is allow-listed");
    for (auto* n : {L"modal.clearData", L"modal.closeWindow", L"find.open", L"error.offline", L"fullscreen.hint", L"prompt.passwordFill", L"toast.tabLimit", L"prompt.permission", L"prompt.basicAuth", L"shortcuts.open"}) Require(names.count(n) == 1, "expected command present");
    for (auto& n : names) Require(n.find(L"eval") == std::wstring::npos && n.find(L"navigate") == std::wstring::npos && n.find(L"script") == std::wstring::npos, "no generic eval/navigate command");

    auto ok = DebugSandbox::ParseCommand(Cmd(token, L"modal.clearData", L"busy"), token);
    Require(ok && ok->name == L"modal.clearData" && ok->variant == L"busy", "valid command parsed");
    Require(DebugSandbox::ParseCommand(L"{\"token\":\"" + token + L"\",\"command\":\"sandbox.ping\"}", token).has_value(), "variant-less command");
    {   // Input modality of the page button: "keyboard" | "pointer" only, never anything else.
        auto viaKey = DebugSandbox::ParseCommand(L"{\"token\":\"" + token + L"\",\"command\":\"prompt.permission\",\"variant\":\"camera\",\"via\":\"keyboard\"}", token);
        auto viaPtr = DebugSandbox::ParseCommand(L"{\"token\":\"" + token + L"\",\"command\":\"prompt.permission\",\"variant\":\"camera\",\"via\":\"pointer\"}", token);
        Require(viaKey && viaKey->keyboard && viaPtr && !viaPtr->keyboard, "via: keyboard / pointer accepted");
        Require(!DebugSandbox::ParseCommand(L"{\"token\":\"" + token + L"\",\"command\":\"prompt.permission\",\"variant\":\"camera\",\"via\":\"touch\"}", token), "via: other values rejected");
        Require(!DebugSandbox::ParseCommand(L"{\"token\":\"" + token + L"\",\"command\":\"prompt.permission\",\"variant\":\"camera\",\"via\":\"pointer\",\"x\":\"1\"}", token), "a fifth key is still rejected");
    }
    Require(DebugSandbox::ParseCommand(L"\"{\\\"token\\\":\\\"" + token + L"\\\",\\\"command\\\":\\\"find.open\\\",\\\"variant\\\":\\\"seed\\\"}\"", token).has_value(), "JSON form of the posted string");
    Require(!DebugSandbox::ParseCommand(Cmd(L"{00000000-0000-0000-0000-000000000000}", L"find.open", L"default"), token), "wrong token");
    Require(!DebugSandbox::ParseCommand(L"{\"command\":\"find.open\",\"variant\":\"default\"}", token), "absent token");
    Require(!DebugSandbox::ParseCommand(Cmd(L"", L"find.open", L"default"), L""), "empty token never matches");
    Require(!DebugSandbox::ParseCommand(Cmd(token.substr(0, token.size() - 1), L"find.open", L"default"), token), "token prefix rejected");
    Require(!DebugSandbox::ParseCommand(Cmd(token, L"modal.format", L"default"), token), "unknown command");
    Require(!DebugSandbox::ParseCommand(Cmd(token, L"modal.clearData", L"now"), token), "variant outside its allowlist");
    Require(!DebugSandbox::ParseCommand(L"{\"token\":\"" + token + L"\",\"command\":\"modal.clearData\"}", token), "required variant missing");
    Require(!DebugSandbox::ParseCommand(Cmd(token, L"sandbox.ping", L"x"), token), "variant on a variant-less command");
    Require(!DebugSandbox::ParseCommand(L"{\"token\":\"" + token + L"\",\"command\":\"find.open\",\"variant\":\"default\",\"origin\":\"https://evil.test\"}", token), "extra member");
    Require(!DebugSandbox::ParseCommand(L"{\"token\":\"" + token + L"\",\"command\":[\"find.open\"]}", token), "array value");
    Require(!DebugSandbox::ParseCommand(L"{\"token\":\"" + token + L"\",\"command\":\"find.open\"", token), "unterminated");
    Require(!DebugSandbox::ParseCommand(L"{'token':'" + token + L"','command':'find.open'}", token), "single quotes are not JSON");
    Require(!DebugSandbox::ParseCommand(L"{\"token\":\"" + token + L"\",\"command\":\"find.open\\u0000\",\"variant\":\"default\"}", token), "NUL escape does not alias a command");
    Require(!DebugSandbox::ParseCommand(Cmd(token, L"find.open", L"default") + std::wstring(DebugSandbox::MaxMessage, L' '), token), "oversized message");
    Require(!DebugSandbox::ParseCommand(L"", token) && !DebugSandbox::ParseCommand(L"find.open", token), "non-JSON");

    // ResultScript: any text round-trips and can never close the string or the script.
    for (const std::wstring& line : {std::wstring(L"Pont actif"), std::wstring(L"\"); alert(1); (\""), std::wstring(L"</script><script>alert(1)</script>"),
                                    std::wstring(L"a\\\"b'c\nd\re f g"), std::wstring(L"Échap « démo » \x01\x1F"), std::wstring(L"x\\")}) {
        std::wstring back; Require(Unescape(DebugSandbox::ResultScript(line), back) && back == line, "ResultScript round-trips safely");
    }
    std::wstring back; Require(Unescape(DebugSandbox::ResultScript(std::wstring(5000, L'x')), back) && back.size() == 2001, "log line bounded");

    // Page: every artboard and status, the token once, the escape helpers, no decorative shadow.
    const std::string page = DebugSandbox::Html(token);
    Require(MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, page.data(), static_cast<int>(page.size()), nullptr, 0) > 0, "valid UTF-8");
    for (const char* id : {"C0", "A1", "A2", "A3", "A4", "A5", "A6", "A7", "A8", "A9", "B01", "B02", "B03", "B04", "B05", "B06", "B07", "B08", "B09", "C1", "C2", "C3", "C4", "C5", "C6", "C7", "C8", "C9"})
        Require(Has(page, std::string("id=\"") + id + "\""), "every Paper artboard has its card");
    Require(DebugSandbox::Catalogue().size() == 28, "28 artboards");
    for (const char* label : {"Intégré", "Démonstration", "Natif conservé", "Sélecteur de fichiers", "Windows Hello", "Impression"}) Require(Has(page, label), "statuses and native-kept windows listed");
    Require(!Has(page, "Ctrl+S ouvre") && !Has(page, "la page (Ctrl+S)"), "no page-save shortcut promised (Ctrl+S dropped, #121)");
    Require(Has(page, "browser://debug") && Has(page, "Ctrl+Maj+F12") && Has(page, "--debug-sandbox"), "access documented in the page");
    Require(Has(page, "window.alert(") && Has(page, "window.confirm(") && Has(page, "window.prompt(") && Has(page, "beforeunload") && Has(page, "getUserMedia") && Has(page, "requestFullscreen") && Has(page, "keyboard.lock") && Has(page, "mailto:camille.demo@exemple.test") && Has(page, ".invalid"), "real web paths present");
    Require(Has(page, "oxyde de zinc") && Has(page, "ÉTÉ"), "find test content (accents, case)");
    Require(Count(page, "{2F0C1D6E-7A3B-4C59-8E21-90AB12CD34EF}") == 1, "token injected once");
    Require(Has(page, "id=\"reset\"") && Has(page, "aria-live=\"polite\""), "visible log with reset");
    Require(!Has(page, "drop-shadow") && !Has(page, "text-shadow") && Count(page, "box-shadow") == Count(page, "box-shadow:inset"), "no decorative shadow in the sandbox");
    const std::string evil = DebugSandbox::Html(L"\"</script><script>alert(1)//");
    Require(Count(evil, "</script>") == 1 && !Has(evil, "<script>alert"), "hostile token cannot break out");
    Require(Count(page, "@exemple.test") == Count(page, "camille.demo@exemple.test"), "only the fictitious account");
}

// ---- Native harness -----------------------------------------------------------------------
static LRESULT CALLBACK OwnerProc(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcW(h, m, w, l); }
static bool Styled(HWND h, DWORD ex) { return (static_cast<DWORD>(GetWindowLongPtrW(h, GWL_EXSTYLE)) & ex) == ex; }
static void Pump() { MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } }

static void NativeTests(HINSTANCE instance, const std::wstring& root) {
    WNDCLASSW wc{}; wc.lpfnWndProc = OwnerProc; wc.hInstance = instance; wc.lpszClassName = L"LisiereBTestOwner"; RegisterClassW(&wc);
    HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"owner", WS_POPUP, -6000, -6000, 1200, 800, nullptr, nullptr, instance, nullptr);
    Require(owner != nullptr, "test owner window");
    ShowWindow(owner, SW_SHOWNOACTIVATE);
    const float scale = PopupKit::Dpi(owner) / 96.f;
    RECT page{-6000, -6000 + static_cast<LONG>(81 * scale), -6000 + 1200, -6000 + 800};
    HWND foreground = GetForegroundWindow();

    // Exact Paper glyphs parse and stay inside the 256 view box.
    for (const char* path : {PopupKit::Glyphs::search, PopupKit::Glyphs::caretUp, PopupKit::Glyphs::caretDown, PopupKit::Glyphs::close, PopupKit::Glyphs::info, PopupKit::Glyphs::checkCircle, PopupKit::Glyphs::warningCircle, PopupKit::Glyphs::link, PopupKit::Glyphs::cornersIn, PopupKit::Glyphs::slidersHorizontal}) {
        ID2D1Factory* f = nullptr; D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &f); Require(f != nullptr, "d2d factory");
        auto* g = PopupKit::ParsePath(f, path); Require(g != nullptr, "glyph parses");
        D2D1_RECT_F b{}; g->GetBounds(nullptr, &b); Require(b.left >= 8 && b.top >= 8 && b.right <= 248 && b.bottom <= 248 && b.right - b.left > 100, "glyph bounds in the Phosphor box");
        UINT32 figures = 0; g->GetFigureCount(&figures); Require(figures >= 1, "glyph has figures");
        g->Release(); f->Release();
    }

    // --- Find bar (C1/C2).
    {
        std::vector<std::wstring> queries; FindBar::Options last; int next = 0, previous = 0, closed = 0;
        FindBar::Hooks hooks; hooks.query = [&](const std::wstring& q, const FindBar::Options& o) { queries.push_back(q); last = o; };
        hooks.next = [&] { ++next; }; hooks.previous = [&] { ++previous; }; hooks.close = [&] { ++closed; };
        FindBar::Bar bar; Require(bar.Create(instance, owner, root, hooks), "find bar created");
        Require(NativeUI::IsShadowless(bar.Window()), "find bar shadowless");
        Require(!(GetClassLongPtrW(bar.Window(), GCL_STYLE) & CS_DROPSHADOW), "no CS_DROPSHADOW");
        bar.Show(page, L"oxyde"); Pump();
        Require(bar.Visible() && !queries.empty() && queries.back() == L"oxyde", "seed queries once shown");
        RECT r{}; GetWindowRect(bar.Window(), &r);
        Require(r.right == page.right - static_cast<LONG>(std::lround(8 * scale)), "anchored 8 DIP inside the page's right edge");
        Require(r.right - r.left == static_cast<LONG>(std::lround(420 * scale)) && r.bottom - r.top == static_cast<LONG>(std::lround(40 * scale)), "420x40 DIP");
        bar.Frame(Motion::Now() + Motion::Milliseconds(400)); GetWindowRect(bar.Window(), &r);
        Require(r.top == page.top + static_cast<LONG>(std::lround(8 * scale)), "settles 8 DIP under the page top");
        Require(bar.CounterLabel().empty(), "no counter while searching");
        bar.SetResult(2, 7, FindBar::State::Found); Require(bar.CounterLabel() == L"2 sur 7", "counter n sur m");
        Require(FindBar::CounterText(1, 1500, FindBar::State::Found) == L"1 sur 999+", "999+ beyond 999");
        Require(bar.KeyForTest(VK_RETURN) && next == 1, "Entrée = next");
        Require(bar.KeyForTest(VK_F3) && next == 2, "F3 = next");
        const size_t before = queries.size();
        Require(bar.KeyForTest('C', true) && last.matchCase && queries.size() == before + 1, "Alt+C toggles match case and re-queries");
        Require(bar.KeyForTest('W', true) && last.wholeWord, "Alt+W toggles whole word");
        bar.ActivateForTest(FindBar::Bar::PrevHit); Require(previous == 0, "an option change re-queries: arrows wait for the result");
        bar.SetResult(3, 7, FindBar::State::Found); bar.ActivateForTest(FindBar::Bar::PrevHit); Require(previous == 1, "previous button");
        bar.SetResult(0, 0, FindBar::State::NoMatch); Require(bar.CounterLabel() == L"Aucun résultat", "no match copy");
        bar.KeyForTest(VK_RETURN); bar.ActivateForTest(FindBar::Bar::NextHit); Require(next == 2, "arrows inert without matches");
        bar.SetResult(0, 0, FindBar::State::Unavailable); Require(bar.CounterLabel() == L"Indisponible", "unavailable state");
        bar.SetText(L""); bar.SetResult(1, 3, FindBar::State::Found); Require(bar.CounterLabel().empty(), "empty field shows no stale counter");
        const size_t q = queries.size(); bar.SetText(L"cuivre"); Require(queries.size() == q, "SetText restores without querying");
        bar.PaintForTest(); bar.SetResult(2, 7, FindBar::State::Found);
        Require(bar.RenderForTest(root, (root + L"/build/sandbox/render_find_bar.png").c_str(), 192), "find bar renders offscreen (PNG)");
        Require(bar.KeyForTest(VK_ESCAPE) && closed == 1 && !bar.Visible(), "Échap closes once and hides");
        Require(bar.LeavingForTest() && IsWindowVisible(bar.Window()) && (GetWindowLongPtrW(bar.Window(), GWL_EXSTYLE) & WS_EX_TRANSPARENT), "Adresse 11: hidden for everyone at once, still fading out on screen, click-through");
        bar.Hide(); Require(closed == 1, "Hide() never notifies");
        Require(GetForegroundWindow() == foreground || GetForegroundWindow() == bar.Window() || GetForegroundWindow() == owner, "focus handed back");
        bar.Show(page, L""); Require(bar.Visible() && !bar.LeavingForTest() && !(GetWindowLongPtrW(bar.Window(), GWL_EXSTYLE) & WS_EX_TRANSPARENT), "reopened during its exit: shown again, takes the pointer");
        bar.KeyForTest(VK_ESCAPE); bar.Frame(Motion::Now() + Motion::Milliseconds(1000));
        Require(!bar.LeavingForTest() && !IsWindowVisible(bar.Window()) && !bar.NextWake(Motion::Now()).delay, "the exit ends hidden, no timer left at rest");
        bar.Dispose();
    }
    // --- QA Adresse 15: the find bar in a narrow page / split view (Designer 17/12).
    {
        FindBar::Options last; int menus = 0; int answer = FindBar::Bar::CaseHit; RECT menuAnchor{}; int menuTop = 0;
        FindBar::Hooks hooks; hooks.query = [&](const std::wstring&, const FindBar::Options& o) { last = o; };
        hooks.options = [&](const FindBar::Options&, RECT anchor, int top, bool) { ++menus; menuAnchor = anchor; menuTop = top; return answer; };
        FindBar::Bar bar; Require(bar.Create(instance, owner, root, hooks), "narrow find bar created");
        auto pageOf = [&](float dip) { RECT r = page; r.right = r.left + static_cast<LONG>(std::lround(dip * scale)); return r; };
        auto settle = [&] { bar.Frame(Motion::Now() + Motion::Milliseconds(1000)); };
        bar.Show(pageOf(436), L"oxyde"); bar.SetResult(2, 7, FindBar::State::Found); settle();
        Require(bar.WidthForTest() == 420 && bar.FoldForTest() == 0 && bar.FieldRightForTest(Motion::Now()) == 242, "Adresse 15: wide page: 420, all shown, field to 242 (Paper)");
        Require(bar.ShownForTest(FindBar::Bar::CaseHit) && bar.ShownForTest(FindBar::Bar::WordHit) && !bar.ShownForTest(FindBar::Bar::OptionsHit), "Adresse 15: Aa and ab, no Options");
        bar.Reposition(pageOf(360)); const auto t0 = Motion::Now();
        Require(bar.WidthForTest() == 344 && bar.FoldForTest() == 1, "Adresse 15: page 360: bar 344, Aa and ab fold into Options");
        Require(bar.TextAreaForTest() >= 80, "Adresse 15: the text keeps 80 DIP");
        Require(!bar.ShownForTest(FindBar::Bar::CaseHit) && bar.ShownForTest(FindBar::Bar::OptionsHit), "Adresse 15: Options in ab's place");
        const auto ob = bar.HitBoxForTest(FindBar::Bar::OptionsHit); Require(ob.left == 344 - 142 && ob.right - ob.left == 32, "Adresse 15: Options 32 x 32, ab's place from the right");
        const float mid = bar.FieldRightForTest(t0 + Motion::Milliseconds(40)); Require(mid != 198, "Adresse 15: the field's width follows the spring (no jump)");
        const float fade = bar.FoldOpacityForTest(1, t0 + Motion::Milliseconds(50)); Require(fade > 0 && fade < 1, "Adresse 15: Options appears over 100 ms");
        Require(bar.FoldOpacityForTest(0, t0 + Motion::Milliseconds(100)) == 0 && bar.FoldOpacityForTest(1, t0 + Motion::Milliseconds(100)) == 1, "Adresse 15: fades done at 100 ms");
        settle(); Require(bar.FieldRightForTest(Motion::Now()) == 198, "Adresse 15: field to 198 once folded");
        Require(FindBar::CounterText(2, 7, FindBar::State::Found, true) == L"2/7" && FindBar::CounterText(2, 7, FindBar::State::Found) == L"2 sur 7", "Adresse 15: short counter « 2/7 »");
        bar.Reposition(pageOf(300)); settle();
        Require(bar.WidthForTest() == 284 && bar.FoldForTest() == 3 && bar.TextAreaForTest() >= 80, "Adresse 15: page 300: short counter, no search glyph, text 80+");
        // read once the 100 ms fades are over (settle's time), not at this instant: the folds started when the bar narrowed
        const auto settled = Motion::Now() + Motion::Milliseconds(1000);
        Require(bar.FoldOpacityForTest(3, settled) == 1 && bar.FoldOpacityForTest(2, settled) == 0 && bar.FoldOpacityForTest(4, settled) == 0, "Adresse 15: « 2/7 » shown, long counter and glyph gone");
        bar.Reposition(pageOf(200)); Require(bar.WidthForTest() == 277, "Adresse 15: 277 at least");
        bar.Reposition(pageOf(436)); settle(); Require(bar.FoldForTest() == 0 && bar.WidthForTest() == 420, "Adresse 15: back in the reverse order");
        // Hysteresis: one step back only when it keeps 80 + 8; a 1 DIP wiggle on the separator never flips.
        // A sweep may cross more than one fold (where depends on the counter's measured width, so on the fonts); the flicker is a
        // fold that changes on the 1 DIP step back and changes back on the step forth (A, B, A): that never happens.
        int wiggleFlips = 0; std::string folds; for (float w = 340; w <= 380; w += 1) { bar.Reposition(pageOf(w)); const int here = bar.FoldForTest(); folds += char('0' + here); bar.Reposition(pageOf(w - 1)); const int down = bar.FoldForTest(); bar.Reposition(pageOf(w)); if (down != here && bar.FoldForTest() == here) ++wiggleFlips; }
        std::printf("Adresse 15: folds from 340 to 380: %s, back-and-forth on the 1 DIP wiggle: %d\n", folds.c_str(), wiggleFlips);
        Require(wiggleFlips == 0, "Adresse 15: no flicker while dragging the separator");
        // « Options »: the app's menu, 6 DIP under the bar, right on the button; the choice toggles the option.
        bar.Reposition(pageOf(360)); settle(); RECT br{}; GetWindowRect(bar.Window(), &br);
        bar.ActivateForTest(FindBar::Bar::OptionsHit);
        Require(menus == 1 && menuTop == br.bottom + static_cast<LONG>(std::lround(6 * scale)) && menuAnchor.right > menuAnchor.left, "Adresse 15: Options opens the menu 6 DIP under the bar");
        Require(last.matchCase && !last.wholeWord, "Adresse 15: the chosen option toggles and re-queries");
        bar.PaintForTest(); Require(bar.RenderForTest(root, (root + L"/build/sandbox/render_find_bar_narrow.png").c_str(), 192), "Adresse 15: narrow bar renders (PNG)");
        // the page answers the re-query as the browser's would (« 2 sur 7 » again): without it the counter stays empty and, where
        // it measures narrow, the bar has room to unfold (Aa, ab back, no Options)
        bar.SetResult(2, 7, FindBar::State::Found); settle(); Require(bar.FoldForTest() >= 1, "Adresse 15: the answer back: Options again");
        answer = 0; bar.ActivateForTest(FindBar::Bar::OptionsHit); Require(menus == 2 && last.matchCase, "Adresse 15: menu dismissed: nothing changes");
        // Ctrl+F in the other page of a split view: the 150 ms exit (click-through), then the entry there.
        RECT other = pageOf(360); OffsetRect(&other, static_cast<LONG>(std::lround(400 * scale)), 0);
        bar.Move(other); Require(bar.MovingForTest() && bar.Visible() && (GetWindowLongPtrW(bar.Window(), GWL_EXSTYLE) & WS_EX_TRANSPARENT), "Adresse 15: leaving its page, click-through");
        bar.Frame(Motion::Now() + Motion::Milliseconds(200)); bar.Frame(Motion::Now() + Motion::Milliseconds(1000));
        RECT mr{}; GetWindowRect(bar.Window(), &mr);
        Require(!bar.MovingForTest() && mr.right == other.right - static_cast<LONG>(std::lround(8 * scale)) && !(GetWindowLongPtrW(bar.Window(), GWL_EXSTYLE) & WS_EX_TRANSPARENT), "Adresse 15: enters the other page, takes the pointer again");
        // Reduced motion: no spring, 100 ms fades only.
        bar.SetReducedMotion(true); bar.Reposition(pageOf(436)); settle(); bar.Reposition(pageOf(360));
        Require(bar.FieldRightForTest(Motion::Now()) == 198, "Adresse 15: reduced motion: the field's width at once");
        bar.Dispose();
    }
    // --- Context toast (A7 / C8 / C9): callback exactly once on every path.
    {
        ContextToast::Toast toast; Require(toast.Create(instance, owner, root), "toast created");
        Require(NativeUI::IsShadowless(toast.Window()) && Styled(toast.Window(), WS_EX_NOACTIVATE), "toast shadowless, non-activating");
        int calls = 0; bool result = false; auto cb = [&](bool a) { ++calls; result = a; };
        toast.Show(ContextToast::TabLimitSpec(128), page, cb); toast.PaintForTest();
        Require(toast.RenderForTest(root, (root + L"/build/sandbox/render_toast_tab_limit.png").c_str(), 192), "A7 renders (PNG)");
        Require(toast.Visible() && toast.SizeDip().cx == 269 && toast.SizeDip().cy == 178, "A7 card 269x178 (Paper FD6-0)");
        RECT r{}; toast.Frame(Motion::Now() + Motion::Milliseconds(500)); GetWindowRect(toast.Window(), &r);
        Require(r.left == page.left + static_cast<LONG>(std::lround(14 * scale)) && r.bottom == page.bottom - static_cast<LONG>(std::lround(14 * scale)), "anchored 14 DIP bottom-left");
        toast.ActivateForTest(ContextToast::Toast::ActionHit); Require(calls == 1 && result, "action → done(true) once");
        toast.ActivateForTest(ContextToast::Toast::ActionHit); toast.Hide(); toast.Frame(Motion::Now() + Motion::Milliseconds(400)); Require(calls == 1 && !toast.Visible(), "nothing after done");
        calls = 0; int second = 0;
        toast.Show(ContextToast::PageSavedSpec(L"Cuivre — Wikipédia.html"), page, cb); Require(toast.SizeDip().cx == 360 && toast.SizeDip().cy == 58, "C8 status 360x58");
        toast.Show(ContextToast::BriefSpec(L"Lien copié", ContextToast::Icon::Link), page, [&](bool) { ++second; });
        Require(calls == 1 && !result && toast.SizeDip().cy == 40, "replacement: previous done(false), brief 40 DIP");
        toast.ExpireForTest(); Require(second == 1, "time-out → done(false) once");
        int third = 0; toast.Show(ContextToast::SaveFailedSpec(L"Le disque C: est plein"), page, [&](bool a) { ++third; result = a; });
        toast.Frame(Motion::Now() + Motion::Milliseconds(60000)); Require(toast.Visible() && third == 0, "failure stays until acted on");
        toast.KeyForTest(VK_ESCAPE); Require(third == 1 && !result, "Échap closes the toast once");
        int fourth = 0; toast.Show(ContextToast::SavingSpec(.42f), page, [&](bool) { ++fourth; });
        Require(toast.Current().detail == L"Page complète · 42 %", "in-progress copy");
        Require(toast.RenderForTest(root, (root + L"/build/sandbox/render_toast_progress.png").c_str(), 192), "C8 renders (PNG)");
        toast.Update(ContextToast::SavingSpec(.9f)); Require(fourth == 0, "update keeps the callback");
        toast.ActivateForTest(ContextToast::Toast::CloseHit); Require(fourth == 0, "in-progress toast has no close");
        toast.Dispose(); Require(fourth == 1, "Dispose → done(false) once");
        // Text fit: every error toast's title AND its one-line reason fit whole in their lane beside the action, French and
        // English (QA Fenêtres 6, 9, 16: the reason was cut, « Ses onglets sont conservés… » ran 2.4 times the lane);
        // captures at 96 and 120 DPI.
        {   ContextToast::Toast fit; Require(fit.Create(instance, owner, root), "text fit toast created");
            const std::wstring ev = root + L"/build/text-fit-evidence"; CreateDirectoryW((root + L"/build").c_str(), nullptr); CreateDirectoryW(ev.c_str(), nullptr);
            for (auto lang : {I18n::Locale::Fr, I18n::Locale::En}) {
                I18n::SetForProcess(lang); const bool en = lang == I18n::Locale::En;
                struct Case { const wchar_t* name; std::wstring message, detail, action; };
                const Case cases[] = {
                    {L"window-launch-failed", TR(window_launch_failed), TR(window_launch_failed_refused), TR(downloads_action_retry)},
                    {L"window-launch-busy", TR(window_launch_failed), TR(window_launch_failed_busy), TR(downloads_action_retry)},
                    {L"window-launch-disk", TR(window_launch_failed), TR(window_launch_failed_disk), TR(downloads_action_retry)},
                    {L"print-offline", TR(print_failed), TR(print_offline), TR(print_retry)},
                    {L"print-windows", TR(print_failed), TR(print_failed_windows), TR(print_retry)},
                    {L"print-tab-closed", TR(print_failed), TR(print_failed_tab_closed), L""},
                    {L"pdf-folder", TR(pdf_failed), TR(pdf_failed_folder), TR(print_retry)},
                    {L"pdf-disk", TR(pdf_failed), TR(download_error_disk_full), TR(print_retry)},
                    {L"pdf-read-only", TR(pdf_failed), TR(pdf_failed_read_only), TR(print_retry)},
                    {L"pdf-page", TR(pdf_failed), TR(pdf_failed_page), TR(print_retry)},
                    {L"pdf-tab-closed", TR(pdf_failed), TR(pdf_failed_tab_closed), L""},
                };
                for (const auto& c : cases) {
                    ContextToast::Spec s; s.automationId = L"TextFitToast"; s.icon = ContextToast::Icon::Error; s.error = true; s.durationMs = 0;
                    s.message = c.message; s.detail = c.detail; s.action = c.action;
                    fit.Show(s, page, [](bool) {});
                    std::printf("text fit (%s) %ls: title %.1f, reason %.1f / lane %.1f DIP\n", en ? "en" : "fr", c.name, fit.MessageWidthForTest(), fit.DetailWidthForTest(), fit.StatusLaneWidthForTest());
                    for (UINT dpi : {96u, 120u}) fit.RenderForTest(root, (ev + L"/" + c.name + (en ? L"-en-" : L"-fr-") + std::to_wstring(dpi) + L".png").c_str(), dpi);
                    if (fit.MessageWidthForTest() > fit.StatusLaneWidthForTest() || fit.DetailWidthForTest() > fit.StatusLaneWidthForTest()) std::fprintf(stderr, "text fit (%s) %ls: cut\n", en ? "en" : "fr", c.name);
                    Require(fit.MessageWidthForTest() <= fit.StatusLaneWidthForTest() && fit.DetailWidthForTest() <= fit.StatusLaneWidthForTest(), "text fit: an error toast's title and reason fit whole beside its action");
                }
            }
            I18n::SetForProcess(I18n::Locale::Fr);
            fit.Dispose();
        }
    }
    // --- Long error toasts (Designer 17/12, QA Adresse 4 / 17): 360 while the reason fits its line, then up to 420
    // (never past the page less 2 x 14), then the reason wraps: 1 / 2 / 3 / 4+ lines, with and without « Réessayer »,
    // FR and EN, a 360 DIP page, renders at 100 / 125 / 150 %; the cut reason's whole text as tooltip; never closes alone.
    {
        ContextToast::Toast t; Require(t.Create(instance, owner, root), "long error toast created");
        RECT tipAt{}; std::wstring tip; int tips = 0; t.onTip = [&](RECT r, const std::wstring& text) { tipAt = r; tip = text; ++tips; };
        const std::wstring ev = root + L"/build/sandbox/toast-lines"; CreateDirectoryW((root + L"/build").c_str(), nullptr); CreateDirectoryW((root + L"/build/sandbox").c_str(), nullptr); CreateDirectoryW(ev.c_str(), nullptr);
        Require(ContextToast::Ellipsis(L"dans un instant.") == L"dans un instant\u2026" && ContextToast::Ellipsis(L"vérifiez le câble, ") == L"vérifiez le câble\u2026"
                && ContextToast::Ellipsis(L"Attention\u00A0:") == L"Attention\u2026", "B1: the punctuation before « … » goes (« instant… », not « instant.… »)");
        auto spec = [](const std::wstring& detail, bool button) { ContextToast::Spec s; s.automationId = L"LongErrorToast"; s.icon = ContextToast::Icon::Error; s.error = true; s.durationMs = 6000;
            s.message = TR(toast_save_failed); s.detail = detail; if (button) s.action = TR(downloads_action_retry); return s; };
        const std::wstring words[2] = {L"L’imprimante est hors ligne ou ne répond plus. Allumez-la, vérifiez le câble et le papier, puis réessayez dans un instant",
                                       L"The printer is offline or no longer answers. Turn it on, check the cable and the paper, then try again in a moment"};
        for (int en = 0; en < 2; ++en) {
            I18n::SetForProcess(en ? I18n::Locale::En : I18n::Locale::Fr);
            for (int button = 0; button < 2; ++button) for (int narrow = 0; narrow < 2; ++narrow) {
                RECT pg = page; if (narrow) pg.right = pg.left + static_cast<LONG>(std::lround(360 * scale));
                const float most = narrow ? 332.f : 420.f;
                // One line: the C8 toast, 360 x 58, as before.
                t.Show(spec(L"Disque plein", button), pg, [](bool) {});
                Require(!t.WideForTest() && t.SizeDip().cx == 360 && t.SizeDip().cy == 58, "short reason: 360 x 58, one line, as before");
                // Grow letter by letter: each reason's first text that reaches 1 (wider), 2, 3 and 4 lines.
                std::wstring all; for (int k = 0; k < 8; ++k) all += (k ? L" " : L"") + words[en];
                int reached = 0; bool wider = false;
                for (size_t i = 1; i <= all.size() && reached < 4; ++i) {
                    // letter by letter: on some fonts one word is wider than the one-line widening (60 DIP)
                    const std::wstring d = all.substr(0, i);
                    t.Show(spec(d, button), pg, [](bool) {}); const auto sz = t.SizeDip();
                    if (!t.WideForTest()) {
                        if (sz.cx > 360) { wider = true; Require(sz.cx <= most && sz.cy == 58, "a reason a bit longer: the toast widens (420 at most), one line, the button on the right");
                            Require(t.LongForTest() && t.Current().durationMs == 0 && !t.TimingForTest(), "widened on one line: never closes by itself either"); }
                        continue;
                    }
                    const int lines = t.CutForTest() ? 4 : t.LinesForTest(), shown = std::min(lines, 3);   // the toast keeps 3: a cut reason counts as 4+
                    Require(sz.cx == static_cast<LONG>(most), "a reason that wraps: the toast at 420, or the page less 2 x 14");
                    Require(sz.cy == 2 + 8 + 20 + 20 * shown + 8 + (button ? 8 + 32 : 0), "height 2 + 8 + 20 + 20 x lines + 8 (+ 8 + 32 with the button)");
                    Require(t.Current().durationMs == 0, "an error on several lines never closes by itself");
                    const auto close = t.CloseBoxForTest(), lane = t.LaneForTest();
                    Require(close.top == 7 && close.bottom == 31 && lane.top == 9, "✕ (top 7) on the title's line, the text from the top");
                    Require(std::abs(close.left - 10 - lane.right) < .01f && std::abs(lane.left - (1 + 12 + 16 + 10)) < .01f, "text from the icon + 10 to the ✕ - 10");
                    if (button) { const auto a = t.ActionBoxForTest(); Require(std::abs(a.left - lane.left) < .01f && a.right <= lane.right + .01f && std::abs(a.top - (lane.bottom + 8)) < .01f && a.bottom - a.top == 32 && std::abs(a.bottom + 8 + 1 - sz.cy) < .01f, "the button under the text, aligned on it (Adresse 4 / 17 boards), 8 above and 8 below"); }
                    if (lines > reached) {
                        reached = std::min(lines, 4);
                        if (lines > 3) {
                            Require(t.CutForTest() && t.ShownForTest().size() > 1 && t.ShownForTest().back() == L'…' && t.ShownForTest().size() <= d.size() + 1, "past 3 lines: cut with « … »");
                            Require(std::wstring_view(L" .,;:!?").find(t.ShownForTest()[t.ShownForTest().size() - 2]) == std::wstring_view::npos, "no space or punctuation before « … »");
                            Require(t.TipForTest() == d, "the whole reason as tooltip");
                            tips = 0; t.HoverTextForTest(true); Require(tips == 1 && tip == d && tipAt.right > tipAt.left, "pointer over the text: the whole reason in the tooltip");
                            t.HoverTextForTest(false); Require(tips == 2 && tip.empty(), "pointer away: the tooltip goes");
                            t.KeyboardFocusForTest(); Require(tip == d, "keyboard focus in the toast: the tooltip at once");
                            t.BlurForTest(); Require(tip.empty(), "focus back to the page: the tooltip goes");
                            t.Frame(Motion::Now() + Motion::Milliseconds(60000)); Require(t.Visible(), "4+ lines: still there after a minute");
                        } else Require(!t.CutForTest() && t.TipForTest().empty() && t.ShownForTest() == d, "3 lines or fewer: whole, no tooltip");
                        const std::wstring name = ev + L"/" + (en ? L"en" : L"fr") + L"-" + std::to_wstring(reached) + L"-lines" + (button ? L"-button" : L"") + (narrow ? L"-narrow" : L"");
                        for (UINT dpi : {96u, 120u, 144u}) Require(t.RenderForTest(root, (name + L"-" + std::to_wstring(dpi) + L".png").c_str(), dpi), "long error renders (PNG)");
                    }
                }
                Require(reached == 4, "the reasons reached 2, 3 and 4+ lines");
                if (!narrow) Require(wider, "a reason that fits at 420 widens the toast on one line");
                t.HideNow();
            }
        }
        // The ✕'s closeName (« Fermer : le profil sera supprimé définitivement ») as its tooltip: pointer over the ✕ and
        // keyboard focus on it; none without a closeName; it goes when the pointer or the focus leaves.
        {
            const std::wstring name = L"Fermer : le profil sera supprimé définitivement";
            auto named = spec(L"Disque plein", true); named.closeName = name;
            t.Show(named, page, [](bool) {}); t.Frame(Motion::Now() + Motion::Milliseconds(500));
            tips = 0; tip.clear(); t.HoverCloseForTest(true);
            Require(tips == 1 && tip == name && t.TipKindForTest() == 2, "pointer over the ✕: its closeName as tooltip");
            Require(tipAt.right > tipAt.left && tipAt.bottom > tipAt.top, "the ✕'s tooltip has the ✕'s box");
            t.HoverCloseForTest(false); Require(tips == 2 && tip.empty() && t.TipKindForTest() == 0, "pointer away from the ✕: the tooltip goes");
            t.KeyboardFocusForTest(); Require(tip.empty() && t.TipKindForTest() == 0, "keyboard focus on « Réessayer »: no tooltip (short reason)");
            t.KeyForTest(VK_TAB); Require(tip == name && t.TipKindForTest() == 2, "Tab to the ✕: its closeName as tooltip");
            t.KeyForTest(VK_TAB); Require(tip.empty() && t.TipKindForTest() == 0, "Tab back to « Réessayer »: the tooltip goes");
            t.KeyForTest(VK_TAB); Require(tip == name, "the ✕ again"); t.BlurForTest(); Require(tip.empty() && t.TipKindForTest() == 0, "focus back to the page: the tooltip goes");
            t.HoverCloseForTest(true); t.Show(spec(L"Disque plein", true), page, [](bool) {});
            Require(tip.empty() && t.TipKindForTest() == 0, "a new notice: the ✕'s tooltip goes");
            t.Frame(Motion::Now() + Motion::Milliseconds(500)); tips = 0; t.HoverCloseForTest(true);
            Require(tips == 0 && t.TipKindForTest() == 0, "no closeName: no tooltip on the ✕");
            t.HoverCloseForTest(false); t.HideNow();
        }
        // QA Fenêtres 17, « Document non ouvert »: the A7 card with the C8 ✕ (cardClose), 24 x 24, 14 from the card's top and
        // 12 from its right inside the border, on the title's line; Tab goes from the button to the ✕ (« Fermer (Échap) »
        // as its tooltip); the raw address (`tip`) over the text or on focus, never over the button or the empty space.
        // The A7 tab-limit card keeps no ✕.
        for (int en = 0; en < 2; ++en) {
            I18n::SetForProcess(en ? I18n::Locale::En : I18n::Locale::Fr);
            ContextToast::Spec card; card.kind = ContextToast::Kind::Card; card.automationId = L"RefusedDocumentToast"; card.icon = ContextToast::Icon::Info;
            card.durationMs = 6000; card.cardClose = true; card.message = TR(refused_document_title); card.detail = TR(refused_document_body); card.action = TR(refused_document_save);
            card.tip = TRF(refused_document_address_size, L"data:application/pdf;base64,JVBERi0xLjcKJeLjz9MKMSAwIG9iago8PC9UeXBlL0Nh…", L"1,2 Mo");
            int closed = 0, acted = 0;
            t.Show(ContextToast::TabLimitSpec(128), page, [](bool) {});
            Require(t.CloseBoxForTest().right == 0, "the tab-limit card: no ✕, as before");
            t.Show(card, page, [&](bool a) { a ? ++acted : ++closed; }); t.Frame(Motion::Now() + Motion::Milliseconds(500));
            const auto x = t.CloseBoxForTest(), a = t.ActionBoxForTest(), text = t.CardTextForTest();
            Require(t.SizeDip().cx == 269 && x.left == 269 - 1 - 12 - 24 && x.top == 15 && x.right == 269 - 1 - 12 && x.bottom == 39, "✕ 24 x 24, 14 from the top and 12 from the right inside the border");
            Require(std::abs((x.top + x.bottom) / 2 - (1 + 16 + 10)) < .01f, "the ✕ centred on the title's line (16/20 from 16 inside the border)");
            Require(a.left == 17 && a.right == 269 - 17 && a.bottom - a.top == 32 && std::abs(a.bottom + 17 - t.SizeDip().cy) < .01f, "the A7 button unchanged: full width, 32 high, 16 from the bottom");
            Require(text.left == 17 && text.top == 17 && text.bottom <= a.top - 16 + .01f, "the text box: title and body, above the button");
            tips = 0; tip.clear(); t.HoverTextForTest(true);
            Require(tips == 1 && tip == card.tip && t.TipKindForTest() == 1, "pointer over the text: the raw address as tooltip");
            Require(tipAt.bottom - tipAt.top >= 20 && tipAt.right > tipAt.left, "the tooltip anchored on the card's text");
            t.HoverTextForTest(false); Require(tip.empty() && t.TipKindForTest() == 0, "pointer away: the tooltip goes");
            t.PointerAtForTest((a.left + a.right) / 2, (a.top + a.bottom) / 2); Require(t.TipKindForTest() == 0 && t.HoverForTest() == ContextToast::Toast::ActionHit, "over the button: no address tooltip");
            t.PointerAtForTest(40, (text.bottom + a.top) / 2); Require(t.TipKindForTest() == 0, "the empty space between the text and the button: no tooltip");
            t.PointerAtForTest(40, text.top + 10); Require(t.TipKindForTest() == 1 && tip == card.tip, "over the title: the address tooltip");
            t.HoverCloseForTest(true); Require(t.TipKindForTest() == 2 && tip == TR(common_close_tip), "pointer over the ✕: « Fermer (Échap) »");
            t.PointerAwayForTest(); t.HoverCloseForTest(false);
            t.KeyboardFocusForTest(); Require(t.TipKindForTest() == 1 && tip == card.tip, "keyboard focus on the button: the address tooltip at once");
            t.KeyForTest(VK_TAB); Require(t.TipKindForTest() == 2 && tip == TR(common_close_tip), "Tab: from the button to the ✕");
            t.KeyForTest(VK_TAB); Require(t.TipKindForTest() == 1, "Tab again: back to the button");
            t.KeyForTest(VK_ESCAPE); Require(closed == 1 && acted == 0 && !t.Visible(), "Échap: the card closes, nothing saved");
            t.BlurForTest(); t.Frame(Motion::Now() + Motion::Milliseconds(500));
            t.Show(card, page, [&](bool a) { a ? ++acted : ++closed; }); t.Frame(Motion::Now() + Motion::Milliseconds(500));
            for (UINT dpi : {96u, 120u, 144u}) Require(t.RenderForTest(root, (ev + L"/fenetres-17-card-" + (en ? L"en" : L"fr") + L"-" + std::to_wstring(dpi) + L".png").c_str(), dpi), "the card renders (PNG)");
            t.PressForTest(ContextToast::Toast::CloseHit); t.ReleaseForTest(ContextToast::Toast::CloseHit); Require(closed == 2 && acted == 0, "a click on the ✕ closes it");
            t.Frame(Motion::Now() + Motion::Milliseconds(500));
            t.Show(card, page, [&](bool a) { a ? ++acted : ++closed; }); t.Frame(Motion::Now() + Motion::Milliseconds(500));
            t.PressForTest(ContextToast::Toast::ActionHit); t.ReleaseForTest(ContextToast::Toast::ActionHit); Require(acted == 1, "« Enregistrer le document »: acted");
            t.PointerAwayForTest(); t.HideNow();
        }
        I18n::SetForProcess(I18n::Locale::Fr);
        // Fenêtres 12: « Lien copié » becomes « Page enregistrée »: the frame follows from the size on screen on the fold
        // spring, bottom-left fixed; old content 40 % / new 23 % at 60 ms, 0 / 71 % at 120 ms; settled after the spring.
        t.Show(ContextToast::BriefSpec(L"Lien copié", ContextToast::Icon::Link), page, [](bool) {});
        t.Frame(Motion::Now() + Motion::Milliseconds(400)); const SIZE brief = t.SizeDip();
        RECT before{}; GetWindowRect(t.Window(), &before);
        t.Show(ContextToast::PageSavedSpec(L"Cuivre — Wikipédia.html"), page, [](bool) {});
        Require(t.MorphingForTest() && t.FrameDipForTest().cx == brief.cx && t.FrameDipForTest().cy == brief.cy, "replacement: the frame starts at the size on screen");
        const auto m0 = t.MorphStartForTest();
        auto a60 = t.MorphAlphasForTest(m0 + Motion::Milliseconds(60)), a120 = t.MorphAlphasForTest(m0 + Motion::Milliseconds(120));
        std::printf("Fenetres 12: 60 ms old %.2f new %.2f, 120 ms old %.2f new %.2f\n", a60.first, a60.second, a120.first, a120.second);
        Require(std::abs(a60.first - .4f) < .02f && std::abs(a60.second - .23f) < .03f && a120.first == 0 && std::abs(a120.second - .71f) < .03f, "opacities as drawn (60 ms 40 / 23 %, 120 ms 0 / 71 %)");
        t.Frame(m0 + Motion::Milliseconds(60)); const SIZE mid = t.FrameDipForTest();
        Require(mid.cx > brief.cx && mid.cx < 360 && mid.cy > 40 && mid.cy < 58, "60 ms: between the two sizes");
        RECT during{}; GetWindowRect(t.Window(), &during); Require(during.left == before.left && during.bottom == before.bottom, "the bottom-left corner stays");
        t.ActivateForTest(ContextToast::Toast::ActionHit); Require(t.Visible(), "the button waits for the new content (half visible, QA toasts 17/12)");
        t.Frame(m0 + Motion::Milliseconds(500)); Require(!t.MorphingForTest() && t.FrameDipForTest().cx == 360 && t.FrameDipForTest().cy == 58, "settled at 360 x 58");
        // Interrupted: a third content on the way starts from the frame on screen.
        t.Show(ContextToast::BriefSpec(L"Lien copié", ContextToast::Icon::Link), page, [](bool) {});
        const auto m1 = t.MorphStartForTest(); t.Frame(m1 + Motion::Milliseconds(120)); const SIZE now1 = t.FrameDipForTest();
        t.Show(spec(words[0] + L" " + words[0], true), page, [](bool) {});
        Require(t.FrameDipForTest().cx == now1.cx && t.FrameDipForTest().cy == now1.cy, "interrupted: from the size on screen, no jump");
        t.Frame(t.MorphStartForTest() + Motion::Milliseconds(500)); Require(t.FrameDipForTest().cy == t.SizeDip().cy, "then settles at the long error's size");
        // An update every 50 ms during a change (progress): the change keeps its start and ends at its normal time.
        t.Show(ContextToast::BriefSpec(L"Lien copié", ContextToast::Icon::Link), page, [](bool) {}); t.Frame(t.MorphStartForTest() + Motion::Milliseconds(500));
        t.Show(ContextToast::SavingSpec(.1f), page, [](bool) {}); const auto p0 = t.MorphStartForTest();
        for (int ms = 50; ms < 350; ms += 50) {
            t.Frame(p0 + Motion::Milliseconds(ms)); const auto before = t.OpacitiesForTest(p0 + Motion::Milliseconds(ms));
            t.ClockForTest(p0 + Motion::Milliseconds(ms)); t.Update(ContextToast::SavingSpec(ms / 400.f));
            Require(t.MorphingForTest() && t.MorphStartForTest() == p0 && t.OpacitiesForTest(p0 + Motion::Milliseconds(ms)) == before, "progress during a change: same start, same opacities");
        }
        t.ClockForTest({}); t.Frame(p0 + Downloads::DrawerMotion::fold + Motion::Milliseconds(1)); Require(!t.MorphingForTest() && t.FrameDipForTest().cy == 58, "the change ends at its normal time");
        // A real interruption at 25, 50 and 75 % of the change: every content keeps the opacity it had on screen.
        for (float at : {.25f, .5f, .75f}) {
            t.Show(ContextToast::BriefSpec(L"Lien copié", ContextToast::Icon::Link), page, [](bool) {}); t.Frame(t.MorphStartForTest() + Motion::Milliseconds(500));
            t.Show(ContextToast::PageSavedSpec(L"page.html"), page, [](bool) {}); const auto q0 = t.MorphStartForTest();
            const auto when = q0 + Motion::Milliseconds(static_cast<int>(at * Downloads::DrawerMotion::fold.count()));
            t.Frame(when); const SIZE shown = t.FrameDipForTest(); auto before = t.OpacitiesForTest(when);
            t.ClockForTest(when); t.Show(spec(words[0] + L" " + words[0], true), page, [](bool) {}); t.ClockForTest({});
            auto after = t.OpacitiesForTest(when);
            std::vector<float> left(before), kept(after.begin(), after.end() - 1); left.erase(std::remove(left.begin(), left.end(), 0.f), left.end());
            bool same = left.size() == kept.size(); for (size_t i = 0; same && i < kept.size(); ++i) same = std::abs(left[i] - kept[i]) < .001f;
            std::printf("interrupted at %.0f %%: before", at * 100); for (float v : before) std::printf(" %.3f", v); std::printf(" / after"); for (float v : after) std::printf(" %.3f", v); std::printf("\n");
            Require(same && after.back() == 0, "interrupted: each content continues from its opacity on screen, the new one from 0");
            Require(t.FrameDipForTest().cx == shown.cx && t.FrameDipForTest().cy == shown.cy, "interrupted: the frame from its size on screen");
            t.Frame(t.MorphStartForTest() + Motion::Milliseconds(500));
        }
        // A title cut with « … »: its whole text in the tooltip.
        {   ContextToast::Spec s = spec(L"Disque plein", true); s.message = L"Impossible d’enregistrer la page « Cuivre — Wikipédia, l’encyclopédie libre » dans le dossier Téléchargements";
            t.Show(s, page, [](bool) {}); Require(t.TitleCutForTest() && t.TipForTest() == s.message + L". " + s.detail, "a title cut with « … »: the whole text as tooltip"); }
        // Same size: « en cours » → réussite, a 100 ms cross-fade, the frame does not move.
        t.Show(ContextToast::SavingSpec(.5f), page, [](bool) {}); t.Frame(t.MorphStartForTest() + Motion::Milliseconds(500));
        t.Update(ContextToast::PageSavedSpec(L"page.html"));
        const auto a50 = t.MorphAlphasForTest(t.MorphStartForTest() + Motion::Milliseconds(50));
        Require(t.FrameDipForTest().cx == 360 && t.FrameDipForTest().cy == 58 && std::abs(a50.first - .5f) < .02f && std::abs(a50.second - .5f) < .02f, "same size: 100 ms cross-fade, the frame still");
        // Progress alone (same look): no change drawn, as before.
        t.Show(ContextToast::SavingSpec(.2f), page, [](bool) {}); t.Frame(t.MorphStartForTest() + Motion::Milliseconds(500));
        t.Update(ContextToast::SavingSpec(.3f)); Require(!t.MorphingForTest(), "progress: updated in place");
        // Reduced motion: no spring, the new size at once and a 100 ms fade.
        t.SetReducedMotion(true); t.Show(ContextToast::BriefSpec(L"Lien copié", ContextToast::Icon::Link), page, [](bool) {});
        Require(t.FrameDipForTest().cx == t.SizeDip().cx && t.FrameDipForTest().cy == 40, "reduced motion: the new size at once");
        t.SetReducedMotion(false);
        t.Dispose();
    }
    // Adresse 17 (Designer 17/12): the bookmarks' toast in the C8 system. One line: 40 high at its text's width, the C8 button
    // 4 from the top and bottom, the ✕; its text at most 420, then « … » and the tooltip. An information wraps its reason at 420
    // and keeps its 6 s; a failure's button under the text, aligned on it.
    {
        ContextToast::Toast t; Require(t.Create(instance, owner, root), "bookmark line toast created");
        ContextToast::Spec s; s.automationId = L"BookmarkUndoToast"; s.icon = ContextToast::Icon::Trash; s.line = true; s.durationMs = 6000;
        s.message = L"Dossier « Projet Lisière » supprimé (6 favoris)"; s.action = TR(common_undo);
        t.Show(s, page, [](bool) {}); auto sz = t.SizeDip(); const auto a = t.ActionBoxForTest(), c = t.CloseBoxForTest(), lane = t.LaneForTest();
        Require(sz.cy == 40 && !t.TitleCutForTest() && std::abs(t.StatusLaneWidthForTest() - std::ceil(t.MessageWidthForTest())) < 1.01f, "one line: 40 high, at its text's width (the board: 459 for this one)");
        Require(a.top == 4 && a.bottom == 36 && std::abs(c.left - 10 - a.right) < .01f && std::abs(a.left - 10 - lane.right) < .01f && std::abs(lane.left - (1 + 12 + 16 + 10)) < .01f, "the C8 button 4 from the top and bottom, then the ✕");
        Require(t.Current().durationMs == 6000, "a removal keeps its 6 s");
        s.message = L"Dossier « " + std::wstring(80, L'x') + L" » supprimé (6 favoris)"; t.Show(s, page, [](bool) {});
        Require(t.TitleCutForTest() && !t.TipForTest().empty(), "a text over 420: « … » and the whole text as tooltip");
        RECT narrow = page; narrow.right = narrow.left + static_cast<LONG>(std::lround(360 * scale)); t.Show(s, narrow, [](bool) {});
        Require(t.SizeDip().cx <= 332, "a 360 page: the page less 2 x 14");
        ContextToast::Spec i; i.automationId = L"BookmarkNoticeToast"; i.icon = ContextToast::Icon::Info; i.wrap = true; i.durationMs = 6000;
        i.message = L"Rien n’a été déplacé"; i.detail = L"Ce favori a changé dans une autre fenêtre. Refaites le déplacement.";
        t.Show(i, page, [](bool) {}); sz = t.SizeDip();
        Require(sz.cx == 420 && t.LinesForTest() == 2 && sz.cy == 2 + 8 + 20 + 40 + 8 && t.Current().durationMs == 6000, "an information: its reason on 2 lines at 420, 78 high, gone after 6 s");
        ContextToast::Spec e = i; e.icon = ContextToast::Icon::Error; e.error = true; e.wrap = false; e.message = L"Favoris non enregistrés sur le disque";
        e.detail = L"Une autre fenêtre bloque le profil. Réessayez dans un instant."; e.action = TR(downloads_action_retry);
        t.Show(e, page, [](bool) {}); sz = t.SizeDip(); const auto b = t.ActionBoxForTest(), l2 = t.LaneForTest();
        Require(sz.cx == 420 && sz.cy == 118 && std::abs(b.left - l2.left) < .01f && t.Current().durationMs == 0, "a failure: 420 x 118, the button under the text aligned on it, stays");
        t.Dispose();
    }
    // --- QA toasts 17/12: a press while the notice changes size (Fenêtres 12). A press counts once the arriving content is
    // the one on screen (opacity >= 0.5) and its button is inside the frame where it is drawn; before, it is ignored; a press
    // begun on the old content never completes on the new one; a progress update keeps a press; keyboard and screen reader
    // alike; the hover follows a pointer at rest; the ✕'s tooltip asks to go above the notice.
    {
        using T = ContextToast::Toast; T t; Require(t.Create(instance, owner, root), "press toast created");
        int calls = 0, taken = 0; auto counted = [&](bool actioned) { ++calls; if (actioned) ++taken; };
        auto settle = [&] { t.ClockForTest({}); t.Frame(t.MorphStartForTest() + Motion::Milliseconds(600)); };
        auto brief = [&] { t.Show(ContextToast::BriefSpec(L"Lien copié", ContextToast::Icon::Link), page, [](bool) {}); settle(); };
        // When the arriving « Page enregistrée » takes a press: the first frame its button is both half visible and inside.
        brief(); t.Show(ContextToast::PageSavedSpec(L"page.html"), page, [](bool) {}); auto m0 = t.MorphStartForTest();
        int from = -1;
        for (int ms = 0; ms <= 600 && from < 0; ms += 5) { const auto at = m0 + Motion::Milliseconds(ms); t.Frame(at); if (t.TakesForTest(T::ActionHit, at)) from = ms; }
        std::printf("QA toasts: « Afficher » takes a press from %d ms (new content %.2f, frame %ld x %ld)\n", from, t.FadeInForTest(m0 + Motion::Milliseconds(from)), t.FrameDipForTest().cx, t.FrameDipForTest().cy);
        Require(from > 0 && t.FadeInForTest(m0 + Motion::Milliseconds(from)) >= .5f, "the button takes a press once half visible, not before");
        Require(from <= Downloads::DrawerMotion::fold.count(), "…before the change ends");
        // Early press (mouse), screen reader and keyboard before that point: ignored.
        brief(); calls = taken = 0; t.Show(ContextToast::PageSavedSpec(L"page.html"), page, counted); m0 = t.MorphStartForTest();
        const auto early = m0 + Motion::Milliseconds(30); t.Frame(early); t.ClockForTest(early);
        Require(t.FadeInForTest(early) < .5f, "30 ms: the new content under half visible");
        t.PressForTest(T::ActionHit); Require(t.PressedForTest() == 0 && GetCapture() != t.Window(), "early press: not taken (no press, no capture)");
        t.ReleaseForTest(T::ActionHit); t.ActivateForTest(T::ActionHit); t.KeyboardFocusForTest(); t.KeyForTest(VK_RETURN); t.KeyForTest(VK_SPACE);
        Require(calls == 0 && t.Visible(), "early press, screen reader, Entrée / Espace: ignored");
        // After the halfway point: taken, once.
        const auto late = m0 + Motion::Milliseconds(from); t.Frame(late); t.ClockForTest(late);
        t.PressForTest(T::ActionHit); Require(t.PressedForTest() == T::ActionHit, "after half: the press is taken");
        t.ReleaseForTest(T::ActionHit); t.PressForTest(T::ActionHit); t.ReleaseForTest(T::ActionHit); t.ActivateForTest(T::ActionHit);
        Require(calls == 1 && taken == 1, "after half: « Afficher » acts once");
        t.ClockForTest({}); t.HideNow();
        // A press begun on the old content, then the content changes size: dropped, capture released, no action.
        calls = taken = 0; t.Show(ContextToast::SaveFailedSpec(L"Disque plein"), page, counted); settle();
        t.PressForTest(T::ActionHit); Require(t.PressedForTest() == T::ActionHit && GetCapture() == t.Window(), "a press on « Réessayer »");
        t.Update(ContextToast::PageSavedSpec(L"page.html"));
        Require(t.MorphingForTest() && t.PressedForTest() == 0 && GetCapture() != t.Window(), "the content changes size and title: the press is dropped, capture released");
        settle(); t.ReleaseForTest(T::ActionHit); Require(calls == 0 && t.Visible(), "…its release on the new content does nothing");
        t.HideNow();
        // A pure progress update during a press: the press stays and completes.
        calls = taken = 0; t.Show(ContextToast::SavingSpec(.2f), page, counted); settle();
        t.PressForTest(T::ActionHit); t.Update(ContextToast::SavingSpec(.3f));
        Require(!t.MorphingForTest() && t.PressedForTest() == T::ActionHit, "progress update: the press is kept");
        t.ReleaseForTest(T::ActionHit); Require(calls == 1 && taken == 1, "…and « Annuler » acts");
        t.HideNow();
        // Keyboard: the focused button gone after an Update: Entrée does nothing.
        calls = taken = 0; t.Show(ContextToast::SaveFailedSpec(L"Disque plein"), page, counted); settle(); t.KeyboardFocusForTest();
        { ContextToast::Spec s = ContextToast::SaveFailedSpec(L"Le dossier Téléchargements est protégé en écriture"); s.action.clear(); t.Update(s); }
        settle(); t.KeyForTest(VK_RETURN); t.KeyForTest(VK_SPACE); Require(calls == 0 && t.Visible(), "the focused « Réessayer » gone: Entrée / Espace do nothing");
        t.BlurForTest(); t.HideNow();
        // Reduced motion: the new size at once, a 100 ms fade; the 0.5 rule holds.
        t.SetReducedMotion(true); brief(); calls = taken = 0; t.Show(ContextToast::PageSavedSpec(L"page.html"), page, counted); m0 = t.MorphStartForTest();
        t.Frame(m0 + Motion::Milliseconds(20)); t.ClockForTest(m0 + Motion::Milliseconds(20)); t.PressForTest(T::ActionHit); t.ReleaseForTest(T::ActionHit);
        Require(calls == 0, "reduced motion, 20 ms: ignored");
        t.Frame(m0 + Motion::Milliseconds(60)); t.ClockForTest(m0 + Motion::Milliseconds(60)); t.PressForTest(T::ActionHit); t.ReleaseForTest(T::ActionHit);
        Require(calls == 1 && taken == 1, "reduced motion, 60 ms (fade past half): taken once");
        t.ClockForTest({}); t.HideNow(); t.SetReducedMotion(false);
        // Interrupted change: a press on the arriving content, then a third content: dropped; the third one from 0 again.
        brief(); calls = taken = 0; t.Show(ContextToast::PageSavedSpec(L"page.html"), page, counted); m0 = t.MorphStartForTest();
        const auto mid = m0 + Motion::Milliseconds(from + 10); t.Frame(mid); t.ClockForTest(mid);
        t.PressForTest(T::ActionHit); Require(t.PressedForTest() == T::ActionHit, "interrupted: a press on the arriving « Afficher »");
        t.Update(ContextToast::SaveFailedSpec(L"Le disque est plein : libérez de la place puis réessayez"));
        Require(t.PressedForTest() == 0 && GetCapture() != t.Window() && t.MorphStartForTest() == mid, "interrupted: the press is dropped, the change starts again");
        t.ReleaseForTest(T::ActionHit); t.ActivateForTest(T::ActionHit); Require(calls == 0, "interrupted: the third content's « Réessayer » not triggered by it");
        int again = -1; for (int ms = 0; ms <= 600 && again < 0; ms += 5) { const auto at = mid + Motion::Milliseconds(ms); t.Frame(at); if (t.TakesForTest(T::ActionHit, at)) again = ms; }
        Require(again > 0 && t.FadeInForTest(mid + Motion::Milliseconds(again)) >= .5f, "interrupted: the new button waits for its own half");
        t.ClockForTest(mid + Motion::Milliseconds(again)); t.PressForTest(T::ActionHit); t.ReleaseForTest(T::ActionHit);
        Require(calls == 1 && taken == 1, "…then acts once");
        t.ClockForTest({}); t.HideNow();
        // The pointer at rest over where « Afficher » arrives: no hover while it takes no press, its hover once the change ends.
        brief(); t.Show(ContextToast::PageSavedSpec(L"page.html"), page, [](bool) {}); m0 = t.MorphStartForTest();
        t.Frame(m0 + Motion::Milliseconds(10)); t.ClockForTest(m0 + Motion::Milliseconds(10)); t.PointerRestForTest(T::ActionHit);
        Require(t.HoverForTest() == 0, "pointer at rest, 10 ms: no hover yet");
        t.ClockForTest({}); t.Frame(m0 + Motion::Milliseconds(600)); Require(!t.MorphingForTest() && t.HoverForTest() == T::ActionHit, "the change ends with the pointer still: « Afficher » lit");
        t.PointerAwayForTest(); t.HideNow();
        // The ✕'s tooltip asks for the notice's rect (to go above it); the text lane's does not.
        RECT above{}; std::wstring said; t.onTip = [&](RECT, const std::wstring& text) { said = text; above = t.TipAbove(); };
        { ContextToast::Spec s = ContextToast::SaveFailedSpec(L"Disque plein"); s.closeName = L"Fermer : le profil sera supprimé définitivement"; s.help = L"Le disque est plein : libérez de la place puis réessayez."; t.Show(s, page, [](bool) {}); settle();
          RECT card{}; GetWindowRect(t.Window(), &card);
          t.HoverCloseForTest(true); Require(said == s.closeName && EqualRect(&above, &card), "✕ tooltip: above the notice (its rect on screen)");
          t.HoverCloseForTest(false); t.HoverTextForTest(true); Require(said == s.help && IsRectEmpty(&above), "the text lane's tooltip: where it was (no « above »)");
          t.HoverTextForTest(false); }
        t.onTip = nullptr; t.Dispose();
    }
    // --- Tooltip (C5): never activates, never takes clicks, delay then neighbour instant.
    {
        Tooltip::Tip tip; Require(tip.Create(instance, owner, root), "tooltip created");
        // User request 2026-11-09: C5 surfaces take the canvas token (--color-browser-canvas #171717).
        Require(Tooltip::Layout::surface == 0x171717 && ShortcutsPanel::Layout::Surface == 0x17 && std::lround(Design::Surface::canvas * 255) == 0x17, "C5 tooltip + shortcuts panel on the canvas surface");
        Require(NativeUI::IsShadowless(tip.Window()) && Styled(tip.Window(), WS_EX_NOACTIVATE | WS_EX_TRANSPARENT), "tooltip shadowless + click-through");
        RECT target{page.left + 40, page.top - 40, page.left + 72, page.top - 8};
        tip.Hover({L"Recharger", L"Ctrl+R", L""}, target); Require(!tip.Visible() && tip.Pending(), "600 ms hover delay");
        auto wake = tip.NextWake(Motion::Now()); Require(wake.delay && wake.delay->count() > 500 && wake.delay->count() <= 600, "deadline wake, no 60 Hz polling");
        tip.Frame(Motion::Now() + Motion::Milliseconds(650)); Require(tip.Visible(), "appears after the delay");
        Require(tip.SizeDip().cy == 28, "single line 28 DIP");
        RECT r{}; GetWindowRect(tip.Window(), &r);
        const POINT expect = TooltipPlacement::Place(target, {r.right - r.left, r.bottom - r.top}, PopupKit::WorkArea(target), static_cast<int>(std::lround(6 * scale)), static_cast<int>(std::lround(8 * scale))).at;
        Require(r.left == expect.x && r.top == expect.y, "placed by TooltipPlacement::Place in the monitor work area");
        // User request 2026-11-20: centred on the target (the arithmetic: tests/tooltip_placement_test.cpp).
        Require(std::abs((r.left + r.right) - (target.left + target.right)) <= 1 || r.left == PopupKit::WorkArea(target).left + std::lround(8 * scale), "tooltip centred on its target");
        tip.Hover({L"Copier le lien", L"", L""}, target); Require(tip.Visible(), "neighbour: instant");
        tip.Hide(); tip.Frame(Motion::Now() + Motion::Milliseconds(200)); Require(!tip.Visible(), "fades out");
        tip.Hover({L"Précédent", L"Alt+←", L"Clic droit ou maintien pour l'historique"}, target); Require(tip.Visible(), "within 300 ms of the last: instant");
        Require(tip.SizeDip().cy == 2 + 12 + 20 + 4 + 20, "header + detail (Paper EST-0: 58)");
        Require(tip.RenderForTest(root, (root + L"/build/sandbox/render_tooltip_detail.png").c_str(), 192), "tooltip renders (PNG)");
        tip.HideNow(); tip.Show(L"Respecter la casse", L"Alt+C", target); Require(tip.Visible(), "keyboard focus: immediate");
        Require(GetForegroundWindow() != tip.Window(), "never activates");
        tip.Dispose();
    }
    // --- Panel hover tips (Tooltip::Tools: history, downloads, settings, suggestions): the C5 tip, centred.
    {
        RECT work{}; SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        HWND panel = CreateWindowExW(WS_EX_TOOLWINDOW, L"LisiereBTestOwner", L"panel", WS_POPUP, work.left + 200, work.top + 100, 400, 300, nullptr, nullptr, instance, nullptr);
        Require(panel != nullptr, "panel window");
        Tooltip::Tools tools; Require(tools.Create(instance, panel, root) && static_cast<bool>(tools), "tools created (subclass + C5 tip)");
        tools.Clear(); tools.Add(7, {300, 12, 330, 42}, L"Fermer"); tools.Add(8, {20, 12, 50, 42}, L"Retour");
        Require(tools.CountForTest() == 2, "two tools");
        SendMessageW(panel, WM_MOUSEMOVE, 0, MAKELPARAM(310, 20));
        Require(tools.CurrentForTest() == 7 && tools.TipForTest().Pending() && !tools.TipForTest().Visible(), "hover: the toolbar's 600 ms delay");
        tools.TipForTest().Frame(Motion::Now() + Motion::Milliseconds(650)); Require(tools.TipForTest().Visible(), "appears after the delay");
        RECT r{}; GetWindowRect(tools.TipForTest().Window(), &r);
        const int anchorCentre = work.left + 200 + 315;
        Require(std::abs((r.left + r.right) / 2 - anchorCentre) <= 1, "panel tip centred on its button");
        Require(r.top == work.top + 100 + 42 + PopupKit::Px(panel, 6), "6 DIP under the button");
        SendMessageW(panel, WM_MOUSEMOVE, 0, MAKELPARAM(30, 20)); Require(tools.CurrentForTest() == 8 && tools.TipForTest().Visible(), "neighbour button: instant");
        SendMessageW(panel, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(30, 20)); tools.TipForTest().Frame(Motion::Now() + Motion::Milliseconds(200));
        Require(!tools.TipForTest().Visible(), "a click dismisses it");
        SendMessageW(panel, WM_MOUSEMOVE, 0, MAKELPARAM(31, 21)); Require(!tools.TipForTest().Pending() && !tools.TipForTest().Visible(), "stays dismissed on the same button");
        SendMessageW(panel, WM_MOUSEMOVE, 0, MAKELPARAM(200, 200)); Require(tools.CurrentForTest() == 0, "off the buttons: no tool");
        tools.Dispose(); DestroyWindow(panel);
    }
    // --- Full-screen hint (C6/C7).
    {
        FullscreenHint::Hint hint; Require(hint.Create(instance, owner, root), "hint created");
        Require(NativeUI::IsShadowless(hint.Window()) && Styled(hint.Window(), WS_EX_NOACTIVATE | WS_EX_TRANSPARENT), "hint shadowless + click-through");
        RECT monitor{-6000, -6000, -6000 + 1180, -6000 + 815};
        hint.Show(monitor, true, L"youtube.com"); Require(hint.Visible() && hint.CurrentCopy().strong == L"youtube.com" && hint.CurrentCopy().key == L"Échap", "page variant names the origin");
        hint.Frame(Motion::Now() + Motion::Milliseconds(400)); RECT r{}; GetWindowRect(hint.Window(), &r);
        Require(r.top == monitor.top + static_cast<LONG>(std::lround(24 * scale)) && std::abs((r.left + r.right) / 2 - (monitor.left + monitor.right) / 2) <= 1, "centred 24 DIP from the top");
        hint.Frame(Motion::Now() + Motion::Milliseconds(3300)); hint.Frame(Motion::Now() + Motion::Milliseconds(3600)); Require(!hint.Visible(), "leaves after 3 s");
        hint.Show(monitor, false); Require(hint.CurrentCopy().key == L"F11", "F11 variant");
        hint.Show(monitor, true, L"jeu.exemple.fr", true); Require(hint.CurrentCopy().prefix == L"Maintenez", "locked keyboard: hold Échap");
        hint.SetHoldProgress(.6f); hint.PaintForTest(); Require(hint.RenderForTest(root, (root + L"/build/sandbox/render_fullscreen_locked.png").c_str(), 192), "hint renders (PNG)"); hint.Frame(Motion::Now() + Motion::Milliseconds(5000)); Require(hint.Visible(), "stays while Échap is held");
        // QA Fenêtres 11: every change starts from what is on screen (no jump to 0 or to 1).
        hint.HideNow(); hint.Show(monitor, false); hint.Frame(Motion::Now() + Motion::Milliseconds(400));
        Require(hint.AlphaForTest() > .99f && hint.SlideForTest() < .01f, "11: in place");
        hint.Hide(); hint.Frame(Motion::Now() + Motion::Milliseconds(100));
        {   const float a = hint.AlphaForTest(); Require(a > .3f && a < .7f, "11: half faded out");
            hint.Show(monitor, true, L"video.example");
            Require(hint.Visible() && std::fabs(hint.AlphaForTest() - a) < .05f && hint.SlideForTest() < .01f, "11 (a): shown again while it fades out: from its opacity, no new slide");
            hint.Frame(Motion::Now() + Motion::Milliseconds(40)); Require(hint.AlphaForTest() > a + .1f && hint.SlideForTest() < .01f, "11 (a): and up from there"); }
        hint.HideNow(); hint.Show(monitor, false); hint.Frame(Motion::Now() + Motion::Milliseconds(40));
        {   const float a = hint.AlphaForTest(), s = hint.SlideForTest(); Require(a > .3f && a < .9f && s > .5f, "11: entering");
            hint.Show(monitor, false);
            Require(std::fabs(hint.AlphaForTest() - a) < .01f && std::fabs(hint.SlideForTest() - s) < .01f, "11 (c): shown again while it enters: the entry goes on, no jump to its place");
            hint.Hide(); hint.Frame(Motion::Now() + Motion::Milliseconds(1));
            Require(hint.LeavingForTest() && hint.AlphaForTest() <= a + .01f && hint.AlphaForTest() > a - .1f && std::fabs(hint.SlideForTest() - s) < .01f, "11 (b): hidden while it enters: fades from where it is, never up to full");
            hint.Frame(Motion::Now() + Motion::Milliseconds(static_cast<int>(200 * a) + 20)); Require(!hint.LeavingForTest() && !hint.Visible(), "11 (b): gone at the 200 ms pace"); }
        // QA Fenêtres 1: the pointer at the top brings it back (Paper p-V-0 « QC Fenêtres 1 »).
        {   hint.HideNow(); hint.Show(monitor, false); hint.HideNow(); const auto t0 = Motion::Now(); const POINT top{monitor.left + 300, monitor.top + 1};
            const auto at = [&](int ms) { return t0 + Motion::Milliseconds(ms); };
            const LONG nearY = static_cast<LONG>(std::lround(60 * scale)), farY = static_cast<LONG>(std::lround(200 * scale));
            hint.Pointer(top, false, true, at(0)); hint.Pointer(top, false, true, at(400)); Require(!hint.Visible(), "1: nothing while not watching (not full screen)");
            hint.Watch(true); Require(hint.Watching(), "1: watching");
            hint.Pointer(top, false, true, at(0)); hint.Pointer({top.x + 400, top.y + 2}, false, true, at(250)); Require(!hint.Visible(), "1: not before 300 ms");
            hint.Pointer({top.x + 200, top.y}, false, true, at(320)); Require(hint.Visible() && hint.CurrentCopy().key == L"F11", "1: back after 300 ms in the top band, moving inside it");
            hint.Pointer({top.x, monitor.top + nearY}, false, true, at(5000)); hint.Frame(at(5010)); Require(hint.Visible() && hint.AlphaForTest() > .99f, "1: stays while the pointer is within 88 DIP of the top (no 3 s limit)");
            hint.Pointer({top.x, monitor.top + farY}, false, true, at(5100)); hint.Frame(at(5550)); Require(hint.Visible(), "1: still there under 600 ms after the pointer left");
            hint.Frame(at(5650)); Require(hint.LeavingForTest(), "1: leaves 600 ms after the pointer left");
            hint.Frame(at(5750)); const float a = hint.AlphaForTest(); Require(a > .3f && a < .7f, "1: fading out (200 ms, linear)");
            hint.Pointer({top.x, monitor.top + nearY}, false, true, at(5760)); Require(hint.Visible() && std::fabs(hint.AlphaForTest() - a) < .05f, "1: the pointer back while it fades: from its opacity");
            hint.HideNow(); hint.Pointer(top, false, true, at(6000)); hint.Pointer(top, false, true, at(6400)); Require(hint.Visible(), "1: again");
            hint.HideNow(); hint.Pointer(top, true, true, at(7000)); hint.Pointer(top, true, true, at(7400)); Require(!hint.Visible(), "1: not while a mouse button is held (a click, a drag)");
            hint.Pointer(top, false, false, at(7500)); hint.Pointer(top, false, false, at(7900)); Require(!hint.Visible(), "1: not while another window is in front");
            const POINT beside{monitor.right + 10, monitor.top + 1}; hint.Pointer(beside, false, true, at(8000)); hint.Pointer(beside, false, true, at(8400)); Require(!hint.Visible(), "1: not from another monitor");
            hint.Pointer(top, false, true, at(8500)); hint.Pointer({top.x, monitor.top + farY}, false, true, at(8600)); hint.Pointer(top, false, true, at(8700)); hint.Pointer(top, false, true, at(8900)); Require(!hint.Visible(), "1: a quick pass through the band does nothing");
            hint.Watch(false); hint.Pointer(top, false, true, at(9000)); hint.Pointer(top, false, true, at(9400)); Require(!hint.Visible() && !hint.Watching(), "1: nothing once full screen is left"); }
        // QA Fenêtres 1 (B): « Quitter le plein écran » at the end of the F11 pill (Paper p-V-0 « QC Fenêtres 1 »).
        {   HWND exitWindow = hint.ExitWindowForTest(); int exits = 0, pages = 0; hint.SetActions([&] { ++exits; }, [&] { ++pages; });
            Require(exitWindow && Styled(exitWindow, WS_EX_NOACTIVATE) && !Styled(exitWindow, WS_EX_TRANSPARENT) && Styled(hint.Window(), WS_EX_TRANSPARENT), "1B: only the button takes the mouse, the pill lets clicks through, nothing activates");
            hint.HideNow(); hint.Show(monitor, true, L"video.example"); hint.Frame(Motion::Now() + Motion::Milliseconds(400));
            Require(!IsWindowVisible(exitWindow), "1B: no button on the video « Échap » pill");
            hint.HideNow(); hint.Show(monitor, false); hint.Frame(Motion::Now() + Motion::Milliseconds(400));
            const auto box = hint.ExitBoxForTest();
            Require(box.right - box.left == 32 && box.bottom - box.top == 32 && box.top == 4 && std::fabs(hint.WidthDip() - 1 - 4 - box.right) < .01f, "1B: button 32 x 32, centred in the 40, padding 4 on the right");
            RECT er{}, pr{}; GetWindowRect(exitWindow, &er); GetWindowRect(hint.Window(), &pr); const RECT want = hint.ExitRectForTest();
            Require(IsWindowVisible(exitWindow) && EqualRect(&er, &want) && er.left > pr.left && er.right <= pr.right && er.top > pr.top && er.bottom < pr.bottom, "1B: the mouse window lies on the drawn button, inside the pill");
            const auto node = hint.ExitNode();
            Require(node.role == Accessibility::Role::Button && node.name == TR(fullscreen_exit) && node.accelerator == L"F11" && node.focusable, "1B: screen reader: a button, « Quitter le plein écran », shortcut F11");
            const LPARAM inside = MAKELPARAM(10, 10), outside = MAKELPARAM(static_cast<WORD>(std::lround(200 * scale)), 10);
            SendMessageW(exitWindow, WM_MOUSEMOVE, 0, inside); Require(hint.TipForTest().Pending() && !hint.TipForTest().Visible(), "1B: tooltip after the 600 ms rest, not at once");
            hint.TipForTest().Frame(Motion::Now() + Motion::Milliseconds(700));
            Require(hint.TipForTest().Visible() && hint.TipForTest().Current().label == TR(fullscreen_exit) && hint.TipForTest().Current().shortcut == L"F11", "1B: tooltip « Quitter le plein écran » + F11 (its place: tests/fullscreen)");
            SendMessageW(exitWindow, WM_LBUTTONDOWN, MK_LBUTTON, inside); Require(exits == 0, "1B: nothing on press");
            hint.Frame(Motion::Now() + Motion::Milliseconds(10000)); Require(hint.Visible(), "1B: the hint stays while the button is held");
            SendMessageW(exitWindow, WM_MOUSEMOVE, MK_LBUTTON, outside); SendMessageW(exitWindow, WM_LBUTTONUP, 0, outside); Require(exits == 0, "1B: released off the button: nothing");
            SendMessageW(exitWindow, WM_MOUSEMOVE, 0, inside); SendMessageW(exitWindow, WM_LBUTTONDOWN, MK_LBUTTON, inside); SendMessageW(exitWindow, WM_LBUTTONUP, 0, inside); Require(exits == 1, "1B: full screen left on release");
            hint.ExitHoverForTest(true); hint.Frame(Motion::Now() + Motion::Milliseconds(400)); hint.PaintForTest();
            Require(hint.RenderForTest(root, (root + L"/build/sandbox/render_fullscreen_f11_exit_hover.png").c_str(), 192), "1B: F11 pill with its button (hover) renders (PNG)");
            hint.ExitHoverForTest(false); hint.Frame(Motion::Now() + Motion::Milliseconds(400)); hint.PaintForTest();
            Require(hint.RenderForTest(root, (root + L"/build/sandbox/render_fullscreen_f11_exit.png").c_str(), 192), "1B: F11 pill with its button (rest) renders (PNG)");
            Require(!hint.FocusExit(), "1B: F6 does nothing while not full screen (not watching)");
            hint.Watch(true); hint.HideNow();
            const bool focused = hint.FocusExit(); Require(focused && hint.Visible() && hint.ExitHasFocus(), "1B: F6 brings the hint back with the keyboard on the button");
            if (focused) {
                Require(hint.TipForTest().Visible(), "1B: keyboard focus shows the tooltip at once");
                hint.Frame(Motion::Now() + Motion::Milliseconds(60000)); Require(hint.Visible(), "1B: stays while the button has the keyboard");
                SendMessageW(exitWindow, WM_KEYDOWN, VK_RETURN, 0); Require(exits == 2, "1B: Entrée leaves full screen");
                SendMessageW(exitWindow, WM_KEYDOWN, VK_SPACE, 0); Require(exits == 3, "1B: Espace too");
                SendMessageW(exitWindow, WM_KEYDOWN, VK_ESCAPE, 0); Require(pages == 1, "1B: Échap gives the keyboard back to the page"); }
            hint.Watch(false); hint.HideNow(); hint.SetActions(nullptr, nullptr); }
        hint.Dispose();
    }
    // --- Shortcuts panel (C5 Ctrl+/).
    {
        ShortcutsPanel::Panel panel; Require(panel.Create(instance, owner, root), "panel created");
        Require(NativeUI::IsShadowless(panel.Window()), "panel shadowless");
        int closed = 0; panel.SetClosed([&] { ++closed; });
        panel.Show(page); const int all = panel.VisibleRowCount(); Require(panel.Visible() && all >= 25, "real shortcuts listed");
        SetWindowTextW(panel.FilterEdit(), L"echap"); Require(panel.VisibleRowCount() == 0, "filter narrows (no « Échap » shortcut row)");
        SetWindowTextW(panel.FilterEdit(), L"ONGLET"); Require(panel.VisibleRowCount() > 0 && panel.VisibleRowCount() < all, "case-insensitive filter");
        SetWindowTextW(panel.FilterEdit(), L"precedent"); Require(panel.VisibleRowCount() >= 1, "accent-insensitive filter");
        panel.PaintForTest(); SetWindowTextW(panel.FilterEdit(), L"");
        Require(panel.RenderForTest(root, (root + L"/build/sandbox/render_shortcuts.png").c_str(), 192), "shortcuts panel renders (PNG)");
        Require(panel.KeyForTest(VK_ESCAPE) && closed == 1 && !panel.Visible(), "Échap closes once");
        panel.Hide(); Require(closed == 1, "Hide() never notifies");
        panel.Dispose();
    }
    DestroyWindow(owner);
}

int main() {
    BridgeTests();
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    InitCommonControls();
    wchar_t cwd[MAX_PATH]{}; GetCurrentDirectoryW(MAX_PATH, cwd);
    for (auto* name : FontFiles) AddFontResourceExW((std::wstring(cwd) + L"\\assets\\fonts\\" + name).c_str(), FR_PRIVATE, nullptr);
    NativeTests(GetModuleHandleW(nullptr), cwd);
    std::printf("PASS debug sandbox + B components: %d checks (allowlist, token, JSON, escaping, catalogue, find bar, toasts, tooltip, full-screen hint, shortcuts panel)\n", checks);
    CoUninitialize();
    return 0;
}
