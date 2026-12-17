#pragma once
#include "i18n.h"
// « Le profil n’a pas pu être rétabli · Réessayer » (Designer 17/12): a failed undo for a passing cause keeps its tomb
// and hold while this notice is offered. Only its ✕ (or Échap, or its window going) gives up. A notice that takes its
// place parks it: it waits, never shown over a visible notice, and comes back once the screen is free (after the last
// of several), quietly (Spec::silent: said once, when the undo failed). The owner polls Tick() while it is parked.
#include <windows.h>
#include <functional>
#include "context-toast.h"
namespace ProfileUndoRetry {
// `Host`: one toast (ContextToast::Toast) or the window's stack (ToastStack::Stack): Show, Replacing, Window.
template <class Host = NativeChrome::ContextToast::Toast>
class Basic {
public:
    Host* toast = nullptr;
    std::function<RECT()> page;
    std::function<void()> retry, release, parked;   // « Réessayer » / given up / parked (the owner starts its poll)
    // Offers the notice (announced: a new failure). Its ✕ is named for what it does.
    void Offer(NativeChrome::ContextToast::Spec spec) {
        spec_ = std::move(spec); spec_.closeName = TR(profile_undo_close); active_ = true; parked_ = false; Put(false);
    }
    // While parked: true as long as it keeps waiting; false once it is back (or no longer offered).
    bool Tick() {
        if (!active_ || !parked_) return false;
        if (toast && toast->Window() && IsWindowVisible(toast->Window())) return true;   // another notice (or its exit) is up
        parked_ = false; ++returns_; Put(true); return false;
    }
    void Clear() { active_ = parked_ = false; ++gen_; }   // ended by its owner (window closing, undo done elsewhere)
    bool Active() const { return active_; }
    bool Parked() const { return active_ && parked_; }
    int Returns() const { return returns_; }
private:
    NativeChrome::ContextToast::Spec spec_; bool active_ = false, parked_ = false; unsigned gen_ = 0; int returns_ = 0;
    void Put(bool quiet) {
        if (!toast) return;
        auto s = spec_; s.silent = quiet; const unsigned gen = ++gen_;
        toast->Show(s, page ? page() : RECT{}, [this, gen](bool acted) {
            if (gen != gen_ || !active_) return;
            if (acted) { active_ = false; if (retry) retry(); }
            else if (toast->Replacing()) { parked_ = true; if (parked) parked(); }
            else { active_ = false; if (release) release(); }
        });
    }
};
using Notice = Basic<>;
} // namespace ProfileUndoRetry
