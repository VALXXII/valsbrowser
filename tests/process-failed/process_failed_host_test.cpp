// Crash of 14 Dec 2026 on the test server (build/research/crash-panneau.md of the annotation banner worker): in « Panneau »,
// the annotation mode switched on, the chat panel's renderer and the page's renderer failed, then browser.exe died on a
// null write. src/main.cpp itself (its window, the annotation mode, the chat, the tab's crash page) with a STAND-IN
// WebView2 engine that raises ProcessFailed exactly where the real one does: on the view whose process failed, through
// the handlers the browser registered, every kind of failure, alone and in a row:
//   * the chat panel (« Panneau », its page ready), the page, both in a row (both orders, and both before the message
//     loop turns), with a turn running, in « Commentaire » with its bubble open, and the engine itself gone at the end;
//   * the engine's contract checked at every step: a controller is never closed from inside one of its own view's events
//     (the browser used to do that: the panel's ProcessFailed destroyed the panel there);
//   * what the person sees afterwards: a helper process (GPU, utility, an iframe's renderer...) leaves the chat as it
//     is; a lost page closes it (its closed state) and the next opening makes a new one; the page's own renderer shows
//     the tab's crash page and the mode ends; the browser is never halted (but by the engine's own exit).
// Screen-free: a desktop of its own (CreateDesktop), never displayed. No WebView2 (the stand-in), no network, no profile
// (everything goes to <out>), no agent: BROWSER_ANNOTATIONS_TEST=1 with a missing fake agent (every agent refused); the
// run refuses to start otherwise. Run by tests/process-failed/run.py (in a job object).
#include "../../src/main.cpp"
#include <cstdio>

namespace PF {   // the test's own names (src/main.cpp is in the global namespace)
static int failures = 0, checks = 0;
static void Expect(bool ok, const std::string& what) { ++checks; std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str()); if (!ok) ++failures; Log(std::wstring(ok ? L"TEST ok " : L"TEST FAIL ") + std::wstring(what.begin(), what.end())); }
static LPWSTR Dup(const std::wstring& s) { auto* p = static_cast<LPWSTR>(CoTaskMemAlloc((s.size() + 1) * sizeof(wchar_t))); if (p) std::memcpy(p, s.c_str(), (s.size() + 1) * sizeof(wchar_t)); return p; }

// ---- the stand-in engine ------------------------------------------------------------------------------------------------
// Its objects are never deleted (the test's lifetime): what matters is what the browser calls, and when.
static const HRESULT Gone = HRESULT(0x8007139FL);   // HRESULT_FROM_WIN32(ERROR_INVALID_STATE): the real engine's answer once a controller is closed
static int insideEventCloses = 0;   // Close() of a controller while one of its own view's events is being raised
static int controllersMade = 0;

