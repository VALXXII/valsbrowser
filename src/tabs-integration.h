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
    contextToast.SetTip([](RECT r,const std::wstring& text){if(!chromeTip.Window())return;if(text.empty()){chromeTip.Hide();return;}RECT bounds=NativeChrome::TooltipPlacement::VisibleRect(window);const RECT above=contextToast.TipAbove();chromeTip.Hover(TipContent(text.c_str()),r,&bounds,IsRectEmpty(&above)?nullptr:&above);});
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
    if(contextToast.Visible(id)||contextToast.Queued(id)){contextToast.Hide(id);tabsToastCleared=id;}   // that card only, wherever it is in the stack
    else if(tabsToastShown.id==id)tabsToastCleared=id;   // host tests: no toast window
}

// ---- Point 13: the close question says what really happens to the window's tabs ------------------------------------
// Another window of the profile still open: this window's session is removed at its close (WindowSessions::Release);
// the profile's last window: they come back at the next start only with « Rouvrir les onglets » on (« Effacer en
// quittant » keeps the session file: WipeLocalTraceFiles erases the history, the downloads list and the log only).
// Not reopened and « Effacer en quittant » on: the history is erased at this very close (ClearOnExitAndClose), so their
// pages are not in it either. Never Ctrl+Maj+T: the closed tabs list is the window's own and goes with it.
int CloseWindowNote(){
    const bool reopenAtStart=settings.restoreTabs&&(windowId.empty()||!WindowSessions::OthersOpen(dataDir,windowId));
    return reopenAtStart?1:settings.clearOnExit?2:0;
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
// change itself is not animated (no design).
constexpr double LayoutDrawersWaitMs=600;
double layoutDrawersSince=0;bool layoutDrawersKeep=false;
// A drawer on screen, open or leaving (the Son drawer is no longer Visible() during its exit: its window is).
bool LayoutDrawersOut(bool keepSettings){
    return downloadDrawer.Visible()||historyDrawer.Visible()||bookmarksDrawer.Visible()||(!keepSettings&&settingsDrawer.Visible())||audioPanel.Docked()||
        (audioPanel.Window()&&IsWindowVisible(audioPanel.Window())&&!audioPanel.Visible());}
// The switch as Change::TabsPosition makes it (src/main.cpp SettingChanged).
void SwitchLayoutNow(bool keep){
    keepSettingsAcrossLayout=keep&&settingsDrawer.Open();ApplyLayout();keepSettingsAcrossLayout=false;if(window&&chrome.sidebar)Layout();if(keep&&settingsDrawer.Open())settingsDrawer.Relaid();}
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
