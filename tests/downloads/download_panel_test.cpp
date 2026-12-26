// Download history: model checks + offscreen renders of the popover states.
// Usage: download_panel_test.exe <repo root> <output folder>
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <sstream>
#include "../../src/download-panel.h"

using namespace NativeChrome;
using namespace NativeChrome::Downloads;
static int failures = 0;
static void Expect(bool ok, const char* what) { if (!ok) { std::fprintf(stderr, "FAIL %s\n", what); ++failures; } }

// Engine state → row (the bug: a download the engine holds after its last byte stayed « 100 % » forever).
static void HeldChecks() {
    using namespace Engine;
    Expect(MapEngineState(Completed, 0, false) == State::Completed && MapEngineState(InProgress, 0, false) == State::InProgress && MapEngineState(InProgress, 0, true) == State::Paused, "engine states: completed, in progress, paused by the user");
    Expect(MapEngineState(Interrupted, ReasonUserPaused, false) == State::Paused && MapEngineState(Interrupted, ReasonUserCanceled, false) == State::Cancelled, "engine interrupts: paused, cancelled");
    Expect(MapEngineState(Interrupted, 10, false) == State::Failed && MapEngineState(Interrupted, 1, false) == State::Failed, "engine interrupts: anything else fails (blocked reasons keep the B07 path)");
    const std::int64_t mb = 57430695;
    // The card only on a real hold (the false « À confirmer » for every download on a slow machine was the bug).
    // H(full since, marked since, insecure, markable): every byte in, in progress, not paused.
    auto H = [&](std::int64_t full, std::int64_t marked, bool insecure, bool markable) { return HeldReason(InProgress, mb, mb, false, full, marked, insecure, markable); };
    Expect(H(-1, -1, false, true) == HeldBy::None && H(MarkedFallbackMs - 1, -1, false, true) == HeldBy::None, "no zone mark yet, the engine's pass still runs: no card, however long below the fallback (measured: a slow reputation completes by itself at 16 s)");
    Expect(H(2500, MarkGraceMs - 1, false, true) == HeldBy::None && H(2500, MarkGraceMs, false, true) == HeldBy::Mark && H(240000, 200000, false, true) == HeldBy::Mark, "the zone mark there (its pass over) and still in progress past the grace: a real hold (measured: a finished download completes within 15 ms of its mark)");
    Expect(H(HoldGraceMs - 1, -1, true, true) == HeldBy::None && H(HoldGraceMs, -1, true, true) == HeldBy::Insecure, "an insecure source in progress past the grace: a real hold at once (measured: never a mark)");
    Expect(H(UnmarkedFallbackMs - 1, -1, false, false) == HeldBy::None && H(UnmarkedFallbackMs, -1, false, false) == HeldBy::Fallback, "no mark can ever come (no streams, policy): the card after the fallback");
    Expect(H(MarkedFallbackMs, -1, false, true) == HeldBy::Fallback && UnmarkedFallbackMs > 16000 && MarkedFallbackMs > UnmarkedFallbackMs, "a mark could come but never did: the card after the long fallback (never a row stuck at 100 %); both past the 16 s reputation timeout");
    Expect(HeldReason(Completed, mb, mb, false, 240000, 200000, true, true) == HeldBy::None && HeldReason(Interrupted, mb, mb, false, 240000, 200000, true, true) == HeldBy::None, "a completed or interrupted download is never held");
    Expect(HeldReason(InProgress, mb - 1, mb, false, 240000, 200000, true, true) == HeldBy::None && HeldReason(InProgress, 5, 0, false, 240000, 200000, true, true) == HeldBy::None && HeldReason(InProgress, mb, mb, true, 240000, 200000, true, true) == HeldBy::None, "missing bytes, unknown size or a user pause: never held");
    Expect(HeldForDecision(InProgress, mb, mb, false, 2500, 1500, false, true) && !HeldForDecision(InProgress, mb, mb, false, 2500, -1, false, true), "HeldForDecision is HeldReason != None");
    Item held; held.state = State::InProgress; held.held = true;
    Expect(ActionsFor(held).first == Action::Discard && ActionsFor(held).second == Action::Keep, "held actions: Supprimer, Conserver");
    // The Designer's states (2026-11-26): each hold kind has its sentence; checking: « Vérification… », Cancel without Pause.
    Expect(HeldBodyId(HeldBy::Mark) == I18n::Id::downloads_held_body && HeldBodyId(HeldBy::None) == I18n::Id::downloads_held_body, "SmartScreen's hold (the zone mark) keeps its sentence");
    {   // QA 16/12 Téléchargements 15: the sentence names the button (« Conserver » / « Keep »).
        const auto language = I18n::Current();
        I18n::SetForProcess(I18n::Locale::Fr); const std::wstring fr = TR(downloads_held_body);
        I18n::SetForProcess(I18n::Locale::En); const std::wstring en = TR(downloads_held_body);
        I18n::SetForProcess(language);
        Expect(fr.find(L"Conservez-le seulement si vous faites confiance au site.") != std::wstring::npos && fr.find(L"Gardez") == std::wstring::npos && en.find(L"Keep it only if you trust the site.") != std::wstring::npos, "held card: « Conservez-le » / « Keep it », as its « Conserver » / « Keep » button");
    }
    Expect(HeldBodyId(HeldBy::Insecure) == I18n::Id::downloads_held_body_insecure && HeldBodyId(HeldBy::Fallback) == I18n::Id::downloads_held_body_unchecked, "an insecure hold and the fallback hold have their own sentences");
    Item insecure = held; insecure.heldBy = HeldBy::Insecure; insecure.total = insecure.received = 2048; Item unchecked = insecure; unchecked.heldBy = HeldBy::Fallback;
    Expect(DownloadsUI::AccessibleStatus(insecure) == TRF(downloads_held_status, Bytes(2048, 0)) + L". " + TR(downloads_held_body_insecure), "accessible status of an insecure hold: « status. its sentence »");
    Expect(DownloadsUI::AccessibleStatus(unchecked).find(TR(downloads_held_body_unchecked)) != std::wstring::npos && DownloadsUI::AccessibleStatus(unchecked).find(TR(downloads_held_body)) == std::wstring::npos, "accessible status of the fallback hold: its own sentence, never SmartScreen's");
    Item checking; checking.state = State::InProgress; checking.checking = true; checking.received = checking.total = 2048;
    Expect(ActionsFor(checking).first == Action::None && ActionsFor(checking).second == Action::Cancel, "checking: no Pause, Cancel kept in its place");
    Expect(DownloadsUI::AccessibleStatus(checking) == TR(downloads_state_checking) && std::wcscmp(TR(downloads_state_checking), L"Checking…") == 0, "checking: the row reads « Checking… » (English process)");
    Item both = checking; both.held = true;
    Expect(ActionsFor(both).first == Action::Discard && ActionsFor(both).second == Action::Keep, "a held row is never shown as checking");
    Item receiving; receiving.state = State::InProgress; receiving.received = 1024; receiving.total = 2048;
    Expect(ActionsFor(receiving).first == Action::Pause && ActionsFor(receiving).second == Action::Cancel && DownloadsUI::AccessibleStatus(receiving) == Bytes(1024, 2048), "receiving bytes: unchanged (Pause, Cancel, the bytes)");
    Expect(std::wcscmp(IconFor(Action::Discard), L"trash") == 0 && std::wcscmp(IconFor(Action::Keep), L"check") == 0, "held actions' drawer glyphs");
    // Popover: the card takes its row's place, 20 from neighbouring tiles; « View all » 16 under the last element.
    std::vector<Item> list(3); list[1].state = State::InProgress; list[1].held = true;
    const float card = HeldCard::Height(72);
    auto slots = DownloadsUI::PopoverSlots(list, card);
    Expect(slots.size() == 4 && slots[0].height == 0 && slots[1].height == card && slots[1].top == 16 + 32 + 20 && slots[2].top == slots[1].top + card + 20 && slots[3].top == slots[2].top + 32 + 16, "popover: card spacing");
    Expect(DownloadsUI::PopoverHeight(slots) == slots[3].top + 16 + 16, "popover height follows the card");
    auto plain = DownloadsUI::PopoverSlots(list);
    Expect(plain[1].height == 0 && plain[1].top == 64, "without a measured card the held row is a plain row");
    Expect(HeldCard::Button(0, card, 0).right + HeldCard::buttonGap == HeldCard::Button(0, card, 1).left && HeldCard::Button(0, card, 1).right == HeldCard::right - HeldCard::inset && HeldCard::Button(0, card, 0).bottom == card - HeldCard::inset, "card buttons: two equal halves, 12 inside");
}

// A file removed while the engine checks or holds it (measured with EICAR: the antivirus removes it, the engine keeps the
// download « in progress, every byte in » with no file): « Retiré pendant l’analyse », the Designer's row.
static void RemovedChecks() {
    Expect(RemovedConfirmMs == 500, "removed: confirmed by two looks 500 ms apart");
    Expect(!RemovedDuringCheck(false, true, 60000, false), "removed: never when the file was not seen at its path first (not written yet)");
    Expect(!RemovedDuringCheck(true, true, -1, false) && !RemovedDuringCheck(true, true, RemovedConfirmMs - 1, false) && RemovedDuringCheck(true, true, RemovedConfirmMs, false), "removed: gone at two looks 500 ms apart (a rename or a slow disk is not a removal)");
    Expect(!RemovedDuringCheck(true, false, 5000, false), "removed: not when the file is back at its path");
    Expect(!RemovedDuringCheck(true, true, 5000, true), "removed: never on a download we keep ourselves (« Conserver » moves names)");
    Expect(Engine::Verdict(Engine::ReasonFileMalicious) && Engine::Verdict(Engine::ReasonFileSecurityCheckFailed) && Engine::Verdict(Engine::ReasonFileBlockedByPolicy) && !Engine::Verdict(Engine::ReasonUserCanceled) && !Engine::Verdict(0),
           "removed: the engine's own verdicts (dangerous, scan failed, policy) win; our own cancel is not one");
    Item row; row.id = 7; row.path = L"C:\\Users\\a\\Downloads\\setup.exe"; row.state = State::Failed; row.canResume = false; row.total = row.received = 68;
    row.reason = ReasonCode(I18n::Id::download_removed_during_check);
    Expect(GeneratedReason(row.reason) && *GeneratedReason(row.reason) == I18n::Id::download_removed_during_check && RemovedDuringCheckRow(row), "removed: stored as a stable code in the history (« @download_removed_during_check »)");
    const auto actions = ActionsFor(row);
    Expect(actions.first == Action::None && actions.second == Action::Remove, "removed: only the remove cross (no Conserver, no Ouvrir, no Réessayer)");
    row.canResume = true;
    Expect(ActionsFor(row).first == Action::Retry, "(control: a resumable failure would offer Retry; the removed row is never resumable)");
    row.canResume = false;
    const auto language = I18n::Current();   // the checks after these keep the process language they found
    for (auto lang : {I18n::Locale::Fr, I18n::Locale::En}) {
        I18n::SetForProcess(lang);
        const std::wstring want = lang == I18n::Locale::En ? L"Removed during the scan" : L"Retiré pendant l’analyse";
        Expect(FailureText(row.reason) == want && DownloadsUI::AccessibleStatus(row) == want, lang == I18n::Locale::En ? "removed: the row and UI Automation read « Removed during the scan »" : "removed: the row and UI Automation read « Retiré pendant l’analyse »");
        Expect(FailureText(row.reason).find(TR(downloads_failed)) == std::wstring::npos && FailureText(row.reason).find(L"·") == std::wstring::npos, "removed: its own status line, no « Échec · » nor « Bloqué · » prefix");
        Expect(std::wcscmp(IconFor(Action::Remove), L"close") == 0 && std::wcscmp(TipFor(Action::Remove), TR(downloads_action_remove)) == 0, "removed: its cross is the existing Remove (the hover cross of the other finished rows)");
    }
    I18n::SetForProcess(language);
}
// « Conserver » (the bug: the kept file vanished. Measured on WebView2 158: after a cancel the engine removes its file by
// name when its own pass on the file ends, seconds late when that pass still ran, sometimes after the file was given back).
static void KeepChecks() {
    using namespace Keep;
    const int InP = Engine::InProgress, Int = Engine::Interrupted, Done = Engine::Completed;
    Expect(PathState(false, 2, false) == At::Gone && PathState(false, 3, false) == At::Gone, "keep: the engine's file is gone only when its name is not found");
    Expect(PathState(false, 5, false) == At::Pending && PathState(false, 32, false) == At::Pending && PathState(true, 0, false) == At::Pending, "keep: a name still listed that cannot be opened (removal pending) is not gone");
    Expect(PathState(true, 0, true) == At::Left, "keep: a file that opens at the path");
    // Before the cancel: the engine is let go only once its own pass on the file is over (its zone mark), or at the cap.
    Expect(BeforeCancel(InP, 0, false, 0) == Before::Wait && BeforeCancel(InP, 0, false, PassCapMs - 1) == Before::Wait, "keep: no cancel while the engine's own pass still runs (no zone mark yet)");
    Expect(BeforeCancel(InP, 0, true, 0) == Before::Cancel && BeforeCancel(InP, 0, false, PassCapMs) == Before::Cancel, "keep: the cancel once the zone mark is there, or at the cap");
    Expect(PassCapMs >= 10000, "keep: the cap is past the late removals measured (up to 9.3 s)");
    Expect(BeforeCancel(Done, 0, false, 10) == Before::Ended, "keep: the engine finished it by itself: an ordinary finished download");
    Expect(BeforeCancel(Int, 6, true, 10) == Before::Ended && BeforeCancel(Int, 8, false, 10) == Before::Ended && BeforeCancel(Int, 9, false, 10) == Before::Ended, "keep: the engine blocked it (malicious, policy, check failed): its verdict stands, nothing is kept");
    Expect(BeforeCancel(Int, Engine::ReasonUserCanceled, false, 10) == Before::LetGo && BeforeCancel(Int, Engine::ReasonUserShutdown, false, 10) == Before::LetGo, "keep: the engine let go without a verdict (closed tab, shutdown): the path is watched as after our cancel");
    // After the cancel: no short limit before the first removal, each removal undone, our name kept for the guard.
    Expect(Look(false, At::Left, 0, GuardMarkedMs) == Next::Wait && Look(false, At::Pending, 0, GuardMarkedMs) == Next::Wait, "keep: the engine's file still there: wait (no limit), our name holds the bytes");
    Expect(Look(false, At::Gone, 0, GuardMarkedMs) == Next::GiveBack && Look(true, At::Gone, 30000, GuardMarkedMs) == Next::GiveBack, "keep: every removal of the path is undone at once, the first and any later one");
    Expect(Look(true, At::Left, 0, GuardMarkedMs) == Next::Guard && Look(true, At::Left, GuardMarkedMs - 1, GuardMarkedMs) == Next::Guard && Look(true, At::Left, GuardMarkedMs, GuardMarkedMs) == Next::Settle, "keep: our name goes only after the guard since the last give-back");
    Expect(Look(true, At::Pending, GuardMarkedMs - 1, GuardMarkedMs) == Next::Guard, "keep: a pending removal during the guard is waited for");
    Expect(GuardMs(true) == GuardMarkedMs && GuardMs(false) == GuardForcedMs && GuardMarkedMs >= 60000 && GuardForcedMs > GuardMarkedMs, "keep: 60 s of guard, longer when the cap forced the cancel");
    Expect(LookAfterMs(1) == StepMs && LookAfterMs(600) == 1000, "keep: looked at every 100 ms, then once a second after a minute");
    Expect(EngineStub(0, 49667) && !EngineStub(0, 0) && !EngineStub(10, 49667) && !EngineStub(-1, 49667), "keep: only an empty file where our bytes are not empty is the engine's leftover (never a file with content)");
    Expect(AtExit(false, At::Gone, false) == Exit::NextStart && AtExit(false, At::Left, false) == Exit::NextStart && AtExit(false, At::Left, true) == Exit::NextStart, "keep at exit: the engine still up (another window of this profile) or crashed: our name stays for the next start, whatever the path");
    Expect(AtExit(true, At::Gone, false) == Exit::GiveBackThenSettle && AtExit(true, At::Left, true) == Exit::GiveBackThenSettle, "keep at exit: the engine ended cleanly, its file removed (or an empty file left): given back from our name, then settled");
    Expect(AtExit(true, At::Left, false) == Exit::Settle, "keep at exit: the engine ended cleanly, the file in place (its removal undone, or never possible): settled");
    Expect(AtExit(true, At::Pending, false) == Exit::NextStart, "keep at exit: a removal pending at the path: the next start's sweep");
    Expect(ExitWaitMs == 5000, "keep at exit: the engine's end waited for 5 s at most");
    Expect(InsecureSource(L"http://insecure.test:8080/a.exe") && InsecureSource(L"HTTP://Example.org/x") && InsecureSource(L"http://user@files.example/x.bin"), "keep: a plain http file from another host is an insecure-download hold");
    Expect(!InsecureSource(L"https://example.org/a.exe") && !InsecureSource(L"http://127.0.0.1:5000/a.exe") && !InsecureSource(L"http://localhost/a.exe") && !InsecureSource(L"http://[::1]:80/a") && !InsecureSource(L"blob:https://x/1") && !InsecureSource(L"http://"), "keep: https, this computer, other schemes: not insecure");
    Item held; held.state = State::InProgress; held.held = true;
    Expect(ActionsFor(held).first == Action::Discard && ActionsFor(held).second == Action::Keep, "held: « Supprimer », « Conserver »");
}

