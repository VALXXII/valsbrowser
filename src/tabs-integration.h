// Tabs: the host behaviours fixed by the quality review of 16/12/2026, zone « Onglets » (points 2, 7, 8, 9, 10, 15, 20;
// Fenêtres 26 with point 10). Included at the end of src/main.cpp, after src/profile-workspace.h: every global it uses
// exists there; src/main.cpp only calls in (its declarations: the « Onglets » line near the layout's).
#pragma once

// ---- What the zone said and showed last --------------------------------------------------------------------------------
// Host tests have no screen-reader listener and no toast window: they read these (one record each, nothing else kept).
struct TabsSaid { std::wstring text, activity; } tabsSaid;
struct TabsToastShown { std::wstring id, detail, help; std::function<void(bool)> done; } tabsToastShown;
std::wstring tabsToastCleared;   // point 9: the last error toast a successful save took away
void TabsAnnounce(long long key,const std::wstring& text,const wchar_t* activity){tabsSaid={text,activity};accessibility.Notify(key,text.c_str(),activity);}
void TabsToast(NativeChrome::ContextToast::Spec spec,std::function<void(bool)> done){
    tabsToastShown={spec.automationId,spec.detail,spec.help,done};
    // The toast's tooltip (its `help`, the whole sentence when the visible line is short): the chrome's own tooltip.
    contextToast.onTip=[](RECT r,const std::wstring& text){if(!chromeTip.Window())return;if(text.empty()){chromeTip.Hide();return;}RECT bounds=NativeChrome::TooltipPlacement::VisibleRect(window);chromeTip.Hover(TipContent(text.c_str()),r,&bounds);};
    contextToast.Show(std::move(spec),PageScreenRect(),std::move(done));}

// ---- Point 2: the keyboard stays in the strip after a close or a move ------------------------------------------------
// Before: Entrée on a tab's close button (CloseAt) or Ctrl+Maj+Page préc. / suiv. (MoveTab) set keyboardFocus to 0: the
// focus ring went, the next Tab started over from the strip's start, the screen reader lost its place. Now the keyboard
// lands on the tab that became active (a closed active tab), on the neighbour that took the closed tab's place (a
// background tab), or on the moved tab.
void TabKeysLand(int index){
    if(!window||halted||index<0||index>=(int)pages.size())return;
    SetFocus(window);keyboardFocus=NativeChrome::TabBase+index;keyboardModality=true;InvalidateChrome();SyncAccessibility();ChromeTipFocus(keyboardFocus);
}
void CloseTabByKeys(int index){
    if(index<0||index>=(int)pages.size())return;
    const bool wasActive=index==current;const auto closing=pages[index];
    CloseAt(index);
    if(std::find(pages.begin(),pages.end(),closing)!=pages.end()||pages.empty())return;   // not closed (the window goes with its last tab)
    TabKeysLand(wasActive?current:std::min(index,(int)pages.size()-1));
}
void MoveTabByKeys(int step){
    const bool keyed=window&&GetFocus()==window&&NativeChrome::IsTab(keyboardFocus);
    MoveTab(current,current+step);
    if(keyed)TabKeysLand(current);
}

// ---- Point 7: a row held at the column list's end scrolls the list on its own ----------------------------------------
// Before: the list moved 8 DIP per pointer move inside the 16 DIP bands at its ends: a still pointer, nothing. Now it
// scrolls at a steady speed while the dragged row's pointer stays in a band, timed by the clock (the old step at 60
// moves a second), and the drop line follows the list under the still pointer. It stops at the list's end, out of the
// band, or when the drag ends (Échap, a drop, the row lifted onto the page).
constexpr float SidebarAutoScrollBand=16,SidebarAutoScrollSpeed=480;   // DIP, DIP per second
double sidebarAutoScrollAt=0;                                          // last step (SidebarNowMs), 0 = idle
inline int SidebarAutoScrollDirection(float y,float top,float bottom,float scroll,float maxScroll){
    return y<top+SidebarAutoScrollBand&&scroll>0?-1:y>bottom-SidebarAutoScrollBand&&scroll<maxScroll?1:0;}
inline float SidebarAutoScrolled(float y,float top,float bottom,float scroll,float maxScroll,double ms){
    const float step=(float)(SidebarAutoScrollSpeed*std::clamp(ms,0.0,50.0)/1000.0);   // a stalled thread never jumps the list
    const int dir=SidebarAutoScrollDirection(y,top,bottom,scroll,maxScroll);
    return dir<0?std::max(0.f,scroll-step):dir>0?std::min(maxScroll,scroll+step):scroll;}
void SidebarAutoScrollStop(){if(sidebarAutoScrollAt>0&&window)KillTimer(window,SidebarAutoScrollTimerId);sidebarAutoScrollAt=0;}
// SidebarDragMove: the pointer's y (DIP) in the column's list.
void SidebarAutoScroll(float y){
    const auto& L=chrome.SideColumn();
    if(!SidebarAutoScrollDirection(y,L.tabsView.top,L.tabsView.bottom,L.scroll,L.maxScroll)){SidebarAutoScrollStop();return;}
    if(sidebarAutoScrollAt>0||!window)return;   // already running
    sidebarAutoScrollAt=SidebarNowMs();
    if(!SetTimer(window,SidebarAutoScrollTimerId,16,nullptr)){sidebarAutoScrollAt=0;chrome.sidebarScroll=SidebarAutoScrolled(y,L.tabsView.top,L.tabsView.bottom,L.scroll,L.maxScroll,1000.0*8/SidebarAutoScrollSpeed);}   // no timer: the old step
}
void SidebarAutoScrollTick(){
    if(!window||halted||!tabDrag.tab||!tabDrag.active||tabDrag.lifted||tabDrag.favorite||!chrome.sidebar||chrome.sidebarDrag<0){SidebarAutoScrollStop();return;}
    const double now=SidebarNowMs(),ms=now-sidebarAutoScrollAt;sidebarAutoScrollAt=now;
    const float y=tabDrag.at.y*96.f/GetDpiForWindow(window);const auto& L=chrome.SideColumn();
    const float next=SidebarAutoScrolled(y,L.tabsView.top,L.tabsView.bottom,L.scroll,L.maxScroll,ms);
    if(next==L.scroll){SidebarAutoScrollStop();return;}
    chrome.sidebarScroll=next;BuildChrome();SidebarDragMove(tabDrag.at);   // the drop line: the slot now under the pointer
}

// ---- Point 8: Mode Focus said when the shortcut switches it -----------------------------------------------------------
// Ctrl+Maj+F hid or brought back the tabs and the address bar without a word. The switch in Réglages says its own state.
void FocusModeAnnounce(){
    TabsAnnounce(AccessibleTabKey(current),settings.focusMode?TR(focus_mode_on_announce):TR(focus_mode_off_announce),L"FocusMode" /* i18n-exempt: UIA activity id */);}

