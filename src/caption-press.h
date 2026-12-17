#pragma once
// Our « Agrandir » button (HTMAXBUTTON, drawn by the chrome so Windows 11 shows its Snap Layouts on it) acts on the
// RELEASE over it, like Windows' own caption buttons (QA Fenêtres 13): a press, a slide off the button and a release
// elsewhere changes nothing. The window procedure never lets DefWindowProc track the press (it would draw a classic
// caption button), so it keeps this state itself: WM_NCLBUTTONDOWN on the button → Down(); WM_NCLBUTTONUP → Up(over the
// button); the pointer leaving the non-client area (WM_NCMOUSELEAVE: the release then goes to the page or the chrome,
// never to us) → Cancel().
namespace CaptionPress {
struct Press {
    bool held = false;
    void Down() { held = true; }
    // true: run the command (pressed on the button and released on it). Every release ends the press.
    bool Up(bool overButton) { const bool go = held && overButton; held = false; return go; }
    void Cancel() { held = false; }
};
}  // namespace CaptionPress
