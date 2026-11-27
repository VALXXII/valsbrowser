#pragma once
// Native update toast: one opaque, owned, non-activating Direct2D popup.
// Contract: build/coordination/update-toast-contract.md. UI thread only.
#include <windows.h>
#include <functional>
#include <memory>
#include <string>
#include "update-types.h"

namespace BrowserUpdate {
// « Plus tard » (Val, 2026-11-26, choice B): the host remembers, for this session only, the version that was put off;
// the card shows nothing for it while the engine keeps its offer (nothing saved, so it comes back at the next start).
// Any other view — a newer version, a download, the manual check's result once the host forgot it — passes through.
inline View CardView(const View& v, const std::wstring& laterVersion) {
    if (v.phase == Phase::Available && !laterVersion.empty() && v.version == laterVersion) return View{};
    return v;
}
struct ToastOptions {
    float edgeInset = 14;              // DIP from the page area's left edge (the side column's, SetSides) and the client's bottom (Paper)
    float topReserve = 81;             // DIP of chrome the card must never cover (121 with the bookmarks band)
    bool allowCompositorClock = true;  // false = DWM vblank timing (fixtures only)
    int forceReducedMotion = -1;       // -1 follow Windows "Show animations"; 0/1 override
};
class Toast {
public:
    using ActionHandler = std::function<void(Action)>;
    using Options = ToastOptions;
    Toast();
    ~Toast();
    Toast(const Toast&) = delete;
    Toast& operator=(const Toast&) = delete;

    bool Init(HWND owner, const std::wstring& assetRoot, ActionHandler onAction, Options options = {});
    void SetView(const View& view);
    void Layout();
    void SetOwnerVisible(bool visible);
    // Re-read the reduced-motion preference (Windows' switch or the app's own setting).
    void SyncReducedMotion();
    // DIP of the owner's client its sides cover (ToastModel::PageSides): on the left the side column (docked, open over
    // the page, brought back in Focus as it slides) or a drawer docked against it; on the right a drawer, the chat card.
    // The card sits in what is left (the page area), 14 DIP from its left edge. Default 0 / 0.
    void SetSides(float left, float right);
    void SetReservedRight(float dip);   // SetSides(the current left, dip)
    // DIP of chrome above the page (the bookmarks band grows it from 81 to 121).
    void SetTopReserve(float dip);
    bool Focus();
    void SetFocusReleaseHandler(std::function<void()> handler);
    // The window's profile ink changed (NativeChrome::Design::Accent::Ink): the background follows on the next frame.
    void AccentChanged();
    void Close();
    HWND Window() const;
    bool Shown() const;
    bool Fits() const;

    struct Impl;  // defined in update-toast.cpp (tests include the .cpp for white-box checks)
private:
    std::unique_ptr<Impl> impl_;
};
} // namespace BrowserUpdate
