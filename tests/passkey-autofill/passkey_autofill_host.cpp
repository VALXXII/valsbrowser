// tests/passkey-autofill: a WebView2 host whose window is never shown (no ShowWindow, tool window, off every
// monitor, never activated), driven by run.py on local pages only.
//
//   passkey_autofill_host.exe --url <top page> --udf <temp profile> --script none|browser [--seconds N]
//
// Before the first page loads it turns on DevTools' virtual authenticator for the page (WebAuthn.enable, one
// internal CTAP2 authenticator that answers by itself): from then on the engine never uses the Windows passkey API
// for it (Chromium virtual_fido_discovery_factory.cc), so no Windows Security dialog can open whatever the page asks.
// If that fails, the page is never loaded. --script browser adds the browser's document script exactly as main.cpp
// does (AddScriptToExecuteOnDocumentCreated, NativeChrome::Passkey::NoAutofillScript); --script none is the engine
// as is (the reference that shows the passkey offered under the field).
#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <WebView2.h>
#include <cstdio>
#include <functional>
#include <string>
#include "passkey-autofill.h"

namespace {
template<class T> const wchar_t* GuidText();
#define GUID_TEXT(T,S) template<> const wchar_t* GuidText<T>() { return L##S; }
GUID_TEXT(ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,"{4e8a3389-c9d8-4bd2-b6b5-124fee6cc14d}")
GUID_TEXT(ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,"{6c4819f3-c9b7-4260-8127-c9f5bde7f68c}")
GUID_TEXT(ICoreWebView2NavigationCompletedEventHandler,"{d33a35bf-1c49-4f98-93ab-006e0533fe1c}")
GUID_TEXT(ICoreWebView2ExecuteScriptCompletedHandler,"{49511172-cc67-4bca-9923-137112f4c4cc}")
GUID_TEXT(ICoreWebView2CallDevToolsProtocolMethodCompletedHandler,"{5c4889f0-5ef6-4c5a-952c-d8f1b92d0574}")
GUID_TEXT(ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler,"{b99369f3-9b11-47b5-bc6f-8e7895fcea17}")

template<class I, class... A> class Handler final : public I {
    LONG refs = 1; IID iid{}; std::function<HRESULT(A...)> fn;
public:
    explicit Handler(std::function<HRESULT(A...)> f) : fn(std::move(f)) { CLSIDFromString(GuidText<I>(), &iid); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (id == IID_IUnknown || id == iid) { *out = static_cast<I*>(this); AddRef(); return S_OK; }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override { ULONG n = InterlockedDecrement(&refs); if (!n) delete this; return n; }
    HRESULT STDMETHODCALLTYPE Invoke(A... args) override { return fn(args...); }
};
template<class I, class... A, class F> I* Callback(F f) { return new Handler<I, A...>(std::move(f)); }

std::wstring url, udf, script = L"browser";
int seconds = 60, polls = 0;
ICoreWebView2Controller* controller = nullptr;
ICoreWebView2* view = nullptr;
bool finished = false;

std::string Utf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0'); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr); return s;
}
void Say(const std::wstring& s) { printf("%s\n", Utf8(s).c_str()); fflush(stdout); }
void Finish() { if (!finished) { finished = true; PostQuitMessage(0); } }
void After(UINT ms, TIMERPROC f) { SetTimer(nullptr, 0, ms, f); }

// One DevTools call; `then` runs with the result only when it succeeded (anything else ends the run, page unloaded).
void Call(const wchar_t* method, const wchar_t* params, std::function<void(const std::wstring&)> then) {
    auto done = Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler, HRESULT, LPCWSTR>(
        [m = std::wstring(method), then](HRESULT hr, LPCWSTR json) -> HRESULT {
            const std::wstring r = json ? json : L"";
            if (FAILED(hr)) { Say(L"VIRTUAL FAILED " + m + L" " + r); Finish(); return S_OK; }
            Say(L"DEVTOOLS " + m + L" " + r); then(r); return S_OK; });
    if (FAILED(view->CallDevToolsProtocolMethod(method, params, done))) { Say(L"VIRTUAL FAILED " + std::wstring(method)); Finish(); }
    done->Release();
}
void Poll() {
    if (finished) return;
    view->ExecuteScript(L"JSON.stringify(window.results||{})", Callback<ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR>([](HRESULT, LPCWSTR r) -> HRESULT {
        const std::wstring s = r ? r : L"";
        if (s.find(L"\\\"done\\\":true") != std::wstring::npos || ++polls > seconds * 4) { Say(L"RESULTS " + s); Finish(); return S_OK; }
        After(250, [](HWND, UINT, UINT_PTR id, DWORD) { KillTimer(nullptr, id); Poll(); });
        return S_OK; }));
}
void Load() {
    EventRegistrationToken token{};
    auto completed = Callback<ICoreWebView2NavigationCompletedEventHandler, ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*>(
        [](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* a) -> HRESULT {
            BOOL ok = FALSE; a->get_IsSuccess(&ok); Say(ok ? L"LOADED" : L"LOAD FAILED");
            if (!ok) { Finish(); return S_OK; }
            Poll(); return S_OK; });
    view->add_NavigationCompleted(completed, &token); completed->Release();
    view->Navigate(url.c_str());
}
void OnView() {
    Call(L"WebAuthn.enable", L"{\"enableUI\":false}", [](const std::wstring&) {
        Call(L"WebAuthn.addVirtualAuthenticator",
             L"{\"options\":{\"protocol\":\"ctap2\",\"ctap2Version\":\"ctap2_1\",\"transport\":\"internal\",\"hasResidentKey\":true,"
             L"\"hasUserVerification\":true,\"isUserVerified\":true,\"automaticPresenceSimulation\":true}}",
             [](const std::wstring& r) {
                 if (r.find(L"authenticatorId") == std::wstring::npos) { Say(L"VIRTUAL FAILED no authenticator"); Finish(); return; }
                 if (script == L"none") { Load(); return; }
                 auto added = Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler, HRESULT, LPCWSTR>([](HRESULT hr, LPCWSTR) -> HRESULT {
                     if (FAILED(hr)) { Say(L"SCRIPT FAILED"); Finish(); return S_OK; }
                     Say(L"SCRIPT ADDED"); Load(); return S_OK; });
                 if (FAILED(view->AddScriptToExecuteOnDocumentCreated(NativeChrome::Passkey::NoAutofillScript, added))) { Say(L"SCRIPT FAILED"); Finish(); }
                 added->Release();
             });
    });
}
LRESULT CALLBACK WindowProc(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcW(h, m, w, l); }
} // namespace