static void ModelChecks() {
    Expect(Bytes(52848230, 209715200) == L"50.4/200MB", "bytes in total's unit");
    Expect(Bytes(512, 2048) == L"0.5/2KB", "sub-unit received");
    Expect(Bytes(3 * 1024 * 1024, 0) == L"3MB", "unknown total");
    Expect(Bytes(1536LL * 1024 * 1024, 4LL * 1024 * 1024 * 1024) == L"1.5/4GB", "gigabytes");
    Expect(Remaining(14) == L"00:14" && Remaining(723) == L"12:03" && Remaining(3723) == L"1:02:03" && Remaining(-1).empty(), "remaining time");
    Expect(FileName(L"C:\\Users\\a\\Downloads\\orca-windows-setup.exe") == L"orca-windows-setup.exe", "file name");
    Expect(FolderLabel(L"C:\\Users\\a\\Downloads\\orca-windows-setup.exe") == L"In \u2026/Downloads", "folder label");
    Expect(FolderLabel(L"D:\\file.zip") == L"In D:", "drive root");
    Expect(ParseIsoTime(L"1970-01-01T00:00:14Z") == 14000, "iso epoch");
    Expect(ParseIsoTime(L"2024-05-01T12:00:00.250Z") == 1714564800250LL, "iso fraction");
    Expect(ParseIsoTime(L"2024-05-01T14:00:00+02:00") == 1714564800000LL, "iso offset");
    Expect(ParseIsoTime(L"") == 0 && ParseIsoTime(L"soon") == 0, "iso invalid");
    // History round trip: only finished rows, unicode intact, malformed lines skipped.
    std::vector<Item> items(4);
    items[0].state = State::InProgress; items[0].path = L"C:\\d\\partial.bin";
    items[1].state = State::Completed; items[1].path = L"C:\\d\\Caf\u00e9 \U0001F600.pdf"; items[1].total = 1234; items[1].uri = L"https://x.test/a";
    items[2].state = State::Failed; items[2].path = L"C:\\d\\b.zip"; items[2].received = 10; items[2].reason = L"Network error";
    items[3].state = State::Cancelled; items[3].path = L"C:\\d\\c.iso";
    std::stringstream io; WriteHistory(io, items);
    std::string text = io.str() + "Z\t1\tbad\turi\nC\tx\tC:\\bad\t\nC\t5\t\xff\xfe\t\n";
    std::istringstream in(text); int next = 7; auto read = ReadHistory(in, next);
    Expect(read.size() == 3, "history keeps finished rows only");
    Expect(read.size() == 3 && read[0].path == items[1].path && read[0].total == 1234 && read[0].uri == items[1].uri && read[0].id == 7, "history completed row");
    Expect(read.size() == 3 && read[1].state == State::Failed && read[1].reason == L"Network error" && read[2].state == State::Cancelled, "history states");
    Expect(next == 10, "history ids continue");
    std::istringstream bad("other 2\nC\t1\tC:\\x\t\n"); next = 1; Expect(ReadHistory(bad, next).empty(), "unknown version ignored");
    // Actions per state follow the Paper frame.
    Item item; item.state = State::InProgress; Expect(ActionsFor(item).first == Action::Pause && ActionsFor(item).second == Action::Cancel, "in-progress actions");
    item.state = State::Completed; Expect(ActionsFor(item).first == Action::ShowInFolder && ActionsFor(item).second == Action::Open, "completed actions");
    item.missing = true; Expect(ActionsFor(item).first == Action::None && ActionsFor(item).second == Action::Remove, "deleted file actions");
    // A row click opens only a finished download whose file is still there.
    {   Item r; r.state = State::Completed; const bool done = DownloadsUI::Openable(r); r.missing = true; const bool gone = DownloadsUI::Openable(r); r.missing = false;
        bool others = false; for (auto st : {State::InProgress, State::Paused, State::Failed, State::Cancelled}) { r.state = st; others = others || DownloadsUI::Openable(r); }
        Expect(done && !gone && !others, "row click opens only a finished download whose file is still there"); }
    Expect(DownloadsUI::IsRow(DownloadsUI::RowHit(7)) && !DownloadsUI::IsRow(DownloadsUI::ActionHit(7, 1)) && DownloadsUI::HitItem(DownloadsUI::RowHit(7)) == 7 && DownloadsUI::HitItem(DownloadsUI::ActionHit(7, 1)) == 7, "row and action targets of a row");
    // Reveal: staggered entrance, faster joint exit, continuous on interruption.
    RowReveal reveal; const auto t0 = Motion::Time{} + std::chrono::seconds(10);
    reveal.Set(true, t0, false);
    Expect(reveal.Layer(0, t0).opacity == 0 && reveal.Layer(0, t0).blur == Reveal::maxBlur && reveal.Layer(0, t0).offset == Reveal::maskTravel, "reveal starts hidden, blurred, offset");
    const auto mid = t0 + Motion::Milliseconds(60);
    Expect(reveal.Layer(0, mid).opacity > reveal.Layer(1, mid).opacity && reveal.Layer(1, mid).opacity > reveal.Layer(2, mid).opacity, "mask leads, actions follow");
    Expect(reveal.NextWake(mid).frames, "reveal requests frames");
    const auto settled = t0 + Reveal::enter + Reveal::stagger * 2;
    Expect(reveal.Layer(2, settled).opacity == 1 && reveal.Layer(2, settled).blur == 0 && reveal.Layer(2, settled).offset == 0, "reveal settles crisp");
    Expect(!reveal.NextWake(settled).delay, "settled reveal is idle");
    const auto before = reveal.Layer(1, mid).opacity; reveal.Set(false, mid, false);
    Expect(reveal.Layer(1, mid).opacity == before, "exit continues from current value");
    Expect(reveal.Layer(0, mid + Reveal::exit).opacity == 0 && reveal.Layer(2, mid + Reveal::exit).opacity == 0, "exit completes together");
    RowReveal reduced; reduced.Set(true, t0, true);
    Expect(reduced.Layer(2, t0 + Motion::Milliseconds(50)).offset == 0 && reduced.Layer(2, t0 + Motion::Milliseconds(50)).blur == 0, "reduced motion: fade only");
    // Geometry from the Paper frame.
    Expect(Panel::MaskSolid() == 186 && Panel::MaskStart() == 98, "mask spans the name before the actions");
    Expect(Panel::Close().left == 232 && Panel::Close().right == 256, "section carets on the close-button column of the drawers' header (none drawn here)");
    // Periods: local calendar days (offset +1h here), unknown start = oldest.
    const std::int64_t day = 86400000LL, hour = 3600000LL, noon = 20000 * day + 11 * hour; // local 12:00
    Expect(PeriodOf(noon - 11 * hour, noon, hour) == Period::Today, "same local day");
    Expect(PeriodOf(noon - 13 * hour, noon, hour) == Period::Yesterday, "previous local day");
    Expect(PeriodOf(noon - 7 * day, noon, hour) == Period::LastWeek && PeriodOf(noon - 8 * day, noon, hour) == Period::LastMonth, "week boundary");
    Expect(PeriodOf(noon - 30 * day, noon, hour) == Period::LastMonth && PeriodOf(noon - 31 * day, noon, hour) == Period::LastYear && PeriodOf(noon - 40 * day, noon, hour) == Period::LastYear, "30-day boundary: 30 days ago in « 30 derniers jours », 31 in « Plus ancien »");
    Expect(PeriodOf(noon - 2 * day, noon, hour) == Period::LastWeek, "7-day section starts after yesterday");
    {   // The labels say the limits (QA 16/12 Téléchargements 15): no « Last year » over rows years old.
        const auto language = I18n::Current();
        I18n::SetForProcess(I18n::Locale::Fr);
        Expect(std::wstring(PeriodLabel(Period::LastWeek)) == L"7 derniers jours" && std::wstring(PeriodLabel(Period::LastMonth)) == L"30 derniers jours" && std::wstring(PeriodLabel(Period::LastYear)) == L"Plus ancien", "section labels (fr): 7 derniers jours, 30 derniers jours, Plus ancien");
        I18n::SetForProcess(I18n::Locale::En);
        Expect(std::wstring(PeriodLabel(Period::LastWeek)) == L"Last 7 days" && std::wstring(PeriodLabel(Period::LastMonth)) == L"Last 30 days" && std::wstring(PeriodLabel(Period::LastYear)) == L"Older", "section labels (en): Last 7 days, Last 30 days, Older");
        I18n::SetForProcess(language);
    }
    Expect(PeriodOf(0, noon, hour) == Period::LastYear, "unknown start");
    // History v2 keeps the start time; v1 files still load.
    std::vector<Item> dated(1); dated[0].state = State::Completed; dated[0].path = L"C:\\d\\a.zip"; dated[0].total = 9; dated[0].started = 1714564800000LL;
    std::stringstream v2; WriteHistory(v2, dated); int id2 = 1; auto back = ReadHistory(v2, id2);
    Expect(back.size() == 1 && back[0].started == 1714564800000LL && back[0].path == dated[0].path, "history v2 start time");
    std::istringstream v1("browser-downloads 1\r\nC\t9\tC:\\d\\old.zip\thttps://x.test\t\n"); int id1 = 1; auto old = ReadHistory(v1, id1);
    Expect(old.size() == 1 && old[0].started == 0 && old[0].path == L"C:\\d\\old.zip", "history v1 compatible");
    // Curves and layout.
    Expect(Curves::drawer.At(0) == 0 && Curves::drawer.At(1) == 1 && Curves::drawer.At(.25f) > .5f, "drawer curve starts fast");
    // Morph spring: from rest (first 120 Hz frame moves < 2%), monotonic, lands exactly.
    {
        const auto& m = DrawerMotion::morphSpring; const float frame = 1000.f / 120 / DrawerMotion::morph.count();
        bool monotonic = true; float last = 0; for (int i = 1; i <= 200; ++i) { const float v = m.At(i / 200.f); monotonic = monotonic && v >= last && v <= 1.0001f; last = v; }
        Expect(m.At(0) == 0 && m.At(frame) < .02f && monotonic && m.At(1) == 1 && std::abs(m.At(.999f) - 1) < .002f, "morph spring starts from rest and settles without overshoot");
        Expect(DrawerMotion::morph.count() >= 400 && DrawerMotion::morph.count() <= 520, "morph settle time");
    }
    Expect(std::abs(Curves::emphasized.At(.5f) - Motion::Eased(.5f, Motion::Curve::Icon)) < .002f, "bezier matches the existing icon curve");
    Expect(Panel::Height(4, true) == 240 && Panel::Height(9, true) == 240 && Panel::Height(0) == 64, "popover: four rows + View all, no header");
    std::vector<Item> six(6); auto pop = DownloadsUI::PopoverSlots(six);
    Expect(pop.size() == 5 && pop.back().kind == DownloadsUI::SlotKind::ViewAll && pop.back().top == 208 && pop[0].top == 16, "popover slots: the first row on the top padding");
    std::array<std::vector<int>, PeriodCount> groups; groups[0] = {0, 1, 2, 3}; groups[1] = {4, 5};
    std::array<float, PeriodCount> open{1, 1, 1, 1, 1}; float bottom = 0;
    auto slots = DownloadsUI::DrawerSlots(six, groups, open, 0, &bottom);
    Expect(slots.size() == 8 && slots[0].top == 12 && slots[5].kind == DownloadsUI::SlotKind::Section && slots[5].top == 252, "drawer sections on the 240 DIP stride, the first label on the top padding");
    Expect(slots[1].top == 48 && bottom == 252 + 24 + 12 + 2 * 48 + 16, "drawer rows and content end");
    open[0] = 0; auto folded = DownloadsUI::DrawerSlots(six, groups, open, 0);
    Expect(folded.size() == 4 && folded[1].kind == DownloadsUI::SlotKind::Section && folded[1].top == 12 + 36, "folded section keeps only its header");
    open[0] = .5f; auto half = DownloadsUI::DrawerSlots(six, groups, open, 0);
    auto start = DownloadsUI::MorphSlots(six, slots, 0), end = DownloadsUI::MorphSlots(six, slots, 1);
    Expect(start[1].top == 16 && start[0].opacity == 0 && start.back().kind == DownloadsUI::SlotKind::ViewAll && start.back().opacity == 1, "morph starts as the popover");
    Expect(end[1].top == 48 && end[0].opacity == 1 && end.back().opacity == 0 && end[5].opacity == 1, "morph lands on the drawer");
    Expect(half[1].kind == DownloadsUI::SlotKind::Row && half[1].clipBottom == 12 + 24 + .5f * (12 + 4 * 48) && half[1].opacity == .5f, "folding rows are clipped and faded");
    HeldChecks();
    KeepChecks();
    RemovedChecks();
}

// The width of a status line as the row draws it (Panel::detailText, the same face and tracking as DownloadsUI::View::Run).
static float TextWidthOf(const std::wstring& root, const std::wstring& text, UINT dpi = 96) {
    Chrome c; if (FAILED(c.InitOffscreen(root, dpi, Panel::width, 40))) return 1e6f;
    const float w = c.TextWidth(text, Panel::detailText, false, true, -.14f); c.Dispose(); return w;
}
struct Fixture {
    std::wstring root, out;
    std::vector<Item> items;
    Fixture(std::wstring r, std::wstring o) : root(std::move(r)), out(std::move(o)) {
        Item a; a.id = 1; a.path = L"C:\\Users\\a\\Downloads\\orca-windows-setup.exe"; a.state = State::InProgress; a.received = 52848230; a.total = 209715200;
        Item b = a; b.id = 2;
        Item c; c.id = 3; c.path = a.path; c.state = State::Completed; c.received = c.total = 209715200;
        Item d = c; d.id = 4;
        items = {a, b, c, d};
    }
    // hovered: per row id, time since hover began (ms); -1 = settled.
    // shape: optional visible rectangle (the window region); outside it shows a page grey.
    bool Paint(const wchar_t* name, UINT dpi, float height, std::vector<Item>& rows, std::map<int, int> hovered, const std::vector<DownloadsUI::Slot>& slots, float entrance, int focus, DownloadsUI::Scene scene, float width = Panel::width, const D2D1_RECT_F* shape = nullptr) {
        Chrome chrome;
        if (FAILED(chrome.InitOffscreen(root, dpi, width, height))) { std::fprintf(stderr, "offscreen init failed\n"); return false; }
        DownloadsUI::View view(chrome);
        std::map<int, RowReveal> reveals; const auto now = Motion::Time{} + std::chrono::seconds(100);
        for (auto [id, ms] : hovered) { auto& r = reveals[id]; if (ms < 0) r.Snap(true); else r.Set(true, now - Motion::Milliseconds(ms), false); }
        scene.items = &rows; scene.reveals = &reveals; scene.now = now; scene.entrance = entrance; scene.focus = focus; scene.keyboard = focus != 0;
        scene.nowMs = 1000000; for (auto& item : rows) if (item.state == State::InProgress) item.endTime = scene.nowMs + 14000;
        auto* target = chrome.RenderTarget(); target->BeginDraw(); view.Paint(scene, slots, height);
        if (shape) {
            chrome.Color(40 / 255.f);
            target->FillRectangle(D2D1::RectF(0, 0, width, shape->top), chrome.SolidBrush());
            target->FillRectangle(D2D1::RectF(0, shape->bottom, width, height), chrome.SolidBrush());
            target->FillRectangle(D2D1::RectF(0, shape->top, shape->left, shape->bottom), chrome.SolidBrush());
            target->FillRectangle(D2D1::RectF(shape->right, shape->top, width, shape->bottom), chrome.SolidBrush());
        }
        HRESULT hr = target->EndDraw();
        view.Release();
        if (FAILED(hr)) { std::fprintf(stderr, "EndDraw %08lx\n", static_cast<unsigned long>(hr)); return false; }
        if (FAILED(chrome.SavePng((out + L"\\" + name).c_str()))) return false;
        pxDpi = dpi; if (!ReadPng(out + L"\\" + name)) px.clear();   // the pixels, as saved
        return true;
    }
    // The PNG just written, decoded back (WIC) as 32 bpp BGRA.
    bool ReadPng(const std::wstring& path) {
        IWICImagingFactory* wic = nullptr; IWICBitmapDecoder* dec = nullptr; IWICBitmapFrameDecode* frame = nullptr; IWICFormatConverter* conv = nullptr;
        bool ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))
               && SUCCEEDED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec))
               && SUCCEEDED(dec->GetFrame(0, &frame)) && SUCCEEDED(wic->CreateFormatConverter(&conv))
               && SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))
               && SUCCEEDED(conv->GetSize(&pxW, &pxH));
        if (ok) { px.assign(static_cast<size_t>(pxW) * pxH * 4, 0); ok = SUCCEEDED(conv->CopyPixels(nullptr, pxW * 4, static_cast<UINT>(px.size()), px.data())); }
        for (IUnknown* u : {static_cast<IUnknown*>(conv), static_cast<IUnknown*>(frame), static_cast<IUnknown*>(dec), static_cast<IUnknown*>(wic)}) if (u) u->Release();
        return ok;
    }
    // The last render's pixels (PBGRA): how many in `dip` carry a colour (channels apart by more than 24 of 255: amber,
    // danger red); lit: how many are drawn light (any channel above 70: text, glyphs).
    std::vector<std::uint8_t> px; UINT pxW = 0, pxH = 0, pxDpi = 96;
    int Colored(D2D1_RECT_F dip, int* lit) const {
        const float s = pxDpi / 96.f; int colored = 0, light = 0;
        const int x0 = std::max(0, static_cast<int>(dip.left * s)), x1 = std::min<int>(pxW, static_cast<int>(dip.right * s));
        const int y0 = std::max(0, static_cast<int>(dip.top * s)), y1 = std::min<int>(pxH, static_cast<int>(dip.bottom * s));
        for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
            const auto* p = &px[(static_cast<size_t>(y) * pxW + x) * 4]; const int b = p[0], g = p[1], r = p[2];
            if (std::max({r, g, b}) - std::min({r, g, b}) > 24) ++colored;
            if (std::max({r, g, b}) > 70) ++light;
        }
        if (lit) *lit = light;
        return colored;
    }
    bool Render(const wchar_t* name, UINT dpi, std::map<int, int> hovered, float entrance = 1, int focus = 0, std::vector<Item>* list = nullptr) {
        auto& rows = list ? *list : items;
        const int shown = std::min<int>(Panel::popoverRows, static_cast<int>(rows.size()));
        const float height = Panel::Height(shown, !rows.empty());
        DownloadsUI::Scene scene; scene.viewBottom = height - Panel::padding / 2;
        return Paint(name, dpi, height, rows, hovered, DownloadsUI::PopoverSlots(rows), entrance, focus, scene);
    }
    int lastCardLines = 0;   // the body's line count of the last card rendered by Held()
    // Popover with a held download's card (Paper B07b « A · Ambre »), height measured like the app.
    bool Held(const wchar_t* name, UINT dpi, std::vector<Item>& rows, int focus = 0, std::map<int, int> hovered = {}) {
        float card = 0; int lines = 0; Item first; for (const auto& r : rows) if (r.held) { first = r; break; }
        { Chrome measure; if (FAILED(measure.InitOffscreen(root, dpi, Panel::width, 200))) return false; DownloadsUI::View v(measure); card = v.CardHeight(first); lines = v.BodyLines(HeldBody(first)); v.Release(); measure.Dispose(); }
        if (card <= 0) { std::fprintf(stderr, "held card not measured\n"); return false; }
        auto slots = DownloadsUI::PopoverSlots(rows, card); const float height = DownloadsUI::PopoverHeight(slots);
        DownloadsUI::Scene scene; scene.viewBottom = height - Panel::padding / 2;
        lastCardLines = lines;
        std::printf("held card (%s): %d body line(s), %.0f DIP high, popover %.0f DIP\n", first.heldBy == HeldBy::Insecure ? "insecure" : first.heldBy == HeldBy::Fallback ? "fallback" : "SmartScreen", lines, card, height);
        return Paint(name, dpi, height, rows, hovered, slots, 1, focus, scene);
    }
    bool HeldDrawer(const wchar_t* name, UINT dpi, std::vector<Item>& rows) {
        std::array<std::vector<int>, PeriodCount> groups; for (size_t i = 0; i < rows.size(); ++i) groups[0].push_back(static_cast<int>(i));
        auto slots = DownloadsUI::DrawerSlots(rows, groups, {1, 1, 1, 1, 1}, 0);
        DownloadsUI::Scene scene; scene.viewTop = DrawerLayout::viewTop; scene.viewBottom = 200; scene.edge = true;
        return Paint(name, dpi, 200, rows, {}, slots, 1, 0, scene);
    }
    // Drawer: three periods holding the four Paper rows; `open` per period.
    bool Drawer(const wchar_t* name, UINT dpi, float height, std::array<float, PeriodCount> open, float scroll, int focus = 0) {
        std::vector<Item> rows; std::array<std::vector<int>, PeriodCount> groups;
        for (int p = 0; p < 3; ++p) for (int k = 0; k < 4; ++k) { Item item = items[k]; item.id = p * 10 + k + 1; groups[p].push_back(static_cast<int>(rows.size())); rows.push_back(item); }
        float bottom = 0; auto slots = DownloadsUI::DrawerSlots(rows, groups, open, scroll, &bottom);
        DownloadsUI::Scene scene; scene.viewTop = DrawerLayout::viewTop; scene.viewBottom = height; scene.edge = true;
        scene.fadeTop = Motion::Clamp(scroll / DrawerLayout::topFade); scene.fadeBottom = Motion::Clamp((bottom - height - scroll) / Panel::pitch);
        return Paint(name, dpi, height, rows, {{2, -1}, {4, -1}, {12, -1}, {14, -1}, {22, -1}}, slots, 1, focus, scene);
    }
    // Popover -> drawer morph at progress t (eased), as the drawer window paints it.
    bool Morph(const wchar_t* name, UINT dpi, float height, float t) {
        std::vector<Item> rows; std::array<std::vector<int>, PeriodCount> groups;
        for (int p = 0; p < 3; ++p) for (int k = 0; k < 4; ++k) { Item item = items[k]; item.id = p * 10 + k + 1; groups[p].push_back(static_cast<int>(rows.size())); rows.push_back(item); }
        float bottom = 0; auto docked = DownloadsUI::DrawerSlots(rows, groups, {1, 1, 1, 1, 1}, 0, &bottom);
        const float width = Panel::width + DrawerLayout::margin, popoverHeight = Panel::Height(4, true);
        DownloadsUI::Scene scene; scene.viewTop = DrawerLayout::viewTop; scene.edge = true; scene.edgeOpacity = t;
        scene.originX = DrawerLayout::margin * t; // popover column starts at x 0 (6 DIP in from the window edge)
        scene.viewBottom = height + (popoverHeight - Panel::padding / 2 - height) * (1 - t);
        scene.fadeBottom = Motion::Clamp((bottom - height) / Panel::pitch) * t;
        const float edge = 4 * t * (1 - t); scene.fadeBottom = std::max(scene.fadeBottom, edge); scene.fadeTop = edge; scene.fadeTopSize = DrawerLayout::topFade * 2; scene.viewTop = Panel::ViewTop() + (DrawerLayout::viewTop - Panel::ViewTop()) * t;
        const D2D1_RECT_F shape{DrawerLayout::margin * t, 0, Panel::width + (width - Panel::width) * t, popoverHeight + (height - popoverHeight) * t};
        return Paint(name, dpi, height, rows, {}, DownloadsUI::MorphSlots(rows, docked, t), 1, 0, scene, width, &shape);
    }
};

