// The sound button belongs to the window, what plays belongs to each profile: after a profile switch the button is the one
// of the tabs on screen, at once (seen on 23 Dec 2026: a video plays, another profile is shown, then the first one again:
// the button was missing until the video was paused and played).
// src/main.cpp's own SwitchWorkspace, layout, painting and timers, on a window of a Windows desktop of its own that is never
// displayed. Tabs carry no WebView2 controller and no engine starts: Sound() sets what AudioAudibleChanged and
// AudioPageMessage set, in the scope of the tab's own profile, then calls RefreshAudio as they do. Every file goes to <out>.
//  - in the three layouts and in Mode Focus: the button leaves with the profile that plays, nothing of it keeps moving or
//    waking the window, and it is back at once, already in its loop, with the profile;
//  - a video paused meanwhile: a still button; quiet for more than 10 minutes: never a button, not even for one paint;
//  - a video that starts in the hidden profile, a sound of 5 s, a muted tab, two tabs, both profiles playing;
//  - reduced motion; the sound panel and its drawer close with their profile; a volume just moved goes to its own profile.
// Usage: profile_sound_test.exe <repo root> <out folder>
#ifndef BROWSER_MAIN_HOST_TESTS   // tests/main-host/main_host_tests.cpp includes src/main.cpp once for several tests
#include "../../src/main.cpp"
#endif
#include <cstdio>
#include <fstream>

static int soundFailures = 0, soundChecks = 0;
static void SoundExpect(bool ok, const std::string& what) { ++soundChecks; std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str()); if (!ok) ++soundFailures; }
static void SoundPump(int ms) {
    const ULONGLONG end = GetTickCount64() + ms; MSG m;
    do { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(2); } while (GetTickCount64() < end);
}
static int SoundPaints(int ms) { const int before = chromePaints; SoundPump(ms); return chromePaints - before; }
static std::string SoundRead(const std::wstring& file) { std::string s; ProfileStore::ReadAll(file, s); return s; }
static int SoundLines(const char* text) {   // lines of the log that hold this text
    const std::string all = SoundRead(logFile); int n = 0; for (size_t at = all.find(text); at != std::string::npos; at = all.find(text, at + 1)) ++n; return n;
}
static std::shared_ptr<Tab> SoundTab(const std::wstring& name) { auto t = std::make_shared<Tab>(); t->title = name; t->home = false; t->uri = L"https://" + name + L".test/"; t->revealed = true; t->usedAt = ++useClock; return t; }
// The engine's events of one tab (a video of 10 minutes), in the scope of the profile that owns it.
static void Sound(Workspace* owner, const std::shared_ptr<Tab>& t, bool on, bool video = true) {
    WorkspaceScope scope(owner); const auto now = NativeChrome::Motion::Now(); auto& a = t->audio;
    a.SiteChanged(AU::SiteKey(t->uri), now); const int v = on && video ? 1 : 0;
    a.report.playing = v; a.report.video = v; a.report.longest = v ? 600 : 0; a.SetAudible(on, now); RefreshAudio();
}
static void Forget(const std::shared_ptr<Tab>& t) { t->audio = AU::TabAudio{}; }
// The button as the window's next paint shows it. No message is read: nothing but the switch itself may have placed it.
struct Button { bool shown, placed, music, moving; NativeChrome::Audio::IconPose pose; };
static Button Look() {
    InvalidateRect(window, nullptr, FALSE); UpdateWindow(window); const auto now = NativeChrome::Motion::Now(); const auto r = chrome.RegionRect('V');
    return {chrome.audioShown, r.right > r.left, chrome.audioIcon.Music(), chrome.audioIcon.Animating(), chrome.audioIcon.At(now)};
}
static std::string Say(const Button& b) {
    return std::string(b.shown ? "button" : "no button") + (b.placed ? ", in its place" : ", no place") + (b.moving ? ", moving" : ", still") + ", frame " + std::to_string(b.pose.frame) + ", presence " + std::to_string((int)std::lround(b.pose.presence * 100)) + " %";
}
// Placed: Mode Focus gives its panel's buttons a place only while the panel is out.
static bool Plays(const Button& b) { return b.shown && (b.placed || chrome.floating) && b.music && b.moving && b.pose.frame >= 0 && b.pose.frame < NativeChrome::Audio::Icon::Loop && b.pose.presence == 1; }
static bool Still(const Button& b) { return b.shown && (b.placed || chrome.floating) && !b.music && !b.moving && b.pose.frame == -1 && b.pose.presence == 1; }
static bool None(const Button& b) { return !b.shown && !b.placed && !b.music && !b.moving; }
// Nothing of the sound is due: no timer, no step of the icon.
static bool Asleep() { return !KillTimer(window, AudioTimerId) && !chrome.audioIcon.NextWake(NativeChrome::Motion::Now()).delay; }