int wmain(int argc, wchar_t** argv) {
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::wstring k = argv[i], v = argv[i + 1];
        if (k == L"--url") url = v; else if (k == L"--udf") udf = v; else if (k == L"--script") script = v; else if (k == L"--seconds") seconds = _wtoi(v.c_str());
    }
    if (url.empty() || udf.empty() || (script != L"none" && script != L"browser")) { Say(L"usage: --url U --udf DIR --script none|browser"); return 2; }
    // WebView2 158 refuses a controller in a process that is not DPI-aware (0x8007139F): as tests/frame-workers.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    WNDCLASSW wc{}; wc.lpfnWndProc = WindowProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"PasskeyAutofillHost"; RegisterClassW(&wc);
    // Never shown: the page renders, nothing appears on screen and the focus is never taken.
    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"passkey autofill", WS_POPUP, -32000, -32000, 1024, 768, nullptr, nullptr, wc.hInstance, nullptr);
    HMODULE loader = LoadLibraryW(L"WebView2Loader.dll");
    using CreateFn = HRESULT(STDAPICALLTYPE*)(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions*, ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*);
    auto create = loader ? reinterpret_cast<CreateFn>(reinterpret_cast<void*>(GetProcAddress(loader, "CreateCoreWebView2EnvironmentWithOptions"))) : nullptr;
    if (!create) { Say(L"WebView2Loader.dll missing"); return 2; }
    auto created = Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, HRESULT, ICoreWebView2Environment*>([hwnd](HRESULT hr, ICoreWebView2Environment* env) -> HRESULT {
        if (FAILED(hr) || !env) { Say(L"ENGINE FAILED"); Finish(); return S_OK; }
        auto made = Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT, ICoreWebView2Controller*>([](HRESULT hr2, ICoreWebView2Controller* c) -> HRESULT {
            if (FAILED(hr2) || !c) { Say(L"ENGINE FAILED"); Finish(); return S_OK; }
            controller = c; c->AddRef(); RECT r{0, 0, 1024, 768}; c->put_Bounds(r); c->put_IsVisible(TRUE);
            if (FAILED(c->get_CoreWebView2(&view)) || !view) { Say(L"ENGINE FAILED"); Finish(); return S_OK; }
            OnView(); return S_OK; });
        env->CreateCoreWebView2Controller(hwnd, made); made->Release(); return S_OK; });
    const HRESULT hr = create(nullptr, udf.c_str(), nullptr, created); created->Release();
    if (FAILED(hr)) { Say(L"ENGINE FAILED"); return 2; }
    After((UINT)(seconds + 30) * 1000, [](HWND, UINT, UINT_PTR, DWORD) { Say(L"RESULTS {}"); Finish(); });
    MSG msg; while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    if (view) view->Release();
    if (controller) { controller->Close(); controller->Release(); }
    return 0;
}