// ---- Point 9: what is saved while browsing and fails is said, with « Réessayer » -------------------------------------
// The session (a profile switch, a profile made cold, an update restart that does not happen) and the sites' volumes
// were only logged. Now the error status toast stays (its ✕ closes it) with a short reason that fits its one line, taken
// from the real error; the whole sentence (reason + what to do, no path) is its tooltip and what screen readers read.
// « Réessayer » saves again in the same profile; any later successful save takes the toast away. Not at the window's
// close: the window is gone right after (no hold: not drawn).
// Why (the error, read at once, before a log line changes it): 0 file busy or unreachable, 1 disk full, 2 write-protected,
// 3 the profile locked by another browser window (volumes).
int TabsWriteFailure(int error){return error==ENOSPC?1:error==EACCES||error==EPERM||error==EROFS?2:0;}
// The replace comes after the temporary file was written in the same folder: the folder takes writes, so « access
// denied » there is the file itself held open (another program) or read-only, not a protected folder.
int TabsReplaceFailure(unsigned long error){return error==ERROR_DISK_FULL||error==ERROR_HANDLE_DISK_FULL?1:error==ERROR_WRITE_PROTECT?2:0;}
void TabsRetryIn(const std::wstring& workspace,const std::function<void()>& job){
    if(workspace.empty()){job();return;}
    for(auto* w:LiveWorkspaces())if(w->id==workspace){if(w->cold||!w->started)return;WorkspaceScope scope(w);job();return;}
}
void ShowNotSavedToast(const wchar_t* id,const wchar_t* message,int why,std::function<void()> retry){
    NativeChrome::ContextToast::Spec s;s.automationId=id;s.icon=NativeChrome::ContextToast::Icon::Error;s.error=true;s.durationMs=0;
    s.message=message;s.detail=why==1?TR(not_saved_disk_full):why==2?TR(not_saved_write_protected):TR(not_saved_busy);
    s.help=why==1?TR(not_saved_disk_full_help):why==2?TR(not_saved_write_protected_help):why==3?TR(profile_busy_detail):TR(not_saved_busy_help);
    s.action=TR(downloads_action_retry);
    const Workspace* w=WorkspaceNow();const std::wstring workspace=w?w->id:L"";
    TabsToast(std::move(s),[workspace,retry](bool acted){if(acted)TabsRetryIn(workspace,retry);});
}
bool TabsToastPossible(){
#ifdef BROWSER_UPDATES
    if(closingForInstall)return false;
#endif
    return window&&!smoke&&!windowClosing&&!halted;
}
void SessionNotSaved(int why){if(TabsToastPossible())ShowNotSavedToast(L"TabsNotSavedToast",TR(tabs_not_saved),why,[]{SaveSession();});}
void VolumesNotSaved(int why){if(TabsToastPossible())ShowNotSavedToast(L"VolumesNotSavedToast",TR(volumes_not_saved),why,[]{SaveAudioVolumes();});}
// A save that worked: its error toast, still shown, goes (nothing left to retry).
void TabsSavedAgain(const wchar_t* id){
    if(contextToast.Visible()&&contextToast.Current().automationId==id){contextToast.Hide();tabsToastCleared=id;}
    else if(tabsToastShown.id==id)tabsToastCleared=id;   // host tests: no toast window
}

