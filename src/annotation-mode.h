#pragma once
#include "i18n.h"
// Annotation mode — browser integration (V2). Included once by src/main.cpp, after the page menu (it
// uses the host's globals: tabs, chrome, accessibility, settings, Log, Layout…).
// Contract: plan-annotations-mcp-local/design/annotations-v2-brief.md (+ the Paper « Spéc » boards).
//
// Budget « au repos = aucune activité »: until the user does something, nothing here runs — no script,
// listener, thread, timer, folder watch, store read or window.
// Lot R (2026-11-24): the old annotation system is gone — no note panel (« Ajouter »), no launcher, no cards, no
// annotation history (Ctrl+Maj+H). A selection always goes to the chat (src/chat-host.h): a bubble on the element
// (« Commentaire ») or the panel at the right (« Panneau »), chosen with the band's switch.
//
//   activation   ExecuteScript(page script) in the ACTIVE tab only (src/annotation-script.h); the page
//                moves down 32 DIP under the band. « Ton agent »: nothing opens by itself any more — the
//                band's reminder « Aucun agent connecté · Connecter » shows while no CHAT agent is ready
//                (src/agent-status.h; the chat panel closed) and its click opens « Ton agent »
//                (src/ton-agent-entry.h). « Connecter un agent » (MCP): Réglages › Agents › advanced, on a click.
//   connect      « Connecter avec Claude / Codex » (explicit click only) -> src/agent-connect.h off the UI
//                thread (backup + atomic write; .mcpb when associated, else config merge); « Déconnecter »
//                removes only our entry. BROWSER_ANNOTATIONS_CONNECT_ROOT redirects every write (sandbox).
//   selection    one page message (validated: src/annotation-host.h) -> the chat takes the element (Chat::TakeSelection).
//                The native layer copies the page's frame, the page hides its own and says « hidden » ->
//                Page.captureScreenshot (CDP, whole viewport), fallback CapturePreview + crop; decoding/encoding on
//                the thread pool (src/annotation-capture.h). The image joins the chat's element (Chat::OnCaptured).
//   watch        ReadDirectoryChangesW on the store only while an agent's connection is followed (the « Connecter
//                un agent » modal, the tutorial, an extension being installed).
//   V3-B         entry: the band slides (220 ms), the page receives a 500 ms blue wash (EntryVeil, destroyed at
//                the end, faded from its value if the mode ends first), the band's
//                wave starts at 220 ms (stopped when the window is minimised, hidden or in the background: the host
//                calls AnnotationWindowState). The page script gets the cursor (SVG + size from the DPI and the
//                Windows pointer size) and draws the spacing inspector; its geometry joins the native frame copy.
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <type_traits>
#include <utility>

#ifdef BROWSER_ANNOTATIONS
#include "annotations.h"
#include "agent-connect.h"
#include "real-agents.h"             // this computer's agents: the release channel, or the opt-in (ConnectEnv's Codex CLI)
#include "annotation-ui.h"
#include "annotation-private.h"      // #125: a private window's annotations are erased when it closes
#include "annotation-sites.h"        // #125: « Annoter » on local projects and files only (the one rule)
#include "annotation-onboarding.h"   // #125 v2: the mode's tutorial, in the place of « Connecter un agent » the first time
#include "annotation-local-card.h"   // #125 v2 E1b: « Annoter marche sur vos projets et fichiers locaux » on a live site
#include "annotation-frame-card.h"   // iframes case 2: the card of an iframe of another site, its « En savoir plus » panel
RECT RegionScreen(int id);           // src/main.cpp: a chrome control in screen pixels (the card sits under the button)
#include "ton-agent-entry.h"          // « Ton agent »: the band's reminder opens the agents' screen (worker B defines it)
#include "chat-agents-view.h"        // « Ton agent »: the chat agents' one status, as the reminder and Réglages › Agents read it
bool ColumnPopoverAt(int id, float gap, POINT& bottomLeft);   // src/main.cpp (#127): the column's popover place
#include "annotation-script.h"
#include "annotation-host.h"
#include "annotation-capture.h"

namespace Ann {
namespace BA = BrowserAnnotations; namespace AUI = NativeChrome::Annotations; namespace AH = AnnotationHost; namespace AC = AgentConnect;

struct Start { int kind = 0; POINT at{}; std::wstring text; };   // 0 none, 1 point (WebView px), 2 text selection
struct Session {
    bool active = false, injected = false, frozen = false, captureWanted = false;
    std::weak_ptr<Tab> tab; std::uint64_t navStamp = 0; std::wstring source; std::string nonce; double zoom = 1;
    std::uint64_t serial = 0;                 // one per selection: late async results are dropped
    std::int64_t pageSeq = -1;                // the page's selection counter (its « hidden » message)
    double selectedAt = 0, clickLagMs = -1;   // NowMs() at the selection message; page click -> host (ms)
    AH::Selection sel; BA::Annotation pending; std::string origin;
    std::uint32_t pageAccent = 0x3E67FF;      // the accent the page script paints (0xRRGGBB): the window's SETTLED accent
    bool accentOwed = false;                  // an accent change waits for the capture under way (ShotDone)
    bool paused = false;                      // chat intégré (V1.4): selection switched off, the chat panel stays open
    bool pageReduced = false;                 // the reduced motion the page script was given (Params, then « reduced »)
} s;
std::uint64_t serials = 0;                    // never reset: a new session never matches an old result
AUI::Banner banner; AUI::ConnectModal connect; AUI::SelectionFrame frame; AUI::EntryVeil veil;
// #125: the onboarding window, made when it opens (a closed one stays until the next, never deleted from its own callback).
std::unique_ptr<NativeChrome::AnnotationOnboardingUI::Window> onboarding;
std::weak_ptr<Tab> onboardingTab;   // the tab it was opened over: set aside for a sign-in (TutorialTabChanged), it comes back there
bool onboardingMode = false;        // the mode was on over that tab when the tutorial stepped aside (on again at its return)
// #125 (Val, 2026-11-24): what a private window annotates is erased when it closes (src/annotation-private.h): this
// process's ledger (opened at its first note), and the notes still being written (the close waits for them).
AnnotationPrivate::Ledger privateLedger; std::atomic<int> jobsInFlight{0};
bool OnboardingOpen() { return onboarding && onboarding->Visible(); }
NativeChrome::AnnotationLocalCard::Card localCard;   // #125 v2 E1b
// Iframes case 2 (src/annotation-frame-card.h): the card of the iframe of another site under the pointer and its « En savoir
// plus » panel. The page tells when the hover enters / leaves such a frame (« frameHover »): its n and its rectangle (CSS px).
NativeChrome::AnnotationFrameCard::Card xoCard; NativeChrome::AnnotationFrameCard::Help xoHelp;
struct XoHover { bool on = false; std::int64_t n = -1; double x = 0, y = 0, w = 0, h = 0; } xo;
constexpr UINT_PTR XoShowTimer = 8, XoHideTimer = 16;   // the card's 120 ms before showing, its 300 ms after the hover left
bool buttonOff = false;                              // #125 v2 E1a: the toolbar button greyed on a live site (still clickable)
// V3 capture pipeline (src/annotation-frame.h): one shot at a time; the page is only told to resume once the engine
// has its frame.
struct ShotJob { std::uint64_t serial = 0; std::int64_t pageSeq = -1; bool waiting = false, inFlight = false, deferred = false; AH::Selection sel; double selectedAt = 0, lag = -1, handoffAt = 0, frameMs = 0, hiddenAt = 0;
                 long long copyStart = 0;   // anim J3b: when its copy was prepared (UTC ms, the log's timeline)
                 bool awaitStill = false;   // anim J3b, choice B: the copy waits for the page's « still »
                 bool forced = false, forceOnReturn = false, bound = false;   // anim J3b bound: the shot taken without the copy; its 1 s timer
                 bool invalid = false, retakeWait = false, retakeReady = false; int retakes = 0; AH::Selection retakeSel; };   // anim J3b: a shot spoilt by a scroll, retaken once
ShotJob shot; bool resumeOwed = false; std::uint64_t frameSerial = 0;
bool uiReady = false, purged = false, laterThisSession = false, connectLaunch = false;
std::unique_ptr<BA::Store> store; std::mutex writeLock;
std::wstring loggedOnce;
HWND post = nullptr; constexpr UINT JobDone = WM_APP + 1, WatchChanged = WM_APP + 2, ShotStart = WM_APP + 3, FullscreenExit = WM_APP + 4, ShotPresent = WM_APP + 5; constexpr UINT_PTR HideTimer = 1, FrameTimer = 2, CtrlTimer = 4, RetakeBound = 32;   // RetakeBound: anim J3b
struct Watch { HANDLE thread = nullptr, stop = nullptr; std::wstring root; } watch; std::atomic<bool> watchSignal{false};
struct Menu { bool valid = false, selection = false; POINT at{}; std::wstring text; } menu;
// Agents (src/agent-connect.h), read off the UI thread.
struct Agents { bool known = false, claudeFolder = false, codexFolder = false; AC::Status claude, codex; std::wstring removable; bool any() const { return claude.connected() || codex.connected(); } } agents;
bool agentsBusy = false; std::vector<std::function<void()>> agentsThen;
bool connectBusy[2] = {false, false}, pendingInstall = false;
bool Reduced() { return motion.ReducedMotion(); }
// The band's one clock (R25, extended to the entry and the exit on 2026-12-15, jump audit 1-4): its visible height and the
// page under it move together at every frame, on one ramp and one curve, whatever moves it (the mode on / off, « sélection »
// on / off). Reduced motion: no slide (the band fades at its place; the page steps in at the start, out at the end).
inline constexpr int BandSlideInMs = 240, BandSlideOutMs = 240;   // R25: ~12 frames at 60 Hz, regular steps
AUI::Ramp bandSlide; bool bandSliding = false, bandHideAtEnd = false, bandDropOwed = false; int bandFrames = 0;
// bandDropOwed (reduced motion's exit, « sélection » off): the page has stepped up; the band, still whole over the page's
// top, is taken away at the next frame (the page's window lands a compositor frame after its move: never a frame with the
// page down and no band). Place leaves the band where it is meanwhile.
// Jump audit 2, by construction: at the entry the band is shown (fully hidden) first and the ramp starts at the NEXT frame,
// once that first present is on screen (bandArmed); the entry veil starts then too (veilOwed), never before the band.
bool bandArmed = false, veilOwed = false;
// The band's visible height while the slide drives it: max(this frame, last frame). The page's window reaches its new place
// a compositor frame after its move (test server, real window: the band's pixels, updated at once, left a 5-6 px gap above
// the page going up); growing, the band leads; shrinking, it keeps last frame's edge one frame more: an overlap of one step
// at most, never a gap, whatever the compositor.
float bandVisible = 0;
// Jump audit 10: how far the toolbar button shows « on »: the slide's own value while it moves, else the mode's state.
bool Selecting();
float ToolbarOn() { return bandSliding ? NativeChrome::Motion::Clamp(bandSlide.Value(NativeChrome::Motion::Now())) : Selecting() ? 1.f : 0.f; }
} // namespace Ann
// Chat intégré (src/chat-host.h, included at the end of this file): what the mode asks it.
namespace Chat {
bool Open();                                             // the panel is open (or opening)
bool ComposerFull();                                     // « Panneau » already holds its 10 elements (lot R): the next click adds nothing
bool AskedFor();                                         // … because the user asked for it (not only opened by the mode's start in « Panneau »)
bool Shown();                                            // … or still sliding out
bool TakeSelection(const std::shared_ptr<Tab>& t, std::uint64_t serial, bool captureImpossible);   // the selection goes to the chat (a bubble, or a chip in the panel opened if needed); false: it could not take it
void OnSelection(const std::shared_ptr<Tab>& t, std::uint64_t serial, bool captureImpossible);
void SelectionChanged();                                 // V1.4: the selection was switched on / off (the aim button's state)
void OnAnchor(const AnnotationHost::Envelope& e);        // Mode Commentaire: the bubble's element moved (or is gone)
bool BubbleOpen();                                       // … its bubble is open (review M4: Escape closes it first)
HWND TonAgentHandle();                                   // « Ton agent » opened alone (src/chat-ton-agent.h): its window, or none
void CloseBubble(bool focusPage);
void SwitchLayout(bool comment);                         // the band's switch (Paper 1AYP-0)
void ScriptReady();                                      // the mode's page script is in the page
bool OnCaptured(std::uint64_t serial, const AnnotationCapture::Result& r);   // true: the image was for the chat
bool CommentFirst(const std::shared_ptr<Tab>& t);        // R18: Mode Commentaire — the bubble opens before the shot starts
bool OpenEarly(const std::shared_ptr<Tab>& t, const AnnotationHost::Envelope& e);   // R18: the click's light « selecting »: the bubble opens now
void Toggle(bool keyboard);                              // band button / Ctrl+Maj+D
void ModeEntered();
void ModeExited();
void ReducedMotionChanged();                             // « Réduire les animations » changed: the chat page hears it again
bool KeepsMode(const std::shared_ptr<Tab>& t);           // a navigation of the chat's page keeps the mode (re-armed after)
void PageNavigating(const std::shared_ptr<Tab>& t);
void Layout();
}
namespace Ann {
// ---------------------------------------------------------------- settings (src/annotation-entry.h): keys owned by the settings
// worker, read when they exist (compile-time detection), defaults otherwise.
namespace Prefs {
#define ANN_HAS(Name, field) template<class S, class = void> struct Name : std::false_type {}; \
    template<class S> struct Name<S, std::void_t<decltype(std::declval<S&>().field)>> : std::true_type {};
ANN_HAS(HasPrompt, annotationConnectPrompt) ANN_HAS(HasDeclines, annotationConnectDeclines) ANN_HAS(HasRetention, annotationRetentionDays)
ANN_HAS(HasOnboarded, annotationOnboarded)
#undef ANN_HAS
constexpr int MaxDeclines = 3;
int sessionDeclines = 0;   // without the key: counted for this run only
template<class S> bool Prompt(const S& st) { if constexpr (HasPrompt<S>::value) return bool(st.annotationConnectPrompt); else return (void)st, true; }
template<class S> int Declines(const S& st) { if constexpr (HasDeclines<S>::value) return int(st.annotationConnectDeclines); else return (void)st, sessionDeclines; }
template<class S> void AddDecline(S& st) {
    if constexpr (HasDeclines<S>::value) { if (int(st.annotationConnectDeclines) < MaxDeclines) { st.annotationConnectDeclines = st.annotationConnectDeclines + 1; SaveSettings(); } }
    else { (void)st; if (sessionDeclines < MaxDeclines) ++sessionDeclines; }
}
// #125: the onboarding was finished or skipped once (without the key: for this run only).
bool sessionOnboarded = false;
template<class S> bool Onboarded(const S& st) { if constexpr (HasOnboarded<S>::value) return bool(st.annotationOnboarded); else return (void)st, sessionOnboarded; }
template<class S> void SetOnboarded(S& st) {
    if constexpr (HasOnboarded<S>::value) { if (!st.annotationOnboarded) { st.annotationOnboarded = true; SaveSettings(); } }
    else { (void)st; sessionOnboarded = true; }
}
template<class S> std::int64_t Retention(const S& st) {
    if constexpr (HasRetention<S>::value) { const int d = int(st.annotationRetentionDays); return d == 7 || d == 30 || d == 90 ? std::int64_t(d) * 86400 : 0; }
    else return (void)st, 0;
}
}
double NowMs() { static LARGE_INTEGER f{}; if (!f.QuadPart) QueryPerformanceFrequency(&f); LARGE_INTEGER c; QueryPerformanceCounter(&c); return double(c.QuadPart) * 1000.0 / double(f.QuadPart); }
std::wstring Ms(double v) { return std::to_wstring(int(std::lround(v))); }
long long UtcMs() { FILETIME ft; GetSystemTimePreciseAsFileTime(&ft); ULARGE_INTEGER u{}; u.LowPart = ft.dwLowDateTime; u.HighPart = ft.dwHighDateTime; return (long long)(u.QuadPart / 10000ULL) - 11644473600000LL; }
void Announce(const std::wstring& text) { accessibility.Notify('N', text.c_str(), L"Annotation" /* i18n-exempt: UIA activity id */); Log(L"ANNOTATE " + text); }
void LogOnce(const std::wstring& what) { if (loggedOnce.find(what) != std::wstring::npos) return; loggedOnce += what + L";"; Log(L"ANNOTATE ignored page message: " + what); }
// Annotations are GLOBAL (one store for every profile, src/annotations.h): the application's data root
// (profiles-integration.h `profileRoot`: the folder holding profiles.txt and the default profile's layout),
// never `dataDir`, which follows the profile shown in this window. Before profiles, both were the same folder.
std::wstring DataRoot() { return profileRoot.empty() ? dataDir : profileRoot; }
std::wstring PrivateDir() { return DataRoot() + L"\\annotations-private"; }   // the private windows' ledgers (beside the store, never in it)
// Lot R (decision A): what the chat keeps in a private window (conversations, site -> folder memory, the copies of the
// project's files taken before a turn) goes into this window's own folder beside its ledger, erased with it when the
// window closes, and at the next start after a crash (src/annotation-private.h). Empty: not a private window, or the
// ledger could not be opened — the chat then stays off in this window (Chat::AskAvailable).
std::wstring PrivateData() {
    static std::wstring made;   // asked at every layout: the folder is made once
    if (!privateWindow) return L"";
    if (!made.empty() && privateLedger.Opened()) return made;
    if (!privateLedger.Opened() && !privateLedger.Open(PrivateDir())) return L"";
    made = privateLedger.DataDir(); return made;
}
// Created on the UI thread before any job uses it (every caller of Run touches it first).
BA::Store& Store() { if (!store) store = std::make_unique<BA::Store>(BA::GlobalStoreRoot(DataRoot())); return *store; }
// Older builds kept one store per profile (<data root>\profiles\<id>\annotations): merged once into the global
// store, without loss, by the first job of the session, before it touches the store (RunJob).
std::once_flag migrateOnce; BA::MergeReport migration; std::atomic<bool> migrationToLog{false};
void MigrateOnce() {
    std::call_once(migrateOnce, [] { migration = BA::MigrateProfileStores(DataRoot()); if (migration.stores) migrationToLog = true; });
}
void LogMigration() {
    if (!migrationToLog.exchange(false)) return;
    const auto& m = migration;
    // i18n-exempt-begin: log lines (English diagnostics)
    Log(L"ANNOTATE per-profile stores merged into " + Store().Root() + L": " + std::to_wstring(m.stores) + L" store(s), " + std::to_wstring(m.moved) + L" moved, " +
        std::to_wstring(m.identical) + L" identical, " + std::to_wstring(m.kept) + L" kept in place (conflict or link), " + std::to_wstring(m.failed) + L" failed" +
        (m.removed ? L"; old folders removed" : L"; old folders kept (see kept / failed)"));   // i18n-exempt-end
}
// Identity per channel (public download plan B, item 5): a release install and a dev / preview copy coexist in the same
// Claude / Codex configuration under two names; the release payload carries its bridge in assets\bin, dev / preview
// builds next to browser.exe (an installed browser always uses <root>\bin, see AgentConnect::LocateBridge).
#ifdef BROWSER_CHANNEL_RELEASE
constexpr const char* ServerNameText = AC::DefaultServerName;   // "browser-annotations"
constexpr AC::BridgeLayout BridgeLayoutOfBuild = AC::BridgeLayout::AssetsBin;
#else
constexpr const char* ServerNameText = "browser-annotations-preview";
constexpr AC::BridgeLayout BridgeLayoutOfBuild = AC::BridgeLayout::Sibling;
#endif
// source.instance.channel of an annotation: the build's channel ("release" / "dev"); a design preview build
// (BROWSER_PREVIEW) and an unstamped build keep the historical "preview".
#if defined(BROWSER_PREVIEW) || !defined(BROWSER_CHANNEL_TEXT)
constexpr const char* SourceChannel = "preview";
#else
constexpr const char* SourceChannel = BROWSER_CHANNEL_TEXT;
#endif
std::string ServerName() { return ServerNameText; }
std::wstring BrowserExe() { std::wstring exe(32768, L'\0'); const DWORD n = GetModuleFileNameW(nullptr, exe.data(), DWORD(exe.size())); exe.resize(n < exe.size() ? n : 0); return exe; }
AC::Target ConnectTarget() {
    AC::Target t; t.bridgeExe = AC::LocateBridge(BrowserExe(), BridgeLayoutOfBuild).path; t.storeRoot = Store().Root(); t.serverName = ServerName();
#ifdef BROWSER_VERSION_TEXT
    t.version = BROWSER_VERSION_TEXT;
#endif
    return t;
}
std::wstring EnvVar(const wchar_t* name) {
    wchar_t b[2048]; const DWORD n = GetEnvironmentVariableW(name, b, 2048);
    return n > 0 && n < 2048 ? std::wstring(b, n) : std::wstring();
}
// The real environment, or — BROWSER_ANNOTATIONS_CONNECT_ROOT set (sandbox, tests) — a test folder that receives
// every write: <root>\AppData\Roaming (Claude), <root>\home\.codex (Codex); no .mcpb opening, no codex CLI
// unless BROWSER_ANNOTATIONS_CONNECT_PATH names a folder for it.
AC::Environment ConnectEnv() {
    auto env = AC::Environment::FromProcess();
    const std::wstring root = EnvVar(L"BROWSER_ANNOTATIONS_CONNECT_ROOT");
    if (!root.empty()) {
        env.appData = root + L"\\AppData\\Roaming"; env.localAppData = root + L"\\AppData\\Local";
        env.userProfile = root + L"\\home"; env.codexHome = root + L"\\home\\.codex";
        env.path = EnvVar(L"BROWSER_ANNOTATIONS_CONNECT_PATH");
        env.mcpbAssociated = [] { return false; }; env.openFile = [](const std::wstring&) { return false; };
        env.testMode = true;   // + the guard: even a wrong redirection can never reach the real folders
    } else if (!RealAgents::Allowed()) {
        // A build that is not the public release, without the opt-in (src/real-agents.h): this computer's codex.exe is
        // neither looked for nor run (`codex mcp add`); « Connecter avec Codex » edits config.toml itself, its own
        // fallback without the CLI. The release channel is unchanged (Allowed() is a compile-time true there).
        env.path.clear();
    }
    return env;
}
bool ConnectRedirected() { return !EnvVar(L"BROWSER_ANNOTATIONS_CONNECT_ROOT").empty(); }

// ---------------------------------------------------------------- thread pool -> UI thread
struct Job { std::function<void()> work, done; };
// SEC-26: finished jobs wait here; JobDone carries no pointer (another process could post a forged one).
std::mutex jobsMutex; std::vector<std::unique_ptr<Job>> jobsDone;
LRESULT CALLBACK PostProc(HWND h, UINT m, WPARAM w, LPARAM l);
bool EnsurePost() {
    if (post) return true;
    WNDCLASSEXW wc{sizeof(wc)}; wc.lpfnWndProc = PostProc; wc.hInstance = instance; wc.lpszClassName = L"BrowserAnnotationPost";
    RegisterClassExW(&wc);
    post = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, nullptr);
    return post != nullptr;
}
VOID CALLBACK RunJob(PTP_CALLBACK_INSTANCE, PVOID p) {
    auto* j = static_cast<Job*>(p);
    try { MigrateOnce(); } catch (...) {}   // every job waits for the one-time merge of the old per-profile stores
    try { if (j->work) j->work(); } catch (...) {}
    --jobsInFlight;
    if (!post) { delete j; return; }
    { std::lock_guard<std::mutex> lock(jobsMutex); jobsDone.emplace_back(j); }
    PostMessageW(post, JobDone, 0, 0);
}
void Run(std::function<void()> work, std::function<void()> done) {
    Store();
    auto* j = new Job{std::move(work), std::move(done)};
    ++jobsInFlight;
    if (!EnsurePost() || !TrySubmitThreadpoolCallback(RunJob, j, nullptr)) { --jobsInFlight; Log(L"ANNOTATE thread pool unavailable"); delete j; }
}