// ---- Toolbar icon model (download-icon.h) ----
static void IconChecks() {
    using namespace NativeChrome::DownloadIcon;
    const auto t0 = Motion::Time{} + std::chrono::seconds(50);
    auto at = [&](double ms) { return t0 + std::chrono::duration_cast<Motion::Clock::duration>(std::chrono::duration<double, std::milli>(ms)); };
    const double frame = 1000.0 / Fps;
    Expect(RingFrames == 82 && ArrowFrames == 120, "icon frame layout matches the generator");
    Model m; Expect(m.At(t0).idle && !m.NextWake(t0).delay, "idle: static icon, no frames");
    m.Update(true, 0, false, t0, false);
    Expect(!m.At(t0).idle && m.At(t0).ring == 0 && m.At(t0).arrow == 0, "start leaves from the tray pose");
    Expect(m.At(at(7 * frame + 1)).ring == 7 && m.At(at(7 * frame + 1)).arrow == 7, "start morph plays in time");
    Expect(m.At(at(20 * frame)).ring == Morph, "waiting: grey ring, no fill");
    const int a1 = m.At(at(20 * frame)).arrow, a2 = m.At(at(40 * frame)).arrow;
    Expect(a1 > Morph && a2 > a1 && a2 < LoopEnd, "arrow loops on its own clock");
    m.Update(true, .5f, false, at(40 * frame), false);
    Expect(m.At(at(41 * frame)).ring == Morph + Steps / 2 && m.At(at(41 * frame)).arrow != m.At(at(55 * frame)).arrow, "fill follows progress while the arrow keeps moving");
    // Completion at frame 60: the loop restarts at 14 + 78 = 92 -> done waits for that boundary.
    m.Update(false, 1, true, at(60 * frame), false);
    Expect(m.At(at(61 * frame)).ripple >= 0 && m.At(at(61 * frame)).ring == FillEnd, "completed: full ring + ripple right away");
    // Success (user request): from the loop boundary (92) the arrow morphs into the check (24 frames),
    // holds 3 s with the ring full, morphs back, then the usual done (ring unrolls, arrow rises).
    Expect(m.At(at(91 * frame)).ring == FillEnd && m.At(at(91 * frame)).success < 0, "success waits for the loop boundary (arrow at rest)");
    Expect(m.At(at(92 * frame + 1)).success == 0 && m.At(at(92 * frame + 1)).ring == FillEnd, "morph starts from the arrow at rest, ring held full");
    Expect(m.At(at(98 * frame + 1)).success == 6 && m.At(at(104 * frame + 1)).success == 12 && m.At(at(110 * frame + 1)).success == 18, "arrow -> check morph plays in time (quarter, half, three quarters)");
    const double hold = 116 * frame;   // 92 + 24
    Expect(m.At(at(hold + 1)).success == SuccessMorph, "check reached after 400 ms");
    Expect(m.At(at(hold + 2999)).success == SuccessMorph && m.At(at(hold + 2999)).ring == FillEnd, "check holds for 3 s");
    Expect(m.NextWake(at(hold + 100)).delay && m.NextWake(at(hold + 100)).delay->count() > 2800, "holding: one wake at the end of the 3 s, no frames");
    Expect(m.At(at(hold + 3000 + 12 * frame + 1)).success == 12, "check -> arrow morph back after the hold");
    const double back = hold + 3000 + 24 * frame;
    Expect(m.At(at(back + 1)).success < 0 && m.At(at(back + 2 * frame)).ring > FillEnd && m.At(at(back + 2 * frame)).arrow > LoopEnd, "then the usual done (ring unrolls, arrow rises)");
    m.Settle(at(back + 30 * frame));
    Expect(m.At(at(back + 30 * frame)).idle && !m.Active() && !m.NextWake(at(back + 30 * frame)).delay, "back to the static icon, no stale success, no more frames");
    // Cancel: the start, reversed, without ripple.
    Model c; c.Update(true, .3f, false, t0, false); c.Update(false, .3f, false, at(30 * frame), false);
    Expect(c.At(at(31 * frame)).ripple < 0, "cancel: no ripple");
    { bool any = false; for (int f = 30; f < 140; ++f) any = any || c.At(at(f * frame)).success >= 0; Expect(!any, "cancel / failure: never the success check"); }
    Expect(c.At(at(93 * frame)).ring < Morph && c.At(at(93 * frame)).ring > 0, "cancel: ring rolls back into the tray");
    // A new download while leaving starts right after.
    // A new download during the success: the check morphs back from where it is (frame 8 at 100),
    // then progress resumes straight from the arrow at rest (no tray morph).
    Model q; q.Update(true, 0, false, t0, false); q.Update(false, 1, true, at(20 * frame), false);
    Expect(q.At(at(100 * frame + 1)).success == 8, "success morph under way");
    q.Update(true, .25f, false, at(100 * frame + 1), false);
    Expect(q.At(at(104 * frame + 2)).success == 4, "interrupted: the check morphs back from where it was");
    q.Settle(at(109 * frame + 2));
    Expect(q.Active() && !q.At(at(109 * frame + 2)).idle && q.At(at(109 * frame + 2)).success < 0 && q.At(at(109 * frame + 2)).ring == Morph + Steps / 4, "then progress for the new download");
    // Interrupted during the hold: back from the full check.
    Model h; h.Update(true, 0, false, t0, false); h.Update(false, 1, true, at(20 * frame), false);
    h.Update(true, 0, false, at(116 * frame + 1500), false);
    Expect(h.At(at(116 * frame + 1500 + 1)).success == SuccessMorph && h.At(at(116 * frame + 1500 + 12 * frame + 1)).success == 12, "new download during the hold: morph back from the check at once");
    // The new download is over before the icon came back to it (#254): its own end still plays, and every frame follows the
    // one before. start: the frame it starts at; ends: how many frames later it is over.
    {
        struct Case { const char* name; bool firstDone; int start, ends; bool completed; };
        const Case cases[] = {{"during the check, finished", true, 160, 6, true}, {"during the check, cancelled", true, 160, 6, false}, {"during the check's morph, finished", true, 100, 3, true},
                              {"while the icon leaves, finished", true, 325, 6, true}, {"while the icon leaves, cancelled", true, 325, 6, false}, {"after a cancelled one, finished", false, 95, 5, true}};
        for (const auto& k : cases) {
            Model n; n.Update(true, 0, false, t0, false); n.Update(false, k.firstDone ? 1.f : 0.f, k.firstDone, at(20 * frame), false);
            int waves = 0, last = -1; bool checked = false, smooth = true; float ripple = -1; Pose before = n.At(at(20 * frame));
            for (int f = 21; f < 900; ++f) {
                const auto now = at(f * frame + 1); n.Settle(now);
                if (f == k.start) n.Update(true, 0, false, now, false);
                if (f == k.start + k.ends) n.Update(false, k.completed ? 1.f : 0.f, k.completed, now, false);
                const Pose p = n.At(now);
                if (p.ripple >= 0 && (ripple < 0 || p.ripple < ripple) && f > k.start) ++waves;
                ripple = p.ripple; checked = checked || (f > k.start + 60 && p.success == SuccessMorph);
                // Same drawing under two names: the static icon and frame 0, the arrow at rest and the check's frame 0.
                const int ring = p.idle ? 0 : p.ring, was = before.idle ? 0 : before.ring;
                const bool swap = (p.idle && before.ring >= RingDone - 1) || (before.idle && p.ring <= 1) || (before.ring >= RingDone - 1 && p.ring <= 1);
                const bool restart = before.ring == FillEnd && (p.ring == Morph || p.ring == Morph - 1);   // back to a download that has nothing yet
                if (!swap && !restart && std::abs(ring - was) > 1 && !(ring == FillEnd && p.ripple >= 0)) smooth = false;
                if (std::abs(std::max(p.success, 0) - std::max(before.success, 0)) > 1) smooth = false;
                if (!p.idle) last = f;
                before = p;
            }
            const std::string what = std::string("a new download ") + k.name + " before the icon came back to it";
            Expect(n.At(at(900 * frame)).idle && !n.Active() && !n.NextWake(at(900 * frame)).delay, (what + ": static icon, no more frames (last moving frame " + std::to_string(last) + ")").c_str());
            Expect(waves == (k.completed ? 1 : 0) && (checked || !k.completed), (what + ": its own wave and confirmation, only if it finished").c_str());
            Expect(smooth, (what + ": no jump").c_str());
        }
    }
    // Reduced motion: the final check, static, for 3 s; then idle. A new download replaces it at once.
    Model rs; rs.Update(true, .5f, false, t0, true); rs.Update(false, 1, true, at(100), true);
    Expect(rs.At(at(101)).success == SuccessMorph && rs.At(at(3099)).success == SuccessMorph, "reduced motion: static check for 3 s (no morph frames)");
    rs.Settle(at(3101)); Expect(rs.At(at(3101)).idle && !rs.Active(), "reduced motion: idle after 3 s");
    Model ri; ri.Update(true, .5f, false, t0, true); ri.Update(false, 1, true, at(100), true); ri.Update(true, .1f, false, at(500), true);
    Expect(ri.At(at(501)).success < 0 && !ri.At(at(501)).idle, "reduced motion: a new download replaces the check at once");
    // Reduced motion: no morph, no loop, no ripple; progress still shown.
    Model r; r.Update(true, .5f, false, t0, true);
    Expect(r.At(t0).ring == Morph + Steps / 2 && r.At(at(500)).arrow == Morph && !r.NextWake(t0).delay, "reduced motion: static ring with progress");
    // The x4 ripple stays inside the repainted rectangle (16 DIP icon, button centre).
    {
        const float reachDip = Ripple::reach * 16 / 256, ringDip = (Ripple::radius * Ripple::grow + Ripple::stroke * Ripple::grow / 2) * 16 / 256;
        Expect(Ripple::grow == 4 && reachDip > ringDip && reachDip < 40, "ripple reach covers the x4 ring and its blur");
    }
    // Composition: grey ink like the other icons, fill opaque, the cut-out removes both.
    const uint32_t opaque = 0xFF949494u, none = 0, blue = 0xFF3E67FFu;
    std::vector<uint32_t> out;
    Compose(&opaque, &none, &none, &none, 1, out); Expect((out[0] >> 24) == 128 && (out[0] & 255) == 128, "track: white at 50%");
    Compose(&opaque, &blue, &none, &none, 1, out); Expect(out[0] == blue, "fill covers the track");
    const uint32_t cut = 0xFFFFFFFFu;
    Compose(&opaque, &blue, &cut, &none, 1, out); Expect(out[0] == 0, "cut-out is transparent");
    // Profile accent (Paper p-I-0 P07): the fill takes the window's ink from its own coverage; the
    // grey track/arrow and the cut-out are untouched; half coverage stays half (antialiasing kept).
    const float green[3] = {0x6F / 255.f, 0xD0 / 255.f, 0x87 / 255.f};
    Compose(&opaque, &blue, &none, &none, 1, out, green); Expect(out[0] == 0xFF6FD087u, "tinted fill: profile ink (#6FD087), opaque");
    const uint32_t halfBlue = 0x801F3480u;   // premultiplied #3E67FF at 50 %
    Compose(&none, &halfBlue, &none, &none, 1, out, green); Expect((out[0] >> 24) == 128 && ((out[0] >> 8) & 255) == 104, "tinted edge keeps its coverage (premultiplied)");
    Compose(&opaque, &none, &none, &none, 1, out, green); Expect((out[0] >> 24) == 128 && (out[0] & 255) == 128, "track stays the grey ink under a tint");
    Compose(&opaque, &blue, &cut, &none, 1, out, green); Expect(out[0] == 0, "cut-out stays transparent under a tint");
    // Success check (arrow layer) in the profile ink: opaque at full mix, the grey ink at 0, half way in between.
    const uint32_t arrowPx = 0xFFFFFFFFu;
    Compose(&none, &none, &none, &arrowPx, 1, out, green, 1); Expect(out[0] == 0xFF6FD087u, "success check: profile ink, opaque");
    Compose(&none, &none, &none, &arrowPx, 1, out, green, 0); Expect((out[0] >> 24) == 128 && (out[0] & 255) == 128, "mix 0: the usual grey arrow");
    Compose(&none, &none, &none, &arrowPx, 1, out, green, .5f); Expect((out[0] >> 24) == 191 && ((out[0] >> 8) & 255) == 168, "mix .5: half way grey -> ink (premultiplied)");
    const float orange[3] = {0xFB / 255.f, 0x95 / 255.f, 0x4A / 255.f};
    Compose(&opaque, &blue, &none, &arrowPx, 1, out, orange, 1); Expect(out[0] == 0xFFFB954Au, "another profile ink (orange) over the full ring");
}