// ---- Point 13: the close question says what really happens to the window's tabs ------------------------------------
// Another window of the profile still open (3): this window is set aside at its close (WindowSessions::Release,
// ClosedWindowText) and Ctrl+Maj+T in another window brings it back. The profile's last window: its tabs come back at
// the next start only with « Rouvrir les onglets » on (1; « Effacer en quittant » keeps the session file:
// WipeLocalTraceFiles erases the history, the downloads list and the log only). Not reopened and « Effacer en quittant »
// on (2): the history is erased at this very close (ClearOnExitAndClose), so their pages are not in it either.
int CloseWindowNote(){
    if(!windowId.empty()&&WindowSessions::OthersOpen(dataDir,windowId))return 3;
    return settings.restoreTabs?1:settings.clearOnExit?2:0;
}
// The window's state when it closes among others: tabs, active tab, split views, titles and place. Empty (nothing set
// aside): a private window, the smoke runs, a session never ready, a stopped engine, the update's install handoff.
std::string ClosedWindowText(){
    if(smoke||privateWindow||!sessionReady||halted||closeWithoutPrompt||!window||pages.empty()||pages.size()>128)return {};
    BrowserSession::State state;state.active=std::clamp(current,0,(int)pages.size()-1);std::vector<std::string> titles;
    for(auto& tab:pages){state.urls.push_back(tab->home?"":Utf8(tab->uri));titles.push_back(Utf8(tab->title));}
    state.groups=SessionGroups();
    WINDOWPLACEMENT wp{sizeof(wp)};RECT place{};bool maximized=false;
    if(!InFullscreen()&&GetWindowPlacement(window,&wp)){place=wp.rcNormalPosition;maximized=IsZoomed(window)!=FALSE;}   // full screen: Windows' usual place
    return WindowSessions::Closed::Text(WindowSessions::Closed::NowMs(),place,maximized,titles,state);
}
// The newest closed window of the profile, if Ctrl+Maj+T reopens it (closed after this window's last closed tab).
bool NewestClosedWindow(WindowSessions::Closed::Entry& out,bool onlyIfNewest){
    if(smoke||privateWindow||windowId.empty())return false;
    auto list=WindowSessions::Closed::List(dataDir);if(list.empty())return false;
    if(onlyIfNewest&&!closedTabs.empty()&&closedTabs.back().closedAt>=list.front().closedAt)return false;
    out=std::move(list.front());return true;
}
std::function<bool(const std::wstring& id,const std::wstring& extra)> reopenLaunchForTest;   // host tests: no process started
// Ctrl+Maj+T, « Rouvrir la fenêtre fermée » (menus), the profile menu's row (`tab`: the preview's tab to show first).
// A new window process adopts the set-aside session (handed over like « Nouvelle fenêtre »), at its old place.
bool ReopenClosedWindow(int tab,bool onlyIfNewest){
    WindowSessions::Closed::Entry newest;if(halted||!NewestClosedWindow(newest,onlyIfNewest))return false;
    WindowSessions::Closed::Entry e;if(!WindowSessions::Closed::Take(dataDir,newest.id,e)){Log(L"WINDOW reopen: taken by another window");return false;}
    if(tab>=0&&tab<(int)e.state.urls.size())e.state.active=tab;
    std::ostringstream o;BrowserSession::Write(o,e.state);
    const std::wstring id=WindowSessions::NewId();
    if(!WindowSessions::WriteHandover(dataDir,id,o.str())){   // put back: nothing lost, the failure said
        std::vector<std::string> titles;for(auto& t:e.titles)titles.push_back(Utf8(t));
        {ProfileStore::Lock lock(dataDir,10000);WindowSessions::Closed::Put(dataDir,e.id,WindowSessions::Closed::Text(e.closedAt,e.place,e.maximized,titles,e.state));}
        ShowWindowLaunchFailed(L"");return true;}
    std::wstring extra=L" --reopened "+std::to_wstring(e.state.urls.size());   // i18n-exempt: command line
    if(e.place.right>e.place.left&&e.place.bottom>e.place.top)extra+=L" --window-place at"+std::to_wstring(e.place.left)+L","+std::to_wstring(e.place.top)+L","+std::to_wstring(e.place.right)+L","+std::to_wstring(e.place.bottom)+(e.maximized?L",1":L",0");   // i18n-exempt: command line
    if(!(reopenLaunchForTest?reopenLaunchForTest(id,extra):LaunchWindow(id,extra)))ShowWindowLaunchFailed(id);else Log(L"WINDOW reopened "+id+L" ("+std::to_wstring(e.state.urls.size())+L" tabs)");
    return true;
}
// The menus' row: « Rouvrir la fenêtre fermée  3 onglets » when Ctrl+Maj+T reopens a window, else the tab row as before.
CM::Item ReopenMenuItem(int id){
    WindowSessions::Closed::Entry e;
    if(NewestClosedWindow(e,true)){auto item=CM::Command(id,TR(cmd_reopen_window),TR(key_ctrl_shift_t));item.second=TRP(closed_window_tabs,(int)e.state.urls.size());item.help=item.second;   /* read too, not only seen */return item;}
    return CM::Command(id,TR(cmd_reopen_tab),TR(key_ctrl_shift_t),!closedTabs.empty());
}
// The profile menu's « Rouvrir la fenêtre fermée » row and its preview: the newest closed window of the profile.
void ClosedWindowMenu(NativeChrome::ProfileMenu::Model& m){
    if(m.privateWindow)return;m.reopenRow=true;
    WindowSessions::Closed::Entry e;if(!NewestClosedWindow(e,false))return;
    m.closed.name=TR(closed_window_tabs_of);m.closed.windows=1;
    for(size_t i=0;i<e.state.urls.size();++i){
        NativeChrome::ProfileMenu::Tab t;const std::wstring url=WindowSessions::Closed::FromUtf8(e.state.urls[i]);
        t.site=SiteHost(url);t.title=i<e.titles.size()?e.titles[i]:L"";if(t.title.empty())t.title=t.site.empty()?std::wstring(TR(tab_new)):t.site;
        if(!t.site.empty())t.icon=SiteIcon(t.site);t.session=e.id;t.index=(int)i;m.closed.tabs.push_back(std::move(t));}
}
// The reopened window's own start: --reopened <tabs> (the announcement) and --window-place at<l>,<t>,<r>,<b>,<maximized>
// (« at »: a screen left of the main one has negative coordinates, and a value starting with « - » is not read as one). Blanked
// out of the command line once read: an update's relaunch of this window is not a reopening.
int reopenedTabs=0;RECT reopenedPlace{};bool reopenedMaximized=false;
void ReopenedWindowArgs(const wchar_t* args){
    if(!args)return;wchar_t* line=const_cast<wchar_t*>(args);
    auto blank=[](wchar_t* from){wchar_t* e=from;while(*e&&*e!=L' ')++e;while(*e==L' ')++e;while(*e&&*e!=L' ')++e;for(wchar_t* c=from;c<e;++c)*c=L' ';};
    if(wchar_t* r=wcsstr(line,L"--reopened ")){reopenedTabs=std::max(0,_wtoi(r+11));blank(r);}
    if(wchar_t* p=wcsstr(line,L"--window-place ")){long l=0,t=0,r=0,b=0;int m=0;if(swscanf(p+15,L"at%ld,%ld,%ld,%ld,%d",&l,&t,&r,&b,&m)==5&&r>l&&b>t){reopenedPlace={l,t,r,b};reopenedMaximized=m!=0;}blank(p);}
}
// Before the window is first shown: its old place, if that screen is still there.
void ReopenedWindowPlace(int& show){
    if(!window||reopenedPlace.right<=reopenedPlace.left||!MonitorFromRect(&reopenedPlace,MONITOR_DEFAULTTONULL))return;
    WINDOWPLACEMENT wp{sizeof(wp)};if(!GetWindowPlacement(window,&wp))return;
    wp.rcNormalPosition=reopenedPlace;wp.showCmd=SW_HIDE;wp.flags=0;
    if(SetWindowPlacement(window,&wp)&&reopenedMaximized)show=SW_SHOWMAXIMIZED;
}
// « Fenêtre rouverte, 3 onglets », once its tabs are back.
void ReopenedWindowAnnounce(){
    if(reopenedTabs<=0)return;reopenedTabs=0;const std::wstring text=TRP(window_reopened,(int)pages.size());
    TabsAnnounce(AccessibleTabKey(current),text,L"WindowReopened" /* i18n-exempt: UIA activity id */);
}

// ---- Point 10 (and Fenêtres 26): « Rouvrir l'onglet fermé » at the 128-tab limit -----------------------------------------
// Before: Ctrl+Maj+T did nothing and the menus' row was greyed, without a reason. Now the row stays active and the
// usual « limit reached » toast answers, its « Nouvelle fenêtre » opening the closed tab there (then no longer listed).
void ReopenTabLimit(){
    if(closedTabs.empty())return;const ClosedTab entry=closedTabs.back();
    auto spec=NativeChrome::ContextToast::TabLimitSpec(128);if(privateWindow)spec.action.clear();   // no handover from a private window
    TabsToast(std::move(spec),[entry](bool acted){
        if(!acted)return;
        for(auto it=closedTabs.rbegin();it!=closedTabs.rend();++it)if(it->uri==entry.uri&&it->title==entry.title&&it->index==entry.index){closedTabs.erase(std::next(it).base());break;}
        OpenWindowWith({entry.uri});});
    Log(L"TABS reopen at the limit: limit toast");
}

// ---- Point 20: the drawers leave the usual way before the tabs change position -----------------------------------------
// Before: « Position des onglets » (tab menu, Réglages) closed the open drawers (Téléchargements, Historique, Favoris,
// Son) in the same frame as the switch, without their exit. Now they start their usual exit and the switch waits for
// them (polled each frame, at most LayoutDrawersWaitMs: then it happens as before). The Réglages drawer that made the
// change stays (keepSettingsAcrossLayout). Reduced motion: the drawers' own instant exit, so no wait. The whole window's
// change itself then glides (below).
constexpr double LayoutDrawersWaitMs=600;
double layoutDrawersSince=0;bool layoutDrawersKeep=false;
// A drawer on screen, open or leaving (the Son drawer is no longer Visible() during its exit: its window is).
bool LayoutDrawersOut(bool keepSettings){
    return downloadDrawer.Visible()||historyDrawer.Visible()||bookmarksDrawer.Visible()||(!keepSettings&&settingsDrawer.Visible())||audioPanel.Docked()||
        (audioPanel.Window()&&IsWindowVisible(audioPanel.Window())&&!audioPanel.Visible());}