static Workspace *soundA = nullptr, *soundB = nullptr;
static std::shared_ptr<Tab> tabA, tabA2, tabB;
static bool Go(Workspace* w) { const bool ok = SwitchWorkspace(w->id) && activeWorkspace == w && globalsWorkspace == w; if (!ok) SoundExpect(false, "the window switches profile"); return ok; }
// Back to profile A on screen, nothing heard in any tab, no button.
static void Quiet() {
    Go(soundA); audioPanel.Close(false); for (auto& t : {tabA, tabA2, tabB}) Forget(t);
    audioToolbar = AU::Toolbar{}; chrome.audioIcon = NativeChrome::Audio::IconModel{}; RefreshAudio(); SoundPump(300);
}

static void TheVideoGoesOn(const std::string& where, int quietPaints) {
    Quiet(); Sound(soundA, tabA, true); SoundPump(900);
    SoundExpect(Plays(Look()), where + ": a video plays: the button, moving (" + Say(Look()) + ")");
    // 1. The other profile is silent.
    Go(soundB); Button b = Look();
    SoundExpect(None(b), where + ": the silent profile shows no button, at once (" + Say(b) + ")");
    SoundExpect(Asleep(), where + ": … and nothing of the sound is due there: no timer, no step of the icon");
    SoundPump(1700); const int paints = SoundPaints(1500);
    SoundExpect(paints <= quietPaints, where + ": … nothing is painted for it (" + std::to_string(paints) + " paints in 1.5 s, " + std::to_string(quietPaints) + " before any sound)");
    // 2. The hold of the last sound and the end of its loop are long over: the state of the report.
    SoundPump(5200); SoundExpect(None(Look()), where + ": … still none 8 s later");
    const int events = SoundLines("AUDIO toolbar button shown");
    Go(soundA); b = Look();
    SoundExpect(Plays(b), where + ": back to the video that went on: the button at once, in its loop, no fade (" + Say(b) + ")");
    SoundExpect(SoundLines("AUDIO toolbar button shown") == events + 1, where + ": … shown once");
    const int first = chrome.audioIcon.At(NativeChrome::Motion::Now()).frame; SoundPump(700); const int then = chrome.audioIcon.At(NativeChrome::Motion::Now()).frame;
    const bool seen = !chrome.floating || chrome.PanelShown(); const int steps = SoundPaints(1500);   // Mode Focus, the panel in: the icon rests, nobody sees it
    SoundExpect(then != first && (seen ? steps >= 10 : steps <= quietPaints), where + ": … and it moves again (frame " + std::to_string(first) + ", then " + std::to_string(then) + "; " + std::to_string(steps) + " paints in 1.5 s" + (seen ? ")" : ", the panel is in)"));
    // 3. There and back at once: the button never stays with the wrong profile.
    Go(soundB); b = Look(); Go(soundA); const Button back = Look();
    SoundExpect(None(b) && Plays(back), where + ": there and back at once: none, then the button (" + Say(b) + "; " + Say(back) + ")");
    // 4. The video is paused while its profile is hidden.
    Go(soundB); SoundPump(200); Sound(soundA, tabA, false); SoundExpect(None(Look()), where + ": paused in the hidden profile: nothing on screen"); SoundPump(400);
    Go(soundA); b = Look();
    SoundExpect(Still(b), where + ": back to a paused video: the still button at once, no movement to finish (" + Say(b) + ")");
    SoundPump(600); SoundExpect(Still(Look()), where + ": … and it stays still");
}

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 3) { std::fputs("usage: profile_sound_test <repo root> <out folder>\n", stderr); return 2; }
    base = argv[1]; const std::wstring out = argv[2]; std::filesystem::create_directories(out);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HDESK desk = CreateDesktopW((L"BrowserProfileSound" + std::to_wstring(GetCurrentProcessId())).c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk || !SetThreadDesktop(desk)) { std::fprintf(stderr, "FAIL: own desktop (%lu)\n", GetLastError()); return 1; }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); instance = GetModuleHandleW(nullptr); I18n::SetForProcess(I18n::Locale::Fr);
    const std::wstring dirA = out + L"\\first", dirB = out + L"\\second"; for (const auto& d : {dirA, dirB}) { std::filesystem::remove_all(d); std::filesystem::create_directories(d); }
    logFile = out + L"\\profile-sound.log"; std::filesystem::remove(logFile);
    dataDir = dirA; profileDir = dirA + L"\\profile"; sessionFile = dirA + L"\\session"; downloadsFile = dirA + L"\\downloads"; settingsFile = dirA + L"\\settings";
    for (auto name : NativeChrome::FontFiles) AddFontResourceExW((base + L"\\assets\\fonts\\" + name).c_str(), FR_PRIVATE, nullptr);
    paper = CreateSolidBrush(BG);
    WNDCLASSW wc{}; wc.lpfnWndProc = WndProc; wc.hInstance = instance; wc.lpszClassName = L"ProfileSoundTest"; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); RegisterClassW(&wc);
    const UINT sys = GetDpiForSystem();
    CreateWindowW(wc.lpszClassName, L"browser", WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN,
                  MulDiv(60, sys, 96), MulDiv(60, sys, 96), MulDiv(1100, sys, 96), MulDiv(700, sys, 96), nullptr, nullptr, instance, nullptr);
    if (!window) { std::fputs("FAIL: window\n", stderr); return 1; }
    if (FAILED(chrome.Init(window, base))) { std::fputs("FAIL: chrome\n", stderr); return 1; }
    motion.SetReducedMotion(false); chrome.SetMotion(&motion); UpdateFont();
    CreateDownloadPanel(); CreateSuggestions(); CreateSettingsPanel(); CreateHistoryPanel(); CreateBookmarkSurfaces(); CreateElementSurfaces(); CreateAudioPanel();
    SoundExpect(!engineCreate && audioPanel.Window(), "no engine can start, the sound panel is there");

    // Two profiles in this window. The registry is read only: the switch writes nothing outside <out>.
    profileRoot = out; profileId = L"first01"; profileRegistry.readOnly = true; profileRegistry.last = profileId;
    for (const auto& id : {L"first01", L"second01"}) { Profiles::Profile p; p.id = id; p.name = id; p.icon = L"users-three"; profileRegistry.items.push_back(p); }
    tabA = SoundTab(L"video-a"); tabA2 = SoundTab(L"other-a"); tabB = SoundTab(L"page-b");
    pages = {tabA, tabA2}; current = 0; StartWorkspaces(); soundA = activeWorkspace;
    { auto w = std::make_unique<Workspace>(); w->id = L"second01"; w->started = true; auto& s = w->s; s.profileId = w->id; s.dataDir = dirB; s.profileDir = dirB + L"\\profile"; s.sessionFile = dirB + L"\\session"; s.downloadsFile = dirB + L"\\downloads"; s.settingsFile = dirB + L"\\settings";
      s.pages = {tabB}; s.current = 0; soundB = w.get(); workspaces.push_back(std::move(w)); }

    using BrowserSettings::TabsPosition;
    auto layout = [&](TabsPosition p, bool focus) {
        Go(soundA); for (auto* w : {soundB, soundA}) { WorkspaceScope scope(w); settings.tabsPosition = p; settings.focusMode = focus; }
        ApplyLayout(); Layout(); SoundPump(1500);
    };
    layout(TabsPosition::Top, false); ShowWindow(window, SW_SHOWNORMAL); ShowWindow(window, SW_SHOW); Layout(); SoundPump(1200);
    SoundExpect(IsWindowVisible(window), "the window is shown on its own desktop (a hidden one never paints)");

    // ---- Each layout: the profile left, the profile found again ----------------------------------------------------------
    const struct { TabsPosition p; bool focus; const char* name; } layouts[] = {{TabsPosition::Top, false, "tabs at the top"}, {TabsPosition::Side, false, "side column"}, {TabsPosition::Compact, false, "compact column"}, {TabsPosition::Top, true, "Mode Focus"}};
    for (const auto& l : layouts) {
        layout(l.p, l.focus); SoundExpect(chrome.floating == l.focus && chrome.sidebar == (l.p != TabsPosition::Top), std::string(l.name) + ": the layout is the one asked for");
        Quiet(); Go(soundB); SoundPump(1700); const int quietPaints = SoundPaints(1500); TheVideoGoesOn(l.name, quietPaints);
        if (l.focus) {   // the panel brought out: the button is in it
            Quiet(); Sound(soundA, tabA, true); Go(soundB); SoundPump(4000); Go(soundA); FocusAnchor(L"audio"); SoundPump(500); const Button b = Look();
            SoundExpect(chrome.PanelShown() && b.placed && Plays(b), std::string(l.name) + ": back to the video, the panel out: the button is in it (" + Say(b) + ")"); }
    }
    layout(TabsPosition::Top, false);

    // ---- What the hidden profile did meanwhile ---------------------------------------------------------------------------
    {   Quiet(); Sound(soundA, tabA, true); SoundPump(300); Go(soundB); Sound(soundA, tabA, false); SoundPump(4000);
        { WorkspaceScope scope(soundA); tabA->audio.lastAudible = NativeChrome::Motion::Now() - NativeChrome::Motion::Milliseconds(AU::ForgetMs + 60000); }
        const int events = SoundLines("AUDIO toolbar button shown"); Go(soundA); const Button b = Look(); SoundPump(1000);
        SoundExpect(None(b) && None(Look()) && SoundLines("AUDIO toolbar button shown") == events, "a video quiet for more than 10 minutes: no button, not even for one paint (" + Say(b) + ")"); }
    {   Quiet(); Go(soundB); SoundPump(200); Sound(soundA, tabA, true); const Button hidden = Look(); Go(soundA); const Button b = Look();
        SoundExpect(None(hidden) && Plays(b), "a video that starts in the hidden profile: nothing there, the button with its profile (" + Say(b) + ")"); }
    {   Quiet(); Go(soundB); Sound(soundA, tabA, true, false); { WorkspaceScope scope(soundA); tabA->audio.audibleSince = NativeChrome::Motion::Now() - NativeChrome::Motion::Milliseconds(AU::SustainedMs + 1000); }
        Go(soundA); const Button b = Look(); SoundExpect(Plays(b), "a game's music, started 6 s ago in the hidden profile: the button, moving (" + Say(b) + ")"); }
    {   Quiet(); Sound(soundA, tabA, true); tabA->audio.muted = true; RefreshAudio(); SoundPump(900); const Button before = Look(); Go(soundB); SoundPump(4000); Go(soundA); const Button b = Look();
        SoundExpect(b.shown == before.shown && b.music == before.music && b.shown, "a muted tab: the button is as it was before leaving (" + Say(before) + "; " + Say(b) + ")"); }
    {   Quiet(); Sound(soundA, tabA, true); Sound(soundA, tabA2, true); SoundPump(500); Go(soundB); SoundPump(4000);
        { WorkspaceScope scope(soundA); tabA2->closed = true; pages.erase(pages.begin() + 1); RefreshAudio(); }
        Go(soundA); Button b = Look(); SoundExpect(Plays(b), "two tabs play, one is closed: the button stays for the other (" + Say(b) + ")");
        Go(soundB); SoundPump(4000); Sound(soundA, tabA, false); Go(soundA); b = Look(); SoundExpect(Still(b), "  … then the other is paused: the still button (" + Say(b) + ")");
        tabA2 = SoundTab(L"other-a"); pages.push_back(tabA2); Layout(); }
    {   Quiet(); Sound(soundA, tabA, true); Sound(soundB, tabB, true); SoundPump(1200);
        const auto from = NativeChrome::Motion::Now(); const int left = chrome.audioIcon.At(from).frame; Go(soundB); const Button b = Look(); const auto to = NativeChrome::Motion::Now();
        const int steps = (chrome.audioIcon.At(to).frame - left + NativeChrome::Audio::Icon::Loop) % NativeChrome::Audio::Icon::Loop, due = (int)(AU::Ms(from, to) * NativeChrome::Audio::Icon::Loop / NativeChrome::Audio::Icon::LoopMs);
        SoundExpect(Plays(b) && std::abs(steps - due) <= 1, "both profiles play: the icon goes on where it was (" + std::to_string(steps) + " steps, " + std::to_string(due) + " due; " + Say(b) + ")");
        Sound(soundA, tabA, false); SoundPump(300); SoundExpect(Plays(Look()), "  … the hidden one is paused: nothing changes on screen"); }
    {   Quiet(); motion.SetReducedMotion(true); Sound(soundA, tabA, true); Go(soundB); const Button none = Look(); SoundPump(4000); Go(soundA); const Button b = Look();
        SoundExpect(None(none) && b.shown && b.placed && b.music && !b.moving && b.pose.high && b.pose.presence == 1, "reduced motion: none, then the still glyph of a sound that plays (" + Say(b) + ")"); motion.SetReducedMotion(false); }

    // ---- The panel and the volume --------------------------------------------------------------------------------------------
    for (const bool drawer : {false, true}) {
        Quiet(); Sound(soundA, tabA, true); SoundPump(400); Look(); ShowAudio(false); if (drawer) audioPanel.OpenDrawerForTest(); SoundPump(300); const bool open = audioPanel.Visible();
        Go(soundB); const bool left = !audioPanel.Visible(); SoundExpect(open && left && None(Look()) && chrome.latched != 'V', std::string(drawer ? "the sound drawer" : "the sound panel") + " open at the switch: closed with its profile, no button left (" + (open ? "it was open" : "it did not open") + ")");
        SoundPump(600); SoundExpect(!audioPanel.Window() || !IsWindowVisible(audioPanel.Window()), "  … and off the screen"); }
    {   Quiet(); Sound(soundA, tabA, true); AudioVolumeChanged(L"video-a.test", 40, true); Go(soundB); const bool kept = !audioVolumes.Custom(L"video-a.test"); SoundPump(900);
        const std::string first = SoundRead(dirA + L"\\site-volumes"), second = SoundRead(dirB + L"\\site-volumes");
        SoundExpect(first.find("video-a.test\t40") != std::string::npos && second.find("video-a.test") == std::string::npos && kept, "a volume moved just before the switch: in its own profile's file, not in the other's");
        Go(soundA); SoundExpect(audioVolumes.Get(L"video-a.test") == 40, "  … and still there with the profile"); }

    std::printf("%s: %d checks, %d failures\n", soundFailures ? "FAIL" : "PASS", soundChecks, soundFailures);
    std::fflush(stdout); TerminateProcess(GetCurrentProcess(), soundFailures ? 1 : 0); return soundFailures ? 1 : 0;
}
