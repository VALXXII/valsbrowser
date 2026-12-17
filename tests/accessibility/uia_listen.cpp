// A screen-reader stand-in for real-window runs (tests/e2e/screen_reader_e2e.ps1): a UI Automation client that hears
// what Narrator would hear, without speaking. It logs, one line each, every notification event, live-region change,
// system alert and focus change on the whole desktop, with the process that raised it, and the UI Automation tree of
// our own popups (update card, list under a field, validation bubble) each time it changes.
//
//   uia_listen.exe <log file> <stop file>        runs until <stop file> exists (at most 10 minutes)
//
// Read only: it never clicks, types, focuses or moves anything. Log lines are UTF-8, tab separated:
//   <ms> NOTE <pid> <process> <kind> <processing> <activity id> <text>
//   <ms> LIVE|ALERT <pid> <process> <name>
//   <ms> FOCUS <pid> <process> <control type> <name> | <help> | <full description>
//   <ms> TREE <class> <depth> <control type> <name> | <help> | <automation id> | <focusable>
//   <ms> TOUCH LisiereBrowser <n> elements      (the browser's tree read, as a screen reader does)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ole2.h>
#include <uiautomationclient.h>
#include <atomic>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>

static const CLSID ClsidUIAutomation8 = {0xe22ad333, 0xb25f, 0x460c, {0x83, 0xd0, 0x05, 0x81, 0x10, 0x73, 0x95, 0xc9}};
static const CLSID ClsidUIAutomation = {0xff48dba4, 0x60ef, 0x4201, {0xaa, 0x87, 0x54, 0x10, 0x3e, 0xef, 0x59, 0x4e}};
static IUIAutomation* uia = nullptr;
static FILE* out = nullptr;
static std::mutex outLock;
static ULONGLONG start = 0;

static std::string Utf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0'); WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
// A text read from an element or an event: on one line, its tabs never mistaken for the log's field separators.
static std::wstring Clean(std::wstring s) { for (auto& c : s) if (c == L'\t' || c == L'\r' || c == L'\n') c = L' '; return s; }
static void Line(const std::wstring& text) {
    std::lock_guard<std::mutex> g(outLock);
    std::fprintf(out, "%llu\t%s\n", static_cast<unsigned long long>(GetTickCount64() - start), Utf8(text).c_str()); std::fflush(out);
}
static std::wstring Take(BSTR b) { std::wstring s = b ? b : L""; SysFreeString(b); return Clean(s); }
static std::wstring Process(int pid) {
    static std::map<int, std::wstring> known; static std::mutex m; std::lock_guard<std::mutex> g(m);
    auto it = known.find(pid); if (it != known.end()) return it->second;
    std::wstring name = L"?";
    if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid))) {
        wchar_t path[MAX_PATH]; DWORD n = MAX_PATH; if (QueryFullProcessImageNameW(h, 0, path, &n)) { name = path; name = name.substr(name.find_last_of(L'\\') + 1); }
        CloseHandle(h);
    }
    return known[pid] = name;
}
static std::wstring Who(IUIAutomationElement* e) { int pid = 0; if (e) e->get_CurrentProcessId(&pid); return std::to_wstring(pid) + L"\t" + Process(pid); }
static std::wstring Name(IUIAutomationElement* e) { BSTR b = nullptr; if (!e || FAILED(e->get_CurrentName(&b))) return L""; return Take(b); }
static std::wstring Help(IUIAutomationElement* e) { BSTR b = nullptr; if (!e || FAILED(e->get_CurrentHelpText(&b))) return L""; return Take(b); }
static std::wstring Id(IUIAutomationElement* e) { BSTR b = nullptr; if (!e || FAILED(e->get_CurrentAutomationId(&b))) return L""; return Take(b); }
static std::wstring Full(IUIAutomationElement* e) {
    VARIANT v; VariantInit(&v); std::wstring s;
    if (e && SUCCEEDED(e->GetCurrentPropertyValue(30159 /* UIA_FullDescriptionPropertyId */, &v)) && v.vt == VT_BSTR && v.bstrVal) s = v.bstrVal;
    VariantClear(&v); return Clean(s);
}
static std::wstring Type(IUIAutomationElement* e) {
    CONTROLTYPEID t = 0; if (e) e->get_CurrentControlType(&t);
    switch (t) {
        case UIA_ButtonControlTypeId: return L"Button"; case UIA_GroupControlTypeId: return L"Group"; case UIA_ListControlTypeId: return L"List";
        case UIA_ListItemControlTypeId: return L"ListItem"; case UIA_TextControlTypeId: return L"Text"; case UIA_EditControlTypeId: return L"Edit";
        case UIA_PaneControlTypeId: return L"Pane"; case UIA_WindowControlTypeId: return L"Window"; case UIA_DocumentControlTypeId: return L"Document";
        case UIA_ToolTipControlTypeId: return L"ToolTip"; default: return std::to_wstring(t);
    }
}