// The switch at once, as Change::TabsPosition made it (src/main.cpp SettingChanged).
void LayoutSwitchInstant(bool keep){
    keepSettingsAcrossLayout=keep&&settingsDrawer.Open();ApplyLayout();keepSettingsAcrossLayout=false;if(window&&chrome.sidebar)Layout();if(keep&&settingsDrawer.Open())settingsDrawer.Relaid();}
bool LayoutGlideStart(bool keep);void LayoutGlideEnd();
// The switch (Change::TabsPosition, or once the drawers have left): it glides when it can, else at once.
void SwitchLayoutNow(bool keep){if(LayoutGlideStart(keep))return;LayoutGlideEnd();LayoutSwitchInstant(keep);}
// True: the drawers are leaving, the switch follows them (LayoutDrawersTick). False: switch now.
bool LayoutWaitsForDrawers(bool keep){
    if(layoutDrawersSince>0){layoutDrawersKeep=keep;return true;}   // a second change while waiting: the same wait, the newest choice
    if(!window||halted||motion.ReducedMotion()||SidePanelWanted()==chrome.sidebar||!LayoutDrawersOut(keep))return false;
    downloadPanel.Hide(false);downloadDrawer.Hide(false,true);historyDrawer.Hide(false,true);bookmarksDrawer.Hide(false,true);if(!keep)settingsDrawer.Hide(false,true);if(audioPanel.Docked())audioPanel.Close(false);
    if(!LayoutDrawersOut(keep))return false;
    if(!SetTimer(window,LayoutDrawersTimerId,16,nullptr))return false;
    layoutDrawersSince=SidebarNowMs();layoutDrawersKeep=keep;return true;
}
void LayoutDrawersTick(){
    if(layoutDrawersSince<=0||!window){if(window)KillTimer(window,LayoutDrawersTimerId);layoutDrawersSince=0;return;}
    if(LayoutDrawersOut(layoutDrawersKeep)&&SidebarNowMs()-layoutDrawersSince<LayoutDrawersWaitMs)return;
    KillTimer(window,LayoutDrawersTimerId);layoutDrawersSince=0;
    SwitchLayoutNow(layoutDrawersKeep);settingsDrawer.Changed();
}