// ---- active downloads: Pause / Cancel at hover and focus (ticket 251), UIA, pointer lanes, keyboard ----
static int CancelSurfaceChecks(const std::wstring& root) {
    using namespace NativeChrome; using namespace NativeChrome::Downloads; namespace UI = NativeChrome::DownloadsUI;
    int failures = 0; auto expect = [&](bool ok, const char* what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++failures; };
    WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"DownloadCancelTestOwner"; RegisterClassW(&wc);
    HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"", WS_POPUP, -12000, -12000, 10, 10, nullptr, nullptr, wc.hInstance, nullptr);
    std::vector<Item> items(4);
    items[0].id = 1; items[0].state = State::InProgress; items[0].received = 400000; items[0].total = 4000000; items[0].path = L"C:\\d\\a-very-long-download-file-name-that-goes-under-the-actions-mask (2).bin";
    items[1].id = 2; items[1].state = State::Paused; items[1].received = 1000; items[1].total = 4000; items[1].path = L"C:\\d\\paused.zip";
    items[2].id = 3; items[2].state = State::Completed; items[2].path = L"C:\\d\\done.pdf";
    items[3].id = 4; items[3].state = State::Cancelled; items[3].path = L"C:\\d\\stopped.bin";
    std::vector<std::pair<int, Action>> fired;
    UI::Host::Hooks hooks; hooks.schedule = [](Motion::Time) {}; hooks.action = [&](int id, Action a) { fired.push_back({id, a}); };
    for (int surface = 0; surface < 2; ++surface) {
        const char* name = surface == 0 ? "popover" : "drawer";
        UI::Popover pop; UI::Drawer drawer; UI::Host* host = surface == 0 ? static_cast<UI::Host*>(&pop) : static_cast<UI::Host*>(&drawer);
        const bool made = surface == 0 ? pop.Create(wc.hInstance, owner, root, &items, hooks) : drawer.Create(wc.hInstance, owner, root, &items, hooks);
        expect(made, surface == 0 ? "popover created" : "drawer created");
        if (!made) continue;
        host->ShowForTest(Panel::width + (surface ? DrawerLayout::margin : 0), surface ? 728 : Panel::Height(4, true));
        // 1. Without any pointer no row shows its actions, a download in progress or paused like the others (Val, 2026-12-25,
        //    ticket 251); under the pointer they show, on that row only, and nothing of the rows moves.
        auto revealed = [&](int only) { for (int id = 1; id <= 4; ++id) if (host->RevealShownForTest(id) != (id == only)) return false; return true; };
        expect(revealed(0), surface == 0 ? "popover: at rest no row shows its buttons (in progress and paused included)" : "drawer: at rest no row shows its buttons");
        {   const float k = GetDpiForWindow(host->Window()) / 96.f; const auto now = Motion::Now(); bool each = true, still = true;
            RECT before{}; GetWindowRect(host->Window(), &before); float tops[5]{}; for (int id = 1; id <= 4; ++id) tops[id] = host->RowForTest(id, now).top;
            for (int id = 1; id <= 4; ++id) {
                SendMessageW(host->Window(), WM_MOUSEMOVE, 0, MAKELPARAM(static_cast<int>((Panel::textLeft + 20) * k), static_cast<int>((tops[id] + 10) * k)));
                each = each && revealed(id);
                for (int other = 1; other <= 4; ++other) still = still && host->RowForTest(other, Motion::Now()).top == tops[other];
            }
            RECT after{}; GetWindowRect(host->Window(), &after);
            expect(each, "the pointer on a row shows its buttons, on that row only");
            expect(still && EqualRect(&before, &after), "showing them moves no row and changes no height");
            SendMessageW(host->Window(), WM_MOUSELEAVE, 0, 0); expect(revealed(0), "the pointer gone: hidden again"); }
        // 2. Accessible tree: each row a ListItem with its status, its actions Buttons (Invoke) inside the surface.
        const auto nodes = host->AccessibleNodes(); RECT w{}; GetWindowRect(host->Window(), &w);
        auto find = [&](const wchar_t* id, int item) -> const Accessibility::Node* { for (const auto& n : nodes) if (n.automationId == id && n.key == UI::ActionHit(item, 0) + (std::wstring(id) == L"DownloadCancel" ? 1 : 0)) return &n; return nullptr; };
        const auto* cancel1 = find(L"DownloadCancel", 1); const auto* pause1 = find(L"DownloadPause", 1); const auto* cancel2 = find(L"DownloadCancel", 2); const auto* resume2 = find(L"DownloadResume", 2);
        int rows = 0, cancelled4 = 0; bool statusOk = false;
        for (const auto& n : nodes) { if (n.automationId == L"DownloadItem") { ++rows; if (n.key == UI::Host::RowKeyBaseForTest() + 1 && n.status == Bytes(items[0].received, items[0].total) && !n.status.empty()) statusOk = true; } if (n.parent == UI::Host::RowKeyBaseForTest() + 4 && n.automationId == L"DownloadCancel") ++cancelled4; }
        expect(cancel1 && pause1 && !host->RevealShownForTest(1), "UIA: Pause and Cancel are in the tree while they are hidden");
        expect(rows == 4 && statusOk, "UIA: four ListItems, the active one says its progress");
        expect(cancel1 && pause1 && cancel2 && resume2 && cancel1->role == Accessibility::Role::Button && cancel1->name == L"Cancel download" && cancel1->parent == UI::Host::RowKeyBaseForTest() + 1,
               "UIA: Cancel download / Pause / Resume are Buttons under their row");
        expect(cancelled4 == 0, "UIA: a cancelled row offers no Cancel (only Remove)");
        if (cancel1 && pause1 && cancel2) {
            const RECT c = cancel1->bounds, pz = pause1->bounds;
            expect(c.left >= w.left && c.right <= w.right && c.right - c.left >= 20 && pz.right <= c.left && c.left == cancel2->bounds.left && c.right == cancel2->bounds.right,
                   "Cancel lane: inside the surface, >= 20 px, right of Pause, aligned across rows (long names stay under the mask)");
        }
        // 3. Pointer: the Cancel lane cancels THAT row; the name area does nothing (no accidental cancel / open).
        const float k = GetDpiForWindow(host->Window()) / 96.f;
        auto click = [&](float x, float y) { const LPARAM lp = MAKELPARAM(static_cast<int>(x * k), static_cast<int>(y * k)); SendMessageW(host->Window(), WM_MOUSEMOVE, 0, lp); Sleep(130); host->PaintForTest();   // the hand reaches the button, which shows meanwhile
            SendMessageW(host->Window(), WM_LBUTTONDOWN, MK_LBUTTON, lp); SendMessageW(host->Window(), WM_LBUTTONUP, 0, lp); };
        // 2b. Ticket 251: a press on a button nobody saw yet only shows the row's buttons; the next one acts.
        for (const bool reduced : {true, false}) {
            host->SetReducedMotion(reduced); const char* how = reduced ? "reduced motion" : "with motion";
            const auto spot = [&](const wchar_t* id, int item) { for (const auto& n : nodes) if (n.automationId == id && n.parent == UI::Host::RowKeyBaseForTest() + item) return MAKELPARAM((n.bounds.left + n.bounds.right) / 2 - w.left, (n.bounds.top + n.bounds.bottom) / 2 - w.top); return MAKELPARAM(-1, -1); };
            const auto press = [&](LPARAM at) { SendMessageW(host->Window(), WM_LBUTTONDOWN, MK_LBUTTON, at); SendMessageW(host->Window(), WM_LBUTTONUP, 0, at); };
            const auto leave = [&] { SendMessageW(host->Window(), WM_MOUSELEAVE, 0, 0); Sleep(160); host->PaintForTest(); };
            struct Case { const wchar_t* id; int item; Action action; };
            bool shown = true, acts = true, unpainted = true, touch = true, once = true, hides = true;
            for (const Case& c : {Case{L"DownloadCancel", 1, Action::Cancel}, Case{L"DownloadPause", 1, Action::Pause}, Case{L"DownloadShowInFolder", 3, Action::ShowInFolder}, Case{L"DownloadRemove", 4, Action::Remove}}) {
                const LPARAM at = spot(c.id, c.item); leave(); fired.clear();
                SendMessageW(host->Window(), WM_MOUSEMOVE, 0, at); press(at); shown = shown && fired.empty() && revealed(c.item);
                Sleep(130); host->PaintForTest(); press(at); acts = acts && fired.size() == 1 && fired[0] == std::pair<int, Action>{c.item, c.action};
                leave(); hides = hides && revealed(0); fired.clear();
                SendMessageW(host->Window(), WM_MOUSEMOVE, 0, at); Sleep(300); press(at); unpainted = unpainted && fired.empty();   // time went by, nothing was painted
                leave(); fired.clear(); const LPARAM mouse = SetMessageExtraInfo(0xFF515780);   // a finger: Windows takes the pointer away after each tap
                SendMessageW(host->Window(), WM_MOUSEMOVE, 0, at); press(at); SendMessageW(host->Window(), WM_MOUSELEAVE, 0, 0); touch = touch && fired.empty() && revealed(c.item);
                Sleep(300); host->PaintForTest(); SendMessageW(host->Window(), WM_MOUSEMOVE, 0, at); press(at); once = once && fired.size() == 1 && fired[0].second == c.action;
                SetMessageExtraInfo(mouse); leave();
            }
            std::printf("     %s, %s\n", name, how);
            expect(shown, "a press as fast as the pointer: the buttons show, nothing is cancelled, paused, removed or opened");
            expect(acts, "the next press acts, once"); expect(hides, "the mouse gone: the buttons hide again");
            expect(unpainted, "a button that was not painted yet does not act, however long ago the pointer came");
            expect(touch, "a tap shows the buttons, which stay for the next one"); expect(once, "the next tap acts, once");
        }
        host->SetReducedMotion(true); fired.clear(); SendMessageW(host->Window(), WM_MOUSELEAVE, 0, 0);
        {   bool found = false; for (const auto locale : {I18n::Locale::Fr, I18n::Locale::En}) {   // the link's width follows its label
                I18n::SetForProcess(locale); const auto labelled = host->AccessibleNodes(); const auto* link = static_cast<const Accessibility::Node*>(nullptr);
                for (const auto& n : labelled) if (n.automationId == L"DownloadsViewAll") link = &n;
                if (!link) continue;
                found = true; Chrome measure; const bool ready = SUCCEEDED(measure.InitOffscreen(root, 96, 300, 100));
                const float text = ready ? measure.TextWidth(TR(downloads_view_all), Panel::line, false, false, -.16f) : 0, wide = (link->bounds.right - link->bounds.left) * 96.f / GetDpiForWindow(host->Window());
                expect(link->name == (locale == I18n::Locale::Fr ? L"Voir tout" : L"View all") && text > 0 && std::abs(wide - text - 8) < 2, locale == I18n::Locale::Fr ? "fr: the link is « Voir tout », as wide as its text" : "en: the link is « View all », as wide as its text"); }
            I18n::SetForProcess(I18n::Locale::En); expect(found == (surface == 0), "the link is in the popover only"); }
        if (cancel1 && pause1) {
            const float cx = (cancel1->bounds.left + cancel1->bounds.right) / 2.f - w.left, cy = (cancel1->bounds.top + cancel1->bounds.bottom) / 2.f - w.top;
            fired.clear(); click(cx / k, cy / k);
            expect(fired.size() == 1 && fired[0].first == 1 && fired[0].second == Action::Cancel, "pointer: a click in the Cancel lane cancels that download");
            fired.clear(); click(Panel::textLeft + 20, cy / k);
            expect(fired.empty(), "pointer: a click on the row's name does nothing (no accidental cancel / open)");
            fired.clear(); click(((pause1->bounds.left + pause1->bounds.right) / 2.f - w.left) / k, cy / k);
            expect(fired.size() == 1 && fired[0].second == Action::Pause, "pointer: the Pause lane pauses, never cancels");
        }
        // 4. Keyboard: no close button any more: Tab walks Pause -> Cancel; Entrée activates Cancel.
        if (surface == 0) {
            SendMessageW(host->Window(), WM_MOUSELEAVE, 0, 0);
            fired.clear(); for (int i = 0; i < 2; ++i) { SendMessageW(host->Window(), WM_KEYDOWN, VK_TAB, 0); expect(revealed(1), "keyboard: the focus shows the row's buttons"); }
            SendMessageW(host->Window(), WM_KEYDOWN, VK_RETURN, 0);
            expect(fired.size() == 1 && fired[0].first == 1 && fired[0].second == Action::Cancel, "keyboard: Tab x2 + Entrée cancels the active download");
        }
        // 4b. No header: no close button in the tree, the focus order or under the pointer at its former place.
        {   bool closeNode = false; for (const auto& n : nodes) closeNode = closeNode || n.automationId == L"DownloadsClose" || n.name == TR(common_close);
            const auto order = host->FocusOrderForTest(); bool small = false; for (int hit : order) small = small || hit < UI::ViewAllHit;
            expect(!closeNode && !small, surface == 0 ? "popover: no close button (UIA, focus order)" : "drawer: no close button (UIA, focus order)");
            bool list = false; for (const auto& n : nodes) list = list || (n.role == Accessibility::Role::List && n.name == TR(downloads_history_title));
            expect(list, "UIA: the list keeps « Download history » as its name (not drawn)"); }
        // 4c. A finished row opens its file: a click anywhere on it but its buttons, Entrée on the focused row,
        //     UIA Invoke on its ListItem; all through the same hook as its Open action. Its buttons fire once.
        {   const Accessibility::Node* done = nullptr; const Accessibility::Node* paused = nullptr; const Accessibility::Node* stopped = nullptr; const Accessibility::Node* folder = nullptr; const Accessibility::Node* open3 = nullptr;
            for (const auto& n : nodes) {
                if (n.key == UI::Host::RowKeyBaseForTest() + 3) done = &n;
                if (n.key == UI::Host::RowKeyBaseForTest() + 2) paused = &n;
                if (n.key == UI::Host::RowKeyBaseForTest() + 4) stopped = &n;
                if (n.key == UI::ActionHit(3, 0)) folder = &n;
                if (n.key == UI::ActionHit(3, 1)) open3 = &n;
            }
            expect(done && paused && stopped && folder && open3 && done->focusable && !paused->focusable && stopped->focusable, "UIA: a finished row is focusable (Invoke opens it), a cancelled one too (its reason's tooltip, QA 16/12 Téléchargements 3); active rows are not");
            auto midY = [&](const Accessibility::Node* n) { return ((n->bounds.top + n->bounds.bottom) / 2.f - w.top) / k; };
            auto midX = [&](const Accessibility::Node* n) { return ((n->bounds.left + n->bounds.right) / 2.f - w.left) / k; };
            if (done && paused && stopped && folder && open3) {
                fired.clear(); click(Panel::textLeft + 20, midY(done));
                expect(fired.size() == 1 && fired[0].first == 3 && fired[0].second == Action::Open, "pointer: a click on a finished row's name opens the file (the Open hook)");
                fired.clear(); click(Panel::padding + 10, midY(done));
                expect(fired.size() == 1 && fired[0].second == Action::Open, "pointer: a click on a finished row's icon opens the file too");
                fired.clear(); click(midX(folder), midY(folder));
                expect(fired.size() == 1 && fired[0].first == 3 && fired[0].second == Action::ShowInFolder, "pointer: the folder button shows the folder, once, without opening the file");
                fired.clear(); click(midX(open3), midY(open3));
                expect(fired.size() == 1 && fired[0].first == 3 && fired[0].second == Action::Open, "pointer: the Open button opens once (no double fire with the row)");
                fired.clear(); click(Panel::textLeft + 20, midY(paused)); click(Panel::textLeft + 20, midY(stopped));
                expect(fired.empty(), "pointer: a paused or cancelled row's name does nothing");
                // Entrée on the focused row.
                const auto order = host->FocusOrderForTest(); const auto at = std::find(order.begin(), order.end(), UI::RowHit(3));
                bool rows = std::find(order.begin(), order.end(), UI::RowHit(4)) != order.end(); for (int id : {1, 2}) rows = rows && std::find(order.begin(), order.end(), UI::RowHit(id)) == order.end();
                expect(at != order.end() && at + 1 != order.end() && *(at + 1) == UI::ActionHit(3, 0) && rows, "focus order: a finished row comes before its buttons, a cancelled row is a stop; active rows are not");
                fired.clear(); for (size_t i = 0; i < order.size() && host->FocusForTest() != UI::RowHit(3); ++i) SendMessageW(host->Window(), WM_KEYDOWN, VK_TAB, 0);
                SendMessageW(host->Window(), WM_KEYDOWN, VK_RETURN, 0);
                expect(host->FocusForTest() == UI::RowHit(3) && fired.size() == 1 && fired[0].first == 3 && fired[0].second == Action::Open, "keyboard: Entrée on the focused finished row opens the file");
                fired.clear(); host->InvokeNodeForTest(UI::Host::RowKeyBaseForTest() + 3);
                expect(fired.size() == 1 && fired[0].first == 3 && fired[0].second == Action::Open, "UIA Invoke on a finished row opens the file");
                fired.clear(); host->InvokeNodeForTest(UI::Host::RowKeyBaseForTest() + 4); host->InvokeNodeForTest(UI::Host::RowKeyBaseForTest() + 1);
                expect(fired.empty(), "UIA Invoke on a cancelled or active row does nothing");
                items[2].missing = true; host->ModelChangedForTest(); fired.clear(); click(Panel::textLeft + 20, midY(done));
                expect(fired.empty(), "pointer: a finished row whose file is gone does nothing"); items[2].missing = false; host->ModelChangedForTest();
                // QA 16/12 Téléchargements 4 (review of #204): a second Entrée after the row changed under the focus never
                // removes a row or cancels a download. The fake hook changes nothing: the test changes the model as the host does.
                auto changed = [&] { if (surface == 0) pop.Changed(); else drawer.Changed(); };
                auto destructive = [&] { for (auto& f : fired) if (f.second == Action::Remove || f.second == Action::Cancel || f.second == Action::Discard) return true; return false; };
                auto focusedSafe = [&] { const int f = host->FocusForTest(); if (!f) return false; if (UI::IsRow(f)) return true;
                    for (const auto& it : items) if (it.id == UI::HitItem(f)) { const auto a = ActionsFor(it); const Action x = UI::HitSlot(f) == 0 ? a.first : a.second; return x != Action::Remove && x != Action::Cancel && x != Action::Discard && x != Action::None; }
                    return false; };
                // « Ouvrir » pressed twice on a file found gone (the row turns « Fichier supprimé », only « Retirer » left).
                SendMessageW(host->Window(), UI::Host::InvokeMessageForTest(), static_cast<WPARAM>(UI::ActionHit(3, 1)), 1);
                fired.clear(); SendMessageW(host->Window(), WM_KEYDOWN, VK_RETURN, 0);
                const bool opened = fired.size() == 1 && fired[0].second == Action::Open;
                items[2].missing = true; changed();
                fired.clear(); SendMessageW(host->Window(), WM_KEYDOWN, VK_RETURN, 0);
                expect(opened && focusedSafe() && UI::HitItem(host->FocusForTest()) != 3 && !destructive(), "keyboard: « Ouvrir » twice on a file found gone: the focus leaves for a safe target, the second Entrée removes nothing");
                items[2].missing = false; changed();
                // « Conserver » pressed twice: the keep fails (« Erreur de fichier », only « Retirer » in the same place) or
                // succeeds (« Ouvrir » there): never « Retirer ».
                const Item keepRow = items[3];
                for (bool fails : {true, false}) {
                    items[3] = keepRow; items[3].state = State::InProgress; items[3].held = true; items[3].received = items[3].total = 2048; changed();
                    SendMessageW(host->Window(), UI::Host::InvokeMessageForTest(), static_cast<WPARAM>(UI::ActionHit(4, 1)), 1);
                    fired.clear(); SendMessageW(host->Window(), WM_KEYDOWN, VK_RETURN, 0);
                    const bool kept = fired.size() == 1 && fired[0].first == 4 && fired[0].second == Action::Keep;
                    items[3].held = false; items[3].state = fails ? State::Failed : State::Completed; items[3].canResume = false; changed();
                    fired.clear(); SendMessageW(host->Window(), WM_KEYDOWN, VK_RETURN, 0);
                    expect(kept && focusedSafe() && !destructive(), fails ? "keyboard: « Conserver » twice, the keep fails: the second Entrée never lands on « Retirer »"
                                                                        : "keyboard: « Conserver » twice, the keep succeeds: the second Entrée is no removal");
                }
                items[3] = keepRow; changed();
            }
        }
        // 4d. QA 16/12 Téléchargements N2: a long name (cut, its extension gone) carries its whole name as a tip over the
        //     visible part of the name; a short one has none; the buttons keep their own tips.
        {   const auto& tips = host->TipsForTest();
            const auto* longName = tips.ToolForTest(static_cast<UINT_PTR>(UI::RowHit(1)));
            expect(longName && longName->text == FileName(items[0].path) && tips.ToolForTest(static_cast<UINT_PTR>(UI::RowHit(2))) == nullptr && tips.ToolForTest(static_cast<UINT_PTR>(UI::RowHit(3))) == nullptr,
                   surface == 0 ? "popover: a long file name has a tip with the whole name; short names none" : "drawer: a long file name has a tip with the whole name; short names none");
            const auto* pause = tips.ToolForTest(static_cast<UINT_PTR>(UI::ActionHit(1, 0)));
            expect(pause && pause->text == TipFor(Action::Pause) && longName && longName->rect.right <= pause->rect.left, "the name's tip stops before the row's buttons (their tips stay theirs)");
        }
        // 5. UI Automation Invoke reaches the same action.
        fired.clear(); SendMessageW(host->Window(), UI::Host::InvokeMessageForTest(), static_cast<WPARAM>(UI::ActionHit(2, 1)), 0);
        expect(fired.size() == 1 && fired[0].first == 2 && fired[0].second == Action::Cancel, "UIA Invoke: Cancel of the paused download");
        fired.clear(); SendMessageW(host->Window(), UI::Host::InvokeMessageForTest(), static_cast<WPARAM>(UI::ActionHit(4, 1)), 0);
        bool cancelFired = false; for (auto& f : fired) if (f.second == Action::Cancel) cancelFired = true;
        expect(!cancelFired, "UIA Invoke: no Cancel on a cancelled row (its slot is Remove: disabled for Cancel)");
        // 6. A row that stops being active, no pointer and no focus on it: its buttons stay hidden.
        SendMessageW(host->Window(), WM_MOUSELEAVE, 0, 0);   // pointer gone, keyboard focus on the finished row: only the model decides
        SendMessageW(host->Window(), UI::Host::InvokeMessageForTest(), static_cast<WPARAM>(UI::RowHit(3)), 1);
        items[0].state = State::Cancelled; host->ModelChangedForTest();
        expect(!host->RevealShownForTest(1), surface == 0 ? "after cancel: the row's actions hide (no hover)" : "drawer: after cancel the actions hide");
        items[0].state = State::InProgress;
        // 7. QC Téléchargements 12 / N3: the list changes. What stays glides from where it shows to its new place on the
        //    sections' fold; a departure folds away (a ghost, never hit); an arrival unfolds; an interruption turns from
        //    where things show; reduced motion: at once. The popover's height glides with its rows.
        {   const auto keep = items; const auto fold = DrawerMotion::fold;
            host->SetReducedMotion(true); host->RelayoutForTest(Motion::Now()); host->SetReducedMotion(false);
            auto top = [&](int id, Motion::Time t) { return host->RowForTest(id, t).top; };
            const Motion::Time t0 = Motion::Now(); const float top2 = top(2, t0), top3 = top(3, t0);
            const float h0 = surface == 0 ? pop.HeightForTest(t0) : 0.f;
            items.erase(items.begin() + 1);   // « Retirer de l'historique » on the paused row
            expect(host->RelayoutForTest(t0) && host->GlidingForTest(t0), surface == 0 ? "popover: a removed row starts a glide" : "drawer: a removed row starts a glide");
            expect(std::abs(top(3, t0) - top3) < .5f && host->GhostsForTest() == 1, "the row below stays where it shows, the removed one folds away as a ghost");
            const float mid = top(3, t0 + fold / 2);
            expect(mid < top3 - 1 && mid > top2 + 1, "halfway: the row below is between its old and new places");
            const Motion::Time t1 = t0 + fold + Motion::Milliseconds(20);
            expect(std::abs(top(3, t1) - top2) < .5f && !host->GlidingForTest(t1), "settled: the row below took the removed row's place");
            if (surface == 0) {
                const float h1 = pop.SettledHeightForTest();
                expect(h1 < h0 - 1 && std::abs(pop.HeightForTest(t0) - h0) < .5f && pop.HeightForTest(t0 + fold / 2) < h0 - .5f && pop.HeightForTest(t0 + fold / 2) > h1 + .5f && std::abs(pop.HeightForTest(t1) - h1) < .5f,
                       "popover: the window's height glides from the old height to the new one");
            }
            host->PruneForTest(t1);
            expect(host->GhostsForTest() == 0, "the ghost is gone once folded");
            // An arrival at the top, interrupted halfway by its removal: nothing jumps.
            Item fresh; fresh.id = 9; fresh.state = State::Completed; fresh.path = L"C:\\d\\new.txt";
            const float top1 = top(1, t1);
            items.insert(items.begin(), fresh);
            host->RelayoutForTest(t1);
            expect(host->RowForTest(9, t1).opacity < .01f && std::abs(top(1, t1) - top1) < .5f, "an arrival starts unseen, the rows below where they show");
            const Motion::Time t2 = t1 + fold / 2; const float o9 = host->RowForTest(9, t2).opacity, before = top(1, t2);
            expect(o9 > .05f && o9 < .95f && before > top1 + 1, "halfway: the arrival is fading in, the rows below make room");
            items.erase(items.begin());
            host->RelayoutForTest(t2);
            expect(std::abs(top(1, t2) - before) < .5f && host->GhostsForTest() == 1, "interrupted: the rows turn back from where they show, the arrival folds away from its own state");
            const Motion::Time t3 = t2 + fold + Motion::Milliseconds(20);
            expect(std::abs(top(1, t3) - top1) < .5f && !host->GlidingForTest(t3), "interrupted: back at the old place");
            host->PruneForTest(t3);
            // Reduced motion: at once.
            host->SetReducedMotion(true); const float top4 = top(4, t3);
            items.erase(items.begin());
            expect(!host->RelayoutForTest(t3) && top(4, t3) < top4 - 1 && host->GhostsForTest() == 0 && !host->GlidingForTest(t3), "reduced motion: the list changes at once");
            items = keep; host->RelayoutForTest(t3);
        }
        // 8. A removed program's row keeps its own picture until it has faded out, even if an icon arrives meanwhile
        //    (src/download-icons.h; Windows replaced here). The icons of files no longer listed go after that.
        {   const auto keep = items; const std::wstring program = L"C:\\d\\fading.exe"; auto& service = NativeChrome::Downloads::Icons::Service::Get();
            service.ReadForTest([](const std::wstring&, bool, NativeChrome::Downloads::Icons::Icon& out) { out.ok = true; out.width = out.height = 48; out.bgra.assign(48 * 48 * 4, 0xFF); return true; });
            Item own; own.id = 19; own.state = State::Completed; own.path = program; own.started = items.front().started; own.total = own.received = 10; items.insert(items.begin(), own);
            auto paint = [&] { SendMessageW(host->Window(), WM_PAINT, 0, 0); };
            host->SetReducedMotion(true); host->RelayoutForTest(Motion::Now()); paint(); service.WaitIdleForTest(20000); paint(); host->SetReducedMotion(false);
            expect(host->IconKnownForTest(program) && host->IconKnownForTest(L".exe"), "a program's row: its type's icon first, then its own");
            const Motion::Time t4 = Motion::Now(); items.erase(items.begin()); host->RelayoutForTest(t4);
            SendMessageW(host->Window(), UI::View::ThumbnailMessage, 0, 0); const auto reads = service.ReadsForTest();
            const bool fading = host->GhostsForTest() == 1 && host->IconKnownForTest(program); paint();
            expect(fading && host->IconKnownForTest(program) && service.ReadsForTest() == reads, "an icon arrives while the row fades out: the row keeps its own, not asked for again");
            host->PruneForTest(t4 + DrawerMotion::fold + Motion::Milliseconds(20));
            expect(host->GhostsForTest() == 0 && !host->IconKnownForTest(program), "faded out: its icon goes");
            service.ReadForTest(nullptr); items = keep; host->SetReducedMotion(true); host->RelayoutForTest(Motion::Now()); host->SetReducedMotion(false);
        }
        (void)name; host->Dispose(); DestroyWindow(host->Window());
    }
    // N2 on the « À confirmer » card: its long name (the file the user must decide on) has the whole name as a tip.
    for (const wchar_t* path : {L"C:\\d\\facture-decembre-2026-client-dupont-version-finale-signee.pdf.exe", L"C:\\d\\a.exe"}) {
        std::vector<Item> held(1); held[0].id = 9; held[0].path = path; held[0].state = State::InProgress; held[0].held = true; held[0].received = held[0].total = 2048;
        UI::Popover pop; if (!pop.Create(wc.hInstance, owner, root, &held, hooks)) { expect(false, "card tip: popover created"); continue; }
        pop.ShowForTest(Panel::width, 400);
        const auto* tip = pop.TipsForTest().ToolForTest(static_cast<UINT_PTR>(UI::RowHit(9)));
        if (std::wstring(path).size() > 20) expect(tip && tip->text == FileName(path), "held card: a long name has a tip with the whole name");
        else expect(tip == nullptr, "held card: a short name has no tip");
        pop.Dispose(); DestroyWindow(pop.Window());
    }
    DestroyWindow(owner);
    return failures;
}

