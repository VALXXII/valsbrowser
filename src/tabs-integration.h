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

