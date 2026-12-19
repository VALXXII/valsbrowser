// Fenêtres 5 · the notification stack (src/toast-stack.h) on real, off-screen windows: two sorts of cards, replacement
// by subject or passing by passing, cards waiting for an action at the bottom, 3 at most, the oldest passing one leaving
// for room, the 4th waiting with « +1 » when all 3 wait, its admission when a place is free; places glide on the fold
// spring from where they were; the cards above follow a card changing size; callbacks exactly once.
// Usage: toast_stack_test.exe <repo root>
#include "../../src/toast-stack.h"
#include "../../src/profile-undo-retry.h"
#include <cstdio>

using namespace NativeChrome;
static int checks = 0, failures = 0;
static void Check(bool ok, const char* what) { ++checks; if (!ok) { ++failures; std::printf("FAIL %s\n", what); } else std::printf("ok   %s\n", what); }
static LRESULT CALLBACK OwnerProc(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcW(h, m, w, l); }
static ContextToast::Spec Failure(const wchar_t* id) { ContextToast::Spec s; s.automationId = id; s.icon = ContextToast::Icon::Error; s.error = true; s.durationMs = 0; s.message = L"Impression impossible"; s.detail = L"Disque plein"; s.action = TR(downloads_action_retry); return s; }

int wmain(int argc, wchar_t** argv) {
    const std::wstring root = argc > 1 ? argv[1] : L".";
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{}; wc.lpfnWndProc = OwnerProc; wc.hInstance = instance; wc.lpszClassName = L"ToastStackOwner"; RegisterClassW(&wc);
    HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"owner", WS_POPUP, -6000, -6000, 1200, 800, nullptr, nullptr, instance, nullptr);
    ShowWindow(owner, SW_SHOWNOACTIVATE);
    const float scale = PopupKit::Dpi(owner) / 96.f;
    RECT page{-6000, -6000 + static_cast<LONG>(81 * scale), -6000 + 1200, -6000 + 800};
    auto settle = [](ToastStack::Stack& s) { s.Frame(Motion::Now() + Motion::Milliseconds(1000)); for (size_t i = 0; i < s.CountForTest(); ++i) s.CardForTest(i)->ClockForTest(Motion::Now() + Motion::Milliseconds(1000)); s.Frame(Motion::Now() + Motion::Milliseconds(1000)); for (size_t i = 0; i < s.CountForTest(); ++i) s.CardForTest(i)->ClockForTest({}); };

    ToastStack::Stack s; Check(s.Create(instance, owner, root), "stack created");
    std::vector<std::wstring> said; s.onAnnounce = [&](const std::wstring& t) { said.push_back(t); };
    int f1 = 0, f2 = 0, f3 = 0, f4 = 0, p1 = 0, p2 = 0; bool f1acted = true;
    s.Show(Failure(L"F1"), page, [&](bool a) { ++f1; f1acted = a; });
    s.Show(ContextToast::PageSavedSpec(L"page.html"), page, [&](bool) { ++p1; });
    Check(s.CountForTest() == 2 && f1 == 0, "a passing card goes on top; the failure stays (no done(false))");
    settle(s);
    auto* bottom = s.CardForTest(0); auto* top = s.CardForTest(1);
    Check(bottom->Current().automationId == L"F1" && bottom->LiftDip() == 0, "the failure at the corner");
    Check(std::abs(top->LiftDip() - (bottom->FrameHeightDip() + 8)) < .01f, "the passing card 8 DIP above it");
    s.Show(ContextToast::BriefSpec(L"Lien copié", ContextToast::Icon::Link), page, [&](bool) { ++p2; });
    Check(s.CountForTest() == 2 && p1 == 1, "a passing card replaces a passing card (its done(false))");
    // A second failure goes under the passing card: the failures stay at the bottom, the passing one glides up.
    settle(s); const float before = s.CardForTest(1)->LiftDip();
    s.Show(Failure(L"F2"), page, [&](bool) { ++f2; });
    Check(s.CountForTest() == 3 && s.CardForTest(1)->Current().automationId == L"F2" && s.CardForTest(2)->Current().automationId == L"BriefToast", "failures at the bottom, passing above");
    Check(std::abs(s.CardForTest(2)->LiftDip() - before) < .5f, "the passing card starts from where it was (no jump)");
    settle(s);
    Check(std::abs(s.CardForTest(2)->LiftDip() - (s.CardForTest(0)->FrameHeightDip() + 8 + s.CardForTest(1)->FrameHeightDip() + 8)) < .01f, "then settles above both");
    // A third failure: room for 3 only, the oldest passing card leaves; failures never leave for room.
    s.Show(Failure(L"F3"), page, [&](bool) { ++f3; });
    Check(p2 == 1 && f1 == 0 && f2 == 0, "the passing card leaves for room (done(false)), the failures stay");
    settle(s);
    Check(s.CountForTest() == 3 && s.CardForTest(2)->Current().automationId == L"F3", "3 failures in the stack");
    // A fourth while all 3 wait for an action: it waits its turn, « +1 » says so.
    s.Show(Failure(L"F4"), page, [&](bool) { ++f4; });
    Check(s.CountForTest() == 3 && s.WaitingForTest() == 1 && s.PillForTest().Visible() && s.PillForTest().Text() == L"+1", "a 4th waits: « +1 »");
    Check(!said.empty() && said.back() == L"1 notification en attente", "announced « 1 notification en attente »");
    // F1 closes: F4 comes in, the pill goes.
    s.CardForTest(0)->KeyForTest(VK_ESCAPE); s.Frame(Motion::Now() + Motion::Milliseconds(400));
    Check(f1 == 1 && !f1acted, "Échap closes F1 once");
    Check(s.CountForTest() == 3 && s.WaitingForTest() == 0 && !s.PillForTest().Visible() && s.CardForTest(2)->Current().automationId == L"F4", "a place is free: the waiting card comes in, the pill goes");
    // Same subject: « Réessayer » turns the card into the operation in progress, in place.
    {   ContextToast::Spec e = Failure(L"PrintErrorToast"); e.subject = L"print"; s.HideNow(); int err = 0, run = 0;
        s.Show(e, page, [&](bool) { ++err; }); settle(s);
        ContextToast::Spec p = ContextToast::SavingSpec(.1f); p.automationId = L"PrintProgressToast"; p.subject = L"print";
        auto* card = s.CardForTest(0); card->ActivateForTest(ContextToast::Toast::ActionHit);
        s.Show(p, page, [&](bool) { ++run; });
        Check(err == 1 && s.CountForTest() == 1 && s.CardForTest(0) == card && card->Visible() && card->Current().automationId == L"PrintProgressToast", "same subject: the card becomes the new content in place");
        s.HideNow(); Check(run == 1, "HideNow: done once"); }
    // A card changing size: the card above follows it frame by frame (its bottom 8 above the frame's top).
    {   s.HideNow(); s.Show(Failure(L"A"), page, [](bool) {}); s.Show(ContextToast::PageSavedSpec(L"page.html"), page, [](bool) {}); settle(s);
        auto* a = s.CardForTest(0); auto* b = s.CardForTest(1);
        ContextToast::Spec longer = Failure(L"A"); longer.detail = L"L’imprimante est hors ligne ou ne répond plus. Allumez-la, vérifiez le câble et le papier, puis réessayez dans un instant.";
        s.Update(longer); const auto m0 = a->MorphStartForTest();
        for (int ms : {60, 120, 200}) { a->Frame(m0 + Motion::Milliseconds(ms)); Check(std::abs(b->LiftDip() - (a->FrameHeightDip() + 8)) < .01f, "the card above follows the change of size"); }
        Check(b->NextWake(Motion::Now()).frames, "frames requested while the card below changes size");
        s.HideNow(); }
    // Review 1: a reused window (a small card's) taken by a tall one: the card above glides from where it was, no jump.
    {   s.HideNow(); settle(s); ContextToast::Spec small = Failure(L"S1");
        s.Show(small, page, [](bool) {}); s.Show(ContextToast::PageSavedSpec(L"page.html"), page, [](bool) {}); settle(s);
        s.CardForTest(0)->KeyForTest(VK_ESCAPE); s.Frame(Motion::Now() + Motion::Milliseconds(400)); settle(s);
        Check(s.CountForTest() == 1, "the small card gone, its window free");
        const float was = s.CardForTest(0)->LiftDip();
        ContextToast::Spec tall = Failure(L"T1"); tall.detail = L"L’imprimante est hors ligne ou ne répond plus. Allumez-la, vérifiez le câble et le papier, puis réessayez dans un instant.";
        s.Show(tall, page, [](bool) {});
        Check(s.CountForTest() == 2 && s.CardForTest(0)->FrameHeightDip() > 58, "the tall failure at the bottom, in the reused window");
        Check(std::abs(s.CardForTest(1)->LiftDip() - was) < .5f, "reused window: the passing card starts from where it was (no jump)");
        settle(s); Check(std::abs(s.CardForTest(1)->LiftDip() - (s.CardForTest(0)->FrameHeightDip() + 8)) < .01f, "then settles 8 above the tall card");
        s.HideNow(); }
    // Review 2: the queue follows the replacement rules: the same subject replaces in place, passing replaces passing.
    {   for (const wchar_t* id : {L"Q1", L"Q2", L"Q3"}) s.Show(Failure(id), page, [](bool) {});
        int a = 0, b = 0, p = 0, q = 0; ContextToast::Spec save = Failure(L"SaveFailed"); save.subject = L"save";
        s.Show(save, page, [&](bool x) { ++a; Check(!x, "the replaced queued card: done(false)"); });
        s.Show(save, page, [&](bool) { ++b; });
        Check(s.WaitingForTest() == 1 && a == 1 && b == 0 && s.PillForTest().Text() == L"+1", "a save failing again: still « +1 », the old one done(false) once");
        s.Show(ContextToast::PageSavedSpec(L"a.html"), page, [&](bool) { ++p; }); s.Show(ContextToast::BriefSpec(L"Lien copié"), page, [&](bool) { ++q; });
        Check(s.WaitingForTest() == 2 && p == 1 && q == 0, "a passing card replaces a passing one in the queue");
        s.HideNow(); Check(b == 1 && q == 1 && a == 1 && p == 1, "HideNow: each callback once"); }
    // Review 3: Dispose calls done(false) for the queued cards too.
    {   ToastStack::Stack d; Check(d.Create(instance, owner, root), "second stack created"); int n = 0;
        for (const wchar_t* id : {L"D1", L"D2", L"D3", L"D4"}) d.Show(Failure(id), page, [&](bool) { ++n; });
        Check(d.WaitingForTest() == 1, "D4 queued"); d.Dispose(); Check(n == 4, "Dispose: done once for every card, the queued one too"); }
    // Callbacks exactly once on Dispose for a waiting card too.
    {   int w = 0; for (const wchar_t* id : {L"W1", L"W2", L"W3"}) s.Show(Failure(id), page, [](bool) {});
        s.Show(Failure(L"W4"), page, [&](bool a) { ++w; Check(!a, "a waiting card's done(false)"); });
        s.Hide(L"W4"); Check(w == 1 && s.WaitingForTest() == 0, "Hide of a waiting card: done once, out of the queue"); }
    // Fake clock: every card at T, then the stack's frame at T.
    auto at = [&](Motion::Time t) { for (size_t i = 0; i < s.CountForTest(); ++i) s.CardForTest(i)->ClockForTest(t); s.Frame(t); };
    auto lifts = [&] { std::vector<float> v; for (size_t i = 0; i < s.CountForTest(); ++i) v.push_back(s.CardForTest(i)->LiftDip()); return v; };
    auto close = [](const std::vector<float>& a, const std::vector<float>& b, size_t n) { for (size_t i = 0; i < n && i < a.size() && i < b.size(); ++i) if (std::abs(a[i] - b[i]) > .5f) return false; return true; };
    const auto fold = Downloads::DrawerMotion::fold;
    {   // Arrival during a glide, leaving during a glide, a change of size during a glide: no card jumps.
        s.HideNow(); s.Show(Failure(L"G1"), page, [](bool) {}); s.Show(ContextToast::PageSavedSpec(L"page.html"), page, [](bool) {}); settle(s);
        auto T = Motion::Now() + Motion::Milliseconds(2000); at(T);
        s.Show(Failure(L"G2"), page, [](bool) {}); at(T);                        // G2 under the passing card: it glides up
        auto passing = s.CardForTest(2); Check(passing->Current().automationId == L"PageSavedToast", "the passing card on top");
        at(T + fold / 2); const auto mid = lifts();
        // A card's leave starts on the real clock (Motion::Now(), as on screen): Échap is pressed once the real clock has
        // reached the fake instant, else the leave would read as long over and G1 as already gone.
        while (Motion::Now() < T + fold / 2) Sleep(1);
        s.CardForTest(0)->ClockForTest(T + fold / 2); s.CardForTest(0)->KeyForTest(VK_ESCAPE);   // G1 leaves half-way
        at(T + fold / 2); Check(close(mid, lifts(), 3), "a card leaving during a glide: nothing moves at that instant");
        at(T + fold / 2 + Motion::Milliseconds(200));                             // G1 gone: the others come down from where they are
        const auto down = lifts(); at(T + fold / 2 + Motion::Milliseconds(201)); Check(close(down, lifts(), 2), "coming down: continuous");
        ContextToast::Spec longer = Failure(L"G2"); longer.detail = L"L’imprimante est hors ligne ou ne répond plus. Allumez-la, vérifiez le câble et le papier, puis réessayez dans un instant.";
        const auto T2 = T + fold / 2 + Motion::Milliseconds(260); at(T2); const auto pre = lifts();
        s.CardForTest(0)->ClockForTest(T2); s.Update(longer); at(T2);
        Check(close(pre, lifts(), 2), "a change of size during the glide: no jump at its start");
        float last = s.CardForTest(1)->LiftDip(); bool smooth = true;
        for (int ms = 16; ms <= 600; ms += 16) { at(T2 + Motion::Milliseconds(ms)); const float now = s.CardForTest(1)->LiftDip(); if (std::abs(now - last) > 12) smooth = false; last = now; }
        Check(smooth, "the card above follows without a step bigger than 12 DIP per frame");
        Check(std::abs(s.CardForTest(1)->LiftDip() - (s.CardForTest(0)->FrameHeightDip() + 8)) < .01f, "settled 8 above the bigger card"); }
    {   // Reduced motion: places set at once, no glide.
        s.HideNow(); s.SetReducedMotion(true);
        s.Show(ContextToast::PageSavedSpec(L"page.html"), page, [](bool) {}); settle(s);
        s.Show(Failure(L"R1"), page, [](bool) {});
        Check(std::abs(s.CardForTest(1)->LiftDip() - (s.CardForTest(0)->FrameHeightDip() + 8)) < .01f, "reduced motion: the passing card at its new place at once");
        s.SetReducedMotion(false); s.HideNow(); }
    {   // Merge of the 18/12 group: the stack hosts the profile's « Réessayer » notice (ProfileUndoRetry) and the ✕'s tooltip
        // above its card. Replacing() is true only while a new content takes that card's place; another notice stacks beside it.
        int retried = 0, released = 0, parked = 0; RECT above{}, card{}; std::wstring tip;
        s.SetTip([&](RECT, const std::wstring& text) { tip = text; above = s.TipAbove(); });
        ProfileUndoRetry::Basic<ToastStack::Stack> n; n.toast = &s; n.page = [&] { return page; };
        n.retry = [&] { ++retried; }; n.release = [&] { ++released; }; n.parked = [&] { ++parked; };
        n.Offer(Failure(L"ProfileUndoFailedToast")); settle(s);
        auto* retry = s.Showing(L"ProfileUndoFailedToast"); Check(retry != nullptr, "the retry notice is a card of the stack");
        if (retry) { GetWindowRect(retry->Window(), &card); retry->HoverCloseForTest(true);
            Check(tip == retry->Current().closeName && EqualRect(&above, &card), "its ✕'s tooltip: its name, above its card (Stack::TipAbove)");
            retry->HoverCloseForTest(false); Check(tip.empty() && IsRectEmpty(&above), "the tooltip gone: no rect left"); }
        s.Show(ContextToast::PageSavedSpec(L"page.html"), page, [](bool) {});
        Check(s.Visible(L"ProfileUndoFailedToast") && !n.Parked() && parked == 0 && released == 0, "another notice: the retry stays beside it, not parked");
        s.Show(Failure(L"ProfileUndoFailedToast"), page, [](bool) {});
        Check(n.Parked() && parked == 1 && released == 0 && !s.Replacing(), "its place taken (same notice): parked, nothing released");
        s.HideNow(); Check(!n.Tick() && s.Visible(L"ProfileUndoFailedToast") && s.Current().silent && n.Returns() == 1, "the screen free: back, quietly");
        settle(s); if (auto* c = s.Showing(L"ProfileUndoFailedToast")) c->ActivateForTest(ContextToast::Toast::CloseHit);
        Check(released == 1 && retried == 0 && !n.Active(), "its ✕: given up once (Replacing() false)");
        s.SetTip(nullptr); s.HideNow(); }
    s.Dispose(); DestroyWindow(owner);
    std::printf("%s toast stack: %d checks, %d failures\n", failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