// ---------------------------------------------------------------- availability, chrome
std::shared_ptr<Tab> ModeTab() { return s.active ? s.tab.lock() : nullptr; }
// #125: the mode starts only where src/annotation-sites.h allows it — local projects (localhost, 127.x, [::1],
// *.localhost) and local files — in a normal window as in a private one (AnnotationSites::OnlineInPrivateWindow). Anywhere
// else the toolbar button keeps its unavailable state, with Paper E1a's tooltip as a whole (not « Annoter — {reason} »):
// « Mode Annotation - seulement sur vos projets et fichiers locaux ».
bool SiteAllowed(const std::wstring& url) { return AnnotationSites::Allowed(AH::Utf8(url), privateWindow); }
bool Available(const std::shared_ptr<Tab>& t, std::wstring* why) {
    auto no = [&](const wchar_t* w) { if (why) *why = w; return false; };
    if (halted || !t || t->closed || !t->view.p || !t->controller.p) return no(TR(annotate_no_page));
    if (t->home) return no(TR(annotate_open_web_page));
    if (!t->https.shown.empty() || !t->errorPage.shown.empty() || t->sandbox || IsSandboxUri(t->uri)) return no(TR(annotate_no_internal));
    if (!SiteAllowed(t->uri)) return no(TR(annotate_local_only));
    if (InFullscreen() || PageFullscreenActive()) return no(TR(annotate_no_fullscreen));
    return true;
}
bool Selecting() { return s.active && !s.paused; }   // the mode as the user sees it: band, toolbar button, « viseur »
void SyncChrome() {
    chrome.annotateShown = true; chrome.annotateActive = Selecting();
    std::wstring why; const bool ok = Available(Active(), &why);
    buttonOff = !ok && !s.active && why == TR(annotate_local_only);   // #125 v2: a live site — greyed, its click opens the E1b card
    chrome.SetEnabled('N', ok || s.active || buttonOff); chrome.annotateOff = buttonOff;   // E1a also for screen readers (AnnotateHelp)
    chrome.annotateTip = Selecting() ? std::wstring(TR(annotate_tip_quit)) : ok ? std::wstring(TR(chrome_tip_annotate)) : why == TR(annotate_local_only) ? why : TRF(annotate_tip_unavailable, why);   // #125 E1a: the live-site tooltip is a whole sentence
    if (!chrome.paintAnnotate) chrome.paintAnnotate = [](ID2D1RenderTarget* t, ID2D1Factory* f, ID2D1SolidColorBrush* b, D2D1_RECT_F box, NativeChrome::Motion::InteractionVisual iv, bool focus) {
        AUI::ToolbarVisual v; v.active = Selecting(); v.on = ToolbarOn(); v.hover = chrome.Enabled('N') ? iv.hover : 0; v.press = iv.press; v.focus = focus; v.keyboard = keyboardModality; v.reduced = Reduced(); v.off = buttonOff;
        AUI::PaintToolbarButton(t, f, b, box, v);
    };
}
// The band's rectangle when `band` DIP of it are shown (its top fixed, its bottom on the page's top): BandRect() for what is
// shown now, BandRectFor(height) for where it rests (the slide's window, jump audit 2).
RECT BandRectFor(float band) {
    RECT c{}; GetClientRect(window, &c);
    // Mode Focus (owner's rule 2026-11-24, Paper « Annotation + Focus · barre du haut » 203J-0): the banner at the very top,
    // 4 DIP in from the window's left and right edges; the tabs and toolbar float under it (src/focus-mode.h).
    if (chrome.floating) { const auto b = NativeChrome::FocusMode::Banner(chrome.ClientWidth(), band); return {S(b.left), S(b.top), S(b.right), S(b.bottom)}; }
    const float top = chrome.ContentTop() - chrome.annotationBand;
    if (chrome.sidebar) return {S(chrome.SidebarZoneLeft()), S(top), c.right - S(NativeChrome::Sidebar::Zone::inset), S(top + band)};   // #127: over the page's width (answer 6)
    return {0, S(top), c.right, S(top + band)};
}
RECT BandRect() { return BandRectFor(chrome.annotationBand); }
// The band in its rectangle, cut where the complete column is open over the page (a narrow window's fold button): the
// same right edge as the hole src/main.cpp SidebarHoles cuts in the page windows. Mode Focus's column comes back UNDER
// the banner (Paper 2091-0 / 20EJ-0): nothing to cut there.
RECT CoveredBandFor(float band) {
    const RECT r = BandRectFor(band);
    const bool over = chrome.sidebar && chrome.sidebarOverlay && !chrome.sideHidden && !InFullscreen();
    banner.SetCover(r, over ? S(chrome.sideOver.column + NativeChrome::Sidebar::Overlay::border) : 0);
    return r;
}
RECT CoveredBand() { return CoveredBandFor(chrome.annotationBand); }
// The band at its place: while the slide drives it, its window at the full rectangle and its pixels down to the page's top.
void PlaceBand() {
    if (banner.Driven()) banner.SlideTo(CoveredBandFor(float(AUI::BannerSpec::height)), BandRectFor(bandVisible).bottom);
    else banner.Move(CoveredBand());
}
RECT PageClient(const std::shared_ptr<Tab>& t) {
    if (t && !IsRectEmpty(&t->placed)) return t->placed;
    RECT c{}; GetClientRect(window, &c); c.top = S(PageTopDip()); return c;   // Mode Focus: under the banner, not the toolbar
}
// The entry veil's rectangle: the page's, except while the band slides: the page then keeps its size and its bottom goes
// past the window (ContentBox); the veil keeps the page's resting bottom (4 DIP above the window's), so its rim does not
// jump up 32 DIP when the slide lands.
RECT VeilRect(const std::shared_ptr<Tab>& t) {
    RECT r = PageClient(t);
    if (bandSliding && !InFullscreen()) r.bottom = std::max(r.top, std::min<LONG>(r.bottom, S(chrome.height - NativeChrome::Sidebar::Zone::inset)));
    return r;
}
RECT ClientScreen() { RECT r{}; GetClientRect(window, &r); MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(&r), 2); return r; }
RECT PageScreen(const std::shared_ptr<Tab>& t) { RECT r = PageClient(t); MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(&r), 2); return r; }
void EnsureUi();
void XoReposition();
void Place() {
    // Jump audit 6: fullscreen (F11, or a page's element) while the mode is on: the band stayed at the chrome's place over the
    // fullscreen page. The mode ends with the switch, as it cannot start in fullscreen (Available): the band goes in the same
    // frame as the chrome (the switch is instant), and the mode's exit follows from the message loop (not inside this Layout).
    if ((s.active || bandSliding || bandDropOwed) && (InFullscreen() || PageFullscreenActive())) {
        bandSliding = bandHideAtEnd = bandDropOwed = false; banner.SetSlideDriven(false);
        if (banner.OnScreen()) { banner.Hide(false); banner.SetHidden(0); }
        if (s.active && EnsurePost()) PostMessageW(post, FullscreenExit, 0, 0);
    }
    if ((s.active || bandSliding) && !bandDropOwed) PlaceBand();   // jump audit 1: also while it slides out after the exit
    if (veil.Running()) veil.Move(VeilRect(Active()));
    Chat::Layout();
    XoReposition();   // iframes case 2: the frame card and its panel follow the layout
}