// ---- Point 20 (lot 2): « En haut » <-> « Panneau latéral » glides -------------------------------------------------------
// Paper « Proposition — QC Onglets 20 » (valeurs-fenetres-onglets.md, the coordinator's reading of 17/12):
//  - 0-80 ms: the leaving layout's texts only (tab titles, the address) fade out, linear; plates, icons, buttons stay.
//  - Then the window switches to the new layout and ONE spring p (the fold's: .35 s, damping 1; 0 top bar, 1 panel)
//    carries the column's width (0 at the window's edge -> its width, compact or chosen; painted once at its final
//    width and place and only cut, as in the fold), the bar 81 -> 40, the page's left and top edges, and the window
//    buttons (32 x 32 glyph 14 -> 32 x 28 glyph 12).
//  - The leaving layout stays as one picture without its window buttons: towards the panel, the top bar under the
//    column, cut at the bar's height, fading out over the spring's start (p 0 -> .42, about its first 80 ms); back, the
//    column over the live top bar, cut at p, while the top bar fades in under its height over the spring's end (same
//    curve, so a turn mid-way is continuous).
//  - The incoming texts fade in over 120 ms from 90 % of the way (too long titles keep their 12 DIP fade).
//  - A new choice mid-way turns back from where it is (the spring keeps its velocity); before the switch, the texts
//    come back. Reduced motion: the two layouts cross-fade in 100 ms. Said: « Onglets dans le panneau latéral » /
//    « Onglets en haut »; the keyboard stays on the active tab. The page follows each frame, as in the fold.
namespace LayoutGlideTiming{constexpr double textsOutMs=80,textsInMs=120,reducedMs=100;constexpr float barFade=.42f,incoming=.9f;}
struct LayoutGlideState{
    int phase=0;                      // 0 none, 1 texts out (the leaving layout live), 2 the spring (the new one live), 3 reduced cross-fade
    bool toSide=false,keep=false;
    double at=0,inAt=0;               // the phase's start, the incoming texts' start (SidebarNowMs; 0: not yet)
    float outFrom=1,inFrom=0;         // the texts' value when that fade started
    float column=0;                   // the panel's width in its picture (the live top bar's side)
    SBar::Mode sideMode=SBar::Mode::Complete;   // the side layout's mode (complete / compact) while the top bar is live or the column leaves
    NativeChrome::Motion::Spring p{.0005f};
} layoutGlide;
// While the column leaves (its texts fading, the setting already « En haut »), it keeps its mode: no unfold on the way.
bool LayoutGlideSideMode(SBar::Mode& held){const auto& g=layoutGlide;if(!g.phase||g.phase==3||g.toSide||!chrome.sidebar)return false;held=g.sideMode;return true;}
float LayoutGlideP(){return std::clamp(layoutGlide.p.Value(NativeChrome::Motion::Now()),0.f,1.f);}
float LayoutGlideTextsOut(double now){auto& g=layoutGlide;return g.outFrom*(1-(float)std::clamp((now-g.at)/LayoutGlideTiming::textsOutMs,0.0,1.0));}
float LayoutGlideTextsIn(double now){auto& g=layoutGlide;if(g.inAt<=0)return g.inFrom;return g.inFrom+(1-g.inFrom)*(float)std::clamp((now-g.inAt)/LayoutGlideTiming::textsInMs,0.0,1.0);}
bool LayoutGlidePossible(){return window&&!halted&&!smoke&&IsWindowVisible(window)&&!IsIconic(window)&&!InFullscreen()&&!chrome.floating&&!chrome.sideHidden&&!chrome.contentOnly;}
void LayoutGlideCapture(bool withButtons=false){std::vector<std::wstring> titles;for(auto& t:pages)titles.push_back(t?t->title:L"");chrome.CaptureGlidePicture(titles,current,NativeChrome::Motion::Now(),withButtons);}
// Before every Build (src/main.cpp SidebarPrepare, both layouts): the texts, and on the spring the column's cut, the
// page's edges, the bar, the drawers' top, the window buttons and the leaving layout's picture.
void LayoutGlideApply(){
    auto& g=layoutGlide;if(!g.phase||g.phase==3)return;
    namespace V=NativeChrome::Design::Vertical;namespace Z=NativeChrome::Sidebar::Zone;const double now=SidebarNowMs();
    if(g.phase==1){const float t=LayoutGlideTextsOut(now);chrome.layoutTexts=t;if(chrome.sidebar)chrome.sidebarTitles=std::min(chrome.sidebarTitles,t);return;}
    if(chrome.sidebar!=g.toSide)return;   // switched by something else (a profile's settings): LayoutGlideTick ends it
    const float p=LayoutGlideP(),texts=LayoutGlideTextsIn(now),W=chrome.ClientWidth(),H=chrome.height;
    if(chrome.sidebar)g.sideMode=SidebarEffective();const bool compact=g.sideMode==SBar::Mode::Compact;
    const float band=chrome.annotationBand,topTop=V::ContentTop(chrome.bandShown)+band,sideBar=compact?Z::compactBar:Z::bar,sideTop=sideBar+band;
    chrome.glideTop=topTop+(sideTop-topTop)*p;chrome.glideButtons=p;chrome.layoutTexts=texts;
    V::DrawerTopValue()=V::top+((compact?Z::compactDrawerTop:Z::drawerTop)-V::top)*p;
    const float topBar=std::clamp(1-p/LayoutGlideTiming::barFade,0.f,1.f);   // the top bar's presence
    if(chrome.sidebar){   // the panel live at its width, cut at p (the page's left on whole device pixels); its bar fades in over the top bar's picture
        float w=std::max(Z::inset,p*chrome.sidebarColumn);if(window){const float k=GetDpiForWindow(window)/96.f;if(k>0)w=std::round(w*k)/k;}
        chrome.glideLeft=w;chrome.sidebarTitles=std::min(chrome.sidebarTitles,texts);
        chrome.liveSide={{{0,0,w,H},1.f},{{w,0,W,chrome.glideTop},1-topBar}};
        chrome.glideUnder={{{w,0,W,chrome.glideTop},topBar}};chrome.glideOver.clear();chrome.liveAlpha=1;chrome.liveClip=-1;
    }else{   // the top bar live, fading in under its height; the panel's picture over it, cut at p
        const float col=p*g.column;
        chrome.glideLeft=std::max(Z::inset,col);chrome.liveAlpha=topBar;chrome.liveClip=chrome.glideTop;
        chrome.glideOver={{{0,0,col,H},1.f},{{col,0,W,sideBar+band},1-topBar}};chrome.glideUnder.clear();chrome.liveSide.clear();
    }
}
void LayoutGlideEnd(){
    auto& g=layoutGlide;const bool was=g.phase!=0;g.phase=0;g.inAt=0;if(window)KillTimer(window,LayoutGlideTimerId);
    chrome.layoutTexts=1;chrome.glideTop=chrome.glideLeft=chrome.glideButtons=-1;chrome.liveAlpha=1;chrome.liveClip=-1;chrome.ReleaseGlidePicture();
    if(was&&window){Layout();InvalidateChrome();}
}
void LayoutGlideSay(bool side){TabsAnnounce(AccessibleTabKey(current),side?TR(tabs_position_announce_side):TR(tabs_position_announce_top),L"TabsPosition" /* i18n-exempt: UIA activity id */);}
// The new layout live (ApplyLayout), the keyboard kept on the active tab.
void LayoutGlideSwitch(bool keep){
    const bool onTab=window&&GetFocus()==window&&NativeChrome::IsTab(keyboardFocus);
    LayoutSwitchInstant(keep);
    if(onTab&&current>=0){keyboardFocus=NativeChrome::TabBase+current;InvalidateChrome();SyncAccessibility();}
}
bool LayoutGlideStart(bool keep){
    auto& g=layoutGlide;const bool want=SidePanelWanted();const double now=SidebarNowMs();const auto mnow=NativeChrome::Motion::Now();
    if(!g.phase&&want==chrome.sidebar)return false;   // Panneau latéral <-> compact: the fold
    if(!LayoutGlidePossible())return false;
    g.keep=keep;
    if(motion.ReducedMotion()){   // the two layouts cross-fade: the leaving one's picture over the new one, 100 ms
        if(g.phase)LayoutGlideEnd();if(want==chrome.sidebar)return false;
        LayoutGlideCapture(true);LayoutGlideSwitch(keep);
        chrome.glideOver={{{0,0,chrome.ClientWidth(),chrome.height},1.f}};g.phase=3;g.at=now;g.toSide=want;
        if(!SetTimer(window,LayoutGlideTimerId,15,nullptr)){LayoutGlideEnd();return true;}
        InvalidateChrome();LayoutGlideSay(want);return true;
    }
    if(g.phase==3){LayoutGlideEnd();if(want==chrome.sidebar)return true;}
    else if(g.phase==1){
        if(want!=chrome.sidebar){g.toSide=want;return true;}   // still the same way
        // Back before the switch: the texts come back from where they are.
        g.inFrom=LayoutGlideTextsOut(now);g.inAt=now;g.toSide=want;g.p.Snap(want?1.f:0.f);g.phase=2;LayoutGlideSay(want);return true;
    }
    else if(g.phase==2){
        if(want==g.toSide){if(want==chrome.sidebar)LayoutSwitchInstant(keep);return true;}   // the same way (Panneau latéral <-> compact on the way: as without the glide, the fold)
        // Turning back mid-way: the live layout becomes the picture, the other one is live, the spring keeps its velocity.
        if(chrome.sidebar)g.column=sidebarFold.ColumnWidth(now);
        chrome.ReleaseGlidePicture();chrome.glideButtons=LayoutGlideP();LayoutGlideCapture();
        g.toSide=want;g.inAt=0;g.inFrom=0;g.p.Set(want?1.f:0.f,mnow,(float)SBar::Timing::foldResponse);
        LayoutGlideSwitch(keep);LayoutGlideSay(want);return true;
    }
    // A new glide: the leaving layout's texts first.
    if(chrome.sidebar)g.sideMode=sidebarFold.target;
    g.toSide=want;g.phase=1;g.at=now;g.outFrom=1;g.inAt=0;g.inFrom=0;g.p.Snap(chrome.sidebar?1.f:0.f);
    if(!SetTimer(window,LayoutGlideTimerId,15,nullptr)){g.phase=0;return false;}
    LayoutGlideSay(want);BuildChrome();InvalidateChrome();return true;
}
// Every frame (15 ms, as the fold).
void LayoutGlideTick(){
    auto& g=layoutGlide;if(!g.phase||!window||halted){LayoutGlideEnd();return;}
    const double now=SidebarNowMs();const auto mnow=NativeChrome::Motion::Now();
    if(g.phase==3){const float e=(float)std::clamp((now-g.at)/LayoutGlideTiming::reducedMs,0.0,1.0);for(auto& piece:chrome.glideOver)piece.alpha=1-e;InvalidateChrome();if(e>=1)LayoutGlideEnd();return;}
    if(g.phase==1){
        if(now-g.at<LayoutGlideTiming::textsOutMs){BuildChrome();InvalidateChrome();return;}
        // The switch: the leaving layout, texts gone, becomes the picture; the spring starts.
        chrome.layoutTexts=0;if(chrome.sidebar){chrome.sidebarTitles=0;g.column=sidebarFold.ColumnWidth(now);}
        chrome.glideButtons=chrome.sidebar?1.f:0.f;LayoutGlideCapture();
        g.p.Snap(chrome.sidebar?1.f:0.f);g.p.Set(g.toSide?1.f:0.f,mnow,(float)SBar::Timing::foldResponse);g.phase=2;g.inAt=0;g.inFrom=0;
        LayoutGlideSwitch(g.keep);return;
    }
    if(chrome.sidebar!=g.toSide){LayoutGlideEnd();return;}
    const float p=LayoutGlideP();
    if(g.inAt<=0&&(g.toSide?p>=LayoutGlideTiming::incoming:p<=1-LayoutGlideTiming::incoming))g.inAt=now;
    Layout();InvalidateChrome();   // the page and the drawers follow, as in the fold
    if(!g.p.Moving(mnow)&&g.inAt>0&&now-g.inAt>=LayoutGlideTiming::textsInMs)LayoutGlideEnd();
}

