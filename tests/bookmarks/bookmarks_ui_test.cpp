// Bookmarks in the real chrome (no WebView2): the production window procedure, store,
// popover, toast, drawer and native menus run on this thread, with demo data only
// (never a personal profile). A real UI Automation client on a second thread reads
// what Narrator or NVDA would. Every surface is also rendered to PNG for review in
// build/bookmarks-ui-qa.
//  1. Band geometry at 1180 and 560 DIP (Paper: 6 DIP padding, 2 DIP gaps, 160 cap,
//     96 floor, » reserved), unique hit regions, page top 81 / 121.
//  2. Offscreen renders at 96/144/192 DPI: rest, hover, folder open, 560 overflow,
//     empty "Toujours" band; hairline under the chrome.
//  3. UIA: "Barre de favoris" toolbar, bookmark buttons, folder ExpandCollapse,
//     star Toggle, native menus as Menu/MenuItem (submenu expand, Escape returns to
//     the folder), the Favoris drawer List with levels, popover named fields.
//  4. Interactions: Ctrl+D path, popover invalid address (red text) then valid,
//     keyboard roving and Ctrl+Maj+→ move, drag reorder, delete + toast + undo,
//     duplicate, restart (file written then read back), damaged file recovery.
#ifndef BROWSER_MAIN_HOST_TESTS   // tests/main-host/main_host_tests.cpp includes src/main.cpp once for several tests
#include "../../src/main.cpp"
#endif
#include <uiautomationclient.h>
#include <atomic>
#include <cstdio>
#include <thread>

static int failures=0;
static void Expect(bool ok,const char* what){if(!ok){std::fprintf(stderr,"FAIL: %s\n",what);++failures;}else std::printf("ok   %s\n",what);}
constexpr UINT RunMessage=WM_APP+60,PostRunMessage=WM_APP+61;
static HWND helper=nullptr;static DWORD uiThread=0;static std::wstring out;
static LRESULT CALLBACK HelperProc(HWND h,UINT msg,WPARAM w,LPARAM l){
    if(msg==RunMessage){(*reinterpret_cast<std::function<void()>*>(l))();return 0;}
    if(msg==PostRunMessage){auto* f=reinterpret_cast<std::function<void()>*>(l);(*f)();delete f;return 0;}
    return DefWindowProcW(h,msg,w,l);
}
static void OnUi(std::function<void()> f){SendMessageW(helper,RunMessage,0,(LPARAM)&f);}
static void Later(std::function<void()> f){PostMessageW(helper,PostRunMessage,0,(LPARAM)new std::function<void()>(std::move(f)));}
template<class F> static bool WaitFor(F condition,int ms=4000){for(int waited=0;waited<ms;waited+=20){if(condition())return true;Sleep(20);}return condition();}

// ---- Window capture (PrintWindow, full content) -> PNG ----------------------------
static bool Capture(HWND h,const std::wstring& name){
    // Capture the settled surface, rather than a blurred menu's entrance frame.
    // This runs on the UI thread, so explicitly advance its frame after waiting.
    Sleep(700);
    bookmarksDrawer.Frame(NativeChrome::Motion::Now());
    wchar_t className[80]{};GetClassNameW(h,className,80);
    if(std::wstring(className)==L"LisiereContextMenu"||std::wstring(className)==L"LisiereBookmarkPopover")SendMessageW(h,WM_TIMER,1,0);
    RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);
    RECT r{};if(!h||!GetWindowRect(h,&r))return false;const int w=r.right-r.left,hh=r.bottom-r.top;if(w<=0||hh<=0)return false;
    HDC screen=GetDC(nullptr),dc=CreateCompatibleDC(screen);BITMAPINFO info{};info.bmiHeader.biSize=sizeof(info.bmiHeader);info.bmiHeader.biWidth=w;info.bmiHeader.biHeight=-hh;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
    void* bits=nullptr;HBITMAP bmp=CreateDIBSection(screen,&info,DIB_RGB_COLORS,&bits,nullptr,0);auto old=SelectObject(dc,bmp);
    BOOL ok=PrintWindow(h,dc,2/*PW_RENDERFULLCONTENT*/);SelectObject(dc,old);
    bool saved=false;
    if(ok){IWICImagingFactory* wic=nullptr;IWICBitmap* bitmap=nullptr;IWICStream* stream=nullptr;IWICBitmapEncoder* enc=nullptr;IWICBitmapFrameEncode* frame=nullptr;
        if(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wic)))&&SUCCEEDED(wic->CreateBitmapFromHBITMAP(bmp,nullptr,WICBitmapIgnoreAlpha,&bitmap))&&
           SUCCEEDED(wic->CreateStream(&stream))&&SUCCEEDED(stream->InitializeFromFilename((out+L"\\"+name+L".png").c_str(),GENERIC_WRITE))&&SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng,nullptr,&enc))&&
           SUCCEEDED(enc->Initialize(stream,WICBitmapEncoderNoCache))&&SUCCEEDED(enc->CreateNewFrame(&frame,nullptr))&&SUCCEEDED(frame->Initialize(nullptr))&&SUCCEEDED(frame->WriteSource(bitmap,nullptr))&&SUCCEEDED(frame->Commit())&&SUCCEEDED(enc->Commit()))saved=true;
        if(frame)frame->Release();if(enc)enc->Release();if(stream)stream->Release();if(bitmap)bitmap->Release();if(wic)wic->Release();}
    DeleteObject(bmp);DeleteDC(dc);ReleaseDC(nullptr,screen);
    std::wprintf(L"     png %ls %ls\n",name.c_str(),saved?L"":L"(capture failed)");return saved;
}

// ---- Demo data (explicit QA profile only) ----------------------------------------
static BM::Id demoPaper,veille,maquettes,projet,lemonde;
static void Seed(){
    bookmarks=BM::Store{};const std::int64_t t=1794100000000;
    demoPaper=bookmarks.Add(BM::BarRoot,BM::End,L"Paper",L"https://paper.design/",t);
    veille=bookmarks.AddFolder(BM::BarRoot,BM::End,L"Veille",t);
    bookmarks.Add(veille,BM::End,L"Le Monde — International",L"https://www.lemonde.fr/international/",t);
    bookmarks.Add(veille,BM::End,L"MDN Web Docs",L"https://developer.mozilla.org/",t);
    maquettes=bookmarks.AddFolder(veille,BM::End,L"Maquettes",t);
    bookmarks.Add(maquettes,BM::End,L"Mobbin",L"https://mobbin.com/",t);bookmarks.Add(maquettes,BM::End,L"Luma",L"https://lu.ma/",t);
    bookmarks.Add(BM::BarRoot,BM::End,L"GitHub · ValXXII/Browser",L"https://github.com/ValXXII/Browser",t);
    projet=bookmarks.AddFolder(BM::BarRoot,BM::End,L"Projet Lisière",t);
    for(auto* n:{L"Cahier des charges",L"Maquette v3",L"Notes de réunion"})bookmarks.Add(projet,BM::End,n,L"file:///C:/demo/"+std::wstring(n)+L".html",t);
    lemonde=bookmarks.Add(BM::BarRoot,BM::End,L"Le Monde",L"https://www.lemonde.fr/",t);
    bookmarks.Add(BM::BarRoot,BM::End,L"MDN Web Docs",L"https://developer.mozilla.org/fr/",t);
    bookmarks.Add(BM::BarRoot,BM::End,L"Mobbin",L"https://mobbin.com/",t);
    bookmarks.Add(BM::BarRoot,BM::End,L"France Culture",L"https://www.radiofrance.fr/franceculture",t);
    bookmarks.Add(BM::OtherRoot,BM::End,L"Wikipédia",L"https://fr.wikipedia.org/",t);
    bookmarks.Add(BM::OtherRoot,BM::End,L"",L"https://example.com/sans-titre",t);
}
static void Resize(int dip){SetWindowPos(window,nullptr,0,0,S((float)dip),S(815),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);Layout();}

