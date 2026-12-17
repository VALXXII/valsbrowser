// Tabs: the host behaviours fixed by the quality review of 16/12/2026, zone « Onglets » (points 2, 7, 8, 9, 10, 15, 20;
// Fenêtres 26 with point 10). Included at the end of src/main.cpp, after src/profile-workspace.h: every global it uses
// exists there; src/main.cpp only calls in (its declarations: the « Onglets » line near the layout's).
#pragma once

// ---- What the zone said and showed last --------------------------------------------------------------------------------
// Host tests have no screen-reader listener and no toast window: they read these (one record each, nothing else kept).
struct TabsSaid { std::wstring text, activity; } tabsSaid;
struct TabsToastShown { std::wstring id; std::function<void(bool)> done; } tabsToastShown;
void TabsAnnounce(long long key,const std::wstring& text,const wchar_t* activity){tabsSaid={text,activity};accessibility.Notify(key,text.c_str(),activity);}
void TabsToast(NativeChrome::ContextToast::Spec spec,std::function<void(bool)> done){tabsToastShown={spec.automationId,done};contextToast.Show(std::move(spec),PageScreenRect(),std::move(done));}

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