// ---- QA 16/12 Téléchargements 3: a failure's short reason, its sentence and code in a tooltip (hover and keyboard) ----
static int FailureTipChecks(const std::wstring& root) {
    using namespace NativeChrome; using namespace NativeChrome::Downloads; namespace UI = NativeChrome::DownloadsUI;
    int failures = 0; auto expect = [&](bool ok, const char* what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++failures; };
    I18n::SetForProcess(I18n::Locale::En);
    WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"DownloadFailureTipOwner"; RegisterClassW(&wc);
    HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"", WS_POPUP, -12000, -12000, 10, 10, nullptr, nullptr, wc.hInstance, nullptr);
    std::vector<Item> items(3);
    items[0].id = 1; items[0].state = State::Failed; items[0].path = L"C:\\d\\full.zip"; items[0].reason = ReasonFor(Engine::FileNoSpace); items[0].uri = L"https://example.test/full.zip";
    items[1].id = 2; items[1].state = State::Failed; items[1].path = L"C:\\d\\old.zip"; items[1].reason = L"Disk quota exceeded";   // stored by an old version
    items[2].id = 3; items[2].state = State::Cancelled; items[2].path = L"C:\\d\\stopped.bin";
    expect(FailureText(items[0].reason) == L"Disk full" && FailureText(items[0].reason).find(L"Failed") == std::wstring::npos, "T3: the row shows the short reason alone (no « Failed · »)");
    const auto help = FailureTip(items[0]);
    expect(help.sentence == L"There isn\u2019t enough space left on drive C. Free up some space, then try again." && help.code == L"Code: FILE_NO_SPACE", "T3: the tooltip names the real drive, then « Code: FILE_NO_SPACE »");
    { Item d = items[0]; d.path = L"e:\\photos\\full.zip"; expect(FailureTip(d).sentence.find(L":.") == std::wstring::npos && FailureTip(d).sentence.find(L"drive E.") != std::wstring::npos, "QA N1 lot: the drive is its letter alone (« drive E. », never « E:. »)"); }
    { Item d = items[0]; d.path = L"\\\\server\\share\\full.zip"; expect(FailureTip(d).sentence.empty(), "T3: no drive letter (network path): no sentence naming a drive"); }
    { Item d = items[0]; d.reason = ReasonFor(Engine::FileAccessDenied); d.path = L"D:\\Work\\Reports\\a.pdf"; expect(FailureTip(d).sentence == L"Windows won\u2019t save to \u201cReports\u201d. Try again and choose another folder.", "T3: « Protected folder » names the folder, never its path"); }
    expect(FailureTip(items[1]).sentence.empty() && FailureTip(items[2]).code == L"Code: USER_CANCELED", "T3: text from an old version has no tooltip; a cancel has its own, with USER_CANCELED");
    {   Item b = items[0]; b.reason = ReasonFor(Engine::ReasonFileBlockedByPolicy);
        expect(FailureText(b.reason) == L"Blocked \u00b7 security policy" && FailureTip(b).sentence == L"A security policy blocks this download. Ask your administrator if you need this file.", "T3: a block keeps its line; its tooltip adds the next step"); }
    std::vector<std::pair<int, Action>> fired;
    UI::Host::Hooks hooks; hooks.schedule = [](Motion::Time) {}; hooks.action = [&](int id, Action a) { fired.push_back({id, a}); };
    UI::Popover pop;
    if (pop.Create(wc.hInstance, owner, root, &items, hooks)) {
        pop.ShowForTest(Panel::width, Panel::Height(3, false));
        const auto* tip = pop.TipsForTest().ToolForTest(UI::ReasonTip(1));
        expect(tip && tip->text == help.sentence && tip->detail == help.code, "T3: the reason carries the sentence and the code line as its tooltip");
        if (tip) {
            const float k = GetDpiForWindow(pop.Window()) / 96.f; const auto d = Panel::Detail(Panel::RowTop(0));
            expect(tip->rect.left == static_cast<LONG>(d.left * k + .5f) && tip->rect.top >= static_cast<LONG>(d.top * k) && tip->rect.right <= static_cast<LONG>(Panel::MaskSolid() * k + 1), "T3: the tooltip's target is the reason, left of the buttons");
        }
        expect(pop.TipsForTest().ToolForTest(UI::ReasonTip(2)) == nullptr && pop.TipsForTest().ToolForTest(UI::ReasonTip(3)) != nullptr, "T3: no tooltip for old text; the cancel has one");
        const auto order = pop.FocusOrderForTest();
        expect(std::find(order.begin(), order.end(), UI::RowHit(1)) != order.end() && std::find(order.begin(), order.end(), UI::RowHit(2)) == order.end(), "T3: the keyboard reaches a failed row with a sentence, not one without");
        for (size_t i = 0; i < order.size() && pop.FocusForTest() != UI::RowHit(1); ++i) SendMessageW(pop.Window(), WM_KEYDOWN, VK_TAB, 0);
        expect(pop.FocusForTest() == UI::RowHit(1) && pop.TipsForTest().CurrentForTest() == UI::ReasonTip(1), "T3: keyboard focus on the row shows the same tooltip as hover");
        fired.clear(); SendMessageW(pop.Window(), WM_KEYDOWN, VK_RETURN, 0);
        expect(fired.empty(), "T3: Entrée on a failed row does nothing");
        SendMessageW(pop.Window(), WM_KEYDOWN, VK_TAB, 0);
        expect(pop.TipsForTest().CurrentForTest() != UI::ReasonTip(1), "T3: Tab to its button hides the row's tooltip");
        bool named = false;
        for (const auto& n : pop.AccessibleNodes()) if (n.key == UI::Host::RowKeyBaseForTest() + 1) named = n.name == L"full.zip, Failed: Disk full. " + help.sentence && n.focusable;
        expect(named, "T3: UI Automation reads « <file>, Failed: <reason>. <sentence> »");
        bool retry = false; for (const auto& n : pop.AccessibleNodes()) if (n.key == UI::ActionHit(1, 0)) retry = n.automationId == L"DownloadRetry" && n.name == L"Retry full.zip";
        expect(retry, "T1: the Retry button reads « Retry <file> »");
        pop.Dispose(); DestroyWindow(pop.Window());
    } else expect(false, "T3: popover created");
    DestroyWindow(owner);
    return failures;
}