// ---- UI-thread checks: geometry and offscreen renders -------------------------------
static void Geometry(){
    Resize(1180);namespace L=BookmarksBar::Layout;
    Expect(chrome.bandShown&&chrome.ContentTop()==121,"band shown, page at 121 DIP");
    const auto& b=chrome.band;bool gaps=true,caps=true;
    for(int i=0;i<b.visible;++i){if(b.width[i]>L::maxItem+.5f)caps=false;if(i&&std::fabs(b.left[i]-(b.left[i-1]+b.width[i-1]+L::gap))>.5f)gaps=false;}
    Expect(b.visible>0&&std::fabs(b.left[0]-6)<.5f,"first band item at x=6, aligned with Précédent");
    Expect(gaps,"items 2 DIP apart (Paper band gap)");Expect(caps,"no item wider than 160 DIP");
    // Every point of the chrome reaches at most one region.
    bool unique=true;for(float y=2;y<chrome.ContentTop();y+=2)for(float x=1;x<chrome.width;x+=3){int n=0;for(auto& r:chrome.regions)if(x>=r.rect.left&&x<r.rect.right&&y>=r.rect.top&&y<r.rect.bottom&&r.id!='I'&&!NativeChrome::IsClose(r.id))++n;if(n>1){unique=false;break;}}
    Expect(unique,"no overlapping hit regions at 1180 DIP");
    const D2D1_RECT_F* star=nullptr,*copy=nullptr,*reload=nullptr;for(auto& r:chrome.regions){if(r.id=='K')star=&r.rect;if(r.id=='C')copy=&r.rect;if(r.id=='R')reload=&r.rect;}
    Expect(star&&star->right<=chrome.bar.right-4+.1f&&copy&&chrome.edit.right<=copy->left-10+.1f,"star inside the field after Copy; text stops 10 DIP before Copy");
    Expect(reload&&reload->right<=chrome.bar.left,"Reload/Stop only outside the field, before the address");
    Resize(560);
    Expect(chrome.band.overflow&&chrome.band.visible<(int)chrome.bandItems.size()&&std::fabs(chrome.band.overflowLeft-(560-6-32))<.5f,"560 DIP: overflow button pinned at 522");
    bool floor=true;for(int i=0;i<chrome.band.visible;++i)if(chrome.band.width[i]+.5f<std::min(L::minItem,L::Natural(chrome.BandTitleWidth(chrome.bandItems[i]),chrome.bandItems[i].folder)))floor=false;
    Expect(floor,"560 DIP: titles shrink to the 96 DIP floor, never below");
    bool inside=true;for(auto& r:chrome.regions)if(r.rect.right>560-6+.5f&&r.id!='X'&&r.id!='S'&&r.id!='M'&&r.id!='m')inside=false;
    Expect(inside,"560 DIP: nothing past the 6 DIP right margin");
    std::printf("     560 DIP: address text width %.0f DIP, %d of %d items visible\n",chrome.edit.right-chrome.edit.left,chrome.band.visible,(int)chrome.bandItems.size());
    Expect(chrome.edit.right-chrome.edit.left>=190,"560 DIP: the address keeps at least 190 DIP of text");
    unique=true;for(float y=2;y<chrome.ContentTop();y+=2)for(float x=1;x<chrome.width;x+=2){int n=0;for(auto& r:chrome.regions)if(x>=r.rect.left&&x<r.rect.right&&y>=r.rect.top&&y<r.rect.bottom&&r.id!='I'&&!NativeChrome::IsClose(r.id))++n;if(n>1){unique=false;break;}}
    Expect(unique,"no overlapping hit regions at 560 DIP");
    Resize(1180);
}
static void Renders(){
    // Offscreen, same band data as the window.
    for(UINT dpi:{96u,144u,192u})for(int width:{1180,560}){
        NativeChrome::Chrome c;if(FAILED(c.InitOffscreen(base,dpi,(float)width,121))){Expect(false,"offscreen chrome");continue;}
        c.bandShown=true;c.bandItems=chrome.bandItems;c.bandButtonForced=chrome.bandButtonForced;c.starred=true;c.address=AddressBar::Describe(L"https://www.lemonde.fr/international/");
        NativeChrome::Motion::State m(false);c.SetMotion(&m);
        std::vector<std::wstring> titles{L"Le Monde — International",L"Paper"};
        auto name=[&](const wchar_t* s){return out+L"\\band-"+s+L"-"+std::to_wstring(width)+L"-"+std::to_wstring(dpi)+L".png";};
        c.Paint(titles,0,L"",false,0,0);c.SavePng(name(L"rest").c_str());
        const UINT32 hair=c.SurfacePixel(300,120.5f)&0xff,canvas=c.SurfacePixel(300,118)&0xff;
        if(width==1180&&dpi==96){Expect(hair>=26&&hair<=29&&canvas==23,"1 DIP #FFFFFF05 hairline at the chrome's lower edge (y=120)");}
        m.SetInteraction(NativeChrome::BookmarkBase+2,0,NativeChrome::Motion::Now()-std::chrono::milliseconds(500));
        c.Paint(titles,0,L"",false,NativeChrome::BookmarkBase+2,0,nullptr,NativeChrome::Motion::Now()+std::chrono::milliseconds(400));c.SavePng(name(L"hover").c_str());
        if(width==1180&&dpi==96){const auto r=c.BandRect(2);Expect((c.SurfacePixel(r.left+3,r.top+3)&0xff)==51,"hovered item: Ghost #333333, radius 6");}
        c.bandOpen=NativeChrome::BookmarkBase+1;m.ClearInteractions();c.keyboardModality=true;
        c.Paint(titles,0,L"",false,0,NativeChrome::BookmarkBase+1);c.SavePng(name(L"folder-open").c_str());c.bandOpen=0;
        if(width==1180){c.bandItems.clear();c.bandButtonForced=false;c.Paint(titles,0,L"",false,0,0);c.SavePng(name(L"empty-always").c_str());}
    }
    {NativeChrome::Chrome c;c.InitOffscreen(base,96,1180,84);std::vector<std::wstring> titles{L"Accueil"};c.Paint(titles,0,L"",false,0,0);c.SavePng((out+L"\\chrome-no-band-1180-96.png").c_str());
        Expect((c.SurfacePixel(300,80.5f)&0xff)>=26&&(c.SurfacePixel(300,82)&0xff)==23,"without the band the hairline sits at y=80, page edge 81");}
}

