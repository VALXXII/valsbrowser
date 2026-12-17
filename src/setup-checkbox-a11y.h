#pragma once
// The setup's three option boxes (« Créer un raccourci sur le Bureau », « Ouvrir Browser une fois installé »,
// « Supprimer aussi mes données de navigation ») are owner-drawn BUTTONs: without help, a screen reader says
// « bouton » with no checked state. Documented Dynamic Annotation (IAccPropServices) gives each one the
// check box role and a live state (checked or not, plus the button's own focus, visibility and enabled
// state), without changing the drawing. UI Automation reads it through its MSAA proxy (check box control
// type, Toggle pattern). A toggle raises EVENT_OBJECT_STATECHANGE so the new state is spoken.
//
// The GUIDs (oleacc.h) are defined here so no extra import library is needed (as src/inline-rename.h).
#include <windows.h>
#include <ole2.h>
#include <oleacc.h>

namespace SetupCheckboxA11y {

inline const CLSID& ServicesClsid() { static const CLSID v{0xb5f8350b, 0x0548, 0x48b1, {0xa6, 0xee, 0x88, 0xbd, 0x00, 0xb4, 0xa5, 0xe7}}; return v; }
inline const IID& ServicesIid() { static const IID v{0x6e26e776, 0x04f0, 0x495d, {0x80, 0xe4, 0x33, 0x30, 0x35, 0x2e, 0x31, 0x69}}; return v; }
inline const IID& ServerIid() { static const IID v{0x76c0dbbb, 0x15e0, 0x4e7b, {0xb6, 0x1b, 0x20, 0xee, 0xea, 0x20, 0x01, 0xe0}}; return v; }
inline const GUID& RoleProp() { static const GUID v{0xcb905ff2, 0x7bd1, 0x4c05, {0xb3, 0xc8, 0xe6, 0xc2, 0x41, 0x36, 0x4d, 0x70}}; return v; }
inline const GUID& StateProp() { static const GUID v{0xa8d4d5b0, 0x0a21, 0x42d0, {0xa5, 0xc0, 0x51, 0x4e, 0x98, 0x4f, 0x45, 0x7b}}; return v; }

// MSAA state of one box, read when a client asks (never a stale copy).
inline long State(HWND box, bool checked) {
    long s = STATE_SYSTEM_FOCUSABLE;
    if (checked) s |= STATE_SYSTEM_CHECKED;
    if (GetFocus() == box) s |= STATE_SYSTEM_FOCUSED;
    if (!IsWindowVisible(box)) s |= STATE_SYSTEM_INVISIBLE;
    if (!IsWindowEnabled(box)) s |= STATE_SYSTEM_UNAVAILABLE;
    return s;
}

// One server per box: answers role and state from the box's own flag.
class Server final : public IAccPropServer {
public:
    Server(HWND box, const bool* checked) : box_(box), checked_(checked) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (!out) return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, ServerIid())) { *out = static_cast<IAccPropServer*>(this); AddRef(); return S_OK; }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs_); }
    ULONG STDMETHODCALLTYPE Release() override { const LONG n = InterlockedDecrement(&refs_); if (!n) delete this; return ULONG(n); }
    HRESULT STDMETHODCALLTYPE GetPropValue(const BYTE*, DWORD, MSAAPROPID prop, VARIANT* value, BOOL* has) override {
        if (!value || !has) return E_POINTER;
        value->vt = VT_EMPTY;  // VariantInit without oleaut32 (not linked into the setup)
        *has = FALSE;
        if (IsEqualGUID(prop, RoleProp())) { value->vt = VT_I4; value->lVal = ROLE_SYSTEM_CHECKBUTTON; *has = TRUE; }
        else if (IsEqualGUID(prop, StateProp())) { value->vt = VT_I4; value->lVal = State(box_, checked_ && *checked_); *has = TRUE; }
        return S_OK;
    }
private:
    ~Server() = default;
    LONG refs_ = 1;
    HWND box_;
    const bool* checked_;
};

// Call once per box after it is created (COM initialised on this thread). `checked` must outlive the window.
inline void Annotate(HWND box, const bool* checked) {
    if (!box) return;
    IAccPropServices* services = nullptr;
    if (FAILED(CoCreateInstance(ServicesClsid(), nullptr, CLSCTX_INPROC_SERVER, ServicesIid(), reinterpret_cast<void**>(&services))) || !services) return;
    MSAAPROPID props[] = {RoleProp(), StateProp()};
    Server* server = new Server(box, checked);
    services->SetHwndPropServer(box, DWORD(OBJID_CLIENT), CHILDID_SELF, props, 2, server, ANNO_THIS);
    server->Release();  // the services keep their own reference while the window lives
    services->Release();
}

// The flag changed: screen readers read the new state.
inline void Toggled(HWND box) { if (box) NotifyWinEvent(EVENT_OBJECT_STATECHANGE, box, OBJID_CLIENT, CHILDID_SELF); }

// WM_DESTROY of the box's parent: the annotation is dropped with the window (Microsoft's guidance).
inline void Clear(HWND box) {
    if (!box) return;
    IAccPropServices* services = nullptr;
    if (FAILED(CoCreateInstance(ServicesClsid(), nullptr, CLSCTX_INPROC_SERVER, ServicesIid(), reinterpret_cast<void**>(&services))) || !services) return;
    MSAAPROPID props[] = {RoleProp(), StateProp()};
    services->ClearHwndProps(box, DWORD(OBJID_CLIENT), CHILDID_SELF, props, 2);
    services->Release();
}

}  // namespace SetupCheckboxA11y