template <class I> struct Handler : I {
    std::atomic<long> refs{1};
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { return --refs; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** p) override {
        if (iid == __uuidof(IUnknown) || iid == __uuidof(I)) { *p = static_cast<I*>(this); AddRef(); return S_OK; }
        *p = nullptr; return E_NOINTERFACE;
    }
};
struct Notes final : Handler<IUIAutomationNotificationEventHandler> {
    HRESULT STDMETHODCALLTYPE HandleNotificationEvent(IUIAutomationElement* e, NotificationKind k, NotificationProcessing p, BSTR text, BSTR activity) override {
        Line(L"NOTE\t" + Who(e) + L"\t" + std::to_wstring(static_cast<int>(k)) + L"\t" + std::to_wstring(static_cast<int>(p)) + L"\t" + Clean(activity ? activity : L"") + L"\t" + Clean(text ? text : L""));
        return S_OK;
    }
};
struct Events final : Handler<IUIAutomationEventHandler> {
    HRESULT STDMETHODCALLTYPE HandleAutomationEvent(IUIAutomationElement* e, EVENTID id) override {
        Line(std::wstring(id == UIA_SystemAlertEventId ? L"ALERT\t" : L"LIVE\t") + Who(e) + L"\t" + Name(e) + L" | " + Help(e) + L" | " + Full(e));
        return S_OK;
    }
};
struct Focus final : Handler<IUIAutomationFocusChangedEventHandler> {
    HRESULT STDMETHODCALLTYPE HandleFocusChangedEvent(IUIAutomationElement* e) override {
        Line(L"FOCUS\t" + Who(e) + L"\t" + Type(e) + L"\t" + Name(e) + L" | " + Help(e) + L" | " + Full(e));
        return S_OK;
    }
};

// The tree of one of our popups, as text (one line per element).
static void Dump(IUIAutomationTreeWalker* walker, IUIAutomationElement* e, int depth, const std::wstring& cls, std::wstring& text) {
    BOOL focusable = FALSE; e->get_CurrentIsKeyboardFocusable(&focusable);
    text += L"TREE\t" + cls + L"\t" + std::to_wstring(depth) + L"\t" + Type(e) + L"\t" + Name(e) + L" | " + Help(e) + L" | " + Id(e) + L" | " + (focusable ? L"focusable" : L"-") + L"\n";
    IUIAutomationElement* child = nullptr; walker->GetFirstChildElement(e, &child);
    while (child && depth < 4) {
        Dump(walker, child, depth + 1, cls, text);
        IUIAutomationElement* next = nullptr; walker->GetNextSiblingElement(child, &next); child->Release(); child = next;
    }
    if (child) child->Release();
}
static BOOL CALLBACK Ours(HWND h, LPARAM l) {
    wchar_t cls[64]{}; GetClassNameW(h, cls, 64);
    const std::wstring c = cls;
    if (IsWindowVisible(h) && (c == L"BrowserUpdateToast" || c == L"BrowserFieldList" || c == L"BrowserValidationBubble"))
        reinterpret_cast<std::map<std::wstring, HWND>*>(l)->emplace(c + L"#" + std::to_wstring(reinterpret_cast<UINT_PTR>(h)), h);
    return TRUE;
}