// ---- UIA client --------------------------------------------------------------------
static const CLSID ClsidUIAutomation8={0xe22ad333,0xb25f,0x460c,{0x83,0xd0,0x05,0x81,0x10,0x73,0x95,0xc9}};
static IUIAutomation* uia=nullptr;
static std::wstring Str(BSTR b){std::wstring s=b?b:L"";SysFreeString(b);return s;}
static std::wstring Name(IUIAutomationElement* e){BSTR b=nullptr;e->get_CurrentName(&b);return Str(b);}
static std::wstring Aid(IUIAutomationElement* e){BSTR b=nullptr;e->get_CurrentAutomationId(&b);return Str(b);}
static CONTROLTYPEID Type(IUIAutomationElement* e){CONTROLTYPEID t=0;e->get_CurrentControlType(&t);return t;}
struct El{IUIAutomationElement* e;std::wstring name,parent;CONTROLTYPEID type;};
static void Walk(IUIAutomationTreeWalker* w,IUIAutomationElement* p,std::wstring pn,std::vector<El>& outv,int depth=0){
    IUIAutomationElement* c=nullptr;w->GetFirstChildElement(p,&c);
    while(c&&depth<8&&outv.size()<400){outv.push_back({c,Name(c),pn,Type(c)});Walk(w,c,outv.back().name,outv,depth+1);IUIAutomationElement* n=nullptr;w->GetNextSiblingElement(c,&n);c=n;}
}
static std::vector<El> Tree(HWND h){std::vector<El> v;IUIAutomationElement* root=nullptr;IUIAutomationTreeWalker* w=nullptr;if(FAILED(uia->ElementFromHandle(h,&root))||!root)return v;uia->get_ControlViewWalker(&w);Walk(w,root,L"<root>",v);w->Release();root->Release();return v;}
static void Free(std::vector<El>& v){for(auto& i:v)i.e->Release();v.clear();}
static int ExpandState(IUIAutomationElement* e){IUIAutomationExpandCollapsePattern* p=nullptr;ExpandCollapseState s=ExpandCollapseState_LeafNode;if(SUCCEEDED(e->GetCurrentPatternAs(UIA_ExpandCollapsePatternId,__uuidof(IUIAutomationExpandCollapsePattern),(void**)&p))&&p){p->get_CurrentExpandCollapseState(&s);p->Release();return s==ExpandCollapseState_Expanded?2:1;}return 0;}
static bool Expand(IUIAutomationElement* e){IUIAutomationExpandCollapsePattern* p=nullptr;HRESULT hr=E_FAIL;if(SUCCEEDED(e->GetCurrentPatternAs(UIA_ExpandCollapsePatternId,__uuidof(IUIAutomationExpandCollapsePattern),(void**)&p))&&p){hr=p->Expand();p->Release();}return SUCCEEDED(hr);}
static int Toggle(IUIAutomationElement* e){IUIAutomationTogglePattern* p=nullptr;ToggleState s=ToggleState_Indeterminate;if(SUCCEEDED(e->GetCurrentPatternAs(UIA_TogglePatternId,__uuidof(IUIAutomationTogglePattern),(void**)&p))&&p){p->get_CurrentToggleState(&s);p->Release();return s==ToggleState_On?2:1;}return 0;}
static int IntProp(IUIAutomationElement* e,PROPERTYID id){VARIANT v;VariantInit(&v);int r=0;if(SUCCEEDED(e->GetCurrentPropertyValue(id,&v))&&v.vt==VT_I4)r=v.lVal;VariantClear(&v);return r;}
static bool Offscreen(IUIAutomationElement* e){BOOL b=FALSE;e->get_CurrentIsOffscreen(&b);return b!=FALSE;}
struct NotificationHandler final:IUIAutomationNotificationEventHandler{
    std::atomic<long> refs{1};CRITICAL_SECTION lock;std::vector<std::wstring> texts;NotificationHandler(){InitializeCriticalSection(&lock);}~NotificationHandler(){DeleteCriticalSection(&lock);}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** o)override{if(iid==__uuidof(IUnknown)||iid==__uuidof(IUIAutomationNotificationEventHandler)){*o=this;AddRef();return S_OK;}*o=nullptr;return E_NOINTERFACE;}
    ULONG STDMETHODCALLTYPE AddRef()override{return ++refs;}ULONG STDMETHODCALLTYPE Release()override{const long r=--refs;if(!r)delete this;return r;}
    HRESULT STDMETHODCALLTYPE HandleNotificationEvent(IUIAutomationElement*,NotificationKind,NotificationProcessing,BSTR d,BSTR)override{EnterCriticalSection(&lock);texts.push_back(d?d:L"");LeaveCriticalSection(&lock);return S_OK;}
    bool Has(const std::wstring& s){EnterCriticalSection(&lock);bool f=false;for(auto& t:texts)if(t.find(s)!=std::wstring::npos)f=true;LeaveCriticalSection(&lock);return f;}
};