// ---------------------------------------------------------------- page script
void Cmd(const std::shared_ptr<Tab>& t, const std::wstring& op, const std::wstring& arg = L"null") {
    if (!t || !t->view.p || t->closed || halted) return;
    auto cb = Callback<ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR>([](HRESULT, LPCWSTR) -> HRESULT { return S_OK; });
    t->view->ExecuteScript(AUI::PageCommand(AH::Wide(s.nonce.empty() ? std::string("-") : s.nonce), op, arg).c_str(), cb); cb->Release();
}
// Final pass 1, R31: Ctrl held = the site as usual. The page sees Ctrl only when its own WebView has the keyboard (its
// pointer moves carry no Ctrl flag otherwise: keyboard in the band, the bubble, the panel). The host reads the state of
// the Ctrl key (GetAsyncKeyState: no hook, nothing else read) at each pointer move over the page (the page asks:
// « mods ») and every ~30 ms, only while the mode is on and this window is in front, and tells the page the changes.
// The page's zoom factor, read again when a page message needs it (it changes with Ctrl+= / Ctrl+- while the mode is on).
void RefreshZoom(const std::shared_ptr<Tab>& t) {
    if (!t || !t->controller.p) return;
    double z = 0; if (FAILED(t->controller->get_ZoomFactor(&z)) || !(z > 0)) return;
    if (std::fabs(z - s.zoom) > 1e-6) { Log(L"ANNOTATE zoom " + std::to_wstring(int(std::lround(s.zoom * 100))) + L" % -> " + std::to_wstring(int(std::lround(z * 100))) + L" %"); s.zoom = z; }
}
bool ctrlHeld = false;
bool OursInFront() { DWORD pid = 0; const HWND fg = GetForegroundWindow(); if (fg) GetWindowThreadProcessId(fg, &pid); return fg && pid == GetCurrentProcessId(); }
void CtrlPoll() {
    const bool down = s.active && OursInFront() && (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    if (down == ctrlHeld) return;
    ctrlHeld = down;
    if (s.active && s.injected) Cmd(ModeTab(), L"ctrl", down ? L"true" : L"false");
}
// The ~30 ms reading runs only while the mode is on and the window is in front (WM_ACTIVATEAPP / show: AnnotationWindowState).
// PERF-20: ~30 ms only while the pointer is over the page (where Ctrl changes what a click does); elsewhere every 200 ms,
// enough to pass on a release (a pointer move over the page reads Ctrl at once anyway: « mods »).
UINT ctrlPeriod = 0;
bool PointerOverPage() { POINT p{}; if (!GetCursorPos(&p)) return true; const RECT r = PageScreen(ModeTab()); return PtInRect(&r, p) != FALSE; }
void CtrlArm(UINT ms) { if (post && ms != ctrlPeriod) { SetTimer(post, CtrlTimer, ms, nullptr); ctrlPeriod = ms; } }
void CtrlWatch() {
    const bool on = s.active && OursInFront();
    if (post) { if (on) CtrlArm(PointerOverPage() ? 30 : 200); else { KillTimer(post, CtrlTimer); ctrlPeriod = 0; } }
    if (!on) CtrlPoll();   // released (or left behind): the page gets its selection back
}
// The accent the page script paints (its frame fill, edges, label, padding hatches, cursor dot): the native frame and
// the capture's fill removal use the same value. It is the window's SETTLED accent (Design::Accent::Settled: the profile
// colour stored, never a step of the 120 ms fade) given at the injection and replaced by SendAccent.
std::uint32_t AccentRgb() { return s.pageAccent; }
std::uint32_t SettledAccentRgb() { return AUI::Rgb24(NativeChrome::Design::Accent::Settled()); }
std::string AccentInts(std::uint32_t c) { return std::to_string((c >> 16) & 255) + "," + std::to_string((c >> 8) & 255) + "," + std::to_string(c & 255); }
// V3-B cursor size: 32 / 48 / 64 from the window's DPI and the Windows pointer size (CursorBaseSize, 32 by default).
unsigned PointerBaseSize() {
    DWORD v = 0, n = sizeof v, type = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Control Panel\\Cursors", L"CursorBaseSize", RRF_RT_REG_DWORD, &type, &v, &n) != ERROR_SUCCESS) return 32;
    return unsigned(v);
}
int CursorSize() { return AUI::Dither::Cursor::SizeFor(GetDpiForWindow(window), PointerBaseSize()); }
std::wstring Params(const std::shared_ptr<Tab>& t, const Start& st) {
    namespace SJ = StrictJson; SJ::Value p = SJ::Value::Obj();
    p.Set("nonce", SJ::Value::Str(s.nonce)); p.Set("navStamp", SJ::Value::Int(std::int64_t(t->navStamp)));
    SJ::Value styles = SJ::Value::Arr(); for (const auto& n : BA::AllowedStyleProperties()) styles.Push(SJ::Value::Str(n));
    SJ::Value attrs = SJ::Value::Arr(); for (const auto& n : BA::AllowedAttributes()) attrs.Push(SJ::Value::Str(n));
    p.Set("styles", std::move(styles)); p.Set("attrs", std::move(attrs)); p.Set("reduced", SJ::Value::Bool(Reduced())); s.pageReduced = Reduced();
    if (!EnvVar(L"BROWSER_ANNOTATIONS_QA_J3B_LATE").empty()) p.Set("earlyMoved", SJ::Value::Bool(false));   // QA only: anim J3b's behaviour before, to measure it
    p.Set("accent", SJ::Value::Str(AccentInts(s.pageAccent)));
    p.Set("xoLabel", SJ::Value::Str(AH::Utf8(TR(annotation_frame_label))));   // iframes case 2: « iframe · autre site » (the host's language)
    SJ::Value start = SJ::Value::Obj();
    start.Set("kind", SJ::Value::Str(st.kind == 1 ? "point" : st.kind == 2 ? "selection" : "none"));
    start.Set("x", SJ::Value::Int(st.at.x)); start.Set("y", SJ::Value::Int(st.at.y));
    start.Set("text", SJ::Value::Str(BA::CleanText(AH::Utf8(st.text), BA::MaxTextChars, true)));
    p.Set("start", std::move(start));
    SJ::Value cursor = SJ::Value::Obj();
    cursor.Set("svg", SJ::Value::Str(AUI::Dither::Cursor::Svg(s.pageAccent))); cursor.Set("size", SJ::Value::Int(CursorSize()));
    cursor.Set("hx", SJ::Value::Int(AUI::Dither::Cursor::hotX)); cursor.Set("hy", SJ::Value::Int(AUI::Dither::Cursor::hotY));
    cursor.Set("scale", SJ::Value::Num(GetDpiForWindow(window) / 96.0));   // the screen's scale (never the page zoom)
    p.Set("cursor", std::move(cursor));
    return AH::Wide(SJ::Serialize(p));
}
// The window's accent changed (src/profiles-integration.h: SetAccents, then each step of the 120 ms fade; once under
// reduced motion). Native surfaces repaint with the accent as presented (they follow the fade on its own timer, no
// clock here). The page of the mode gets the SETTLED accent, once per change: never a step of the fade (it would stay
// there), never while a capture is under way (the page's fill, the native frame and the fill removal must agree on
// one colour: it is sent at ShotDone), never to a page no longer on screen (a profile switch leaves it: the mode ends
// with it, and nothing of the other profile is sent to that page).
void SendAccent() {
    if (!s.active) return;
    const std::uint32_t target = SettledAccentRgb();
    if (target == s.pageAccent) { s.accentOwed = false; return; }
    auto t = ModeTab(); if (!t || t != Active()) return;
    if (shot.waiting || shot.inFlight) { s.accentOwed = true; return; }
    namespace SJ = StrictJson; SJ::Value a = SJ::Value::Obj();
    a.Set("accent", SJ::Value::Str(AccentInts(target))); a.Set("svg", SJ::Value::Str(AUI::Dither::Cursor::Svg(target)));
    s.pageAccent = target; s.accentOwed = false;
    Cmd(t, L"accent", AH::Wide(SJ::Serialize(a)));
    Log(L"ANNOTATE accent " + AH::Wide(AccentInts(target)) + L" sent to the page");
}
void AccentChanged() {
    if (!uiReady) return;
    banner.AccentChanged(); connect.AccentChanged();
    SendAccent();
}
void SendStart(const std::shared_ptr<Tab>& t, const Start& st) {
    if (st.kind == 1) Cmd(t, L"point", L"{\"x\":" + std::to_wstring(st.at.x) + L",\"y\":" + std::to_wstring(st.at.y) + L"}");
    else if (st.kind == 2) Cmd(t, L"selection", AH::Wide(StrictJson::Serialize(StrictJson::Value::Str(BA::CleanText(AH::Utf8(st.text), BA::MaxTextChars, true)))));
}

// ---------------------------------------------------------------- store watch
DWORD WINAPI WatchMain(LPVOID p) {
    auto* w = static_cast<Watch*>(p);
    CreateDirectoryW(w->root.c_str(), nullptr);   // the store root (its parent is the data folder)
    HANDLE dir = CreateFileW(w->root.c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
    if (dir == INVALID_HANDLE_VALUE) return 1;
    OVERLAPPED ov{}; ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    alignas(8) static thread_local BYTE buffer[16 * 1024];
    for (;;) {
        ResetEvent(ov.hEvent);
        if (!ReadDirectoryChangesW(dir, buffer, sizeof buffer, TRUE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE, nullptr, &ov, nullptr)) break;
        HANDLE waits[2] = {ov.hEvent, w->stop};
        const DWORD r = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
        if (r != WAIT_OBJECT_0) { CancelIoEx(dir, &ov); DWORD n = 0; GetOverlappedResult(dir, &ov, &n, TRUE); break; }
        DWORD n = 0; GetOverlappedResult(dir, &ov, &n, FALSE);
        if (WaitForSingleObject(w->stop, 120) == WAIT_OBJECT_0) break;   // coalesce a burst of writes
        if (!watchSignal.exchange(true)) PostMessageW(post, WatchChanged, 0, 0);
    }
    CloseHandle(ov.hEvent); CloseHandle(dir); return 0;
}
// Only while an agent's connection is followed: its first read of the store (readers\) changes its status line.
bool WatchWanted() { return uiReady && (connect.Visible() || OnboardingOpen() || pendingInstall); }
void SyncWatch() {
    if (WatchWanted()) {
        if (watch.thread || !EnsurePost()) return;
        watch.root = Store().Root(); watch.stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        watch.thread = CreateThread(nullptr, 0, WatchMain, &watch, 0, nullptr);
        if (!watch.thread) { CloseHandle(watch.stop); watch.stop = nullptr; return; }
        Log(L"ANNOTATE watching the store");
    } else if (watch.thread) {
        SetEvent(watch.stop); WaitForSingleObject(watch.thread, 2000);
        CloseHandle(watch.thread); CloseHandle(watch.stop); watch.thread = watch.stop = nullptr;
        Log(L"ANNOTATE store watch stopped");
    }
}

// ---------------------------------------------------------------- agents (connection)
// V3 (retours §1): a client only loads its MCP servers when it starts. Configured but not read since (never, or
// not since a connection made in this session) => « Redémarrez Claude pour l'activer », in the modal and the settings.
std::int64_t connectedAt[2] = {0, 0};
bool RestartNeeded(int app, const AC::Status& st) {
    return st.configured && !st.stalePath && (st.lastReadAt == 0 || (connectedAt[app] && st.lastReadAt < connectedAt[app]));
}
std::wstring RestartLine(int app) { return TRF(agent_restart_to_enable, app == 0 ? L"Claude" : L"Codex"); }
AUI::AppStatus StatusFor(int app, const AC::Status& st) {
    if (st.connected()) {
        if (st.stalePath || (st.removableDrive && st.configured)) return {AUI::ConnectState::Reconnect, L""};
        return {AUI::ConnectState::Connected, RestartNeeded(app, st) ? RestartLine(app) : L""};
    }
    return {AUI::ConnectState::Idle, L""};
}
// « Ton agent » (src/agent-status.h): the band's reminder is the CHAT's — no chat agent ready (once both are detected) and
// the chat panel closed (AnnotationSettings::BandReminder); its click opens « Ton agent ». The « Connecter un agent »
// window (MCP, external apps) never opens by itself: only from Réglages › Agents › « Connecter un agent externe » (and the
// tutorial's « Autre app ou réglage manuel »), always on a click.
AnnotationSettings::ChatAgents ChatAgentsNow() { return AnnotationSettings::FromStatuses(AgentStatus::Get(AgentStatus::Agent::Claude), AgentStatus::Get(AgentStatus::Agent::Codex)); }
bool ReminderWanted() { return AnnotationSettings::BandReminder(ChatAgentsNow(), Chat::Open()); }
void SyncReminder() { if (s.active && banner.Visible() && !connect.Visible() && !OnboardingOpen()) banner.SetReminder(ReminderWanted()); }
void ApplyAgents() {
    SyncReminder();   // (the tutorial's A6 / A7 follow the agents' one status by themselves: no MCP rows to update)
    if (connect.Visible()) {
        if (!connectBusy[0] && !(pendingInstall && !agents.claude.connected())) connect.SetStatus(AUI::AgentKind::Claude, StatusFor(0, agents.claude));
        if (!connectBusy[1]) connect.SetStatus(AUI::AgentKind::Codex, StatusFor(1, agents.codex));
        connect.SetRemovable(agents.removable);
    }
    if (pendingInstall && agents.claude.connected()) { pendingInstall = false; Log(L"ANNOTATE Claude extension installed or read the store"); SyncWatch(); }
}
void RefreshAgents(std::function<void()> then = nullptr) {
    if (then) agentsThen.push_back(std::move(then));
    if (agentsBusy) return;
    agentsBusy = true;
    auto out = std::make_shared<Agents>(); const auto target = ConnectTarget();
    Run([out, target] {
            const auto env = ConnectEnv(); const auto readers = Store().ListReaders();
            out->claude = AC::ClientStatus(env, AC::Client::Claude, target, readers);
            out->codex = AC::ClientStatus(env, AC::Client::Codex, target, readers);
            if (AC::IsOnRemovableDrive(env, target.bridgeExe) || AC::IsOnRemovableDrive(env, target.storeRoot)) out->removable = target.bridgeExe.substr(0, 2);
            const auto d = AC::Detect(env); out->claudeFolder = d.claude; out->codexFolder = d.codex;
            out->known = true;
        },
        [out] {
            agentsBusy = false; agents = *out; ApplyAgents();
            auto then = std::move(agentsThen); agentsThen.clear();
            for (auto& f : then) if (f) f();
        });
}
void OpenConnect(bool launch, bool manual = false) {
    EnsureUi();
    if (connect.Visible()) return;
    AUI::ConnectSetup setup; const auto target = ConnectTarget();
    setup.launch = launch; setup.manual = manual; setup.command = target.bridgeExe; setup.args = {L"--store", target.storeRoot}; setup.serverName = AH::Wide(target.serverName);
    setup.removableDrive = agents.removable; setup.claude = StatusFor(0, agents.claude); setup.codex = StatusFor(1, agents.codex); setup.disconnectable = true;
    if (pendingInstall && !agents.claude.connected()) setup.claude = {AUI::ConnectState::Working, TR(connect_click_install_claude)};
    if (GetFileAttributesW(setup.command.c_str()) == INVALID_FILE_ATTRIBUTES) Log(L"ANNOTATE bridge not found: " + setup.command);
    connectLaunch = launch;
    if (connect.Show(setup, ClientScreen(), Reduced(), launch ? 80 : 0)) { if (s.active) banner.SetReminder(false, true); SyncWatch(); RefreshAgents(); Log(std::wstring(L"ANNOTATE connect modal opened (") + (launch ? L"launch" : L"on demand") + (ConnectRedirected() ? L", writes redirected to BROWSER_ANNOTATIONS_CONNECT_ROOT)" : L")")); }
}
AUI::AppStatus ConnectOutcome(AUI::AgentKind a, const AC::Report& r) {
    const std::wstring msg = AH::Wide(r.message);
    switch (r.result) {
    case AC::Result::Connected: return {AUI::ConnectState::Connected, RestartLine(a == AUI::AgentKind::Codex ? 1 : 0)};
    case AC::Result::AlreadyConnected: { const auto& st = a == AUI::AgentKind::Codex ? agents.codex : agents.claude; const int i = a == AUI::AgentKind::Codex ? 1 : 0;
        return {AUI::ConnectState::Connected, RestartNeeded(i, st) ? RestartLine(i) : L""}; }
    case AC::Result::PendingInstall: return {AUI::ConnectState::Working, TR(connect_click_install_claude)};
    default: return {AUI::ConnectState::Failed, msg.empty() ? std::wstring(TR(connect_impossible_cap)) : msg};
    }
}
void ConnectApp(AUI::AgentKind a, bool on, std::function<void(const AC::Report&)> then = nullptr) {
    const int i = a == AUI::AgentKind::Claude ? 0 : 1;
    if (a == AUI::AgentKind::Other || connectBusy[i]) { if (then) { AC::Report r; r.result = AC::Result::Failed; r.message = I18n::U8(I18n::Id::connect_already_running); then(r); } return; }
    connectBusy[i] = true; Store();
    if (on && connect.Visible()) connect.SetStatus(a, {AUI::ConnectState::Working, TRF(connect_connecting_to, a == AUI::AgentKind::Claude ? L"Claude" : L"Codex")});
    auto report = std::make_shared<AC::Report>(); const auto target = ConnectTarget(); const std::wstring work = DataRoot() + L"\\annotations-connect";
    Run([a, on, report, target, work] {
            const auto env = ConnectEnv();
            if (on) { CreateDirectoryW(work.c_str(), nullptr); *report = a == AUI::AgentKind::Claude ? AC::ConnectClaude(env, target, work) : AC::ConnectCodex(env, target); }
            else *report = a == AUI::AgentKind::Claude ? AC::DisconnectClaude(env, target) : AC::DisconnectCodex(env, target);
        },
        [a, on, i, report, then] {
            connectBusy[i] = false;
            // i18n-exempt-begin: log line (English diagnostics)
            Log(std::wstring(L"ANNOTATE ") + (on ? L"connect " : L"disconnect ") + (a == AUI::AgentKind::Claude ? L"claude: " : L"codex: ") + AH::Wide(AC::ResultName(report->result)) +
                L" — " + AH::Wide(report->message) + (report->file.empty() ? L"" : L" [" + report->file + L"]") + (report->backup.empty() ? L"" : L" backup " + report->backup) + (report->usedCli ? L" (codex CLI)" : L""));
            // i18n-exempt-end
            if (on) {
                if (report->result == AC::Result::Connected) connectedAt[i] = BA::SystemNow();
                const auto st = ConnectOutcome(a, *report);
                if (a == AUI::AgentKind::Claude) pendingInstall = report->result == AC::Result::PendingInstall;
                if (connect.Visible()) connect.SetStatus(a, st);
            } else if (connect.Visible()) {
                if (report->result == AC::Result::Disconnected || report->result == AC::Result::NotConnected) connect.SetStatus(a, {AUI::ConnectState::Idle, L""});
                else connect.SetStatus(a, {AUI::ConnectState::Connected, AH::Wide(report->message)});
                Announce(report->ok() ? TRF(settings_announce_disconnected, AUI::AppLong(a)) : AH::Wide(report->message));
            }
            SyncWatch(); RefreshAgents();
            if (then) then(*report);
        });
}

// ---------------------------------------------------------------- selection, capture
void Exit(const wchar_t* why);
void Resume(bool focusPage = true) {   // focusPage false: Mode Commentaire, the keyboard goes to the bubble (no 13-21 ms MoveFocus)
    auto t = ModeTab(); if (!t) return;
    s.frozen = false; s.captureWanted = false; s.pageSeq = -1; ++serials; s.serial = serials;
    // A shot still owed to the page's frame (the chat took the element within ~60 ms of the click): the page resumes
    // once the engine has rendered it, never before (resuming would show the page's own edges in the shot).
    if (shot.waiting || shot.inFlight || shot.retakeWait) resumeOwed = true; else Cmd(t, L"resume");
    if (focusPage && t->controller.p) t->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
}
void OnCaptured(std::uint64_t serial, const AnnotationCapture::Result& r, double selectedAt, double lag, const std::wstring& timing = L"") {
    const double ms = NowMs() - selectedAt;
    if (r.ok) Log(L"ANNOTATE capture " + std::to_wstring(r.width) + L"x" + std::to_wstring(r.height) + L" " + std::to_wstring(r.png.size()) + L" bytes (" + AH::Wide(r.path) +
                  // i18n-exempt-next: log continuation
                  L") ready " + Ms(ms) + L" ms after the selection message" + (lag >= 0 ? L" (+" + Ms(lag) + L" ms click->host)" : L"") + (timing.empty() ? L"" : L" [" + timing + L"]") + L" utc-ms=" + std::to_wstring(UtcMs()));
    else Log(L"ANNOTATE capture unavailable (" + AH::Wide(r.path) + L"): " + AH::Wide(r.why));
    // The element was aimed for the chat: its image joins the chip or the bubble's element. Anything else (the mode
    // ended, another selection since) is dropped.
    if (!Chat::OnCaptured(serial, r)) Log(L"ANNOTATE capture dropped: no element of the chat waits for it");
}
void CaptureFailed(std::uint64_t serial, const char* why) { AnnotationCapture::Result r; r.path = "plan"; r.why = why; OnCaptured(serial, r, shot.serial == serial ? shot.selectedAt : s.selectedAt, -1); }
// The engine has rendered the shot (or gave up): the page's edges come back, and it answers « shown » two frames
// later (then the native copy goes: OnShown). A resume the user asked for meanwhile is sent now.
void ShotDone(const std::shared_ptr<Tab>& t, std::uint64_t serial) {
    if (shot.serial == serial) { shot.waiting = shot.inFlight = false; }
    if (!t) { frame.Hide(); return; }
    if (frame.Visible() && frameSerial == serial) {
        Cmd(t, L"show", std::to_wstring(serial));
        if (EnsurePost()) SetTimer(post, FrameTimer, 1000, nullptr);   // a page that never answers « shown »
    } else Cmd(t, L"show");
    if (shot.serial == serial && post) { KillTimer(post, RetakeBound); shot.bound = false; }   // anim J3b: the shot is over
    if (resumeOwed && !shot.waiting && !shot.inFlight) { resumeOwed = false; if (s.active && !s.frozen) { Cmd(t, L"resume"); Log(L"ANNOTATE j3b resume sent (owed) utc=" + std::to_wstring(UtcMs())); } }
    if (s.accentOwed && !shot.waiting && !shot.inFlight) SendAccent();   // a colour change during the capture
}
// Anim J3b (the lead's decisions: end the copy at the first scroll; retake a spoilt shot once): the page scrolled or reflowed
// while the native copy stood in for its frame; its live frame is painted again (two page frames ago): the copy goes now. A
// shot not taken yet could contain that live frame: it is spoilt — its result is dropped and it is taken again once the
// page has settled (the page's « select » flagged « retake »: fresh geometry, the same seq), the usual way (native copy,
// « handoff »: no blink). A second spoilt shot, or an element out of the viewport by then: the existing failure path
// (CaptureFailed, « capture unavailable »). A shot already taken stays valid.
void StartShot(const std::shared_ptr<Tab>& t);
// Anim J3b, measured: the scroll usually starts BEFORE the handoff (the page then says « moved », early, and answers the
// handoff with « moved » too): the shot not requested yet is spoilt at once (no capture, no « hidden » awaited) and waits
// for the retake; one in flight is spoilt when its result comes back (SpoiltShot). The copy goes now, in every case.
void StartRetake(const std::shared_ptr<Tab>& t);
// Anim J3b, the bound (the lead's review of 683e2623): an element that never stops moving (a ticker, a layout animating for
// ever, a page that keeps growing) never lets the page settle, so the retake never came — no picture, and after the bubble
// closed the page stayed frozen (resumeOwed never paid). Now the first spoilt shot arms a 1 s bound on the host (a silent
// page cannot hold it): if no retake has started by then, the shot is taken WITHOUT the native copy — the page hides its
// frame (« hide »), answers « hidden » with the element's place now, the capture crops there, « show » — nothing can be left
// at an old place, and moves no longer spoil it. Element gone or out of the viewport: CaptureFailed. Every path: ShotDone.
void ForceShot(const std::shared_ptr<Tab>& t, const wchar_t* why) {
    if (post) KillTimer(post, RetakeBound);
    shot.bound = false; shot.retakeWait = shot.retakeReady = shot.invalid = shot.awaitStill = shot.forceOnReturn = false; shot.deferred = false;
    frame.DropPrepared(); if (frame.Visible()) { if (post) KillTimer(post, FrameTimer); frame.Hide(); }
    if (!t) { ShotDone(t, shot.serial); CaptureFailed(shot.serial, "no page"); return; }
    shot.forced = true; shot.waiting = true; shot.sel.mark.present = false;   // no copy, no fill in the page to remove
    shot.pageSeq = std::int64_t(shot.serial) + (std::int64_t(1) << 41); if (s.serial == shot.serial) s.pageSeq = shot.pageSeq;
    Cmd(t, L"hide", std::to_wstring(shot.pageSeq));
    if (EnsurePost()) SetTimer(post, HideTimer, 800, nullptr);   // a page that never answers: captured anyway (as before)
    Log(std::wstring(L"ANNOTATE j3b forced shot (no native copy): ") + why + L" utc=" + std::to_wstring(UtcMs()));
}
void ArmBound() { if (!shot.bound && EnsurePost()) { shot.bound = true; SetTimer(post, RetakeBound, 1000, nullptr); } }
void OnBound() {
    if (post) KillTimer(post, RetakeBound);
    shot.bound = false;
    if (!s.active || shot.forced || !(shot.retakeWait || shot.invalid)) return;
    if (shot.inFlight) { shot.forceOnReturn = true; return; }   // the spoilt capture comes back first (SpoiltShot)
    // i18n-exempt-next: log reason of the forced shot (English diagnostics)
    ForceShot(ModeTab(), L"no retake within 1 s of the first move (the page never settled)");
}
void OnMoved(const AH::Envelope& e) {
    const long long got = UtcMs();
    if (e.serial != shot.sel.seq || shot.serial == 0 || shot.forced) return;   // the forced shot: moves no longer spoil it
    const bool notRequested = shot.waiting && !shot.inFlight, spoilt = shot.waiting || shot.inFlight;
    if (spoilt) shot.invalid = true;
    if (notRequested) { shot.waiting = false; shot.awaitStill = false; shot.retakeWait = true; if (post) KillTimer(post, HideTimer); }
    const bool was = frame.Visible();
    if (was) { if (post) KillTimer(post, FrameTimer); frame.Hide(); }
    Log(std::wstring(L"ANNOTATE j3b moved") + (e.gone ? L" early" : L"") + L" seq=" + std::to_wstring(e.serial) + L" page-move=" + std::to_wstring((long long)e.at) +
        L" page-post=" + std::to_wstring((long long)e.x) + L" host-got=" + std::to_wstring(got) + L" copy-hidden=" + (was ? std::to_wstring(UtcMs()) : std::wstring(L"none")) +
        (spoilt ? L"; the shot will be taken again once the page settles" : L"; the shot was already taken"));
    if (spoilt) ArmBound();
    if (notRequested && shot.retakeReady) { if (auto t = ModeTab()) StartRetake(t); }
}
void StartRetake(const std::shared_ptr<Tab>& t) {
    shot.retakeReady = false; shot.retakeWait = false;
    const AH::Selection& r = shot.retakeSel;
    if (!AH::PlanClip(r.target.rect, r.target.viewport).ok || !r.mark.present) {
        const char* why = "the element left the viewport during the shot";
        Log(std::wstring(L"ANNOTATE shot not retaken: ") + AH::Wide(why));
        if (post) KillTimer(post, RetakeBound); shot.bound = false;
        ShotDone(t, shot.serial); CaptureFailed(shot.serial, why); return;
    }
    // i18n-exempt-next: log reason of the forced shot (English diagnostics)
    if (shot.retakes >= 1) { ForceShot(t, L"the page moved during the retake too"); return; }   // twice: without the copy, not failed
    if (post) KillTimer(post, RetakeBound); shot.bound = false;
    ++shot.retakes; shot.invalid = false; shot.awaitStill = false;   // the page has settled: no « still » to wait for
    shot.sel.mark = r.mark; shot.sel.target.rect = r.target.rect; shot.sel.target.viewport = r.target.viewport;
    shot.waiting = true; shot.deferred = false;
    Log(L"ANNOTATE shot retaken after the page settled");
    StartShot(t);
    if (EnsurePost()) SetTimer(post, HideTimer, 800, nullptr);
}
// The result of a spoilt shot: dropped; the shot waits for the page's retake (started now if it already came).
bool SpoiltShot(const std::shared_ptr<Tab>& tab, std::uint64_t serial) {
    if (shot.serial != serial || !shot.invalid) return false;
    shot.inFlight = false; shot.waiting = false; shot.retakeWait = true;
    // i18n-exempt-next: log reason of the forced shot (English diagnostics)
    if (shot.forceOnReturn) { ForceShot(tab, L"no retake within 1 s of the first move (the page never settled)"); return true; }
    if (shot.retakeReady && tab) StartRetake(tab);
    return true;
}
void OnRetake(const std::shared_ptr<Tab>& t, const AH::Selection& sel) {
    if (sel.seq != shot.sel.seq || !shot.invalid) return;   // nothing spoilt (a shot already taken stays valid), or stale (choice B: a shot spoilt before its copy has no pageSeq yet)
    shot.retakeSel = sel; shot.retakeReady = true;
    if (shot.retakeWait) StartRetake(t);   // else: when the spoilt shot's result comes back
}
void OnShown(std::int64_t serial) {
    if (!frame.Visible() || std::uint64_t(serial) != frameSerial) return;
    if (EnsurePost()) SetTimer(post, FrameTimer, 34, nullptr);   // two page frames + one compositor frame of margin
}
// Fallback: CapturePreview of the viewport, cropped on the thread pool.
void Preview(const std::shared_ptr<Tab>& t, std::uint64_t serial, AH::Selection sel, double selectedAt, double lag) {
    IStream* stream = nullptr;
    if (!t || !t->view.p || FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream))) { ShotDone(t, serial); CaptureFailed(serial, "stream"); return; }
    const auto rect = sel.target.rect; const double vw = sel.target.viewport.width, vh = sel.target.viewport.height;
    std::weak_ptr<Tab> weak = t;
    auto cb = Callback<ICoreWebView2CapturePreviewCompletedHandler, HRESULT>([weak, stream, serial, rect, vw, vh, selectedAt, lag](HRESULT hr) -> HRESULT {
        std::string bytes;
        if (SUCCEEDED(hr)) { HGLOBAL mem = nullptr; STATSTG st{}; if (SUCCEEDED(GetHGlobalFromStream(stream, &mem)) && SUCCEEDED(stream->Stat(&st, STATFLAG_NONAME))) { if (const void* d = GlobalLock(mem)) { bytes.assign(static_cast<const char*>(d), size_t(st.cbSize.QuadPart)); GlobalUnlock(mem); } } }
        stream->Release();
        if (SpoiltShot(weak.lock(), serial)) return S_OK;   // anim J3b (the stream is released above)
        ShotDone(weak.lock(), serial);   // the frame comes back right after the shot
        if (bytes.empty()) { AnnotationCapture::Result r; r.path = "preview"; r.why = "CapturePreview"; OnCaptured(serial, r, selectedAt, lag); return S_OK; }
        auto result = std::make_shared<AnnotationCapture::Result>(); auto input = std::make_shared<std::string>(std::move(bytes));
        Run([result, input, rect, vw, vh] { *result = AnnotationCapture::Process(*input, rect, vw, vh); },
            [result, serial, selectedAt, lag] { OnCaptured(serial, *result, selectedAt, lag); });
        return S_OK; });
    const HRESULT hr = t->view->CapturePreview(COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG, stream, cb); cb->Release();
    if (FAILED(hr)) { stream->Release(); ShotDone(t, serial); CaptureFailed(serial, "CapturePreview refused"); }
}
// The engine's shot of the whole viewport (Page.captureScreenshot WITHOUT a clip: a clipped shot made the engine
// re-render the view on screen for the clip, the page's text vanished for ~4 frames at every click — V3 retours §3,
// measured), cropped / cleaned / encoded on the thread pool (AnnotationCapture::ProcessViewport); any failure => Preview.
void Capture(const std::shared_ptr<Tab>& t, std::uint64_t serial) {
    if (!t || !t->view.p) { ShotDone(t, serial); CaptureFailed(serial, "no page"); return; }
    shot.waiting = false; shot.inFlight = true;
    const AH::Selection sel = shot.sel; const double selectedAt = shot.selectedAt, lag = shot.lag, engineAt = NowMs(), handoff = shot.handoffAt, frameMs = shot.frameMs;
    const auto plan = AH::PlanClip(sel.target.rect, sel.target.viewport);
    if (!plan.ok) { ShotDone(t, serial); CaptureFailed(serial, "outside the viewport"); return; }
    const std::uint32_t accent = AccentRgb(); const double viewW = sel.target.viewport.width;
    std::weak_ptr<Tab> weak = t;
    auto cb = Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler, HRESULT, LPCWSTR>([weak, serial, sel, plan, viewW, selectedAt, lag, engineAt, accent, handoff, frameMs](HRESULT hr, LPCWSTR json) -> HRESULT {
        auto tab = weak.lock(); const double engineDone = NowMs();
        if (FAILED(hr) || !json || !*json) { Log(L"ANNOTATE Page.captureScreenshot failed: falling back to CapturePreview"); if (tab) Preview(tab, serial, sel, selectedAt, lag); else { ShotDone(tab, serial); CaptureFailed(serial, "tab closed"); } return S_OK; }
        if (SpoiltShot(tab, serial)) return S_OK;   // anim J3b: the live frame may be in it: taken again
        ShotDone(tab, serial);
        auto wide = std::make_shared<std::wstring>(json); auto result = std::make_shared<AnnotationCapture::Result>(); auto work = std::make_shared<double>(0);
        auto mark = std::make_shared<AH::Mark>(sel.mark);
        static const std::wstring rawDir = EnvVar(L"BROWSER_ANNOTATIONS_QA_RAW_DIR");
        Run([wide, result, plan, viewW, work, mark, accent, serial] {
                const double w0 = NowMs(); struct Done { double w0; std::shared_ptr<double> out; ~Done() { *out = NowMs() - w0; } } done{w0, work};
                std::string png;
                if (!AH::ScreenshotData(AH::Utf8(*wide), png)) { result->path = "cdp"; result->why = "no image in the reply"; return; }
                wide->clear(); wide->shrink_to_fit();
                if (!rawDir.empty()) {   // QA only (BROWSER_ANNOTATIONS_QA_RAW_DIR): the engine's image before crop and fill removal
                    HANDLE f = CreateFileW((rawDir + L"\raw-" + std::to_wstring(serial) + L".png").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                    if (f != INVALID_HANDLE_VALUE) { DWORD n = 0; WriteFile(f, png.data(), DWORD(png.size()), &n, nullptr); CloseHandle(f); }
                }
                *result = AnnotationCapture::ProcessViewport(png, plan, viewW, mark.get(), accent);
            },
            [result, serial, selectedAt, lag, engineAt, engineDone, work, handoff, frameMs, mark] {
                // i18n-exempt-begin: timing log text
                OnCaptured(serial, *result, selectedAt, lag, L"viewport crop " + std::to_wstring(result->cropX) + L"," + std::to_wstring(result->cropY) + L" " + std::to_wstring(result->cropW) + L"x" + std::to_wstring(result->cropH) +
                                                             L"; native frame " + Ms(frameMs) + L" ms, page handoff " + Ms(engineAt - handoff) + L" ms, engine asked after " + Ms(engineAt - selectedAt) +
                                                             L" ms, engine " + Ms(engineDone - engineAt) + L" ms, decode/crop/fill/encode " + Ms(*work) + L" ms" + (mark->present ? L" (fill removed)" : L"") +
            // i18n-exempt-end
                                                             L" => image in memory " + Ms(engineDone + *work - selectedAt) + L" ms after the selection; UI hand-off " + Ms(NowMs() - engineDone - *work) + L" ms");   // i18n-exempt: timing log text
            });
        return S_OK; });
    const HRESULT hr = t->view->CallDevToolsProtocolMethod(L"Page.captureScreenshot", AH::Wide(AH::ViewportShotParams()).c_str(), cb); cb->Release();
    if (FAILED(hr)) { Log(L"ANNOTATE Page.captureScreenshot refused: falling back to CapturePreview"); Preview(t, serial, sel, selectedAt, lag); }
}
void OnHidden(const std::shared_ptr<Tab>& t, const AH::Envelope& e) {
    const std::int64_t serial = e.serial;
    if (!shot.waiting || serial != shot.pageSeq) return;
    if (shot.forced && e.w > 0 && e.h > 0) {   // anim J3b bound: crop where the element is now
        shot.sel.target.rect.x = e.x; shot.sel.target.rect.y = e.y; shot.sel.target.rect.width = e.w; shot.sel.target.rect.height = e.h;
        shot.sel.target.viewport.width = e.vw; shot.sel.target.viewport.height = e.vh;
    }
    Log(L"ANNOTATE j3b hidden seq=" + std::to_wstring(serial) + L" host-got=" + std::to_wstring(UtcMs()));
    shot.hiddenAt = NowMs();
    if (post) KillTimer(post, HideTimer);
    s.captureWanted = false; Capture(t, shot.serial);
}
// The page frame's native copy (src/annotation-frame.h), on screen when this returns true.
bool ShowFrame(const std::shared_ptr<Tab>& t, const AH::Selection& sel) {
    if (!sel.mark.present) return false;
    static const bool control = !EnvVar(L"BROWSER_ANNOTATIONS_QA_NO_NATIVE_FRAME").empty();   // QA negative control only: the V2 path (visible hide)
    if (control) return false;
    AUI::FrameMark m; m.page = PageClient(t); m.dpr = sel.target.viewport.devicePixelRatio; m.accent = AccentRgb();
    m.x = sel.mark.x; m.y = sel.mark.y; m.w = sel.mark.w; m.h = sel.mark.h; m.lx = sel.mark.lx; m.ly = sel.mark.ly; m.lw = sel.mark.lw; m.lh = sel.mark.lh; m.text = AH::Wide(sel.mark.text);
    m.rx = sel.mark.rx; m.ry = sel.mark.ry; m.rw = sel.mark.rw; m.rh = sel.mark.rh; m.rtext = AH::Wide(sel.mark.rtext);   // R14
    // V3-B: the spacing inspector (padding ring, gaps, value labels, the viewport of the hatches' phase)
    m.hasPad = sel.mark.hasPad; std::copy(sel.mark.pad, sel.mark.pad + 8, m.pad); m.radius = sel.mark.radius; m.innerRadius = sel.mark.innerRadius; m.vw = sel.mark.vw; m.vh = sel.mark.vh;
    for (const auto& b : sel.mark.bands) m.gaps.push_back({b.x, b.y, b.w, b.h});
    for (const auto& b : sel.mark.keep) m.keep.push_back({b.x, b.y, b.w, b.h});   // anim J3: margin bands and their labels
    for (const auto& l : sel.mark.labels) m.labels.push_back({l.kind, l.x, l.y, l.w, l.h, AH::Wide(l.text)});
    if (sel.mark.HasSpace()) {   // QA evidence: what the native copy draws for the inspector
        std::wstring labels; for (const auto& l : m.labels) labels += (labels.empty() ? L"" : L",") + std::wstring(l.kind ? L"g" : L"p") + l.text;
        Log(L"ANNOTATE inspector at the selection: padding ring " + std::wstring(m.hasPad ? L"yes" : L"no") + L", " + std::to_wstring(m.gaps.size()) + L" gap rectangles, labels " + labels + L"; style " + AH::StyleSummary(sel.target));
    }
    if (post) KillTimer(post, FrameTimer);
    return frame.Prepare(m);   // anim J3b: put up by PresentShot, on the next turn of the message loop
}
// The shot's start: the native copy of the frame on screen, then the page hides its own (« handoff ») — or, without the
// native layer, the page hides its whole frame (V2). Called at once, or right after OnSelect (Mode Commentaire).
void PresentShot(std::uint64_t serial);
void StartShot(const std::shared_ptr<Tab>& t) {
    if (!t || !shot.waiting || shot.awaitStill) return;   // choice B: OnStill starts it
    const auto& sel = shot.sel;
    shot.copyStart = UtcMs();
    const double f0 = NowMs();
    // anim J3b: the screen's pixels now; the copy goes up (and the handoff out) on the next turn of the message loop, after
    // a « moved » the page already sent: then a spoilt shot puts nothing up
    if (ShowFrame(t, sel) && EnsurePost() && PostMessageW(post, ShotPresent, WPARAM(shot.serial), 0)) { shot.frameMs = NowMs() - f0; return; }
    frame.DropPrepared();
    PresentShot(shot.serial);
}
void PresentShot(std::uint64_t serial) {
    auto t = ModeTab();
    if (!t || !s.active || shot.serial != serial || !shot.waiting || shot.invalid) {
        frame.DropPrepared(); Log(L"ANNOTATE j3b copy not put up (the page moved first) seq=" + std::to_wstring(shot.sel.seq) + L" utc=" + std::to_wstring(UtcMs())); return;
    }
    const auto& sel = shot.sel;
    const long long u0 = shot.copyStart;
    const bool native = frame.PresentPrepared(); shot.handoffAt = NowMs();
    if (native) { frameSerial = shot.serial; shot.pageSeq = sel.seq; Cmd(t, L"handoff", std::to_wstring(sel.seq)); }
    else { shot.pageSeq = std::int64_t(shot.serial) + (std::int64_t(1) << 41); Cmd(t, L"hide", std::to_wstring(shot.pageSeq)); Log(L"ANNOTATE native frame unavailable: the page hides its frame for the shot"); }
    Log(L"ANNOTATE j3b copy seq=" + std::to_wstring(sel.seq) + L" start=" + std::to_wstring(u0) + L" up+handoff-sent=" + std::to_wstring(UtcMs()) + (native ? L"" : L" (no native copy)"));
    if (s.serial == shot.serial) s.pageSeq = shot.pageSeq;
}
// Anim J3b, choice B: the page has been still for 120 ms after the selection: the copy may go up now (never over a moving page).
void OnStill(std::int64_t serial) {
    if (!shot.awaitStill || serial != shot.sel.seq) return;
    shot.awaitStill = false;
    Log(L"ANNOTATE j3b still seq=" + std::to_wstring(serial) + L" host-got=" + std::to_wstring(UtcMs()));
    if (shot.waiting && !shot.deferred) StartShot(ModeTab());   // deferred (Mode Commentaire): its ShotStart starts it
}
void OnSelect(const std::shared_ptr<Tab>& t, AH::Selection sel, double lag) {
    if (s.paused) return;   // V1.4: the selection is off (the page script sends none then)
    Log(L"ANNOTATE j3b select seq=" + std::to_wstring(sel.seq) + L" host-got=" + std::to_wstring(UtcMs()));
    ++serials; s.serial = serials; s.frozen = true; s.sel = sel; s.pageSeq = sel.seq;
    s.selectedAt = NowMs(); s.clickLagMs = lag;
    BA::Annotation a;
    a.source.channel = SourceChannel;
#ifdef BROWSER_VERSION_TEXT
    a.source.version = BROWSER_VERSION_TEXT;
#endif
    a.source.storeTag = AH::StoreTag(DataRoot()); a.source.tabSerial = t->serial; a.source.navStamp = std::int64_t(s.navStamp);
    a.source.url = AH::Utf8(t->uri); a.source.title = AH::Utf8(t->title); a.source.frameKind = sel.frameKind;
    a.target = sel.target; a.target.viewport.zoom = s.zoom;
    BA::Sanitize(a); s.pending = a;
    // R18 (< 100 ms from the click to the bubble): in Mode Commentaire the bubble opens FIRST; the shot (taken from the
    // page itself: the bubble is not in it) and its native frame follow.
    const bool offScreen = !AH::PlanClip(sel.target.rect, sel.target.viewport).ok;   // nothing of it is on screen: no image
    const bool commentFirst = Chat::CommentFirst(t) && Chat::TakeSelection(t, s.serial, offScreen);
    // « Panneau » already holds its 10 elements (lot R, validated 2026-11-24): this click adds nothing — no native frame,
    // no shot, no chip; the chat says why (its strip, 4 s). The picker goes on, the keyboard stays where it is.
    if (!commentFirst && Chat::ComposerFull()) {
        Chat::TakeSelection(t, s.serial, offScreen);   // refused there: it shows the strip
        Log(L"ANNOTATE selection not taken by the chat (10 elements already): nothing opens");
        Resume(false); return;
    }
    // V3 (retours §2): nothing changes on screen. The native layer draws the page frame's edges and label at the same
    // pixels and waits for the compositor; then the page hides its own (« handoff ») and answers « hidden » in the
    // same task; the shot requested then is rendered without them (a style change made in the task before is absent
    // from the next capture: 10/10 in V2 QA). Without the native layer (no geometry, no window): the V2 path, the page hides
    // its whole frame and answers two frames later (visible). The timer catches a page that never answers.
    if (offScreen) {
        s.captureWanted = false;
        Log(L"ANNOTATE capture unavailable (plan): outside the viewport");
    } else {
        shot = ShotJob{}; shot.serial = s.serial; shot.sel = sel; shot.selectedAt = s.selectedAt; shot.lag = lag; shot.waiting = true; s.captureWanted = true;
        shot.awaitStill = sel.mark.present;   // choice B: the native copy only once the page is still (the page says so)
        // Mode Commentaire (H1's opening time): the bubble is already open; the native frame (screen copy + a wait for the
        // compositor, ~20 ms) and the shot start right after this message, so the UI thread goes back to the bubble now.
        // The page's commands keep their order (the chat's « follow » was sent above, the « handoff » comes after).
        if (commentFirst && EnsurePost() && PostMessageW(post, ShotStart, WPARAM(shot.serial), 0)) shot.deferred = true;
        else StartShot(t);
        if (EnsurePost()) SetTimer(post, HideTimer, 800, nullptr);
    }
    // The element is the chat's: a bubble on it (« Commentaire », opened above) or a chip in the composer (« Panneau »,
    // the panel opening if it is closed). The picker goes on. Not taken (10 elements already in the composer, the
    // panel could not open): nothing opens — the old note panel is gone (lot R) — nothing moves, the keyboard stays
    // where it is (the composer), and the reason is in the log.
    const bool taken = commentFirst || Chat::TakeSelection(t, s.serial, offScreen);
    if (!taken) Log(L"ANNOTATE selection not taken by the chat: nothing opens");
    Resume(taken && !commentFirst);
}
// #125: what a private window stores (lot R: an element sent in the chat) is listed in its ledger BEFORE it is written
// (same site folder as Store::WriteAnnotation).
bool RecordPrivate(const BA::Annotation& a) {
    if (!privateLedger.Opened() && !privateLedger.Open(PrivateDir())) return false;
    const std::string siteKey = BA::SiteKey(BA::SiteOrigin(a.site.empty() ? BA::RedactUrl(a.source.url) : a.site));
    return privateLedger.Add(siteKey, a.id);
}
// ---------------------------------------------------------------- lifecycle
// #125 (variant A, src/annotation-onboarding.h): the first time the mode is turned on, its onboarding opens in the place of
// « Connecter un agent », the mode on behind it. A3 connects through ConnectApp (the same code as the modal); « Autre app
// ou réglage manuel » leaves it for the modal with the manual setup unfolded. Finished or skipped (« Plus tard », the close
// button, Échap), it never comes back (setting annotation-onboarded); « --annotation-onboarding » shows it every time (QA).
bool OnboardingForced() { static const bool forced = Onboarding::HasSwitch(GetCommandLineW(), AnnotationOnboarding::Switch); return forced; }
void OnboardingClosed(AnnotationOnboarding::Ending end, bool manual) {
    namespace AO = AnnotationOnboarding;
    if (end != AO::Ending::None) Prefs::SetOnboarded(settings);
    if (end == AO::Ending::Skipped && !manual) laterThisSession = true;   // « Plus tard »: no « Connecter un agent » modal in this session either
    Log(std::wstring(L"ANNOTATE onboarding ") + (end == AO::Ending::Finished ? L"finished" : manual ? L"left for the manual setup" : L"skipped") + L" (" + (agents.claude.connected() ? L"Claude" : L"") +
        (agents.codex.connected() ? L" Codex" : L"") + (agents.any() ? L" connected)" : L"no agent connected)") + (Prefs::HasOnboarded<BrowserSettings::State>::value ? L"" : L", not persisted: no setting key"));
    if (manual && s.active) { OpenConnect(false, true); return; }
    if (s.active) { banner.SetReminder(ReminderWanted()); FocusPage(); }
    SyncWatch();
}
// #125 v2: the tutorial's colour is the profile's, like the mode's; « Personnel » (no colour) takes the mode's blue
// #3E67FF (Val), its gradient turned to that hue.
void TintTutorial(NativeChrome::AnnotationOnboardingUI::Options& o) {
    const auto* p = CurrentProfile();
    if (p && !p->neutral && p->intensity > 0) { o.tint = *p; o.accent = 0; return; }
    int hue = 267; float chroma = ProfileColor::MaxChroma; ProfileColor::FromHex(L"#3E67FF", hue, chroma);
    o.tint.hue = hue; o.tint.intensity = chroma; o.tint.neutral = false; o.accent = 0x3E67FF;
}
bool OpenOnboarding(AnnotationOnboarding::Step start = AnnotationOnboarding::Step::What) {
    namespace OUI = NativeChrome::AnnotationOnboardingUI;
    EnsureUi();
    if (OnboardingOpen()) return true;
    if (localCard.Visible()) localCard.Close();
    OUI::Options o; o.reduced = Reduced(); o.start = start; TintTutorial(o);   // « Ton agent »: A6 / A7 read the agents' one status (no MCP rows)
    o.hooks.closed = [](AnnotationOnboarding::Ending end, bool manual) { OnboardingClosed(end, manual); };
    o.hooks.language = [](I18n::Locale l) { const bool ok = UiLanguage::Save(DataRoot(), l); Log(std::wstring(L"ANNOTATE onboarding language ") + (l == I18n::Locale::En ? L"en" : L"fr") + (ok ? L" saved" : L" NOT saved")); };
    o.hooks.announce = [](const std::wstring& t) { Announce(t); };
    onboarding = std::make_unique<OUI::Window>();
    if (!onboarding->Open(instance, window, base, ClientScreen(), std::move(o))) { onboarding.reset(); Log(L"ANNOTATE onboarding could not open: « Connecter un agent » instead"); return false; }
    onboardingTab = Active(); onboardingMode = false;
    if (s.active) banner.SetReminder(false, true);
    SyncWatch(); RefreshAgents();
    Log(std::wstring(L"ANNOTATE onboarding opened") + (OnboardingForced() ? L" (--annotation-onboarding)" : L" (first time)") + (ConnectRedirected() ? L", connection writes redirected to BROWSER_ANNOTATIONS_CONNECT_ROOT" : L""));
    return true;
}
void ConnectClosed(AUI::ConnectEnd end) {
    if (end == AUI::ConnectEnd::Later && connectLaunch) {
        laterThisSession = true;
        Prefs::AddDecline(settings);
        Log(L"ANNOTATE connect: « Plus tard » (" + std::to_wstring(Prefs::Declines(settings)) + L"/" + std::to_wstring(Prefs::MaxDeclines) + (Prefs::HasDeclines<BrowserSettings::State>::value ? L")" : L", not persisted: no setting key yet)"));
    }
    connectLaunch = false;
    if (s.active) { banner.SetReminder(ReminderWanted()); FocusPage(); }
    SyncWatch();
}
void EnsureUi() {
    if (uiReady) return; uiReady = true;
    AUI::BannerHooks bh; bh.exit = [] { Exit(L"quit"); };
    bh.escape = [] { if (AH::OnEscape(false, Chat::BubbleOpen()) == AH::EscapeAction::CloseBubble) Chat::CloseBubble(true); else Exit(L"escape"); };   // as the page's Escape (review M4)
    bh.connect = [] { OpenTonAgent(TonAgentFrom::Band); }; bh.announce = [](const std::wstring& t) { Announce(t); };   // « Ton agent »: the reminder opens the agents' screen
    AgentStatus::Subscribe([](const AgentStatus::Status&) { SyncReminder(); });   // the reminder follows the chat agents (an install, a sign-in, a detection)
    bh.chat = [] { Chat::SwitchLayout(false); };     // « Panneau »: the chat at the right (opens it)
    bh.comment = [] { Chat::SwitchLayout(true); };   // « Commentaire »: a bubble on the element clicked
    banner.Init(instance, window, base, bh);
    AUI::ConnectHooks ch;
    ch.connect = [](AUI::AgentKind a) { ConnectApp(a, true); };
    ch.disconnect = [](AUI::AgentKind a) { ConnectApp(a, false); };
    ch.copy = [](const std::wstring& text) { if (CopyToClipboard(text)) Log(L"ANNOTATE configuration copied"); };
    ch.closed = [](AUI::ConnectEnd end) { ConnectClosed(end); };
    ch.announce = [](const std::wstring& t) { Announce(t); };
    connect.Init(instance, window, base, ch);
    frame.Init(instance, window, base);
    veil.Init(instance, window, base);
    veil.OnEnded([](double ms, unsigned long long frames, double worst) {
        Log(L"ANNOTATE entry veil destroyed after " + Ms(ms) + L" ms (" + std::to_wstring(frames) + L" frames, worst frame " + Ms(worst) + L" ms)"); });
}
// #125 v2 E1b: the card under the greyed button (a click on it, or Ctrl+Maj+A, on a live site).
void ShowLocalCard(const std::shared_ptr<Tab>& t) {
    EnsureUi();
    if (OnboardingOpen()) return;
    if (localCard.Visible()) { localCard.Close(); return; }   // a second click puts it away
    if (localCard.PutAwayWithin(500)) { Log(L"ANNOTATE live-site card put away by the click on « Annoter » (not opened again)"); return; }   // #16: that click took its activation first
    RECT button = RegionScreen('N');
    if (IsRectEmpty(&button)) { RECT c = ClientScreen(); button = {c.right - 120, c.top + 48, c.right - 96, c.top + 72}; }
    std::wstring host = t ? AH::Wide(ChatLocal::Classify(AH::Utf8(t->uri)).label) : std::wstring();
    if (host.empty() && t) host = t->uri;
    NativeChrome::AnnotationOnboardingUI::Options tint; TintTutorial(tint);
    const auto accent = tint.accent ? tint.accent : [&] { const auto a = NativeChrome::OnboardingKit::Accent(tint.tint); return (unsigned(a.r) << 16) | (unsigned(a.g) << 8) | a.b; }();
    NativeChrome::AnnotationLocalCard::Hooks h;
    h.discover = [] { Log(L"ANNOTATE live-site card: « Découvrir en 1 minute »"); OpenOnboarding(); };
    h.announce = [](const std::wstring& text) { Announce(text); };
    // The click's own tooltip (E1a) goes at once and none shows over the card while it is open (Fix's PR #131 check: the
    // card's appearance moves the pointer « over » the button again, which brought the tooltip back on top of the title).
    // Blocked once shown: a card still fading out is finished inside Show, and its own `closed` lifts the block.
    h.closed = [] { ChromeTipBlock(false); };
    POINT column{}; const bool fromColumn = ColumnPopoverAt('N', NativeChrome::AnnotationLocalCard::Below, column);   // #127: the button is in the column
    if (localCard.Show(instance, window, base, button, host, accent, Reduced(), std::move(h), fromColumn ? &column : nullptr)) { ChromeTipBlock(true); Log(L"ANNOTATE live-site card shown (the mode is for local projects and files)"); }
}
// ---------------------------------------------------------------- iframes case 2 (src/annotation-frame-card.h)
// The page tells when the hover enters an iframe of another site (its n and rectangle) and when it leaves it; the card shows
// 120 ms after the entry under the frame (PlaceFrameCard), stays 300 ms after the leave so the pointer can reach it, goes
// at once when the page scrolled under the pointer. « Annoter le cadre » = the click on that frame (the page's `xoSelect`);
// « En savoir plus » opens the panel at the drawers' place.
namespace FC = NativeChrome::AnnotationFrameCard;
// The iframe's rectangle (CSS px of the top viewport) in screen pixels, with the page's zoom now.
RECT XoScreen(const std::shared_ptr<Tab>& t) {
    const double k = GetDpiForWindow(window) / 96.0 * (s.zoom > 0 ? s.zoom : 1.0); const RECT pa = PageScreen(t);
    return {pa.left + LONG(std::lround(xo.x * k)), pa.top + LONG(std::lround(xo.y * k)), pa.left + LONG(std::lround((xo.x + xo.w) * k)), pa.top + LONG(std::lround((xo.y + xo.h) * k))};
}
void XoCardGone(bool fade) {
    if (post) { KillTimer(post, XoShowTimer); KillTimer(post, XoHideTimer); }
    if (!xoCard.Visible()) return;
    if (fade) xoCard.Close(); else xoCard.Hide();
}
void XoAnnotate(std::int64_t n) {
    XoCardGone(true);
    auto t = ModeTab(); if (!t || !s.injected || s.paused) return;
    Log(L"ANNOTATE frame card: « Annoter le cadre » (the iframe of another site, selected as one box)");
    Cmd(t, L"xoSelect", std::to_wstring(n));   // the page's click on that frame: its « select » follows (OnSelect)
}
void XoHelpOpen() {
    XoCardGone(true);
    if (!xoHelp.Create(instance, window, base)) { Log(L"ANNOTATE frame help panel unavailable"); return; }
    FC::HelpHooks h;
    h.closed = [](bool keyboard) { Log(L"ANNOTATE frame help panel closed"); if (keyboard && s.active) FocusPage(); };
    h.announce = [](const std::wstring& text) { Announce(text); };
    xoHelp.Show(Reduced(), std::move(h));
    Log(L"ANNOTATE frame help panel opened (« En savoir plus »)");
}
// `glide`: another iframe while the card is up — it glides there (#14); otherwise placed at once (the window moved).
bool XoCardPlace(bool glide = false) {
    auto t = ModeTab(); if (!s.active || s.paused || !t || t != Active()) return false;
    if (!xoCard.Ensure(instance, window, base)) { Log(L"ANNOTATE frame card unavailable"); return false; }
    const RECT f = XoScreen(t), pa = PageScreen(t); const SIZE sz = xoCard.SizePx(); const double k = GetDpiForWindow(window) / 96.0;
    const auto p = AH::PlaceFrameCard({f.left, f.top, f.right, f.bottom}, sz.cx, sz.cy, {pa.left, pa.top, pa.right, pa.bottom},
                                      int(std::lround(FC::CardSpec::below * k)), int(std::lround(FC::CardSpec::margin * k)));
    const std::int64_t n = xo.n;
    FC::CardHooks h;
    h.annotate = [n] { XoAnnotate(n); };
    h.more = [] { XoHelpOpen(); };
    h.entered = [] { if (post) KillTimer(post, XoHideTimer); };   // the pointer reached the card: it stays
    h.left = [] { if (!xo.on && post && xoCard.Visible()) SetTimer(post, XoHideTimer, FC::CardSpec::leaveGraceMs, nullptr); };
    const bool was = xoCard.Visible();
    if (!xoCard.Show({p.x, p.y}, AccentRgb(), std::move(h), glide && !Reduced())) return false;
    if (!was) {
        Log(std::wstring(L"ANNOTATE frame card shown ") + (p.side == AH::CardSide::Below ? L"under" : p.side == AH::CardSide::Above ? L"above" : L"inside") + L" the iframe of another site (" +
            std::to_wstring(f.right - f.left) + L"x" + std::to_wstring(f.bottom - f.top) + L" px)");
        Announce(TR(annotation_frame_card_title));
    }
    return true;
}
void OnFrameHover(const std::shared_ptr<Tab>& t, const AH::Envelope& e) {
    if (!EnsurePost()) return;
    if (e.on) {
        if (s.paused) return;
        RefreshZoom(t);
        xo.on = true; xo.n = e.serial; xo.x = e.x; xo.y = e.y; xo.w = e.w; xo.h = e.h;
        KillTimer(post, XoHideTimer);
        if (xoCard.Visible()) XoCardPlace(true);   // another frame while the card is up: it glides there (#14)
        else SetTimer(post, XoShowTimer, FC::CardSpec::showDelayMs, nullptr);
        return;
    }
    if (e.serial != xo.n) return;   // the leave of an older entry
    xo.on = false; KillTimer(post, XoShowTimer);
    if (!xoCard.Visible()) return;
    if (e.gone) { XoCardGone(false); Log(L"ANNOTATE frame card hidden (the page scrolled under the pointer)"); return; }   // at once (#13): fading where the iframe was, it stayed behind the scrolled page
    if (!xoCard.PointerInside()) { SetTimer(post, XoHideTimer, FC::CardSpec::leaveGraceMs, nullptr); Log(L"ANNOTATE frame hover left: the card goes in 300 ms unless the pointer reaches it"); }
}
// The window moved or its layout changed: the card follows its frame, the panel its column.
void XoReposition() { if (xoCard.Visible()) XoCardPlace(); xoHelp.Reposition(); }
void XoReset() { XoCardGone(false); xo = XoHover{}; }
// R25: the band slides in / out (the page and the chat panel are laid out under it at every frame: no jump), on the
// panel's curve. Jump audit 1-4, 12, 21: the same slide for the mode's entry and exit; it starts from the value on screen
// (an interruption turns round where it is); the band is rendered once per frame (Move from Layout).
void BandSlideApply(NativeChrome::Motion::Time now) {
    const float full = float(AUI::BannerSpec::height), cur = AUI::BandSlideHeight(bandSlide.Value(now), full, false);
    const float before = chrome.annotationBand; const bool growing = cur > before;
    chrome.annotationBand = cur; bandVisible = std::max(cur, before);
    // Jump audit 2, the order by construction (never a frame with the page moved and no band under the toolbar): growing,
    // the band is presented before the page moves (for an instant it covers the page's top, never a gap); shrinking, the
    // page moves first (Layout -> Place presents the band after it).
    if (growing) PlaceBand();
    SyncChrome(); Layout();
    PlaceBand();   // already placed: no second render
}
void StartVeil() { if (!veil.Start(VeilRect(Active()), Reduced())) Log(L"ANNOTATE entry veil unavailable"); }   // V3-B: entry only
struct BandSlideClient : AUI::Animator::Client {
    bool Frame(NativeChrome::Motion::Time now) override {
        if (bandDropOwed) {   // reduced motion's exit: the page stepped up at the previous frame; the band goes now
            bandDropOwed = false; banner.Hide(false); banner.SetHidden(0);
            Log(L"ANNOTATE band gone with the page's step (reduced motion)"); return false;
        }
        if (!bandSliding) return false;
        if (bandArmed) {   // the band's first present (fully hidden) went out at the previous frame: the ramp starts now, on this clock
            bandArmed = false; bandSlide.Set(1.f, now, BandSlideInMs, AUI::Curves::easeOut);
            if (veilOwed) { veilOwed = false; StartVeil(); }   // the veil after the band, never holding its first frames back
            return true;
        }
        BandSlideApply(now); ++bandFrames;
        if (bandSlide.Moving(now)) return true;
        bandSliding = false; Layout();   // R25: the one size change, on the side that is out of sight
        if (bandHideAtEnd) { bandHideAtEnd = false; banner.Hide(false); banner.SetHidden(0); chrome.annotationBand = 0; SyncChrome(); Layout(); }
        else { banner.SetHidden(0); banner.SetSlideDriven(false); }
        Log(L"ANNOTATE band slide done (" + std::to_wstring(int(chrome.annotationBand)) + L" DIP, " + std::to_wstring(bandFrames) + L" frames)"); bandFrames = 0;
        return false;
    }
} bandSlideClient;
// The band comes in (the mode's entry, « sélection » on): from where it is on screen.
// `now`: the frame time the slide is read at (tests pass the frame times they drive; the browser, the clock now).
void BandIn(bool reduced, NativeChrome::Motion::Time now = NativeChrome::Motion::Now()) {
    const float full = float(AUI::BannerSpec::height);
    bandHideAtEnd = false; bandDropOwed = false;
    if (reduced) {   // no motion: the band whole at once, presented BEFORE the page steps under it (no frame with the page down and no band)
        bandSliding = bandArmed = false; bandSlide.Snap(1.f); banner.SetHidden(0);
        chrome.annotationBand = full;
        banner.Show(CoveredBand(), true, true); banner.SetSlideDriven(false);   // open at once (not a fade over an empty strip)
        SyncChrome(); Layout();
        return;
    }
    const bool turning = bandSliding;   // jump audit 4: it was sliding out: it turns round where it is
    if (!turning) { bandSlide.Snap(0.f); bandArmed = true; }   // jump audit 2: the ramp waits for the band's first present (next frame)
    bandSliding = true; AUI::Animator::Get().Request(&bandSlideClient);   // first in the frame: the band and the veil follow its layout
    chrome.annotationBand = AUI::BandSlideHeight(bandSlide.Value(now), full, false); bandVisible = chrome.annotationBand;
    banner.SetHidden(full - chrome.annotationBand);
    banner.Show(CoveredBandFor(full), false, true);   // jump audit 3: open at once, no lift of its own (the slide is the motion)
    PlaceBand();   // at its full rectangle, drawn down to the page's top (all hidden when it starts)
    if (turning) { bandSlide.Set(1.f, now, BandSlideInMs, AUI::Curves::easeOut); BandSlideApply(now); }   // from the value on screen at `now`
}
// The band goes out (the mode's exit, « sélection » off): it slides up with the page; reduced motion: it fades at its
// place, then the page steps up (BandSlideClient).
void BandOut(bool reduced, NativeChrome::Motion::Time now = NativeChrome::Motion::Now()) {
    bandArmed = veilOwed = false;   // an exit before the entry's ramp started: nothing more starts
    banner.BeginClose();   // jump audit 7, 8: inert, what it shows stays until it is gone
    if (reduced || !banner.OnScreen()) {
        // Reduced motion's rule here, as for the entry and the R25 slide: at once, the band and the page together (a fade at
        // its place left the page 32 DIP down under an empty strip for ~105-155 ms on the real window: a half state). The
        // page steps up now; the band, whole, stays over the page's top for this frame and goes at the next (bandDropOwed).
        bandSliding = false; bandHideAtEnd = false; bandSlide.Snap(0.f); banner.SetSlideDriven(false);
        const bool shown = banner.OnScreen();
        bandDropOwed = shown;   // before the Layout: Place leaves the band where it is
        chrome.annotationBand = 0; SyncChrome(); Layout();
        if (shown) AUI::Animator::Get().Request(&bandSlideClient); else banner.Hide(false);
        return;
    }
    bandDropOwed = false;
    if (!bandSliding) bandSlide.Snap(1.f);
    bandSlide.Set(0.f, now, BandSlideOutMs, AUI::Curves::easeOut);
    bandHideAtEnd = true; bandSliding = true; bandVisible = chrome.annotationBand; banner.SetSlideDriven(true);
    AUI::Animator::Get().Request(&bandSlideClient);
    BandSlideApply(now);
}
void Activate(const Start& st) {
    auto t = Active(); std::wstring why;
    if (!Available(t, &why)) {
        if (why == TR(annotate_local_only)) { ShowLocalCard(t); return; }   // #125 v2 E1b: a live site — why, and the tutorial
        Announce(L"Annoter : " + why); return;
    }
    if (s.active) { if (ModeTab() == t) { if (st.kind) SendStart(t, st); return; } Exit(L"tab"); }
    EnsureUi(); EnsurePost(); Store();   // the store object is created here, on the UI thread, before any job uses it
    s = Session{}; s.active = true; s.tab = t; s.navStamp = t->navStamp; ++serials; s.serial = serials; s.nonce = BA::NewClaimToken();
    if (s.nonce.empty()) { s.active = false; Log(L"ANNOTATE no random source"); return; }
    CtrlWatch();   // R31
    { LPWSTR src = nullptr; if (SUCCEEDED(t->view->get_Source(&src)) && src) s.source = src; CoTaskMemFree(src); }
    s.origin = AH::OriginOf(t->uri); t->controller->get_ZoomFactor(&s.zoom);
    s.pageAccent = SettledAccentRgb();   // the profile's colour, even when the entry falls inside its 120 ms fade
    const std::string nonce = s.nonce;
    auto cb = Callback<ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR>([nonce](HRESULT hr, LPCWSTR result) -> HRESULT {
        if (!s.active || s.nonce != nonce) return S_OK;
        if (FAILED(hr) || !result || wcscmp(result, L"\"ok\"") != 0) { Log(L"ANNOTATE script injection failed"); Exit(L"injection"); Announce(TR(annotation_mode_unavailable)); }
        else { s.injected = true; Chat::ScriptReady(); }   // Mode Commentaire: the frames of the page's conversations
        return S_OK; });
    const ULONGLONG started = GetTickCount64();
    if (FAILED(t->view->ExecuteScript(AUI::PageScriptCall(Params(t, st)).c_str(), cb))) { cb->Release(); s.active = false; SyncChrome(); Log(L"ANNOTATE ExecuteScript refused"); return; }
    cb->Release();
    // Jump audit 1, 2 (owner's decision 2026-12-15, over V3's « the page moves by 32 DIP at once »): the band slides in and
    // the page with it, on the band's one clock; the page keeps its size while it moves, its viewport is the final one
    // when the slide lands.
    const bool back = banner.OnScreen();   // an exit a moment ago: the band turns round where it is
    BandIn(Reduced());
    Chat::ModeEntered();   // the band's « Demander à l'agent » button
    if (!back) {   // jump audit 9: the reminder as it will be, before anything of the band shows (not the last session's)
        AnnotationOnboarding::Launch first; first.onboarded = Prefs::Onboarded(settings); first.forced = OnboardingForced(); first.direct = st.kind != 0; first.chatOpen = Chat::AskedFor();
        first.busy = connect.Visible() || OnboardingOpen();
        banner.SetReminder(!first.busy && !AnnotationOnboarding::ShouldShow(first) && ReminderWanted(), false);
    }
    if (bandArmed) veilOwed = true; else StartVeil();   // jump audit 2: the veil starts with the band's ramp, after its first present
    if (!purged) { purged = true; const std::int64_t retention = Prefs::Retention(settings); Run([retention] { std::lock_guard<std::mutex> g(writeLock); Store().Purge(retention); }, nullptr); }   // retention: first use of the session
    // Launch rule (« Ton agent »): the tutorial the first time; otherwise nothing opens by itself — the band's reminder only.
    const bool direct = st.kind != 0;   // started on an element from the page menu: its bubble or its chip comes first
    RefreshAgents([direct, nonce] {
        if (!s.active || s.nonce != nonce) return;
        AnnotationOnboarding::Launch first; first.onboarded = Prefs::Onboarded(settings); first.forced = OnboardingForced(); first.direct = direct; first.chatOpen = Chat::AskedFor();
        first.busy = connect.Visible() || OnboardingOpen();
        if (OnboardingOpen()) { banner.SetReminder(false, true); return; }   // the tutorial back over its tab (a sign-in): no reminder under it
        if (AnnotationOnboarding::ShouldShow(first) && OpenOnboarding()) return;   // #125: the first time, the onboarding (agents connected or not)
        banner.SetReminder(ReminderWanted());   // « Ton agent »: no « Connecter un agent » window by itself any more; the reminder is the chat's
    });
    SyncWatch();
    Log(L"ANNOTATE mode on (" + std::to_wstring(GetTickCount64() - started) + L" ms to inject request, accent " + AH::Wide(AccentInts(s.pageAccent)) + L") " + t->uri);
}
// Chat intégré (V1.4): the selection — the « viseur » cursor, the hover frame, a click that picks an element — can be
// switched off while the chat panel stays open with its conversation and its chips (the panel's aim button,
// Ctrl+Maj+A or the toolbar « Annoter » button while the chat is open). The page is the page again; the band goes up
// and the toolbar button is no longer lit, as when the mode is off; the page script stays (the chat's marks, the
// element's source). On again: the band comes back, the « viseur » too. Closing the chat while it is off ends the mode.
void SetSelecting(bool on) {
    if (!s.active || s.paused == !on) return;
    auto t = ModeTab();
    s.paused = !on;
    if (!on) {
        s.frozen = false; XoCardGone(true);   // iframes case 2: no hover, no frame card
        Cmd(t, L"pick", L"false");
    } else {
        Cmd(t, L"pick", L"true");
    }
    // R25: the band slides; the page and the panel follow it frame by frame (Layout at every step)
    if (on) { BandIn(Reduced()); Chat::ModeEntered(); } else BandOut(Reduced());
    Announce(on ? TR(annotation_selection_on) : TR(annotation_selection_off));
    Log(std::wstring(L"ANNOTATE selection ") + (on ? L"on" : L"off (the chat stays open)"));
    Chat::SelectionChanged();
}
void Exit(const wchar_t* why) {
    if (!s.active) return;
    auto t = ModeTab();
    Cmd(t, L"exit", std::to_wstring(Reduced() ? 150 : BandSlideOutMs));   // anim J16: the page's frames fade out with the band (its slide; reduced: its 150 ms fade, #190)
    if (post) { KillTimer(post, HideTimer); KillTimer(post, FrameTimer); }
    frame.Destroy(); shot = ShotJob{}; resumeOwed = false; frameSerial = 0;   // the page's frame is gone with its script
    XoReset(); xoCard.Destroy(); xoHelp.Hide(false, true);   // iframes case 2: the frame card and its panel go with the mode
    s = Session{}; ++serials;
    CtrlWatch();   // R31: the mode is off: no more reading, the state forgotten
    BandOut(Reduced());   // jump audit 1: the band slides up and the page with it (no snap); reduced: it fades, then the page
    if (connect.Visible()) connect.Close(false);
    if (OnboardingOpen() && !onboarding->Aside()) { onboarding->Dismiss(); Log(L"ANNOTATE onboarding closed by the mode's exit (not answered: shown again next time)"); }
    veil.Interrupt();   // V3-B: an exit during the entry fades the veil from its value (none at the exit otherwise)
    SyncChrome();
    SyncWatch();
    Log(std::wstring(L"ANNOTATE mode off (") + why + L")");
    Chat::ModeExited();
}
// « Connexion dans un autre onglet » (Paper note 265A-0): a sign-in started from the tutorial's « Ton agent » step opens its
// page in a tab of Browser (the default browser): the tutorial steps aside while another tab is in front (the mode's exit
// with its tab does not close it), and comes back over the tab it was opened over — the mode on again there if it was,
// the agents detected again. That tab closed meanwhile: the tutorial goes (not answered: shown again next time).
void TutorialTabChanged() {
    if (!OnboardingOpen()) return;
    const auto start = onboardingTab.lock(); const auto front = Active();
    if (!onboarding->Aside()) {
        const bool mode = s.active;
        onboarding->TabInFront(start && start == front, ClientScreen());
        if (onboarding->Aside()) { onboardingMode = mode; Log(L"ANNOTATE onboarding set aside: a sign-in page is in front"); }
        return;
    }
    if (!start) { onboarding->Dismiss(); Log(L"ANNOTATE onboarding closed: the tab it was opened over is gone (shown again next time)"); return; }
    if (start != front) return;
    if (onboardingMode && !s.active) Activate({});
    onboarding->TabInFront(true, ClientScreen());
    Log(L"ANNOTATE onboarding back over its tab (« Ton agent »: the agents detected again)");
}
// « Connexion dans un autre navigateur » (Paper note 265A-0): back in Browser while a sign-in runs, the agents are asked
// again — signed in meanwhile, « Prêt » (AgentStatus::Refresh checks it while the sign-in console waits). The tutorial,
// the screen alone, the chat's block and Réglages › Agents all follow that one status.
void AgentsFocusBack() {
    static bool front = true;
    const HWND f = GetForegroundWindow(); const bool now = f && (f == window || GetAncestor(f, GA_ROOTOWNER) == window);
    if (now && !front) for (auto a : AgentStatus::AllAgents) if (AgentStatus::Get(a).state == AgentStatus::State::SigningIn) AgentStatus::Refresh(a);
    front = now;
}
// Chat intégré: the page of the mode was reloaded (by the chat after a turn, or by the dev server) while the chat panel
// is open. The mode stays: band and panel do not move; the selection state is dropped and the page script is
// injected again in the new document. Called once that document is complete.
void Rearm(const std::shared_ptr<Tab>& t, std::function<void(bool)> then = nullptr) {
    if (!s.active || ModeTab() != t || !t || !t->view.p) { if (then) then(false); return; }
    std::wstring why;
    if (!Available(t, &why)) { Exit(L"navigation"); if (then) then(false); return; }
    if (post) { KillTimer(post, HideTimer); KillTimer(post, FrameTimer); }
    frame.Destroy(); shot = ShotJob{}; resumeOwed = false; frameSerial = 0; XoReset();   // iframes case 2: a new document, no frame card
    ++serials; s.serial = serials; s.frozen = s.captureWanted = s.injected = false; s.pageSeq = -1;
    s.navStamp = t->navStamp; s.nonce = BA::NewClaimToken(); s.source.clear();
    { LPWSTR src = nullptr; if (SUCCEEDED(t->view->get_Source(&src)) && src) s.source = src; CoTaskMemFree(src); }
    s.origin = AH::OriginOf(t->uri); t->controller->get_ZoomFactor(&s.zoom); s.pageAccent = SettledAccentRgb();
    const std::string nonce = s.nonce;
    auto cb = Callback<ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR>([nonce, then](HRESULT hr, LPCWSTR result) -> HRESULT {
        if (!s.active || s.nonce != nonce) { if (then) then(false); return S_OK; }
        const bool ok = SUCCEEDED(hr) && result && wcscmp(result, L"\"ok\"") == 0;
        if (!ok) { Log(L"ANNOTATE script re-injection failed"); Exit(L"injection"); Announce(TR(annotation_mode_unavailable)); }
        else { s.injected = true; Log(L"ANNOTATE mode re-armed after a reload"); if (s.paused) Cmd(ModeTab(), L"pick", L"false"); Chat::ScriptReady(); }   // D1: a reload empties the page script: the chat's marks and the open bubble's element again
        if (then) then(ok);
        return S_OK; });
    if (FAILED(t->view->ExecuteScript(AUI::PageScriptCall(Params(t, {})).c_str(), cb))) { cb->Release(); Exit(L"injection"); if (then) then(false); return; }
    cb->Release();
}
LRESULT CALLBACK PostProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == JobDone) {
        std::vector<std::unique_ptr<Job>> done; { std::lock_guard<std::mutex> lock(jobsMutex); done.swap(jobsDone); }
        LogMigration(); for (auto& j : done) if (j->done && !halted) j->done(); return 0;
    }
    if (m == FullscreenExit) { if (s.active && (InFullscreen() || PageFullscreenActive())) Exit(L"fullscreen"); return 0; }   // jump audit 6
    if (m == ShotPresent) { PresentShot(std::uint64_t(w)); return 0; }   // anim J3b
    if (m == ShotStart) { if (s.active && shot.waiting && shot.deferred && shot.serial == std::uint64_t(w)) { shot.deferred = false; StartShot(ModeTab()); } return 0; }
    if (m == WatchChanged) {
        watchSignal = false; if (!watch.thread) return 0;
        if (connect.Visible() || OnboardingOpen() || pendingInstall) RefreshAgents();
        return 0;
    }
    if (m == WM_TIMER && w == RetakeBound) { OnBound(); return 0; }   // anim J3b
    if (m == WM_TIMER && w == HideTimer) { KillTimer(h, HideTimer);
        if (s.active && shot.waiting && shot.awaitStill) { shot.awaitStill = false; Log(L"ANNOTATE j3b no « still » from the page: the copy goes up now"); StartShot(ModeTab()); SetTimer(h, HideTimer, 800, nullptr); return 0; }   // choice B's fallback
        if (s.active && shot.waiting) { s.captureWanted = false; Log(L"ANNOTATE page did not confirm the hidden frame: capturing anyway"); Capture(ModeTab(), shot.serial); } return 0; }
    if (m == WM_TIMER && w == CtrlTimer) { if (!s.active || !OursInFront()) { CtrlWatch(); return 0; } CtrlArm(PointerOverPage() ? 30 : 200); CtrlPoll(); return 0; }   // R31, PERF-20
    if (m == WM_TIMER && w == FrameTimer) { KillTimer(h, FrameTimer); const bool was = frame.Visible(); frame.Hide(); if (was) Log(L"ANNOTATE j3b copy-hidden (after the shot) utc=" + std::to_wstring(UtcMs())); return 0; }
    if (m == WM_TIMER && w == XoShowTimer) { KillTimer(h, XoShowTimer); if (s.active && xo.on) XoCardPlace(); return 0; }   // iframes case 2
    if (m == WM_TIMER && w == XoHideTimer) { KillTimer(h, XoHideTimer); if (!xo.on && !xoCard.PointerInside() && xoCard.Visible()) { xoCard.Close(); Log(L"ANNOTATE frame card hidden (the pointer left the frame and the card)"); } return 0; }
    return DefWindowProcW(h, m, w, l);
}
} // namespace Ann