// ---- QA 16/12 Téléchargements N1: a « Conserver » whose file could not be placed: kept aside, or not kept ----
// ---- ticket 251: a finished row dragged out as a file, the popover opened at hover ----
// The front, asked for as a click would give it. Windows may refuse it to a program started in the background, and gives none
// on a desktop that is not displayed: what depends on it then says NOT PLAYED, never « ok ».
static bool TakeFront(HWND h) {
    SetForegroundWindow(h); const HWND other = GetForegroundWindow(); if (other == h) return true;
    const DWORD thread = other ? GetWindowThreadProcessId(other, nullptr) : 0, mine = GetCurrentThreadId();
    if (thread && thread != mine && AttachThreadInput(mine, thread, TRUE)) { SetForegroundWindow(h); AttachThreadInput(mine, thread, FALSE); }
    return GetForegroundWindow() == h;
}
// The end of a drag without a hand: Windows' own drag loop, the button let go at once where the real pointer is (never moved
// here: the windows come under it). The button is this thread's own idea of it, never the real one.
// What in the machine keeps such a drag from being played: the pointer, or another program. Never our own windows: those are judged.
static bool Foreign(HWND h) { DWORD pid = 0; if (h) GetWindowThreadProcessId(h, &pid); return pid && pid != GetCurrentProcessId(); }
static std::string Obstacle(HWND on, POINT at) {
    POINT p{}; if (!GetCursorPos(&p)) return "the pointer cannot be read";
    if (p.x != at.x || p.y != at.y) return "the pointer moved";
    const HWND under = WindowFromPoint(at); if (under == on || (under && !Foreign(under))) return {};
    char name[80]{}; if (under) GetClassNameA(under, name, 80);
    return under ? std::string("another program's window under the pointer: ") + name : "no window under the pointer";
}
static DWORD LastInput() { LASTINPUTINFO info{sizeof(info), 0}; GetLastInputInfo(&info); return info.dwTime; }
static std::string obstacle; static ULONGLONG longestDrag = 0;   // seen by the last DropHere; the longest drag loop, milliseconds
static void Button(bool down) { BYTE keys[256]{}; GetKeyboardState(keys); keys[VK_LBUTTON] = down ? 0x80 : 0; SetKeyboardState(keys); }
struct LetGo final : IDropSource {
    HWND on; POINT at; LetGo(HWND window, POINT point) : on(window), at(point) {}
    std::atomic<bool> strayed{false};   // an obstacle came during the drag: given up, never let go elsewhere
    DWORD shown = 99; std::atomic<int> told{0};   // the last effect Windows showed at the pointer (no operation is « not allowed »), how many times
    STDMETHODIMP QueryInterface(REFIID id, void** out) override { *out = id == IID_IUnknown || id == IID_IDropSource ? this : nullptr; return *out ? S_OK : E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP QueryContinueDrag(BOOL, DWORD keys) override { return keys & MK_LBUTTON ? S_OK : !strayed && WindowFromPoint(at) == on && Obstacle(on, at).empty() ? DRAGDROP_S_DROP : DRAGDROP_S_CANCEL; }
    STDMETHODIMP GiveFeedback(DWORD effect) override { shown = effect; if (++told > 1) Button(false); return DRAGDROP_S_USEDEFAULTCURSORS; }
};
// `on`: the window that must be under the pointer (at `at`), now and all along; never a drop on a window that is not this test's.
static HRESULT DropHere(HWND on, POINT at, PCIDLIST_ABSOLUTE pidl, DWORD* effect, DWORD* shown) {
    *effect = *shown = 99; obstacle = Obstacle(on, at); if (!obstacle.empty() || WindowFromPoint(at) != on) return E_ABORT;
    IDataObject* data = nullptr; if (FAILED(FileDrag::Ole()) || FAILED(FileDrag::DataObject(pidl, &data))) return E_FAIL;
    // Windows' loop waits for the mouse: moves on the spot, sent to the window that holds it. It drops where the move says, not
    // where the pointer is: without the place it is the screen's corner, another program's window.
    LetGo source(on, at); std::atomic<bool> over{false}; const DWORD thread = GetCurrentThreadId(); const ULONGLONG began = GetTickCount64(); std::string seen;
    std::thread hand([&] { HWND holds = nullptr;
        while (!over) {
            if (seen.empty() && !(seen = Obstacle(on, at)).empty()) source.strayed = true;
            GUITHREADINFO info{}; info.cbSize = sizeof(info); if (GetGUIThreadInfo(thread, &info) && info.hwndCapture) holds = info.hwndCapture;
            POINT p = at; if (holds && ScreenToClient(holds, &p)) PostMessageW(holds, WM_MOUSEMOVE, source.told > 1 ? 0 : MK_LBUTTON, MAKELPARAM(p.x, p.y));
            if (GetTickCount64() - began > 60000) { std::printf("FAIL drag: Windows' drag loop never ended (told %d times, capture %p)\n", source.told.load(), static_cast<void*>(info.hwndCapture)); std::fflush(stdout); ExitProcess(3); }   // never a run stopped for good; a loop takes a fraction of a second (longestDrag)
            Sleep(5); } });
    Button(true); const HRESULT hr = DoDragDrop(data, &source, FileDrag::Effects, effect);
    Button(false); over = true; hand.join(); data->Release(); obstacle = seen; longestDrag = std::max(longestDrag, GetTickCount64() - began); *shown = source.shown; for (DWORD* e : {effect, shown}) *e &= ~static_cast<DWORD>(DROPEFFECT_SCROLL);
    return hr;
}
// The browser's part: it owns the popover and opens the files dropped on it.
static int filesDropped = 0;
static LRESULT CALLBACK OwnerProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_DROPFILES) { filesDropped += static_cast<int>(DragQueryFileW(reinterpret_cast<HDROP>(w), 0xFFFFFFFF, nullptr, 0)); DragFinish(reinterpret_cast<HDROP>(w)); return 0; }
    return DefWindowProcW(h, msg, w, l);
}
static int DragChecks(const std::wstring& root, const std::wstring& out) {
    namespace UI = NativeChrome::DownloadsUI;
    int failures = 0; auto expect = [&](bool ok, const char* what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++failures; };
    {   // Who may leave: only a finished file that is there.
        Item i; i.path = L"C:\\d\\a.pdf"; auto can = [&](State s) { i.state = s; return UI::Draggable(i); };
        const bool others = can(State::InProgress) || can(State::Paused) || can(State::Failed) || can(State::Cancelled);
        expect(can(State::Completed) && !others, "drag: a finished file only, never one in progress, paused, failed or cancelled");
        i.state = State::Completed; i.missing = true; const bool gone = UI::Draggable(i); i.missing = false;
        i.state = State::InProgress; i.held = true; const bool held = UI::Draggable(i); i.held = false; i.checking = true; const bool checking = UI::Draggable(i);
        Item aside; aside.state = State::Failed; aside.reason = ReasonCode(I18n::Id::download_kept_name_taken); aside.kept = L"C:\\k\\a";
        expect(!gone && !held && !checking && !UI::Draggable(aside), "drag: never a deleted or moved file, nor one that waits for « Keep » or « Save as… », nor one being checked");
        expect(!FileDrag::PastThreshold({10, 10}, {14, 6}, 4, 4) && FileDrag::PastThreshold({10, 10}, {15, 10}, 4, 4) && FileDrag::PastThreshold({10, 10}, {10, 5}, 4, 4), "drag: starts past Windows' distance, either way");
    }
    const std::wstring file = out + L"\\d\u00e9pos\u00e9 251.txt"; { std::FILE* f = _wfopen(file.c_str(), L"wb"); if (f) { std::fputs("ticket 251", f); std::fclose(f); } }
    auto pump = [](int ms, const std::function<bool()>& done) { const ULONGLONG end = GetTickCount64() + ms; MSG m; while (!done() && GetTickCount64() < end) { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) if (m.message != WM_MOUSELEAVE) DispatchMessageW(&m); Sleep(5); } };   // the real pointer is not over these windows: its « leave » would undo the press the test sends
    {   // The data object: the Shell's, for that very file, and a copy is all it asks for.
        auto probe = FileDrag::Ask(file, nullptr, WM_NULL, 0); pump(5000, [&] { return probe->state != FileDrag::Probe::Asking; });
        expect(probe->state == FileDrag::Probe::There && probe->pidl, "drag: the file is looked at on another thread, and found");
        IDataObject* data = nullptr; const HRESULT hr = probe->pidl ? FileDrag::DataObject(probe->pidl, &data) : E_FAIL;
        expect(SUCCEEDED(hr) && data && FileDrag::Effects == DROPEFFECT_COPY, "drag: Explorer's own data object, DROPEFFECT_COPY the only effect offered");
        if (data) {
            FORMATETC drop{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}; STGMEDIUM m{}; std::wstring path(1024, L'\0'); UINT count = 0;
            if (SUCCEEDED(data->GetData(&drop, &m))) { count = DragQueryFileW(static_cast<HDROP>(m.hGlobal), 0xFFFFFFFF, nullptr, 0); path.resize(DragQueryFileW(static_cast<HDROP>(m.hGlobal), 0, path.data(), 1024)); ReleaseStgMedium(&m); }
            wchar_t full[1024]{}, asked[1024]{}; GetLongPathNameW(path.c_str(), full, 1024); { wchar_t a[1024]{}; GetFullPathNameW(file.c_str(), 1024, a, nullptr); GetLongPathNameW(a, asked, 1024); }
            expect(count == 1 && *full && _wcsicmp(full, asked) == 0, "drag: one file in it, that one (CF_HDROP: folders, other programs, web pages)");
            FORMATETC wish{static_cast<CLIPFORMAT>(RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT)), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}; STGMEDIUM e{}; DWORD effect = 0;
            if (SUCCEEDED(data->GetData(&wish, &e))) { if (auto* p = static_cast<DWORD*>(GlobalLock(e.hGlobal))) { effect = *p; GlobalUnlock(e.hGlobal); } ReleaseStgMedium(&e); }
            expect(effect == DROPEFFECT_COPY, "drag: its preferred effect is a copy");
            data->Release();
        }
        auto none = FileDrag::Ask(out + L"\\never there.bin", nullptr, WM_NULL, 0); pump(5000, [&] { return none->state != FileDrag::Probe::Asking; });
        expect(none->state == FileDrag::Probe::Gone && !none->pidl, "drag: a file that is not there is said gone");
    }
    WNDCLASSW wc{}; wc.lpfnWndProc = OwnerProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"DownloadDragTestOwner"; RegisterClassW(&wc);
    HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"", WS_POPUP, -12000, -12000, 10, 10, nullptr, nullptr, wc.hInstance, nullptr); DragAcceptFiles(owner, TRUE);
    std::vector<Item> items(3);
    items[0].id = 1; items[0].state = State::Completed; items[0].path = file;
    items[1].id = 2; items[1].state = State::InProgress; items[1].received = 10; items[1].total = 100; items[1].path = L"C:\\d\\running.zip";
    items[2].id = 3; items[2].state = State::Completed; items[2].path = out + L"\\never there.bin";
    std::vector<std::pair<int, Action>> fired; int drags = 0, gone = 0, ended = 0; HRESULT refuse = S_OK, told = S_OK; std::wstring dragged; bool stayed = false, busy = false, letGo = false, inFront = false; DWORD took = 0, shown = 0; POINT hand{}; HWND comes = nullptr; UI::Popover pop; UI::Drawer drawer;
    UI::Host::Hooks hooks; hooks.schedule = [](Motion::Time) {}; hooks.action = [&](int id, Action a) { fired.push_back({id, a}); };
    hooks.fileGone = [&](int id) { gone = id; }; hooks.dragged = [&](int, HRESULT hr, DWORD) { ++ended; told = hr; };
    hooks.drag = [&](HWND, PCIDLIST_ABSOLUTE pidl, DWORD* effect) -> HRESULT {
        ++drags; wchar_t p[MAX_PATH]{}; SHGetPathFromIDListW(pidl, p); dragged = p; busy = pop.Busy(); inFront = GetForegroundWindow() == pop.Window();
        if (letGo) { const HRESULT hr = DropHere(pop.Window(), hand, pidl, effect, &shown); took = *effect; return hr; }
        if (comes) { SetForegroundWindow(comes); *effect = DROPEFFECT_COPY; return DRAGDROP_S_DROP; }   // the other program that took the file comes to the front
        SendMessageW(pop.Window(), WM_ACTIVATE, WA_INACTIVE, 0); stayed = pop.Visible();   // another program comes to the front during the gesture
        if (FAILED(refuse)) return refuse;
        *effect = DROPEFFECT_COPY; return DRAGDROP_S_DROP; };
    const bool made = pop.Create(wc.hInstance, owner, root, &items, hooks) && drawer.Create(wc.hInstance, owner, root, &items, hooks); expect(made, "drag: surfaces created");
    if (made) {
        pop.StayForTest(true); pop.ShowForTest(Panel::width, Panel::Height(3, true)); const float k = GetDpiForWindow(pop.Window()) / 96.f;
        auto at = [&](UI::Host& host, int id, float dx) { return MAKELPARAM(static_cast<int>((Panel::textLeft + 20 + dx) * k), static_cast<int>((host.RowForTest(id, Motion::Now()).top + 12) * k)); };
        auto gesture = [&](UI::Host& host, int id, float dx, int wait) {
            fired.clear(); drags = gone = 0; dragged.clear();
            SendMessageW(host.Window(), WM_MOUSEMOVE, 0, at(host, id, 0)); SendMessageW(host.Window(), WM_LBUTTONDOWN, MK_LBUTTON, at(host, id, 0));
            SendMessageW(host.Window(), WM_MOUSEMOVE, MK_LBUTTON, at(host, id, dx));
            if (wait) pump(wait, [&] { return drags || gone; });
            SendMessageW(host.Window(), WM_LBUTTONUP, 0, at(host, id, dx)); };
        gesture(pop, 1, 1, 200);
        expect(drags == 0 && fired.size() == 1 && fired[0] == std::pair<int, Action>{1, Action::Open}, "a click, the hand moving a little: the file opens, as before");
        gesture(pop, 1, 40, 5000);
        expect(drags == 1 && ended == 1 && fired.empty() && _wcsicmp(dragged.substr(dragged.find_last_of(L'\\') + 1).c_str(), FileName(file).c_str()) == 0, "a finished row dragged: one drag of its file, and the file never opens");
        expect(stayed && busy && pop.Visible() && !pop.Busy(), "the popover stays open during the gesture, even when another program comes to the front");
        refuse = HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED); gesture(pop, 1, 40, 5000); refuse = S_OK;
        expect(drags == 1 && told == HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED) && fired.empty() && pop.Visible() && !pop.Busy(), "a drag Windows refuses: told with its reason, the file never opens");
        expect(!FileDrag::Reason(HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED), 0).empty() && FileDrag::Reason(HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED), 0).back() != L'\n' && FileDrag::Reason(E_FAIL, 0).empty(), "Windows' reason in its own words, none for an « unspecified error »");
        gesture(pop, 1, 40, 0); pump(300, [] { return false; });
        expect(fired.empty(), "dragged and let go at once: never opens the file");
        gesture(pop, 2, 40, 300); expect(drags == 0 && fired.empty(), "a download in progress does not leave");
        gesture(pop, 3, 40, 5000); expect(drags == 0 && gone == 3 && fired.empty(), "a file gone since the list was shown: no drag, its row is told");
        drawer.ShowForTest(Panel::width + DrawerLayout::margin, 728);
        gesture(drawer, 1, 40, 300); expect(drags == 0, "« View all » keeps its rows in place");
        // Opened at hover: no activation by a press, still so after a drag; a click in it keeps it open.
        pop.AtHoverForTest(true);
        expect(pop.AtHover() && SendMessageW(pop.Window(), WM_MOUSEACTIVATE, reinterpret_cast<WPARAM>(owner), MAKELPARAM(HTCLIENT, WM_LBUTTONDOWN)) == MA_NOACTIVATE, "at hover: a press does not take the focus");
        const HWND before = GetForegroundWindow(); TakeFront(owner);   // the browser in front, as when its popover opens
        gesture(pop, 1, 40, 5000); expect(drags == 1 && pop.AtHover(), "at hover: a drag leaves it at hover (the pointer out: the grace, then it closes)");
        const bool gaveBack = inFront; if (gaveBack) expect(GetForegroundWindow() == owner, "at hover: after the drag the browser is in front again");
        else std::printf("NOT PLAYED  at hover: a drag leaves it at hover while it gives the front back: Windows did not let this test have the front\n");
        const HWND other = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"", WS_POPUP, -12000, -12000, 10, 10, nullptr, nullptr, wc.hInstance, nullptr);
        if (gaveBack) {
            comes = other; gesture(pop, 1, 40, 5000); comes = nullptr;
            expect(drags == 1 && inFront && GetForegroundWindow() == other && pop.AtHover(), "at hover: another program took the file and the front: the front stays its own");
            TakeFront(owner); pop.AtHoverForTest(true); gesture(pop, 1, 40, 5000);
        }
        SendMessageW(pop.Window(), WM_ACTIVATE, WA_INACTIVE, 0); expect(!pop.Visible(), "at hover: the front lost after the drag, a click elsewhere: it closes, as before");
        DestroyWindow(other); pop.ShowForTest(Panel::width, Panel::Height(3, true)); pop.AtHoverForTest(true);
        pop.Hide(false); expect(!pop.AtHover() && pop.hiddenAt == 0, "closed by the hover: the next click on the icon opens it");
        pop.ShowForTest(Panel::width, Panel::Height(3, true)); pop.AtHoverForTest(true);
        SendMessageW(pop.Window(), WM_LBUTTONDOWN, MK_LBUTTON, at(pop, 2, 0)); SendMessageW(pop.Window(), WM_LBUTTONUP, 0, at(pop, 2, 0));
        expect(pop.Visible() && !pop.AtHover(), "at hover: a click in it keeps it open, as after a click on the icon");
        pop.AtHoverForTest(true); pop.Stay(); expect(!pop.AtHover() && pop.Visible(), "at hover, then a click on the icon or a file to decide on: it stays");
        pop.Hide(false); drawer.Hide(false, false);
        // Let go on the popover itself: nothing opens, it stays. Opened from the toolbar, the column and the compact column, at
        // hover and by a click, over a browser window of the usual size and of the release runner's (1044 x 788, all its screen allows).
        // An obstacle of the machine (Obstacle, the front taken by another program) is no answer: the same drag again, four times
        // at most, then NOT PLAYED. What is played is judged as it is.
        letGo = true; items[2].path = file; int played = 0, unplayed = 0, blocked = 0; std::string wrong, why;
        for (const SIZE size : {SIZE{1180, 815}, SIZE{1044, 788}}) for (const char* from : {"toolbar", "column", "compact column"}) for (const bool hover : {true, false}) for (const int id : {1, 3}) {
            const auto px = [&](float dip) { return static_cast<int>(dip * k); };
            auto place = [&](bool popover) {   // src/main.cpp ShowDownloads, the three layouts; the row under the pointer
                RECT o{0, 0, size.cx, size.cy}; GetCursorPos(&hand);
                auto open = [&] {
                    SetWindowPos(owner, HWND_TOPMOST, o.left, o.top, size.cx, size.cy, SWP_NOACTIVATE | SWP_SHOWWINDOW);
                    if (from[0] == 't') pop.Show({o.right - px(6 + 28), o.top + px(48), o.right - px(6), o.top + px(84 - Panel::anchorGap)}, hover);
                    else pop.ShowFrom(static_cast<float>(o.left + px(from[2] == 'l' ? 8.f : 48.f)), static_cast<float>(o.bottom - px(from[2] == 'l' ? 48.f : 40.f)), hover);
                    SetWindowPos(pop.Window(), HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); };
                TakeFront(owner); open(); RECT r{}; GetWindowRect(pop.Window(), &r); const LPARAM row = at(pop, id, 0);
                pop.Hide(false); OffsetRect(&o, hand.x - r.left - GET_X_LPARAM(row), hand.y - r.top - GET_Y_LPARAM(row)); open();
                if (!popover) pop.Hide(false);   // the browser window is under the pointer
                pump(30, [] { return false; }); };
            // `act` lets a file go on `on`; `fault`: what is wrong then, empty when nothing is.
            auto play = [&](HWND on, const std::string& what, const std::function<void()>& act, const std::function<std::string()>& fault) {
                const std::string where = std::string(from) + (hover ? " at hover" : " by a click") + ", row " + std::to_string(id) + ", window " + std::to_string(size.cx) + ", " + what;
                for (int n = blocked < 6 ? 0 : 3;; ++n) {
                    if (n || (on == pop.Window()) != pop.Visible()) place(on == pop.Window());
                    const DWORD input = LastInput(); const bool ours = !Foreign(GetForegroundWindow()); obstacle = Obstacle(on, hand); filesDropped = 0; took = shown = 99;
                    if (obstacle.empty()) {
                        std::string bad; if (WindowFromPoint(hand) != on) bad = "not the window under the pointer"; else { act(); pump(60, [] { return false; }); bad = fault(); }
                        const bool taken = on == pop.Window() && (filesDropped || (took != DROPEFFECT_NONE && took != 99));   // let go with nothing in the way (LetGo): no excuse
                        if (obstacle.empty()) obstacle = Obstacle(on, hand);
                        if (obstacle.empty() && ours && Foreign(GetForegroundWindow())) obstacle = "another program took the front";
                        if (obstacle.empty() && !bad.empty() && !filesDropped && LastInput() != input) obstacle = "the mouse or the keyboard was used";
                        if (taken) obstacle.clear();
                        if (obstacle.empty()) { ++played; blocked = 0; if (!bad.empty()) wrong += (wrong.empty() ? "" : "; ") + where + ": " + bad; return; }
                    }
                    if (n >= 3) { ++unplayed; ++blocked; why = obstacle; return; }
                    pump(120, [] { return false; });
                } };
            const auto stays = [&] { return pop.Visible() && !pop.Busy() && pop.AtHover() == hover; };
            const auto refused = [&]() -> std::string { return filesDropped ? "the browser opens the file" : took != DROPEFFECT_NONE || shown != DROPEFFECT_NONE ? "taken, or the pointer does not say « not allowed »" : !stays() ? "it closed, or changed how it stays" : ""; };
            place(true);
            for (const float dx : {5.f, 10.f, 40.f}) play(pop.Window(), std::to_string(static_cast<int>(dx)) + " DIP", [&] { gesture(pop, id, dx, 5000); },
                [&]() -> std::string { const std::string bad = refused(); return bad.empty() && (drags != 1 || !fired.empty()) ? "not one drag, or the row acted" : bad; });
            if (id == 3) {   // the same from another program (Explorer): no drag of ours goes on
                auto probe = FileDrag::Ask(file, nullptr, WM_NULL, 0); pump(5000, [&] { return probe->state != FileDrag::Probe::Asking; });
                play(pop.Window(), "a file from another program", [&] { DropHere(pop.Window(), hand, probe->pidl, &took, &shown); }, refused);
                play(owner, "a file on the browser itself", [&] { DropHere(owner, hand, probe->pidl, &took, &shown); }, [&]() -> std::string { return filesDropped == 1 ? "" : "it no longer opens"; });
            }
            pop.Hide(false);
        }
        std::printf("     files let go: %d of 96 played, the longest drag loop %llu ms\n", played, longestDrag);
        if (!wrong.empty()) std::printf("     %s\n", wrong.c_str());
        if (unplayed) std::printf("NOT PLAYED  let go on the popover, %d of 96 files: %s\n", unplayed, why.c_str());
        if (played) expect(wrong.empty(), "let go on the popover, 5, 10 or 40 DIP away, at hover or not, from everywhere it opens: no file opens, it stays, « not allowed »; the browser itself still takes files");
        expect(FileDrag::NoDrop::alive == 1, "one drop target for the popover, however often it opened"); letGo = false;
        expect(GetAncestor(pop.Window(), GA_ROOTOWNER) == owner, "the popover is still one of the browser's windows (its keyboard, its frames, its tips ask for that)");
        ShowWindow(owner, SW_HIDE); if (before && IsWindow(before)) SetForegroundWindow(before);
    }
    const HWND window = pop.Window(); DestroyWindow(owner); expect(!IsWindow(window) && FileDrag::NoDrop::alive == 0, "the popover's window gone with the browser's: its drop target too, no reference left");
    pop.Dispose(); drawer.Dispose(); DeleteFileW(file.c_str());
    return failures;
}
static int KeptAsideChecks(const std::wstring& root) {
    using namespace NativeChrome; using namespace NativeChrome::Downloads; namespace UI = NativeChrome::DownloadsUI;
    int failures = 0; auto expect = [&](bool ok, const char* what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++failures; };
    I18n::SetForProcess(I18n::Locale::En);
    std::vector<Item> items(3);
    items[0].id = 1; items[0].state = State::Failed; items[0].path = L"C:\\Users\\x\\Downloads\\report.pdf"; items[0].uri = L"https://example.test/report.pdf"; items[0].reason = KeptReason(false); items[0].kept = L"C:\\p\\kept-downloads\\aside\\1-1-report.pdf"; items[0].total = items[0].received = 4096;
    items[1] = items[0]; items[1].id = 2; items[1].path = L"C:\\Users\\x\\Downloads\\setup.exe"; items[1].reason = KeptReason(true); items[1].kept = L"C:\\p\\kept-downloads\\aside\\1-2-setup.exe";
    items[2].id = 3; items[2].state = State::Failed; items[2].path = L"C:\\Users\\x\\Downloads\\photos.zip"; items[2].uri = L"https://example.test/photos.zip"; items[2].reason = NotKeptReason(112);
    expect(KeptAside(items[0]) && KeptAside(items[1]) && !KeptAside(items[2]), "N1: kept aside = a keep's cause with its hidden copy");
    { Item no = items[0]; no.kept.clear(); expect(!KeptAside(no), "N1: without its hidden copy, never « kept aside »"); }
    expect(ActionsFor(items[0]).first == Action::None && ActionsFor(items[0]).second == Action::SaveAs && RetryFor(items[0]) == Action::None, "N1: a kept-aside row offers « Save as… » only (no Remove, no Retry)");
    expect(FailureText(items[0].reason) == L"Kept aside \u00b7 name taken" && FailureText(items[1].reason) == L"Kept aside \u00b7 removed" && FailureText(items[2].reason) == L"Not kept \u00b7 copy failed", "N1: the second lines");
    const auto taken = FailureTip(items[0]), removed = FailureTip(items[1]), notKept = FailureTip(items[2]);
    expect(taken.sentence == L"Another file already has this name in \u201cDownloads\u201d, and Browser couldn\u2019t choose another one. Your file is kept aside: Save as\u2026 to put it where you want." && taken.code == L"Code: KEEP_NAME_TAKEN", "N1: KEEP_NAME_TAKEN's tooltip names the folder, then its code");
    expect(removed.sentence.rfind(L"A program (often your antivirus) removed the file from \u201cDownloads\u201d", 0) == 0 && removed.sentence.find(L"Your antivirus may remove it again.") != std::wstring::npos && removed.code == L"Code: KEEP_REMOVED", "N1: KEEP_REMOVED's tooltip");
    expect(notKept.sentence == L"Browser couldn\u2019t keep this file. Download it again." && notKept.code == L"Code: KEEP_COPY_FAILED (112)" && ActionsFor(items[2]).first == Action::Retry && ActionsFor(items[2]).second == Action::Remove, "N1: not kept: an ordinary failure, the Windows code, « Retry » from its address, « Remove »");
    { Item n = items[2]; n.uri.clear(); expect(FailureTip(n).sentence == TR(download_tip_no_address) && ActionsFor(n).first == Action::None, "N1: not kept without an address: never « Download it again »"); }
    expect(NotKeptReason(0) == L"@download_not_kept#KEEP_COPY_FAILED", "N1: no Windows code: the code alone");
    { Item f = items[0]; f.keptSaveFailed = L"Desktop"; expect(FailureTip(f).sentence.rfind(L"Couldn\u2019t save to \u201cDesktop\u201d. Another file", 0) == 0, "N1: « Save as… » failed: the tooltip says where first"); }
    {   std::stringstream io; std::vector<Item> rows = items; for (auto& r : rows) r.started = 10; rows[1].mime.clear(); WriteHistory(io, rows); int next = 1; const auto back = ReadHistory(io, next);
        expect(back.size() == 3 && back[0].kept == items[0].kept && back[1].kept == items[1].kept && back[1].mime.empty() && back[2].kept.empty() && KeptAside(back[0]) && KeptAside(back[1]), "N1: the hidden copy is kept in the list file (a trailing field)");
        Item moved = items[0]; moved.started = 10; moved.kept = L"C:\\other"; expect(!SameRow(rows[0], moved), "N1: another hidden copy is another row state (merged as a change)"); }
    { Item f = items[0]; f.keptSaveFailed = L"Desktop"; std::stringstream io; WriteHistory(io, {f}); expect(io.str().find("Desktop") == std::string::npos, "N1: a failed Save as is not written"); }
    {   // review 1a: 60 newer finished rows, the kept-aside row the oldest: the 50-row limit drops the others, never it
        std::vector<Item> many; for (int i = 0; i < 60; ++i) { Item c; c.id = 100 + i; c.state = State::Completed; c.path = L"C:\\d\\f" + std::to_wstring(i) + L".bin"; c.started = 1000 - i; many.push_back(c); }
        Item k = items[0]; k.id = 99; k.started = 1; many.push_back(k);
        auto hasKept = [](const std::vector<Item>& rows) { for (const auto& r : rows) if (KeptAside(r)) return true; return false; };
        std::stringstream io; WriteHistory(io, many); int next = 1; const auto back = ReadHistory(io, next);
        expect(back.size() == 51 && hasKept(back), "N1 review 1a: written and read back: 50 rows plus the kept-aside one");
        std::stringstream big; big << "browser-downloads 2\n"; for (int i = 0; i < 60; ++i) big << "C\t1\t" << (1000 - i) << "\tC:\\d\\g" << i << ".bin\t\t\n";
        big << "F\t4096\t1\tC:\\d\\report.pdf\thttps://example.test/r\t@download_kept_name_taken#KEEP_NAME_TAKEN\t\tC:\\p\\kept-downloads\\aside\\1-1-report.pdf\n";
        next = 1; const auto read = ReadHistory(big, next); expect(read.size() == 51 && hasKept(read), "N1 review 1a: a file of 61 rows: read, the kept-aside row past the limit too");
        int id = 500; const auto merged = MergeHistory({}, many, {}, id); expect(merged.size() == 51 && hasKept(merged), "N1 review 1a: merged: the limit never drops the kept-aside row");
    }
    {   // review 5: a copy path from the list file is used only directly inside this profile's kept-downloads
        const std::wstring rootK = L"C:\\p\\kept-downloads";
        expect(KeptCopyPlace(rootK + L"\\aside\\1-1-report.pdf", rootK) && KeptCopyPlace(rootK + L"\\1-1-report.pdf", rootK) && KeptCopyPlace(L"c:\\P\\Kept-Downloads\\ASIDE\\x.bin", rootK),
               "N1 review 5: a plain file in kept-downloads\\aside or kept-downloads itself is accepted");
        bool refused = true;
        for (const wchar_t* bad : {L"C:\\Users\\x\\Documents\\report.pdf", L"C:\\p\\kept-downloads\\aside\\..\\..\\secret.txt", L"C:\\p\\kept-downloads\\aside\\sub\\x.pdf",
                                   L"C:\\p\\kept-downloads\\aside\\x.pdf:stream", L"C:\\p\\kept-downloads\\1-1-report.pdf.path", L"C:\\p\\kept-downloads\\aside\\..",
                                   L"C:\\p\\kept-downloads\\aside\\", L"C:/p/kept-downloads/aside/x.pdf", L"\\\\server\\share\\x.pdf", L"C:\\p\\kept-downloads\\aside\\x.pdf.", L"x.pdf", L""})
            if (KeptCopyPlace(bad, rootK)) { refused = false; std::printf("     accepted: %ls\n", bad); }
        expect(refused && !KeptCopyPlace(rootK + L"\\aside\\x.pdf", L""), "N1 review 5: any other path (another folder, .., a subfolder, a stream, a note, slashes, a network path) is refused");
        Item g = items[0]; CopyGone(g);
        expect(!KeptAside(g) && g.kept.empty() && g.reason == L"@download_kept_copy_gone#KEEP_COPY_GONE" && FailureText(g.reason) == L"Copy gone" && ActionsFor(g).first == Action::Retry && ActionsFor(g).second == Action::Remove
               && FailureTip(g).sentence == L"The copy kept aside is gone (often removed by your antivirus). Download the file again." && FailureTip(g).code == L"Code: KEEP_COPY_GONE",
               "N1 review 2/5 (Designer 17/12): a copy gone or refused: « Copy gone », its sentence and code, « Retry », « Remove »");
        { Item n = g; n.uri.clear(); expect(FailureTip(n).sentence == TR(download_tip_no_address) && ActionsFor(n).first == Action::None, "N1: copy gone without an address: never « Download the file again »"); }
    }
    {   // review (target): row ids are per profile; a later answer acts only in the same profile and on the same copy
        std::vector<Item> listA{items[0]}, listB{items[0]};
        listB[0].kept = L"C:\\q\\kept-downloads\\aside\\9-1-other.pdf";   // profile B: the same id, another copy
        const KeptTarget t{items[0].id, L"C:\\p", items[0].kept};
        expect(FindKeptTarget(listA, L"c:\\P", t) == &listA[0], "N1 review: the target found in its own profile (case ignored)");
        expect(!FindKeptTarget(listB, L"C:\\q", t) && !FindKeptTarget(listB, L"C:\\p", t), "N1 review: « Try again » in another profile, or the same id with another copy: nothing");
        Item done = listA[0]; done.state = State::Completed; done.kept.clear(); std::vector<Item> saved{done};
        expect(!FindKeptTarget(saved, L"C:\\p", t) && !FindKeptTarget(listA, L"C:\\p", KeptTarget{}), "N1 review: a row no longer kept aside, or no target: nothing");
    }
    {   // review 3: a refused delete says why and what to do; a failed Save as says it aloud, with its cause when known
        expect(DeleteCopyFailedDetail(32) == L"Another program (often your antivirus) is still using it. It stays kept aside." && DeleteCopyFailedDetail(33) == DeleteCopyFailedDetail(32)
               && DeleteCopyFailedDetail(5) == L"Windows refused to delete it. It stays kept aside. Try again, or move it with Save as\u2026", "N1 review 3 (Designer 17/12): the refused delete's detail: a program holds it, or Windows refused (no code)");
        expect(DeleteFailedDetail(32) == L"Another program is using it. Close that program, then try again." && DeleteFailedDetail(33) == DeleteFailedDetail(32)
               && DeleteFailedDetail(5) == L"Windows refused to delete it. It stays in its folder. Try again, or delete it in File Explorer." && DeleteFailedDetail(19) == DeleteFailedDetail(5), "item 459: a file « Delete » could not remove: « another program » only when one holds it, else Windows refused");
        expect(DeleteCopyHeld(32) && DeleteCopyHeld(33) && !DeleteCopyHeld(5) && !DeleteCopyHeld(0), "N1 review 3: « Try again » on the notice only when a program holds the copy");
        expect(SaveKeptFailedSaid(L"D:\\Bureau\\report.pdf", 112) == L"Couldn\u2019t save to \u201cBureau\u201d. There isn\u2019t enough space left on drive D. Free up some space, then try again."
               && SaveKeptFailedSaid(L"D:\\Bureau\\report.pdf", 5) == L"Couldn\u2019t save to \u201cBureau\u201d. Windows won\u2019t save to \u201cBureau\u201d. Try again and choose another folder."
               && SaveKeptFailedSaid(L"D:\\Bureau\\report.pdf", 2) == L"Couldn\u2019t save to \u201cBureau\u201d.", "N1 review 3: a failed Save as said aloud: the tooltip's sentence, then the drive full or the folder refused");
    }
    expect(Panel::KeptTextRight() == 214 && Panel::KeptTextRight() - Panel::textLeft == 158, "N1: the kept-aside row's text zone is 158 DIP, left of its one button");
    WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"DownloadKeptAsideOwner"; RegisterClassW(&wc);
    HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"", WS_POPUP, -12000, -12000, 10, 10, nullptr, nullptr, wc.hInstance, nullptr);
    std::vector<std::pair<int, Action>> fired; int menus = 0;
    UI::Host::Hooks hooks; hooks.schedule = [](Motion::Time) {}; hooks.action = [&](int id, Action a) { fired.push_back({id, a}); };
    int menuMode = 0; HWND popHwnd = nullptr;   // review 6: 0 « Delete copy… » chosen; 1 dismissed by a click on another app; 2 by a press on the popover; 3 by Échap
    hooks.rowMenu = [&](int, POINT, const RECT*, bool, UI::RowMenuEnd& end) {
        ++menus; if (menuMode == 0) return Action::DeleteCopy;
        end.outside = menuMode != 3; end.on = menuMode == 2 ? popHwnd : nullptr; return Action::None; };
    UI::Popover pop;
    if (pop.Create(wc.hInstance, owner, root, &items, hooks)) {
        popHwnd = pop.Window();
        pop.ShowForTest(Panel::width, Panel::Height(3, false));
        expect(pop.RevealShownForTest(1) && pop.RevealShownForTest(2) && !pop.RevealShownForTest(3), "N1: « Save as… » always shown on a kept-aside row (not on hover only)");
        const auto* tip = pop.TipsForTest().ToolForTest(UI::ReasonTip(1));
        expect(tip && tip->text == taken.sentence && tip->detail == taken.code, "N1: the cause carries its sentence and code as a tooltip");
        const auto* button = pop.TipsForTest().ToolForTest(static_cast<UINT_PTR>(UI::ActionHit(1, 1)));
        expect(button && button->text == L"Save as\u2026", "N1: the button's tooltip is its label");
        bool named = false, saveAs = false;
        for (const auto& n : pop.AccessibleNodes()) {
            if (n.key == UI::Host::RowKeyBaseForTest() + 1) named = n.name == L"report.pdf, Kept aside: name taken. " + taken.sentence && n.focusable;
            if (n.key == UI::ActionHit(1, 1)) saveAs = n.automationId == L"DownloadSaveAs" && n.name == L"Save as\u2026" && n.help == L"report.pdf";
        }
        expect(named, "N1: UI Automation reads « <file>, Kept aside: name taken. <sentence> »");
        expect(saveAs, "N1: the button: name = its label, help = the file name");
        const auto order = pop.FocusOrderForTest();
        expect(std::find(order.begin(), order.end(), UI::RowHit(1)) != order.end() && std::find(order.begin(), order.end(), UI::ActionHit(1, 1)) != order.end(), "N1: the keyboard reaches the row and its button");
        for (size_t i = 0; i < order.size() && pop.FocusForTest() != UI::RowHit(1); ++i) SendMessageW(pop.Window(), WM_KEYDOWN, VK_TAB, 0);
        fired.clear(); SendMessageW(pop.Window(), WM_KEYDOWN, VK_RETURN, 0);
        expect(fired.size() == 1 && fired[0] == std::pair<int, Action>{1, Action::SaveAs}, "N1: Entrée on the row: « Save as… »");
        fired.clear(); SendMessageW(pop.Window(), WM_KEYDOWN, VK_APPS, 0);
        expect(menus == 1 && fired.size() == 1 && fired[0] == std::pair<int, Action>{1, Action::DeleteCopy}, "N1: the Menu key opens the row's menu, its choice is the row's action");
        for (size_t i = 0; i < order.size() && pop.FocusForTest() != UI::RowHit(3); ++i) SendMessageW(pop.Window(), WM_KEYDOWN, VK_TAB, 0);
        fired.clear(); SendMessageW(pop.Window(), WM_KEYDOWN, VK_APPS, 0);
        expect(menus == 1 && fired.empty(), "N1: no menu on any other row");
        {   // review 6: Échap or a press on the popover: it stays and takes the focus back; a click on another app: it closes
            auto menuOnRow1 = [&](int mode) { menuMode = mode; for (size_t i = 0; i < order.size() && pop.FocusForTest() != UI::RowHit(1); ++i) SendMessageW(pop.Window(), WM_KEYDOWN, VK_TAB, 0); fired.clear(); SendMessageW(pop.Window(), WM_KEYDOWN, VK_APPS, 0); };
            menuOnRow1(3); expect(menus == 2 && pop.Visible() && fired.empty(), "N1 review 6: the menu closed by Échap: the popover stays open");
            menuOnRow1(2); expect(menus == 3 && pop.Visible() && fired.empty(), "N1 review 6: the menu closed by a press on the popover itself: the popover stays open");
            menuOnRow1(1); expect(menus == 4 && !pop.Visible() && fired.empty(), "N1 review 6: the menu closed by a click on another app or window: the popover closes, never takes the focus back");
            UI::RowMenuEnd elsewhere{true, owner}, here{true, pop.Window()}, escape{};
            expect(UI::Host::CloseAfterMenu(Action::None, elsewhere, pop.Window()) && UI::Host::CloseAfterMenu(Action::None, UI::RowMenuEnd{true, nullptr}, pop.Window())
                   && !UI::Host::CloseAfterMenu(Action::None, here, pop.Window()) && !UI::Host::CloseAfterMenu(Action::None, escape, pop.Window())
                   && !UI::Host::CloseAfterMenu(Action::SaveAs, elsewhere, pop.Window()), "N1 review 6: closes after a click on the browser window or another app only, never after a choice or Échap");
        }
        pop.Dispose(); DestroyWindow(pop.Window());
    } else expect(false, "N1: popover created");
    DestroyWindow(owner);
    return failures;
}