// The listener lives on the heap and goes with its last reference: UIA's own worker threads may still hold it and call it
// after RemoveNotificationEventHandler and after Client() returned (a stack object there was read from a finished thread's
// stack: 0xC0000005 inside combase, later in Interactions, at random).
static void Client(){
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    if(FAILED(CoCreateInstance(ClsidUIAutomation8,nullptr,CLSCTX_INPROC_SERVER,__uuidof(IUIAutomation),(void**)&uia))){Expect(false,"UIA client");PostThreadMessageW(uiThread,WM_QUIT,0,0);return;}
    IUIAutomation5* uia5=nullptr;uia->QueryInterface(__uuidof(IUIAutomation5),(void**)&uia5);NotificationHandler* note=new NotificationHandler;IUIAutomationElement* root=nullptr;uia->ElementFromHandle(window,&root);
    // Register before exercising the controls: UIA installs remote event listeners asynchronously.
    if(uia5&&root)Expect(SUCCEEDED(uia5->AddNotificationEventHandler(root,TreeScope_Subtree,nullptr,note)),"notification listener registered");

    // 1. The band and the star.
    auto items=Tree(window);
    IUIAutomationElement* band=nullptr;for(auto& i:items)if(i.name==L"Barre de favoris"&&i.type==UIA_ToolBarControlTypeId)band=i.e;
    Expect(band!=nullptr,"« Barre de favoris » toolbar exposed");
    std::vector<El*> kids;for(auto& i:items)if(i.parent==L"Barre de favoris")kids.push_back(&i);
    size_t barCount=0;OnUi([&]{barCount=bookmarks.Root(BM::BarRoot).children.size();});
    Expect(kids.size()==barCount+1,"one button per bar bookmark, plus the » button");
    if(!kids.empty())Expect(kids[0]->name==L"Paper"&&Aid(kids[0]->e)==L"Bookmark."+std::to_wstring(demoPaper)&&IntProp(kids[0]->e,UIA_PositionInSetPropertyId)==1,"bookmark button: name = title, AutomationId Bookmark.<id>, position 1");
    IUIAutomationElement* veilleEl=nullptr;for(auto* k:kids)if(k->name==L"Veille")veilleEl=k->e;
    Expect(veilleEl&&ExpandState(veilleEl)==1,"folder button: ExpandCollapse, collapsed");
    IUIAutomationElement* star=nullptr;for(auto& i:items)if(Aid(i.e)==L"Bookmark.Star")star=i.e;
    Expect(star&&Name(star)==L"Modifier le favori"&&Toggle(star)==2,"star: « Modifier le favori », Toggle On on a bookmarked page");
    Free(items);

    // 2. Folder menu through UIA: Menu + MenuItems, submenu expand, Escape returns to the folder.
    items=Tree(window);for(auto& i:items)if(i.name==L"Veille"&&i.parent==L"Barre de favoris")veilleEl=i.e;
    if(veilleEl)Expand(veilleEl);
    Expect(WaitFor([]{int d=0;OnUi([&]{d=contextMenu.Depth();});return d==1;}),"Expand opens the folder's native menu");
    HWND menu=nullptr;OnUi([&]{menu=contextMenu.LevelWindow(0);});
    {auto m=Tree(menu);IUIAutomationElement* list=nullptr;std::vector<std::wstring> rows;IUIAutomationElement* sub=nullptr;
        for(auto& i:m){if(i.type==UIA_MenuControlTypeId)list=i.e;if(i.type==UIA_MenuItemControlTypeId){rows.push_back(i.name);if(i.name==L"Maquettes")sub=i.e;}}
        Expect(list!=nullptr,"menu exposed as Menu");
        Expect(rows.size()==4&&rows[0]==L"Ouvrir les 4 favoris"&&rows[1]==L"Le Monde — International"&&rows[3]==L"Maquettes","MenuItems in folder order, « Ouvrir les 4 favoris » first");
        OnUi([&]{Capture(menu,L"menu-folder");});
        Expect(sub&&ExpandState(sub)==1,"subfolder row: ExpandCollapse collapsed");
        if(sub)Expand(sub);
        Expect(WaitFor([]{int d=0;OnUi([&]{d=contextMenu.Depth();});return d==2;}),"Expand on a submenu row opens it");
        HWND child=nullptr;OnUi([&]{child=contextMenu.LevelWindow(1);});
        auto c=Tree(child);std::vector<std::wstring> subRows;for(auto& i:c)if(i.type==UIA_MenuItemControlTypeId)subRows.push_back(i.name);
        Expect(subRows==std::vector<std::wstring>{L"Ouvrir les 2 favoris",L"Mobbin",L"Luma"},"submenu exposes open-all and both saved links");Free(c);Free(m);
        OnUi([&]{Capture(child,L"menu-submenu");});
        PostMessageW(child,WM_KEYDOWN,VK_ESCAPE,0);
        Expect(WaitFor([]{int d=0;OnUi([&]{d=contextMenu.Depth();});return d==1;}),"Escape closes the submenu only");
        PostMessageW(menu,WM_KEYDOWN,VK_ESCAPE,0);
        Expect(WaitFor([]{int d=1;OnUi([&]{d=contextMenu.Depth();});return d==0;}),"Escape closes the menu");
        int focus=0;OnUi([&]{focus=keyboardFocus;});Expect(NativeChrome::IsBookmark(focus)&&NativeChrome::BookmarkIndex(focus)==1,"focus returns to the folder, not the page");}
    Free(items);

    // 3. Overflow at 560 DIP: hidden items listed off screen and invocable; » menu with icons in every row.
    OnUi([]{Resize(560);});
    items=Tree(window);int off=0;IUIAutomationElement* more=nullptr;for(auto& i:items){if(i.parent==L"Barre de favoris"&&Offscreen(i.e))++off;if(Aid(i.e)==L"Bookmarks.Overflow")more=i.e;}
    Expect(off>0,"560 DIP: overflowed bookmarks stay in the tree, off screen");
    Expect(more&&ExpandState(more)==1,"» button: ExpandCollapse");
    if(more)Expand(more);
    Expect(WaitFor([]{int d=0;OnUi([&]{d=contextMenu.Depth();});return d==1;}),"» opens the overflow menu");
    OnUi([&]{menu=contextMenu.LevelWindow(0);Capture(menu,L"menu-overflow-560");Capture(window,L"window-560-overflow-open");});
    {auto m=Tree(menu);std::vector<std::wstring> rows;for(auto& i:m)if(i.type==UIA_MenuItemControlTypeId)rows.push_back(i.name);
        Expect(!rows.empty()&&rows.back()==L"Gérer les favoris"&&std::find(rows.begin(),rows.end(),L"Autres favoris")!=rows.end(),"overflow menu: hidden items, Autres favoris, Gérer les favoris");Free(m);}
    PostMessageW(menu,WM_KEYDOWN,VK_ESCAPE,0);WaitFor([]{int d=1;OnUi([&]{d=contextMenu.Depth();});return d==0;});
    Free(items);
    OnUi([]{Capture(window,L"window-560");Resize(1180);Capture(window,L"window-1180");});

    // 4. Context menu order (Paper c-s207a4), opened on a bookmark.
    Later([]{RECT r=RegionScreen(NativeChrome::BookmarkBase);BookmarkContextMenu(demoPaper,{r.left,r.bottom},&r,true);});
    Expect(WaitFor([]{int d=0;OnUi([&]{d=contextMenu.Depth();});return d==1;}),"bookmark context menu opens");
    OnUi([&]{menu=contextMenu.LevelWindow(0);Capture(menu,L"menu-context");});
    {auto m=Tree(menu);std::vector<std::wstring> rows;for(auto& i:m)if(i.type==UIA_MenuItemControlTypeId)rows.push_back(i.name);
        const std::vector<std::wstring> expected{L"Ouvrir dans un nouvel onglet",L"Modifier…",L"Dupliquer",L"Copier le lien",L"Supprimer",L"Nouveau dossier…",L"Déplacer vers",L"Masquer la barre de favoris"};
        Expect(rows==expected,"context menu order is the user's (Ouvrir… / Modifier… Dupliquer Copier / Supprimer / Nouveau dossier… Déplacer vers Masquer)");Free(m);}
    PostMessageW(menu,WM_KEYDOWN,VK_ESCAPE,0);WaitFor([]{int d=1;OnUi([&]{d=contextMenu.Depth();});return d==0;});

    // 5. Popover: named fields, invalid address in danger red until valid.
    Later([]{EditBookmark(lemonde,RegionScreen('K'),true,true);});
    Expect(WaitFor([]{bool v=false;OnUi([&]{v=bookmarkPopover.Visible();});return v;}),"popover opens");
    {HWND name=nullptr,url=nullptr,pop=nullptr;OnUi([&]{name=bookmarkPopover.NameEdit();url=bookmarkPopover.UrlEdit();pop=bookmarkPopover.Window();});
        IUIAutomationElement* e=nullptr;uia->ElementFromHandle(name,&e);Expect(e&&Name(e)==L"Nom","Nom field named");if(e)e->Release();
        e=nullptr;uia->ElementFromHandle(url,&e);Expect(e&&Name(e)==L"Adresse","Adresse field named");if(e)e->Release();
        OnUi([&]{Capture(pop,L"popover-valid");});
        const float closedH=NativeChrome::BookmarkPopover::Layout::Height(true,true,false),openH=NativeChrome::BookmarkPopover::Layout::Height(true,true,true);
        float h0=0;bool folding=false;OnUi([&]{h0=bookmarkPopover.HeightForTest();});Expect(std::fabs(h0-closedH)<.01f,"popover: no help, closed height");
        OnUi([]{bookmarkPopover.SetUrlForTest(L"lemonde..fr/international");bookmarkPopover.CommitForTest();SendMessageW(bookmarkPopover.UrlEdit(),EM_SETSEL,-1,-1);});
        OnUi([&]{folding=bookmarkPopover.FoldingForTest();h0=bookmarkPopover.HeightForTest();});
        const bool still=motion.ReducedMotion();/* what the popover was given (main.cpp: motion.ReducedMotion()), not Windows' setting: off on the GitHub runner */Expect(still?(!folding&&std::fabs(h0-openH)<.01f):(folding&&h0<openH-1),"QC Adresse 10: the help unfolds (the height glides, not at once; reduced motion: at once)");
        Expect(WaitFor([]{bool f=true;OnUi([&]{f=bookmarkPopover.FoldingForTest();});return !f;}),"the help settles");
        {RECT pr{};OnUi([&]{bookmarkPopover.FrameForTest();h0=bookmarkPopover.HeightForTest();GetWindowRect(bookmarkPopover.Window(),&pr);});
            Expect(std::fabs(h0-openH)<.01f&&std::abs((pr.bottom-pr.top)-S(openH))<=1,"settled: the full height, window included");}
        COLORREF ink=0;bool error=false;OnUi([&]{error=bookmarkPopover.ShowsError();HDC dc=GetDC(url);SendMessageW(pop,WM_CTLCOLOREDIT,(WPARAM)dc,(LPARAM)url);ink=GetTextColor(dc);ReleaseDC(url,dc);RedrawWindow(pop,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);Capture(pop,L"popover-invalid");});
        Expect(error&&ink==RGB(0xFF,0x7B,0x6E),"invalid address: text in danger #FF7B6E, message shown");
        e=nullptr;uia->ElementFromHandle(url,&e);BSTR help=nullptr;if(e){e->get_CurrentHelpText(&help);e->Release();}
        Expect(Str(help).find(L"Adresse non valide")==0,"the error is the field's UIA help text");
        OnUi([&]{bookmarkPopover.SetUrlForTest(L"lemonde.fr/international");error=bookmarkPopover.ShowsError();HDC dc=GetDC(url);SendMessageW(pop,WM_CTLCOLOREDIT,(WPARAM)dc,(LPARAM)url);ink=GetTextColor(dc);ReleaseDC(url,dc);});
        Expect(!error&&ink==RGB(255,255,255),"valid again while typing: white text, message gone");
        OnUi([&]{folding=bookmarkPopover.FoldingForTest();h0=bookmarkPopover.HeightForTest();});Expect(still?(!folding&&std::fabs(h0-closedH)<.01f):(folding&&h0>closedH+1),"valid again: the help folds away (not at once; reduced motion: at once)");
        Expect(WaitFor([]{bool f=true;OnUi([&]{f=bookmarkPopover.FoldingForTest();});return !f;}),"the fold ends (no timer left)");
        OnUi([]{bookmarkPopover.KeyForTest(VK_ESCAPE);});}
    // QA 16/12 Adresse 9: a click elsewhere with an invalid address keeps the new name and the old address, and says so.
    {const std::wstring oldTitle=bookmarks.Find(lemonde)->title,oldUrl=bookmarks.Find(lemonde)->url;
        Later([]{EditBookmark(lemonde,RegionScreen('K'),true,true);});
        Expect(WaitFor([]{bool v=false;OnUi([&]{v=bookmarkPopover.Visible();});return v;}),"popover opens again");
        OnUi([]{bookmarkPopover.SetNameForTest(L"Le Monde renommé");bookmarkPopover.SetUrlForTest(L"lemonde..fr/x");bookmarkPopover.ClickedAwayForTest();});
        bool shown=false;std::wstring said;OnUi([&]{shown=bookmarkPopover.Visible();said=contextToast.Showing(L"BookmarkNoticeToast")?contextToast.Showing(L"BookmarkNoticeToast")->Current().message:L"";});
        Expect(!shown&&bookmarks.Find(lemonde)->title==L"Le Monde renommé"&&bookmarks.Find(lemonde)->url==oldUrl,"click elsewhere, invalid address: new name kept, old address kept");
        Expect(said==L"Adresse non valide : l'ancienne est gardée","click elsewhere, invalid address: the toast says the old address was kept");
        OnUi([&]{contextToast.HideNow();bookmarks.Rename(lemonde,oldTitle);BookmarksChanged();});}

    // 6. Drawer: List with levels and expand states.
    OnUi([]{ShowBookmarksDrawer(true);});
    {HWND d=nullptr;OnUi([&]{d=bookmarksDrawer.Window();Capture(window,L"window-drawer");Capture(d,L"drawer");});
        auto t=Tree(d);IUIAutomationElement* list=nullptr;int rows=0;IUIAutomationElement* folder=nullptr;IUIAutomationElement* search=nullptr;
        for(auto& i:t){if(i.type==UIA_ListControlTypeId&&i.name==L"Favoris")list=i.e;if(i.type==UIA_ListItemControlTypeId){++rows;if(i.name==L"Veille")folder=i.e;}if(i.type==UIA_EditControlTypeId)search=i.e;}
        Expect(list&&rows>0&&search&&Name(search)==L"Rechercher dans les favoris","drawer: search field and « Favoris » list");
        Expect(folder&&IntProp(folder,UIA_LevelPropertyId)==2&&ExpandState(folder)==1,"drawer folder row: level 2, collapsed");
        if(folder)Expand(folder);
        Expect(WaitFor([&]{size_t n=0;OnUi([&]{n=bookmarksDrawer.Rows().size();});return n>(size_t)rows;}),"Expand unfolds the folder in the drawer");
        Free(t);OnUi([&]{Capture(d,L"drawer-expanded");bookmarksDrawer.TypeForTest(L"monde");Capture(d,L"drawer-search");bookmarksDrawer.Hide(false,false);});}

    // 7. Notifications reach screen readers.
    OnUi([]{RemoveBookmark(demoPaper);});
    Expect(WaitFor([&]{return note->Has(L"Favori supprimé");}),"removal announced « Favori supprimé. Ctrl+Z pour annuler »");
    OnUi([]{
        HWND toast=contextToast.WindowOf(L"BookmarkUndoToast");
        HRGN outline=CreateRectRgn(0,0,0,0);const int shape=GetWindowRgn(toast,outline);DeleteObject(outline);
        // The DWM-rounded corner (and its shadow) was revoked: no popup of ours casts a drop shadow.
        Expect(NativeUI::IsShadowless(toast)&&shape!=ERROR,"toast HWND is shadowless: region-rounded, never DWM-rounded (DWM rounding casts a shadow)");
        Capture(toast,L"toast-undo");Capture(window,L"window-toast");UndoBookmark();
    });
    Expect(WaitFor([&]{return note->Has(L"Favori restauré");}),"undo announced « Favori restauré »");
    // Text fit: a long folder name ends in an ellipsis inside the toast's 420 DIP text lane (FR and EN),
    // never cut mid-letter by the lane's clip.
    for(auto lang:{I18n::Locale::Fr,I18n::Locale::En})OnUi([&]{
        I18n::SetForProcess(lang);
        ShowBookmarkToast(TRF(bookmark_folder_deleted,L"Veille technologique, design produit et lectures à reprendre plus tard"));
        auto* card=contextToast.Showing(L"BookmarkUndoToast");   // Adresse 17: the C8 line toast, its text at most 420 then « … » and the tooltip
        Expect(card&&card->SizeDip().cy==40&&card->TitleCutForTest()&&card->TipForTest()==card->Current().message,lang==I18n::Locale::En?"toast (en): long folder name ends in « … », the whole text as tooltip":"toast (fr): long folder name ends in « … », the whole text as tooltip");
        if(card)Capture(card->Window(),lang==I18n::Locale::En?L"toast-long-folder-en":L"toast-long-folder-fr");contextToast.HideNow();
        I18n::SetForProcess(I18n::Locale::Fr);
    });
    // QA 16/12 Adresse 18: a deleted folder with a long name: the name is shortened, the end of the sentence (deleted, how many) stays.
    for(auto lang:{I18n::Locale::Fr,I18n::Locale::En})OnUi([&]{
        I18n::SetForProcess(lang);
        const std::wstring longName=L"Recettes de cuisine de grand-mère et astuces de saison à reprendre plus tard";
        const auto sentence=[](const std::wstring& name){return TRP(bookmark_folder_deleted_links,24,name);};
        ShowBookmarkToast(contextToast.Fit(sentence,longName));auto* card=contextToast.Showing(L"BookmarkUndoToast");const std::wstring shown=card?card->Current().message:L"",tail=lang==I18n::Locale::En?L"” deleted (24 bookmarks)":L"… » supprimé (24 favoris)";
        Expect(shown.size()>tail.size()&&shown.compare(shown.size()-tail.size(),tail.size(),tail)==0&&card&&!card->TitleCutForTest(),lang==I18n::Locale::En?"toast (en): long folder name shortened, « deleted (24 bookmarks) » kept":"toast (fr): long folder name shortened, « supprimé (24 favoris) » kept");
        Expect(contextToast.Fit(sentence,L"Recettes")==sentence(L"Recettes"),"a name that fits is never shortened");
        if(card)Capture(card->Window(),lang==I18n::Locale::En?L"toast-long-folder-count-en":L"toast-long-folder-count-fr");contextToast.HideNow();
        I18n::SetForProcess(I18n::Locale::Fr);
    });
    if(uia5&&root)uia5->RemoveNotificationEventHandler(root,note);
    note->Release();   // ours; UIA's references keep it alive while its threads still use it
    if(root)root->Release();if(uia5)uia5->Release();uia->Release();uia=nullptr;CoUninitialize();
    PostThreadMessageW(uiThread,WM_QUIT,0,0);
}

