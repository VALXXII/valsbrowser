// Per-site audio, host side (included by main.cpp after elements-integration.h).
// Model: audio-mixer.h · page script: audio-script.h · popover: audio-panel.h.
//
//  * Every tab: the script is injected into every document and frame (re-injected with
//    the new starting gains when a volume changes), and ICoreWebView2_8's audible / muted
//    events feed the tab's Audio::TabAudio. Page reports arrive as web messages.
//  * A volume change goes to every live tab of that site at once (web message, then the
//    page relays it into its frames); the store is written when the gesture ends.
//  * Toolbar: the 'V' button exists while a site has made sound; its icon animates only
//    while music plays (debounced), otherwise it is the static, subdued speaker. The window
//    draws each step (a surface of its own, audio-icon-layer.h, is off: AudioLayerUsed), and
//    nothing is drawn while nobody can see it (AudioIconSeen).
//  * Artwork (Media Session): fetched from its https URL by a worker thread (WinHTTP, no
//    cookies, 2 MB / 5 s caps), decoded and scaled to 96 px by WIC, cached (32 URLs).
#include <thread>
#include <winhttp.h>
#include "audio-panel.h"
#include "audio-script.h"
#include "audio-icon-layer.h"

GUID_TEXT(ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler,"{b99369f3-9b11-47b5-bc6f-8e7895fcea17}")
GUID_TEXT(ICoreWebView2IsDocumentPlayingAudioChangedEventHandler,"{5def109a-2f4b-49fa-b7f6-11c39e513328}")
GUID_TEXT(ICoreWebView2IsMutedChangedEventHandler,"{57d90347-cd0e-4952-a4a2-7483a2756f08}")

namespace AU=NativeChrome::Audio;
AU::Volumes audioVolumes; AU::Toolbar audioToolbar; NativeChrome::AudioPanel::Popover audioPanel;
bool audioDismissClick=false,audioScriptDirty=false;
constexpr UINT_PTR AudioTimerId=97,AudioSaveTimerId=98; constexpr UINT AudioArtMessage=WM_APP+31;
std::map<std::wstring,std::shared_ptr<const NativeChrome::FaviconImage>> audioArt;std::set<std::wstring> audioArtPending,audioArtFailed;std::vector<std::wstring> audioArtOrder;

std::wstring AudioFile(){return dataDir+L"\\site-volumes";}
void LoadAudioVolumes(){if(smoke)return;ProfileStore::Lock lock(dataDir);std::ifstream in(std::filesystem::path(AudioFile()),std::ios::binary);audioVolumes.Read(in);}
void SaveAudioVolumes(){
    if(smoke||privateWindow)return; // a private window keeps its volumes in memory only
    ProfileStore::Lock lock(dataDir);if(!lock.Held()){Log(L"AUDIO volumes save skipped: profile busy");VolumesNotSaved(3);return;} // never write without the lock
    const auto path=std::filesystem::path(AudioFile()),temp=std::filesystem::path(AudioFile()+L".tmp");
    errno=0;{std::ofstream out(temp,std::ios::binary|std::ios::trunc);audioVolumes.Write(out);out.close();if(!out){const int why=TabsWriteFailure(errno);Log(L"AUDIO volumes save failed");VolumesNotSaved(why);return;}}
    if(!MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){const int why=TabsReplaceFailure(GetLastError());Log(L"AUDIO volumes replace failed");VolumesNotSaved(why);}else TabsSavedAgain(L"VolumesNotSavedToast");
}