// ---- "View all" morph: nothing from before shows at the growing edges (user report 2026-11-23: small flashes) ----
// The drawer is a colour-keyed layered window (NativeUI::KeyedDrawer): DWM shows its surface through its window region,
// the key colour transparent, and a present only reaches the pixels inside the region in force when it presents. So the
// surface is first filled with a colour the drawer never draws (what an earlier session leaves there), then the real morph
// runs frame by frame (off screen, DWM-cloaked, never activated) and, after the hand-off and after every frame, the surface
// is read through the region: no pixel DWM may show can still hold that colour. The region must also stay the same for the
// whole morph (one present per frame; it only drops the margin strip once landed), and the first and last frames show
// exactly the shapes the region used to cut (the popover's, the docked column's).
namespace MorphFlash {
constexpr uint32_t stale = 0x01FE03, key = 0xFF00FF;   // 0xRRGGBB as a 32-bit DIB holds them
struct Shot { int w = 0, h = 0; std::vector<uint32_t> px; std::vector<uint8_t> inRegion; HRGN region = nullptr; };
static bool Read(HWND hwnd, Shot& s) {
    RECT c{}; GetClientRect(hwnd, &c); s.w = c.right; s.h = c.bottom; if (s.w <= 0 || s.h <= 0) return false;
    BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = s.w; bi.bmiHeader.biHeight = -s.h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr; HDC dc = GetDC(hwnd); HDC mem = CreateCompatibleDC(dc); HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) { DeleteDC(mem); ReleaseDC(hwnd, dc); return false; }
    HGDIOBJ old = SelectObject(mem, bmp); auto* p = static_cast<uint32_t*>(bits); const size_t n = static_cast<size_t>(s.w) * s.h;
    BitBlt(mem, 0, 0, s.w, s.h, dc, 0, 0, SRCCOPY); GdiFlush(); s.px.assign(p, p + n);
    if (s.region) DeleteObject(s.region);
    s.region = CreateRectRgn(0, 0, 0, 0); if (GetWindowRgn(hwnd, s.region) == ERROR) { DeleteObject(s.region); s.region = CreateRectRgn(0, 0, s.w, s.h); }
    PatBlt(mem, 0, 0, s.w, s.h, BLACKNESS); FillRgn(mem, s.region, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH))); GdiFlush();
    s.inRegion.resize(n); for (size_t i = 0; i < n; ++i) s.inRegion[i] = (p[i] & 0xFFFFFF) != 0;
    SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem); ReleaseDC(hwnd, dc); return true;
}
static bool Shown(const Shot& s, size_t i) { return s.inRegion[i] && (s.px[i] & 0xFFFFFF) != key; }
static int StaleShown(const Shot& s) { int n = 0; for (size_t i = 0; i < s.px.size(); ++i) if (Shown(s, i) && (s.px[i] & 0xFFFFFF) == stale) ++n; return n; }
// Pixels where "shown by DWM" differs from `expected` (the region the morph used to cut, window pixels).
static int Mismatch(const Shot& s, HRGN expected) { int n = 0; for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) if (Shown(s, static_cast<size_t>(y) * s.w + x) != (PtInRegion(expected, x, y) != FALSE)) ++n; return n; }
}
static int MorphFlashChecks(const std::wstring& root) {
    using namespace NativeChrome; using namespace NativeChrome::Downloads; namespace UI = NativeChrome::DownloadsUI; using namespace MorphFlash;
    int failures = 0; auto expect = [&](bool ok, const char* what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++failures; };
    const Motion::Milliseconds tick = Motion::Frame().delay.value();   // the host's frame clock step (16 ms)
    // 1. Pure: the keyed-out silhouette is the GDI region's, pixel for pixel (round-rect shapes as the morph makes them, four scales).
    for (UINT dpi : {96u, 120u, 144u, 192u}) {
        Chrome chrome; if (FAILED(chrome.InitOffscreen(root, dpi, 160, 160))) { expect(false, "keyed silhouette: offscreen chrome"); continue; }
        const int side = static_cast<int>(160 * dpi / 96), radius = static_cast<int>(std::lround(Panel::radius * dpi / 96.f));
        int wrong = 0;
        for (float t : {0.f, .13f, .5f, .87f}) {
            auto lerp = [t](int a, int b) { return static_cast<int>(std::lround(a + (b - a) * t)); };
            const int d = static_cast<int>(std::lround(radius * (1 - t))) * 2 + 1;
            HRGN shape = CreateRoundRectRgn(lerp(3, 9), lerp(17, 0), lerp(side - 40, side - 2) + 1, lerp(side / 2, side - 1) + 1, d, d), outside = CreateRectRgn(0, 0, side, side);
            CombineRgn(outside, outside, shape, RGN_DIFF);
            auto* target = chrome.RenderTarget(); target->BeginDraw(); target->Clear(D2D1::ColorF(Design::Surface::canvas, Design::Surface::canvas, Design::Surface::canvas, 1));
            chrome.KeyOutRegion(outside); target->EndDraw();
            for (int y = 0; y < side; ++y) for (int x = 0; x < side; ++x) {
                const bool keyed = chrome.SurfacePixel((x + .5f) * 96 / dpi, (y + .5f) * 96 / dpi) == 0xFFFF00FFu;
                if (keyed != (PtInRegion(outside, x, y) != FALSE)) ++wrong;
            }
            DeleteObject(shape); DeleteObject(outside);
        }
        chrome.Dispose();
        std::printf("     keyed silhouette at %u DPI: %d pixel(s) differ from the GDI region\n", dpi, wrong);
        expect(wrong == 0, "keyed silhouette: exactly the GDI round-rect region's pixels (no antialiased key, no gap)");
    }
    // 2. The real drawer and its morph.
    WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"DownloadMorphTestOwner"; RegisterClassW(&wc);
    const int ownerW = 1280, ownerH = 900;
    HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"", WS_POPUP, -12000, -12000, ownerW, ownerH, nullptr, nullptr, wc.hInstance, nullptr);
    std::vector<Item> items(6);
    for (int i = 0; i < 6; ++i) { items[i].id = i + 1; items[i].state = State::Completed; items[i].path = L"C:\\d\\file-" + std::to_wstring(i + 1) + L".bin"; }
    UI::Host::Hooks hooks; hooks.schedule = [](Motion::Time) {};
    UI::Drawer drawer;
    if (!drawer.Create(wc.hInstance, owner, root, &items, hooks)) { expect(false, "morph: drawer created"); DestroyWindow(owner); return failures; }
    HWND hwnd = drawer.Window(); BOOL cloak = TRUE; DwmSetWindowAttribute(hwnd, DWMWA_CLOAK, &cloak, sizeof(cloak));
    drawer.Warm();   // docked size and place, hidden: as while the popover is open
    // What an earlier session leaves in the surface (never painted by this morph): the stale colour everywhere.
    SetWindowRgn(hwnd, nullptr, FALSE); SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    { RECT c{}; GetClientRect(hwnd, &c); HDC dc = GetDC(hwnd); HBRUSH b = CreateSolidBrush(RGB(0x01, 0xFE, 0x03)); FillRect(dc, &c, b); DeleteObject(b); ReleaseDC(hwnd, dc); }
    DwmFlush(); Shot shot; const bool readable = Read(hwnd, shot) && (shot.px[shot.px.size() / 2] & 0xFFFFFF) == stale;
    ShowWindow(hwnd, SW_HIDE);
    if (!readable) {
        std::printf("skip morph surface checks: this session gives no readable layered-window surface (no desktop composition)\n");
    } else {
        // The popover where ShowDownloads puts it: right edge 6 DIP in from the owner's, top 8 DIP under the toolbar (76 DIP).
        RECT ownerClient{}; GetClientRect(owner, &ownerClient); MapWindowPoints(owner, nullptr, reinterpret_cast<POINT*>(&ownerClient), 2);
        const float k = GetDpiForWindow(owner) / 96.f; auto px = [k](float dip) { return static_cast<int>(std::lround(dip * k)); };
        const RECT from{ownerClient.right - px(DrawerLayout::margin) - px(Panel::width), ownerClient.top + px(76) + px(Panel::anchorGap),
                        ownerClient.right - px(DrawerLayout::margin), ownerClient.top + px(76) + px(Panel::anchorGap) + px(Panel::Height(4, true))};
        const Motion::Time morphStart = drawer.MorphForTest(from);
        RECT w{}; GetWindowRect(hwnd, &w); const int width = w.right - w.left, height = w.bottom - w.top, margin = px(DrawerLayout::margin), r = px(20);
        auto ownerClip = [&] { return CreateRoundRectRgn(-r * 2, -r * 2, width + 1, height + 1, r, r); };
        // Hand-off frame: exactly the popover's shape (the region the morph used to start from), nothing stale.
        Read(hwnd, shot);
        {   const RECT f{from.left - w.left, from.top - w.top, from.right - w.left, from.bottom - w.top}; const int d = px(Panel::radius) * 2 + 1;
            HRGN expected = ownerClip(), shape = CreateRoundRectRgn(f.left, f.top, f.right + 1, f.bottom + 1, d, d); CombineRgn(expected, expected, shape, RGN_AND);
            const int off = Mismatch(shot, expected); std::printf("     hand-off frame: %d pixel(s) off the popover's shape, %d stale\n", off, StaleShown(shot));
            expect(off == 0 && StaleShown(shot) == 0, "morph: the hand-off frame shows exactly the popover's shape, nothing left from before");
            DeleteObject(shape); DeleteObject(expected); }
        // Every frame, driven like the host's frame clock: the test's own, one 16 ms tick per frame from the morph's
        // start, never the wall clock (on the slow test server, the checks above and reading each frame back took long
        // enough that only 7 to 9 frames were left: a failure that stopped the suite).
        Motion::Time clock = morphStart;
        HRGN previous = CreateRectRgn(0, 0, 0, 0); CombineRgn(previous, shot.region, nullptr, RGN_COPY);
        int frames = 0, staleFrames = 0, stalePixels = 0, reshapes = 0;
        while (drawer.MorphingForTest(clock) && frames < 1000) {
            clock += tick; drawer.Frame(clock); ++frames;
            if (!Read(hwnd, shot)) break;
            const int n = StaleShown(shot); if (n) { ++staleFrames; stalePixels += n; }
            if (!EqualRgn(previous, shot.region)) { ++reshapes; CombineRgn(previous, shot.region, nullptr, RGN_COPY); }
            Sleep(4);
        }
        DeleteObject(previous);
        std::printf("     morph: %d frames over %lld ms of frame clock, %d with stale pixels shown (%d pixels), %d region change(s)\n", frames,
                    static_cast<long long>(std::chrono::duration_cast<Motion::Milliseconds>(clock - morphStart).count()), staleFrames, stalePixels, reshapes);
        // Ticks until the clock reaches the morph's end (the one that lands it included), on any machine.
        const int expectedFrames = static_cast<int>((DrawerMotion::morph + tick - Motion::Milliseconds(1)) / tick);
        std::printf("     morph: %d frame(s) expected at one per %lld ms\n", expectedFrames, static_cast<long long>(tick.count()));
        expect(frames >= 10 && frames == expectedFrames && !drawer.MorphingForTest(clock), "morph: ran frame by frame to its end");
        expect(staleFrames == 0, "morph: no frame shows what the window held before at its growing edges (the flashes)");
        expect(reshapes <= 1, "morph: the window region stays the same while it grows (one present per frame), it only drops the margin strip once landed");
        // Landed: exactly the docked column (the owner's rounded corner kept), the margin strip gone.
        {   HRGN expected = ownerClip(), column = CreateRectRgn(margin, 0, width, height); CombineRgn(expected, expected, column, RGN_AND);
            const int off = Mismatch(shot, expected); std::printf("     landed: %d pixel(s) off the docked column\n", off);
            expect(off == 0, "morph: lands on exactly the docked column");
            DeleteObject(column); DeleteObject(expected); }
        // Closed mid-morph (Échap): it slides out from where it is; nothing from before shows on the way.
        drawer.Hide(true, false); ShowWindow(hwnd, SW_SHOW);
        { RECT c{}; GetClientRect(hwnd, &c); SetWindowRgn(hwnd, nullptr, FALSE); HDC dc = GetDC(hwnd); HBRUSH b = CreateSolidBrush(RGB(0x01, 0xFE, 0x03)); FillRect(dc, &c, b); DeleteObject(b); ReleaseDC(hwnd, dc); }
        DwmFlush(); ShowWindow(hwnd, SW_HIDE);
        clock = drawer.MorphForTest(from);
        int closing = 0, closingStale = 0;
        for (int i = 0; i < 1000 && drawer.Visible(); ++i) {
            if (i == 5) drawer.Hide(true, true, clock);
            clock += tick; drawer.Frame(clock); if (!drawer.Visible() || !Read(hwnd, shot)) break;
            ++closing; if (StaleShown(shot)) ++closingStale;
            Sleep(4);
        }
        std::printf("     closed mid-morph: %d frames, %d with stale pixels shown\n", closing, closingStale);
        expect(closing > 5 && closingStale == 0 && !drawer.Visible() && !IsWindowVisible(hwnd), "morph closed midway (Échap): slides out, nothing from before on the way, then hidden");
    }
    if (shot.region) DeleteObject(shot.region);
    drawer.Dispose(); DestroyWindow(hwnd); DestroyWindow(owner);
    return failures;
}