struct Settings final : ICoreWebView2Settings {
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override { if (!out) return E_POINTER; if (id == IID_IUnknown || id == IID_ICoreWebView2Settings) { *out = this; return S_OK; } *out = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
#define FLAG(Name) HRESULT STDMETHODCALLTYPE get_##Name(BOOL* v) override { if (v) *v = TRUE; return S_OK; } HRESULT STDMETHODCALLTYPE put_##Name(BOOL) override { return S_OK; }
    FLAG(IsScriptEnabled) FLAG(IsWebMessageEnabled) FLAG(AreDefaultScriptDialogsEnabled) FLAG(IsStatusBarEnabled) FLAG(AreDevToolsEnabled)
    FLAG(AreDefaultContextMenusEnabled) FLAG(AreHostObjectsAllowed) FLAG(IsZoomControlEnabled) FLAG(IsBuiltInErrorPageEnabled)
#undef FLAG
};
static Settings settingsObject;

template<class I> struct Args : I {   // event arguments: on the stack of the raise, no other interface
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override { if (!out) return E_POINTER; if (id == IID_IUnknown) { *out = this; return S_OK; } *out = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
};
struct FailedArgs final : Args<ICoreWebView2ProcessFailedEventArgs> {
    COREWEBVIEW2_PROCESS_FAILED_KIND kind = COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED;
    HRESULT STDMETHODCALLTYPE get_ProcessFailedKind(COREWEBVIEW2_PROCESS_FAILED_KIND* v) override { if (v) *v = kind; return S_OK; }
};
struct StartingArgs final : Args<ICoreWebView2NavigationStartingEventArgs> {
    std::wstring uri; UINT64 id = 0; BOOL cancel = FALSE;
    HRESULT STDMETHODCALLTYPE get_Uri(LPWSTR* v) override { if (v) *v = Dup(uri); return S_OK; }
    HRESULT STDMETHODCALLTYPE get_IsUserInitiated(BOOL* v) override { if (v) *v = FALSE; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_IsRedirected(BOOL* v) override { if (v) *v = FALSE; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_RequestHeaders(ICoreWebView2HttpRequestHeaders** v) override { if (v) *v = nullptr; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE get_Cancel(BOOL* v) override { if (v) *v = cancel; return S_OK; }
    HRESULT STDMETHODCALLTYPE put_Cancel(BOOL v) override { cancel = v; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_NavigationId(UINT64* v) override { if (v) *v = id; return S_OK; }
};
struct CompletedArgs final : Args<ICoreWebView2NavigationCompletedEventArgs> {
    UINT64 id = 0;
    HRESULT STDMETHODCALLTYPE get_IsSuccess(BOOL* v) override { if (v) *v = TRUE; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_WebErrorStatus(COREWEBVIEW2_WEB_ERROR_STATUS* v) override { if (v) *v = COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_NavigationId(UINT64* v) override { if (v) *v = id; return S_OK; }
};
struct MessageArgs final : Args<ICoreWebView2WebMessageReceivedEventArgs> {
    std::wstring source, json;
    HRESULT STDMETHODCALLTYPE get_Source(LPWSTR* v) override { if (v) *v = Dup(source); return S_OK; }
    HRESULT STDMETHODCALLTYPE get_WebMessageAsJson(LPWSTR* v) override { if (v) *v = Dup(json); return S_OK; }
    HRESULT STDMETHODCALLTYPE TryGetWebMessageAsString(LPWSTR* v) override { if (v) *v = nullptr; return E_INVALIDARG; }
};

enum Ev { EvNavStart, EvContent, EvSource, EvHistory, EvNavDone, EvFrameStart, EvFrameDone, EvDialog, EvPermission, EvFailed, EvMessage,
          EvNewWindow, EvTitle, EvFullScreen, EvResource, EvClose, EvCount };

// One WebView: the handlers the browser registered, raised as the engine raises them (a copy of the list, each handler
// held during its call). Closed (its controller's Close): every call answers Gone and nothing is raised any more.
struct View final : ICoreWebView2 {
    std::string name; std::wstring source; bool closed = false, rendererDead = false, navigations = false;
    int dispatching = 0, posts = 0; UINT64 nextNav = 100; INT64 nextToken = 1;
    std::vector<std::pair<INT64, IUnknown*>> handlers[EvCount];
    explicit View(std::string n) : name(std::move(n)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override { if (!out) return E_POINTER; if (id == IID_IUnknown || id == IID_ICoreWebView2) { *out = static_cast<ICoreWebView2*>(this); return S_OK; } *out = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT Add(Ev e, IUnknown* h, EventRegistrationToken* t) { if (closed) return Gone; if (!h) return E_INVALIDARG; h->AddRef(); handlers[e].push_back({nextToken, h}); if (t) t->value = nextToken; ++nextToken; return S_OK; }
    HRESULT Remove(Ev e, EventRegistrationToken t) { auto& l = handlers[e]; for (auto it = l.begin(); it != l.end(); ++it) if (it->first == t.value) { IUnknown* h = it->second; l.erase(it); h->Release(); return S_OK; } return S_OK; }
    void Detach() { closed = true; for (auto& l : handlers) { auto copy = l; l.clear(); for (auto& h : copy) h.second->Release(); } }
    template<class H, class A> void Raise(Ev e, A* args) {
        if (closed) return;
        auto copy = handlers[e]; for (auto& h : copy) h.second->AddRef();
        ++dispatching; for (auto& h : copy) static_cast<H*>(h.second)->Invoke(this, args); --dispatching;
        for (auto& h : copy) h.second->Release();
    }
    void Failed(COREWEBVIEW2_PROCESS_FAILED_KIND kind) {
        if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED || kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED) rendererDead = true;
        FailedArgs a; a.kind = kind; Raise<ICoreWebView2ProcessFailedEventHandler>(EvFailed, &a);
    }
    void Message(const std::wstring& from, const std::wstring& json) { MessageArgs a; a.source = from; a.json = json; Raise<ICoreWebView2WebMessageReceivedEventHandler>(EvMessage, &a); }
    // A navigation of the page (its crash page, a reload): a new renderer, then « starting » and « completed » at the next
    // turns of the message loop, as the engine does.
    void Navigation(const std::wstring& uri) {
        rendererDead = false; if (!navigations) return;
        const UINT64 id = ++nextNav;
        Defer([this, uri, id] {
            StartingArgs s; s.uri = uri; s.id = id; Raise<ICoreWebView2NavigationStartingEventHandler>(EvNavStart, &s);
            if (s.cancel) return;
            Defer([this, id] { CompletedArgs c; c.id = id; Raise<ICoreWebView2NavigationCompletedEventHandler>(EvNavDone, &c); });
        });
    }
#define EVENT(Name, Handler, E) \
    HRESULT STDMETHODCALLTYPE add_##Name(Handler* h, EventRegistrationToken* t) override { return Add(E, h, t); } \
    HRESULT STDMETHODCALLTYPE remove_##Name(EventRegistrationToken t) override { return Remove(E, t); }
    EVENT(NavigationStarting, ICoreWebView2NavigationStartingEventHandler, EvNavStart)
    EVENT(ContentLoading, ICoreWebView2ContentLoadingEventHandler, EvContent)
    EVENT(SourceChanged, ICoreWebView2SourceChangedEventHandler, EvSource)
    EVENT(HistoryChanged, ICoreWebView2HistoryChangedEventHandler, EvHistory)
    EVENT(NavigationCompleted, ICoreWebView2NavigationCompletedEventHandler, EvNavDone)
    EVENT(FrameNavigationStarting, ICoreWebView2NavigationStartingEventHandler, EvFrameStart)
    EVENT(FrameNavigationCompleted, ICoreWebView2NavigationCompletedEventHandler, EvFrameDone)
    EVENT(ScriptDialogOpening, ICoreWebView2ScriptDialogOpeningEventHandler, EvDialog)
    EVENT(PermissionRequested, ICoreWebView2PermissionRequestedEventHandler, EvPermission)
    EVENT(ProcessFailed, ICoreWebView2ProcessFailedEventHandler, EvFailed)
    EVENT(WebMessageReceived, ICoreWebView2WebMessageReceivedEventHandler, EvMessage)
    EVENT(NewWindowRequested, ICoreWebView2NewWindowRequestedEventHandler, EvNewWindow)
    EVENT(DocumentTitleChanged, ICoreWebView2DocumentTitleChangedEventHandler, EvTitle)
    EVENT(ContainsFullScreenElementChanged, ICoreWebView2ContainsFullScreenElementChangedEventHandler, EvFullScreen)
    EVENT(WebResourceRequested, ICoreWebView2WebResourceRequestedEventHandler, EvResource)
    EVENT(WindowCloseRequested, ICoreWebView2WindowCloseRequestedEventHandler, EvClose)
#undef EVENT
    HRESULT STDMETHODCALLTYPE get_Settings(ICoreWebView2Settings** v) override { if (!v) return E_POINTER; if (closed) { *v = nullptr; return Gone; } *v = &settingsObject; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_Source(LPWSTR* v) override { if (!v) return E_POINTER; if (closed) { *v = nullptr; return Gone; } *v = Dup(source); return S_OK; }
    HRESULT STDMETHODCALLTYPE Navigate(LPCWSTR uri) override { if (closed) return Gone; source = uri ? uri : L""; Navigation(source); return S_OK; }
    HRESULT STDMETHODCALLTYPE NavigateToString(LPCWSTR html) override { if (closed) return Gone; source = L"about:blank"; Navigation(L"data:text/html;charset=utf-8," + std::to_wstring(html ? wcslen(html) : 0)); return S_OK; }
    HRESULT STDMETHODCALLTYPE AddScriptToExecuteOnDocumentCreated(LPCWSTR, ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler* h) override {
        if (closed) return Gone; if (h) { h->AddRef(); Defer([h] { h->Invoke(S_OK, L"script"); h->Release(); }); } return S_OK; }
    HRESULT STDMETHODCALLTYPE RemoveScriptToExecuteOnDocumentCreated(LPCWSTR) override { return closed ? Gone : S_OK; }
    // A script answers « "ok" » (the mode's page script) at the next turn of the loop; a dead renderer answers a failure.
    HRESULT STDMETHODCALLTYPE ExecuteScript(LPCWSTR, ICoreWebView2ExecuteScriptCompletedHandler* h) override {
        if (closed) return Gone;
        if (h) { h->AddRef(); const bool dead = rendererDead; Defer([h, dead] { h->Invoke(dead ? E_FAIL : S_OK, dead ? L"null" : L"\"ok\""); h->Release(); }); }
        return S_OK; }
    HRESULT STDMETHODCALLTYPE CapturePreview(COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT, IStream*, ICoreWebView2CapturePreviewCompletedHandler*) override { return closed ? Gone : E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Reload() override { if (closed) return Gone; Navigation(source); return S_OK; }
    HRESULT STDMETHODCALLTYPE PostWebMessageAsJson(LPCWSTR) override { if (closed) return Gone; ++posts; return S_OK; }
    HRESULT STDMETHODCALLTYPE PostWebMessageAsString(LPCWSTR) override { if (closed) return Gone; ++posts; return S_OK; }
    HRESULT STDMETHODCALLTYPE CallDevToolsProtocolMethod(LPCWSTR, LPCWSTR, ICoreWebView2CallDevToolsProtocolMethodCompletedHandler* h) override {
        if (closed) return Gone; if (h) { h->AddRef(); Defer([h] { h->Invoke(E_FAIL, L"{}"); h->Release(); }); } return S_OK; }
    HRESULT STDMETHODCALLTYPE get_BrowserProcessId(UINT32* v) override { if (v) *v = 0; return closed ? Gone : S_OK; }
    HRESULT STDMETHODCALLTYPE get_CanGoBack(BOOL* v) override { if (v) *v = FALSE; return closed ? Gone : S_OK; }
    HRESULT STDMETHODCALLTYPE get_CanGoForward(BOOL* v) override { if (v) *v = FALSE; return closed ? Gone : S_OK; }
    HRESULT STDMETHODCALLTYPE GoBack() override { return closed ? Gone : S_OK; }
    HRESULT STDMETHODCALLTYPE GoForward() override { return closed ? Gone : S_OK; }
    HRESULT STDMETHODCALLTYPE GetDevToolsProtocolEventReceiver(LPCWSTR, ICoreWebView2DevToolsProtocolEventReceiver** v) override { if (v) *v = nullptr; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Stop() override { return closed ? Gone : S_OK; }
    HRESULT STDMETHODCALLTYPE get_DocumentTitle(LPWSTR* v) override { if (!v) return E_POINTER; *v = Dup(L"page"); return closed ? Gone : S_OK; }
    HRESULT STDMETHODCALLTYPE AddHostObjectToScript(LPCWSTR, VARIANT*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE RemoveHostObjectFromScript(LPCWSTR) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE OpenDevToolsWindow() override { return closed ? Gone : S_OK; }
    HRESULT STDMETHODCALLTYPE get_ContainsFullScreenElement(BOOL* v) override { if (v) *v = FALSE; return closed ? Gone : S_OK; }
    HRESULT STDMETHODCALLTYPE AddWebResourceRequestedFilter(const LPCWSTR, const COREWEBVIEW2_WEB_RESOURCE_CONTEXT) override { return closed ? Gone : S_OK; }
    HRESULT STDMETHODCALLTYPE RemoveWebResourceRequestedFilter(const LPCWSTR, const COREWEBVIEW2_WEB_RESOURCE_CONTEXT) override { return closed ? Gone : S_OK; }
};

struct Controller final : ICoreWebView2Controller {
    View* view = nullptr; RECT bounds{}; BOOL visible = FALSE; HWND parent = nullptr, host = nullptr; bool closed = false;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override { if (!out) return E_POINTER; if (id == IID_IUnknown || id == IID_ICoreWebView2Controller) { *out = static_cast<ICoreWebView2Controller*>(this); return S_OK; } *out = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE get_IsVisible(BOOL* v) override { if (v) *v = visible; return closed ? Gone : S_OK; }
    HRESULT STDMETHODCALLTYPE put_IsVisible(BOOL v) override { if (closed) return Gone; visible = v; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_Bounds(RECT* r) override { if (r) *r = bounds; return closed ? Gone : S_OK; }
    HRESULT STDMETHODCALLTYPE put_Bounds(RECT r) override { if (closed) return Gone; bounds = r; if (host) MoveWindow(host, r.left, r.top, r.right - r.left, r.bottom - r.top, FALSE); return S_OK; }
    HRESULT STDMETHODCALLTYPE get_ZoomFactor(double* z) override { if (z) *z = 1; return closed ? Gone : S_OK; }
    HRESULT STDMETHODCALLTYPE put_ZoomFactor(double) override { return closed ? Gone : S_OK; }
    HRESULT STDMETHODCALLTYPE add_ZoomFactorChanged(ICoreWebView2ZoomFactorChangedEventHandler*, EventRegistrationToken*) override { return closed ? Gone : S_OK; }
    HRESULT STDMETHODCALLTYPE remove_ZoomFactorChanged(EventRegistrationToken) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE SetBoundsAndZoomFactor(RECT r, double) override { return put_Bounds(r); }
    HRESULT STDMETHODCALLTYPE MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON) override { return closed ? Gone : S_OK; }
    HRESULT STDMETHODCALLTYPE add_MoveFocusRequested(ICoreWebView2MoveFocusRequestedEventHandler*, EventRegistrationToken*) override { return closed ? Gone : S_OK; }
    HRESULT STDMETHODCALLTYPE remove_MoveFocusRequested(EventRegistrationToken) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE add_GotFocus(ICoreWebView2FocusChangedEventHandler*, EventRegistrationToken*) override { return closed ? Gone : S_OK; }
    HRESULT STDMETHODCALLTYPE remove_GotFocus(EventRegistrationToken) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE add_LostFocus(ICoreWebView2FocusChangedEventHandler*, EventRegistrationToken*) override { return closed ? Gone : S_OK; }
    HRESULT STDMETHODCALLTYPE remove_LostFocus(EventRegistrationToken) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE add_AcceleratorKeyPressed(ICoreWebView2AcceleratorKeyPressedEventHandler*, EventRegistrationToken*) override { return closed ? Gone : S_OK; }
    HRESULT STDMETHODCALLTYPE remove_AcceleratorKeyPressed(EventRegistrationToken) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE get_ParentWindow(HWND* h) override { if (h) *h = parent; return closed ? Gone : S_OK; }
    HRESULT STDMETHODCALLTYPE put_ParentWindow(HWND h) override { if (closed) return Gone; parent = h; return S_OK; }
    HRESULT STDMETHODCALLTYPE NotifyParentWindowPositionChanged() override { return closed ? Gone : S_OK; }
    // The engine's contract checked here: never from inside one of this view's own events.
    HRESULT STDMETHODCALLTYPE Close() override {
        if (closed) return S_OK;
        if (view && view->dispatching) { ++insideEventCloses; Log(L"TEST ENGINE Close() of the " + std::wstring(view->name.begin(), view->name.end()) + L" controller from inside one of its own view's events"); }
        closed = true; if (view) view->Detach(); return S_OK; }
    HRESULT STDMETHODCALLTYPE get_CoreWebView2(ICoreWebView2** v) override { if (!v) return E_POINTER; if (closed || !view) { *v = nullptr; return Gone; } *v = view; return S_OK; }
};

// The tabs' environment: every controller asked for arrives at the next turn of the message loop (the chat's panel and
// bubble: windowed hosting, no ICoreWebView2Environment3 here).
static Controller* lastMade = nullptr;
struct Environment final : ICoreWebView2Environment {
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override { if (!out) return E_POINTER; if (id == IID_IUnknown || id == IID_ICoreWebView2Environment) { *out = static_cast<ICoreWebView2Environment*>(this); return S_OK; } *out = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE CreateCoreWebView2Controller(HWND parent, ICoreWebView2CreateCoreWebView2ControllerCompletedHandler* h) override {
        if (!h) return E_POINTER;
        auto* c = new Controller(); c->view = new View("chat"); c->parent = parent; ++controllersMade; lastMade = c;
        h->AddRef(); Defer([h, c] { h->Invoke(S_OK, c); h->Release(); });
        return S_OK; }
    HRESULT STDMETHODCALLTYPE CreateWebResourceResponse(IStream*, int, LPCWSTR, LPCWSTR, ICoreWebView2WebResourceResponse** r) override { if (r) *r = nullptr; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE get_BrowserVersionString(LPWSTR* v) override { if (!v) return E_POINTER; *v = Dup(L"0.0.0.0 (process-failed test)"); return S_OK; }
    HRESULT STDMETHODCALLTYPE add_NewBrowserVersionAvailable(ICoreWebView2NewBrowserVersionAvailableEventHandler*, EventRegistrationToken*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE remove_NewBrowserVersionAvailable(EventRegistrationToken) override { return E_NOTIMPL; }
};
static Environment engine;

// ---- the window's message loop ------------------------------------------------------------------------------------------
static void Pump(int ms) {
    const ULONGLONG end = GetTickCount64() + ms; MSG m;
    do { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(2); } while (GetTickCount64() < end);
}

// ---- the page (one tab), with the handlers src/main.cpp's NewTab registers for what this test raises ----------------------
static std::shared_ptr<Tab> page; static Controller* pageController = nullptr; static View* pageView = nullptr; static std::wstring pageUrl;
static void MakePage() {
    page = std::make_shared<Tab>(); page->title = L"one"; page->home = false; page->uri = pageUrl; page->revealed = page->everShown = true;
    pageController = new Controller(); pageView = new View("page"); pageController->view = pageView; pageView->source = pageUrl; pageView->navigations = true;
    pageController->parent = window;
    pageController->host = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 1, 1, window, nullptr, instance, nullptr);
    page->controller.p = pageController; page->view.p = pageView; page->host = pageController->host;
    std::weak_ptr<Tab> weak = page; EventRegistrationToken token{};
    // as NewTab: ProcessFailed(weak.lock(), a)
    auto failed = Callback<ICoreWebView2ProcessFailedEventHandler, ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs*>([weak](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* a) -> HRESULT { return ProcessFailed(weak.lock(), a); });
    pageView->add_ProcessFailed(failed, &token); failed->Release();
    // NewTab's NavigationStarting, its first steps (the mode, the crash page, the error pages) and its SourceChanged
    // (our own pages report about:blank / data: and keep the address they stand for)
    auto starting = Callback<ICoreWebView2NavigationStartingEventHandler, ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs*>([weak](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* a) -> HRESULT {
        auto tab = weak.lock(); if (!tab || tab->closed || halted) return S_OK;
        tab->certificateError = false; AnnotationNavigation(tab); ++tab->navStamp;
        LPWSTR raw = nullptr; a->get_Uri(&raw); const std::wstring uri = raw ? raw : L""; CoTaskMemFree(raw); UINT64 id = 0; a->get_NavigationId(&id);
        if (CrashPageNavigationStarting(tab, a, uri)) return S_OK;
        ErrorPageNavigationStarting(tab, uri, id);
        AnnotationNavigation(tab); ++tab->navStamp;   // SourceChanged
        const bool hostPage = uri == L"about:blank" || uri.rfind(L"data:", 0) == 0;
        tab->uri = uri; if (!tab->errorPage.shown.empty() && hostPage) { tab->uri = tab->errorPage.shown; tab->home = false; }
        return S_OK; });
    pageView->add_NavigationStarting(starting, &token); starting->Release();
    auto completed = Callback<ICoreWebView2NavigationCompletedEventHandler, ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*>([weak](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* a) -> HRESULT { return NavigationCompleted(weak.lock(), a); });
    pageView->add_NavigationCompleted(completed, &token); completed->Release();
    pages = {page}; current = 0; page->usedAt = ++useClock;
}
// Back to the site, renderer alive, no crash page (between cases).
static void ResetPage() {
    page->errorPage = ErrorPageState{}; page->crash = CrashPageState{}; page->uri = pageUrl; page->home = false; page->hang.probing = page->hang.reloading = false;
    pageView->source = pageUrl; pageView->rendererDead = false;
}

// ---- the chat ---------------------------------------------------------------------------------------------------------------
static Controller* ChatController() { return lastMade; }
static View* ChatView() { return lastMade ? lastMade->view : nullptr; }
static void ChatReady() { if (auto* v = ChatView()) v->Message(ChatPanelView::PageUrl, L"{\"v\":1,\"type\":\"ready\",\"build\":\"process-failed test\"}"); Pump(60); }
static bool ChatAlive() { return Chat::view.Exists() && Chat::view.Usable(environment.p) && ChatController() && !ChatController()->closed; }
static void SetLayout(bool comment) { Chat::LoadProjects(); Chat::projects.layout = comment ? "comment" : "panel"; }
static const char* KindName(COREWEBVIEW2_PROCESS_FAILED_KIND k) {
    switch (k) {
    case COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED: return "browser process exited";
    case COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED: return "render process exited";
    case COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_UNRESPONSIVE: return "render process unresponsive";
    case COREWEBVIEW2_PROCESS_FAILED_KIND_FRAME_RENDER_PROCESS_EXITED: return "frame render process exited";
    case COREWEBVIEW2_PROCESS_FAILED_KIND_UTILITY_PROCESS_EXITED: return "utility process exited";
    case COREWEBVIEW2_PROCESS_FAILED_KIND_SANDBOX_HELPER_PROCESS_EXITED: return "sandbox helper process exited";
    case COREWEBVIEW2_PROCESS_FAILED_KIND_GPU_PROCESS_EXITED: return "GPU process exited";
    case COREWEBVIEW2_PROCESS_FAILED_KIND_PPAPI_PLUGIN_PROCESS_EXITED: return "plugin process exited";
    case COREWEBVIEW2_PROCESS_FAILED_KIND_PPAPI_BROKER_PROCESS_EXITED: return "plugin broker process exited";
    default: return "unknown process exited";
    }
}
static const COREWEBVIEW2_PROCESS_FAILED_KIND helperKinds[] = {
    COREWEBVIEW2_PROCESS_FAILED_KIND_GPU_PROCESS_EXITED, COREWEBVIEW2_PROCESS_FAILED_KIND_UTILITY_PROCESS_EXITED, COREWEBVIEW2_PROCESS_FAILED_KIND_FRAME_RENDER_PROCESS_EXITED,
    COREWEBVIEW2_PROCESS_FAILED_KIND_SANDBOX_HELPER_PROCESS_EXITED, COREWEBVIEW2_PROCESS_FAILED_KIND_PPAPI_PLUGIN_PROCESS_EXITED,
    COREWEBVIEW2_PROCESS_FAILED_KIND_PPAPI_BROKER_PROCESS_EXITED, COREWEBVIEW2_PROCESS_FAILED_KIND_UNKNOWN_PROCESS_EXITED};
static const COREWEBVIEW2_PROCESS_FAILED_KIND lostKinds[] = {COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED, COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_UNRESPONSIVE};

// The mode switched on as the person does (Ctrl+Maj+A: the command the band's button sends), its page script in, the chat
// as the layout wants it (« Panneau »: the panel opened by the mode, its page ready; « Commentaire »: the warm bubble's page
// ready, a bubble opened on an element).
static bool ModeOn(bool comment, const std::string& name) {
    SetLayout(comment); ResetPage();
    if (Ann::s.active) Ann::Exit(L"test reset");
    AnnotationCommand(AnnotateCommand); Pump(120);
    if (!Ann::s.active || !Ann::s.injected) { Expect(false, name + ": the mode is on, its page script in"); return false; }
    if (!comment) {
        if (!Chat::Open() || !Chat::view.Exists()) { Expect(false, name + ": « Panneau »: the panel opened with the mode"); return false; }
        ChatReady();
        if (!Chat::panelReady) { Expect(false, name + ": the panel's page ready"); return false; }
    } else {
        if (!Chat::view.Exists()) { Expect(false, name + ": « Commentaire »: the warm bubble's page made at the mode's start"); return false; }
        ChatReady();
        RECT element{200, 220, 320, 260}; MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(&element), 2);
        Chat::OpenBubble("c_process_failed", &element, "#buy", false, "Acheter"); Pump(120);
        if (!Chat::BubbleOpen()) { Expect(false, name + ": a bubble open on an element"); return false; }
    }
    return true;
}
// Between cases: the mode off, the chat's WebView gone (the next case starts as from the first opening).
static void ModeOff() {
    if (Ann::s.active) Ann::Exit(L"test reset");
    Pump(60); Chat::view.Destroy(); Chat::panelReady = false; Chat::turn.active = false; Pump(30); ResetPage();
}
static std::string State() {
    char b[256]; std::snprintf(b, sizeof b, "[mode %s, panel %s, bubble %s, chat WebView %s, crash page %s, halted %s, closes inside an event %d]",
        Ann::s.active ? "on" : "off", Chat::Open() ? "open" : "closed", Chat::BubbleOpen() ? "open" : "closed", Chat::view.Exists() ? "kept" : "gone",
        CrashPageOn(page) ? "shown" : "no", halted ? "YES" : "no", insideEventCloses);
    return b;
}

static int Main(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 3) { std::fputs("usage: process_failed_host_test <repo root> <out folder>\n", stderr); return 2; }
    {   // the agent guard: never a real agent
        wchar_t v[8] = L"", f[MAX_PATH] = L"";
        if (!GetEnvironmentVariableW(L"BROWSER_ANNOTATIONS_TEST", v, 8) || wcscmp(v, L"1") != 0 || !GetEnvironmentVariableW(L"BROWSER_CHAT_FAKE_AGENT", f, MAX_PATH) || GetFileAttributesW(f) != INVALID_FILE_ATTRIBUTES) {
            std::fputs("FAIL: refused: BROWSER_ANNOTATIONS_TEST=1 and a missing BROWSER_CHAT_FAKE_AGENT are required (no agent may start)\n", stderr); return 2; }
    }
    base = argv[1]; const std::wstring out = argv[2]; std::filesystem::create_directories(out);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const std::wstring deskName = L"BrowserProcessFailed" + std::to_wstring(GetCurrentProcessId());
    HDESK desk = CreateDesktopW(deskName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk || !SetThreadDesktop(desk)) { std::fprintf(stderr, "FAIL: own desktop (%lu)\n", GetLastError()); return 1; }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); instance = GetModuleHandleW(nullptr);
    dataDir = out + L"\\data"; std::filesystem::create_directories(dataDir);
    logFile = out + L"\\process-failed.log"; std::filesystem::remove(logFile);
    settingsFile = dataDir + L"\\settings.txt"; sessionFile = dataDir + L"\\session.txt"; downloadsFile = dataDir + L"\\downloads.txt";
    for (auto name : NativeChrome::FontFiles) AddFontResourceExW((base + L"\\assets\\fonts\\" + name).c_str(), FR_PRIVATE, nullptr);
    paper = CreateSolidBrush(BG);
    WNDCLASSW wc{}; wc.lpfnWndProc = WndProc; wc.hInstance = instance; wc.lpszClassName = L"ProcessFailedTest"; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); RegisterClassW(&wc);
    const UINT sys = GetDpiForSystem();
    CreateWindowW(wc.lpszClassName, L"browser", WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN,
                  MulDiv(40, sys, 96), MulDiv(40, sys, 96), MulDiv(1280, sys, 96), MulDiv(900, sys, 96), nullptr, nullptr, instance, nullptr);
    if (!window) { std::fputs("FAIL: window\n", stderr); return 1; }
    NativeUI::ConfigureFullClientFrame(window); NativeUI::RoundNatively(window);
    if (FAILED(chrome.Init(window, base))) { std::fputs("FAIL: chrome\n", stderr); return 1; }
    motion.SetReducedMotion(true); chrome.SetMotion(&motion); UpdateFont();   // the server that crashed ran with reduced motion
    CreateDownloadPanel(); CreateSettingsPanel(); CreateHistoryPanel(); CreateBookmarkSurfaces();
    Ann::Prefs::SetOnboarded(settings);   // as the crashed run: annotation-onboarded=1 (no tutorial over the page)
    environment.set(&engine);
    {   // the page: a local file, as on the server
        const std::wstring site = out + L"\\site"; std::filesystem::create_directories(site);
        { std::ofstream f(std::filesystem::path(site + L"\\one.html")); f << "<!doctype html><title>one</title><button id=buy>Acheter</button>\n"; }
        std::wstring url = L"file:///" + site + L"/one.html"; std::wstring enc; for (auto c : url) { if (c == L'\\') enc += L'/'; else if (c == L' ') enc += L"%20"; else enc += c; } url = enc;
        pageUrl = url;
    }
    MakePage();
    ShowWindow(window, SW_SHOWNORMAL); Layout(); Pump(150);

    // ---- 1. « Panneau »: a helper process of the engine fails, reported on the panel's view: the chat stays as it is ----
    for (auto kind : helperKinds) {
        const std::string name = std::string("Panneau, the panel's view: ") + KindName(kind);
        if (!ModeOn(false, name)) { ModeOff(); continue; }
        const int made = controllersMade, closes = insideEventCloses;
        ChatView()->Failed(kind); Pump(120);
        Expect(!halted && insideEventCloses == closes, name + ": the browser goes on " + State());
        Expect(Chat::Open() && ChatAlive() && Chat::panelReady && controllersMade == made, name + ": the chat stays open with its page (the engine restarts that process) " + State());
        Expect(Ann::s.active, name + ": the mode stays on " + State());
        ModeOff();
    }
    // ---- 2. « Panneau »: the panel's page is lost: its closed state, never from inside its own event; it opens again ----
    for (bool turnRunning : {false, true})
    for (auto kind : lostKinds) {
        const std::string name = std::string("Panneau, the panel's view: ") + KindName(kind) + (turnRunning ? ", a turn running" : "");
        if (!ModeOn(false, name)) { ModeOff(); continue; }
        if (turnRunning) { Chat::turn.active = true; Chat::turn.id = "t_process_failed"; }
        const int closes = insideEventCloses;
        ChatView()->Failed(kind); Pump(150);
        Expect(!halted, name + ": the browser goes on " + State());
        Expect(insideEventCloses == closes, name + ": the panel's controller is never closed from inside its own event " + State());
        Expect(!Chat::Open() && !Chat::view.Exists() && !Chat::panelReady, name + ": the chat's closed state, its WebView gone " + State());
        Expect(Ann::s.active && page->view.p && !CrashPageOn(page), name + ": the mode and the page stay " + State());
        if (turnRunning) Expect(Chat::turn.active, name + ": the turn goes on (the agent is not the panel)");
        const int made = controllersMade;
        Chat::OpenPanel(); Pump(120); ChatReady();
        Expect(Chat::Open() && ChatAlive() && Chat::panelReady && controllersMade == made + 1, name + ": opened again: a new panel, ready " + State());
        ModeOff();
    }
    // ---- 3. The page alone (« Panneau », the panel open): its own renderer -> the crash page, the mode ends ----
    for (auto kind : helperKinds) {
        const std::string name = std::string("Panneau, the page's view: ") + KindName(kind);
        if (!ModeOn(false, name)) { ModeOff(); continue; }
        pageView->Failed(kind); Pump(400);
        Expect(!halted && !CrashPageOn(page) && Ann::s.active && Chat::Open() && ChatAlive(), name + ": nothing changes " + State());
        ModeOff();
    }
    {   const std::string name = "Panneau, the page's view: render process exited";
        if (ModeOn(false, name)) {
            const int closes = insideEventCloses;
            pageView->Failed(COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED); Pump(900);
            Expect(!halted && insideEventCloses == closes, name + ": the browser goes on " + State());
            Expect(CrashPageOn(page), name + ": the tab's crash page " + State());
            Expect(!Ann::s.active && !Chat::Open(), name + ": the mode ends (its page is gone), the panel with it " + State());
        }
        ModeOff();
    }
    {   const std::string name = "Panneau, the page's view: render process unresponsive";
        if (ModeOn(false, name)) {
            pageView->Failed(COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_UNRESPONSIVE); Pump(300);
            Expect(!halted && !CrashPageOn(page) && Ann::s.active && Chat::Open(), name + ": the browser goes on, the page may come back (its own window asks) " + State());
        }
        ModeOff();
    }
    // ---- 4. Both, in a row (the server's sequence), both orders, with and without a turn of the loop between them ----
    struct Both { bool chatFirst, loopBetween, turnRunning, comment; };
    for (const Both b : {Both{true, true, false, false}, Both{true, false, false, false}, Both{false, true, false, false}, Both{false, false, false, false},
                         Both{true, true, true, false}, Both{false, false, true, false},
                         Both{true, true, false, true}, Both{true, false, false, true}, Both{false, true, false, true}, Both{false, false, true, true}}) {
        const std::string name = std::string(b.comment ? "Commentaire" : "Panneau") + ", both renderers: " + (b.chatFirst ? "the chat's then the page's" : "the page's then the chat's") +
                                 (b.loopBetween ? ", the loop turning between them" : ", in the same turn of the loop") + (b.turnRunning ? ", a turn running" : "");
        if (!ModeOn(b.comment, name)) { ModeOff(); continue; }
        if (b.turnRunning) { Chat::turn.active = true; Chat::turn.id = "t_process_failed"; }
        const int closes = insideEventCloses;
        View* chat = ChatView();
        if (b.chatFirst) chat->Failed(COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED); else pageView->Failed(COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED);
        if (b.loopBetween) Pump(200);
        if (b.chatFirst) pageView->Failed(COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED); else chat->Failed(COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED);
        Pump(900);
        Expect(!halted, name + ": the browser goes on " + State());
        Expect(insideEventCloses == closes, name + ": no controller closed from inside its own event " + State());
        Expect(CrashPageOn(page) && !Ann::s.active, name + ": the tab's crash page, the mode off " + State());
        Expect(!Chat::Open() && !Chat::BubbleOpen() && !Chat::view.Exists(), name + ": the chat closed, its WebView gone " + State());
        ModeOff();
    }
    // ---- 5. « Commentaire », the bubble open: a helper process leaves it; a lost page closes it ----
    for (auto kind : helperKinds) {
        const std::string name = std::string("Commentaire, the bubble's view: ") + KindName(kind);
        if (!ModeOn(true, name)) { ModeOff(); continue; }
        ChatView()->Failed(kind); Pump(120);
        Expect(!halted && Chat::BubbleOpen() && ChatAlive() && Ann::s.active, name + ": the bubble stays open with its page " + State());
        ModeOff();
    }
    for (auto kind : lostKinds) {
        const std::string name = std::string("Commentaire, the bubble's view: ") + KindName(kind);
        if (!ModeOn(true, name)) { ModeOff(); continue; }
        const int closes = insideEventCloses;
        ChatView()->Failed(kind); Pump(150);
        Expect(!halted && insideEventCloses == closes, name + ": the browser goes on, nothing closed from inside its own event " + State());
        Expect(!Chat::BubbleOpen() && !Chat::view.Exists() && Ann::s.active, name + ": the bubble closes with its page (as when its WebView cannot be made), the mode stays " + State());
        RECT element{200, 220, 320, 260}; MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(&element), 2);
        const int made = controllersMade;
        Chat::OpenBubble("c_process_failed", &element, "#buy", false, "Acheter"); Pump(120); ChatReady();
        Expect(Chat::BubbleOpen() && ChatAlive() && controllersMade == made + 1, name + ": a click on the element opens it again, a new page " + State());
        ModeOff();
    }
    // ---- 6. The engine itself gone: every view hears it; the browser stops as before (its error, here not shown), never a
    //         controller closed from inside its own event, nothing touched afterwards ----
    {   const std::string name = "Panneau, the engine gone (browser process exited on both views)";
        if (ModeOn(false, name)) {
            workspaceTest = true; qaExpectTerminal = true;   // Fail()'s message box is not shown (it would wait for a click)
            const int closes = insideEventCloses;
            View* chat = ChatView(); chat->Failed(COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED); pageView->Failed(COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED);
            Pump(400);
            Expect(halted, name + ": the browser's engine failure path (halted, as before) " + State());
            Expect(insideEventCloses == closes, name + ": no controller closed from inside its own event " + State());
            // once halted, every deferred job is dropped (src/main.cpp RunDeferredJobs): the chat's late close too —
            // nothing is touched after the engine is gone (the window shows the engine's error)
            Expect(Chat::view.Exists(), name + ": nothing of the chat touched after the halt " + State());
        }
    }
    std::printf("%s: %d checks, %d failures (controllers made %d, closed from inside their own event %d)\n", failures ? "FAIL" : "PASS", checks, failures, controllersMade, insideEventCloses);
    std::fflush(stdout); TerminateProcess(GetCurrentProcess(), failures ? 1 : 0); return failures ? 1 : 0;
}
} // namespace PF

int wmain(int argc, wchar_t** argv) { return PF::Main(argc, argv); }
