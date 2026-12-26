#pragma once
// The toolbar icons whose small window opens when the pointer rests on them (src/hover-open.h, one driver each): the icon on
// screen, what forbids it, Échap, and the change from one icon to the next (one frame that changes:
// src/popover-morph.h). Each window describes itself (IconHover) and is attached with AttachIconHover
// (src/downloads-hover.h). Included by src/main.cpp after the surfaces it looks at.
struct IconHover{
    int id=0; UINT_PTR timer=0; const wchar_t* log=L"";   // the icon (Chrome region), its timer on the window, its name in the log
    std::function<bool(RECT&)> shown;       // its small window is on screen: its frame there
    std::function<bool()> atHover,busy;     // open since a hover and not kept since; a drag or a menu of it goes on
    std::function<void()> open,close;       // open it at hover; close it, the keyboard left where it is
    std::function<NativeChrome::PopoverMorph::Leaving()> leave;   // what it shows and where, for the window that takes its place
    NativeChrome::HoverOpen::Driver driver{};
};
std::vector<std::unique_ptr<IconHover>> iconHovers;
// The pointer (screen) on the icon, with nothing over it; `r`: the icon on screen. Never brings a hidden panel
// (RegionScreen would, in Mode Focus).
bool HoverIconAt(int id,POINT sp,RECT& r){
    r={};if(!window)return false;
    for(auto& region:chrome.regions)if(region.id==id){r=ChromePx(region.rect);MapWindowPoints(window,nullptr,reinterpret_cast<POINT*>(&r),2);break;}
    if(IsRectEmpty(&r))return false;
    POINT c=sp;ScreenToClient(window,&c);const float d=GetDpiForWindow(window)/96.f;
    return chrome.Hit(c.x/d,c.y/d)==id&&GetAncestor(WindowFromPoint(sp),GA_ROOT)==window;
}
// The icon's own window, or another icon's that is only there since a hover: this one may take its place.
bool HoverLatchFree(int id){
    if(!chrome.latched||chrome.latched==id)return true;
    for(auto& i:iconHovers)if(i->id==chrome.latched)return i->atHover()&&!i->busy();
    return false;
}
// Browser in front: its own window, or one of the cards that stay on screen beside the page (« Nouveautés », the update's, the
// notifications), which takes the front once clicked or reached with F6 and keeps it. A drawer, a dialog or the welcome
// visit takes that place too: not those.
bool IconHoverFront(){
    const HWND front=GetForegroundWindow();
    return front&&(front==window||front==notesCard.Window()||front==UpdateToastWindow()||contextToast.Owns(front));
}
// Browser in front, nothing pressed, dragged or open besides these small windows and those cards.
bool IconHoverAllowed(int id){
    if(halted||smoke||splitTest||windowClosing||WorkspaceParked()||!IconHoverFront()||!IsWindowEnabled(window)||IsIconic(window))return false;
    if(!HoverLatchFree(id)||chrome.bandOpen||chrome.sidebarPopover||chrome.profileButton.open)return false;
    if(downloadDrawer.Visible()||settingsDrawer.Visible()||historyDrawer.Visible()||bookmarksDrawer.Visible()||audioPanel.Visible())return false;
    if(contextMenu.Open()||profileMenu.Open()||profileDialog.Open()||suggestions.Visible()||bookmarkPopover.Visible()||folderPicker.Visible()||originPrompt.Visible()||modal.Visible())return false;
    return !tabDrag.tab&&bandDrag.index<0&&!outerDrag.active&&!sepDrag.active&&!SidebarEdgeDragging();
}
// Around the opening of the window of icon `id` (ShowDownloads, ShowLatestPages): what another one, only there since a
// hover, shows (the frame changes from it to this one; none: it opens as usual); then the others close, under it.
std::optional<NativeChrome::PopoverMorph::Leaving> IconHoverLeaving(int id){for(auto& i:iconHovers)if(i->id!=id&&i->atHover()&&!i->busy())return i->leave();return std::nullopt;}
void IconHoverTaken(int id){RECT r{};for(auto& i:iconHovers)if(i->id!=id&&i->shown(r))i->close();}
void IconHoverUpdate(){for(auto& i:iconHovers)i->driver.Update();}
bool IconHoverTimer(WPARAM timer){for(auto& i:iconHovers)if(i->driver.Timer(timer))return true;return false;}
void IconHoverPressed(int id){for(auto& i:iconHovers)if(i->id==id)i->driver.Pressed();}
bool IconHoverWaiting(int id){for(auto& i:iconHovers)if(i->id==id)return i->driver.Waiting();return false;}
IconHover* IconHoverOpen(){for(auto& i:iconHovers)if(i->atHover()&&!i->busy())return i.get();return nullptr;}
// Échap, asked before every other use of the key (the message loop, the page's and the chat's keyboards): true when it is
// ours. The window open at hover closes, the keyboard stays where it is. A drag of a file reads its own Échap.
bool IconHoverEscape(UINT key,bool repeat){
    if(key!=VK_ESCAPE||GetKeyState(VK_CONTROL)<0||GetKeyState(VK_MENU)<0||GetKeyState(VK_SHIFT)<0)return false;
    static NativeChrome::HoverOpen::EscapeKey escape;using Answer=NativeChrome::HoverOpen::EscapeKey::Answer;
    const Answer answer=escape.Down(repeat,IconHoverOpen()!=nullptr);
    if(answer==Answer::Close)Defer([]{   // never from inside the page's own key event
        auto* open=halted?nullptr:IconHoverOpen();if(!open)return;
        for(auto& i:iconHovers)i->driver.Dismissed();   // a neighbour about to open does not take its place either
        open->close();Log(std::wstring(open->log)+L" open at hover, closed by Escape");});
    return answer!=Answer::Leave;
}
void AttachIconHover(IconHover icon){
    iconHovers.push_back(std::make_unique<IconHover>(std::move(icon)));IconHover* const self=iconHovers.back().get();
    NativeChrome::HoverOpen::Driver::Hooks hooks;
    hooks.icon=[self](POINT p,RECT& r){return HoverIconAt(self->id,p,r);};
    hooks.window=[self](RECT& r){r={};return self->shown(r);};
    hooks.atHover=self->atHover;
    hooks.allowed=[self]{return IconHoverAllowed(self->id);};
    hooks.hold=self->busy;
    hooks.open=[self]{ChromeTipHide();self->open();ChromeTipMenuSync();Log(std::wstring(self->log)+L" opened at hover");};   // the icon's tooltip never over it
    hooks.close=[self]{
        for(auto& i:iconHovers)if(i.get()!=self&&i->driver.Waiting())return;   // the pointer waits on a neighbour: that one takes its place, never a gap between the two
        self->close();Log(std::wstring(self->log)+L" closed at hover");};
    hooks.passing=[self]{for(auto& i:iconHovers)if(i.get()!=self&&i->atHover()&&i->driver.Travelling())return true;return false;};
    self->driver.Attach(window,self->timer,std::move(hooks));
}