// QA 16/12 Téléchargements 1: which rows offer « Réessayer » (from the address) and which only « Retirer ».
static void RetryChecks() {
    auto row = [](State s, const wchar_t* uri, const std::wstring& reason = L"", bool resume = false) { Item i; i.state = s; i.uri = uri; i.reason = reason; i.canResume = resume; i.path = L"C:\\d\\f.zip"; return i; };
    const wchar_t* web = L"https://example.test/f.zip";
    Expect(ActionsFor(row(State::Cancelled, web)).first == Action::Retry && ActionsFor(row(State::Cancelled, web)).second == Action::Remove, "T1: a cancelled download offers Réessayer, then Retirer");
    Expect(ActionsFor(row(State::Cancelled, L"HTTP://example.test/f.zip")).first == Action::Retry, "T1: http too, whatever its case");
    Expect(ActionsFor(row(State::Cancelled, L"blob:https://example.test/1")).first == Action::None && ActionsFor(row(State::Cancelled, L"data:text/plain,a")).first == Action::None
           && ActionsFor(row(State::Cancelled, L"")).first == Action::None && ActionsFor(row(State::Cancelled, L"file:///C:/f.zip")).first == Action::None, "T1: no retry without an http/https address");
    Expect(ActionsFor(row(State::Failed, web, ReasonFor(Engine::NetworkFailed))).first == Action::Retry && ActionsFor(row(State::Failed, web, ReasonFor(Engine::ReasonUserShutdown))).first == Action::Retry
           && ActionsFor(row(State::Failed, web, ReasonFor(Engine::FileNoSpace))).first == Action::Retry && ActionsFor(row(State::Failed, web, ReasonFor(Engine::ServerFailed))).first == Action::Retry, "T1: failures and « Coupé à la fermeture » offer Réessayer");
    bool blocked = true;
    for (int r : {Engine::ReasonFileMalicious, Engine::ReasonFileSecurityCheckFailed, Engine::ReasonFileBlockedByPolicy, Engine::NetworkInvalidRequest}) blocked = blocked && ActionsFor(row(State::Failed, web, ReasonFor(r))).first == Action::None;
    blocked = blocked && ActionsFor(row(State::Failed, web, ReasonCode(I18n::Id::download_removed_during_check))).first == Action::None && ActionsFor(row(State::Failed, web, ReasonCode(I18n::Id::downloads_unavailable))).first == Action::None;
    Expect(blocked, "T1: a safety block, a file removed during the scan, an invalid link, an unknown address: Retirer only (never bypassed)");
    Expect(ActionsFor(row(State::Failed, web, ReasonFor(Engine::FileAccessDenied))).first == Action::RetryElsewhere && ActionsFor(row(State::Failed, web, ReasonFor(Engine::FileNameTooLong))).first == Action::RetryElsewhere
           && ActionsFor(row(State::Failed, web, ReasonFor(Engine::FileTooLarge))).first == Action::RetryElsewhere, "T3: a protected folder, a name too long, a drive too small: « Réessayer ailleurs… »");
    Expect(ActionsFor(row(State::Failed, L"", ReasonFor(Engine::NetworkFailed), true)).first == Action::Retry, "T1: the engine's own resume stays when it can");
    Expect(ActionsFor(row(State::Failed, web, ReasonFor(Engine::FileAccessDenied), true)).first == Action::RetryElsewhere && ActionsFor(row(State::Failed, L"", ReasonFor(Engine::FileAccessDenied), true)).first == Action::None,
           "T3: a protected folder never offers the engine's resume into the same place (the engine says it can resume there)");
    Expect(std::wstring(TipFor(Action::RetryElsewhere)) == L"Retry elsewhere\u2026" && std::wstring(IconFor(Action::RetryElsewhere)) == L"retry", "T3: « Retry elsewhere… », the same icon");
    // Review of #206, point 1: a tooltip never promises a Réessayer the row does not offer.
    const std::wstring noAddress = TR(download_tip_no_address);
    auto promises = [](const std::wstring& s) { return s.find(L"Retry") != std::wstring::npos || s.find(L"try again") != std::wstring::npos || s.find(L"Try again") != std::wstring::npos; };
    Expect(FailureTip(row(State::Cancelled, L"blob:https://example.test/1")).sentence == noAddress && FailureTip(row(State::Cancelled, L"")).sentence == noAddress
           && FailureTip(row(State::Cancelled, web)).sentence == std::wstring(TR(download_tip_canceled)), "review 1: a cancel without an http/https address says its address was not kept");
    Expect(FailureTip(row(State::Failed, L"data:text/plain,a", ReasonFor(Engine::ReasonUserShutdown))).sentence == noAddress
           && FailureTip(row(State::Failed, web, ReasonFor(Engine::ReasonUserShutdown))).sentence == std::wstring(TR(download_tip_stopped_on_close)), "review 1: « Coupé à la fermeture » without an address: no « Réessayer » promised");
    Expect(FailureTip(row(State::Failed, L"", ReasonFor(Engine::NetworkFailed), true)).sentence == std::wstring(TR(download_tip_network)), "review 1: the engine's own resume keeps « Try again in a moment »");
    bool honest = true; std::string broken;
    for (const wchar_t* uri : {L"blob:https://example.test/1", L"", L"https://example.test/f.zip"})
        for (int r = 1; r < static_cast<int>(std::size(Engine::Codes)); ++r) {
            Item i = row(State::Failed, uri, ReasonFor(r));
            const auto s = FailureTip(i).sentence;
            if (RetryFor(i) == Action::None && promises(s)) { honest = false; broken += " " + std::to_string(r); }
        }
    for (auto id : {I18n::Id::downloads_unavailable, I18n::Id::download_error_not_sent, I18n::Id::download_removed_during_check})
        if (promises(FailureTip(row(State::Failed, L"blob:x", ReasonCode(id))).sentence)) honest = false;
    Expect(honest, ("review 1: no sentence says Retry / try again on a row without Réessayer" + broken).c_str());
    // Review of #206, point 3: the click shows the in-progress look at once, with only ×; saved as « Coupé à la fermeture ».
    {   Item r = row(State::InProgress, web); r.retrying = true; r.total = 4096; r.started = 7;
        Expect(ActionsFor(r).first == Action::None && ActionsFor(r).second == Action::Cancel, "review 3: a retry waiting for the site offers × only");
        std::stringstream io; WriteHistory(io, {r}); int next = 1; const auto back = ReadHistory(io, next);
        Expect(back.size() == 1 && back[0].state == State::Failed && back[0].reason == ReasonFor(Engine::ReasonUserShutdown) && back[0].total == 4096, "review 3: written as « Coupé à la fermeture », never as anything else");
        int nid = 50; const auto merged = MergeHistory({r}, {r}, back, nid);
        Expect(merged.size() == 1 && merged[0].retrying && merged[0].state == State::InProgress, "review 3: a save keeps the waiting row as it is on screen");
        Item s = Saved(r); Expect(!s.retrying && s.state == State::Failed, "review 3: Saved() is « Coupé à la fermeture »"); }
}

int wmain(int argc, wchar_t** argv) {
    // This drawer's Paper copy is English: its strings are checked in an English process, set explicitly
    // (never the OS language). The French wording is checked in tests/i18n_test.cpp.
    I18n::SetForProcess(I18n::Locale::En);
    ModelChecks();
    RetryChecks();
    IconChecks();
    if (argc >= 3) {
        if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 2;
        Fixture f(argv[1], argv[2]); const UINT paperScale = 276;
        failures += CancelSurfaceChecks(f.root);
        failures += FailureTipChecks(f.root);
        failures += KeptAsideChecks(f.root);
        failures += DragChecks(f.root, argv[2]);
        // Ticket 251: a download in progress and a paused one, at rest and under the pointer.
        {   std::vector<Item> active(2);
            active[0].id = 1; active[0].path = L"C:\\d\\a-long-name-for-a-download-in-progress.zip"; active[0].state = State::InProgress; active[0].received = 24000000; active[0].total = 90000000;
            active[1].id = 2; active[1].path = L"C:\\d\\video.mp4"; active[1].state = State::Paused; active[1].received = 5000000; active[1].total = 90000000;
            Expect(f.Render(L"active-rest.png", paperScale, {}, 1, 0, &active) && f.Render(L"active-hover.png", paperScale, {{1, -1}}, 1, 0, &active), "render active rows at rest and under the pointer"); }
        failures += MorphFlashChecks(f.root);
        // Same scales as the Paper exports: x2.875 (first frame), x1.875 (View all + drawer).
        const UINT paper = 276, drawerPaper = 180;
        Expect(f.Render(L"panel-paper.png", paper, {{2, -1}, {4, -1}}), "render Paper states");
        Expect(f.Render(L"panel-viewall.png", drawerPaper, {{2, -1}, {4, -1}}), "render popover with View all");
        Expect(f.Render(L"panel-viewall-plain.png", drawerPaper, {}), "render popover hand-off reference");
        Expect(f.Render(L"panel-96.png", 96, {{2, -1}, {4, -1}}), "render 100%");
        Expect(f.Render(L"panel-192.png", 192, {{2, -1}, {4, -1}}), "render 200%");
        for (int ms : {0, 40, 80, 120, 160, 220}) {
            wchar_t name[64]; std::swprintf(name, 64, L"reveal-%03d.png", ms);
            Expect(f.Render(name, paper, {{2, ms}}), "render reveal frame");
        }
        Expect(f.Render(L"entrance-050.png", paper, {}, .5f), "render entrance");
        Expect(f.Render(L"focus.png", paper, {{4, -1}}, 1, DownloadsUI::ActionHit(4, 0)), "render keyboard focus");
        Expect(f.Render(L"focus-viewall.png", drawerPaper, {}, 1, DownloadsUI::ViewAllHit), "render View all focus");
        std::vector<Item> states(4);
        states[0].id = 1; states[0].path = L"C:\\d\\video.mp4"; states[0].state = State::Paused; states[0].received = 5000000; states[0].total = 90000000;
        states[1].id = 2; states[1].path = L"C:\\d\\archive.zip"; states[1].state = State::Failed; states[1].reason = L"Network error"; states[1].canResume = true;
        states[2].id = 3; states[2].path = L"C:\\d\\report.pdf"; states[2].state = State::Cancelled;
        states[3].id = 4; states[3].path = L"C:\\d\\gone.txt"; states[3].state = State::Completed; states[3].missing = true;
        Expect(f.Render(L"states.png", paper, {{1, -1}, {2, -1}}, 1, 0, &states), "render other states");
        std::vector<Item> empty; Expect(f.Render(L"empty.png", paper, {}, 1, 0, &empty), "render empty");
        // Drawer at the Paper drawer's height (728 DIP) and scale.
        Expect(f.Drawer(L"drawer-paper.png", drawerPaper, 728, {1, 1, 1, 1, 1}, 0), "render drawer");
        Expect(f.Drawer(L"drawer-96.png", 96, 728, {1, 1, 1, 1, 1}, 0), "render drawer 100%");
        for (int i = 0; i <= 4; ++i) {
            wchar_t name[64]; std::swprintf(name, 64, L"drawer-fold-%d.png", i);
            Expect(f.Drawer(name, drawerPaper, 728, {1, 1 - DrawerMotion::foldSpring.At(i / 4.f), 1, 1, 1}, 0), "render fold frame");
        }
        for (int i = 0; i <= 6; ++i) {
            wchar_t name[64]; std::swprintf(name, 64, L"morph-%d.png", i);
            Expect(f.Morph(name, drawerPaper, 728, DrawerMotion::morphSpring.At(i / 6.f)), "render morph frame");
        }
        Expect(f.Drawer(L"drawer-scrolled.png", drawerPaper, 728, {1, 1, 1, 1, 1}, 120, DownloadsUI::SectionHit(Period::Yesterday)), "render scrolled drawer");
        // Text fit (French and English): the empty state and a blocked download's line fit whole in their room
        // (no ellipsis), measured with the panel's own text stack; French captures at 96 and 120 DPI.
        {
            Chrome measure; Expect(SUCCEEDED(measure.InitOffscreen(f.root, 96, 300, 100)), "text fit: offscreen chrome");
            const float blockedRoom = (Panel::width - Panel::padding) - (Panel::textLeft + Panel::detailIcon + Panel::iconGap), emptyRoom = Panel::width - 2 * Panel::padding;
            for (auto lang : {I18n::Locale::Fr, I18n::Locale::En}) {
                I18n::SetForProcess(lang); const bool en = lang == I18n::Locale::En;
                const float blocked = measure.TextWidth(FailureText(ReasonCode(I18n::Id::download_blocked_check_failed)), Panel::detailText, false, true, -.14f);
                const float empty = measure.TextWidth(TR(downloads_empty), Panel::line, false, false, -.16f);
                std::printf("text fit (%s): blocked line %.1f / %.1f DIP, empty state %.1f / %.1f DIP\n", en ? "en" : "fr", blocked, blockedRoom, empty, emptyRoom);
                Expect(blocked <= blockedRoom, en ? "text fit (en): the blocked download line fits whole" : "text fit (fr): the blocked download line fits whole");
                bool reasons = true; for (const auto& id : GeneratedReasons) { const float w = measure.TextWidth(FailureText(ReasonCode(id)), Panel::detailText, false, true, -.14f); if (w > blockedRoom) { reasons = false; std::wprintf(L"too wide: %ls %.1f\n", FailureText(ReasonCode(id)).c_str(), w); } }
                Expect(reasons, en ? "text fit (en): every short failure reason fits its 178 DIP (QA 16/12 T3)" : "text fit (fr): every short failure reason fits its 178 DIP (QA 16/12 T3)");
                Expect(empty <= emptyRoom, en ? "text fit (en): the empty state fits whole" : "text fit (fr): the empty state fits whole");
            }
            measure.Dispose();
            I18n::SetForProcess(I18n::Locale::Fr);
            std::vector<Item> fr = f.items; fr[1].state = State::Failed; fr[1].reason = ReasonCode(I18n::Id::download_blocked_check_failed); fr[1].path = L"C:\\Users\\a\\Downloads\\outil-inconnu.exe";
            std::vector<Item> none;
            for (UINT dpi : {96u, 120u}) {
                const std::wstring d = std::to_wstring(dpi);
                Expect(f.Render((L"fr-popover-" + d + L".png").c_str(), dpi, {{4, -1}}, 1, 0, &fr), "render French popover");
                Expect(f.Render((L"fr-empty-" + d + L".png").c_str(), dpi, {}, 1, 0, &none), "render French empty popover");
                Expect(f.Drawer((L"fr-drawer-" + d + L".png").c_str(), dpi, 728, {1, 1, 1, 1, 1}, 0), "render French drawer");
            }
            I18n::SetForProcess(I18n::Locale::En);
        }
        // Held download (B07b): popover card and drawer row, French, 1x / 1.25x / 2x; English at 1x.
        {
            std::vector<Item> held(3);
            held[0].id = 1; held[0].path = L"C:\\Users\\a\\Downloads\\browser-0.3.715-win-x64-setup.exe"; held[0].state = State::InProgress; held[0].held = true; held[0].received = held[0].total = 57430695;
            held[1].id = 2; held[1].path = L"C:\\Users\\a\\Downloads\\Facture_EDF_octobre.pdf"; held[1].state = State::Completed; held[1].received = held[1].total = 217088;
            held[2].id = 3; held[2].path = L"C:\\Users\\a\\Downloads\\HP_M110_Setup_v3.2.1.exe"; held[2].state = State::Failed; held[2].reason = ReasonCode(I18n::Id::download_blocked_dangerous);
            I18n::SetForProcess(I18n::Locale::Fr);
            for (UINT dpi : {96u, 120u, 192u}) {
                const std::wstring d = std::to_wstring(dpi);
                Expect(f.Held((L"held-card-fr-" + d + L".png").c_str(), dpi, held), "render held card");
                Expect(f.HeldDrawer((L"held-drawer-fr-" + d + L".png").c_str(), dpi, held), "render held drawer row");
            }
            Expect(f.Held(L"held-card-fr-focus.png", 192, held, DownloadsUI::ActionHit(1, 1)), "render held card focus");
            I18n::SetForProcess(I18n::Locale::En);
            Expect(f.Held(L"held-card-en-96.png", 96, held), "render held card (en)");
            // The Designer's sentences (2026-11-26): the insecure hold and the fallback hold, in the card's 212 DIP; never
            // more lines than SmartScreen's sentence (the card's height known from Paper B07b).
            for (auto lang : {I18n::Locale::Fr, I18n::Locale::En}) {
                I18n::SetForProcess(lang); const std::wstring l = lang == I18n::Locale::En ? L"en" : L"fr";
                Expect(f.Held((L"held-card-smartscreen-" + l + L"-96.png").c_str(), 96, held), "render SmartScreen card"); const int smartscreen = f.lastCardLines;
                for (auto kind : {HeldBy::Insecure, HeldBy::Fallback}) {
                    held[0].heldBy = kind; const std::wstring k = kind == HeldBy::Insecure ? L"insecure" : L"fallback";
                    for (UINT dpi : {96u, 192u}) Expect(f.Held((L"held-card-" + k + L"-" + l + L"-" + std::to_wstring(dpi) + L".png").c_str(), dpi, held), "render the new held card");
                    Expect(f.lastCardLines > 0 && f.lastCardLines <= smartscreen, "the new sentence fits the card in no more lines than SmartScreen's");
                }
                held[0].heldBy = HeldBy::None;
            }
            // The checking row: « Vérification… » / « Checking… », Cancel only (French and English).
            std::vector<Item> checking(3, held[1]); checking[0] = held[0]; checking[0].held = false; checking[0].checking = true; checking[2] = held[2];
            for (auto lang : {I18n::Locale::Fr, I18n::Locale::En}) {
                I18n::SetForProcess(lang);
                Expect(f.Render(lang == I18n::Locale::En ? L"checking-row-en.png" : L"checking-row-fr.png", 96, {{1, -1}}, 1, 0, &checking), "render the checking row (actions revealed)");
            }
            // « Retiré pendant l’analyse » (the Designer, 2026-11-26): the status line's place, the dimmed grey of « Bloqué · … » (no
            // amber, no danger red: the file is not called dangerous), only the remove cross (French and English).
            std::vector<Item> removed(2, held[2]); removed[0] = held[0]; removed[1].id = 9;
            removed[0].held = false; removed[0].heldBy = HeldBy::None; removed[0].checking = false; removed[0].state = State::Failed; removed[0].canResume = false;
            removed[0].reason = ReasonCode(I18n::Id::download_removed_during_check);
            float removedTop = -1; for (const auto& s : DownloadsUI::PopoverSlots(removed)) if (s.kind == DownloadsUI::SlotKind::Row && s.index == 0) removedTop = s.top;
            for (auto lang : {I18n::Locale::Fr, I18n::Locale::En}) {
                I18n::SetForProcess(lang);
                for (UINT dpi : {96u, 120u, 144u}) {   // 100, 125, 150 %: the whole sentence on its line at rest, no fade
                    const std::wstring tag = std::wstring(lang == I18n::Locale::En ? L"en-" : L"fr-") + std::to_wstring(dpi);
                    Expect(f.Render((L"removed-row-rest-" + tag + L".png").c_str(), dpi, {}, 1, 0, &removed), "render the removed row at rest");
                    const float used = Panel::detailIcon + Panel::iconGap + TextWidthOf(f.root, FailureText(removed[0].reason), dpi), room = Panel::width - Panel::padding - Panel::textLeft;
                    std::printf("     removed row (%s, %u dpi): status line %.1f DIP of %.0f\n", lang == I18n::Locale::En ? "en" : "fr", dpi, used, room);
                    Expect(used <= room, "removed row: the whole sentence fits its line at rest, no fade (100, 125, 150 %)");
                }
                Expect(f.Render(lang == I18n::Locale::En ? L"removed-row-en.png" : L"removed-row-fr.png", 96, {{removed[0].id, -1}}, 1, 0, &removed), "render the removed row (actions revealed)");
                int lit = 0; const int colored = f.Colored({Panel::textLeft, removedTop + Panel::line, Panel::width - Panel::padding, removedTop + 2 * Panel::line}, &lit);
                std::printf("     removed row (%s): status line %d light pixel(s), %d coloured\n", lang == I18n::Locale::En ? "en" : "fr", lit, colored);
                Expect(removedTop >= 0 && lit > 20 && colored == 0, "removed row: its status line is drawn in the normal grey (no coloured pixel: neither the held amber nor a danger red)");
            }
            {   // the same detector sees a colour where there is one: the held card's amber
                I18n::SetForProcess(I18n::Locale::Fr);
                Expect(f.Held(L"held-card-colour-control.png", 96, held), "render the held card (colour control)");
                int lit = 0; const int colored = f.Colored({0, 0, Panel::width, 400}, &lit);
                Expect(colored > 50, "colour control: the held card's amber is seen by the same detector (it would see a danger red too)");
            }
        }
        // Real toolbar (Chrome::Paint) with the animated icon, cropped to the button.
        {
            using namespace NativeChrome::DownloadIcon;
            const auto t0 = Motion::Time{} + std::chrono::seconds(50);
            auto at = [&](double frames) { return t0 + std::chrono::duration_cast<Motion::Clock::duration>(std::chrono::duration<double>(frames / Fps)); };
            struct Shot { const wchar_t* name; double when; float fraction; bool complete; };
            const Shot shots[] = {{L"icon-0-idle", -1, 0, false}, {L"icon-1-start", 7, 0, false}, {L"icon-2-waiting", 30, 0, false},
                                  {L"icon-3-bob-low", 14 + 39, 0, false}, {L"icon-4-40pct", 60, .4f, false}, {L"icon-5-ripple", 72, 1, true}, {L"icon-5b-ripple-30", 70 + 11, 1, true}, {L"icon-5c-ripple-60", 70 + 22, 1, true},
                                  {L"icon-6-done", 92 + 12, 1, true}};
            for (const auto& shot : shots) {
                Chrome chrome; if (FAILED(chrome.InitOffscreen(f.root, 180, 360, 84))) { Expect(false, "toolbar offscreen"); continue; }
                Motion::Time now = t0;
                if (shot.when >= 0) {
                    chrome.downloadIcon.Update(true, shot.fraction, false, t0, false);
                    if (shot.fraction > 0) chrome.downloadIcon.Update(true, shot.fraction, false, at(40), false);
                    if (shot.complete) chrome.downloadIcon.Update(false, 1, true, at(70), false);
                    now = at(shot.when);
                }
                std::vector<std::wstring> titles{L"Example"};
                auto* target = chrome.RenderTarget(); (void)target;
                chrome.Paint(titles, 0, L"", false, 0, 0, nullptr, now);
                Expect(SUCCEEDED(chrome.SavePng((f.out + L"\\" + shot.name + L".png").c_str())), "save toolbar shot");
            }
        }
        CoUninitialize();
    }
    if (failures) { std::fprintf(stderr, "%d download panel check(s) failed\n", failures); return 1; }
    std::printf("download panel checks passed\n");
    return 0;
}