// ---- UI-thread interactions -----------------------------------------------------------
static void Interactions(){
    Resize(1180);
    // Keyboard: one Tab stop for the whole band; arrows rove; Ctrl+Maj+→ moves.
    const auto order=chrome.FocusOrder();int bandStops=0;for(int id:order)if(NativeChrome::IsBookmark(id)||id=='O')++bandStops;
    Expect(bandStops==1,"one Tab stop for the whole band");
    SetFocus(window);keyboardFocus=NativeChrome::BookmarkBase;BandKey(VK_RIGHT);
    Expect(keyboardFocus==NativeChrome::BookmarkBase+1&&chrome.bandRover==1,"Right moves to the next item and becomes the Tab stop");
    BandKey(VK_END);Expect(keyboardFocus=='O'||keyboardFocus==NativeChrome::BookmarkBase+chrome.band.visible-1,"End reaches the last item (» included)");
    keyboardFocus=NativeChrome::BookmarkBase;const BM::Id first=chrome.bandItems[0].id;
    ShiftBookmark(first,1);Expect(bookmarks.IndexOf(first)==1,"Ctrl+Maj+→ equivalent: moved one step");UndoBookmark();Expect(bookmarks.IndexOf(first)==0,"move undone");
    // Drag: press on item 0, move past the threshold onto item 2, release.
    auto px=[](float v){return (int)std::lround(v*GetDpiForWindow(window)/96.f);};
    auto r0=chrome.BandRect(0),r2=chrome.BandRect(3);const float y=(r0.top+r0.bottom)/2;
    WndProc(window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(px(r0.left+10),px(y)));
    WndProc(window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(px(r0.left+30),px(y)));
    WndProc(window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(px(r2.left+4),px(y)));
    Capture(window,L"window-drag");
    WndProc(window,WM_LBUTTONUP,0,MAKELPARAM(px(r2.left+4),px(y)));
    Expect(bookmarks.IndexOf(first)>0&&!bookmarkUndo.empty(),"drag reorders the band live and is undoable");
    UndoBookmark();Expect(bookmarks.IndexOf(first)==0,"drag undone");
    // Drop onto a folder's middle: moves inside.
    // QA 16/12 Adresse 4 (Designer 17/12): the five refusals are seen, not only heard: a C8 failure (warning, title, reason and
    // what to do), staying until acted on; the next change that works closes it. The store and the undo steps are put back after.
    OnUi([&]{
        namespace CT=NativeChrome::ContextToast;const BM::Store savedStore=bookmarks;const auto savedUndo=bookmarkUndo;contextToast.HideNow();
        auto refused=[]{return contextToast.Showing(L"BookmarkRefusedToast");};
        auto is=[&](const std::wstring& title,const std::wstring& reason,const std::wstring& action){auto* c=refused();return c&&c->Current().message==title&&c->Current().detail==reason&&c->Current().action==action&&c->Current().icon==CT::Icon::Error&&c->Current().error&&c->Current().durationMs==0;};
        BM::Id deep=BM::BarRoot;for(int i=0;i<12;++i){const BM::Id f=bookmarks.AddFolder(deep,BM::End,L"Niveau "+std::to_wstring(i),0);if(!f)break;deep=f;}
        // 1. A new folder past 8 levels.
        Expect(!NewFolder(deep)&&is(TR(bookmark_folder_not_created),TR(bookmark_depth_create),L""),"Adresse 4.1: « Dossier non créé », 8 levels, no button, stays");
        if(refused())Capture(refused()->Window(),L"refused-1-folder-depth");
        // 2. Move to: past 8 levels; a folder into itself.
        const BM::Id box=bookmarks.AddFolder(BM::BarRoot,BM::End,L"Boîte",0),inner=bookmarks.AddFolder(box,BM::End,L"Dedans",0);
        MoveBookmarkTo(box,deep);Expect(bookmarks.Find(box)->parent==BM::BarRoot&&is(TR(bookmark_folder_not_moved),TR(bookmark_depth_move),L""),"Adresse 4.2: « Dossier non déplacé », 8 levels");
        if(refused())Capture(refused()->Window(),L"refused-2-move-depth");
        MoveBookmarkTo(box,inner);Expect(is(TR(bookmark_folder_not_moved),TR(bookmark_into_itself),L""),"Adresse 4.2: a folder into itself says so");
        const BM::Id works=NewFolder(BM::BarRoot);Expect(works&&!refused(),"Adresse 4: the next change that works closes the refusal");
        // 3. The edit bubble: the name saved, the folder refused; « Changer de dossier » reopens the bubble, the keyboard on Dossier.
        CommitBookmark(box,L"Boîte renommée",L"",deep);
        Expect(bookmarks.Find(box)->title==L"Boîte renommée"&&bookmarks.Find(box)->parent==BM::BarRoot&&is(TR(bookmark_folder_not_changed),TR(bookmark_depth_edit),TR(bookmark_change_folder)),"Adresse 4.3: « Dossier non changé », the name and address saved, « Changer de dossier »");
        if(refused()){Capture(refused()->Window(),L"refused-3-edit-depth");   // as below: the card takes the press once in place
            for(int i=0;i<200&&!refused()->TakesForTest(1,NativeChrome::Motion::Now());++i){Sleep(15);contextToast.Frame(NativeChrome::Motion::Now());}refused()->ActivateForTest(1);}
        Expect(bookmarkPopover.Visible()&&GetFocus()==bookmarkPopover.Window(),"Adresse 4.3: « Changer de dossier » reopens the bubble, the focus on the Dossier menu");
        bookmarkPopover.Hide();
        // 5 (before 4: it needs the room). Ctrl+Z past 10 000: nothing changes, the step stays, « refaites Ctrl+Z » is true.
        const BM::Id part=bookmarks.AddFolder(BM::BarRoot,BM::End,L"Partie",0);bookmarks.Add(part,BM::End,L"a",L"https://example.com/a",0);RemoveBookmark(part);
        std::vector<BM::Id> filler;for(int i=0;bookmarks.HasRoom();++i)filler.push_back(bookmarks.Add(BM::OtherRoot,BM::End,L"x",L"https://example.com/"+std::to_wstring(i),0));
        const size_t steps=bookmarkUndo.size();UndoBookmark();
        Expect(!bookmarks.Find(part)&&bookmarkUndo.size()==steps&&is(TR(bookmark_undo_failed),TR(bookmark_limit_undo),TR(bookmarks_manage)),"Adresse 4.5: « Annulation impossible », 10 000, the step kept");
        if(refused())Capture(refused()->Window(),L"refused-5-undo-limit");
        // 4. Adding at 10 000; « Gérer les favoris » opens the drawer.
        BookmarkAddRefused();Expect(is(TR(bookmark_not_added),TR(bookmark_limit_add),TR(bookmarks_manage)),"Adresse 4.4: « Favori non ajouté », 10 000, « Gérer les favoris »");
        if(refused()){Capture(refused()->Window(),L"refused-4-add-limit");   // a card that just took new content takes a press once half visible and in place (Fenêtres 12): its frames run here
            for(int i=0;i<200&&!refused()->TakesForTest(1,NativeChrome::Motion::Now());++i){Sleep(15);contextToast.Frame(NativeChrome::Motion::Now());}refused()->ActivateForTest(1);}
        Expect(bookmarksDrawer.Visible(),"Adresse 4.4: « Gérer les favoris » opens the bookmarks drawer");bookmarksDrawer.Hide(false,false);
        // Review 8: a new folder at 10 000 says the real reason (not « 8 niveaux »), with « Gérer les favoris »; the band, the
        // drawer and the edit bubble all create through NewFolder.
        Expect(!NewFolder(BM::BarRoot)&&is(TR(bookmark_folder_not_created),TR(bookmark_limit_add),TR(bookmarks_manage)),"Review 8: « Dossier non créé » at 10 000: 10 000 favoris, « Gérer les favoris »");
        for(int i=0;i<4;++i)bookmarks.Remove(filler[i]);UndoBookmark();Expect(bookmarks.Find(part)&&bookmarks.CountLinks(part)==1,"Adresse 4.5: room made, the same Ctrl+Z restores");
        bookmarks=savedStore;bookmarkUndo=savedUndo;contextToast.HideNow();BookmarksChanged();
    });
    // Review 5, 6, 7: the stack's queue and the bookmark cards.
    OnUi([&]{
        namespace CT=NativeChrome::ContextToast;contextToast.HideNow();
        auto failure=[](const wchar_t* id){CT::Spec s;s.automationId=id;s.icon=CT::Icon::Error;s.error=true;s.durationMs=0;s.message=L"Échec";s.detail=L"Raison";s.action=L"Réessayer";return s;};
        auto fill=[&]{for(const wchar_t* id:{L"Q1",L"Q2",L"Q3"})contextToast.Show(failure(id),PageScreenRect(),[](bool){});};
        // 5. A print sent while its progress card waits in the queue: the card leaves the queue, never shows later.
        fill();auto job=std::make_shared<PrintJob>();job->printer=L"Imprimante";
        contextToast.Show(PrintProgressSpec(job->printer),PageScreenRect(),[](bool){});
        Expect(contextToast.WaitingForTest()==1,"Review 5: the progress card queued behind 3 failures");
        PrintJobEnded(job,S_OK,COREWEBVIEW2_PRINT_STATUS_SUCCEEDED);
        Expect(contextToast.WaitingForTest()==0&&!contextToast.Visible(PrintProgressToastId),"Review 5: printed: the queued progress card is gone, it never comes in as « Impression en cours… »");
        contextToast.HideNow();
        // 6. « Profil supprimé » queued: its countdown does not run unseen.
        fill();const auto savedUndo=profileUndo;profileUndo.active=true;profileUndo.tomb.profile.name=L"Test";profileUndo.until=GetTickCount64()+10000;
        ShowDeletedToast();Expect(contextToast.WaitingForTest()==1,"Review 6: « Profil supprimé » queued");
        const ULONGLONG until=profileUndo.until;Sleep(300);ProfileUndoTick();
        Expect(profileUndo.active&&profileUndo.until>until,"Review 6: while queued, the countdown holds (its end moves on)");
        contextToast.HideNow();
        // Its card closed with Échap: the countdown runs on, the profile is finalised at the deadline, a new deletion is accepted.
        const std::wstring savedRoot=profileRoot;profileRoot=out+L"\\profiles-root";std::filesystem::create_directories(profileRoot);   // a throwaway root
        profileUndo.active=true;profileUndo.until=GetTickCount64()+10000;ShowDeletedToast();
        if(auto* c=contextToast.Showing(L"ProfileDeletedToast"))c->KeyForTest(VK_ESCAPE);
        Expect(!contextToast.Visible(L"ProfileDeletedToast")&&!contextToast.Queued(L"ProfileDeletedToast"),"Review 6: Échap closes « Profil supprimé »");
        ProfileUndoTick();Expect(profileUndo.active,"Review 6: no card: the countdown runs on (not held)");
        profileUndo.until=GetTickCount64()-1;ProfileUndoTick();
        Expect(!profileUndo.active,"Review 6: the deadline passes: the profile is finalised");
        {std::wstring error,key;RunProfileDelete(L"absent",error,&key);Expect(key!=L"pending","Review 6: a later deletion is no longer refused as « an undo is pending »");}
        KillTimer(window,ProfileUndoTimerId);profileRoot=savedRoot;profileUndo=savedUndo;contextToast.HideNow();
        // 7. A failed save, then the success that follows: two cards, the failure stays.
        ShowBookmarkSaveFailed(ProfileStore::Result::Failed,nullptr);ShowBookmarkToast(TR(bookmark_deleted));
        Expect(contextToast.Showing(BookmarkSaveToastId)&&contextToast.Showing(BookmarkUndoToastId),"Review 7: « Favori supprimé » never replaces « Favoris non enregistrés »");
        // Two different failures coexist.
        ShowBookmarkRefused(TR(bookmark_folder_not_changed),TR(bookmark_depth_edit));
        Expect(contextToast.Showing(BookmarkSaveToastId)&&contextToast.Showing(BookmarkRefusedToastId),"Review 7: two different failures side by side");
        contextToast.HideNow();
        // A failure takes the place of the passing bookmark card (its window, morphing).
        ShowBookmarkToast(TR(bookmark_deleted));HWND passing=contextToast.WindowOf(BookmarkUndoToastId);
        ShowBookmarkRefused(TR(bookmark_folder_not_moved),TR(bookmark_into_itself));
        Expect(!contextToast.Showing(BookmarkUndoToastId)&&contextToast.WindowOf(BookmarkRefusedToastId)==passing&&contextToast.CountForTest()==1,"Review 7: a failure takes the passing bookmark card's place");
        contextToast.HideNow();
        // 9. Minimised: the bookmark cards go at once (no fade left to finish when the window comes back).
        ShowBookmarkToast(TR(bookmark_deleted));passing=contextToast.WindowOf(BookmarkUndoToastId);HideBookmarkToasts();Expect(passing&&!contextToast.Showing(BookmarkUndoToastId)&&!IsWindowVisible(passing),"Review 9: minimised: the card is gone at once");
    });
    {const BM::Id gh=chrome.bandItems[2].id;auto a=chrome.BandRect(2),f=chrome.BandRect(3);
        WndProc(window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(px(a.left+10),px(y)));WndProc(window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(px(a.left+40),px(y)));
        WndProc(window,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(px((f.left+f.right)/2),px(y)));WndProc(window,WM_LBUTTONUP,0,MAKELPARAM(px((f.left+f.right)/2),px(y)));
        Expect(bookmarks.Find(gh)->parent==projet,"dropping on a folder's middle moves the bookmark inside");UndoBookmark();Expect(bookmarks.Find(gh)->parent==BM::BarRoot,"drop undone");}
    // Delete from the keyboard, then undo.
    keyboardFocus=NativeChrome::BookmarkBase+1;const BM::Id folder=chrome.bandItems[1].id;BandKey(VK_DELETE);
    Expect(!bookmarks.Find(folder)&&contextToast.Showing(L"BookmarkUndoToast")&&contextToast.Showing(L"BookmarkUndoToast")->Current().message.find(L"Veille")!=std::wstring::npos,"Suppr removes the folder at once, toast names it");
    Command(BookmarkUndoCommand);Expect(bookmarks.Find(folder)&&bookmarks.IndexOf(folder)==1&&bookmarks.CountLinks(folder)==4,"Ctrl+Z restores folder, place and contents");
    // Duplicate and remove the copy.
    const BM::Id copy=DuplicateBookmark(lemonde);Expect(copy&&bookmarks.IndexOf(copy)==bookmarks.IndexOf(lemonde)+1,"Dupliquer inserts the copy right after");UndoBookmark();Expect(!bookmarks.Find(copy),"duplicate undone");
    // Reduced motion: the popover arrives fully opaque at once.
    settings.reduceMotion=true;ApplyReducedMotion();
    EditBookmark(lemonde,RegionScreen('K'),true,false);BYTE alpha=0;DWORD flags=0;GetLayeredWindowAttributes(bookmarkPopover.Window(),nullptr,&alpha,&flags);
    Expect(alpha==255,"reduced motion: popover final state on the first frame");bookmarkPopover.Hide();
    settings.reduceMotion=false;ApplyReducedMotion();
    // 560 DIP: the popover stays inside the window.
    Resize(560);EditBookmark(lemonde,RegionScreen('K'),true,false);RECT p{},c=ClientScreen();GetWindowRect(bookmarkPopover.Window(),&p);
    Expect(p.left>=c.left+S(6)-1&&p.right<=c.right-S(6)+1,"560 DIP: popover fully inside the client area");Capture(bookmarkPopover.Window(),L"popover-560");bookmarkPopover.Hide();Resize(1180);
    // Ctrl+D on a page not yet saved: added at once, star filled.
    pages[0]->uri=L"https://example.org/nouvelle-page";pages[0]->title=L"Nouvelle page";BuildChrome();
    Expect(!chrome.starred,"star empty on an unsaved page");
    BookmarkStar(false);Expect(chrome.starred&&!bookmarks.Matching(L"https://example.org/nouvelle-page").empty()&&bookmarkPopover.Visible(),"Ctrl+D saves at once and opens « Favori ajouté »");
    Capture(bookmarkPopover.Window(),L"popover-added");Capture(window,L"window-added");bookmarkPopover.KeyForTest(VK_ESCAPE);
}
static void Customize(){
    // #138 A folder's icon and colour in the real chrome: the right-click entry, applying, one undo step per visit, the
    // band / menus / drawer following the store, the popover; Persistence() then saves the look (file version 2).
    auto under=[](BM::Id id){const auto items=BookmarkMenuItems(id);for(size_t i=0;i+1<items.size();++i)if(items[i].label==TR(cmd_rename)&&items[i+1].label==TR(cmd_customize_folder))return true;return false;};
    auto any=[](BM::Id id){for(const auto& it:BookmarkMenuItems(id))if(it.label==TR(cmd_customize_folder))return true;return false;};
    Expect(under(veille)&&under(projet)&&!any(lemonde)&&!any(demoPaper),"right click: « Personnaliser… » under « Renommer… » on a folder, never on a link");
    bookmarks.SetStyle(veille,"newspaper","ambre");   // stored by an earlier build: an emblem now drawn as the plain folder
    Expect(RestyleFolder(veille,"","rose")&&bookmarks.Find(veille)->icon=="newspaper"&&bookmarks.Find(veille)->color=="rose","only the colour changed: the earlier emblem key « newspaper » (drawn plain) is kept");
    UndoBookmark();Expect(bookmarks.Find(veille)->icon=="newspaper"&&bookmarks.Find(veille)->color=="ambre","Ctrl+Z gives the earlier look back, key included");
    bookmarks.SetStyle(veille,"","");
    const size_t undo=bookmarkUndo.size();CustomizeVisit(veille);
    Expect(RestyleFolder(veille,"newspaper","ambre")&&RestyleFolder(veille,"","rose"),"a picker's choices apply at once");
    Expect(RestyleFolder(veille,"star","ambre")&&bookmarks.Find(veille)->icon=="star","a new icon replaces it");
    Expect(bookmarks.Find(veille)->icon=="star"&&bookmarks.Find(veille)->color=="ambre"&&bookmarkUndo.size()==undo+1,"one undo step for a whole visit of the picker");
    CustomizeVisit(0);
    auto band=[](BM::Id id)->const NativeChrome::Chrome::BandItem*{for(const auto& b:chrome.bandItems)if(b.id==id)return &b;return nullptr;};
    Expect(band(veille)&&band(veille)->look.styled&&band(veille)->look.tint==GlassIcons::Orange&&band(veille)->look.glass==&GlassIcons::folderStar,"the band item takes the look at once (star, in orange)");
    Expect(band(veille)->sideTip==TRF(bookmarks_folder_tip_line,L"Veille",TRP(bookmarks_count,bookmarks.CountLinks(veille))),"the side grid's tip: « Veille · N favoris »");
    UndoBookmark();
    Expect(bookmarks.Find(veille)->icon.empty()&&bookmarks.Find(veille)->color.empty()&&band(veille)&&band(veille)->look.tint==GlassIcons::Gris&&band(veille)->look.glass==&GlassIcons::folder,"Ctrl+Z: Veille is the grey folder again");
    Expect(!RestyleFolder(lemonde,"star","vert")&&!RestyleFolder(BM::BarRoot,"star","vert"),"a link or a root takes no look");
    CustomizeVisit(projet);RestyleFolder(projet,"code","violet");CustomizeVisit(0);
    bool moved=false;for(const auto& it:MoveToItems(lemonde))if(it.id==MenuId(MenuMoveTo,projet))moved=it.look.styled&&it.look.dot==0xB49BFF&&it.folderName;
    Expect(moved,"« Déplacer vers »: Projet Lisière in violet, its name never cut with « … »");
    bool sub=false;for(const auto& it:BookmarkFolderItems(BM::BarRoot))if(it.id==MenuId(MenuOpen,projet))sub=it.look.styled&&it.folderName;
    Expect(sub,"folder menus: the subfolder row carries its look");
    {const BM::Id copy=DuplicateBookmark(projet);const auto* c=copy?bookmarks.Find(copy):nullptr;
        Expect(c&&c->icon=="code"&&c->color=="violet","« Dupliquer » keeps the folder's look");if(copy)UndoBookmark();}
    // From the band's menu: the popover over the folder; a choice applies, Escape closes it and the band item's open look goes.
    int region=0;for(int i=0;i<chrome.band.visible&&i<(int)chrome.bandItems.size();++i)if(chrome.bandItems[i].id==veille)region=NativeChrome::BookmarkBase+i;
    CustomizeFolder(veille,RenameBand,region,RegionScreen(region),true);
    Expect(folderPicker.Visible()&&folderPicker.Folder()==veille&&chrome.bandOpen==region,"band: « Personnaliser… » opens the popover under Veille");
    folderPicker.KeyForTest(VK_TAB);folderPicker.KeyForTest(VK_RIGHT);folderPicker.KeyForTest(VK_RETURN);   // grid: plain folder → briefcase (a2TAL case 4 order)
    Expect(bookmarks.Find(veille)->icon=="briefcase",(std::string("popover keyboard: Tab, →, Entrée → briefcase (got ")+bookmarks.Find(veille)->icon+")").c_str());
    folderPicker.ChooseForTest(FolderStyle::Picker::Model::SwatchOf(1));Expect(bookmarks.Find(veille)->color=="vert","popover click: vert");
    folderPicker.KeyForTest(VK_ESCAPE);Expect(!folderPicker.Visible()&&chrome.bandOpen==0,"Escape closes the popover");
    // The drawer: its row's look, the palette button, « Personnaliser… » from its row's menu unfolds the drawer's picker.
    ShowBookmarksDrawer(true);bool row=false;for(const auto& r:bookmarksDrawer.Rows())if(r.id==veille)row=r.look.styled&&r.look.dot==0x6FD087;
    Expect(row,"drawer: Veille's row in vert");
    CustomizeFolder(veille,RenameDrawer,0,RECT{},true);
    Expect(bookmarksDrawer.Picking()==veille&&!folderPicker.Visible(),"drawer row menu: « Personnaliser… » unfolds the drawer's picker, no popover");
    bookmarksDrawer.KeyForTest(VK_ESCAPE);Expect(bookmarksDrawer.Picking()==0&&bookmarksDrawer.Visible(),"Escape folds the picker, the drawer stays");
    bookmarksDrawer.Hide(false,false);
}
static void Persistence(){
    // Restart: what was saved reads back identical; a damaged file is kept aside and recovered from the backup.
    namespace fs=std::filesystem;smoke=false;dataDir=out+L"\\profile";fs::remove_all(dataDir);fs::create_directories(dataDir);
    SaveBookmarks();
    {std::ifstream in(fs::path(BookmarksFile()),std::ios::binary);bool damaged=true;auto again=BM::Store::Read(in,&damaged);Expect(!damaged&&again==bookmarks,"restart: the saved file reads back identical");}
    {std::string head;std::ifstream in(fs::path(BookmarksFile()),std::ios::binary);std::getline(in,head);const auto* p=bookmarks.Find(projet);
        Expect(head=="browser-bookmarks 2"&&p&&p->color=="violet"&&p->icon=="code","#138: a folder's look is saved (file version 2) and reads back");}
    const auto before=bookmarks;LoadBookmarks();Expect(bookmarks==before&&fs::exists(BookmarksFile()+L".bak"),"launch keeps bookmarks.bak of the last clean file");
    {std::string text;{std::ifstream in(fs::path(BookmarksFile()),std::ios::binary);text.assign(std::istreambuf_iterator<char>(in),{});}
        std::ofstream outf(fs::path(BookmarksFile()),std::ios::binary|std::ios::trunc);outf<<text.substr(0,text.size()/2);}
    LoadBookmarks();bool aside=false;for(auto& e:fs::directory_iterator(dataDir))if(e.path().filename().wstring().rfind(L"bookmarks.damaged-",0)==0)aside=true;
    Expect(aside&&bookmarks.Size()>0,"truncated file: launch succeeds, damaged copy kept, valid lines loaded");
    fs::remove(BookmarksFile());LoadBookmarks();Expect(bookmarks==before,"missing file: restored from bookmarks.bak");
    // "Effacer les données" never touches bookmarks.
    std::string hash1;{std::ifstream in(fs::path(BookmarksFile()),std::ios::binary);hash1.assign(std::istreambuf_iterator<char>(in),{});}
    ClearLocalTraces();std::string hash2;{std::ifstream in(fs::path(BookmarksFile()),std::ios::binary);hash2.assign(std::istreambuf_iterator<char>(in),{});}
    Expect(hash1==hash2&&bookmarks==before,"clearing browsing data leaves the bookmarks file identical");
    smoke=true;
}