// ---- Lot 3, first point: a crash must not lose the open tabs ---------------------------------------------------------
// The session was written only at the window's close, a profile switch and before an update restart: a crash, a power
// cut or a killed process lost every tab opened since. Now, while browsing, the tab list (the tabs, their addresses, the
// active tab, the split groups) is saved shortly after it really changes: one write about 2 s after the last change, at
// most 15 s after the first one, never when the text equals the last one written. Changes are noticed where the chrome
// is rebuilt (BuildChrome: every tab, address, order, group and activation change goes through it), checked at most
// 4 times a second. Never in a private window or a smoke run, never during or after the close (WM_CLOSE writes the
// last one, then WindowSessions::Release may remove the file); a profile parked in this window keeps its file (its own
// save when it is parked, as before). The write (temporary file, then a write-through replace) runs on a worker thread,
// one at a time; SaveSession (the close, a profile switch) waits for it and stays the last one. A failure shows point 9's
// toast once, until a save works again. « Rouvrir les onglets » off: nothing changes at start (the file is read as
// before, the setting decides).
namespace SessionAutoTiming{constexpr UINT checkMs=250;constexpr double quietMs=2000,maxMs=15000;}
struct SessionAutoState{
    bool checkArmed=false,failShown=false;
    double first=0,last=0;                          // the first and the last change not saved yet (SidebarNowMs; 0: none)
    std::wstring seenFile;std::string seen;         // the text at the last check, and its file (a profile switch changes it)
    std::map<std::wstring,std::string> written;     // per session file, the text last written (or read at the first check)
} sessionAuto;
struct SessionWriteResult{std::wstring file;std::string text;int why=-1;double ms=0;};
struct SessionWriterState{std::mutex m;std::vector<SessionWriteResult> done;std::atomic<bool> busy{false};double lastMs=0;} sessionWriter;
std::function<void(const SessionWriteResult&)> sessionWrittenForTest;   // host tests: each automatic write, as collected
// The text SaveSession would write now; empty when nothing may be saved.
std::string SessionStateText(){
    if(smoke||privateWindow||!sessionReady||pages.empty()||halted)return {};
    BrowserSession::State state;state.active=current;
    for(auto& tab:pages)state.urls.push_back(tab->home?"":Utf8(tab->uri));
    state.groups=SessionGroups();
    std::ostringstream out;BrowserSession::Write(out,state);return out.str();
}
// The write itself (any thread): -1 when it worked, else point 9's reason.
int SessionWriteFile(const std::wstring& file,const std::string& text){
    const auto path=std::filesystem::path(file),temp=std::filesystem::path(file+L".tmp");
    errno=0;{std::ofstream out(temp,std::ios::binary|std::ios::trunc);out<<text;out.close();if(!out)return TabsWriteFailure(errno);}
    if(!MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return TabsReplaceFailure(GetLastError());
    return -1;
}
bool SessionAutoPossible(){return window&&!smoke&&!privateWindow&&sessionReady&&!halted&&!windowClosing&&!pages.empty()&&!sessionFile.empty()&&!WorkspaceParked();}
// A write that worked; a change seen while it ran stays pending.
void SessionWrittenNow(const std::wstring& file,const std::string& text){sessionAuto.written[file]=text;sessionAuto.failShown=false;if(file==sessionFile&&file==sessionAuto.seenFile&&text==sessionAuto.seen){sessionAuto.first=sessionAuto.last=0;if(window)KillTimer(window,SessionSaveTimerId);}}
// The tab list may have changed (BuildChrome): looked at within 250 ms.
void SessionWatch(){if(sessionAuto.checkArmed||!SessionAutoPossible())return;if(SetTimer(window,SessionCheckTimerId,SessionAutoTiming::checkMs,nullptr))sessionAuto.checkArmed=true;}
void SessionArmSave(double now){
    const double at=std::min(sessionAuto.last+SessionAutoTiming::quietMs,sessionAuto.first+SessionAutoTiming::maxMs);
    SetTimer(window,SessionSaveTimerId,(UINT)std::max(1.0,std::ceil(at-now)),nullptr);
}
void SessionCheckTick(){
    if(window)KillTimer(window,SessionCheckTimerId);sessionAuto.checkArmed=false;
    if(!SessionAutoPossible())return;
    std::string text=SessionStateText();if(text.empty())return;
    if(sessionFile==sessionAuto.seenFile&&text==sessionAuto.seen)return;   // nothing new since the last look
    const bool known=sessionAuto.written.count(sessionFile)>0;
    if(!known){std::ifstream in(std::filesystem::path(sessionFile),std::ios::binary);sessionAuto.written[sessionFile]=in?std::string((std::istreambuf_iterator<char>(in)),std::istreambuf_iterator<char>()):std::string();}   // as restored: not written again
    sessionAuto.seenFile=sessionFile;sessionAuto.seen=std::move(text);
    if(sessionAuto.seen==sessionAuto.written[sessionFile]){sessionAuto.first=sessionAuto.last=0;KillTimer(window,SessionSaveTimerId);return;}   // back to what is on disk
    const double now=SidebarNowMs();if(sessionAuto.first<=0)sessionAuto.first=now;sessionAuto.last=now;SessionArmSave(now);
}
// Waits for the write under way (the close, a profile switch, a test): 5 s at most.
void SessionWriterWait(){for(int i=0;sessionWriter.busy.load()&&i<5000;++i)Sleep(1);}
void SessionWriteCollect(){
    std::vector<SessionWriteResult> done;{std::lock_guard<std::mutex> lock(sessionWriter.m);done.swap(sessionWriter.done);}
    for(auto& r:done){
        sessionWriter.lastMs=r.ms;if(sessionWrittenForTest)sessionWrittenForTest(r);
        if(r.why<0){SessionWrittenNow(r.file,r.text);TabsSavedAgain(L"TabsNotSavedToast");if(!windowClosing)PublishProfileWindow();continue;}
        Log(L"SESSION automatic save failed");
        if(!sessionAuto.failShown&&!windowClosing){sessionAuto.failShown=true;SessionNotSaved(r.why);}   // once, until a save works again
    }
}
void SessionSaveTick(){
    if(window)KillTimer(window,SessionSaveTimerId);
    if(!SessionAutoPossible()){sessionAuto.first=sessionAuto.last=0;return;}
    if(sessionWriter.busy.load()){SetTimer(window,SessionSaveTimerId,200,nullptr);return;}   // one write at a time
    std::string text=SessionStateText();sessionAuto.first=sessionAuto.last=0;
    if(text.empty()||text==sessionAuto.written[sessionFile])return;
    const std::wstring file=sessionFile;HWND to=window;sessionWriter.busy=true;
    auto job=[file,text,to]{
        const auto t0=std::chrono::steady_clock::now();const int why=SessionWriteFile(file,text);
        SessionWriteResult r{file,text,why,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count()};
        {std::lock_guard<std::mutex> lock(sessionWriter.m);sessionWriter.done.push_back(std::move(r));}
        sessionWriter.busy=false;PostMessageW(to,SessionWrittenMessage,0,0);
    };
    try{std::thread(job).detach();}catch(...){job();}   // no thread to be had: written here
}

// ---- « Onglets » 18 (lot 3): a short window folds the complete column's favourites first ----------------------------
// The geometry is src/sidebar.h FoldRows; the fades and glides src/chrome.h GridFold. Here: « Tous les favoris (N) »
// under 2 rows of tiles opens the popover of all the bookmarks (the compact « » »'s), Entrée / Espace with the focus on
// its first tile, Échap closing it with the focus back on the row; the page keeps its hole under the popover until its
// 100 ms fade has ended.
bool gridPopoverFromRow=false;
void SidePopoverWatch(){if(!chrome.sidePopJustLeft||!window)return;chrome.sidePopJustLeft=false;SetTimer(window,SidePopoverGoneTimerId,(UINT)NativeChrome::Chrome::sidePopOutMs+20,nullptr);}
void SidePopoverGone(){if(window)KillTimer(window,SidePopoverGoneTimerId);if(chrome.sidebarPopover)return;chrome.sidePopLeaving={};SidebarHoles();InvalidateChrome();}
void GridToggleCommand(){
    const bool open=!chrome.sidebarPopover;SidebarPopover(open);gridPopoverFromRow=open&&chrome.sidebarPopover;
    if(gridPopoverFromRow&&keyboardModality&&!chrome.sidePop.grid.tiles.empty()){keyboardFocus=NativeChrome::BookmarkBase;InvalidateChrome();}
}
bool GridPopoverEscape(){
    if(!gridPopoverFromRow||!chrome.side.toggleOpens)return false;
    const bool back=keyboardFocus!=0;SidebarPopover(false);gridPopoverFromRow=false;
    if(back){keyboardFocus=NativeChrome::Chrome::SidebarGridToggleId;keyboardModality=true;}
    InvalidateChrome();return true;
}
// A press elsewhere than in the popover or on its row closes it (the row's own click toggles it).
void GridPopoverClickAway(float x,float y){if(!chrome.sidebarPopover||!chrome.side.toggleOpens||chrome.PopoverOnScreen().Contains(x,y))return;if(chrome.Hit(x,y)==NativeChrome::Chrome::SidebarGridToggleId)return;SidebarPopover(false);gridPopoverFromRow=false;}

// ---- « Onglets » 3 (lot 3): a reopened tab gets its Back / Forward and its split view back ---------------------------
// Board « Proposition — QC Onglets 3 · Onglet rouvert, historique et vue partagée » (valeurs-onglets-panneau.md) and the
// coordinator's precisions: the app's own list of each tab's pages (src/tab-journal.h), in memory only (nothing written,
// nothing in a private window, no address in the log), kept with a closed tab and given back when it is reopened. Back /
// Forward (buttons, Alt+← / Alt+→, the mouse's side buttons): the engine's own pages first, then the list, by an
// address-only navigation (a form is never sent again). Clearing the history empties the lists; a page deleted from the
// history leaves them. The split view comes back with the neighbour still open in this window, on the same side with the
// same shares, when its group has room (4 sites at most) and the window is wide enough; else alone, and the pair forms
// again when the neighbour is reopened afterwards. Nothing on screen when it stays alone; the screen reader hears why.
namespace TJ=TabJournal;
bool JournalKept(){return !privateWindow&&!smoke;}
int journalXButton=0;ULONGLONG journalXButtonAt=0;
void ClosedTabKeep(ClosedTab& c,const std::shared_ptr<Tab>& t){
    if(!t)return;c.serial=t->serial;if(JournalKept())c.journal=t->journal;
    if(t->group&&splitGroups.count(t->group)){auto m=Members(t->group);auto it=std::find(m.begin(),m.end(),t);
        if(it!=m.end()&&m.size()>=2){const bool next=it+1!=m.end();const auto& n=next?*(it+1):*(it-1);
            c.wish={n->serial,TabLabel(n),next,t->weight,n->weight,(int)splitGroups[t->group]};return;}}
    c.wish=t->wish;   // reopened alone earlier: still waiting for its neighbour
}
std::shared_ptr<Tab> TabOfSerial(unsigned serial,const std::shared_ptr<Tab>& besides){
    if(!serial)return nullptr;for(auto& o:pages)if(o&&o!=besides&&!o->closed&&(o->serial==serial||o->reopenedFrom==serial))return o;return nullptr;
}
// The pair again (as a split view made from the menu: its frame, line and page zone move as usual): false without room.
bool PairAgain(const std::shared_ptr<Tab>& t,const std::shared_ptr<Tab>& n,const TJ::SplitWish& w){
    if(!t||!n)return false;
    if(n->group&&splitGroups.count(n->group)){auto m=Members(n->group);const auto o=splitGroups[n->group];
        if(m.size()>=4||!SV::Fits(SV::Extent(ContentBox(),o),SV::MinExtent(o,PageZoom()),(int)m.size()+1))return false;
        LeaveGroup(t);t->group=n->group;t->weight=w.weight;PlaceNextTo(t,n,!w.before);}
    else{const auto o=static_cast<SV::Orientation>(w.orientation);
        if(!SV::Fits(SV::Extent(ContentBox(),o),SV::MinExtent(o,PageZoom()),2))return false;
        LeaveGroup(t);const int g=nextSplitGroup++;splitGroups[g]=o;t->group=n->group=g;t->weight=w.weight;n->weight=w.neighbourWeight;n->usedAt=++useClock;PlaceNextTo(t,n,!w.before);}
    t->wish={};t->usedAt=++useClock;ApplyPages();Update();return true;
}
void ReopenedTabSettle(const ClosedTab& c){
    auto t=Active();if(!t||t->home||t->uri!=c.uri)return;
    t->reopenedFrom=c.serial;
    if(JournalKept()&&!c.journal.Empty()){t->journal=c.journal;TJ::NewEngine(t->journal);Update();}
    std::wstring said=TRF(split_announce_reopened,TabLabel(t));
    if(c.wish.neighbour){
        if(auto n=TabOfSerial(c.wish.neighbour,t))said=PairAgain(t,n,c.wish)?TRF(split_announce_reopened_pair,TabLabel(t),TabLabel(n)):TRF(split_announce_reopened_no_room,TabLabel(t));
        else{t->wish=c.wish;said=TRF(split_announce_reopened_closed,TabLabel(t),c.wish.title);}
    }
    else for(auto& o:pages){   // a tab reopened alone earlier, waiting for this one
        if(!o||o==t||o->wish.neighbour!=c.serial)continue;TJ::SplitWish w=o->wish;
        if(PairAgain(o,t,w))said=TRF(split_announce_reopened_pair,TabLabel(t),TabLabel(o));
        break;
    }
    AnnounceSplit(said);Log(L"TABS reopened: its pages and split view given back");
}
void JournalButtons(const std::shared_ptr<Tab>& t,BOOL& back,BOOL& forward){
    if(!t||!JournalKept()||t->journal.Empty()||CrashPageOn(t))return;
    if(t->journal.CanBack())back=TRUE;if(t->journal.CanForward())forward=TRUE;
}
// Back (-1) / Forward (+1) by the tab's list; false: the engine's way as before (no list, our crash page).
bool JournalStep(const std::shared_ptr<Tab>& t,int d){
    if(!t||!t->view.p||!JournalKept()||t->journal.Empty()||CrashPageOn(t))return false;
    auto& j=t->journal;const auto m=d<0?TJ::Back(j):TJ::Forward(j);
    if(m.kind==TJ::Move::None)return false;
    if(m.kind==TJ::Move::Engine){BOOL can=FALSE;if(d<0)t->view->get_CanGoBack(&can);else t->view->get_CanGoForward(&can);
        if(can&&SUCCEEDED(d<0?t->view->GoBack():t->view->GoForward()))return true;
        TJ::Cancel(j);j.want=m.index;}   // the engine has no such step after all: the list's page, by its address
    const auto uri=j.pages[m.index].uri;if(!j.pages[m.index].title.empty())t->title=j.pages[m.index].title;
    Navigate(t,uri);return true;
}
void JournalXButton(UINT button){
    journalXButton=button;journalXButtonAt=GetTickCount64();
    // Over the page, the engine takes its own side buttons; where it has no step left, the list goes on.
    auto t=Active();if(!t||!t->view.p||!JournalKept()||t->journal.Empty())return;
    BOOL can=FALSE;if(button==XBUTTON1)t->view->get_CanGoBack(&can);else t->view->get_CanGoForward(&can);
    if(!can&&(button==XBUTTON1?t->journal.CanBack():t->journal.CanForward()))PostMessageW(window,Shortcut,button==XBUTTON1?'B':'F',0);
}
// The engine starts a Back / Forward of its own where its entries are not the list's: cancelled, the list moves instead.
bool JournalStarting(const std::shared_ptr<Tab>& t,ICoreWebView2NavigationStartingEventArgs* a){
    if(!t||!a||!JournalKept())return false;
    COREWEBVIEW2_NAVIGATION_KIND kind=COREWEBVIEW2_NAVIGATION_KIND_NEW_DOCUMENT;
    {Com<ICoreWebView2NavigationStartingEventArgs3> a3;if(SUCCEEDED(a->QueryInterface(IID_ICoreWebView2NavigationStartingEventArgs3,(void**)&a3.p))&&a3.p)a3->get_NavigationKind(&kind);}
    BOOL redirected=FALSE;a->get_IsRedirected(&redirected);if(!redirected)t->journalKind=kind;
    if(kind!=COREWEBVIEW2_NAVIGATION_KIND_BACK_OR_FORWARD||!TJ::StrayEngineStep(t->journal)||t!=Active())return false;
    a->put_Cancel(TRUE);const bool forward=journalXButton==XBUTTON2&&GetTickCount64()-journalXButtonAt<1000;
    PostMessageW(window,Shortcut,forward?'F':'B',0);Log(L"TABS list: the engine's own step past the list, taken by the list");return true;
}
void JournalSourceChanged(const std::shared_ptr<Tab>& t,ICoreWebView2SourceChangedEventArgs* a){
    if(!t||!JournalKept()||t->home||t->uri.empty()||IsSandboxUri(t->uri))return;
    BOOL fresh=TRUE;if(a)a->get_IsNewDocument(&fresh);
    const auto kind=t->journalKind==COREWEBVIEW2_NAVIGATION_KIND_BACK_OR_FORWARD?TJ::Kind::BackForward:t->journalKind==COREWEBVIEW2_NAVIGATION_KIND_RELOAD?TJ::Kind::Reload:TJ::Kind::New;
    TJ::Commit(t->journal,t->uri,fresh?kind:TJ::Kind::New,!fresh);
    if(fresh)t->journalKind=COREWEBVIEW2_NAVIGATION_KIND_NEW_DOCUMENT;
}
void JournalTitle(const std::shared_ptr<Tab>& t){if(t&&JournalKept())TJ::Title(t->journal,t->uri,t->title);}
void JournalClearAll(){for(auto& t:pages)if(t)TJ::Clear(t->journal);for(auto& c:closedTabs)c.journal={};if(auto t=Active())Update();}
void JournalForgetUrl(const std::wstring& url,bool host){
    for(auto& t:pages){if(!t)continue;if(host)TJ::ForgetIf(t->journal,[&](const std::wstring& u){return BareDomain(u)==url;});else TJ::Forget(t->journal,url);}
    for(auto& c:closedTabs){if(host)TJ::ForgetIf(c.journal,[&](const std::wstring& u){return BareDomain(u)==url;});else TJ::Forget(c.journal,url);}
    if(Active())Update();
}
