// The end of a download on the toolbar icon (#254): wave, confirmation, then the static icon, whatever ends and whenever.
// Seen on 25 Dec 2026: a download over, the icon stayed on its full progress ring. A download that started during the
// confirmation of the one before and ended while the check was still turning back into the arrow left the ring there; so
// did a dropped connection the engine took up again by itself: a second row, and the first « in progress » for ever.
// src/main.cpp's own TrackDownload, SyncDownload, UpdateDownloadIcon, window procedure and frame clock, on a window of a
// Windows desktop of its own that is never displayed. The engine is a stand-in for its download operation only: it holds
// a state and raises the events a test asks for. No WebView2, no network; every file goes to <out>.
// Usage: download_icon_end_test.exe <repo root> <out folder> [part 1-6]   (no part: all of them; each stands alone, with its own <out>)
#ifndef BROWSER_MAIN_HOST_TESTS   // tests/main-host/main_host_tests.cpp includes src/main.cpp once for several tests
#include "../../src/main.cpp"
#endif
#include <cstdio>
#include <fstream>

static int endFailures = 0, endChecks = 0;
static void EndExpect(bool ok, const std::string& what) { ++endChecks; std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str()); if (!ok) ++endFailures; }

// ---- The engine's side of a download -------------------------------------------------------------------------------------
static LPWSTR EndText(const std::wstring& s) { auto* p = static_cast<LPWSTR>(CoTaskMemAlloc((s.size() + 1) * sizeof(wchar_t))); if (p) std::copy(s.c_str(), s.c_str() + s.size() + 1, p); return p; }
class EndOperation final : public ICoreWebView2DownloadOperation {
    std::atomic<ULONG> refs_{1};
    ICoreWebView2BytesReceivedChangedEventHandler* bytes_ = nullptr; ICoreWebView2StateChangedEventHandler* changed_ = nullptr;
public:
    std::wstring uri, path; INT64 total = 0, received = 0; bool resumable = false;
    EndOperation* next = nullptr; bool frozen = false;   // next: the one that took this one's download up again (EndDrop)
    COREWEBVIEW2_DOWNLOAD_STATE state = COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS;
    COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON reason = COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NONE;
    void Progress(INT64 to) { if (frozen) return; received = to; if (bytes_) bytes_->Invoke(this, nullptr); }
    void Finish() { if (frozen) return; if (total > 0) received = total; state = COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED; if (changed_) changed_->Invoke(this, nullptr); }
    void Interrupt(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON why) { if (frozen) return; state = COREWEBVIEW2_DOWNLOAD_STATE_INTERRUPTED; reason = why; if (changed_) changed_->Invoke(this, nullptr); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** out) override { *out = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override { const ULONG left = --refs_; if (left == 1 && next) next->frozen = true; return left; }   // 1: the test's own; they live to its end
    HRESULT STDMETHODCALLTYPE add_BytesReceivedChanged(ICoreWebView2BytesReceivedChangedEventHandler* h, EventRegistrationToken*) override { h->AddRef(); bytes_ = h; return S_OK; }
    HRESULT STDMETHODCALLTYPE remove_BytesReceivedChanged(EventRegistrationToken) override { bytes_ = nullptr; return S_OK; }
    HRESULT STDMETHODCALLTYPE add_EstimatedEndTimeChanged(ICoreWebView2EstimatedEndTimeChangedEventHandler*, EventRegistrationToken*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE remove_EstimatedEndTimeChanged(EventRegistrationToken) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE add_StateChanged(ICoreWebView2StateChangedEventHandler* h, EventRegistrationToken*) override { h->AddRef(); changed_ = h; return S_OK; }
    HRESULT STDMETHODCALLTYPE remove_StateChanged(EventRegistrationToken) override { changed_ = nullptr; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_Uri(LPWSTR* v) override { *v = EndText(uri); return S_OK; }
    HRESULT STDMETHODCALLTYPE get_ContentDisposition(LPWSTR* v) override { *v = EndText(L""); return S_OK; }
    HRESULT STDMETHODCALLTYPE get_MimeType(LPWSTR* v) override { *v = EndText(L"application/octet-stream"); return S_OK; }
    HRESULT STDMETHODCALLTYPE get_TotalBytesToReceive(INT64* v) override { *v = total; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_BytesReceived(INT64* v) override { *v = received; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_EstimatedEndTime(LPWSTR* v) override { *v = EndText(L""); return S_OK; }
    HRESULT STDMETHODCALLTYPE get_ResultFilePath(LPWSTR* v) override { *v = EndText(path); return S_OK; }
    HRESULT STDMETHODCALLTYPE get_State(COREWEBVIEW2_DOWNLOAD_STATE* v) override { *v = state; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_InterruptReason(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON* v) override { *v = reason; return S_OK; }
    HRESULT STDMETHODCALLTYPE Cancel() override { if (state == COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS) Interrupt(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_USER_CANCELED); return S_OK; }
    HRESULT STDMETHODCALLTYPE Pause() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE Resume() override { state = COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_CanResume(BOOL* v) override { *v = resumable; return S_OK; }
};
class EndStarting final : public ICoreWebView2DownloadStartingEventArgs {
    EndOperation* op_;
public:
    explicit EndStarting(EndOperation* op) : op_(op) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** out) override { *out = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE get_DownloadOperation(ICoreWebView2DownloadOperation** v) override { op_->AddRef(); *v = op_; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_Cancel(BOOL* v) override { *v = FALSE; return S_OK; }
    HRESULT STDMETHODCALLTYPE put_Cancel(BOOL) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE get_ResultFilePath(LPWSTR* v) override { return op_->get_ResultFilePath(v); }
    HRESULT STDMETHODCALLTYPE put_ResultFilePath(LPCWSTR v) override { op_->path = v; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_Handled(BOOL* v) override { *v = TRUE; return S_OK; }
    HRESULT STDMETHODCALLTYPE put_Handled(BOOL) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE GetDeferral(ICoreWebView2Deferral** v) override { *v = nullptr; return E_NOTIMPL; }
};
struct EndDownload { EndOperation* op; int id; };
static std::wstring endFolder; static int endFiles = 0;
static EndDownload EndStart(INT64 total, const wchar_t* from = L"https://files.test/") {
    auto* op = new EndOperation; const std::wstring name = L"file-" + std::to_wstring(++endFiles) + L".bin";
    op->uri = from + name; op->path = endFolder + L"\\" + name; op->total = total;
    { std::ofstream f(std::filesystem::path(op->path), std::ios::binary); f << "download"; }
    EndStarting args(op); TrackDownload(&args, 0, nullptr, 0);
    return {op, downloads.empty() ? 0 : downloads.front().id};
}
// The connection drops and the engine takes the download up again (measured, WebView2 159): the old operation stays « in
// progress » with the reason of the interruption and raises nothing more; a new one comes through DownloadStarting, with
// that reason too, and gives the end. Once the browser releases the old one, the new one is frozen: no byte, no end.
// range: the site answers 206, it goes on from the same byte and the engine gives it another name; otherwise 200, with or
// without an ETag, from the first byte.
static EndOperation* EndDrop(EndOperation* old, bool range) {
    old->reason = COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_SERVER_CONTENT_LENGTH_MISMATCH; if (!range) old->received = 0;
    auto* op = new EndOperation; op->uri = old->uri; op->total = old->total; op->received = old->received; op->reason = old->reason; old->next = op;
    op->path = endFolder + L"\\engine\\" + std::filesystem::path(old->path).stem().wstring() + (range ? L" (1).bin" : L".bin");
    EndStarting args(op); DownloadStarting(&args, 0); return op;
}
static DL::Item EndRow(int id) { auto* i = FindDownload(id); return i ? *i : DL::Item{}; }

// ---- What the icon does ----------------------------------------------------------------------------------------------------
using EndClock = NativeChrome::Motion::Clock;
static NativeChrome::DownloadIcon::Pose EndPose() { return chrome.downloadIcon.At(NativeChrome::Motion::Now()); }
struct Seen { int waves = 0; bool check = false; double gap = 0; };   // waves: how many started; check: the whole confirmation reached; gap: the longest time without a look, ms (a wave lasts 600)
static float endRipple = -1;
static void EndLook(Seen& s) {
    const auto p = EndPose();
    if (p.ripple >= 0 && (endRipple < 0 || p.ripple < endRipple)) ++s.waves;
    endRipple = p.ripple; s.check = s.check || p.success == NativeChrome::DownloadIcon::SuccessMorph;
}
static Seen EndPump(int ms, const std::function<bool()>& until = nullptr) {
    Seen seen; MSG m; auto last = EndClock::now(); const auto end = EndClock::now() + std::chrono::milliseconds(ms);
    do {
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        EndLook(seen); { const auto now = EndClock::now(); seen.gap = std::max(seen.gap, std::chrono::duration<double, std::milli>(now - last).count()); last = now; }
        if (until && until()) break; Sleep(1);
    } while (EndClock::now() < end);
    return seen;
}
static std::string EndSay() {
    const auto p = EndPose(); const auto wake = chrome.downloadIcon.NextWake(NativeChrome::Motion::Now());
    return p.idle ? std::string("static icon") + (wake.delay ? ", still asking for frames" : "") : "ring " + std::to_string(p.ring) + ", arrow " + std::to_string(p.arrow) + ", check " + std::to_string(p.success) + (wake.delay ? ", asking for frames" : "");
}
// The static icon, and nothing of it still due.
static bool EndRest() { return EndPose().idle && !chrome.downloadIcon.Active() && !chrome.downloadIcon.NextWake(NativeChrome::Motion::Now()).delay; }
static constexpr int EndMs = 8000;   // the arrow's loop 1.3 s, the check 0.4 s, 3 s, 0.4 s, the leave 0.45 s, and room for a loaded machine
static bool CheckShown() { return EndPose().success == NativeChrome::DownloadIcon::SuccessMorph; }
static bool CheckGoesBack() { return chrome.downloadIcon.Ending() && NativeChrome::Motion::Now() > chrome.downloadIcon.CheckDrawn() && EndPose().success >= 0 && EndPose().success < NativeChrome::DownloadIcon::SuccessMorph; }
static bool Leaves() { const auto p = EndPose(); return !p.idle && p.ring > NativeChrome::DownloadIcon::FillEnd; }
static bool RollsBack() { const auto p = EndPose(); return chrome.downloadIcon.Ending() && !p.idle && p.ring < NativeChrome::DownloadIcon::Morph; }

static void EndClean(const std::string& what) {
    CloseDownloadSurfaces(false); downloadOps.clear(); downloads.clear(); downloadIconRun.clear();
    chrome.downloadIcon = NativeChrome::DownloadIcon::Model{}; endRipple = -1; EndPump(120);
    if (!EndRest()) EndExpect(false, what + ": starts from the static icon");
}
// From here to rest: `waves` waves, the confirmation or not, then the static icon.
static void EndsWell(const std::string& what, int waves, bool check, Seen before = {}) {
    Seen s = EndPump(EndMs, EndRest); s.waves += before.waves; s.check = s.check || before.check;
    EndExpect(EndRest(), what + ": back to the static icon (" + EndSay() + ")");
    const bool stalled = s.gap > 500 && s.waves < waves;   // the machine, not the icon: a wave may have passed between two looks
    EndExpect((s.waves == waves || stalled) && s.check == check, what + ": " + std::to_string(s.waves) + " wave(s) of " + std::to_string(waves) + ", confirmation " + (s.check ? "seen" : "not seen") + (stalled ? ", the machine stalled " + std::to_string((int)s.gap) + " ms" : ""));
}
// A first download, over, brought to a moment of its end.
static Seen EndFirst(const std::function<bool()>& at) { auto a = EndStart(1000); EndPump(300); a.op->Progress(600); EndPump(50); a.op->Finish(); return EndPump(EndMs, at); }

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 3) { std::fputs("usage: download_icon_end_test <repo root> <out folder>\n", stderr); return 2; }
    base = argv[1]; const std::wstring out = argv[2];
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HDESK desk = CreateDesktopW((L"BrowserDownloadEnd" + std::to_wstring(GetCurrentProcessId())).c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk || !SetThreadDesktop(desk)) { std::fprintf(stderr, "FAIL: own desktop (%lu)\n", GetLastError()); return 1; }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); instance = GetModuleHandleW(nullptr); I18n::SetForProcess(I18n::Locale::Fr);
    const std::wstring dirA = out + L"\\first", dirB = out + L"\\second"; endFolder = out + L"\\files";
    for (const auto& d : {dirA, dirB, endFolder}) { std::filesystem::remove_all(d); std::filesystem::create_directories(d); }
    logFile = out + L"\\download-icon-end.log"; std::filesystem::remove(logFile);
    dataDir = dirA; profileDir = dirA + L"\\profile"; sessionFile = dirA + L"\\session"; downloadsFile = dirA + L"\\downloads"; settingsFile = dirA + L"\\settings";
    for (auto name : NativeChrome::FontFiles) AddFontResourceExW((base + L"\\assets\\fonts\\" + name).c_str(), FR_PRIVATE, nullptr);
    paper = CreateSolidBrush(BG);
    WNDCLASSW wc{}; wc.lpfnWndProc = WndProc; wc.hInstance = instance; wc.lpszClassName = L"DownloadIconEndTest"; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); RegisterClassW(&wc);
    const UINT sys = GetDpiForSystem();
    CreateWindowW(wc.lpszClassName, L"browser", WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN,
                  MulDiv(60, sys, 96), MulDiv(60, sys, 96), MulDiv(1100, sys, 96), MulDiv(700, sys, 96), nullptr, nullptr, instance, nullptr);
    if (!window) { std::fputs("FAIL: window\n", stderr); return 1; }
    if (FAILED(chrome.Init(window, base))) { std::fputs("FAIL: chrome\n", stderr); return 1; }
    frameClockReady = frameClock.Start(window, FrameMessage); motion.SetReducedMotion(false); chrome.SetMotion(&motion); UpdateFont();
    CreateDownloadPanel(); CreateSuggestions(); CreateSettingsPanel(); CreateHistoryPanel(); CreateBookmarkSurfaces(); CreateElementSurfaces(); CreateAudioPanel();
    profileRoot = out; profileId = L"first01"; profileRegistry.readOnly = true; profileRegistry.last = profileId;
    for (const auto& id : {L"first01", L"second01"}) { Profiles::Profile p; p.id = id; p.name = id; p.icon = L"users-three"; profileRegistry.items.push_back(p); }
    auto tab = [](const wchar_t* name) { auto t = std::make_shared<Tab>(); t->title = name; t->home = false; t->uri = std::wstring(L"https://") + name + L".test/"; t->revealed = true; t->usedAt = ++useClock; return t; };
    pages = {tab(L"page-a")}; current = 0; StartWorkspaces(); Workspace* first = activeWorkspace; Workspace* second = nullptr;
    { auto w = std::make_unique<Workspace>(); w->id = L"second01"; w->started = true; auto& s = w->s; s.profileId = w->id; s.dataDir = dirB; s.profileDir = dirB + L"\\profile"; s.sessionFile = dirB + L"\\session"; s.downloadsFile = dirB + L"\\downloads"; s.settingsFile = dirB + L"\\settings";
      s.pages = {tab(L"page-b")}; s.current = 0; second = w.get(); workspaces.push_back(std::move(w)); }
    ApplyLayout(); Layout(); ShowWindow(window, SW_SHOWNORMAL); ShowWindow(window, SW_SHOW); Layout(); EndPump(1200);
    EndExpect(IsWindowVisible(window) && !engineCreate && downloadPanel.Window(), "the window is shown on its own desktop, no engine can start");
    std::printf("     frame clock: %ls\n", frameClockReady ? NativeChrome::FrameClock::SourceName(frameClock.CurrentSource()) : L"timer");

    const int part = argc > 3 ? _wtoi(argv[3]) : 0; auto in = [part](int n) { return !part || part == n; };
    if (in(1)) {
    // ---- One download, its usual ends ------------------------------------------------------------------------------------
    { const std::string n = "one download"; EndClean(n); auto a = EndStart(1000); EndPump(400); a.op->Progress(500); EndPump(200);
      EndExpect(downloadPanel.Visible(), n + ": its list is open at the end"); a.op->Finish(); EndsWell(n, 1, true);
      a.op->Progress(1000); EndPump(200); EndExpect(EndRest(), n + ": a late progress event after the end changes nothing"); }
    { const std::string n = "the list closed before the end"; EndClean(n); auto a = EndStart(1000); EndPump(200); CloseDownloadSurfaces(false); a.op->Finish(); EndsWell(n, 1, true); }
    { const std::string n = "unknown size"; EndClean(n); auto a = EndStart(-1); EndPump(300); a.op->Progress(500); EndPump(200); a.op->Finish(); EndsWell(n, 1, true); }
    { const std::string n = "cancelled"; EndClean(n); auto a = EndStart(1000); EndPump(300); DownloadAction(a.id, DL::Action::Cancel); EndsWell(n, 0, false); }
    { const std::string n = "failed"; EndClean(n); auto a = EndStart(1000); EndPump(300); a.op->Interrupt(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NETWORK_FAILED); EndsWell(n, 0, false); }
    { const std::string n = "paused, then its end"; EndClean(n); auto a = EndStart(1000); EndPump(200); DownloadAction(a.id, DL::Action::Pause); EndPump(700);
      EndExpect(!EndPose().idle, n + ": a paused download keeps its ring"); DownloadAction(a.id, DL::Action::Resume); EndPump(100); a.op->Finish(); EndsWell(n, 1, true); }
    { const std::string n = "two at once"; EndClean(n); auto a = EndStart(1000), b = EndStart(1000); EndPump(300); a.op->Finish(); const Seen s = EndPump(2500);
      EndExpect(s.waves == 0 && !s.check && !EndPose().idle, n + ": one ends, the other goes on: the ring stays (" + EndSay() + ")"); b.op->Finish(); EndsWell(n, 1, true); }
    // Minimised, no frame runs: the model settles with the next feed, so only what shows and what is due are looked at.
    { const std::string n = "minimised at the end"; EndClean(n); auto a = EndStart(1000); EndPump(300); ShowWindow(window, SW_MINIMIZE); EndPump(200); a.op->Finish(); EndPump(6500); ShowWindow(window, SW_RESTORE); EndPump(1000, EndRest);
      EndExpect(EndPose().idle && !chrome.downloadIcon.NextWake(NativeChrome::Motion::Now()).delay, n + ": the static icon once the window is back (" + EndSay() + ")"); }

    }
    if (in(2)) {
    // ---- « À confirmer » (an http file: held 2 s after its last byte) ------------------------------------------------------
    auto held = [&](const std::string& n) { EndClean(n); auto a = EndStart(8, L"http://files.test/"); EndPump(100); a.op->Progress(8); EndPump(4000, [&] { auto* i = FindDownload(a.id); return i && i->held; });
      auto* i = FindDownload(a.id); EndExpect(i && i->held, n + ": it is held"); return a; };
    { const std::string n = "held"; held(n); EndsWell(n, 0, false); }
    { const std::string n = "held, then thrown away"; auto a = held(n); EndPump(EndMs, EndRest); DownloadAction(a.id, DL::Action::Discard); EndPump(300); EndExpect(EndRest() && !FindDownload(a.id), n + ": the static icon"); }
    { const std::string n = "held, then kept"; auto a = held(n); EndPump(EndMs, EndRest); DownloadAction(a.id, DL::Action::Keep); EndPump(1000); EndPump(EndMs, EndRest); auto* i = FindDownload(a.id);
      EndExpect(EndRest() && i && i->state == DL::State::Completed, n + ": the static icon"); }

    }
    // ---- A second download during the end of the first (#254) ---------------------------------------------------------------
    // It ends while the check still turns back into the arrow (0.4 s at most): the reported fault.
    using Do = std::function<void(EndDownload)>;
    const Do finish = [](EndDownload d) { d.op->Progress(1000); d.op->Finish(); }, cancel = [](EndDownload d) { DownloadAction(d.id, DL::Action::Cancel); },
             fail = [](EndDownload d) { d.op->Interrupt(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NETWORK_FAILED); }, removed = [](EndDownload d) { DownloadAction(d.id, DL::Action::Remove); };
    const struct { const char* name; Do end; int waves; } ends[] = {{"finished", finish, 1}, {"cancelled", cancel, 0}, {"failed", fail, 0}, {"removed from the list", removed, 0}};
    const struct { const char* name; std::function<bool()> at; } moments[] = {{"during the confirmation", CheckShown}, {"while the check goes back", CheckGoesBack}, {"while the icon leaves", Leaves}};
    for (int k = 0; k < 3; ++k) if (in(3 + k)) for (const auto& e : ends) {
        const auto& m = moments[k];
        const std::string n = std::string("a second one started ") + m.name + ", " + e.name + " at once"; EndClean(n); const Seen s = EndFirst(m.at);
        EndExpect(s.waves == 1 && s.check, n + ": the first one had its wave and its confirmation"); auto b = EndStart(1000); EndPump(30); e.end(b); EndsWell(n, e.waves, e.waves > 0);
    }
    if (in(2)) {
    { const std::string n = "after a cancelled one, a second finished while the ring rolls back"; EndClean(n); auto a = EndStart(1000); EndPump(300); DownloadAction(a.id, DL::Action::Cancel); EndPump(EndMs, RollsBack);
      auto b = EndStart(1000); EndPump(30); finish(b); EndsWell(n, 1, true); }
    { const std::string n = "a second finished at once, a third that lasts"; EndClean(n); EndFirst(CheckShown); auto b = EndStart(1000); EndPump(20); finish(b); auto c = EndStart(1000); EndPump(1500); c.op->Progress(500); EndPump(50);
      const auto p = EndPose(); EndExpect(!p.idle && p.success < 0 && p.ring < NativeChrome::DownloadIcon::FillEnd && p.ring > NativeChrome::DownloadIcon::Morph, n + ": its progress shows (" + EndSay() + ")"); c.op->Finish(); EndsWell(n, 1, true); }
    { const std::string n = "a second one that lasts"; EndClean(n); EndFirst(CheckShown); auto b = EndStart(1000); EndPump(1500); b.op->Finish(); EndsWell(n, 1, true); }
    { const std::string n = "a second finished at once, the window minimised"; EndClean(n); EndFirst(CheckShown); ShowWindow(window, SW_MINIMIZE); EndPump(100); auto b = EndStart(1000); EndPump(20); finish(b); EndPump(7000); ShowWindow(window, SW_RESTORE); EndPump(1500, EndRest);
      EndExpect(EndRest(), n + ": the static icon once the window is back (" + EndSay() + ")"); }
    { const std::string n = "the profile left and found again during the end"; EndClean(n); auto a = EndStart(1000); EndPump(300);
      SwitchWorkspace(second->id); EndPump(EndMs, RollsBack); SwitchWorkspace(first->id); { WorkspaceScope scope(first); a.op->Finish(); } SwitchWorkspace(second->id); EndPump(EndMs, EndRest);
      EndExpect(EndRest(), n + ": the static icon in the other profile (" + EndSay() + ")"); SwitchWorkspace(first->id); EndPump(600); EndExpect(EndRest(), n + ": the static icon back in its own (" + EndSay() + ")"); }

    // ---- Reduced motion: no wave, the still confirmation, then the static icon ----------------------------------------------
    { const std::string n = "reduced motion"; motion.SetReducedMotion(true); EndClean(n); auto a = EndStart(1000); EndPump(200); a.op->Finish(); EndPump(300); auto b = EndStart(1000); EndPump(20); finish(b); EndsWell(n, 0, true); motion.SetReducedMotion(false); }
    }

    // ---- The connection drops, the engine takes the download up again (#254) ------------------------------------------------
    if (in(6)) {
    for (const bool range : {false, true}) {
        const std::string n = range ? "dropped once, resumed at the same byte" : "dropped once, from the beginning"; EndClean(n); auto a = EndStart(1000); const std::wstring path = a.op->path; EndPump(300); a.op->Progress(600); EndPump(50);
        auto* b = EndDrop(a.op, range); EndPump(50);
        EndExpect(downloads.size() == 1 && downloads[0].id == a.id && downloads[0].state == DL::State::InProgress, n + ": one row (" + std::to_string(downloads.size()) + ")");
        EndExpect(b->path == path && EndRow(a.id).path == path && EndRow(a.id).received == (range ? 600 : 0), n + ": its own place and name, its progress the engine's (" + std::to_string(EndRow(a.id).received) + ")");
        b->Progress(800); EndExpect(EndRow(a.id).received == 800, n + ": the row follows the operation that is alive"); b->Finish(); EndsWell(n, 1, true);
        a.op->Finish(); EndExpect(downloads.size() == 1 && EndRow(a.id).state == DL::State::Completed && EndRest(), n + ": the old operation says nothing more to the row");
    }
    for (const bool range : {false, true}) {
        const std::string n = std::string("the end by the old operation, ") + (range ? "206" : "200"); EndClean(n); auto a = EndStart(1000); EndPump(200); auto* b = EndDrop(a.op, range); EndPump(20);
        a.op->Finish(); EndExpect(downloads.size() == 1 && EndRow(a.id).state == DL::State::Completed, n + ": the row is over"); EndsWell(n, 1, true);
        b->Progress(700); b->Interrupt(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NETWORK_FAILED); EndPump(50); EndExpect(EndRow(a.id).state == DL::State::Completed && EndRest(), n + ": nothing brings it back or fails it afterwards");
    }
    { const std::string n = "the old operation fails, the new one goes on"; EndClean(n); auto a = EndStart(1000); EndPump(200); auto* b = EndDrop(a.op, true); a.op->Interrupt(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NETWORK_FAILED); EndPump(50);
      EndExpect(EndRow(a.id).state == DL::State::InProgress && !EndPose().idle, n + ": the row goes on"); b->Finish(); EndsWell(n, 1, true); }
    for (const bool range : {false, true}) { const std::string n = std::string("dropped until the engine gives up, ") + (range ? "206" : "200"); EndClean(n); auto a = EndStart(1000); EndPump(200); auto* op = a.op; for (int i = 0; i < 5; ++i) { op->Progress(600); op = EndDrop(op, range); EndPump(20); }
      op->resumable = true; op->Interrupt(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_SERVER_CONTENT_LENGTH_MISMATCH); EndsWell(n, 0, false); EndExpect(downloads.size() == 1 && EndRow(a.id).state == DL::State::Failed, n + ": one row, failed (" + std::to_string(downloads.size()) + ")");
      DownloadAction(a.id, DL::Action::Retry); EndPump(50); EndExpect(op->state == COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS && EndRow(a.id).state == DL::State::InProgress, n + ": « Réessayer » acts on the last operation"); op->Finish(); EndsWell(n + ", then retried", 1, true); }
    { const std::string n = "paused by the person, resumed, then dropped"; EndClean(n); auto a = EndStart(1000); EndPump(200); DownloadAction(a.id, DL::Action::Pause); EndPump(100); DownloadAction(a.id, DL::Action::Resume); EndPump(50); auto* b = EndDrop(a.op, true); EndPump(50);
      EndExpect(downloads.size() == 1 && EndRow(a.id).state == DL::State::InProgress, n + ": one row, in progress"); DownloadAction(a.id, DL::Action::Pause); EndExpect(EndRow(a.id).state == DL::State::Paused, n + ": it can be paused again"); DownloadAction(a.id, DL::Action::Resume); b->Finish(); EndsWell(n, 1, true); }
    { const std::string n = "dropped, then cancelled"; EndClean(n); auto a = EndStart(1000); EndPump(200); auto* b = EndDrop(a.op, false); EndPump(20); DownloadAction(a.id, DL::Action::Cancel);
      EndExpect(b->reason == COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_USER_CANCELED && EndRow(a.id).state == DL::State::Cancelled, n + ": the operation that is alive is cancelled"); EndsWell(n, 0, false); }
    { const std::string n = "the same address twice on purpose, one dropped"; EndClean(n); auto a = EndStart(1000); auto* twin = new EndOperation; twin->uri = a.op->uri; twin->path = endFolder + L"\\twin (1).bin"; twin->total = 1000; { EndStarting args(twin); DownloadStarting(&args, 0); }
      EndExpect(downloads.size() == 2, n + ": two rows, as asked"); const int second2 = downloads.front().id; EndPump(200); twin->Progress(300); auto* b = EndDrop(twin, true); EndPump(20);
      EndExpect(downloads.size() == 2 && EndRow(second2).received == 300 && b->path == EndRow(second2).path, n + ": still two, the dropped one goes on"); b->Finish(); EndPump(300); EndExpect(EndRow(a.id).state == DL::State::InProgress && !EndPose().idle, n + ": the other one goes on"); a.op->Finish(); EndsWell(n, 1, true); }
    { const std::string n = "« Demander où enregistrer »"; EndClean(n); settings.askWhereToSave = true; auto a = EndStart(1000); EndPump(100); auto* b = EndDrop(a.op, true); EndExpect(pendingDownloads.empty() && downloads.size() == 1, n + ": not asked again"); settings.askWhereToSave = false; b->Finish(); EndsWell(n, 1, true); }
    { const std::string n = "dropped, then held"; EndClean(n); auto a = EndStart(8, L"http://files.test/"); EndPump(100); auto* b = EndDrop(a.op, false); b->Progress(8); EndPump(4000, [&] { return EndRow(a.id).held; });
      EndExpect(downloads.size() == 1 && EndRow(a.id).held, n + ": one row, « À confirmer »"); DownloadAction(a.id, DL::Action::Discard); EndPump(EndMs, EndRest); EndExpect(EndRest() && downloads.empty(), n + ": thrown away, the static icon"); }
    { const std::string n = "a private window"; EndClean(n); privateWindow = true; auto a = EndStart(1000); EndPump(100); auto* b = EndDrop(a.op, true); EndExpect(downloads.size() == 1, n + ": one row"); b->Finish(); EndsWell(n, 1, true); privateWindow = false; }
    { const std::string n = "in the profile that is hidden"; EndClean(n); auto a = EndStart(1000); EndPump(100); SwitchWorkspace(second->id); EndPump(EndMs, EndRest); EndOperation* b; { WorkspaceScope scope(first); b = EndDrop(a.op, true); EndExpect(downloads.size() == 1, n + ": one row there"); }
      EndPump(100); EndExpect(downloads.empty() && EndRest(), n + ": nothing in the other one"); SwitchWorkspace(first->id); EndPump(400); EndExpect(!EndPose().idle, n + ": its ring is back with it"); b->Finish(); EndsWell(n, 1, true); }
    }

    std::printf("%s: %d checks, %d failures\n", endFailures ? "FAIL" : "PASS", endChecks, endFailures);
    std::fflush(stdout); TerminateProcess(GetCurrentProcess(), endFailures ? 1 : 0); return endFailures ? 1 : 0;
}