int wmain(int argc,wchar_t** argv){setvbuf(stdout,nullptr,_IONBF,0);
    if(argc<3){std::fputs("usage: bookmarks_ui_test <root> <out>\n",stderr);return 2;}
    base=argv[1];out=argv[2];
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);instance=GetModuleHandleW(nullptr);uiThread=GetCurrentThreadId();
    smoke=true; // never reads or writes a profile except in Persistence(), which uses its own folder
    for(auto name:NativeChrome::FontFiles)AddFontResourceExW((base+L"\\assets\\fonts\\"+name).c_str(),FR_PRIVATE,nullptr);
    WNDCLASSW hc{};hc.lpfnWndProc=HelperProc;hc.hInstance=instance;hc.lpszClassName=L"BookmarksUiTestHelper";RegisterClassW(&hc);
    helper=CreateWindowW(hc.lpszClassName,L"",0,0,0,0,0,HWND_MESSAGE,nullptr,instance,nullptr);
    WNDCLASSW wc{};wc.lpfnWndProc=WndProc;wc.hInstance=instance;wc.lpszClassName=L"BookmarksUiTest";wc.hCursor=LoadCursor(nullptr,IDC_ARROW);RegisterClassW(&wc);
    CreateWindowExW(0,wc.lpszClassName,L"browser",WS_POPUP|WS_CLIPCHILDREN,40,40,MulDiv(1180,GetDpiForSystem(),96),MulDiv(815,GetDpiForSystem(),96),nullptr,nullptr,instance,nullptr);
    if(!window||FAILED(chrome.Init(window,base))){std::fputs("FAIL: window\n",stderr);return 1;}
    motion.SetReducedMotion(false);chrome.SetMotion(&motion);contextMenu.Init(instance,window,base);UpdateFont();CreateBookmarkSurfaces();
    // The bookmark cards live in the C8 toast stack (Adresse 17), which only the elements init creates: this fixture makes its own.
    if(!contextToast.Create(instance,window,base,nullptr)){std::fputs("FAIL: toast stack (no window for the bookmark cards)\n",stderr);return 1;}
    Seed();
    auto t=std::make_shared<Tab>();t->title=L"Le Monde — International";t->uri=L"https://www.lemonde.fr/";t->home=false;pages={t};current=0;
    ShowWindow(window,SW_SHOW);Layout();Update();UpdateWindow(window);
    Geometry();Renders();
    std::thread client(Client);
    MSG msg;while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    client.join();
    Interactions();Customize();Persistence();
    bookmarkPopover.Hide();contextToast.HideNow();
    DestroyWindow(window);DestroyWindow(helper);
    if(failures){std::fprintf(stderr,"%d bookmark UI check(s) failed\n",failures);return 1;}
    std::puts("PASS: bookmarks band, star, menus (UIA), popover, drawer, toast, keyboard, drag, undo, persistence");return 0;
}
