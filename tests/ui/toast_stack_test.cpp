// Fenêtres 5 · the notification stack (src/toast-stack.h) on real, off-screen windows: two sorts of cards, replacement
// by subject or passing by passing, cards waiting for an action at the bottom, 3 at most, the oldest passing one leaving
// for room, the 4th waiting with « +1 » when all 3 wait, its admission when a place is free; places glide on the fold
// spring from where they were; the cards above follow a card changing size; callbacks exactly once.
// Usage: toast_stack_test.exe <repo root>
#include "../../src/toast-stack.h"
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
    // Callbacks exactly once on Dispose for a waiting card too.
    {   int w = 0; for (const wchar_t* id : {L"W1", L"W2", L"W3"}) s.Show(Failure(id), page, [](bool) {});
        s.Show(Failure(L"W4"), page, [&](bool a) { ++w; Check(!a, "a waiting card's done(false)"); });
        s.Hide(L"W4"); Check(w == 1 && s.WaitingForTest() == 0, "Hide of a waiting card: done once, out of the queue"); }
    s.Dispose(); DestroyWindow(owner);
    std::printf("%s toast stack: %d checks, %d failures\n", failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