// A screen reader reads the browser window's tree; Chromium (the page) turns its accessibility on only when a client asks.
// So every 2 s: the whole tree of the browser's visible windows, read once (logged when its size changes).
static BOOL CALLBACK Browsers(HWND h, LPARAM l) {
    wchar_t cls[64]{}; GetClassNameW(h, cls, 64);
    if (IsWindowVisible(h) && std::wstring(cls) == L"LisiereBrowser") reinterpret_cast<std::map<std::wstring, HWND>*>(l)->emplace(std::to_wstring(reinterpret_cast<UINT_PTR>(h)), h);
    return TRUE;
}
static void Touch(std::map<std::wstring, int>& sizes) {
    std::map<std::wstring, HWND> windows; EnumWindows(Browsers, reinterpret_cast<LPARAM>(&windows));
    IUIAutomationCondition* all = nullptr; uia->CreateTrueCondition(&all); if (!all) return;
    for (const auto& [key, h] : windows) {
        IUIAutomationElement* e = nullptr; IUIAutomationElementArray* found = nullptr; int n = 0;
        if (SUCCEEDED(uia->ElementFromHandle(h, &e)) && e) { if (SUCCEEDED(e->FindAll(TreeScope_Descendants, all, &found)) && found) { found->get_Length(&n); found->Release(); } e->Release(); }
        if (sizes[key] != n) { sizes[key] = n; Line(L"TOUCH\tLisiereBrowser\t" + std::to_wstring(n) + L" elements"); }
    }
    all->Release();
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: uia_listen <log file> <stop file>\n"); return 2; }
    out = _wfopen(argv[1], L"wb"); if (!out) return 3;
    start = GetTickCount64();
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(CoCreateInstance(ClsidUIAutomation8, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IUIAutomation), reinterpret_cast<void**>(&uia))) &&
        FAILED(CoCreateInstance(ClsidUIAutomation, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IUIAutomation), reinterpret_cast<void**>(&uia)))) { Line(L"ERROR no UI Automation client"); return 4; }
    IUIAutomationElement* root = nullptr; uia->GetRootElement(&root);
    IUIAutomation5* uia5 = nullptr; Notes notes; Events events; Focus focus;
    if (SUCCEEDED(uia->QueryInterface(__uuidof(IUIAutomation5), reinterpret_cast<void**>(&uia5))) && uia5)
        Line(SUCCEEDED(uia5->AddNotificationEventHandler(root, TreeScope_Subtree, nullptr, &notes)) ? L"READY notifications" : L"ERROR notification handler refused");
    else Line(L"ERROR IUIAutomation5 unavailable: notifications cannot be heard");
    uia->AddAutomationEventHandler(UIA_LiveRegionChangedEventId, root, TreeScope_Subtree, nullptr, &events);
    uia->AddAutomationEventHandler(UIA_SystemAlertEventId, root, TreeScope_Subtree, nullptr, &events);
    uia->AddFocusChangedEventHandler(nullptr, &focus);
    Line(L"READY listening");
    IUIAutomationTreeWalker* walker = nullptr; uia->get_ControlViewWalker(&walker);
    std::map<std::wstring, std::wstring> last; std::map<std::wstring, int> sizes; int tick = 0;
    while (GetFileAttributesW(argv[2]) == INVALID_FILE_ATTRIBUTES && GetTickCount64() - start < 600000) {
        std::map<std::wstring, HWND> windows; EnumWindows(Ours, reinterpret_cast<LPARAM>(&windows));
        for (auto it = last.begin(); it != last.end();) { if (!windows.count(it->first)) { Line(L"GONE\t" + it->first); it = last.erase(it); } else ++it; }
        for (const auto& [key, h] : windows) {
            IUIAutomationElement* e = nullptr; std::wstring text;
            if (walker && SUCCEEDED(uia->ElementFromHandle(h, &e)) && e) { Dump(walker, e, 0, key.substr(0, key.find(L'#')), text); e->Release(); }
            if (last[key] != text) { last[key] = text; std::lock_guard<std::mutex> g(outLock); std::fprintf(out, "%llu\t%s", static_cast<unsigned long long>(GetTickCount64() - start), Utf8(text).c_str()); std::fflush(out); }
        }
        if (tick++ % 13 == 0) Touch(sizes);
        Sleep(150);
    }
    Line(L"STOP");
    if (uia5) { uia5->RemoveAllEventHandlers(); uia5->Release(); } else uia->RemoveAllEventHandlers();
    if (walker) walker->Release(); if (root) root->Release(); uia->Release();
    std::fclose(out); return 0;
}