// ---------------------------------------------------------------- host entry points (declared at the top of main.cpp)
// #125: at start (every window, once the profile root is known), the notes of a private window that did not close
// normally; nothing to do (one attribute read) when no private window ever annotated.
void AnnotationStartup() {
    const std::wstring dir = Ann::PrivateDir();
    if (GetFileAttributesW(dir.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    auto r = std::make_shared<AnnotationPrivate::Report>();
    Ann::Run([dir, r] { std::lock_guard<std::mutex> g(Ann::writeLock); *r = AnnotationPrivate::CleanOrphans(dir, Ann::Store()); },
             [r] { if (r->ledgers) Log(L"ANNOTATE private notes left by a closed private window erased: " + std::to_wstring(r->deleted) + L" deleted, " + std::to_wstring(r->missing) + L" already gone, " + std::to_wstring(r->failed) + L" kept for next time"); });
}
// #125: a private window closes: what it annotated goes with it (the notes still being written are waited for, 2 s at most;
// past that the ledger stays and the next start finishes the job).
void AnnotationShutdown() {
    if (!privateWindow || !Ann::privateLedger.Opened()) return;
    for (int i = 0; i < 200 && Ann::jobsInFlight.load() > 0; ++i) Sleep(10);
    const bool settled = Ann::jobsInFlight.load() == 0;
    AnnotationPrivate::Report r; { std::lock_guard<std::mutex> g(Ann::writeLock); r = Ann::privateLedger.Erase(Ann::Store(), !settled); }
    Log(L"ANNOTATE private window closed: " + std::to_wstring(r.deleted) + L" note(s) erased, " + std::to_wstring(r.missing) + L" already gone, " + std::to_wstring(r.failed) + L" left for the next start" + (settled ? L"" : L" (a write was still running)"));
}
bool AnnotationModeActive() { return Ann::s.active; }
bool AnnotationBandSliding() { return Ann::bandSliding; }   // R25: the page and the chat panel only move meanwhile (the exit's slide too: the mode is already off then)
bool AnnotationSurfaceFocus() {
    if (!Ann::uiReady) return false;
    HWND f = GetFocus(); if (!f) return false;
    for (HWND w : {Ann::connect.Window(), Ann::onboarding ? Ann::onboarding->Handle() : HWND(nullptr), Ann::localCard.Window(), Ann::banner.Window(), Ann::xoHelp.Window(), Chat::TonAgentHandle()})   // iframes case 2: the « En savoir plus » panel keeps its keys (Échap closes it); « Ton agent » opened from the bubble too (Échap closes it, not the bubble behind)
        if (w && (f == w || IsChild(w, f))) return true;
    return false;
}
void AnnotationSyncChrome() { Ann::SyncChrome(); }
void AnnotationLayout() { Ann::Place(); }
void AnnotationWindowState() { if (Ann::uiReady) Ann::banner.WindowStateChanged(); Ann::CtrlWatch(); Ann::AgentsFocusBack();   // R31: Ctrl read only in front   // V3-B: the wave's clock   // « Ton agent »: back from a sign-in elsewhere
    if (IsIconic(window)) { Ann::XoCardGone(false); Ann::xoHelp.Hide(false, false); } }   // iframes case 2: minimised, the frame card and its panel go
void AnnotationOwnerMoved() { Ann::XoReposition(); }   // iframes case 2: the window moved (WM_MOVE): the frame card and its panel follow
void AnnotationAccentChanged() { Ann::AccentChanged(); }
// « Réduire les animations » or Windows' animation switch changed while the browser runs (src/main.cpp ApplyReducedMotion,
// also called for every WM_SETTINGCHANGE: only a real change goes on). Every surface of the mode that kept the value it
// was shown with takes the new one, both ways: the band (its wave, its press scale), the page script (« reduced »), the
// chat page (its hello again). The R25 slide, the veil's next start and the cards read it when they start.
void AnnotationReducedMotion(bool reduced) {
    if (!Ann::uiReady) return;   // nothing of the mode shown yet: each surface reads it when it starts
    Ann::banner.SetReducedMotion(reduced);   // (each surface compares with the value it holds: a WM_SETTINGCHANGE for another setting does nothing)
    if (Ann::s.active && Ann::s.pageReduced != reduced) { Ann::s.pageReduced = reduced; Ann::Cmd(Ann::ModeTab(), L"reduced", reduced ? L"true" : L"false"); Log(std::wstring(L"ANNOTATE reduced motion ") + (reduced ? L"on" : L"off") + L": the page script told"); }
    Chat::ReducedMotionChanged();
}   // profiles-integration.h: the window's accent changed
void AnnotationNavigation(const std::shared_ptr<Tab>& t) {
    if (Ann::localCard.Visible()) Ann::localCard.Close();   // #125 v2 E1b: the card was about the page that leaves
    if (!Ann::s.active || Ann::ModeTab() != t) return;
    Ann::XoReset();   // iframes case 2: the frame card was about the page that leaves
    if (Chat::KeepsMode(t)) Chat::PageNavigating(t);   // chat intégré: the mode survives a reload of its page (Ann::Rearm)
    else Ann::Exit(L"navigation");
}
void AnnotationTabChanged() {
    if (Ann::localCard.Visible()) Ann::localCard.Close();
    Ann::TutorialTabChanged();   // « Ton agent »: before the mode's exit (a tutorial set aside for a sign-in stays open)
    if (Ann::s.active && Ann::ModeTab() != Active()) Ann::Exit(L"tab change");   // i18n-exempt: log reason
    TonAgentTabChanged();        // the screen alone, likewise
}
void AnnotationTabSleeping(const std::shared_ptr<Tab>& t) { if (Ann::s.active && Ann::ModeTab() == t) Ann::Exit(L"tab asleep"); }   // i18n-exempt: log reason
bool AnnotationPageMessage(const std::shared_ptr<Tab>& t, ICoreWebView2WebMessageReceivedEventArgs* a) {
    using namespace Ann;
    if (!s.active || !t || ModeTab() != t || !a) return false;
    LPWSTR raw = nullptr;
    if (FAILED(a->get_WebMessageAsJson(&raw)) || !raw) { CoTaskMemFree(raw); return false; }
    std::wstring json = TakeString(raw);
    if (!AH::LooksLikeAnnotation(json)) { Wipe(json); return false; }
    const std::wstring source = TakeString([&] { LPWSTR x = nullptr; a->get_Source(&x); return x; }());
    const std::string utf8 = AH::Utf8(json); Wipe(json);
    if (t != Active()) { LogOnce(L"inactive tab"); return true; }   // i18n-exempt: log reason
    if (source != s.source) { LogOnce(L"source"); return true; }
    if (t->navStamp != s.navStamp) { LogOnce(L"navStamp"); return true; }
    // #125, belt and braces: whatever path brought the mode here, a page that is not a local project or file gets no
    // selection, no note and no bubble — its message ends the mode (the button then shows why it is off).
    if (!SiteAllowed(source) || !SiteAllowed(t->uri)) { Log(L"ANNOTATE message from a page that is not local: mode off"); Exit(L"page not local"); return true; }   // i18n-exempt: log reason
    const auto c = AH::CheckMessage(utf8, s.nonce, std::int64_t(s.navStamp));
    // R45 (125 / 150 %): the page's zoom as it is NOW (Ctrl+= / Ctrl+- after the mode started): the bubble's first
    // placement (« selecting ») converts the element's CSS px with it; a stale 100 % put the bubble over the labels for
    // a moment (« element 1310x60 » then « 1638x75 »), then the full « select » moved it.
    if (c.env.op == AH::Op::Selecting || c.env.op == AH::Op::Select || c.env.op == AH::Op::Anchor) RefreshZoom(t);
    switch (c.env.op) {
    case AH::Op::Select: {
        if (c.selection.retake) { OnRetake(t, c.selection); break; }   // anim J3b: the same selection, its shot taken again
        double lag = -1;   // click -> host, from the page's Date.now() (same system clock)
        if (c.selection.at > 0) { FILETIME ft; GetSystemTimeAsFileTime(&ft); ULARGE_INTEGER u{}; u.LowPart = ft.dwLowDateTime; u.HighPart = ft.dwHighDateTime;
            const double now = double(u.QuadPart / 10000ULL) - 11644473600000.0; if (now - c.selection.at > -50 && now - c.selection.at < 10000) lag = std::max(0.0, now - c.selection.at); }
        XoCardGone(true);   // iframes case 2: a selection, no frame card
        const double h0 = NowMs(); OnSelect(t, c.selection, lag);
        Log(L"ANNOTATE « select » handled in " + Ms(NowMs() - h0) + L" ms on the UI thread"); break; }
    case AH::Op::Hidden: OnHidden(t, c.env); break;
    case AH::Op::Shown: OnShown(c.env.serial); break;
    case AH::Op::Moved: OnMoved(c.env); break;   // anim J3b
    case AH::Op::Still: OnStill(c.env.serial); break;   // anim J3b, choice B
    case AH::Op::Escape:   // review M4 (b): an open bubble closes first, the mode stays
        switch (AH::OnEscape(s.paused, Chat::BubbleOpen())) { case AH::EscapeAction::CloseBubble: Chat::CloseBubble(true); break; case AH::EscapeAction::Leave: Exit(L"escape"); break; default: break; }
        break;
    case AH::Op::NoSelection: Announce(TR(annotation_no_selection)); break;
    case AH::Op::Anchor: Chat::OnAnchor(c.env); break;
    case AH::Op::Mods: CtrlPoll(); break;   // R31: a pointer move over the page: Ctrl read now
    case AH::Op::Selecting: XoCardGone(true); if (!s.paused) Chat::OpenEarly(t, c.env); break;   // R18: before the full « select » of the same seq
    case AH::Op::FrameHover: OnFrameHover(t, c.env); break;   // iframes case 2: entered / left an iframe of another site
    default: LogOnce(AH::Wide(c.why.empty() ? std::string("invalid") : c.why)); break;
    }
    return true;
}
bool AnnotationCommand(int cmd) {
    if (cmd == 'N' || cmd == AnnotateCommand) {
        if (Ann::s.active && Chat::Open()) { Ann::SetSelecting(Ann::s.paused); return true; }   // V1.4: with the chat open, the selection only
        if (Ann::s.active) Ann::Exit(L"toggle"); else Ann::Activate({}); return true;
    }
    if (cmd == AnnotateExitCommand) { if (Chat::BubbleOpen()) { Chat::CloseBubble(true); return true; } Ann::Exit(L"escape"); return true; }   // M4 (Q's real window): Échap in the browser's window closes an open bubble first
    if (cmd == ChatCommand) { Chat::Toggle(true); return true; }   // Ctrl+Maj+D: « Demander à l'agent » (starts the mode if needed)
    return false;
}
// Ctrl+Maj+D (the chat) exists wherever the mode does, a private window included (lot R, decision A); the settings
// section « Annotations » (agents, « Effacer toutes les annotations ») stays out of a private window, as before.
bool AnnotationChatShortcut() { return !halted; }
bool AnnotationSettingsAvailable() { return !privateWindow && !halted; }
// ---- src/annotation-entry.h (settings section « Annotations »)
void AnnotationOpenConnect(bool manual) { if (!halted) Ann::OpenConnect(false, manual); }
void AnnotationOpenTutorial(bool fromWelcome) { if (!halted) Ann::OpenOnboarding(fromWelcome ? AnnotationOnboarding::Step::Pick : AnnotationOnboarding::Step::What); }
// « Ton agent » (src/agent-status.h) for Réglages › Agents (src/annotation-entry.h).
bool ChatAgentsAvailable() { return true; }
AnnotationSettings::ChatAgents ChatAgentsStatus() { return Ann::ChatAgentsNow(); }
void ChatAgentsWatch(std::function<void()> changed) { AgentStatus::Subscribe([changed](const AgentStatus::Status&) { if (changed) changed(); }); }
void ChatAgentsRefresh() { AgentStatus::Refresh(); }
void ChatAgentsPageOpened(const std::wstring& url) { TonAgentPageOpened(url); }
// Called from the row's click only (the drawer's Activate): Install / Retry get their consent HERE, from that click.
void ChatAgentAct(AnnotationSettings::ChatApp app, AnnotationSettings::ChatAction action) {
    namespace AS = AnnotationSettings; const auto agent = AS::ToAgent(app); bool started = false;
    switch (action) {
    case AS::ChatAction::Install: started = AgentStatus::Install(AgentStatus::UserClicked(agent)); break;
    case AS::ChatAction::Retry: started = AgentStatus::Retry(AgentStatus::UserClicked(agent)); break;
    case AS::ChatAction::Update: started = AgentStatus::Install(AgentStatus::UserClicked(agent)); break;   // TooOld: installing again updates it
    case AS::ChatAction::SignIn: started = AgentStatus::SignIn(agent); break;
    case AS::ChatAction::Cancel:
#ifdef AGENT_STATUS_CANCEL_SIGN_IN   // worker A: closes the sign-in console, back to « Pas connecté »
        started = AgentStatus::CancelSignIn(agent);
#endif
        break;
    case AS::ChatAction::ManualInstall: {   // « Installer moi-même ↗ »: the official page (its command to paste is there)
        const auto manual = AgentStatus::ManualInstall(agent);
        started = manual.url && reinterpret_cast<INT_PTR>(ShellExecuteW(window, L"open", manual.url, nullptr, nullptr, SW_SHOWNORMAL)) > 32;
        break;
    }
    default: return;
    }
    static constexpr const wchar_t* names[] = {L"none", L"install", L"update", L"sign-in", L"cancel sign-in", L"retry", L"manual install page"};   // i18n-exempt: log words (AGENTS settings …)
    Log(std::wstring(L"AGENTS settings ") + names[static_cast<int>(action)] + L" " + AS::ChatAppName(app) + (started ? L": started" : L": refused (busy, not applicable or not available)"));
}
void AnnotationCount(std::function<void(std::size_t)> done) {
    auto n = std::make_shared<std::size_t>(0);
    Ann::Run([n] { for (bool drafts : {false, true}) { BrowserAnnotations::ListQuery q; q.drafts = drafts; *n += Ann::Store().List(q).entries.size(); } }, [n, done] { if (done) done(*n); });
}
void AnnotationClearAll(std::function<void(bool, std::size_t)> done) {
    struct Out { bool ok = true; std::size_t removed = 0; };
    auto out = std::make_shared<Out>();
    Ann::Run([out] {
            std::lock_guard<std::mutex> g(Ann::writeLock); std::set<std::string> sites;
            for (bool drafts : {false, true}) { BrowserAnnotations::ListQuery q; q.drafts = drafts; for (const auto& e : Ann::Store().List(q).entries) { sites.insert(e.annotation.siteKey); ++out->removed; } }
            for (const auto& site : sites) if (!Ann::Store().DeleteSite(site).ok()) out->ok = false;
        },
        [out, done] {
            using namespace Ann;
            Log(L"ANNOTATE all annotations cleared: " + std::to_wstring(out->removed) + (out->ok ? L"" : L" (some folders could not be removed)"));
            SyncWatch();
            if (done) done(out->ok, out->removed);
        });
}
bool AnnotationsCompiled() { return true; }
// #127 column: Annoter greyed (still shown) where the mode cannot start — same rule as the toolbar button's state.
bool AnnotationButtonDimmed() { if (Ann::s.active) return false; std::wstring why; return !Ann::Available(Active(), &why); }
HWND AnnotationBannerWindow() { return Ann::uiReady && Ann::banner.Visible() ? Ann::banner.Window() : nullptr; }   // Mode Focus: kept above the sliding panel
bool AnnotationBannerSpan(int& left, int& right) { return Ann::uiReady && Ann::banner.TextFreeSpanPx(left, right); }   // Mode Focus's picture: the text-free span (jump audit 5)
// Page menu (PageContextMenu / ShowPageMenu): « Annoter l'élément », « Annoter la sélection ».
constexpr int AnnotateElementItem = 0x10010, AnnotateSelectionItem = 0x10011;
void AnnotationMenuItems(const std::shared_ptr<Tab>& tab, ICoreWebView2ContextMenuRequestedEventArgs* args, std::vector<CM::Item>& items) {
    Ann::menu = {};
    if (!Ann::Available(tab, nullptr)) return;
    Com<ICoreWebView2ContextMenuTarget> target; BOOL has = FALSE; LPWSTR text = nullptr;
    if (SUCCEEDED(args->get_ContextMenuTarget(&target.p)) && target.p && SUCCEEDED(target->get_HasSelection(&has)) && has && SUCCEEDED(target->get_SelectionText(&text)) && text) Ann::menu.text = text;
    CoTaskMemFree(text);
    POINT at{}; args->get_Location(&at);
    Ann::menu.valid = true; Ann::menu.at = at; Ann::menu.selection = !Ann::menu.text.empty();
    std::vector<CM::Item> add{CM::Separator(), CM::Command(AnnotateElementItem, TR(annotation_menu_element))};
    add.back().shortcut = TR(key_ctrl_shift_a);
    if (Ann::menu.selection) add.push_back(CM::Command(AnnotateSelectionItem, TR(annotation_menu_selection)));
    auto lastGroup = std::find_if(items.rbegin(), items.rend(), [](const CM::Item& m) { return m.separator; });
    auto where = lastGroup == items.rend() ? items.end() : std::prev(lastGroup.base());
    items.insert(where, add.begin(), add.end());
}
void AnnotationMenuChoice(const std::shared_ptr<Tab>& tab, int choice) {
    if (choice != AnnotateElementItem && choice != AnnotateSelectionItem) return;
    const auto m = Ann::menu; Ann::menu = {};
    if (!m.valid || !tab || tab != Active()) return;
    Ann::Start st; st.kind = choice == AnnotateSelectionItem ? 2 : 1; st.at = m.at; st.text = m.text;
    Ann::Activate(st);
}
#include "chat-host.h"
// ---- src/annotation-entry.h: Réglages › Annotations · B — the chat's own remembered values (one source of truth)
bool AnnotationLayoutComment() { return Chat::CommentLayout(); }
void AnnotationSetLayout(bool comment) { if (!halted) Chat::SetLayoutFromSettings(comment); }
void AnnotationSettingsWatch(std::function<void()> changed) { if (changed) Chat::settingsWatchers.push_back(std::move(changed)); }
AnnotationSettings::NewSite AnnotationNewSite() { return Chat::NewSiteNow(); }
void AnnotationSetNewSite(const AnnotationSettings::NewSite& choices) { if (!halted) Chat::SetNewSite(choices); }
AnnotationSettings::Lists AnnotationNewSiteLists(AnnotationSettings::ChatApp app) { return Chat::NewSiteLists(AnnotationSettings::AgentId(app)); }
#ifndef BROWSER_TON_AGENT_SCREEN
// Stand-in until worker B's « Ton agent » screen lands (src/ton-agent-entry.h: B defines OpenTonAgent and
// BROWSER_TON_AGENT_SCREEN): the chat panel, whose own block shows the agents and their actions.
void OpenTonAgent(TonAgentFrom from) {
    Log(std::wstring(L"AGENTS « Ton agent » asked (") + (from == TonAgentFrom::Band ? L"band" : from == TonAgentFrom::Chat ? L"chat" : L"settings") + L"): screen not built yet, the chat panel instead");
    if (!Chat::Open()) Chat::Toggle(false);
}
#endif
#else
// Unstamped fixtures (tests that include main.cpp) and --channel release builds: no annotation mode.
float ChatInsetDip() { return 0; }
void ChatNavigationCompleted(const std::shared_ptr<Tab>&) {}
void ChatShutdown() {}
void AnnotationStartup() {}
void AnnotationShutdown() {}
bool AnnotationModeActive() { return false; }
bool AnnotationBandSliding() { return false; }
bool AnnotationSurfaceFocus() { return false; }
void AnnotationAccentChanged() {}
void AnnotationSyncChrome() {}
void AnnotationLayout() {}
HWND ChatHostWindow() { return nullptr; }
void ChatCornersOnTop() {}
void AnnotationWindowState() {}
void AnnotationOwnerMoved() {}
void AnnotationNavigation(const std::shared_ptr<Tab>&) {}
void AnnotationTabChanged() {}
void AnnotationTabSleeping(const std::shared_ptr<Tab>&) {}
bool AnnotationPageMessage(const std::shared_ptr<Tab>&, ICoreWebView2WebMessageReceivedEventArgs*) { return false; }
bool AnnotationCommand(int) { return false; }
bool AnnotationChatShortcut() { return false; }
bool AnnotationSettingsAvailable() { return false; }
bool AnnotationsCompiled() { return false; }
bool AnnotationButtonDimmed() { return false; }
HWND AnnotationBannerWindow() { return nullptr; }
bool AnnotationBannerSpan(int&, int&) { return false; }
void AnnotationReducedMotion(bool) {}
void AnnotationOpenConnect(bool) {}
void AnnotationOpenTutorial(bool) {}
bool ChatAgentsAvailable() { return false; }
AnnotationSettings::ChatAgents ChatAgentsStatus() { return {}; }
void ChatAgentsWatch(std::function<void()>) {}
void ChatAgentsRefresh() {}
void ChatAgentsPageOpened(const std::wstring&) {}
void ChatAgentAct(AnnotationSettings::ChatApp, AnnotationSettings::ChatAction) {}
void ChatAgentsStartup() {}    // « Ton agent » (worker A): no chat, no agents' status
void ChatAgentsShutdown() {}
void AnnotationCount(std::function<void(std::size_t)> done) { if (done) done(0); }
void AnnotationClearAll(std::function<void(bool, std::size_t)> done) { if (done) done(true, 0); }
bool AnnotationLayoutComment() { return false; }
void AnnotationSetLayout(bool) {}
void AnnotationSettingsWatch(std::function<void()>) {}
AnnotationSettings::NewSite AnnotationNewSite() { return {}; }
void AnnotationSetNewSite(const AnnotationSettings::NewSite&) {}
AnnotationSettings::Lists AnnotationNewSiteLists(AnnotationSettings::ChatApp) { return {}; }
void AnnotationMenuItems(const std::shared_ptr<Tab>&, ICoreWebView2ContextMenuRequestedEventArgs*, std::vector<CM::Item>&) {}
void AnnotationMenuChoice(const std::shared_ptr<Tab>&, int) {}
#endif
