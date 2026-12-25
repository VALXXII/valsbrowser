#pragma once
// The Downloads popover opens when the pointer rests on its icon (ticket 251): src/hover-open.h with this window's icon,
// popover and conditions. Included by src/main.cpp after the surfaces it looks at. Nothing of the rules is here.
//
// The pointer (screen) on the Downloads icon, with nothing over it; `r`: the icon on screen. Never brings a hidden panel
// (RegionScreen would, in Mode Focus).
bool DownloadsIconAt(POINT sp,RECT& r){
    r={};if(!window)return false;
    for(auto& region:chrome.regions)if(region.id=='D'){r=ChromePx(region.rect);MapWindowPoints(window,nullptr,reinterpret_cast<POINT*>(&r),2);break;}
    if(IsRectEmpty(&r))return false;
    POINT c=sp;ScreenToClient(window,&c);const float d=GetDpiForWindow(window)/96.f;
    return chrome.Hit(c.x/d,c.y/d)=='D'&&GetAncestor(WindowFromPoint(sp),GA_ROOT)==window;
}
// Browser in front (its own window: a drawer, a dialog or the welcome visit takes that place), nothing pressed, dragged or
// open besides the popover itself.
bool DownloadsHoverAllowed(){
    if(halted||smoke||splitTest||windowClosing||WorkspaceParked()||GetForegroundWindow()!=window||!IsWindowEnabled(window)||IsIconic(window))return false;
    if((chrome.latched&&chrome.latched!='D')||chrome.bandOpen||chrome.sidebarPopover||chrome.profileButton.open)return false;
    if(downloadDrawer.Visible()||settingsDrawer.Visible()||historyDrawer.Visible()||bookmarksDrawer.Visible()||audioPanel.Visible())return false;
    if(contextMenu.Open()||profileMenu.Open()||profileDialog.Open()||suggestions.Visible()||bookmarkPopover.Visible()||folderPicker.Visible()||originPrompt.Visible()||modal.Visible())return false;
    return !tabDrag.tab&&bandDrag.index<0&&!outerDrag.active&&!sepDrag.active&&!SidebarEdgeDragging();
}
bool DownloadsHoverWaiting(){return downloadsHover.Waiting();}
// Échap, asked before every other use of the key (the message loop, the page's and the chat's keyboards): true when it is
// ours. The popover open at hover closes, the keyboard stays where it is. A drag of a file reads its own Échap.
bool DownloadsHoverEscape(UINT key,bool repeat){
    if(key!=VK_ESCAPE||GetKeyState(VK_CONTROL)<0||GetKeyState(VK_MENU)<0||GetKeyState(VK_SHIFT)<0)return false;
    static NativeChrome::HoverOpen::EscapeKey escape;using Answer=NativeChrome::HoverOpen::EscapeKey::Answer;
    const Answer answer=escape.Down(repeat,downloadPanel.AtHover()&&!downloadPanel.Busy());
    if(answer==Answer::Close)Defer([]{   // never from inside the page's own key event
        if(halted||!downloadPanel.AtHover()||downloadPanel.Busy())return;
        downloadsHover.Dismissed();downloadPanel.Hide(false);Log(L"DOWNLOADS open at hover, closed by Escape");});
    return answer!=Answer::Leave;
}
void AttachDownloadsHover(){
    NativeChrome::HoverOpen::Driver::Hooks hooks;
    hooks.icon=[](POINT p,RECT& r){return DownloadsIconAt(p,r);};
    hooks.window=[](RECT& r){r={};return downloadPanel.Visible()&&GetWindowRect(downloadPanel.Window(),&r)!=FALSE;};
    hooks.atHover=[]{return downloadPanel.AtHover();};
    hooks.allowed=[]{return DownloadsHoverAllowed();};
    hooks.hold=[]{return downloadPanel.Busy();};
    hooks.open=[]{ChromeTipHide();ShowDownloads(true);ChromeTipMenuSync();Log(L"DOWNLOADS opened at hover");};   // the icon's tooltip never over it
    hooks.close=[]{downloadPanel.Hide(false);Log(L"DOWNLOADS closed at hover");};
    downloadsHover.Attach(window,DownloadsHoverTimerId,std::move(hooks));
}
