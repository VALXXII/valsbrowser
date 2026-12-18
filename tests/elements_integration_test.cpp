// Contracts of src/elements-integration.h exercised on the production handlers, without
// a window, WebView2 or any component window (they are not created): every deferral is
// completed exactly once, nothing is granted by default, the sandbox bridge only accepts
// its own tab, exact source and token, and the sandbox host only loads when the user asked.
#include "../src/main.cpp"
// contextToast is the notice stack (src/toast-stack.h): a check that shows one notice and presses its button, or
// renders it, works on the newest card.
static NativeChrome::ContextToast::Toast* NewestToast(){const size_t n=contextToast.CountForTest();return n?contextToast.CardForTest(n-1):nullptr;}
// A notice whose content changes in place takes a press only once the new content is half visible (src/context-toast.h,
// Takes): the press waits for that, up to 3 s, as a person's would.
static void ActivateNewest(int hit){auto* c=NewestToast();if(!c)return;for(int i=0;i<200&&!c->TakesForTest(hit,NativeChrome::Motion::Now());++i)Sleep(15);c->ActivateForTest(hit);}
#include <cstdio>
#include <cstdlib>

static int failures=0;
void Expect(bool ok,const char* message){if(!ok){std::fprintf(stderr,"FAIL: %s\n",message);++failures;}}
template<class I> struct Fake : I {
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID,void** out) override{if(out)*out=nullptr;return E_NOINTERFACE;}
    ULONG STDMETHODCALLTYPE AddRef() override{return 2;}
    ULONG STDMETHODCALLTYPE Release() override{return 1;}
};
LPWSTR Dup(const wchar_t* s){size_t n=(wcslen(s)+1)*sizeof(wchar_t);auto p=(LPWSTR)CoTaskMemAlloc(n);memcpy(p,s,n);return p;}
struct Deferral : Fake<ICoreWebView2Deferral> { int completed=0; HRESULT STDMETHODCALLTYPE Complete() override{++completed;return S_OK;} };
struct DialogArgs : Fake<ICoreWebView2ScriptDialogOpeningEventArgs> {
    Deferral deferral; int accepted=0; COREWEBVIEW2_SCRIPT_DIALOG_KIND kind=COREWEBVIEW2_SCRIPT_DIALOG_KIND_CONFIRM; std::wstring uri=L"https://exemple.test/page",message=L"Continuer ?";
    HRESULT STDMETHODCALLTYPE get_Uri(LPWSTR* v) override{*v=Dup(uri.c_str());return S_OK;}
    HRESULT STDMETHODCALLTYPE get_Kind(COREWEBVIEW2_SCRIPT_DIALOG_KIND* v) override{*v=kind;return S_OK;}
    HRESULT STDMETHODCALLTYPE get_Message(LPWSTR* v) override{*v=Dup(message.c_str());return S_OK;}
    HRESULT STDMETHODCALLTYPE Accept() override{++accepted;return S_OK;}
    HRESULT STDMETHODCALLTYPE get_DefaultText(LPWSTR* v) override{*v=Dup(L"");return S_OK;}
    HRESULT STDMETHODCALLTYPE get_ResultText(LPWSTR* v) override{*v=Dup(L"");return S_OK;}
    HRESULT STDMETHODCALLTYPE put_ResultText(LPCWSTR) override{return S_OK;}
    HRESULT STDMETHODCALLTYPE GetDeferral(ICoreWebView2Deferral** d) override{*d=&deferral;return S_OK;}
};
struct PermissionArgs : Fake<ICoreWebView2PermissionRequestedEventArgs> {
    Deferral deferral; COREWEBVIEW2_PERMISSION_STATE state=COREWEBVIEW2_PERMISSION_STATE_DEFAULT; int writes=0;
    COREWEBVIEW2_PERMISSION_KIND kind=COREWEBVIEW2_PERMISSION_KIND_CAMERA; std::wstring uri=L"https://meet.exemple.test/";
    explicit PermissionArgs(COREWEBVIEW2_PERMISSION_KIND k=COREWEBVIEW2_PERMISSION_KIND_CAMERA):kind(k){}
    HRESULT STDMETHODCALLTYPE get_Uri(LPWSTR* v) override{*v=Dup(uri.c_str());return S_OK;}
    HRESULT STDMETHODCALLTYPE get_PermissionKind(COREWEBVIEW2_PERMISSION_KIND* v) override{*v=kind;return S_OK;}
    HRESULT STDMETHODCALLTYPE get_IsUserInitiated(BOOL* v) override{*v=TRUE;return S_OK;}
    HRESULT STDMETHODCALLTYPE get_State(COREWEBVIEW2_PERMISSION_STATE* v) override{*v=state;return S_OK;}
    HRESULT STDMETHODCALLTYPE put_State(COREWEBVIEW2_PERMISSION_STATE v) override{state=v;++writes;return S_OK;}
    HRESULT STDMETHODCALLTYPE GetDeferral(ICoreWebView2Deferral** d) override{*d=&deferral;return S_OK;}
};
struct FakeCert : Fake<ICoreWebView2ClientCertificate> {
    std::wstring name, issuer; double to = 0;
    FakeCert(std::wstring n, std::wstring i, double t) : name(std::move(n)), issuer(std::move(i)), to(t) {}
    HRESULT STDMETHODCALLTYPE get_Subject(LPWSTR* v) override{*v=Dup((L"CN="+name).c_str());return S_OK;}
    HRESULT STDMETHODCALLTYPE get_Issuer(LPWSTR* v) override{*v=Dup(issuer.c_str());return S_OK;}
    HRESULT STDMETHODCALLTYPE get_ValidFrom(double* v) override{*v=0;return S_OK;}
    HRESULT STDMETHODCALLTYPE get_ValidTo(double* v) override{*v=to;return S_OK;}
    HRESULT STDMETHODCALLTYPE get_DerEncodedSerialNumber(LPWSTR* v) override{*v=Dup(L"01");return S_OK;}
    HRESULT STDMETHODCALLTYPE get_DisplayName(LPWSTR* v) override{*v=Dup(name.c_str());return S_OK;}
    HRESULT STDMETHODCALLTYPE ToPemEncoding(LPWSTR* v) override{*v=Dup(L"");return S_OK;}
    HRESULT STDMETHODCALLTYPE get_PemEncodedIssuerCertificateChain(ICoreWebView2StringCollection** v) override{*v=nullptr;return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE get_Kind(COREWEBVIEW2_CLIENT_CERTIFICATE_KIND* v) override{*v=COREWEBVIEW2_CLIENT_CERTIFICATE_KIND_OTHER;return S_OK;}
};
struct FakeCertList : Fake<ICoreWebView2ClientCertificateCollection> {
    std::vector<FakeCert*> items;
    HRESULT STDMETHODCALLTYPE get_Count(UINT32* v) override{*v=(UINT32)items.size();return S_OK;}
    HRESULT STDMETHODCALLTYPE GetValueAtIndex(UINT32 i,ICoreWebView2ClientCertificate** v) override{if(i>=items.size())return E_INVALIDARG;*v=items[i];return S_OK;}
};
struct CertArgs : Fake<ICoreWebView2ClientCertificateRequestedEventArgs> {
    Deferral deferral; FakeCertList list; ICoreWebView2ClientCertificate* selected=nullptr; BOOL cancel=FALSE,handled=FALSE; int port=443;
    HRESULT STDMETHODCALLTYPE get_Host(LPWSTR* v) override{*v=Dup(L"intranet.exemple.test");return S_OK;}
    HRESULT STDMETHODCALLTYPE get_Port(int* v) override{*v=port;return S_OK;}
    HRESULT STDMETHODCALLTYPE get_IsProxy(BOOL* v) override{*v=FALSE;return S_OK;}
    HRESULT STDMETHODCALLTYPE get_AllowedCertificateAuthorities(ICoreWebView2StringCollection** v) override{*v=nullptr;return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE get_MutuallyTrustedCertificates(ICoreWebView2ClientCertificateCollection** v) override{*v=&list;return S_OK;}
    HRESULT STDMETHODCALLTYPE get_SelectedCertificate(ICoreWebView2ClientCertificate** v) override{*v=selected;return S_OK;}
    HRESULT STDMETHODCALLTYPE put_SelectedCertificate(ICoreWebView2ClientCertificate* v) override{selected=v;return S_OK;}
    HRESULT STDMETHODCALLTYPE get_Cancel(BOOL* v) override{*v=cancel;return S_OK;}
    HRESULT STDMETHODCALLTYPE put_Cancel(BOOL v) override{cancel=v;return S_OK;}
    HRESULT STDMETHODCALLTYPE get_Handled(BOOL* v) override{*v=handled;return S_OK;}
    HRESULT STDMETHODCALLTYPE put_Handled(BOOL v) override{handled=v;return S_OK;}
    HRESULT STDMETHODCALLTYPE GetDeferral(ICoreWebView2Deferral** d) override{*d=&deferral;return S_OK;}
};
struct AuthArgs : Fake<ICoreWebView2BasicAuthenticationRequestedEventArgs> {
    Deferral deferral; BOOL cancel=FALSE;
    HRESULT STDMETHODCALLTYPE get_Uri(LPWSTR* v) override{*v=Dup(L"https://intranet.exemple.test/");return S_OK;}
    HRESULT STDMETHODCALLTYPE get_Challenge(LPWSTR* v) override{*v=Dup(L"Basic realm=\"x\"");return S_OK;}
    HRESULT STDMETHODCALLTYPE get_Response(ICoreWebView2BasicAuthenticationResponse** r) override{*r=nullptr;return E_FAIL;}
    HRESULT STDMETHODCALLTYPE get_Cancel(BOOL* v) override{*v=cancel;return S_OK;}
    HRESULT STDMETHODCALLTYPE put_Cancel(BOOL v) override{cancel=v;return S_OK;}
    HRESULT STDMETHODCALLTYPE GetDeferral(ICoreWebView2Deferral** d) override{*d=&deferral;return S_OK;}
};
struct ExternalArgs : Fake<ICoreWebView2LaunchingExternalUriSchemeEventArgs> {
    Deferral deferral; BOOL cancel=FALSE; const wchar_t* uri=L"mailto:demo@exemple.test";
    HRESULT STDMETHODCALLTYPE get_Uri(LPWSTR* v) override{*v=Dup(uri);return S_OK;}
    HRESULT STDMETHODCALLTYPE get_InitiatingOrigin(LPWSTR* v) override{*v=Dup(L"https://exemple.test");return S_OK;}
    HRESULT STDMETHODCALLTYPE get_IsUserInitiated(BOOL* v) override{*v=TRUE;return S_OK;}
    HRESULT STDMETHODCALLTYPE get_Cancel(BOOL* v) override{*v=cancel;return S_OK;}
    HRESULT STDMETHODCALLTYPE put_Cancel(BOOL v) override{cancel=v;return S_OK;}
    HRESULT STDMETHODCALLTYPE GetDeferral(ICoreWebView2Deferral** d) override{*d=&deferral;return S_OK;}
};
// QA Fenêtres 17: a window a page asks for (window.open, a link with target=_blank), clicked for or not, and the frame
// that asked (OriginalSourceFrameInfo; frameKnown=false: an engine that does not say).
struct FrameInfoFake : Fake<ICoreWebView2FrameInfo> {
    std::wstring source;
    HRESULT STDMETHODCALLTYPE get_Name(LPWSTR* v) override{*v=Dup(L"");return S_OK;}
    HRESULT STDMETHODCALLTYPE get_Source(LPWSTR* v) override{*v=Dup(source.c_str());return S_OK;}
};
struct NewWindowArgs : Fake<ICoreWebView2NewWindowRequestedEventArgs3> {
    Deferral deferral; std::wstring uri; BOOL user=TRUE,handled=FALSE; int deferrals=0; FrameInfoFake frame; bool frameKnown=true;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** out) override{
        if(!out)return E_POINTER;*out=nullptr;
        if(frameKnown&&IsEqualIID(id,IID_ICoreWebView2NewWindowRequestedEventArgs3)){*out=static_cast<ICoreWebView2NewWindowRequestedEventArgs3*>(this);return S_OK;}
        return E_NOINTERFACE;}
    HRESULT STDMETHODCALLTYPE get_Name(LPWSTR* v) override{*v=Dup(L"");return S_OK;}
    HRESULT STDMETHODCALLTYPE get_OriginalSourceFrameInfo(ICoreWebView2FrameInfo** v) override{*v=&frame;return S_OK;}
    HRESULT STDMETHODCALLTYPE get_Uri(LPWSTR* v) override{*v=Dup(uri.c_str());return S_OK;}
    HRESULT STDMETHODCALLTYPE put_NewWindow(ICoreWebView2*) override{return S_OK;}
    HRESULT STDMETHODCALLTYPE get_NewWindow(ICoreWebView2** v) override{*v=nullptr;return S_OK;}
    HRESULT STDMETHODCALLTYPE put_Handled(BOOL v) override{handled=v;return S_OK;}
    HRESULT STDMETHODCALLTYPE get_Handled(BOOL* v) override{*v=handled;return S_OK;}
    HRESULT STDMETHODCALLTYPE get_IsUserInitiated(BOOL* v) override{*v=user;return S_OK;}
    HRESULT STDMETHODCALLTYPE GetDeferral(ICoreWebView2Deferral** d) override{++deferrals;*d=&deferral;return S_OK;}
    HRESULT STDMETHODCALLTYPE get_WindowFeatures(ICoreWebView2WindowFeatures** v) override{*v=nullptr;return E_NOTIMPL;}
};
struct StartingArgs : Fake<ICoreWebView2NavigationStartingEventArgs> {
    BOOL cancel=FALSE;
    HRESULT STDMETHODCALLTYPE get_Uri(LPWSTR* v) override{*v=Dup(L"");return S_OK;}
    HRESULT STDMETHODCALLTYPE get_IsUserInitiated(BOOL* v) override{*v=FALSE;return S_OK;}
    HRESULT STDMETHODCALLTYPE get_IsRedirected(BOOL* v) override{*v=FALSE;return S_OK;}
    HRESULT STDMETHODCALLTYPE get_RequestHeaders(ICoreWebView2HttpRequestHeaders** v) override{*v=nullptr;return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE get_Cancel(BOOL* v) override{*v=cancel;return S_OK;}
    HRESULT STDMETHODCALLTYPE put_Cancel(BOOL v) override{cancel=v;return S_OK;}
    HRESULT STDMETHODCALLTYPE get_NavigationId(UINT64* v) override{*v=1;return S_OK;}
};
std::wstring Message(const std::wstring& token,const wchar_t* command,const wchar_t* variant){
    return L"{\"token\":\""+token+L"\",\"command\":\""+command+L"\",\"variant\":\""+variant+L"\"}";
}
int main(){
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    base=L"build\\elements-integration";
    auto live=std::make_shared<Tab>(),closed=std::make_shared<Tab>();live->uri=L"https://exemple.test/page";live->home=false;closed->closed=true;
    pages={live};current=0;

    // Script dialogs: no dialog surface (window-less run) = cancelled, deferral completed once.
    {DialogArgs a;ScriptDialogOpening(live,&a);Expect(a.deferral.completed==1&&a.accepted==0,"dialog without surface: cancelled, deferral completed once");}
    {DialogArgs a;ScriptDialogOpening(closed,&a);Expect(a.deferral.completed==1&&a.accepted==0,"dialog of a closed tab: deferral completed once, never accepted");}
    {DialogArgs a;a.kind=COREWEBVIEW2_SCRIPT_DIALOG_KIND_BEFOREUNLOAD;ScriptDialogOpening(nullptr,&a);Expect(a.deferral.completed==1&&a.accepted==0,"beforeunload of a vanished tab: stays on the page");}
    // Permissions: never granted without an answer; explicit deny, deferral completed once.
    {PermissionArgs a;PermissionRequested(live,&a);Expect(a.deferral.completed==1&&a.state==COREWEBVIEW2_PERMISSION_STATE_DENY,"permission without prompt surface: denied, completed once");}
    {PermissionArgs a;PermissionRequested(closed,&a);Expect(a.deferral.completed==1&&a.state==COREWEBVIEW2_PERMISSION_STATE_DENY,"permission of a closed tab: denied, completed once");}
    // HTTP authentication: cancelled, completed once, no credentials written.
    {AuthArgs a;BasicAuthenticationRequested(live,&a);Expect(a.deferral.completed==1&&a.cancel==TRUE,"auth without prompt surface: cancelled, completed once");}
    {AuthArgs a;BasicAuthenticationRequested(closed,&a);Expect(a.deferral.completed==1&&a.cancel==TRUE,"auth of a closed tab: cancelled, completed once");}
    // External protocols: the engine's own launch is always cancelled; refused schemes never reach a prompt.
    {ExternalArgs a;LaunchingExternalUriScheme(live,&a);Expect(a.cancel==TRUE&&a.deferral.completed==1,"external scheme: engine launch cancelled, deferral completed once");}
    {ExternalArgs a;a.uri=L"ms-msdt:/id PCWDiagnostic";LaunchingExternalUriScheme(live,&a);Expect(a.cancel==TRUE&&a.deferral.completed==1,"dangerous scheme refused");}
    // A window toward an application (a figma:// link with target=_blank, window.open('zoommtg:…') on a click): the same
    // question in the opener's page, only for a scheme Windows has an application for; never a window, never a refused scheme.
    {bool (*yes)(const std::wstring&)=[](const std::wstring&){return true;};bool (*no)(const std::wstring&)=[](const std::wstring&){return false;};
     Expect(ExternalAppWindowRequested(live,L"figma://file/abc",L"https://exemple.test/page",true,yes),"application window on a click: asked in the page");
     Expect(ExternalAppWindowRequested(live,L"figma://file/abc",L"https://frame.exemple.test/embed",true,yes),"application window from a frame: asked (no remembering offered)");
     Expect(!ExternalAppWindowRequested(live,L"figma://file/abc",L"",false,yes),"application window without a click: dropped");
     Expect(!ExternalAppWindowRequested(live,L"figma://file/abc",L"",true,no),"no application for the scheme: nothing asked");
     Expect(!ExternalAppWindowRequested(live,L"ms-msdt:/id PCWDiagnostic",L"",true,yes)&&!ExternalAppWindowRequested(live,L"search-ms:query=x",L"",true,yes),"dangerous scheme in a new window: refused");
     Expect(!ExternalAppWindowRequested(closed,L"figma://file/abc",L"",true,yes)&&!ExternalAppWindowRequested(nullptr,L"figma://file/abc",L"",true,yes),"closed or vanished opener: nothing asked");
     Expect(!ExternalAppWindowRequested(live,L"https://www.figma.com/file/abc",L"",true,yes)&&!ExternalAppWindowRequested(live,L"javascript:alert(1)",L"",true,yes)&&!ExternalAppWindowRequested(live,L"about:srcdoc",L"",true,yes),"pages and scripts are never an application");
     int settled=0;AskExternalApp(live,L"figma://file/abc",L"",true,[&settled]{++settled;});Expect(settled==1,"application question without a surface: settled once, nothing launched");
     // « Toujours autoriser ce site à ouvrir les liens … » in a private window: kept for its session only (nothing written),
     // the pair skips the question for the page's own site only, Réglages forgets it. No application is ever started here
     // (test hook BROWSER_TEST_EXTERNAL_NO_LAUNCH, and a scheme no application has).
     {SetEnvironmentVariableW(L"BROWSER_TEST_EXTERNAL_NO_LAUNCH",L"1");const bool wasPrivate=privateWindow;privateWindow=true;
      const wchar_t* link=L"browser-test-app://file/abc";
      Expect(ExternalAppsAllowed().empty()&&AskExternalApp(live,link,L"",true,nullptr),"nothing remembered: the question");
      {OP::Result r;r.action=OP::Action::Cancel;r.remember=true;ExternalAppAnswered(r,L"https://exemple.test",L"browser-test-app",link);
       Expect(ExternalAppsAllowed().empty(),"« Annuler » with the box ticked: nothing remembered");
       r.action=OP::Action::Open;r.remember=false;ExternalAppAnswered(r,L"https://exemple.test",L"browser-test-app",link);
       Expect(ExternalAppsAllowed().empty(),"« Ouvrir » without the box: nothing remembered");
       r.remember=true;ExternalAppAnswered(r,L"https://exemple.test",L"browser-test-app",link);
       Expect(ExternalAppsAllowed().size()==1&&NativeChrome::ExternalAppGrants::Contains(ExternalAppsAllowed(),L"https://exemple.test",L"browser-test-app"),"« Ouvrir » with the box ticked: the site + scheme kept");}
      {OP::Spec s;s.kind=OP::Kind::ExternalApp;s.origin=L"exemple.test";s.detail=link;NativeChrome::Modal::Result m;m.button=OP::Id::Accept;m.checked=true;
       const auto page=OP::Map(s,m);s.frame=L"embed.autre.test";const auto frame=OP::Map(s,m);m.button=OP::Id::Cancel;s.frame.clear();const auto cancel=OP::Map(s,m);
       Expect(page.action==OP::Action::Open&&page.remember&&frame.action==OP::Action::Open&&!frame.remember&&cancel.action==OP::Action::Cancel,"the box: remembered with « Ouvrir » for the page, never for an embedded frame");}
      Expect(ExternalAppsAllowed().size()==1,"private window: the pair kept for its session");
      int skipped=0;Expect(!AskExternalApp(live,link,L"",true,[&skipped]{++skipped;})&&skipped==1,"remembered pair: no question, settled once");
      Expect(AskExternalApp(live,link,L"https://embed.autre.test/frame",true,nullptr),"a third-party frame of the page: the question again");
      Expect(AskExternalApp(live,L"browser-other-app://x",L"",true,nullptr),"another application of the same site: the question");
      SetSitePermission(L"https://exemple.test",BrowserSettings::Permission::ExternalApp,BrowserSettings::PermissionState::Ask);
      Expect(ExternalAppsAllowed().empty()&&AskExternalApp(live,link,L"",true,nullptr),"Réglages « Demander »: forgotten, the question again");
      SetExternalAppAllowed(L"https://exemple.test",L"browser-test-app",true);SetExternalAppAllowed(L"https://autre.test",L"zoommtg",true);
      SetSitePermission(L"https://exemple.test",BrowserSettings::Permission::ExternalApp,BrowserSettings::PermissionState::Allow);
      Expect(ExternalAppsAllowed().size()==2,"Réglages « Autoriser » on an allowed row: unchanged");
      SetExternalAppAllowed(L"",L"",false);Expect(ExternalAppsAllowed().empty(),"every site forgotten");
      privateWindow=wasPrivate;}
     Expect(!ExternalSchemeRegistered(L"browser-test-no-such-app-scheme:x")&&!ExternalSchemeRegistered(L"no-colon")&&!ExternalSchemeRegistered(L":x"),"unregistered scheme: no application");}
    Expect(ExternalSchemeRefused(L"FILE:///c:/windows")&&ExternalSchemeRefused(L"search-ms:query=x")&&ExternalSchemeRefused(L"javascript:alert(1)")&&!ExternalSchemeRefused(L"mailto:a@b.c")&&!ExternalSchemeRefused(L"zoommtg://join"),"external scheme denylist");
    Expect(ExternalSchemeRefused(L"c:\\windows\\x.exe")&&ExternalSchemeRefused(L"1app:x")&&ExternalSchemeRefused(L"a b:x")&&ExternalSchemeRefused(L"\x00e9t\x00e9:x")&&!ExternalSchemeRefused(L"ms-settings:privacy")&&!ExternalSchemeRefused(L"web+app.v2:x"),"SEC-22: external scheme shape ([a-z][a-z0-9+.-]+)");
    // Sandbox host matching: exact host only.
    Expect(IsSandboxUri(L"https://browser-debug.invalid/sandbox")&&IsSandboxUri(L"HTTPS://BROWSER-DEBUG.INVALID/sandbox?x")&&IsSandboxUri(L"https://browser-debug.invalid"),"sandbox URI recognised");
    Expect(!IsSandboxUri(L"https://browser-debug.invalid.evil.test/sandbox")&&!IsSandboxUri(L"http://browser-debug.invalid/sandbox")&&!IsSandboxUri(L"https://evil.test/https://browser-debug.invalid/"),"look-alike hosts are not the sandbox");
    // Sandbox navigation guard: only a navigation the browser started for this tab.
    {StartingArgs a;auto t=std::make_shared<Tab>();Expect(SandboxNavigationStarting(t,&a,NativeChrome::DebugSandbox::Url)&&a.cancel==TRUE&&!t->sandbox,"page-initiated sandbox navigation cancelled");}
    {StartingArgs a;auto t=std::make_shared<Tab>();t->sandboxPending=true;Expect(!SandboxNavigationStarting(t,&a,NativeChrome::DebugSandbox::Url)&&a.cancel==FALSE&&t->sandbox&&!t->sandboxPending,"user-opened sandbox navigation allowed once");
     StartingArgs again;Expect(SandboxNavigationStarting(t,&again,NativeChrome::DebugSandbox::Url)&&again.cancel==TRUE,"a new-document navigation back to the sandbox needs the user again");}
    {StartingArgs a;auto t=std::make_shared<Tab>();Expect(!SandboxNavigationStarting(t,&a,L"https://exemple.test/")&&a.cancel==FALSE,"other navigations untouched");}
    // Sandbox bridge: own tab, exact top-level source, this launch's token, allowlisted command.
    {
        auto sb=std::make_shared<Tab>();sb->sandbox=true;sb->uri=NativeChrome::DebugSandbox::Url;
        const std::wstring token=SandboxToken();const size_t before=deferredJobs.size();
        Expect(token.size()>=32,"per-launch token generated");
        Expect(!SandboxMessage(live,NativeChrome::DebugSandbox::Url,Message(token,L"modal.alert",L"default")),"message from a non-sandbox tab ignored");
        Expect(!SandboxMessage(sb,L"https://evil.test/",Message(token,L"modal.alert",L"default")),"message from another source ignored");
        Expect(!SandboxMessage(sb,L"about:blank",Message(token,L"modal.alert",L"default")),"message from about:blank ignored");
        SandboxMessage(sb,NativeChrome::DebugSandbox::Url,Message(L"0000",L"modal.alert",L"default"));
        SandboxMessage(sb,NativeChrome::DebugSandbox::Url,Message(token,L"system.exec",L""));
        SandboxMessage(sb,NativeChrome::DebugSandbox::Url,L"not json");
        Expect(deferredJobs.size()==before,"wrong token, unknown command or malformed message never runs");
        auto moved=std::make_shared<Tab>();moved->sandbox=true;moved->uri=L"https://exemple.test/";
        Expect(!SandboxMessage(moved,NativeChrome::DebugSandbox::Url,Message(token,L"modal.alert",L"default")),"sandbox tab that left the sandbox ignored");
        Expect(SandboxMessage(sb,NativeChrome::DebugSandbox::Url,Message(token,L"modal.alert",L"default"))&&deferredJobs.size()==before+1,"valid command accepted once");
        deferredJobs.clear();
    }
    // Error page actions (#121): « Réessayer » and the time-out's automatic retry navigate to the failed address again
    // (night 25/11: the automatic retry was never wired); a page without a countdown never retries by itself.
    {
        auto ep=std::make_shared<Tab>();ep->uri=L"https://impots.gouv.fr/";ep->home=false;
        ep->errorPage.shown=ep->uri;ep->errorPage.token=L"{00000000-0000-4000-8000-000000000121}";ep->errorPage.kind=(int)NativeChrome::ErrorPages::Kind::TimedOut;
        auto act=[&](const wchar_t* a){return L"{\"token\":\""+ep->errorPage.token+L"\",\"action\":\""+a+L"\"}";};
        deferredJobs.clear();
        Expect(ErrorPageMessage(ep,L"about:blank",act(L"autoRetry"))&&deferredJobs.size()==1,"time-out: the automatic retry navigates again");
        deferredJobs.clear();
        Expect(ErrorPageMessage(ep,L"about:blank",act(L"retry"))&&deferredJobs.size()==1,"Réessayer navigates again");
        deferredJobs.clear();
        ep->errorPage.kind=(int)NativeChrome::ErrorPages::Kind::Refused;
        Expect(ErrorPageMessage(ep,L"about:blank",act(L"autoRetry"))&&deferredJobs.empty(),"no automatic retry from a page without a countdown");
        Expect(!ErrorPageMessage(ep,L"https://evil.test/",act(L"retry"))&&deferredJobs.empty(),"an error page message from a site is ignored");
        deferredJobs.clear();
        // QA 16/12 Adresse 1: « Rechercher « hôte » » and « Paramètres réseau » did nothing (default: break).
        Expect(ErrorPageMessage(ep,L"about:blank",act(L"search"))&&deferredJobs.empty(),"no search from a page that does not offer it");
        ep->errorPage.kind=(int)NativeChrome::ErrorPages::Kind::NameNotResolved;ep->uri=ep->errorPage.shown=L"https://www.lemonde.frr/planete/";
        Expect(ErrorPageMessage(ep,L"about:blank",act(L"search"))&&deferredJobs.size()==1,"introuvable: « Rechercher » navigates");
        Expect(ErrorPageSearchUrl(ep->uri)==BrowserSettings::SearchUrl(settings.engine,L"lemonde.frr",settings.customSearch),"the search is the host the button names, with the chosen engine");
        deferredJobs.clear();
        Expect(ErrorPageMessage(ep,L"about:blank",act(L"network"))&&deferredJobs.empty(),"no network settings from a page that does not offer it");
        ep->errorPage.kind=(int)NativeChrome::ErrorPages::Kind::Offline;   // the queued job is dropped, never run: it would open Windows Settings
        Expect(ErrorPageMessage(ep,L"about:blank",act(L"network"))&&deferredJobs.size()==1,"hors ligne: « Paramètres réseau » acts");
        deferredJobs.clear();
    }
    // B01 address-bar chip on the real prompt surface: follows the open permission popover of the
    // active tab and nothing else (merge, answer, navigation, tab switch / close, address editing).
    {
        instance=GetModuleHandleW(nullptr);
        window=CreateWindowExW(WS_EX_TOOLWINDOW,L"STATIC",L"owner",WS_POPUP,0,0,1200,800,nullptr,nullptr,instance,nullptr);
        wchar_t cwd[MAX_PATH]{};GetCurrentDirectoryW(MAX_PATH,cwd);
        OP::Prompt::Hooks ph;ph.revoke=[](int k,const OP::Spec& sp){RevokeSitePermission(k,sp);};
        ph.unblock=[](int,const OP::Spec& s){return ScreenShareUnblock(s.requester,promptActive.tab);};ph.allowTabs=[](const OP::Spec& s){return PopupsAllowFromPrompt(s.site,promptActive.tab);};ph.openTab=OpenRefusedTabShown;   // as CreateElementSurfaces
        Expect(window&&originPrompt.Create(instance,window,cwd,std::move(ph)),"prompt surface created");
        auto run=[]{for(int i=0;i<6&&!deferredJobs.empty();++i){auto jobs=std::move(deferredJobs);deferredJobs.clear();for(auto& j:jobs)j();}};
        auto chip=[]{return chrome.requestLive?chrome.requestGlyphs:std::vector<const char*>{};};
        using SiteRequest::State;
        // Camera + microphone of one getUserMedia(): one popover, one chip with both glyphs.
        PermissionArgs cam(COREWEBVIEW2_PERMISSION_KIND_CAMERA),mic(COREWEBVIEW2_PERMISSION_KIND_MICROPHONE);
        PermissionRequested(live,&cam);PermissionRequested(live,&mic);
        Expect(chip().empty(),"chip: nothing before the popover shows");
        run();
        Expect(promptOpen&&RequestChipOpen()&&chip()==std::vector<const char*>{SiteRequest::Path::camera,SiteRequest::Path::microphone},"chip: camera + microphone grouped (B01)");
        Expect(chrome.requestTip.find(L"meet.exemple.test")==0&&chrome.requestTip.find(L"Caméra et micro")!=std::wstring::npos,"chip: tooltip / UIA name names the origin and the request");
        RequestChipActivated();
        Expect(cam.deferral.completed==0&&mic.deferral.completed==0&&cam.writes==0&&promptOpen,"chip click: back to the popover, never an answer");
        ElementsNavigationStarting(live);run();
        Expect(cam.deferral.completed==1&&mic.deferral.completed==1&&cam.state==COREWEBVIEW2_PERMISSION_STATE_DENY&&mic.state==COREWEBVIEW2_PERMISSION_STATE_DENY,"navigation: pending request denied (not saved), completed once");
        Expect(!promptOpen&&chip().empty(),"navigation: chip cleared");
        originPrompt.Surface().FinishAnimationsForTest();
        // Position, answered « Autoriser »: granted, and no indicator survives the answer.
        PermissionArgs geo(COREWEBVIEW2_PERMISSION_KIND_GEOLOCATION);PermissionRequested(live,&geo);run();
        Expect(chip()==std::vector<const char*>{SiteRequest::Path::position},"chip: position glyph");
        originPrompt.Surface().Finish(OP::Id::Accept);run();
        Expect(geo.state==COREWEBVIEW2_PERMISSION_STATE_ALLOW&&geo.deferral.completed==1,"allow: granted, completed once");
        Expect(chip()==std::vector<const char*>{SiteRequest::Path::position}&&chrome.requestState==State::Granted,"allow: the chip stays as « autorisé » (persistent)");
        Expect(chrome.requestState!=State::Active&&siteStates[live->serial].g.active.empty(),"allow: never shown as in use (no engine capture signal)");
        Expect(chrome.requestTip.find(L"autorisé")!=std::wstring::npos,"granted: tooltip / UIA says « autorisé »");
        originPrompt.Surface().FinishAnimationsForTest();
        // Chip click on a granted site: the B02 status popover, never a new request.
        RequestChipActivated();run();
        Expect(promptOpen&&promptActive.spec.kind==OP::Kind::SiteStatus&&geo.writes==1,"granted chip click: status popover, no new request or answer");
        Expect(originPrompt.Surface().CurrentSpec().rows.size()==1&&originPrompt.Surface().CurrentSpec().rows[0].toggle==1,"status: one row, toggle on");
        // The motion settles: no wake once the chip is still.
        Expect(!ChipNextWake(NativeChrome::Motion::Now()+NativeChrome::Motion::Milliseconds(400)).frames,"chip motion: no frame clock at rest");
        originPrompt.Surface().ActivateForTest(MD::Dialog::RowHit(0));run();
        Expect(siteStates[live->serial].g.granted.empty()&&chip().empty(),"status toggle off: permission revoked, chip leaves");
        ChipFrame(NativeChrome::Motion::Now()+NativeChrome::Motion::Milliseconds(400));
        Expect(chrome.requestGlyphs.empty()&&!ChipNextWake(NativeChrome::Motion::Now()).frames,"chip exit finished: nothing drawn, no wake");
        Expect(originPrompt.Visible()&&originPrompt.Surface().CurrentSpec().rows.size()==1&&originPrompt.Surface().CurrentSpec().rows[0].toggle==0,"status: revoked row turned off, inert (no re-grant from here)");
        originPrompt.Abort();run();originPrompt.Surface().FinishAnimationsForTest();
        // Granted again, then a navigation of the tab: state cleared (another document).
        PermissionArgs cam2(COREWEBVIEW2_PERMISSION_KIND_CAMERA);PermissionRequested(live,&cam2);run();
        originPrompt.Surface().Finish(OP::Id::Accept);run();originPrompt.Surface().FinishAnimationsForTest();
        Expect(chip()==std::vector<const char*>{SiteRequest::Path::camera}&&chrome.requestState==State::Granted,"camera granted: persistent chip");
        // The same document asking again (Meet re-requests on each device check): answered from the
        // answer already given, no new popover, never saved in the profile.
        {PermissionArgs again(COREWEBVIEW2_PERMISSION_KIND_CAMERA);PermissionRequested(live,&again);run();
         Expect(!promptOpen&&again.deferral.completed==1&&again.state==COREWEBVIEW2_PERMISSION_STATE_ALLOW,"repeat camera request: allowed silently, completed once");
         PermissionArgs frame(COREWEBVIEW2_PERMISSION_KIND_CAMERA);frame.uri=L"https://tiers.exemple.test/";PermissionRequested(live,&frame);run();
         Expect(promptOpen&&frame.deferral.completed==0,"another origin's frame asking: still prompted");
         originPrompt.Abort();run();originPrompt.Surface().FinishAnimationsForTest();
         PermissionArgs mic0(COREWEBVIEW2_PERMISSION_KIND_MICROPHONE);PermissionRequested(live,&mic0);run();
         Expect(promptOpen&&mic0.deferral.completed==0,"a kind not answered yet: still prompted");
         originPrompt.Abort();run();originPrompt.Surface().FinishAnimationsForTest();}
        ElementsNavigationStarting(live);run();
        Expect(chip().empty()&&!siteStates.count(live->serial),"navigation: granted state cleared");
        // A blocked request: the chip shows « bloqué » for this page.
        PermissionArgs mic2(COREWEBVIEW2_PERMISSION_KIND_MICROPHONE);PermissionRequested(live,&mic2);run();
        originPrompt.Surface().Finish(OP::Id::Cancel);run();originPrompt.Surface().FinishAnimationsForTest();
        Expect(mic2.state==COREWEBVIEW2_PERMISSION_STATE_DENY&&chip()==std::vector<const char*>{SiteRequest::Path::microphone}&&chrome.requestState==State::Blocked,"block: chip shows « bloqué »");
        {PermissionArgs again(COREWEBVIEW2_PERMISSION_KIND_MICROPHONE);PermissionRequested(live,&again);run();
         Expect(!promptOpen&&again.deferral.completed==1&&again.state==COREWEBVIEW2_PERMISSION_STATE_DENY,"repeat blocked request: denied silently, completed once");}
        ElementsNavigationStarting(live);run();
        // Notifications, then the user switches tab: cancelled, chip gone.
        auto other=std::make_shared<Tab>();other->uri=L"https://autre.exemple.test/";other->home=false;pages={live,other};
        PermissionArgs bell(COREWEBVIEW2_PERMISSION_KIND_NOTIFICATIONS);PermissionRequested(live,&bell);run();
        Expect(chip()==std::vector<const char*>{SiteRequest::Path::bell},"chip: notifications glyph");
        current=1;ElementsTabChanged();run();
        Expect(bell.deferral.completed==1&&bell.state==COREWEBVIEW2_PERMISSION_STATE_DENY&&chip().empty(),"tab switch: request cancelled, chip gone");
        // Another tab never gets this site's badge.
        RecordSiteAnswer(live,OriginOf(live->uri),{COREWEBVIEW2_PERMISSION_KIND_CAMERA},true,false,false);SyncRequestChip();
        Expect(chip().empty(),"other tab: no badge from the first tab's grants");
        current=0;SyncRequestChip();
        Expect(chip()==std::vector<const char*>{SiteRequest::Path::camera},"back on the tab: its grant shows again");
        siteStates.erase(live->serial);SyncRequestChip();ChipFrame(NativeChrome::Motion::Now()+NativeChrome::Motion::Milliseconds(400));
        originPrompt.Surface().FinishAnimationsForTest();
        // Persistent storage (kind 13) is never asked (user decision 2026-11-17, like Chrome / Edge): x.com asked on
        // every visit. Allowed silently, nothing saved, no popover, no chip. Kinds 4 / 0 / 14 keep their own copy;
        // no collapsible help on the popover; each request answered once.
        {
            PermissionArgs store((COREWEBVIEW2_PERMISSION_KIND)13);PermissionRequested(live,&store);run();
            Expect(!promptOpen&&store.deferral.completed==1&&store.state==COREWEBVIEW2_PERMISSION_STATE_ALLOW&&store.writes==1,"kind 13: allowed silently, completed once, no popover");
            Expect(chip().empty()&&!SiteStateOf(live),"kind 13: no chip, nothing recorded for the site");
            PermissionArgs bell2(COREWEBVIEW2_PERMISSION_KIND_NOTIFICATIONS);PermissionRequested(live,&bell2);run();
            Expect(originPrompt.Surface().CurrentSpec().title==L"meet.exemple.test veut vous envoyer des notifications"&&originPrompt.Surface().CurrentSpec().notices.empty()&&originPrompt.Surface().CurrentSpec().checkLabel.empty(),"kind 4: notifications title, no note, no check");
            {bool help=false;for(auto& n:originPrompt.Surface().NodesForTest())if(n.role==Accessibility::Role::Text||n.expand!=0||n.name.find(L"Plus d'infos")!=std::wstring::npos)help=true;Expect(!help&&bell2.deferral.completed==0,"kind 4: no collapsible help exposed, request pending");}
            originPrompt.Surface().Finish(OP::Id::Cancel);run();
            Expect(bell2.deferral.completed==1&&bell2.state==COREWEBVIEW2_PERMISSION_STATE_DENY,"kind 4: Bloquer denies once (remember policy unchanged)");
            ElementsNavigationStarting(live);run();originPrompt.Surface().FinishAnimationsForTest();
            PermissionArgs none(COREWEBVIEW2_PERMISSION_KIND_UNKNOWN_PERMISSION);PermissionRequested(live,&none);run();
            Expect(originPrompt.Surface().CurrentSpec().subtitle==L"Ce navigateur ne sait pas ce que le site demande. Dans le doute, bloquez : vous pourrez changer d'avis dans Réglages.","kind 0: says what is unknown and what to do (QA Adresse 20)");
            originPrompt.Abort();run();Expect(none.deferral.completed==1&&none.state==COREWEBVIEW2_PERMISSION_STATE_DENY,"kind 0: dismissed once");
            originPrompt.Surface().FinishAnimationsForTest();
            PermissionArgs later((COREWEBVIEW2_PERMISSION_KIND)14);PermissionRequested(live,&later);run();
            Expect(originPrompt.Surface().CurrentSpec().subtitle==L"Ce navigateur ne sait pas ce que le site demande. Dans le doute, bloquez : vous pourrez changer d'avis dans Réglages.","kind 14 (future SDK): not guessed, no engine code shown (QA Adresse 20)");
            originPrompt.Abort();run();Expect(later.deferral.completed==1,"kind 14: dismissed once");
            originPrompt.Surface().FinishAnimationsForTest();siteStates.erase(live->serial);SyncRequestChip();ChipFrame(NativeChrome::Motion::Now()+NativeChrome::Motion::Milliseconds(400));
        }
        // Clipboard asked while the address is being edited: held (no focus theft), shown after.
        editing=true;PermissionArgs clip(COREWEBVIEW2_PERMISSION_KIND_CLIPBOARD_READ);PermissionRequested(live,&clip);run();
        Expect(!promptOpen&&clip.deferral.completed==0&&chip().empty(),"editing: the request waits, the address keeps focus, no chip");
        editing=false;SyncRequestChip();run();
        Expect(promptOpen&&chip()==std::vector<const char*>{SiteRequest::Path::clipboard}&&chrome.requestState==State::Pending,"editing ended: popover and clipboard chip shown (pending)");
        editing=true;SyncRequestChip();
        Expect(chip().empty()&&promptOpen,"editing again: chip hidden, request kept");
        editing=false;SyncRequestChip();
        ElementsTabClosed(live);run();
        Expect(clip.deferral.completed==1&&clip.state==COREWEBVIEW2_PERMISSION_STATE_DENY&&chip().empty()&&!promptOpen,"tab closed: request denied, chip gone");
        originPrompt.Surface().FinishAnimationsForTest();
        // QA Fenêtres 18: tabs a page asked for without a click are refused (main.cpp NewWindowRequested): one chip (tabs,
        // struck through) counting them, the status popover listing the latest addresses, « Toujours autoriser ce site ».
        {
            const bool wasPrivate=privateWindow;privateWindow=true;SetPopupsAllowed(L"",false);
            Expect(BlockedTabShown(L"https://user:secret@www.pub.exemple.test/noel-offre?x=1")==L"pub.exemple.test/noel-offre?x=1"&&BlockedTabShown(L"about:blank").empty()&&BlockedTabShown(L"javascript:x").empty(),
                   "an address as listed: host and path, never a user name or password; only http(s)");
            TabOpenRefused(live,L"https://user:secret@pub.exemple.test/noel-offre");run();
            Expect(chip()==std::vector<const char*>{SiteRequest::Path::tabs}&&chrome.requestState==State::Blocked&&chrome.requestTip==L"Onglet bloqué","first refused tab: the tabs chip, blocked, « Onglet bloqué »");
            TabOpenRefused(live,L"about:blank");TabOpenRefused(live,L"https://b.exemple.test/2");TabOpenRefused(live,L"https://c.exemple.test/3");TabOpenRefused(live,L"https://d.exemple.test/4");run();
            Expect(chip()==std::vector<const char*>{SiteRequest::Path::tabs}&&chrome.requestTip==L"5 onglets bloqués"&&siteStates[live->serial].popups.size()==3&&siteStates[live->serial].popupCount==5,
                   "five refused: still one chip, counted in digits, the 3 latest addresses kept");
            RequestChipActivated();run();
            Expect(promptOpen&&promptActive.spec.kind==OP::Kind::SiteStatus&&promptActive.spec.popupCount==5&&promptActive.spec.popups==std::vector<std::wstring>{L"d.exemple.test/4",L"c.exemple.test/3",L"b.exemple.test/2"},
                   "chip click: the status popover, the addresses as shown, the most recent first");
            Expect(originPrompt.Surface().CurrentSpec().title==L"exemple.test : onglets bloqués"&&originPrompt.Surface().CurrentSpec().rows[0].sentence==L"Le site a voulu en ouvrir cinq sans que vous cliquiez."
                   &&originPrompt.Surface().CurrentSpec().addresses.size()==3,"popover: title, the count in words, the list");
            Expect(promptActive.spec.site==L"https://exemple.test"&&promptActive.spec.popupUris==std::vector<std::wstring>{L"https://d.exemple.test/4",L"https://c.exemple.test/3",L"https://b.exemple.test/2"},
                   "the popover carries its site and the real addresses behind what it shows");
            TabOpenRefused(live,L"https://e.exemple.test/5");run();   // the page asks again while the popover is open: the tab's list moves
            originPrompt.OpenBlockedTab(0);run();
            Expect(siteStates[live->serial].popups==std::vector<std::wstring>{L"https://e.exemple.test/5",L"https://c.exemple.test/3"}
                   &&originPrompt.Surface().CurrentSpec().addresses==std::vector<std::wstring>{L"c.exemple.test/3",L"b.exemple.test/2"},
                   "an address clicked while the list moved: the one shown opens and leaves the tab's list, never the one now at its place");
            Expect(!OpenRefusedTab(L"javascript:alert(1)",L"https://exemple.test")&&!OpenRefusedTabShown(7,promptActive.spec),"only an http(s) address the popover shows opens");
            run();
            Expect(PopupsAllowFromPrompt(L"https://ailleurs.test",promptActive.tab)&&PopupsAreAllowed(L"https://ailleurs.test")&&!PopupsAreAllowed(L"https://exemple.test")
                   &&SiteRequest::Has(siteStates[live->serial].g.blocked,SiteRequest::Kind::Popups)&&!chip().empty(),"a popover about another site than the tab's now: that site is allowed, this tab's chip stays");
            SetPopupsAllowed(L"https://ailleurs.test",false);
            Expect(PopupsAllowFromPrompt(promptActive.spec.site,promptActive.tab)&&PopupsAreAllowed(L"https://exemple.test/")&&!SiteRequest::Has(siteStates[live->serial].g.blocked,SiteRequest::Kind::Popups)&&chip().empty(),
                   "« Toujours autoriser ce site »: the site in the list, the chip leaves");
            originPrompt.Abort();run();originPrompt.Surface().FinishAnimationsForTest();ChipFrame(NativeChrome::Motion::Now()+NativeChrome::Motion::Milliseconds(400));
            SetSitePermission(L"https://exemple.test",BrowserSettings::Permission::Tabs,BrowserSettings::PermissionState::Block);
            Expect(!PopupsAreAllowed(L"https://exemple.test"),"Réglages « Bloqués »: forgotten (refused without a click again)");
            SetSitePermission(L"https://exemple.test",BrowserSettings::Permission::Tabs,BrowserSettings::PermissionState::Allow);
            Expect(PopupsAreAllowed(L"https://exemple.test"),"Réglages « Autorisés »: allowed");
            SetPopupsAllowed(L"https://autre.exemple.test",true);ResetSitePermissions(L"https://exemple.test");
            Expect(!PopupsAreAllowed(L"https://exemple.test")&&PopupsAreAllowed(L"https://autre.exemple.test"),"« Retirer les autorisations » of a site: its tabs allowance goes too, another site's stays");
            // The drawer's « Retirer les autorisations » keeps a copy for « Annuler » (QC Réglages 1): the tabs allowance is in it.
            Expect(contextToast.Create(instance,window,cwd),"notice surface created (it holds « Annuler »)");
            SetPopupsAllowed(L"https://exemple.test",true);RemoveSitePermissions(L"https://exemple.test",1);run();
            Expect(!PopupsAreAllowed(L"https://exemple.test")&&PopupsAreAllowed(L"https://autre.exemple.test")&&permissionsUndo.active
                   &&permissionsUndo.popups==std::vector<std::wstring>{L"https://exemple.test"},"removed with « Annuler » offered: the tabs allowance goes, kept in the copy");
            UndoSitePermissions();run();
            Expect(PopupsAreAllowed(L"https://exemple.test")&&PopupsAreAllowed(L"https://autre.exemple.test")&&!permissionsUndo.active,"« Annuler »: the site may open tabs without a click again");
            RemoveSitePermissions(L"https://exemple.test",1);run();
            SetSitePermission(L"https://exemple.test",BrowserSettings::Permission::Tabs,BrowserSettings::PermissionState::Block);UndoSitePermissions();run();
            Expect(!PopupsAreAllowed(L"https://exemple.test"),"« Annuler » after « Bloqués » set meanwhile: the drawer's choice stays");
            SetPopupsAllowed(L"https://exemple.test",true);RemoveSitePermissions(L"",2);run();
            Expect(PopupsAllowed().empty()&&permissionsUndo.popups.size()==2,"« Tout retirer »: every tabs allowance goes, all in the copy");
            UndoSitePermissions();run();
            Expect(PopupsAreAllowed(L"https://exemple.test")&&PopupsAreAllowed(L"https://autre.exemple.test"),"« Annuler » after « Tout retirer »: both sites back");
            contextToast.Dispose();
            SetPopupsAllowed(L"",false);privateWindow=wasPrivate;siteStates.erase(live->serial);SyncRequestChip();ChipFrame(NativeChrome::Motion::Now()+NativeChrome::Motion::Milliseconds(400));
        }
        // QA Fenêtres 18 review 4 and 6: a page calling window.open in a loop, in a real profile folder: the allowed list is
        // read from memory (no lock, no file read), one log line per power of ten, no site in the log, the window not held.
        {
            const std::wstring dir=L"build/elements-integration/popups-loop";std::error_code ec;std::filesystem::remove_all(dir,ec);std::filesystem::create_directories(dir,ec);
            const auto saved=std::make_tuple(dataDir,logFile,smoke,privateWindow);
            dataDir=dir;logFile=dir+L"/log.txt";smoke=false;privateWindow=false;popupsAllowedCache=PopupsAllowedCache{};popupsAllowedReads=0;siteStates.erase(live->serial);
            Expect(SetPopupsAllowed(L"https://autre.exemple.test",true)==ListSave::Saved&&PopupsAreAllowed(L"https://autre.exemple.test"),"another site allowed: written, known at once");
            const auto t0=std::chrono::steady_clock::now();int refused=0;
            for(int i=0;i<500;++i)if(!PopupsAreAllowed(OriginOf(live->uri))){TabOpenRefused(live,L"https://pub.exemple.test/"+std::to_wstring(i));++refused;}
            const long long ms=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-t0).count();
            std::printf("     500 refusals: %lld ms, %d file reads\n",ms,popupsAllowedReads);
            auto logText=[&]{std::ifstream in(std::filesystem::path(dir+L"/log.txt"),std::ios::binary);return std::string((std::istreambuf_iterator<char>(in)),std::istreambuf_iterator<char>());};
            auto count=[](const std::string& s,const std::string& what){size_t n=0;for(size_t p=s.find(what);p!=std::string::npos;p=s.find(what,p+1))++n;return n;};
            Expect(refused==500&&siteStates[live->serial].popupCount==500&&popupsAllowedReads==0&&ms<1000,"500 window.open without a click: all refused, the list from memory (no file read), under a second");
            const std::string log=logText();
            Expect(count(log,"POPUP refused: no click")==3&&count(log,"POPUP allowed list: added one site")==1&&log.find("exemple")==std::string::npos,"the log: the 1st, 10th and 100th refusal only, and never a site");
            Expect(ProfileStore::WriteAtomic(dir+L"\\popups-allowed","browser-popups-allowed 1\nhttps://exemple.test\n")&&PopupsAreAllowed(L"https://exemple.test")&&PopupsAreAllowed(L"https://exemple.test")&&popupsAllowedReads==1,
                   "another window wrote the list: read again once, then from memory");
            // Another window held the profile at this window's first look: refused meanwhile, read again a second later.
            {
                popupsAllowedCache=PopupsAllowedCache{};popupsAllowedReads=0;const size_t notRead0=count(logText(),"POPUP allowed list: not read");
                HANDLE held=CreateEventW(nullptr,TRUE,FALSE,nullptr),release=CreateEventW(nullptr,TRUE,FALSE,nullptr);
                std::thread other([&]{ProfileStore::Lock l(dataDir);SetEvent(held);WaitForSingleObject(release,10000);});
                WaitForSingleObject(held,5000);
                const bool during=PopupsAreAllowed(L"https://exemple.test");
                SetEvent(release);other.join();
                const bool soon=PopupsAreAllowed(L"https://exemple.test");const int readsSoon=popupsAllowedReads;
                Sleep(1100);
                const bool later=PopupsAreAllowed(L"https://exemple.test");
                CloseHandle(held);CloseHandle(release);
                Expect(!during&&!soon&&readsSoon==0&&later&&popupsAllowedReads==1&&count(logText(),"POPUP allowed list: not read")==notRead0+1,
                       "the profile held at the first look: refused meanwhile, read again a second later (the file untouched), logged once");
            }
            // Review 3: « Toujours autoriser ce site » not saved (the file cannot be read): the popover stays as it was, a notice says why.
            std::filesystem::remove(dir+L"/popups-allowed",ec);std::filesystem::create_directories(dir+L"/popups-allowed",ec);
            popupsAllowedCache=PopupsAllowedCache{};   // this window knew nothing yet
            Expect(contextToast.Create(instance,window,cwd),"notice surface created");
            RequestChipActivated();run();
            int allow=-1;const auto& buttons=originPrompt.Surface().CurrentSpec().buttons;for(size_t b=0;b<buttons.size();++b)if(buttons[b].id==OP::Id::AllowTabs)allow=(int)b;
            Expect(promptOpen&&allow>=0,"the status popover with « Toujours autoriser ce site »");
            if(allow>=0)originPrompt.Surface().ActivateForTest(MD::Dialog::ButtonHit((size_t)allow));run();
            bool still=false;for(const auto& b:originPrompt.Surface().CurrentSpec().buttons)still=still||b.id==OP::Id::AllowTabs;
            Expect(still&&promptOpen&&SiteRequest::Has(siteStates[live->serial].g.blocked,SiteRequest::Kind::Popups)&&contextToast.Visible()&&contextToast.Current().error
                   &&contextToast.Current().message==L"Choix non enregistré"&&contextToast.Current().detail==L"Vos choix pour les sites n’ont pas pu être lus ; rien n’a été modifié."
                   &&contextToast.Current().action==L"Réessayer","not saved: the popover as it was, the notice « Choix non enregistré », the reason and « Réessayer » (Designer 17/12)");
            Expect(count(logText(),"POPUP allowed list: file not read, not saved")==1,"the log says it once");
            ActivateNewest(NativeChrome::ContextToast::Toast::ActionHit);run();
            Expect(contextToast.Visible()&&contextToast.Current().action==L"Réessayer"&&!PopupsAreAllowed(L"https://exemple.test")
                   &&count(logText(),"POPUP allowed list: file not read, not saved")==2,"« Réessayer » failing again: the notice comes back with that failure's reason");
            {   // Another profile shown in this window before « Réessayer » runs (its click goes through Defer): nothing written there.
                const std::wstring other=L"build/elements-integration/popups-other",mine=dataDir;std::filesystem::remove_all(other,ec);std::filesystem::create_directories(other,ec);
                dataDir=other;ActivateNewest(NativeChrome::ContextToast::Toast::ActionHit);run();dataDir=mine;
                const std::string log2=logText();
                Expect(!std::filesystem::exists(other+L"/popups-allowed")&&count(log2,"POPUP allow retry dropped: another profile is shown")==1&&log2.find("exemple")==std::string::npos
                       &&!PopupsAreAllowed(L"https://exemple.test"),"the profile changed before « Réessayer » ran: nothing written in the other profile, logged without the site");
                std::filesystem::remove_all(other,ec);
            }
            if(allow>=0)originPrompt.Surface().ActivateForTest(MD::Dialog::ButtonHit((size_t)allow));run();   // not saved again: the notice is back
            SiteChoiceNoticeLeaves();
            Expect(!contextToast.Visible(),"a profile switch (SwitchWorkspace): the notice of a choice not saved goes, its « Réessayer » with it");
            {NativeChrome::ContextToast::Spec o;o.automationId=L"OtherNotice";o.message=L"Autre notice";contextToast.Show(o,PageScreenRect(),[](bool){});
             SiteChoiceNoticeLeaves();Expect(contextToast.Visible(),"another notice stays");contextToast.HideNow();}
            if(allow>=0)originPrompt.Surface().ActivateForTest(MD::Dialog::ButtonHit((size_t)allow));run();   // the notice back for the last step
            std::filesystem::remove(dir+L"/popups-allowed",ec);   // readable again (the empty folder goes)
            ActivateNewest(NativeChrome::ContextToast::Toast::ActionHit);run();
            bool gone=true;for(const auto& b:originPrompt.Surface().CurrentSpec().buttons)gone=gone&&b.id!=OP::Id::AllowTabs;
            Expect(PopupsAreAllowed(L"https://exemple.test")&&!SiteRequest::Has(siteStates[live->serial].g.blocked,SiteRequest::Kind::Popups)&&chip().empty()&&promptOpen&&gone
                   &&originPrompt.Surface().CurrentSpec().rows.size()==1&&originPrompt.Surface().CurrentSpec().rows[0].trailing==L"Autorisés",
                   "« Réessayer » passing: the same choice for the same site, the chip gone, the popover still open about it says « Autorisés »");
            originPrompt.Abort();run();originPrompt.Surface().FinishAnimationsForTest();contextToast.Dispose();
            std::tie(dataDir,logFile,smoke,privateWindow)=saved;popupsAllowedCache=PopupsAllowedCache{};siteStates.erase(live->serial);SyncRequestChip();ChipFrame(NativeChrome::Motion::Now()+NativeChrome::Motion::Milliseconds(400));
            std::filesystem::remove_all(dir,ec);
        }
        // QA Fenêtres 17, « Document non ouvert »: a document Browser does not open in a new tab, asked for by a click
        // (NewWindowRequested, IsUserInitiated): the card says the real cause (a data: document, another site's blob, the
        // rest), the raw address in its tooltip only (never a file: path). « Enregistrer le document » for data: only, and
        // only when the frame that asked is of the page's own site (review 1). Without a click, toward a web page or an
        // application: no card, as before. It goes when its tab closes, its page goes to another site (review 2) or the
        // profile changes; a save that cannot run brings it back without the button.
        {
            const std::wstring dir=L"build/elements-integration/refused-document";std::error_code ec;std::filesystem::remove_all(dir,ec);std::filesystem::create_directories(dir,ec);
            const auto saved=std::make_tuple(logFile,privateWindow,live->uri);logFile=dir+L"/log.txt";privateWindow=false;
            auto logText=[&]{std::ifstream in(std::filesystem::path(dir+L"/log.txt"),std::ios::binary);return std::string((std::istreambuf_iterator<char>(in)),std::istreambuf_iterator<char>());};
            auto count=[](const std::string& s,const std::string& what){size_t n=0;for(size_t p=s.find(what);p!=std::string::npos;p=s.find(what,p+1))++n;return n;};
            Expect(contextToast.Create(instance,window,cwd),"notice surface created");
            namespace CT=NativeChrome::ContextToast;
            auto ask=[&](const std::wstring& uri,BOOL user,const std::wstring& from=L"https://exemple.test/page",bool known=true){
                NewWindowArgs a;a.uri=uri;a.user=user;a.frame.source=from;a.frameKnown=known;NewWindowRequested(live,&a);run();return a.handled==TRUE&&a.deferrals==0;};
            const std::wstring body=L"Par sécurité, Browser n’ouvre pas dans un nouvel onglet les documents créés par un site.",look=L"Cherchez un bouton Télécharger sur le site.";
            const std::wstring pdf=L"data:application/pdf;base64,"+std::wstring(1677722,L'A');
            Expect(ask(pdf,FALSE)&&!contextToast.Visible(),"a data: document without a click: refused, no card, as before");
            Expect(ask(pdf,TRUE)&&contextToast.Visible(),"a data: document the person clicked for in the page: refused (no tab), the card");
            {const auto& c=contextToast.Current();
             Expect(c.automationId==L"RefusedDocumentToast"&&c.kind==CT::Kind::Card&&c.cardClose&&c.icon==CT::Icon::Info&&!c.error&&c.durationMs==6000
                    &&c.message==L"Document non ouvert"&&c.detail==body&&c.action==L"Enregistrer le document","data: the board's card: title, body, « Enregistrer le document », a notification (not an alert), 6 s");
             Expect(c.tip==L"Adresse refusée : "+pdf.substr(0,60)+L"\u2026 (1,2 Mo)"&&c.help.empty()&&c.detail.find(L"data:")==std::wstring::npos,"the raw address (60 signs, « … ») and its size: in the tooltip only, never read nor in the text");}
            Expect(count(logText(),"POPUP refused document: card (data)")==1&&logText().find("base64")==std::string::npos,"logged once, without the address");
            Expect(ask(pdf,TRUE,L"https://exemple.test/compte/frame")&&contextToast.Current().action==L"Enregistrer le document","a frame of the page's own site: the button");
            // Review 1: another site's frame (a widget, a payment service, an ad), or a frame the engine does not name: the
            // page must never receive its document: the same card without the button, where to look instead; nothing runs.
            for(int k=0;k<3;++k){
                const bool asked=k==0?ask(pdf,TRUE,L"https://widget.autre.test/frame"):k==1?ask(pdf,TRUE,L"",false):ask(pdf,TRUE,L"about:srcdoc");
                Expect(asked&&contextToast.Visible()&&contextToast.Current().action.empty()&&contextToast.Current().detail==body+L" "+look,
                       k==0?"data: asked by another site's frame: no button, where to look":k==1?"data: the frame unknown (the engine does not say): no button":"data: a frame of no web origin: no button");
                const size_t before=count(logText(),"POPUP refused document");
                ActivateNewest(CT::Toast::ActionHit);run();
                Expect(contextToast.Visible()&&count(logText(),"POPUP refused document")==before,"no button: nothing to activate, no save asked, nothing logged");
            }
            Expect(count(logText(),"no button")==3,"the log says the button was left out, without the address");
            // Review 2: the card follows its tab: another site in it, or the tab closing, and the card goes.
            ask(pdf,TRUE);live->uri=L"https://exemple.test/autre-page";RefusedDocumentFollow(live,false);
            Expect(contextToast.Visible(),"the page moves on its own site: the card stays");
            live->uri=L"https://ailleurs.test/";RefusedDocumentFollow(live,false);
            Expect(!contextToast.Visible()&&count(logText(),"POPUP refused document card gone: its page went to another site")==1,"its page goes to another site: the card goes by itself");
            live->uri=std::get<2>(saved);contextToast.HideNow();
            ask(pdf,TRUE);RefusedDocumentFollow(closed,true);
            Expect(contextToast.Visible(),"another tab closing: the card stays");
            RefusedDocumentFollow(live,true);
            Expect(!contextToast.Visible()&&count(logText(),"POPUP refused document card gone: its tab closed")==1,"its tab closing: the card goes by itself");
            contextToast.HideNow();
            {NativeChrome::ContextToast::Spec o;o.automationId=L"OtherNotice";o.message=L"Autre notice";contextToast.Show(o,PageScreenRect(),[](bool){});
             live->uri=L"https://ailleurs.test/";RefusedDocumentFollow(live,false);RefusedDocumentFollow(live,true);live->uri=std::get<2>(saved);
             Expect(contextToast.Visible()&&contextToast.Current().automationId==L"OtherNotice","another notice on screen: never hidden by the card's tab");contextToast.HideNow();}
            // The save that cannot run (here: a page without its engine; the same path for a page that does not run it):
            // the card comes back without the button, where to look; never silent.
            ask(pdf,TRUE);ActivateNewest(CT::Toast::ActionHit);run();
            Expect(contextToast.Visible()&&contextToast.Current().automationId==L"RefusedDocumentToast"&&contextToast.Current().action.empty()&&contextToast.Current().detail==body+L" "+look
                   &&count(logText(),"POPUP refused document not saved: its page is closed")==1,"« Enregistrer le document » that cannot run: the card again, without the button, and the log says why");
            contextToast.HideNow();
            {   // The profile changed before the save ran (its click goes through Defer): nothing, in either profile.
                const std::wstring mine=dataDir;ask(pdf,TRUE);ActivateNewest(CT::Toast::ActionHit);dataDir=dir+L"/other";run();dataDir=mine;
                Expect(!contextToast.Visible()&&count(logText(),"POPUP refused document save dropped: another profile is shown")==1,"another profile shown before the save ran: no save, no card in that profile");
            }
            Expect(ask(L"blob:https://pub.autre.test/0b8f",TRUE)&&contextToast.Current().detail==L"Ce document vient d’un autre site que la page : par sécurité, Browser ne l’ouvre pas dans un nouvel onglet. "+look
                   &&contextToast.Current().action.empty()&&contextToast.Current().tip==L"Adresse refusée : blob:https://pub.autre.test/0b8f","another site's blob: its own cause, then where to look; no button");
            Expect(ask(L"file:///C:/Dossier/facture.pdf",TRUE)&&contextToast.Visible()&&contextToast.Current().detail==body+L" "+look&&contextToast.Current().action.empty()&&contextToast.Current().tip.empty(),
                   "file: the board's text and where to look, no button, no tooltip (never a path); it replaced the card on screen");
            Expect(ask(L"javascript:void(0)",TRUE)&&contextToast.Current().detail==body+L" "+look,"javascript: the same card");
            contextToast.HideNow();
            Expect(ask(L"about:blank#x",TRUE)&&!contextToast.Visible(),"the blank document with a fragment: refused as before, no card");
            {ShowRefusedDocument(live,L"https://exemple.test/x",live->uri);ShowRefusedDocument(live,L"mailto:a@b.test",live->uri);ShowRefusedDocument(closed,pdf,live->uri);
             Expect(!contextToast.Visible(),"a web page, an application, a closed page: no card");}
            I18n::SetForProcess(I18n::Locale::En);
            Expect(ask(pdf,TRUE)&&contextToast.Current().message==L"Document not opened"&&contextToast.Current().detail==L"For your safety, Browser doesn’t open documents made by a site in a new tab."
                   &&contextToast.Current().action==L"Save document"&&contextToast.Current().tip==L"Blocked address: "+pdf.substr(0,60)+L"\u2026 (1.2MB)","English: the board's texts");
            Expect(ask(L"blob:https://pub.autre.test/0b8f",TRUE)&&contextToast.Current().detail==L"This document comes from a different site than the page, so Browser won’t open it in a new tab for your safety. Look for a Download button on the site.","English: another site's blob");
            I18n::SetForProcess(I18n::Locale::Fr);
            {const size_t before=count(logText(),"POPUP refused document not saved");ask(pdf,TRUE);SiteChoiceNoticeLeaves();run();
             Expect(!contextToast.Visible()&&count(logText(),"POPUP refused document not saved")==before,"a profile switch: the card goes, nothing saved");}
            {const std::wstring script=RefusedDocumentSaveScript(L"data:application/pdf;base64,JVBE\"</script>");
             Expect(script.find(L"a.download=\"document.pdf\"")!=std::wstring::npos&&script.find(L"</script>")==std::wstring::npos&&script.find(L"JVBE\\\"")!=std::wstring::npos,
                    "the save link: named after its type, the address escaped (no quote nor </script> out of its string)");}
            contextToast.Dispose();live->uri=std::get<2>(saved);std::tie(logFile,privateWindow,std::ignore)=saved;std::filesystem::remove_all(dir,ec);
        }
        // B08 client certificates: the engine's real candidates, one deferral, explicit answers.
        {
            FakeCert good(L"Camille Démo",L"Autorité Démo",(double)time(nullptr)+86400*365),old(L"Ancien poste",L"CA Démo",1000);
            CertArgs a;a.list.items={&good,&old};ClientCertificateRequested(live,&a);run();
            Expect(a.handled&&promptOpen&&promptActive.spec.kind==OP::Kind::ClientCertificate&&promptActive.spec.accounts.size()==2,"certificate: our prompt lists the engine's candidates (engine dialog suppressed)");
            Expect(promptActive.spec.origin==L"intranet.exemple.test"&&promptActive.spec.accounts[0].user==L"Camille Démo"&&promptActive.spec.accounts[0].hint.find(L"Émis par Autorité Démo")==0,"certificate: host and issuer shown");
            Expect(!promptActive.spec.accounts[0].disabled&&promptActive.spec.accounts[1].disabled&&promptActive.spec.accounts[1].hint.find(L"expiré le")!=std::wstring::npos,"certificate: expired one disabled and labelled");
            originPrompt.Surface().ActivateForTest(MD::Dialog::AccountHit(1));
            Expect(a.deferral.completed==0&&promptOpen,"certificate: an expired row cannot be chosen");
            auto& surface=originPrompt.Surface();auto send=[&]{return surface.CurrentSpec().buttons.size()==2?surface.CurrentSpec().buttons[1]:MD::Button{};};
            Expect(send().label==L"Envoyer"&&send().disabled&&surface.CurrentSpec().buttons[0].label==L"Ne pas envoyer","E1: « Envoyer » present and disabled before any choice");
            surface.ActivateForTest(MD::Dialog::ButtonHit(1));run();
            Expect(a.deferral.completed==0&&promptOpen,"E1: disabled « Envoyer » sends nothing");
            surface.ActivateForTest(MD::Dialog::AccountHit(0));run();
            Expect(a.deferral.completed==0&&promptOpen&&surface.CurrentSpec().accountSelected==0&&!send().disabled,"E1: clicking a row only selects it, « Envoyer » enabled");
            surface.KeyForTest(VK_DOWN);run();
            Expect(a.deferral.completed==0&&surface.CurrentSpec().accountSelected==0,"E1: arrows never send nor select an expired row");
            surface.ActivateForTest(MD::Dialog::ButtonHit(1));run();
            Expect(a.deferral.completed==1&&a.selected==&good&&!a.cancel,"certificate: « Envoyer » transmits the selected certificate, completed once");
            originPrompt.Surface().FinishAnimationsForTest();
        }
        {
            FakeCert good(L"Camille Démo",L"Autorité Démo",(double)time(nullptr)+86400);
            CertArgs a;a.port=8443;a.list.items={&good};ClientCertificateRequested(live,&a);run();
            Expect(promptActive.spec.origin==L"intranet.exemple.test:8443","certificate: non-default port shown");
            originPrompt.Surface().KeyForTest(VK_ESCAPE);run();
            Expect(a.deferral.completed==1&&!a.selected&&!a.cancel&&a.handled,"certificate: « Ne pas envoyer » / Échap = continue without a certificate");
            originPrompt.Surface().FinishAnimationsForTest();
        }
        {
            FakeCert good(L"Camille Démo",L"Autorité Démo",(double)time(nullptr)+86400);
            CertArgs a;a.list.items={&good};ClientCertificateRequested(live,&a);run();
            ElementsNavigationStarting(live);run();
            Expect(a.deferral.completed==1&&a.cancel&&!a.selected,"certificate: navigation away cancels the request");
            originPrompt.Surface().FinishAnimationsForTest();
            CertArgs b;b.list.items={&good};ClientCertificateRequested(live,&b);run();ElementsTabClosed(live);run();
            Expect(b.deferral.completed==1&&b.cancel,"certificate: tab closed cancels, completed once");
            originPrompt.Surface().FinishAnimationsForTest();
            CertArgs none;ClientCertificateRequested(live,&none);run();
            Expect(none.deferral.completed==1&&none.handled&&!none.cancel&&!promptOpen,"certificate: no candidate = continue without one, no prompt");
            CertArgs gone;gone.list.items={&good};ClientCertificateRequested(closed,&gone);
            Expect(gone.deferral.completed==1&&gone.cancel,"certificate: request of a closed tab cancelled");
        }
        // B07 real path: a download the engine blocked; real « Supprimer », no « Conserver ».
        {
            const std::wstring file=std::wstring(cwd)+L"\\build\\elements-integration\\blocked-fixture.exe.tmp";
            {std::ofstream f(std::filesystem::path(file),std::ios::binary);f<<"fixture";}
            ElementsDangerousDownload(424242,file,L"https://telechargements.exemple.test/blocked-fixture.exe",COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_MALICIOUS);run();
            Expect(promptOpen&&promptActive.spec.kind==OP::Kind::DangerousDownload&&!promptActive.spec.demo&&!promptActive.spec.keepAvailable,"blocked download: real B07, no demo badge, no keep");
            Expect(promptActive.spec.detail==L"blocked-fixture.exe.tmp"&&promptActive.spec.origin==L"telechargements.exemple.test"&&promptActive.spec.reason==DangerText(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_MALICIOUS),"blocked download: real file, site and engine reason");
            Expect(OP::Prompt::MoreItems(false).size()==2&&OP::Prompt::MoreItems(true).size()==4,"blocked download: « Conserver quand même » only where it is real (demo)");
            originPrompt.Surface().Finish(OP::Id::Accept);run();
            Expect(!std::filesystem::exists(std::filesystem::path(file))&&!promptOpen,"blocked download: « Supprimer le fichier » removes the leftover file");
            originPrompt.Surface().FinishAnimationsForTest();
            const auto spec=DangerousDownloadSpec(L"C:\\x\\a.zip",L"https://s.exemple.test/a.zip",COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_BLOCKED_BY_POLICY);
            Expect(spec.reason.find(L"règle de sécurité")!=std::wstring::npos&&spec.link==L"https://s.exemple.test/a.zip"&&spec.detail==L"a.zip","blocked by policy: own reason; link kept for « Copier le lien »");
            // E5: never « not saved » (a residual file may exist); a failed check is no malware verdict.
            for(auto r:{COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_MALICIOUS,COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_SECURITY_CHECK_FAILED,COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_BLOCKED_BY_POLICY})
                Expect(DangerText(r).find(L"enregistré")==std::wstring::npos,"E5: no claim that the file was not saved");
            Expect(DangerText(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_SECURITY_CHECK_FAILED).find(L"dangereux")==std::wstring::npos,"E5: security check failure is not called dangerous");
            {
                // Decision 4: report only for a malware verdict; otherwise « Copier le lien » direct; Supprimer always.
                auto actions=[](COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON r){const auto m=OP::Build(DangerousDownloadSpec(L"C:/x/a.zip",L"https://s.exemple.test/a.zip",r),true);return m.buttons;};
                const auto mal=actions(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_MALICIOUS),chk=actions(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_SECURITY_CHECK_FAILED),pol=actions(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_BLOCKED_BY_POLICY);
                Expect(mal.size()==2&&mal[0].label==L"Supprimer le fichier"&&mal[1].id==OP::Id::More&&mal[1].label==L"Plus d'options","B07 FILE_MALICIOUS: Supprimer + Plus d'options (Copier le lien, Signaler)");
                Expect(chk.size()==2&&chk[0].label==L"Supprimer le fichier"&&chk[1].id==OP::Id::CopyLink&&chk[1].label==L"Copier le lien"&&!chk[1].closes,"B07 SECURITY_CHECK_FAILED: direct « Copier le lien », no report");
                Expect(pol.size()==2&&pol[0].label==L"Supprimer le fichier"&&pol[1].id==OP::Id::CopyLink&&pol[1].label==L"Copier le lien","B07 BLOCKED_BY_POLICY: direct « Copier le lien », no report");
                Expect(!DangerousDownloadSpec(L"a",L"b",COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_BLOCKED_BY_POLICY).reportable&&DangerousDownloadSpec(L"a",L"b",COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_MALICIOUS).reportable,"B07: reportable only for FILE_MALICIOUS");
                {const size_t before=pages.size();auto p=DangerousDownloadSpec(L"a",L"https://s.exemple.test/a",COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_SECURITY_CHECK_FAILED);PromptDownloadCommand(OP::Prompt::Report,p);run();Expect(pages.size()==before,"B07: a non-reportable reason never opens the report page");}
                // R1: the full reason stays readable through UIA (dialog description, card group, every card
                // button's help) whatever the drawn ellipsis at 268 DIP.
                for(auto r:{COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_MALICIOUS,COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_SECURITY_CHECK_FAILED,COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_BLOCKED_BY_POLICY}){
                    const std::wstring name=L"un-installateur-au-nom-particulierement-long-pour-forcer-l-ellipse-2026.exe";
                    ElementsDangerousDownload(990001,L"C:/fixture/"+name,L"https://telechargements.exemple.test/"+name,r);run();
                    const auto spec=DangerousDownloadSpec(L"C:/fixture/"+name,L"https://telechargements.exemple.test/"+name,r);
                    const auto nodes=originPrompt.Surface().NodesForTest();
                    bool group=false,card=false,buttons=true;int seen=0;
                    for(const auto& n:nodes){
                        if(n.key==1 /*GroupKey*/)group=n.help.find(spec.blockedTitle)!=std::wstring::npos&&n.help.find(spec.reason)!=std::wstring::npos&&n.help.find(name)!=std::wstring::npos;
                        if(n.key==7500 /*DangerKey*/)card=!n.focusable&&n.name==name+L" — "+spec.blockedTitle&&n.help==spec.reason;
                        if(n.key>=MD::Dialog::ButtonHit(0)&&n.key<MD::Dialog::ButtonHit(8)){++seen;buttons=buttons&&n.help.find(spec.reason)!=std::wstring::npos;}
                    }
                    Expect(promptOpen&&group&&card&&buttons&&seen==2,"R1: B07 full file, reason title and text exposed to UIA (description, card, keyboard stops)");
                    originPrompt.Surface().KeyForTest(VK_ESCAPE);run();originPrompt.Surface().FinishAnimationsForTest();
                }
                auto head=[](COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON r){return OP::Build(DangerousDownloadSpec(L"C:/x/a.zip",L"https://s.exemple.test/a.zip",r),true).danger.subtitle;};
                Expect(head(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_MALICIOUS)==L"Fichier dangereux"&&head(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_SECURITY_CHECK_FAILED)==L"Vérification de sécurité impossible"&&head(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_BLOCKED_BY_POLICY)==L"Téléchargement bloqué"
                    &&DangerText(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_MALICIOUS)==L"Ce fichier a été signalé comme dangereux. Le téléchargement a été bloqué."
                    &&DangerText(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_SECURITY_CHECK_FAILED)==L"Le téléchargement a été bloqué, car sa sécurité n'a pas pu être vérifiée."
                    &&DangerText(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_BLOCKED_BY_POLICY)==L"Une règle de sécurité bloque ce téléchargement.","B07: card header follows the real engine reason");
            }
            // E6: three distinct French reasons on the list row, other failures unchanged.
            Expect(DL::FailureText(InterruptText(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_MALICIOUS))==L"Bloqué · fichier dangereux"
                &&DL::FailureText(InterruptText(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_SECURITY_CHECK_FAILED))==L"Bloqué · analyse impossible"
                &&DL::FailureText(InterruptText(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_BLOCKED_BY_POLICY))==L"Bloqué · règle de sécurité"
                &&DL::FailureText(InterruptText(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NETWORK_DISCONNECTED))==L"Hors ligne","E6: blocked rows in French, by reason; QA 16/12 Téléchargements 3: a failure shows its short reason alone");
            // QA 16/12 Téléchargements 3: every engine reason of the table gets its short reason, stored with the engine's code.
            {
                struct Row{COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON r;const wchar_t* fr;const wchar_t* code;};
                const Row table[]={{COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NETWORK_DISCONNECTED,L"Hors ligne",L"NETWORK_DISCONNECTED"},
                    {COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NETWORK_FAILED,L"Connexion coupée",L"NETWORK_FAILED"},{COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NETWORK_TIMEOUT,L"Connexion coupée",L"NETWORK_TIMEOUT"},
                    {COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NETWORK_SERVER_DOWN,L"Connexion coupée",L"NETWORK_SERVER_DOWN"},{COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NETWORK_INVALID_REQUEST,L"Lien non valide",L"NETWORK_INVALID_REQUEST"},
                    {COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_SERVER_FAILED,L"Refusé par le site",L"SERVER_FAILED"},{COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_SERVER_FORBIDDEN,L"Refusé par le site",L"SERVER_FORBIDDEN"},
                    {COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_SERVER_CROSS_ORIGIN_REDIRECT,L"Refusé par le site",L"SERVER_CROSS_ORIGIN_REDIRECT"},{COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_NO_SPACE,L"Disque plein",L"FILE_NO_SPACE"},
                    {COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_ACCESS_DENIED,L"Dossier protégé",L"FILE_ACCESS_DENIED"},{COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_NAME_TOO_LONG,L"Nom trop long",L"FILE_NAME_TOO_LONG"},
                    {COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_TOO_LARGE,L"Trop gros pour ce disque",L"FILE_TOO_LARGE"},{COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_USER_SHUTDOWN,L"Coupé à la fermeture",L"USER_SHUTDOWN"},
                    {COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_DOWNLOAD_PROCESS_CRASHED,L"Interrompu",L"DOWNLOAD_PROCESS_CRASHED"},{COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_HASH_MISMATCH,L"Fichier reçu incomplet",L"FILE_HASH_MISMATCH"},
                    {COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_TOO_SHORT,L"Fichier reçu incomplet",L"FILE_TOO_SHORT"},{COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_FAILED,L"Écriture impossible",L"FILE_FAILED"},
                    {COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_TRANSIENT_ERROR,L"Écriture impossible",L"FILE_TRANSIENT_ERROR"},{COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_MALICIOUS,L"Bloqué · fichier dangereux",L"FILE_MALICIOUS"}};
                bool all=true;std::wstring wrong;
                for(const auto& row:table){DL::Item it;it.state=DL::State::Failed;it.path=L"C:\\fixture\\f.zip";it.reason=InterruptText(row.r);const auto tip=DL::FailureTip(it);
                    if(DL::FailureText(it.reason)!=row.fr||DL::EngineCodeOf(it.reason)!=row.code||tip.sentence.empty()||tip.code!=std::wstring(L"Code : ")+row.code){all=false;wrong+=std::wstring(row.code)+L" ";}}
                Expect(all,"T3: each engine reason gets its short reason, sentence and « Code : <engine code> »");
                // T1: the hidden view's page sits on the file's own origin as the engine writes it; the address is escaped in it.
                Expect(RetryOrigin(L"HTTPS://user@Example.TEST:443/a/b.zip?x=1")==L"https://example.test"&&RetryOrigin(L"http://example.test:8080/f")==L"http://example.test:8080"
                    &&RetryOrigin(L"http://example.test:80")==L"http://example.test","T1: retry page origin (lower case, no user name, no default port)");
                Expect(HtmlAttribute(L"https://a.test/?q=\"><script>&'")==L"https://a.test/?q=&quot;&gt;&lt;script&gt;&amp;&#39;","T1: the address is escaped in the retry page");
                {DL::Item html;html.path=L"C:\\d\\page.HTML";DL::Item zip;zip.path=L"C:\\d\\a.zip";zip.mime=L"application/zip";
                 Expect(HtmlFile(html)&&!HtmlFile(zip)&&HtmlMime(L"text/html")&&!HtmlMime(L"application/pdf"),"T1: an HTML answer is refused only when the file was not HTML");}
                if(!all)Log(L"T3 wrong rows: "+wrong);
                // Review of #206, point 3: a retry waiting for the site (its job as StartRetry leaves it, no engine here).
                {   auto waiting=[](int id){DL::Item w;w.id=id;w.path=L"C:\\fixture\\attente.zip";w.uri=L"https://exemple.test/attente.zip";w.state=DL::State::InProgress;w.retrying=true;w.total=4096;downloads.insert(downloads.begin(),w);
                        auto job=std::make_shared<RetryJob>();job->id=id;job->owner=WorkspaceNow();job->uri=w.uri;retryJobs.push_back(job);};
                    waiting(778001);
                    Expect(Retrying(778001)&&DL::ActionsFor(*FindDownload(778001)).second==DL::Action::Cancel,"review 3: waiting for the site: × only");
                    DownloadAction(778001,DL::Action::Cancel);
                    const auto* back=FindDownload(778001);
                    Expect(!Retrying(778001)&&back&&back->state==DL::State::Cancelled&&!back->retrying,"review 3: × while waiting: back to « Annulé », the retry dropped");
                    downloads.erase(std::find_if(downloads.begin(),downloads.end(),[](const DL::Item& d){return d.id==778001;}));
                    waiting(778002);
                    static int profileTag=0;Workspace* profile=reinterpret_cast<Workspace*>(&profileTag);   // a stand-in profile (none in this test): only compared
                    retryJobs.back()->owner=profile;
                    DropRetries(profile);   // its profile closed (disposed or made cold, in its scope)
                    const auto* stopped=FindDownload(778002);
                    Expect(!Retrying(778002)&&stopped&&stopped->state==DL::State::Failed&&DL::FailureText(stopped->reason)==L"Coupé à la fermeture","review 3: the profile closed while waiting: « Coupé à la fermeture »");
                    downloads.erase(std::find_if(downloads.begin(),downloads.end(),[](const DL::Item& d){return d.id==778002;}));
                    waiting(778003);
                    DropRetries(nullptr);StopDownloadsOnClose();   // the window closing
                    const auto* closed=FindDownload(778003);
                    Expect(retryJobs.empty()&&closed&&closed->state==DL::State::Failed&&DL::FailureText(closed->reason)==L"Coupé à la fermeture","review 3: the window closed while waiting: « Coupé à la fermeture »");
                    downloads.erase(std::find_if(downloads.begin(),downloads.end(),[](const DL::Item& d){return d.id==778003;})); }
            }
            // E2: the toast's progress format, no invented total (French interface: decimal comma, « Mo »).
            Expect(BrowserUpdate::ToastModel::FormatSize(52848230,209715200)==L"50,4/200,0 Mo"&&BrowserUpdate::ToastModel::FormatSize(52848230,0)==L"50,4 Mo","E2: one decimal, unknown total = received only (no %)");
            // The same rows and format in an English interface (the Paper copy), from the same stored codes.
            I18n::SetForProcess(I18n::Locale::En);
            Expect(DL::FailureText(InterruptText(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_FILE_MALICIOUS))==L"Blocked · dangerous file"
                &&DL::FailureText(InterruptText(COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_NETWORK_DISCONNECTED))==L"Offline"
                &&BrowserUpdate::ToastModel::FormatSize(52848230,209715200)==L"50.4/200.0MB","E6/E2 in English: « Blocked · dangerous file », « Offline », « 50.4/200.0MB »");
            I18n::SetForProcess(I18n::Locale::Fr);
        }
        // A2/A4/A6 real variants on the production modal surface.
        {
            MD::Dialog::Hooks mh;Expect(modal.Create(instance,window,cwd,std::move(mh)),"modal surface created");
            auto finish=[&](int button){modal.Finish(button);run();modal.FinishAnimationsForTest();};
            DialogArgs first;ScriptDialogOpening(live,&first);run();
            Expect(modalOpen&&modalActive.spec.checkLabel.empty(),"first dialog of a document: no blocking check");
            finish(MD::AcceptButton);
            DialogArgs second;ScriptDialogOpening(live,&second);run();
            Expect(modalOpen&&modalActive.spec.checkLabel==L"Empêcher ce site d'ouvrir d'autres dialogues","second dialog: A2 « Empêcher… » offered in the real path");
            modal.ActivateForTest(MD::Dialog::SimpleCheckHit);finish(MD::CancelButton);
            DialogArgs third;ScriptDialogOpening(live,&third);run();
            Expect(third.deferral.completed==1&&third.accepted==0&&!modalOpen,"checked: the site's next dialogs are suppressed (answered « cancel »)");
            ElementsNavigationStarting(live);run();
            DialogArgs reloaded;reloaded.uri=L"https://exemple.test/autre";ScriptDialogOpening(live,&reloaded);run();
            Expect(reloaded.deferral.completed==1&&reloaded.accepted==0&&!modalOpen,"SEC-25: a reload or another page of the same site keeps the block");
            ElementsNavigationStarting(live);run();
            DialogArgs fourth;fourth.uri=L"https://autre-site.test/";fourth.message=std::wstring(20000,L'x')+L"\xD83D\xDE00";ScriptDialogOpening(live,&fourth);run();
            Expect(modalOpen&&modalActive.spec.checkLabel.empty(),"another site in the tab: no block, the count restarts");
            Expect(modalActive.spec.message==std::wstring(10000,L'x')&&CapDialogText(L"ab\xD83D\xDE00",3)==L"ab"&&CapDialogText(L"abc",3)==L"abc","SEC-25: a page's dialog text is capped (10 000 characters, never half a surrogate pair)");
            finish(MD::AcceptButton);
            DialogArgs leave;leave.kind=COREWEBVIEW2_SCRIPT_DIALOG_KIND_BEFOREUNLOAD;ScriptDialogOpening(live,&leave);run();
            Expect(modalActive.spec.title==L"Quitter ce site ?","beforeunload: « Quitter » by default");
            finish(MD::CancelButton);
            live->refreshing=true;DialogArgs reload;reload.kind=COREWEBVIEW2_SCRIPT_DIALOG_KIND_BEFOREUNLOAD;ScriptDialogOpening(live,&reload);run();
            Expect(modalActive.spec.title==L"Actualiser ce site ?"&&modalActive.spec.buttons[1].label==L"Actualiser","beforeunload during our reload: « Actualiser »");
            finish(MD::CancelButton);live->refreshing=false;
            Expect(reload.deferral.completed==1&&reload.accepted==0,"« Rester sur la page »: unload refused, completed once");
            // Closing with a download running (one tab): always asked, destructive wording.
            NativeChrome::Downloads::Item d;d.id=777001;d.path=L"C:\\fixture\\rapport.pdf";d.uri=L"https://exemple.test/rapport.pdf";d.state=NativeChrome::Downloads::State::InProgress;d.received=52848230;d.total=209715200;downloads.insert(downloads.begin(),d);
            const bool allowed=CloseWindowAllowed(false,nullptr);run();
            Expect(!allowed&&modalOpen&&modalActive.spec.kind==MD::Kind::CloseWindow&&!modalActive.spec.infos.empty()&&modalActive.spec.infos[0].text==L"rapport.pdf"&&modalActive.spec.infos[0].trailing==L"50,4/200,0 Mo","close with a running download: A6 download variant with the real file");
            Expect(modalActive.spec.buttons[1].label==L"Fermer et annuler le téléchargement"&&modalActive.spec.buttons[0].label==L"Ne pas fermer","close with a download: destructive action named, « Ne pas fermer » (QA 16/12 Téléchargements 2)");
            finish(MD::CancelButton);
            // QA 16/12 Téléchargements 2: a paused download is cancelled by the close too: asked, even with one tab and
            // « Ne plus demander », with the drawn sentence and its info line « En pause · <size> ».
            downloads.front().state=NativeChrome::Downloads::State::Paused;
            {
                auto keep=pages;const bool confirm=settings.confirmCloseTabs;pages={live};settings.confirmCloseTabs=false;
                const bool pausedAllowed=CloseWindowAllowed(false,nullptr);run();
                Expect(!pausedAllowed&&modalOpen&&modalActive.spec.kind==MD::Kind::CloseWindow&&!modalActive.spec.infos.empty()&&modalActive.spec.infos[0].text==L"rapport.pdf","close with a paused download (one tab, « Ne plus demander »): asked, the paused file named");
                Expect(modalActive.spec.body==L"Un téléchargement en pause sera annulé. Vous pourrez le relancer depuis Téléchargements ; il repartira du début."&&modalActive.spec.buttons[1].label==L"Fermer et annuler le téléchargement"
                    &&modalActive.spec.infos[0].trailing==L"En pause · 50,4/200,0 Mo"&&modalActive.spec.infos[0].glyph==NativeChrome::DialogKit::Glyph::pause,"close with a paused download: drawn sentence, « En pause · size » with the pause glyph");
                finish(MD::CancelButton);
                // Five downloads, two paused: the mixed sentence, three lines then « + 2 autres », « Fermer et annuler les 5 ».
                for(int i=0;i<4;++i){NativeChrome::Downloads::Item more;more.id=777100+i;more.path=L"C:\\fixture\\f"+std::to_wstring(i)+L".zip";more.uri=L"https://exemple.test/f.zip";more.state=i==0?NativeChrome::Downloads::State::Paused:NativeChrome::Downloads::State::InProgress;more.received=1024;more.total=2048;downloads.insert(downloads.begin(),more);}
                CloseWindowAllowed(false,nullptr);run();
                Expect(modalOpen&&modalActive.spec.body==L"5 téléchargements, dont 2 en pause, seront annulés. Vous pourrez les relancer depuis Téléchargements ; ils repartiront du début."
                    &&modalActive.spec.infos.size()==3&&modalActive.spec.infosMore==L"+ 2 autres"&&modalActive.spec.buttons[1].label==L"Fermer et annuler les 5","close with five downloads (two paused): mixed sentence, 3 lines + « + 2 autres », the count on the action");
                finish(MD::CancelButton);
                // Review of #206, point 2: « Vous pourrez les relancer » only when each one can be: a blob: address, a private window.
                downloads.front().uri=L"blob:https://exemple.test/1";
                CloseWindowAllowed(false,nullptr);run();
                Expect(modalOpen&&modalActive.spec.body==L"5 téléchargements, dont 2 en pause, seront annulés.","review 2: one file without an http/https address: the first sentence alone");
                finish(MD::CancelButton);
                downloads.front().uri=L"https://exemple.test/f3.zip";privateWindow=true;
                CloseWindowAllowed(false,nullptr);run();
                Expect(modalOpen&&modalActive.spec.body==L"5 téléchargements, dont 2 en pause, seront annulés.","review 2: a private window (its list goes with it): the first sentence alone");
                finish(MD::CancelButton);
                privateWindow=false;settings.clearOnExit=true;   // « Effacer en quittant » erases the « Coupé à la fermeture » rows at this close
                CloseWindowAllowed(false,nullptr);run();
                Expect(modalOpen&&modalActive.spec.body==L"5 téléchargements, dont 2 en pause, seront annulés.","group 18/12: « Effacer en quittant » on: no « Réessayer » promised, the first sentence alone");
                finish(MD::CancelButton);
                settings.clearOnExit=false;privateWindow=true;
                {   std::vector<NativeChrome::Downloads::Item> five(downloads.begin(),downloads.begin()+5);downloads.erase(downloads.begin(),downloads.begin()+4);   // the paused rapport.pdf alone
                    CloseWindowAllowed(false,nullptr);run();
                    Expect(modalOpen&&modalActive.spec.body==L"Un téléchargement en pause sera annulé.","review 2: one paused in a private window: the first sentence alone");
                    finish(MD::CancelButton);
                    downloads.erase(downloads.begin());downloads.insert(downloads.begin(),five.begin(),five.end()); }
                privateWindow=false;
                {   auto all=MD::CloseWindowSpec(1,std::vector<MD::CloseDownload>{{L"a.zip",L"1",false,false},{L"b.zip",L"1",false,true}});
                    Expect(all.body==L"2 téléchargements seront annulés.","review 2: several running, one not restartable: the first sentence alone"); }
                // « Fermer » confirmed: each row stays as « Coupé à la fermeture » (a failure with Réessayer later), none in progress.
                StopDownloadsOnClose();
                bool stopped=true;for(const auto& d:downloads)if(d.id==777001||d.id>=777100&&d.id<777104)stopped=stopped&&d.state==NativeChrome::Downloads::State::Failed&&NativeChrome::Downloads::FailureText(d.reason)==L"Coupé à la fermeture";
                Expect(stopped,"after the close: running and paused rows become « Coupé à la fermeture »");
                for(int i=0;i<4;++i)downloads.erase(downloads.begin());
                pages=keep;settings.confirmCloseTabs=confirm;
            }
            downloads.erase(downloads.begin());
            // QA 16/12 Téléchargements 4: « Afficher dans le dossier » on a file moved away while the list is open: the row
            // becomes « Fichier supprimé » (only « Retirer ») at once, instead of the surface closing on nothing.
            {
                NativeChrome::Downloads::Item gone;gone.id=777002;gone.path=L"C:\\fixture-qa4-absent\\facture.pdf";gone.state=NativeChrome::Downloads::State::Completed;gone.total=gone.received=2048;downloads.insert(downloads.begin(),gone);
                DownloadAction(777002,NativeChrome::Downloads::Action::ShowInFolder);run();
                const auto* row=FindDownload(777002);
                Expect(row&&row->missing&&NativeChrome::Downloads::ActionsFor(*row).first==NativeChrome::Downloads::Action::None&&NativeChrome::Downloads::ActionsFor(*row).second==NativeChrome::Downloads::Action::Remove,"file gone while the list is open: « Fichier supprimé » with « Retirer » only");
                downloads.erase(downloads.begin());
            }
            {auto keep=pages;pages={live};Expect(CloseWindowAllowed(false,nullptr),"one tab, no download: closes without asking");pages=keep;}
            // F4: a private window's close question promises no reopening and offers no « Ne plus demander ».
            {
                auto keep=pages;auto second=std::make_shared<Tab>();second->uri=L"https://exemple.test/b";pages={live,second};privateWindow=true;settings.confirmCloseTabs=true;
                const bool asked=!CloseWindowAllowed(false,nullptr);run();
                Expect(asked&&modalOpen&&modalActive.spec.body==L"Les onglets d’une fenêtre privée ne peuvent pas être rouverts."&&modalActive.spec.bodyKeys.empty()&&modalActive.spec.checkLabel.empty(),"F4: private close: no history/Ctrl+Maj+T promise, no check");
                finish(MD::CancelButton);privateWindow=false;pages=keep;
            }
            // D3 (final, through the interprocess store): a voluntary bookmark change from a private window
            // is written by the normal transaction; no history, session or settings file comes with it.
            {
                const std::wstring dir=L"build/elements-integration/private-bookmarks";std::error_code ec;std::filesystem::remove_all(dir,ec);std::filesystem::create_directories(dir,ec);
                const auto saved=std::make_tuple(dataDir,sessionFile,downloadsFile,settingsFile,logFile,smoke);
                dataDir=dir;sessionFile=dir+L"/session";downloadsFile=dir+L"/downloads";settingsFile=dir+L"/settings";logFile=dir+L"/log.txt";smoke=false;
                bookmarks=BM::Store{};bookmarksBase=BM::Store{};privateWindow=true;
                const BM::Id id=bookmarks.Add(BM::BarRoot,BM::End,L"Ajout volontaire",L"https://exemple.test/volontaire",0);SaveBookmarks();run();
                BM::Store onDisk;{std::ifstream in(std::filesystem::path(dir+L"/bookmarks"),std::ios::binary);onDisk=BM::Store::Read(in);}
                bool found=false;for(BM::Id x:onDisk.Root(BM::BarRoot).children)if(onDisk.Find(x)->title==L"Ajout volontaire")found=true;
                Expect(found,"D3: a bookmark added in a private window persists through the transaction");
                Expect(!std::filesystem::exists(dir+L"/history")&&!std::filesystem::exists(dir+L"/session")&&!std::filesystem::exists(dir+L"/settings")&&!std::filesystem::exists(dir+L"/log.txt"),"D3: no history, session, settings or log written with it");
                RemoveBookmark(id);run();{std::ifstream in(std::filesystem::path(dir+L"/bookmarks"),std::ios::binary);onDisk=BM::Store::Read(in);}
                Expect(onDisk.Size()==0,"D3: a removal from a private window is written too");
                privateWindow=false;std::tie(dataDir,sessionFile,downloadsFile,settingsFile,logFile,smoke)=saved;bookmarks=BM::Store{};bookmarksBase=BM::Store{};std::filesystem::remove_all(dir,ec);
            }
            // Point 8: a private window loads no history.
            {history=AddressBar::History{};privateWindow=true;LoadHistory();Expect(history.Items().empty(),"point 8: private window history stays empty");privateWindow=false;}
        }
        // Shutdown with a pending request: denied once, nothing left.
        PermissionArgs last(COREWEBVIEW2_PERMISSION_KIND_CAMERA);PermissionRequested(live,&last);run();
        DisposeElementSurfaces();
        Expect(last.deferral.completed==1&&last.state==COREWEBVIEW2_PERMISSION_STATE_DENY&&!RequestChipOpen(),"shutdown: pending request denied once, no chip");
        deferredJobs.clear();pages={live};current=0;
        DestroyWindow(window);window=nullptr;
    }
    // A9 window close with several tabs (« Confirmer avant de fermer plusieurs onglets » on), on
    // the real modal surface: a user close asks and can be cancelled or confirmed; the updater's
    // install handoff and a clear-on-exit already under way close without asking (a question
    // there would block the install / the shutdown); the sandbox demo still only demonstrates.
    {
        instance=GetModuleHandleW(nullptr);
        window=CreateWindowExW(WS_EX_TOOLWINDOW,L"STATIC",L"owner",WS_POPUP,0,0,1200,800,nullptr,nullptr,instance,nullptr);
        wchar_t cwd[MAX_PATH]{};GetCurrentDirectoryW(MAX_PATH,cwd);
        Expect(window&&modal.Create(instance,window,cwd,{}),"modal surface created");
        auto run=[]{for(int i=0;i<6&&!deferredJobs.empty();++i){auto jobs=std::move(deferredJobs);deferredJobs.clear();for(auto& j:jobs)j();}};
        auto closePosted=[]{MSG m{};bool any=false;while(PeekMessageW(&m,window,WM_CLOSE,WM_CLOSE,PM_REMOVE))any=true;return any;};
        auto a=std::make_shared<Tab>(),b=std::make_shared<Tab>(),c=std::make_shared<Tab>();
        for(auto& t:{a,b,c}){t->uri=L"https://exemple.test/";t->home=false;}
        pages={a,b,c};current=0;settings.confirmCloseTabs=true;closeConfirmed=false;closeWithoutPrompt=false;exitClear=ExitClear::Idle;
        // User close: asks, « Annuler » keeps the window.
        Expect(!CloseWindowAllowed()&&modalOpen&&modal.CurrentSpec().automationId==L"CloseWindow","user close with 3 tabs: asks first");
        modal.Finish(MD::CancelButton);run();
        Expect(!modalOpen&&!closeConfirmed&&!closePosted(),"user close cancelled: window kept");
        // User close confirmed: closes (WM_CLOSE re-posted, then allowed).
        Expect(!CloseWindowAllowed()&&modalOpen,"user close asks again");
        modal.Finish(MD::AcceptButton);run();
        Expect(!modalOpen&&closeConfirmed&&closePosted()&&CloseWindowAllowed(),"user close confirmed: window closes");
        closeConfirmed=false;
        // Updater install handoff (RestartInstall): never a question.
        closeWithoutPrompt=true;
        Expect(CloseWindowAllowed()&&!modalOpen,"install handoff closes with several tabs, no question");
        // Sandbox demo: still demonstrates (asks, reports the answer, never closes) even then.
        bool demoAnswered=false,demoOk=false;
        Expect(!CloseWindowAllowed(true,[&](bool ok){demoAnswered=true;demoOk=ok;})&&modalOpen,"demo: shows the question");
        modal.Finish(MD::AcceptButton);run();
        Expect(demoAnswered&&demoOk&&!closeConfirmed&&!closePosted(),"demo confirmed: reported, window kept");
        closeWithoutPrompt=false;
        // Clear on exit already waiting for the engine: the repeated WM_CLOSE goes through.
        exitClear=ExitClear::Waiting;
        Expect(CloseWindowAllowed()&&!modalOpen,"clear on exit under way: close continues, no new question");
        exitClear=ExitClear::Idle;
        // QA Fenêtres 8: the cross while a site's alert (or another question) is open: the close question waits its turn,
        // once however many clicks, and comes when the alert is answered (it was dropped: the cross did nothing).
        {   MD::Spec alert;alert.automationId=L"SiteAlert";alert.title=L"exemple.test";alert.buttons={{MD::AcceptButton,L"OK",MD::Role::Primary}};
            AskModal(alert,nullptr,nullptr);run();
            Expect(modalOpen&&modal.CurrentSpec().automationId==L"SiteAlert","QA Fenêtres 8 setup: a site's alert is open");
            Expect(!CloseWindowAllowed()&&!CloseWindowAllowed()&&modal.CurrentSpec().automationId==L"SiteAlert","QA Fenêtres 8: the cross keeps the window and leaves the alert in front");
            const auto queued=std::count_if(modalQueue.begin(),modalQueue.end(),[](const ModalJob& j){return j.spec.automationId==L"CloseWindow";});
            Expect(queued==1,"QA Fenêtres 8: the close question waits its turn, once for two clicks");
            modal.Finish(MD::AcceptButton);run();
            Expect(modalOpen&&modal.CurrentSpec().automationId==L"CloseWindow","QA Fenêtres 8: the alert answered, the close question comes");
            modal.Finish(MD::CancelButton);run();
            Expect(!modalOpen&&!closeConfirmed&&!closePosted(),"QA Fenêtres 8: « Annuler »: the window stays"); }
        // QA Fenêtres 13: « Agrandir » acts on the release over it, like Windows' caption buttons. A press alone, a press
        // slid off the button (the pointer leaves the non-client area) or released over the caption changes nothing.
        {   const bool zoomed=IsZoomed(window)!=FALSE;
            ChromeProc(window,WM_NCLBUTTONDOWN,HTMAXBUTTON,0);
            Expect((IsZoomed(window)!=FALSE)==zoomed&&maximizePress.held,"QA Fenêtres 13: a press on « Agrandir » changes nothing yet");
            ChromeProc(window,WM_NCMOUSELEAVE,0,0);ChromeProc(window,WM_NCLBUTTONUP,HTMAXBUTTON,0);
            Expect((IsZoomed(window)!=FALSE)==zoomed&&!maximizePress.held,"QA Fenêtres 13: pressed, slid off and back, released: nothing");
            ChromeProc(window,WM_NCLBUTTONDOWN,HTMAXBUTTON,0);ChromeProc(window,WM_NCLBUTTONUP,HTCAPTION,0);
            Expect((IsZoomed(window)!=FALSE)==zoomed&&!maximizePress.held,"QA Fenêtres 13: pressed, released over the caption: nothing");
            CaptionPress::Press p;p.Down();const bool go=p.Up(true);
            Expect(go&&!p.held&&!p.Up(true),"QA Fenêtres 13: pressed and released on the button: once"); }
        modal.Abort();run();deferredJobs.clear();pages={live};current=0;
        DestroyWindow(window);window=nullptr;
    }
    // A8 destinations: the public releases repository (notes of the running version, issues).
    Expect(ReleaseNotesUrl(L"0.3.132")==L"https://github.com/VALXXII/browser-releases/releases/tag/v0.3.132"&&ReleaseNotesUrl(L"dev")==L"https://github.com/VALXXII/browser-releases/releases","about: release notes of the running version");
    Expect(std::wstring(IssuesUrl)==L"https://github.com/VALXXII/valsbrowser/issues/new","about: report a problem on the public repository's issues");
    Expect(std::wstring(SourceUrl)==L"https://github.com/VALXXII/valsbrowser"&&std::wstring(WebsiteUrl)==L"https://valsbrowser.com","about: « Code source » opens the public repository, « Site web » valsbrowser.com");
    // A9 private window: the app writes nothing at all (session, history, downloads, settings, bookmarks, log).
    {
        const std::wstring dir=L"build/elements-integration/private-fixture";std::error_code ec;std::filesystem::remove_all(dir,ec);std::filesystem::create_directories(dir,ec);
        const auto saved=std::make_tuple(dataDir,sessionFile,downloadsFile,settingsFile,logFile,smoke,sessionReady);
        dataDir=dir;sessionFile=dir+L"/session";downloadsFile=dir+L"/downloads";settingsFile=dir+L"/settings";logFile=dir+L"/log.txt";smoke=false;sessionReady=true;privateWindow=true;
        SaveSession();SaveHistory();SaveDownloads();SaveSettings();SaveBookmarks();Log(L"NAV https://secret.example/");
        Expect(std::filesystem::is_empty(dir),"private window: no session, history, downloads, settings, bookmarks or log file written");
        settings.confirmCloseTabs=!settings.confirmCloseTabs;SaveSettings();settings.confirmCloseTabs=!settings.confirmCloseTabs;
        {std::size_t n=0;bool onlySettings=true;for(auto& e:std::filesystem::directory_iterator(dir)){++n;if(e.path().filename()!=L"settings")onlySettings=false;}
         Expect(n==1&&onlySettings,"D3: a setting changed on purpose in a private window is kept (settings file only, normal transaction)");}
        std::filesystem::remove(dir+L"/settings",ec);
        privateWindow=false;Log(L"control");
        Expect(!std::filesystem::is_empty(dir),"control: the same paths are written by a normal window");
        std::tie(dataDir,sessionFile,downloadsFile,settingsFile,logFile,smoke,sessionReady)=saved;std::filesystem::remove_all(dir,ec);
        Expect(PrivateCommandLine(L"C:/b/browser.exe",L"")==L"\"C:/b/browser.exe\" --private"&&PrivateCommandLine(L"C:/b/browser.exe",Profiles::DefaultId)==L"\"C:/b/browser.exe\" --private","private window from Personnel: same executable, only --private passed");
        Expect(PrivateCommandLine(L"C:/b/browser.exe",L"ptravail01")==L"\"C:/b/browser.exe\" --private --profile ptravail01","R-2: private window from Travail: --profile of its opener (read-only vault of that profile)");
        Expect(PrivateCommandLine(L"C:/b/browser.exe",L"..\\x --delete-profile y")==L"\"C:/b/browser.exe\" --private","R-2: an invalid profile id is never passed");
        // Review R-2: a private window reads the vault of the profile it was opened from, and none when that profile is unknown.
        { const std::wstring pdir=L"build/elements-integration/private-vault";std::error_code pec;std::filesystem::remove_all(pdir,pec);std::filesystem::create_directories(pdir,pec);
          {Vault::Store st;st.Save(L"https://travail.test",L"synth-travail",L"Synth-7777!",1);std::ofstream f(std::filesystem::path(pdir+L"\\passwords"),std::ios::binary);st.Write(f);}
          const std::wstring savedDir=dataDir;const std::wstring savedPrivateDir=privateVaultDir;dataDir=L"build/elements-integration/not-this-one";privateWindow=true;privateVaultDir=pdir;
          Expect(VaultFile()==pdir+L"\\passwords"&&ReadVault(0)==VaultLoad::Ok&&vault.Entries().size()==1&&vault.Entries()[0].user==L"synth-travail","R-2: a private window reads its opener profile's vault, not the window's data root");
          privateVaultDir.clear();
          Expect(ReadVault(0)==VaultLoad::Ok&&vaultLoaded&&vault.Entries().empty(),"R-2: opener profile unknown: no vault is read (never another profile's)");
          privateWindow=false;privateVaultDir=savedPrivateDir;dataDir=savedDir;vault=Vault::Store{};vaultBase=Vault::Store{};vaultLoaded=false;std::filesystem::remove_all(pdir,pec);
          Expect(VaultFile()==dataDir+L"\\passwords","R-2: a normal window keeps its own profile's vault"); }
        // V5: the native fill control is not armed right after it appeared (500 ms, same tab and navigation).
        { chrome.vaultKey=true;vaultKeySerial=live->serial;vaultKeyNav=live->navStamp;vaultKeyShownAt=GetTickCount64();
          Expect(!VaultKeyArmed(),"V5: the fill control ignores an activation before 500 ms");
          vaultKeyShownAt=GetTickCount64()-600;vaultKeyNav=live->navStamp+1;Expect(!VaultKeyArmed(),"V5: a navigation since it appeared re-arms it");
          chrome.vaultKey=false; }
        // Review 885d322 #2 / F11: the vault file's state is never mistaken for an empty vault.
        { const std::wstring vdir=L"build/elements-integration/vault-fixture";std::error_code vec;std::filesystem::remove_all(vdir,vec);std::filesystem::create_directories(vdir,vec);
          const std::wstring savedDir=dataDir;dataDir=vdir;
          Expect(ReadVault(0)==VaultLoad::Ok&&vaultLoaded&&vault.Entries().empty(),"F11: an absent vault file is an empty vault");
          {std::ofstream f(std::filesystem::path(VaultFile()),std::ios::binary);}
          Expect(ReadVault(0)==VaultLoad::Unavailable&&!vaultLoaded,"F11: a vault file of 0 bytes is unavailable, never an empty vault");
          {std::ofstream f(std::filesystem::path(VaultFile()),std::ios::binary);f<<"browser-passwords 9\n";}
          Expect(ReadVault(0)==VaultLoad::Unavailable&&!vaultLoaded,"F11: an unknown vault format is unavailable");
          {Vault::Store st;st.Save(L"https://a.test",L"synth",L"Synth-0000!",1);std::ofstream f(std::filesystem::path(VaultFile()),std::ios::binary);st.Write(f);}
          Expect(ReadVault(0)==VaultLoad::Ok&&vault.Entries().size()==1,"F11: a valid vault file is read");
          {HANDLE h=CreateFileW(VaultFile().c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
           Expect(h!=INVALID_HANDLE_VALUE&&ReadVault(0)==VaultLoad::Unavailable&&!vaultLoaded&&vault.Entries().empty(),"F11: a sharing violation is unavailable, never an empty vault");
           if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);}
          Expect(ReadVault(0)==VaultLoad::Ok&&vault.Entries().size()==1,"F11: readable again once the file is released");
          {struct Hold{std::wstring dir;HANDLE ready,done;};Hold hold{dataDir,CreateEventW(nullptr,TRUE,FALSE,nullptr),CreateEventW(nullptr,TRUE,FALSE,nullptr)};
           HANDLE th=CreateThread(nullptr,0,[](LPVOID p)->DWORD{auto* h=static_cast<Hold*>(p);ProfileStore::Lock l(h->dir);SetEvent(h->ready);WaitForSingleObject(h->done,10000);return 0;},&hold,0,nullptr);
           WaitForSingleObject(hold.ready,5000);
           const ULONGLONG t0=GetTickCount64();const auto r=ReadVault(0);
           Expect(r==VaultLoad::Busy&&GetTickCount64()-t0<500&&vaultLoaded&&vault.Entries().size()==1,"F9/F10: a busy profile never blocks the UI check and keeps the last known state");
           SetEvent(hold.done);WaitForSingleObject(th,5000);CloseHandle(th);CloseHandle(hold.ready);CloseHandle(hold.done);}
          {Vault::Store st;std::ofstream f(std::filesystem::path(VaultFile()),std::ios::binary);st.Write(f);}   // the account removed in another window
          Expect(ReadVault(1000)==VaultLoad::Ok&&vault.Entries().empty(),"F11: a fresh read honours a removal made elsewhere");
          // Audit SEC-19: the periodic check re-reads and parses the file only when it changed since the last read.
          { vaultCheckedAt=0;Expect(VaultCached()==std::make_pair(true,(std::size_t)0),"SEC-19: the periodic check reads the vault once");
            vault.Save(L"https://memoire.test",L"synth",L"Synth-mem-0000!",2);   // memory only: a re-read would drop it
            vaultCheckedAt=0;Expect(VaultCached()==std::make_pair(true,(std::size_t)1)&&vault.Entries().size()==1,"SEC-19: file unchanged: the periodic check does NOT re-read or parse it");
            Sleep(30);{Vault::Store st;st.Save(L"https://a.test",L"synth",L"Synth-0000!",3);st.Save(L"https://b.test",L"synth",L"Synth-0001!",3);std::ostringstream o;st.Write(o);
             Expect(ProfileStore::WriteAtomic(VaultFile(),o.str()),"SEC-19 fixture: another window commits two accounts");}
            vaultCheckedAt=0;Expect(VaultCached()==std::make_pair(true,(std::size_t)2),"SEC-19: file changed: the periodic check re-reads it");
            vaultCheckedAt=GetTickCount64();std::filesystem::remove(std::filesystem::path(VaultFile()),vec);Expect(VaultCached().second==2,"SEC-19: still at most one check every 2 s");
            vaultCheckedAt=0;Expect(VaultCached()==std::make_pair(true,(std::size_t)0),"SEC-19: a removed file is seen at the next check (absent = empty)"); }
          // Review N-8: a vault file over 16 MB is never read (unavailable, not empty) and never written.
          { std::ofstream big(std::filesystem::path(VaultFile()),std::ios::binary);big<<Vault::Store::Header<<'\n';std::string pad(1<<20,'x');for(int k=0;k<17;++k)big<<pad; }
          Expect(ReadVault(0)==VaultLoad::Unavailable&&!vaultLoaded,"N-8: a vault file over 16 MB is unavailable (not read, never an empty vault)");
          std::filesystem::remove(std::filesystem::path(VaultFile()),vec);
          // Review N-7: an entry Windows cannot decrypt here is said, never a silent nothing.
          { Vault::Store st;st.Save(L"https://a.test",L"synth",L"Synth-0000!",1);std::ostringstream o;st.Write(o);std::string b=o.str();
            Expect(ReadVault(0)==VaultLoad::Ok,"N-7 setup: empty vault");vault=st;Vault::Entry e=vault.Entries()[0];
            std::wstring sec;const unsigned n0=vaultNoticesShown;
            Expect(VaultRevealForFill(e,L"https://a.test",sec)&&sec==L"Synth-0000!"&&vaultNoticesShown==n0,"N-7: a readable entry is revealed for the fill, nothing said");Wipe(sec);
            Expect(!VaultRevealForFill(e,L"https://b.test",sec)&&sec.empty()&&vaultNoticesShown==n0+1&&vaultLastNotice==L"Ce mot de passe ne peut pas être lu sur cet appareil.","N-7: an entry that cannot be decrypted here is said: « Ce mot de passe ne peut pas être lu sur cet appareil. »");
            I18n::SetForProcess(I18n::Locale::En);VaultRevealForFill(e,L"https://b.test",sec);I18n::SetForProcess(I18n::Locale::Fr);
            Expect(vaultLastNotice==L"This password can’t be read on this device.","N-7 in English: « This password can’t be read on this device. »");
            vault=Vault::Store{};vaultBase=Vault::Store{}; }
          // Review N-3: the 15 s time-out of a held login runs through the profile-scoped timer (DeferAfter), not a plain one.
          { const auto d0=delayedJobs.size(),s0=sandboxTimers.size();VaultAwait& w=vaultAwait[4242];w.seq=7;std::weak_ptr<Tab> none;
            VaultHoldTimeout(4242,7,none);
            Expect(delayedJobs.size()==d0+1&&sandboxTimers.size()==s0,"N-3: the held login's time-out is a profile-scoped timer (DeferAfter: the profile that held it, never the one on screen)");
            UINT_PTR id=0;for(auto& j:delayedJobs)id=j.first;auto job=std::move(delayedJobs[id]);delayedJobs.erase(id);KillTimer(nullptr,id);job();
            Expect(!vaultAwait.count(4242),"N-3: when it fires, the held login is dropped"); }
          dataDir=savedDir;vault=Vault::Store{};vaultBase=Vault::Store{};vaultLoaded=false;std::filesystem::remove_all(vdir,vec); }
        // Review 885d322 #1: a pending capture (its secret) is bound to the tab's document and wiped.
        { PromptJob a;a.spec.secret=L"Synth-capture-0000!-long-enough";PromptJob b=std::move(a);
          Expect(a.spec.secret.empty()&&b.spec.secret==L"Synth-capture-0000!-long-enough","capture: a moved job leaves no copy of the secret behind");
          int answered=0;auto queue=[&]{PromptJob j;j.spec.kind=OP::Kind::PasswordSave;j.spec.demo=false;j.spec.secret=L"Synth-capture-0000!";j.tab=live;j.answers.push_back([&](OP::Result&){++answered;});promptQueue.push_back(std::move(j));};
          const std::wstring o=L"https://compte.exemple.test";
          queue();vaultCapture[live->serial].Start(o,0);VaultNavigationStarting(live,11,o+L"/landing");VaultNavigationStarting(live,11,o+L"/after-redirect");
          Expect(answered==0&&promptQueue.size()==1,"capture: the submission and its same-origin redirect keep the save offer (host wiring)");
          VaultNavigationStarting(live,12,o+L"/other");
          Expect(answered==1&&promptQueue.empty()&&!vaultCapture.count(live->serial),"capture: the tab's next navigation drops the offer and its secret");
          queue();vaultCapture[live->serial].Start(o,0);VaultNavigationStarting(live,13,L"https://banque.exemple.test/");
          Expect(answered==2&&promptQueue.empty(),"capture: an immediate navigation to another origin drops the offer");
          queue();vaultCapture[live->serial].Start(o,0);VaultNavigationStarting(live,14,o+L"/landing");VaultNavigationCompleted(live,14,false);
          Expect(answered==3&&promptQueue.empty(),"capture: a failed submission drops the offer");
          queue();vaultCapture[live->serial].Start(o,0);AbortTabPrompts(live);
          Expect(answered==4&&promptQueue.empty(),"capture: closing the tab drops the offer and its secret");
          Expect(!VaultOfferStillValid(live,o)&&!VaultOfferStillValid(nullptr,o),"capture: the show/answer guard refuses a tab whose engine source is not the capture origin (PumpPrompt and the answer use it; shown path covered by vault_e2e)");
          vaultCapture.clear(); }
        // Engine passwords, owner decision « option A »: the activation date and the days of use are recorded; NOTHING is
        // ever deleted automatically; after 30 days of use, with « Mots de passe » on and a readable vault, Réglages ›
        // Mots de passe OFFERS the deletion; it happens only after a click AND the A5-style confirmation; the result is
        // said (deleted, or failed with the reason) and, once deleted, the offer is gone for good.
        { const std::wstring mdir=L"build/elements-integration/vault-migration";std::error_code mec;std::filesystem::remove_all(mdir,mec);std::filesystem::create_directories(mdir,mec);
          const std::wstring savedDir=dataDir;dataDir=mdir;const bool wasActive=Vault::ActiveFlag(),wasOn=settings.passwords;const std::int64_t day=24LL*3600*1000,t0=1790000000000LL;
          const std::wstring state=mdir+L"\\vault-engine-migration";settings.passwords=true;
          int engineCalls=0;HRESULT engineAnswer=S_OK;
          vaultEngineClearHook=[&](std::function<void(HRESULT)> done){++engineCalls;done(engineAnswer);};   // the engine call, injected
          Vault::ActiveFlag()=false;Expect(VaultEngineMigrationStep(t0)==EngineStep::Nothing&&!std::filesystem::exists(state)&&!VaultEngineOfferDue(),"option A: vault inactive (engine-control test host): nothing recorded, no offer");
          Vault::ActiveFlag()=true;privateWindow=true;Expect(VaultEngineMigrationStep(t0)==EngineStep::Nothing&&!std::filesystem::exists(state)&&!VaultEngineOfferDue(),"option A: a private window records nothing and offers nothing");
          privateWindow=false;
          Expect(VaultEngineMigrationStep(t0)==EngineStep::Recorded&&VaultEngineMigrationStep(t0+3600*1000)==EngineStep::Nothing,"option A: the first active start records the activation date (once)");
          bool early=false;for(int k=1;k<29;++k)early=early||VaultEngineMigrationStep(t0+k*day)!=EngineStep::Nothing||VaultEngineOfferDue();
          Expect(!early&&engineCalls==0,"option A: 29 days of use: no offer, nothing deleted");
          AskVaultEngineDelete();Expect(engineCalls==0&&!modalOpen,"option A: before 30 days of use even a direct request deletes nothing (no dialog)");
          Expect(VaultEngineMigrationStep(t0+400*day)==EngineStep::OfferDue&&engineCalls==0,"option A: the 30th day of use (whatever the calendar says): the offer is due, NOTHING deleted automatically");
          Expect(VaultEngineOfferDue(),"option A: Réglages › Mots de passe shows the offer");
          settings.passwords=false;Expect(!VaultEngineOfferDue(),"option A: no offer while « Mots de passe » is off");settings.passwords=true;
          { std::ofstream bad(std::filesystem::path(mdir+L"\\passwords"),std::ios::binary);bad<<"pas un coffre\n"; }
          Expect(!VaultEngineOfferDue(),"option A: no offer while the vault is unreadable");
          // QC Réglages « Illisible »: the manager row's toast says why and what to do (Designer's words), for the causes ReadVault
          // already tells apart (busy / unreadable); saving and filling keep their own texts. Fictitious vault, temporary folder.
          { wchar_t qroot[MAX_PATH]{};GetCurrentDirectoryW(MAX_PATH,qroot);std::filesystem::create_directories(std::wstring(qroot)+L"/build/popups",mec);
            // The toast surface only exists once created (as the browser does at start): a hidden owner, disposed after the captures.
            HWND qowner=nullptr;const bool qmade=!contextToast.Window();
            if(qmade){qowner=CreateWindowExW(WS_EX_TOOLWINDOW,L"STATIC",L"owner",WS_POPUP,0,0,1200,800,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);Expect(qowner&&contextToast.Create(GetModuleHandleW(nullptr),qowner,qroot),"QC Illisible setup: toast surface created");}
            auto shot=[&](const std::wstring& name){for(UINT dpi:{96u,192u})Expect(NewestToast()&&NewestToast()->RenderForTest(qroot,(std::wstring(qroot)+L"/build/popups/qc-vault-toast-"+name+L"-"+std::to_wstring(dpi)+L".png").c_str(),dpi),"QC Illisible: manager toast rendered");};
            const unsigned n0=vaultNoticesShown;ShowVaultManager(false);shot(L"unreadable-fr");
            Expect(vaultNoticesShown==n0+1&&vaultLastNotice==L"Le fichier des mots de passe ne peut pas être lu. Rien n’a été effacé. Fermez les autres fenêtres de Browser, puis réessayez."&&!passwordDemo.Visible(),"QC Illisible: unreadable file: the reason and what to do, no list");
            Expect(!LoadVault(TR(vault_fill_canceled))&&vaultLastNotice==TR(vault_unreadable),"QC Illisible: filling keeps its own text");
            I18n::SetForProcess(I18n::Locale::En);ShowVaultManager(false);shot(L"unreadable-en");
            Expect(vaultLastNotice==L"The password file can’t be read. Nothing was deleted. Close other Browser windows, then try again."&&std::wstring(TR(settings_vault_unreadable))==L"Can’t be read","QC Illisible: English toast and row value");
            I18n::SetForProcess(I18n::Locale::Fr);
            const std::wstring vd=VaultDir();HANDLE got=CreateEventW(nullptr,TRUE,FALSE,nullptr),release=CreateEventW(nullptr,TRUE,FALSE,nullptr);
            std::thread holder([&]{ProfileStore::Lock other(vd,0);if(other.Held())SetEvent(got);WaitForSingleObject(release,15000);});   // another holder of the profile lock
            Expect(WaitForSingleObject(got,5000)==WAIT_OBJECT_0,"QC Illisible setup: the profile lock is held by another thread");
            ShowVaultManager(false);shot(L"busy-fr");Expect(vaultLastNotice==L"Le fichier des mots de passe est utilisé par une autre fenêtre de Browser. Fermez-la, puis réessayez.","QC Illisible: busy profile: which window and what to do");
            I18n::SetForProcess(I18n::Locale::En);ShowVaultManager(false);shot(L"busy-en");Expect(vaultLastNotice==L"The password file is in use by another Browser window. Close it, then try again.","QC Illisible: busy, in English");
            I18n::SetForProcess(I18n::Locale::Fr);SetEvent(release);holder.join();CloseHandle(got);CloseHandle(release);
            if(qmade){contextToast.Dispose();if(qowner)DestroyWindow(qowner);} }
          std::filesystem::remove(mdir+L"\\passwords",mec);
          Vault::ActiveFlag()=false;Expect(!VaultEngineOfferDue(),"option A: no offer while the vault is inactive");Vault::ActiveFlag()=true;
          Expect(VaultEngineOfferDue(),"option A: the offer is back once everything allows it");
          // The B05 list shows the offer with its button (real mode only).
          NativeChrome::PasswordDemo::Window list;list.SetReal({},[](std::uint64_t){return false;});list.SetEngineOffer(true,[]{});
          auto hasOffer=[&](const MD::Spec& sp){for(auto& l:sp.links)if(l.automationId==L"VaultEngineOffer")return true;return false;};
          Expect(hasOffer(list.ListSpecForTest()),"option A: the B05 list carries the link row « Supprimer les anciens mots de passe… »");
          list.SetEngineOffer(false,[]{});Expect(!hasOffer(list.ListSpecForTest()),"option A: no button when the offer is not due");
          list.SetReadOnly(true);list.SetEngineOffer(true,[]{});Expect(!hasOffer(list.ListSpecForTest()),"option A: never in a read-only (private) list");list.SetReadOnly(false);
          // The confirmation (A5 pattern): « Annuler » deletes nothing; « Supprimer » deletes; a failure is said with its reason.
          instance=GetModuleHandleW(nullptr);
          window=CreateWindowExW(WS_EX_TOOLWINDOW,L"STATIC",L"owner",WS_POPUP,0,0,1200,800,nullptr,nullptr,instance,nullptr);
          wchar_t cwd[MAX_PATH]{};GetCurrentDirectoryW(MAX_PATH,cwd);
          Expect(window&&modal.Create(instance,window,cwd,{}),"option A: modal surface created");
          auto run=[]{for(int i=0;i<6&&!deferredJobs.empty();++i){auto jobs=std::move(deferredJobs);deferredJobs.clear();for(auto& j:jobs)j();}};
          AskVaultEngineDelete();run();
          Expect(modalOpen&&modal.CurrentSpec().automationId==L"DeleteEnginePasswords"&&modal.CurrentSpec().buttons.size()==2&&modal.CurrentSpec().buttons[1].role==MD::Role::Danger&&engineCalls==0,"option A: a click opens the confirmation (Annuler / destructive action), nothing deleted yet");
          modal.Finish(MD::CancelButton);run();modal.FinishAnimationsForTest();
          Expect(!modalOpen&&engineCalls==0&&VaultEngineOfferDue(),"option A: « Annuler »: nothing deleted, the offer stays");
          // Review N-2: a profile switch (SwitchWorkspace -> CloseVaultSurfaces) closes the dialog; the list never comes back
          // for the profile now on screen; a late deletion answer never touches another dialog.
          { const unsigned n0=vaultNoticesShown;
            AskVaultEngineDelete();run();std::ofstream(std::filesystem::path(mdir+L"\\passwords"),std::ios::binary)<<"pas un coffre\n";modal.Finish(MD::CancelButton);run();modal.FinishAnimationsForTest();
            Expect(vaultNoticesShown==n0+1,"N-2 control: after « Annuler » the host tries to bring the list back (observable: the unreadable vault is said)");
            std::filesystem::remove(mdir+L"\\passwords",mec);
            AskVaultEngineDelete();run();Expect(modalOpen&&modal.CurrentSpec().automationId==L"DeleteEnginePasswords","N-2 setup: the confirmation is open");
            std::ofstream(std::filesystem::path(mdir+L"\\passwords"),std::ios::binary)<<"pas un coffre\n";const unsigned n1=vaultNoticesShown;
            CloseVaultSurfaces();run();modal.FinishAnimationsForTest();
            Expect(!modalOpen&&engineCalls==0&&vaultNoticesShown==n1,"N-2: a profile switch closes the « Supprimer les anciens mots de passe de Browser ? » dialog, nothing deleted, the list does not come back");
            std::filesystem::remove(mdir+L"\\passwords",mec);
            std::function<void(HRESULT)> late;vaultEngineClearHook=[&](std::function<void(HRESULT)> done){++engineCalls;late=done;};
            AskVaultEngineDelete();run();modal.ActivateForTest(MD::Dialog::ButtonHit(1));run();
            Expect(engineCalls==1&&modalOpen&&modal.BusyForTest()&&late,"N-2 setup: the deletion is under way (busy)");
            CloseVaultSurfaces();run();modal.FinishAnimationsForTest();
            MD::Spec other;other.automationId=L"OtherDialog";other.title=L"Autre";other.buttons={{MD::AcceptButton,L"OK",MD::Role::Primary}};AskModal(other,nullptr,nullptr);run();
            Expect(modalOpen&&modal.CurrentSpec().automationId==L"OtherDialog","N-2 setup: another dialog is open after the switch");
            late(E_FAIL);run();
            Expect(modalOpen&&modal.CurrentSpec().automationId==L"OtherDialog"&&modal.ErrorForTest().empty()&&!modal.BusyForTest()&&!vaultEngineJustDeleted,"N-2: a deletion answer arriving after the switch never touches the dialog now open");
            modal.Abort();run();modal.FinishAnimationsForTest();engineCalls=0;
            vaultEngineClearHook=[&](std::function<void(HRESULT)> done){++engineCalls;done(engineAnswer);}; }
          engineAnswer=E_FAIL;AskVaultEngineDelete();run();
          modal.ActivateForTest(MD::Dialog::ButtonHit(1));run();
          Expect(engineCalls==1&&modalOpen&&!modal.BusyForTest()&&modal.ErrorForTest().find(L"0x80004005")!=std::wstring::npos&&VaultEngineOfferDue(),"option A: a failed deletion is said in the dialog with its reason; nothing recorded, the offer stays");
          engineAnswer=S_OK;modal.ActivateForTest(MD::Dialog::ButtonHit(1));run();modal.FinishAnimationsForTest();
          Vault::EngineMigration after;{std::string b;ProfileStore::ReadAll(state,b);Vault::EngineMigration::Read(b,after);}
          Expect(engineCalls==2&&!modalOpen&&after.cleared>0&&!VaultEngineOfferDue(),"option A: « Supprimer » after the confirmation deletes, the dialog closes, the deletion is recorded and the offer is gone");
          Expect(VaultEngineMigrationStep(t0+500*day)==EngineStep::Nothing&&!VaultEngineOfferDue(),"option A: the offer never comes back (next starts)");
          AskVaultEngineDelete();run();Expect(!modalOpen&&engineCalls==2,"option A: after the deletion a direct request opens nothing");
          { std::ofstream bad(std::filesystem::path(state),std::ios::binary);bad<<"autre chose\n"; }
          Expect(VaultEngineMigrationStep(t0+501*day)==EngineStep::Recorded&&!VaultEngineOfferDue(),"option A: an unreadable state file is never taken as an old date (re-recorded: never an early offer)");
          modal.Abort();run();modal.Dispose();DestroyWindow(window);window=nullptr;vaultEngineClearHook=nullptr;
          settings.passwords=wasOn;Vault::ActiveFlag()=wasActive;dataDir=savedDir;std::filesystem::remove_all(mdir,mec); }
        // Review V-5: the capture (DevTools domains) is attached only while it can be used.
        { const bool wasActive=Vault::ActiveFlag(),wasOn=settings.passwords;
          Vault::ActiveFlag()=false;settings.passwords=true;Expect(!VaultCaptureWanted(),"V-5: vault inactive (engine-control test host): no DevTools capture on any tab");
          Vault::ActiveFlag()=true;settings.passwords=false;Expect(!VaultCaptureWanted(),"V-5: « Mots de passe » off: no DevTools capture");
          settings.passwords=true;privateWindow=true;Expect(!VaultCaptureWanted(),"V-5: private window: no capture");
          privateWindow=false;Expect(VaultCaptureWanted(),"V-5: vault active, « Mots de passe » on, normal window: capture attached");
          Vault::ActiveFlag()=wasActive;settings.passwords=wasOn; }
        // « Effacer en quittant » says what it really deletes (ClearBrowsingDataAll includes the engine's saved passwords and forms).
        { const bool wasActive=Vault::ActiveFlag();Vault::ActiveFlag()=false;const std::wstring off=ClearOnExitNote();Vault::ActiveFlag()=true;const std::wstring on=ClearOnExitNote();Vault::ActiveFlag()=wasActive;
          Expect(off.find(L"mots de passe")!=std::wstring::npos&&on.find(L"mots de passe")!=std::wstring::npos&&off!=on,"clear on exit: the note names the saved passwords it deletes (vault inactive: all of them; active: those not kept yet)"); }
        // A5 with engine categories but no engine profile (no live tab / older runtime): a real failure, never « effacé ».
        { HRESULT got=S_FALSE;StartClearSelected({false,true,true,false,false},1,[&](HRESULT hr){got=hr;});Expect(FAILED(got),"A5: cookies/cache selected without an engine profile is reported as a failure");
          // QA Fenêtres 7: that failure says why and what to do (open a page), never a code.
          Expect(ClearDataFailureText(got)==TR(clear_data_failed_no_page),"QA Fenêtres 7: no live page: « Ouvrez une page, puis réessayez »");
          for(HRESULT hr:{HRESULT_FROM_WIN32(ERROR_LOCK_VIOLATION),HRESULT_FROM_WIN32(ERROR_WRITE_FAULT),HRESULT_FROM_WIN32(ERROR_FILE_INVALID),E_NOINTERFACE,E_FAIL,E_ABORT}){
              const std::wstring t=ClearDataFailureText(hr);Expect(!t.empty()&&t.find(L"0x")==std::wstring::npos&&t.find(L"(")==std::wstring::npos,"QA Fenêtres 7: the clear-data failure line carries no code");}
          Expect(ClearDataFailureText(HRESULT_FROM_WIN32(ERROR_LOCK_VIOLATION))==TR(clear_data_failed_busy)&&ClearDataFailureText(HRESULT_FROM_WIN32(ERROR_WRITE_FAULT))==TR(clear_data_failed_disk)&&ClearDataFailureText(HRESULT_FROM_WIN32(ERROR_FILE_INVALID))==TR(clear_data_failed_format)&&ClearDataFailureText(E_FAIL)==TR(clear_data_failed_engine),"QA Fenêtres 7: one reason per cause"); }
        // Startup recovery relaunch (PR62 contract): the mode and this window's session are kept.
        Expect(RelaunchArgs(L"--private",true,L"wabc")==L"--private","recovery relaunch of a private window stays private, claims no session");
        Expect(RelaunchArgs(L"",false,L"wabc")==L"--restore-window wabc","recovery relaunch of a normal window adopts its own session again");
        Expect(RelaunchArgs(L"--restore-window wold --debug-sandbox",false,L"wnew")==L" --debug-sandbox --restore-window wnew"||RelaunchArgs(L"--restore-window wold --debug-sandbox",false,L"wnew")==L"--debug-sandbox --restore-window wnew","recovery relaunch replaces an older --restore-window by this window's id");
        Expect(std::wstring(PrivateProfileName)==L"browser-private","private window: dedicated InPrivate profile name, never the live profile");
    }
    Expect(AboutStatusNow().title==L"Mises à jour indisponibles"&&!AboutStatusNow().hasButton,"about: build without the update engine says so, no fake check");
    // QA Fenêtres 25: our « Imprimer… » in a page menu (link, selection) shows Ctrl+P, as in the tab menu.
    { const auto g=PagePrintGroup();Expect(g.size()==3&&g[0].separator&&g[1].id==PagePrintItem&&g[1].shortcut==L"Ctrl+P"&&g[2].id==PagePdfItem,"QA Fenêtres 25: « Imprimer… » in a page menu shows Ctrl+P"); }
    Expect(PageMenuLabel(L"Imprimer...")==L"Imprimer\u2026"&&PageMenuLabel(L"Save as...")==L"Save as\u2026"&&PageMenuLabel(L"Copier")==L"Copier"&&
           std::wstring(TR(cmd_print)).find(L"...")==std::wstring::npos,"QA Fenêtres 25: the engine's « Imprimer... » / « Save as... » read with the single « … »");
    // QA Fenêtres 6: « Impression impossible » always says why; « Réessayer » only where trying again can work.
    {   const auto off=PrintErrorSpec(PrintFailureOf(COREWEBVIEW2_PRINT_STATUS_PRINTER_UNAVAILABLE,false)),win=PrintErrorSpec(PrintFailureOf(COREWEBVIEW2_PRINT_STATUS_OTHER_ERROR,false));
        const auto gone=PrintErrorSpec(PrintFailureOf(COREWEBVIEW2_PRINT_STATUS_OTHER_ERROR,true));
        Expect(off.detail==TR(print_offline)&&off.action==TR(print_retry),"QA Fenêtres 6: printer offline: the board's reason and « Réessayer »");
        Expect(win.detail==TR(print_failed_windows)&&!win.detail.empty()&&win.action==TR(print_retry),"QA Fenêtres 6: any other failure says Windows refused it, with « Réessayer »");
        Expect(gone.detail==TR(print_failed_tab_closed)&&gone.action.empty()&&gone.error&&gone.durationMs==0,"QA Fenêtres 6: tab closed: says so and what to do, no « Réessayer » that cannot work");
        Expect(win.help==L"Windows n’a pas accepté l’impression. Vérifiez l’imprimante dans les paramètres de Windows, puis cliquez sur Réessayer.","help sentence: printing « Refusée par Windows »"); }
    // QA Fenêtres 16 / Onglets 4: « Enregistrer en PDF » that fails says why (C8 error toast), with « Réessayer ».
    {   wchar_t tmp[MAX_PATH]{};GetTempPathW(MAX_PATH,tmp);std::wstring here=tmp;while(!here.empty()&&(here.back()==L'\\'||here.back()==L'/'))here.pop_back();
        Expect(PdfFailureIn(L"")==PdfFailure::Folder&&PdfFailureIn(here+L"\\no-such-folder-qa-16")==PdfFailure::Folder,"QA Fenêtres 16: no download folder: « Dossier introuvable »");
        Expect(PdfFailureIn(here)==PdfFailure::Page,"QA Fenêtres 16: a writable folder with room: the page refused the PDF");
        Expect(PdfFailureIn(here,ERROR_DISK_FULL)==PdfFailure::Disk&&PdfFailureIn(here,ERROR_ACCESS_DENIED)==PdfFailure::ReadOnly&&PdfFailureIn(here,ERROR_PATH_NOT_FOUND)==PdfFailure::Folder,"QA Fenêtres 16: our own write's error gives the reason");
        bool probeLeft=false;for(const auto& e:std::filesystem::directory_iterator(here))if(e.path().filename().wstring().rfind(L".browser-pdf-check-",0)==0)probeLeft=true;
        Expect(!probeLeft,"QA Fenêtres 16: the folder check leaves no file behind");
        const auto folder=PdfFailedSpec(PdfFailure::Folder),disk=PdfFailedSpec(PdfFailure::Disk),gone=PdfFailedSpec(PdfFailure::TabClosed);
        Expect(folder.message==TR(pdf_failed)&&folder.detail==TR(pdf_failed_folder)&&folder.action==TR(print_retry)&&folder.error&&folder.durationMs==0,"QA Fenêtres 16: « PDF non enregistré · Dossier introuvable », « Réessayer », stays");
        Expect(disk.detail==TR(download_error_disk_full)&&PdfFailedSpec(PdfFailure::ReadOnly).detail==TR(pdf_failed_read_only)&&PdfFailedSpec(PdfFailure::Page).detail==TR(pdf_failed_page),"QA Fenêtres 16: one reason per cause");
        Expect(gone.detail==TR(pdf_failed_tab_closed)&&gone.action.empty(),"QA Fenêtres 16: tab closed: said, no « Réessayer »");
        Expect(folder.help==L"Le dossier des téléchargements est introuvable. Choisissez un autre dossier dans Réglages, puis cliquez sur Réessayer."
               &&PdfFailedSpec(PdfFailure::ReadOnly).help==L"Le dossier des téléchargements est en lecture seule. Choisissez un autre dossier dans Réglages, puis cliquez sur Réessayer."
               &&disk.help==L"Le disque est plein. Libérez de la place, puis cliquez sur Réessayer.","help sentences: « Dossier introuvable », « Dossier en lecture seule », « Disque plein » say why and what to do");
        for(const auto& s:{folder,disk,PdfFailedSpec(PdfFailure::ReadOnly)})Expect(s.help.find(L":\\")==std::wstring::npos&&s.help.find(L'\\')==std::wstring::npos,"a help sentence never names a path"); }
    // QA Fenêtres 9: « Impossible d'ouvrir la fenêtre » says why and always offers « Réessayer » (the tabs are never lost).
    for(auto why:{WindowLaunchFailure::Busy,WindowLaunchFailure::Disk,WindowLaunchFailure::Refused}){const auto s=WindowLaunchFailedSpec(why);
        Expect(s.message==TR(window_launch_failed)&&!s.detail.empty()&&s.action==TR(downloads_action_retry)&&s.error&&s.durationMs==0,"QA Fenêtres 9: every window launch failure has its reason and « Réessayer »");}
    Expect(WindowLaunchFailedSpec(WindowLaunchFailure::Busy).help==L"Une autre fenêtre de Browser utilise ce profil. Attendez un instant, puis cliquez sur Réessayer."
           &&WindowLaunchFailedSpec(WindowLaunchFailure::Disk).help==L"La nouvelle fenêtre n’a pas pu enregistrer ses onglets : le disque est plein ou protégé. Libérez de la place, puis cliquez sur Réessayer."
           &&WindowLaunchFailedSpec(WindowLaunchFailure::Refused).help==L"Windows n’a pas ouvert la fenêtre. Ses onglets sont gardés. Cliquez sur Réessayer, ou ils se rouvriront au prochain démarrage de Browser.",
           "help sentences: the three « Impossible d'ouvrir la fenêtre » reasons; only « Refusée par Windows » (its tabs already written) promises they reopen");
    Expect(WindowLaunchFailedSpec(WindowLaunchFailure::Busy).detail==TR(window_launch_failed_busy)&&WindowLaunchFailedSpec(WindowLaunchFailure::Disk).detail==TR(window_launch_failed_disk)&&WindowLaunchFailedSpec(WindowLaunchFailure::Refused).detail==TR(window_launch_failed_refused),"QA Fenêtres 9: one reason per cause");
    // Origin labels shown in dialogs.
    Expect(OriginLabel(L"https://www.exemple.test:8443/a?b")==L"exemple.test:8443"&&OriginLabel(L"about:blank")==L"Cette page"&&OriginLabel(L"https://user@site.test/")==L"site.test","origin label");
    pages.clear();
    if(failures){std::fprintf(stderr,"%d failure(s)\n",failures);return 1;}
    puts("PASS elements integration: deferrals once, deny by default, sandbox guard and bridge, schemes, labels, B01 request chip lifecycle");
    return 0;
}