// ---- Artwork --------------------------------------------------------------------------------
struct AudioArtResult{std::wstring url;std::shared_ptr<NativeChrome::FaviconImage> image;};
// SEC-26: results come back through this queue; AudioArtMessage only wakes the UI thread (no pointer in a message).
std::mutex audioArtMutex;std::vector<AudioArtResult> audioArtDone;
// winhttp.dll bound at run time (like accessibility.h): no new link dependency for the
// browser's native fixtures that compile main.cpp.
struct AudioHttp {
    decltype(&::WinHttpCrackUrl) crack=nullptr;decltype(&::WinHttpOpen) open=nullptr;decltype(&::WinHttpSetTimeouts) timeouts=nullptr;
    decltype(&::WinHttpConnect) connect=nullptr;decltype(&::WinHttpOpenRequest) request=nullptr;decltype(&::WinHttpSetOption) option=nullptr;
    decltype(&::WinHttpSendRequest) send=nullptr;decltype(&::WinHttpReceiveResponse) receive=nullptr;decltype(&::WinHttpQueryHeaders) headers=nullptr;
    decltype(&::WinHttpQueryDataAvailable) available=nullptr;decltype(&::WinHttpReadData) read=nullptr;decltype(&::WinHttpCloseHandle) close=nullptr;
    bool Ready()const{return crack&&open&&timeouts&&connect&&request&&option&&send&&receive&&headers&&available&&read&&close;}
    static const AudioHttp& Get(){static const AudioHttp api=[]{AudioHttp a;HMODULE m=LoadLibraryExW(L"winhttp.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);if(!m)return a;
        auto bind=[m](auto& f,const char* name){FARPROC p=GetProcAddress(m,name);static_assert(sizeof(f)==sizeof(p),"function pointer size");memcpy(&f,&p,sizeof(p));};
        bind(a.crack,"WinHttpCrackUrl");bind(a.open,"WinHttpOpen");bind(a.timeouts,"WinHttpSetTimeouts");bind(a.connect,"WinHttpConnect");bind(a.request,"WinHttpOpenRequest");bind(a.option,"WinHttpSetOption");
        bind(a.send,"WinHttpSendRequest");bind(a.receive,"WinHttpReceiveResponse");bind(a.headers,"WinHttpQueryHeaders");bind(a.available,"WinHttpQueryDataAvailable");bind(a.read,"WinHttpReadData");bind(a.close,"WinHttpCloseHandle");return a;}();return api;}
};
std::shared_ptr<NativeChrome::FaviconImage> DownloadArtwork(const std::wstring& url){
    const auto& H=AudioHttp::Get();if(!H.Ready())return nullptr;
    URL_COMPONENTS parts{sizeof(parts)};wchar_t host[256]{},path[2048]{};parts.lpszHostName=host;parts.dwHostNameLength=255;parts.lpszUrlPath=path;parts.dwUrlPathLength=2047;
    wchar_t extra[2048]{};parts.lpszExtraInfo=extra;parts.dwExtraInfoLength=2047;
    if(!H.crack(url.c_str(),0,0,&parts)||parts.nScheme!=INTERNET_SCHEME_HTTPS)return nullptr;
    std::vector<unsigned char> bytes;
    HINTERNET session=H.open(L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) browser-artwork",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0);
    if(!session)return nullptr;
    H.timeouts(session,5000,5000,5000,5000);
    HINTERNET connect=H.connect(session,host,parts.nPort,0);
    HINTERNET request=connect?H.request(connect,L"GET",(std::wstring(path)+extra).c_str(),nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE):nullptr;
    if(request){DWORD noCookies=WINHTTP_DISABLE_COOKIES;H.option(request,WINHTTP_OPTION_DISABLE_FEATURE,&noCookies,sizeof(noCookies));}
    DWORD status=0,size=sizeof(status);
    if(request&&H.send(request,WINHTTP_NO_ADDITIONAL_HEADERS,0,WINHTTP_NO_REQUEST_DATA,0,0,0)&&H.receive(request,nullptr)&&
       H.headers(request,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,WINHTTP_HEADER_NAME_BY_INDEX,&status,&size,WINHTTP_NO_HEADER_INDEX)&&status==200){
        DWORD available=0;while(H.available(request,&available)&&available){if(bytes.size()+available>2*1024*1024){bytes.clear();break;}const size_t at=bytes.size();bytes.resize(at+available);DWORD read=0;if(!H.read(request,bytes.data()+at,available,&read)){bytes.clear();break;}bytes.resize(at+read);}
    }
    if(request)H.close(request);if(connect)H.close(connect);H.close(session);
    if(bytes.empty())return nullptr;
    std::shared_ptr<NativeChrome::FaviconImage> image;
    if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)))return nullptr;
    {IWICImagingFactory* wic=nullptr;IWICStream* stream=nullptr;IWICBitmapDecoder* decoder=nullptr;IWICBitmapFrameDecode* frame=nullptr;IWICBitmapScaler* scaler=nullptr;IWICFormatConverter* converter=nullptr;UINT w=0,h=0;
        HRESULT hr=CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wic));
        if(SUCCEEDED(hr))hr=wic->CreateStream(&stream);if(SUCCEEDED(hr))hr=stream->InitializeFromMemory(bytes.data(),(DWORD)bytes.size());
        if(SUCCEEDED(hr))hr=wic->CreateDecoderFromStream(stream,nullptr,WICDecodeMetadataCacheOnLoad,&decoder);if(SUCCEEDED(hr))hr=decoder->GetFrame(0,&frame);if(SUCCEEDED(hr))hr=frame->GetSize(&w,&h);
        if(SUCCEEDED(hr)&&(!w||!h||w>8192||h>8192))hr=E_INVALIDARG;
        // 96 px on the short side: the 40 DIP tile stays sharp up to 240 % scaling.
        const double k=SUCCEEDED(hr)?std::min(1.0,96.0/std::min(w,h)):1;const UINT sw=std::max(1u,(UINT)std::lround(w*k)),sh=std::max(1u,(UINT)std::lround(h*k));
        if(SUCCEEDED(hr))hr=wic->CreateBitmapScaler(&scaler);if(SUCCEEDED(hr))hr=scaler->Initialize(frame,sw,sh,WICBitmapInterpolationModeFant);
        if(SUCCEEDED(hr))hr=wic->CreateFormatConverter(&converter);if(SUCCEEDED(hr))hr=converter->Initialize(scaler,GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom);
        if(SUCCEEDED(hr)){image=std::make_shared<NativeChrome::FaviconImage>();image->width=sw;image->height=sh;image->stride=sw*4;image->pixels.resize(image->stride*sh);hr=converter->CopyPixels(nullptr,image->stride,(UINT)image->pixels.size(),image->pixels.data());if(FAILED(hr))image.reset();}
        for(IUnknown* p:std::initializer_list<IUnknown*>{converter,scaler,frame,decoder,stream,wic})if(p)p->Release();}
    CoUninitialize();
    return image;
}
std::shared_ptr<const NativeChrome::FaviconImage> AudioArtwork(const std::wstring& url){
    if(url.empty())return nullptr;auto it=audioArt.find(url);if(it!=audioArt.end())return it->second;
    if(audioArtPending.count(url)||audioArtFailed.count(url)||audioArtPending.size()>=4||smoke)return nullptr;
    audioArtPending.insert(url);HWND target=window;
    std::thread([url,target]{AudioArtResult r{url,DownloadArtwork(url)};{std::lock_guard<std::mutex> lock(audioArtMutex);audioArtDone.push_back(std::move(r));}PostMessageW(target,AudioArtMessage,0,0);}).detach();
    return nullptr;
}
void RefreshAudio();
void AudioArtArrived(LPARAM){
    std::vector<AudioArtResult> done;{std::lock_guard<std::mutex> lock(audioArtMutex);done.swap(audioArtDone);}
    bool any=false;
    for(auto& r:done){audioArtPending.erase(r.url);
        if(!r.image){audioArtFailed.insert(r.url);Log(L"AUDIO artwork unavailable "+r.url);continue;}
        audioArt[r.url]=r.image;audioArtOrder.push_back(r.url);any=true;
        while(audioArtOrder.size()>32){audioArt.erase(audioArtOrder.front());audioArtOrder.erase(audioArtOrder.begin());}}
    if(any)RefreshAudio();
}

// ---- Model -> chrome / panel ---------------------------------------------------------------
std::vector<AU::Row> AudioRows(NativeChrome::Motion::Time now){
    std::vector<AU::TabView> views;
    for(int i=0;i<(int)pages.size();++i){auto& t=pages[i];views.push_back({t->closed?nullptr:&t->audio,t->title,i==current});}
    return AU::Rows(views,audioVolumes,now);
}
std::vector<NativeChrome::AudioPanel::Item> AudioItems(const std::vector<AU::Row>& rows){
    std::vector<NativeChrome::AudioPanel::Item> items;
    for(auto& r:rows){NativeChrome::AudioPanel::Item item;item.row=r;
        if(r.tab>=0&&r.tab<(int)pages.size())item.favicon=pages[r.tab]->favicon.image;if(!item.favicon)item.favicon=SiteIcon(r.site);
        item.artwork=AudioArtwork(r.artwork);items.push_back(std::move(item));}
    return items;
}
void InvalidateAudioIcon(){if(WorkspaceParked())return; /* a hidden profile's event: the window shows another profile */if(!chrome.audioShown)return;if(chrome.floating&&!chrome.PanelShown())return;RECT r=ChromePx(chrome.AudioIconDirty());InvalidateRect(window,&r,FALSE);}
void AudioWatchSession(bool on);   // below: the icon rests while the session is locked
// Housekeeping deadlines (sustained sound, the music hold, forgetting quiet entries).
void ArmAudioTimer(NativeChrome::Motion::Time now){
    NativeChrome::Motion::Wake w=audioToolbar.NextWake(now);bool listed=false;
    for(auto& t:pages){if(t->closed)continue;w=NativeChrome::Motion::Earlier(w,t->audio.NextWake(now));listed=listed||t->audio.heard;}
    if(listed)w=NativeChrome::Motion::Earlier(w,{NativeChrome::Motion::Milliseconds(60000),false}); // forget check
    KillTimer(window,AudioTimerId);if(w.delay&&!halted)SetTimer(window,AudioTimerId,(UINT)std::max<long long>(10,w.delay->count()),nullptr);
}
void RefreshAudio(){if(WorkspaceParked())return; /* a hidden profile's event: the window shows another profile */
    if(halted||!window)return;
    const auto now=NativeChrome::Motion::Now();bool music=false;
    for(auto& t:pages){if(t->closed)continue;auto& a=t->audio;
        if(a.heard&&a.Forgettable(now,audioVolumes.Custom(a.site)))a.heard=false;
        if(a.At(now)==AU::Kind::Media)music=true;}
    audioToolbar.Update(music,now);
    const auto rows=AudioRows(now);
    const bool shown=!rows.empty()||audioPanel.Visible();
    if(shown!=chrome.audioShown){chrome.audioShown=shown;chrome.audioIcon.Show(shown,now);if(!shown&&keyboardFocus=='V')keyboardFocus='Y';Layout();SyncAccessibility();
        Log(shown?L"AUDIO toolbar button shown":L"AUDIO toolbar button hidden");}
    const bool wasMusic=chrome.audioIcon.Music();
    chrome.audioIcon.Update(audioToolbar.Music(),now,motion.ReducedMotion());
    if(audioToolbar.Music())AudioWatchSession(true);
    if(wasMusic!=chrome.audioIcon.Music())Log(audioToolbar.Music()?L"AUDIO music playing":L"AUDIO music stopped");
    if(audioPanel.Visible())audioPanel.SetItems(AudioItems(rows));
    InvalidateAudioIcon();ScheduleMotion(now);ArmAudioTimer(now);
}
// ---- The moving icon's own surface ------------------------------------------------------------
AU::IconLayer audioLayer;bool audioLayerLeaving=false,audioLayerBroken=false,sessionLocked=false;NativeChrome::Motion::Time audioLayerBrokenAt{};
RECT audioLayerWaits{};NativeChrome::Motion::Time audioLayerWaitsAt{};   // the place the icon is at, and since when
constexpr long long AudioLayerRetryMs=5000;   // Windows refused the surface: the window draws the icon, and the surface is asked for again after this
constexpr bool AudioLayerUsed=false;   // off (23 Dec 2026): each time it took over from the window the icon was missing for one picture (34 of 56 window changes, never on 0.3.1980): the window draws every step
constexpr long long AudioLayerRestMs=250;   // it takes its own surface once the toolbar has kept still this long
bool AudioIconSteady();   // main.cpp: the toolbar (or column) that holds the button is on screen, painted by the window, and does not move
// The icon's place: its button's box (client DIP) and the whole pixels that hold it.
bool AudioIconPlace(D2D1_RECT_F& box,RECT& px){
    if(!window||halted||WorkspaceParked()||!chrome.audioShown||!AudioIconSteady())return false;
    const auto r=chrome.RegionRect('V');if(r.right<=r.left||r.bottom<=r.top)return false;
    box=ChromeClient(r);const float s=chrome.dpi/96.f;px={(LONG)std::floor(box.left*s),(LONG)std::floor(box.top*s),(LONG)std::ceil(box.right*s),(LONG)std::ceil(box.bottom*s)};
    RECT c{};GetClientRect(window,&c);RECT in{};return IntersectRect(&in,&px,&c)&&EqualRect(&in,&px);
}
// Can somebody see the icon? Not while the window is hidden, minimised, on another desktop (cloaked), entirely behind
// other windows where the icon is, or while the session is locked. Read again at most every AudioSeenMs.
constexpr long long AudioSeenMs=250,AudioUnseenMs=500;
bool AudioIconCovered(){
    RECT r=ChromePx(chrome.AudioIconDirty());MapWindowPoints(window,nullptr,reinterpret_cast<POINT*>(&r),2);
    for(POINT p:{POINT{r.left+1,r.top+1},POINT{r.right-2,r.top+1},POINT{r.left+1,r.bottom-2},POINT{r.right-2,r.bottom-2},POINT{(r.left+r.right)/2,(r.top+r.bottom)/2}}){
        if(!MonitorFromPoint(p,MONITOR_DEFAULTTONULL))continue;   // off every screen
        HWND h=WindowFromPoint(p);h=h?GetAncestor(h,GA_ROOT):nullptr;
        if(!h||h==window||(GetWindowLongW(h,GWL_EXSTYLE)&WS_EX_LAYERED))return false;   // ours, or one that may let it through
    }
    return true;
}
bool AudioIconSeen(NativeChrome::Motion::Time now,bool again=false){
    static bool seen=true;static NativeChrome::Motion::Time at{};
    if(!window||sessionLocked||motionMinimized||!IsWindowVisible(window)||IsIconic(window)){at={};return false;}
    if(!again&&at!=NativeChrome::Motion::Time{}&&AU::Ms(at,now)<AudioSeenMs)return seen;
    DWORD cloaked=0;if(FAILED(DwmGetWindowAttribute(window,DWMWA_CLOAKED,&cloaked,sizeof(cloaked))))cloaked=0;
    const bool was=seen;seen=!cloaked&&!AudioIconCovered();at=now;
    if(was!=seen)Log(seen?L"AUDIO icon seen again":L"AUDIO icon out of sight: its animation rests");
    return seen;
}
void AudioWatchSession(bool on){   // locked / unlocked (WM_WTSSESSION_CHANGE); wtsapi32 bound at run time like winhttp
    static bool watching=false;if(on==watching||!window)return;
    HMODULE m=LoadLibraryExW(L"wtsapi32.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);if(!m)return;
    if(on){auto f=reinterpret_cast<BOOL(WINAPI*)(HWND,DWORD)>(reinterpret_cast<void*>(GetProcAddress(m,"WTSRegisterSessionNotification")));watching=f&&f(window,0);if(!watching)Log(L"AUDIO session lock not watched "+std::to_wstring(GetLastError()));}
    else{auto f=reinterpret_cast<BOOL(WINAPI*)(HWND)>(reinterpret_cast<void*>(GetProcAddress(m,"WTSUnRegisterSessionNotification")));if(f)f(window);watching=false;}
}
void AudioSessionChanged(WPARAM what){   // 7 WTS_SESSION_LOCK, 8 WTS_SESSION_UNLOCK
    if(what!=7&&what!=8)return;sessionLocked=what==7;if(!sessionLocked){InvalidateAudioIcon();ScheduleMotion(NativeChrome::Motion::Now());}
}
// One picture of the glyph on its surface. The loop's pictures are kept (72 of them, one button): after the first
// round a step is a copy.
bool AudioLayerDraw(const AU::IconPose& pose,const D2D1_RECT_F& box,const RECT& px){
    static std::map<int,std::vector<uint32_t>> kept;static NativeChrome::Chrome::AudioInk keptLook;static RECT keptPx{};static D2D1_RECT_F keptBox{};static UINT keptDpi=0;static const uint32_t* shownBits=nullptr;static unsigned long long shownAt=0;
    const auto look=chrome.AudioLook(pose,chrome.audioState);const bool loop=pose.frame<AU::Icon::Loop&&look.ink.a>=1;
    if(!(keptLook==look)||!EqualRect(&keptPx,&px)||keptDpi!=chrome.dpi||memcmp(&keptBox,&box,sizeof box)!=0){kept.clear();keptLook=look;keptPx=px;keptBox=box;keptDpi=chrome.dpi;shownBits=nullptr;}
    auto& bits=kept[loop?pose.frame:-1];
    if((!loop||bits.empty())&&!chrome.RenderAudioGlyph(pose,look,box,{px.left,px.top},px.right-px.left,px.bottom-px.top,bits)){kept.clear();shownBits=nullptr;audioLayer.failed=L"drawing";audioLayer.error=0;return false;}
    if(loop&&shownBits==bits.data()&&shownAt==audioLayer.updates&&audioLayer.Shown())return true;   // already on screen
    if(!audioLayer.Put(window,px,bits))return false;
    shownBits=loop?bits.data():nullptr;shownAt=audioLayer.updates;return true;
}
// Back to the window: it paints the glyph first, then the surface goes (never a frame without the icon).
void AudioLayerEnd(){
    if(!audioLayer.Shown())return;
    audioLayerLeaving=true;InvalidateAudioIcon();UpdateWindow(window);audioLayerLeaving=false;audioLayer.Hide();
}
// The layout changed (or a full screen page, a hidden column...): the surface never stays where the button is not.
void AudioLayerCheck(){
    if(!audioLayer.Shown())return;D2D1_RECT_F box{};RECT px{};
    if(!AudioIconPlace(box,px)||!EqualRect(&px,&audioLayer.At())){audioLayer.Hide();InvalidateAudioIcon();}else audioLayer.Raise();
}
// One step of the animation. False: the window draws it.
bool AudioLayerStep(const AU::IconPose& pose,NativeChrome::Motion::Time now){
    D2D1_RECT_F box{};RECT px{};const bool place=AudioLayerUsed&&(!audioLayerBroken||AU::Ms(audioLayerBrokenAt,now)>=AudioLayerRetryMs)&&chrome.audioIcon.Animating()&&pose.frame>=0&&AudioIconPlace(box,px);
    if(!place){audioLayerWaits={};AudioLayerEnd();return false;}
    if(audioLayer.Shown()?!EqualRect(&px,&audioLayer.At()):!EqualRect(&px,&audioLayerWaits)){audioLayerWaits=px;audioLayerWaitsAt=now;AudioLayerEnd();return false;}
    const bool first=!audioLayer.Shown();if(first&&AU::Ms(audioLayerWaitsAt,now)<AudioLayerRestMs)return false;
    if(!AudioLayerDraw(pose,box,px)){
        if(!audioLayerBroken)Log(L"AUDIO icon surface refused, the window draws the icon: "+std::wstring(audioLayer.failed)+L" error "+std::to_wstring(audioLayer.error));
        audioLayerBroken=true;audioLayerBrokenAt=now;AudioLayerEnd();return false;
    }
    audioLayerBroken=false;
    if(first)InvalidateAudioIcon();   // once: the window's own glyph goes from under it
    return true;
}
// Around the window's own paint: the glyph is left out while the surface shows it at the same place, and follows the
// button's hover and press.
void AudioLayerBeforePaint(){
    D2D1_RECT_F box{};RECT px{};chrome.audioOnLayer=audioLayer.Shown()&&!audioLayerLeaving&&AudioIconPlace(box,px)&&EqualRect(&px,&audioLayer.At())&&chrome.audioIcon.Animating();
}
void AudioLayerAfterPaint(){
    const bool own=chrome.audioOnLayer;chrome.audioOnLayer=false;if(!audioLayer.Shown()||audioLayerLeaving)return;
    if(!own){audioLayer.Hide();return;}
    D2D1_RECT_F box{};RECT px{};if(!AudioIconPlace(box,px)||!EqualRect(&px,&audioLayer.At())){audioLayer.Hide();InvalidateAudioIcon();return;}
    const auto pose=chrome.audioIcon.At(NativeChrome::Motion::Now());if(pose.frame<0)audioLayer.Hide();else AudioLayerDraw(pose,box,px);
}
// Icon frames: the button only (called from InvalidateMotion).
void AudioFrame(NativeChrome::Motion::Time now){
    // A reduced-motion switch while the meter loops lands here first: the icon goes static at once.
    chrome.audioIcon.Update(audioToolbar.Music(),now,motion.ReducedMotion());chrome.audioIcon.Settle(now);
    if(chrome.audioIcon.Animating()&&!AudioIconSeen(now))return;   // out of sight: nothing to draw (the loop's place follows the time)
    if(AudioLayerStep(chrome.audioIcon.At(now),now))return;
    // Repaint only when the pose (frame, glyph, emphasis, fade) differs from the last one sent: a 14 fps
    // loop costs 14 small paints a second whatever the display rate or the other motion ticking.
    static NativeChrome::Audio::IconPose painted;static bool known=false;const auto pose=chrome.audioIcon.At(now);if(!known||pose!=painted){InvalidateAudioIcon();painted=pose;known=true;}
}
NativeChrome::Motion::Wake AudioNextWake(NativeChrome::Motion::Time now){
    if(!chrome.audioShown)return {};const auto wake=chrome.audioIcon.NextWake(now);if(!wake.delay||!chrome.audioIcon.Animating()||AudioIconSeen(now))return wake;
    // Out of sight. Minimised, hidden or locked: the event that brings the window back schedules the next step. Covered or
    // on another desktop: nothing announces the return, so look again now and then (no drawing).
    if(sessionLocked||motionMinimized||!window||!IsWindowVisible(window))return {};
    return {NativeChrome::Motion::Milliseconds(AudioUnseenMs),false};
}

// A window.open target's initial document script (scrollbar, vault): one readiness step each (popup-target.h).
// Unowned: it must settle the request even after its profile left the window. nullptr for an ordinary tab.
ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler* PopupScriptBarrier(const PopupHost::RequestPtr& popup,const wchar_t* what){
    if(!popup||popup->terminal)return nullptr;
    unownedCallbacks=true;
    auto* h=Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler,HRESULT,LPCWSTR>([popup,what=std::wstring(what)](HRESULT hr,LPCWSTR)->HRESULT{
        Workspace* owner=static_cast<Workspace*>(const_cast<void*>(popup->owner));
        if(popup->terminal||WorkspaceDead(owner))return S_OK;
        WorkspaceScope scope(owner);if(PopupQa()==L"script-fail")hr=E_FAIL;if(FAILED(hr))Log(L"POPUP initial script failed: "+what);popups.Step(popup,SUCCEEDED(hr));return S_OK;});
    unownedCallbacks=false;PopupHost::Registry::Arm(popup,1);return h;
}
// ---- Gains -----------------------------------------------------------------------------------
void InjectAudioScript(const std::shared_ptr<Tab>& t,const PopupHost::RequestPtr& popup){
    if(!t||t->closed||!t->view.p)return;
    if(!popup&&t->popupSetup){t->audioReinject=true;return;}   // a window.open target being set up: no removal now, re-injected once assigned
    if(!t->audioScript.empty()){t->view->RemoveScriptToExecuteOnDocumentCreated(t->audioScript.c_str());t->audioScript.clear();}
    std::weak_ptr<Tab> weak=t;const unsigned generation=++t->audioScriptGeneration;
    if(popup)unownedCallbacks=true;   // part of a window.open target's readiness: must settle it even after its profile left
    auto done=Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler,HRESULT,LPCWSTR>([weak,generation,popup](HRESULT hr,LPCWSTR id)->HRESULT{
        Workspace* popupOwner=popup?static_cast<Workspace*>(const_cast<void*>(popup->owner)):nullptr;
        if(popup&&(popup->terminal||WorkspaceDead(popupOwner)))return S_OK;
        std::optional<WorkspaceScope> popupScope;if(popup)popupScope.emplace(popupOwner);
        auto tab=weak.lock();if(!tab||tab->closed||!tab->view.p){if(popup)popups.Finish(popup,false);return S_OK;}
        if(FAILED(hr)||!id){Log(L"AUDIO script injection failed");if(popup)popups.Step(popup,false);return S_OK;}
        if(generation!=tab->audioScriptGeneration){tab->view->RemoveScriptToExecuteOnDocumentCreated(id);return S_OK;} // a newer table won
        tab->audioScript=id;if(popup)popups.Step(popup,true);return S_OK;});
    if(popup){unownedCallbacks=false;PopupHost::Registry::Arm(popup,1);}
    if(FAILED(t->view->AddScriptToExecuteOnDocumentCreated(AU::Script(audioVolumes).c_str(),done))){Log(L"AUDIO AddScriptToExecuteOnDocumentCreated failed");if(popup)popups.Finish(popup,false);}
    done->Release();
}
void PostAudioGain(const std::shared_ptr<Tab>& t){
    if(!t||t->closed||!t->view.p)return;const auto site=AU::SiteKey(t->uri);if(site.empty())return;
    t->view->PostWebMessageAsJson(AU::GainMessage(audioVolumes.Get(site)).c_str());
}
// The panel moved a slider (every pointer move) or a gesture ended (commit).
void AudioVolumeChanged(const std::wstring& site,int percent,bool commit){
    const bool changed=audioVolumes.Set(site,percent);
    if(changed)for(auto& t:pages)if(!t->closed&&AU::SiteKey(t->uri)==site)PostAudioGain(t);
    if(changed)audioScriptDirty=true;
    // Persisting and re-injecting the starting table wait for the end of the gesture (and 400 ms of rest).
    if(commit&&audioScriptDirty){KillTimer(window,AudioSaveTimerId);SetTimer(window,AudioSaveTimerId,400,nullptr);}
    // One log line per gesture, not per pointer move: each line opens and closes the log file on the UI thread.
    if(commit)Log(L"AUDIO volume "+site+L" "+std::to_wstring(audioVolumes.Get(site))+L"%");
}
void AudioSaveDue(){
    KillTimer(window,AudioSaveTimerId);if(!audioScriptDirty)return;audioScriptDirty=false;
    SaveAudioVolumes();for(auto& t:pages)InjectAudioScript(t,nullptr);
}

// ---- Engine events ---------------------------------------------------------------------------
bool AudioPageMessage(const std::shared_ptr<Tab>& t,const std::wstring& message,const std::wstring& source){
    if(!AU::IsReport(message))return false;
    if(!t||t->closed)return true;
    if(AU::SiteKey(source)!=AU::SiteKey(t->uri))return true;   // SEC-25: only the tab's own site reports for it (a left document's late report is dropped)
    AU::Report r;if(!AU::ParseReport(message,r))return true;
    const auto site=AU::SiteKey(t->uri);if(site.empty())return true;
    t->audio.SiteChanged(site,NativeChrome::Motion::Now());
    // First report of a document: make sure it plays at the site's current level.
    if(message.find(L"\"h\":1")!=std::wstring::npos&&audioVolumes.Custom(site))PostAudioGain(t);
    if(r!=t->audio.report){t->audio.report=r;RefreshAudio();}
    return true;
}
void AudioSiteChanged(const std::shared_ptr<Tab>& t){
    if(!t||t->closed)return;const auto site=AU::SiteKey(t->uri);
    if(site!=t->audio.site){t->audio.SiteChanged(site,NativeChrome::Motion::Now());RefreshAudio();}
}
void AudioAudibleChanged(const std::shared_ptr<Tab>& t){
    if(!t||t->closed||!t->view.p)return;Com<ICoreWebView2_8> v8;BOOL audible=FALSE,muted=FALSE;
    if(FAILED(t->view->QueryInterface(IID_ICoreWebView2_8,(void**)&v8.p))||!v8.p)return;
    v8->get_IsDocumentPlayingAudio(&audible);v8->get_IsMuted(&muted);
    const auto now=NativeChrome::Motion::Now();t->audio.SiteChanged(AU::SiteKey(t->uri),now);t->audio.muted=muted!=FALSE;
    if(t->audio.site.empty())return; // only web sites are listed (their volume is per site)
    if(t->audio.SetAudible(audible!=FALSE,now)){Log(std::wstring(L"AUDIO ")+(audible?L"audible ":L"silent ")+t->audio.site);RefreshAudio();}
}
void RegisterAudio(const std::shared_ptr<Tab>& t,const PopupHost::RequestPtr& popup){
    InjectAudioScript(t,popup);
    std::weak_ptr<Tab> weak=t;EventRegistrationToken token{};Com<ICoreWebView2_8> v8;
    if(FAILED(t->view->QueryInterface(IID_ICoreWebView2_8,(void**)&v8.p))||!v8.p){Log(L"AUDIO ICoreWebView2_8 unavailable: sites are not listed");return;}
    auto audible=Callback<ICoreWebView2IsDocumentPlayingAudioChangedEventHandler,ICoreWebView2*,IUnknown*>([weak](ICoreWebView2*,IUnknown*)->HRESULT{if(!halted)AudioAudibleChanged(weak.lock());return S_OK;});
    if(FAILED(v8->add_IsDocumentPlayingAudioChanged(audible,&token)))Log(L"AUDIO add_IsDocumentPlayingAudioChanged failed");audible->Release();
    auto muted=Callback<ICoreWebView2IsMutedChangedEventHandler,ICoreWebView2*,IUnknown*>([weak](ICoreWebView2*,IUnknown*)->HRESULT{if(!halted)AudioAudibleChanged(weak.lock());return S_OK;});
    if(FAILED(v8->add_IsMutedChanged(muted,&token)))Log(L"AUDIO add_IsMutedChanged failed");muted->Release();
}

// ---- Toolbar button and panel ----------------------------------------------------------------
void ShowAudio(bool keyboard){
    if(!audioPanel.Window()||!chrome.audioShown)return;
    FocusAnchor(L"audio"); // Mode Focus: the panel at rest, the audio panel hangs from its button
    const auto* r=[]()->const NativeChrome::Region*{for(auto& x:chrome.regions)if(x.id=='V')return &x;return nullptr;}();if(!r)return;
    audioPanel.SetItems(AudioItems(AudioRows(NativeChrome::Motion::Now())));
    RECT anchor=ChromePx(r->rect);MapWindowPoints(window,nullptr,(POINT*)&anchor,2);
    RECT bounds{};GetClientRect(window,&bounds);MapWindowPoints(window,nullptr,(POINT*)&bounds,2);
    // #127 (Designer, answer 7): from the column, above the button aligned on the column (complete), right of the
    // column aligned on the button's bottom (compact); it overflows onto the page.
    POINT at{};const POINT* side=nullptr;if(chrome.sidebar){const auto& L=chrome.SideColumn();POINT o{0,0};ClientToScreen(window,&o);const float gap=NativeChrome::AudioPanel::Layout::anchorGap;
        at=L.mode==NativeChrome::Sidebar::Mode::Complete?POINT{o.x+S(L.footerLine.left),anchor.top-S(gap)}:POINT{o.x+S(L.column+gap),anchor.bottom};side=&at;}
    chrome.latched='V';InvalidateChrome();audioPanel.Show(anchor,bounds,keyboard,side);
    Log(L"AUDIO panel opened rows="+std::to_wstring(audioPanel.Items().size()));
}
// Docked drawers share the window's right strip: one at a time.
void CloseAudioDrawer(){if(audioPanel.Docked())audioPanel.Close(false);}
void CloseOtherDrawers(){HideSuggestions();CloseDownloadSurfaces();settingsDrawer.Hide(false,true);historyDrawer.Hide(false,true);bookmarksDrawer.Hide(false,true);SyncUpdateToastReserve();}
void ToggleAudio(bool keyboard){if(audioPanel.Visible())audioPanel.Close(keyboard);else ShowAudio(keyboard);}
void CreateAudioPanel(){
    NativeChrome::AudioPanel::Hooks hooks;
    hooks.volume=[](const std::wstring& site,int percent,bool commit){AudioVolumeChanged(site,percent,commit);};
    hooks.show=[](int tab){if(tab>=0&&tab<(int)pages.size())Select(tab);};
    // « Voir tout »: the drawer takes the window's right strip, from the chrome's lower edge down.
    hooks.drawerOpening=[]{DrawerOpening();CloseOtherDrawers();};   // #143: the side panel ready first (side Focus: the column at rest)
    hooks.drawerArea=[]()->RECT{RECT r{};GetClientRect(window,&r);r.top=S(chrome.floating?FM::DrawerTop(chrome.bandShown,chrome.panelAbove.banner):chrome.ContentTop());if(chrome.floating){r.right-=S(FM::pageInset);r.bottom-=S(FM::drawerBottom);}if(NativeChrome::Downloads::DrawerLayout::liveLeft)r.left+=S(NativeChrome::Downloads::DrawerLayout::liveDock);MapWindowPoints(window,nullptr,(POINT*)&r,2);return r;};   // Mode Focus: 4 DIP under the floating panel; #143: the side panel's layouts dock it against the panel
    hooks.drawerLeft=[]{return NativeChrome::Downloads::DrawerLayout::liveLeft;};
    hooks.closed=[](bool keyboard){
        SyncLatch();
        // Keyboard: back to the button that opened it (it may have gone if the last site left).
        if(keyboard&&!halted){SetFocus(window);keyboardFocus=chrome.audioShown?'V':'Y';keyboardModality=true;InvalidateChrome();SyncAccessibility();}
        RefreshAudio();};
    if(!audioPanel.Create(instance,window,base,std::move(hooks)))Log(L"AUDIO panel unavailable");
}
