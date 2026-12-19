#pragma once
// Chat intégré — Mode Commentaire (design/chat-integration.md « Mode Commentaire », contract B 1.8 §19, Paper 18NS-0 …
// 18IJ-0). Included by src/chat-host.h after the panel and the turn: same engine, other layout.
//
//   switch    the band's two icons (Paper 1AYP-0): Commentaire (a bubble on the element clicked) | Panneau (the chat at
//             the right, as before). Remembered for all sites (projects.json « layout »).
//   bubble    a native popup window owned by the browser window that hosts THE chat WebView (moved there with
//             put_ParentWindow; the panel gets it back the same way): 320 CSS px wide (R20, the user: Paper said 305), as high as the page says
//             (`bubble.size`, at most min(520, the free space)), in the free space next to the element (right, left,
//             below, above — src/chat-bubble.h), never out of the page area; it follows the element (the page posts
//             `anchor` when the element moves). Échap (`close`) or a click elsewhere closes it; the agent goes on.
//   one conversation per element   the conversation's header keeps the element (selector, label, page, source). Every
//             element of the page that has one carries a frame + the mark (Paper 18IJ-0), during and after the work; a
//             click on it opens its bubble again. Found again after a reload by its selector.
//   gone      an element that is no longer in the page: its conversation is found in the chat's history, in Panneau
//             (lot R, decision B: no entry of its own in Commentaire).
//   one turn at a time   while the agent works on element A, the bubble of element B can be opened and written in: the
//             message waits in the queue (« Commencera après le travail en cours sur A ») and starts by itself when A's
//             turn ends. The conversation shown (B, « aside ») is then not the engine's (A): A's thread messages are not
//             sent to the panel (Send() filters them, chat-host.h); a permission A asks for is said by a strip.
namespace Chat {

bool CommentLayout() { LoadProjects(); return projects.layout == "comment"; }
float Dpi() { return GetDpiForWindow(window) / 96.f; }
inline constexpr double BubblePageWaitMs = 10000;   // C1: the longest a bubble waits for its page still being created before it shows anyway
inline constexpr int BubbleWidthCss = 320,   /* R20: the user's decision (Paper: 305) */ BubbleMaxHeightCss = 520, BubbleStartHeightCss = 104, BubbleGapCss = 12, BubbleLeadCss = 4, BubbleMarginCss = 8, BubbleMinRoomCss = 120;   // Paper: 12 px from the element (8 from its selection frame), 4 px above it; #130 C: 8 px from the page area's edges (height at most page area − 16)

struct BubbleState {
    HWND hwnd = nullptr; bool open = false; std::string conv;      // the conversation it shows
    std::string selector, label;                                     // the element it follows ("" + current: the element selected now)
    RECT element{}; bool known = false;                              // the element on screen (px), once the page said where
    int w = 0, h = 0; ChatBubble::Side side = ChatBubble::Side::Right;
    double closedAt = -1e9;                                          // NowMs() of the last close (a click that closed it is not a new comment)
    double openedAt = -1e9;                                          // NowMs() of the last opening: the click that opened it gives the page the focus back first
    bool modal = false;                                              // a Windows dialog of ours is up: its deactivation does not close the bubble
    ChatBubble::Edges over, inset;                                   // R3: what the page asks around its surface / where the surface is in the window (CSS px)
    RECT win{}; RECT region{};                                       // R19: the window as placed, its region (window px): changed only when needed
    bool waitingAck = false;                                         // R18: placed and sized, shown once the page acknowledged the opening layout
    bool away = false;                                               // open while another application is in front: it stays where it is (BubbleHidesBehindOthers: hidden), without the keyboard
    ChatBubble::Point click;                                         // R44: where the click was (screen px): the corner of a big element nearest to it
    bool fromBottom = false; ChatBubble::Rect surface;               // R44: the edge that stays; where the surface is (screen px)
    RECT anchorArea{};                                               // M15: the page area the anchor was chosen in
    bool hadKeyboard = false;                                        // M4 (a): the bubble had the keyboard when another application came in front
    int roomAreaH = 0;                                               // M15: the page area's height the offered room was measured with
    bool frameKept = false; ChatBubble::Rect frameRel;              // E4: the window of this opening, relative to the surface's fixed corner
    bool opening = false;                                            // lot 1b: OpenBubble is placing it — its opening layout follows, no layout {open: false} before it
    bool holdForMeasure = false;                                     // H2 6e60162: the click's rectangle was measured in another viewport — shown at the page's first measure
    bool lost = false;                                               // C3: its element is not found while its conversation works: kept at its last place
    bool measured = false;                                           // R44: the page measured the element since this opening (the click's rectangle was only a first guess)
    bool warm = false;                                               // R18: the WebView is in the window, rendering, the window shown with an empty region
    bool followCurrent = false;                                      // the deferred work of the opening (FinishOpening)
    ChatBubble::Anchor anchor;                                       // R29: frozen once placed (offset from the element, fixed edge)
    int roomCss = 0;                                                 // R38: the height offered to the page (room below / above its fixed edge)
    bool resized = false; int baseHCss = 0;                          // R40: a size the user chose with the handle (diff open) / the height before it
    ChatBubble::ResizeMax resizeMax;                                 // R40: sent with every layout
    bool endAsked = false;                                           // R29: the document's end asked once per opening
    int sizeW = -1, sizeH = -1;                                      // the last bubble.size (a repeat gets no answer: contract §20)
    struct Glide { bool on = false; double t0 = 0; int dx = 0, dy = 0; } glide;   // lot 4 (#130 C rules 5, 11): a slide to a new place (<= 120 ms): the offset it started with
    // A change of side while shown (Designer, 15 Dec 2026): held at its old side while its page fades out, then placed (SwapLand)
    struct Swap { bool out = false, landing = false, fromRight = false, fromBottom = false; ChatBubble::Side from = ChatBubble::Side::Right; ChatBubble::Rect held; } swap;
    bool fromRightNow = false;                                       // the fixed corner of the place shown (with fromBottom)
    bool held = false;                                               // lot 4 (#130 C rule 5): kept whole by an edge of the page area while its element scrolls (logged when it starts / ends)
    std::string roomSent;                                            // E4 (lot 4): the room for its menus last told to the page (`layout.room`)
} bubble;
// Another application in front: the bubble stays on screen (decision A of 24 Nov 2026, see BubbleAway). true = the
// behaviour of 21 Nov 2026 (9bb61780: hidden, shown again with the browser), kept to compare.
inline constexpr bool BubbleHidesBehindOthers = false;
bool BubbleHidden() { return BubbleHidesBehindOthers && bubble.away; }
std::map<std::string, Element> anchorElements;   // conversation id -> its element (image, source): joins every message of its bubble
std::map<std::string, Convo> parked;             // conversations with a message waiting, neither the engine's nor shown
std::vector<ChatStore::Header> anchored;         // this site's conversations that belong to an element (index + memory)
std::set<std::string> onPage;                    // the ones whose element is in the page now
bool anchoredLoading = false;

bool BubbleOpen() { return bubble.open; }
bool BubbleWarm() { return bubble.warm; }
std::string BubbleSelector() { return bubble.selector; }
void ForgetPage() { onPage.clear(); }
void SyncMarks();
void FollowBubbleElement(bool current);
// Sauts #14: a « follow » that rides with the next marks (one call of the page script, QueryMarksFollow): set by a close
// (« follow null ») and by an opening (FinishOpening), sent by SyncMarks; anything that stops SyncMarks sends it alone.
struct CarriedFollow { bool on = false, batching = false; std::wstring arg; std::function<void(bool)> done; } carried;
void SendCarriedFollow() {
    if (!carried.on) return;
    carried.on = false; auto done = std::move(carried.done); carried.done = nullptr;
    if (auto t = ChatTab()) Query(t, L"follow", carried.arg, [done](const std::string& r) { if (done) done(r == "true"); });
}
// The page's script is (again) in the page — after a reload (the agent's edit reloads the page) its state is new: the
// marks, and the open bubble's element (D1: its frame + labels, no hover frame), are given to it again.
void WarmBubble(); void CoolBubble();
const ChatStore::Header* AnchoredOf(const std::string& id);
void ScriptReady() {   // at the first injection AND after every reload (annotation-mode.h: both paths call it)
    if (!annWhereIds.empty()) AnnWhere(annWhereIds, false);   // Designer 17 Dec: the finished-annotations rows follow the page
    const auto r = ChatBubble::OnScriptIn(CommentLayout(), bubble.open);
    if (r.marks && !bubble.open) WarmBubble();   // R18: the bubble ready before the first click
    if (r.marks) SyncMarks();
    if (bubble.open) if (auto t = ChatTab()) {   // F8 (review R): another page of the site now — the bubble's conversation belongs to its own page
        std::string page; if (const auto* h = AnchoredOf(bubble.conv)) page = h->anchorPage;
        else if (convo.data.head.id == bubble.conv) page = convo.data.head.anchorPage; else if (aside.on && aside.c.data.head.id == bubble.conv) page = aside.c.data.head.anchorPage;
        if (!page.empty() && page != ChatBubble::PageKey(U8(t->uri))) { Diag(L"another page is shown: the bubble of the previous one closes"); CloseBubble(false); return; }   // i18n-exempt: log detail
    }
    if (r.follow) { Diag(L"the page script came in again: the bubble's element is given back"); FollowBubbleElement(false); }
}
std::string ShownId() { return aside.on ? aside.c.data.head.id : convo.data.head.id; }
const ChatStore::Header* AnchoredOf(const std::string& id) { for (const auto& h : anchored) if (h.id == id) return &h; return nullptr; }
std::string ModeOrigin();
bool HasQueued(const std::string& id);
// R2: something left this conversation's bubble (a message sent or waiting, an annotation kept).
bool SentConvo(const Convo& c) {
    std::vector<std::string> types; for (const auto& i : c.data.items) if (const auto* t = i.Get("type"); t && t->IsString()) types.push_back(t->string);
    return ChatBubble::Sent(types, HasQueued(c.data.head.id));
}
// A conversation's header joins the list (or is updated) when it is saved — once something was sent from it (R2: a click
// on an element, then closing its bubble, leaves no frame + icon).
void NoteAnchored(const ChatStore::Header& h) {
    if (!h.Anchored() || !h.sent || h.origin != ModeOrigin()) return;   // Q 6: an element's conversation kept by key too
    if (h.id == convo.data.head.id && !SentConvo(convo)) return;
    for (auto& a : anchored) if (a.id == h.id) { a = h; return; }
    anchored.insert(anchored.begin(), h);
    SyncMarks();   // a new conversation of an element: its frame + icon now
}
void SyncMarks(); std::string MarkState(const std::string& id);
// Monkey 0.3.561 (F6, « the right conversation »): an element's conversation not saved yet — its first message waits in the
// queue behind another element's turn — lives only in memory (the engine's, the one shown aside, the parked ones). A click
// on its element looked only in the saved ones: a NEW conversation each time, the waiting message never in its bubble.
const ChatStore::Header* FindAnchored(const std::string& page, const std::string& sel, const std::string& key) {
    auto match = [&](const ChatStore::Header& h) { return h.origin == site.origin && h.anchorPage == page && (!sel.empty() ? h.anchorSelector == sel : (!key.empty() && h.anchorKey == key)); };
    for (const auto& h : anchored) if (match(h)) return &h;
    for (const Convo* mem : {&convo, aside.on ? &aside.c : nullptr}) if (mem && match(mem->data.head) && SentConvo(*mem)) return &mem->data.head;
    for (const auto& p : parked) if (match(p.second.data.head) && SentConvo(p.second)) return &p.second.data.head;
    return nullptr;
}
std::string ShownSelector(const std::string& id) {
    for (const auto& h : anchored) if (h.id == id) return h.anchorSelector;
    for (const Convo* mem : {&convo, aside.on ? &aside.c : nullptr}) if (mem && mem->data.head.id == id) return mem->data.head.anchorSelector;   // not saved yet (F6)
    if (const auto it = parked.find(id); it != parked.end()) return it->second.data.head.anchorSelector;
    return "";
}
std::string ModeOrigin() { auto t = Ann::ModeTab(); return t ? ChatLocal::SiteOf(U8(t->uri)).origin : std::string(); }
std::string anchoredOrigin;   // the site `anchored` was read for
void RefreshAnchored() {
    const std::string origin = ModeOrigin();
    if (anchoredLoading || origin.empty()) return;
    anchoredLoading = true; auto out = std::make_shared<std::vector<ChatStore::Header>>();
    Ann::Run([out] { *out = History().List(); },
             [out, origin] {
                 anchoredLoading = false; if (origin != ModeOrigin()) return;
                 anchoredOrigin = origin;
                 std::vector<ChatStore::Header> keep;
                 for (const auto& h : *out) if (h.origin == origin && h.Anchored() && h.sent) keep.push_back(h);   // R32: never one that sent nothing
                 for (const Convo* mem : {&convo, aside.on ? &aside.c : nullptr}) if (mem && mem->data.head.Anchored() && SentConvo(*mem)) { bool in = false; for (const auto& k : keep) in = in || k.id == mem->data.head.id; if (!in && !mem->data.head.id.empty()) keep.insert(keep.begin(), mem->data.head); }   // R2: only once sent
                 anchored = std::move(keep); SyncMarks();
             });
}

// ---------------------------------------------------------------- where things are on screen
RECT PageArea() { auto t = ChatTab(); if (!t) t = Active(); return Ann::PageScreen(t); }
RECT ToScreen(double x, double y, double w, double h, double vw) {
    const RECT p = PageArea(); const double k = vw > 0 ? double(p.right - p.left) / vw : 1;
    return {p.left + LONG(std::lround(x * k)), p.top + LONG(std::lround(y * k)), p.left + LONG(std::lround((x + w) * k)), p.top + LONG(std::lround((y + h) * k))};
}
int FreeHeightCss() { const RECT a = PageArea(); return std::max(120, int((a.bottom - a.top) / Dpi()) - 2 * BubbleMarginCss); }
const char* SideName(ChatBubble::Side s) { switch (s) { case ChatBubble::Side::Left: return "left"; case ChatBubble::Side::Below: return "below"; case ChatBubble::Side::Above: return "above"; case ChatBubble::Side::Inside: return "inside"; default: return "right"; } }

// Sauts #2 (Fix's audit, 15 Dec 2026): the page started its entrance when it got the opening layout, the surface was shown
// later (at the acknowledgement, at the page's first measure, at the safety delay) — half of it already played, or all of
// it. The page now holds its entrance until the host says the surface is shown (`bubble.shown`, announced by
// `hello.bubbleShown`). Sent wherever a hidden surface gets its region back.
void SendShown() { if (panelReady && bubble.open) Send("bubble.shown", SJ::Value::Obj()); }
// E4 (b): the room a menu has around the surface, inside the page area (CSS px: top, right, bottom, left)
std::array<int, 4> RoomForMenus() {
    const RECT pa = PageArea(); const float kk = Dpi(); auto css = [&](long v) { return std::max(0, int(v / kk)); };
    return {css(bubble.surface.top - pa.top), css(pa.right - bubble.surface.right), css(pa.bottom - bubble.surface.bottom), css(bubble.surface.left - pa.left)};
}
std::string RoomKey(const std::array<int, 4>& r) { return std::to_string(r[0]) + "," + std::to_string(r[1]) + "," + std::to_string(r[2]) + "," + std::to_string(r[3]); }
// contract B 1.8 §19.1: the page's layout, sent at every opening of the bubble, every switch, and new bounds (open false)
void SendLayout(bool openNow) {
    SJ::Value m = SJ::Value::Obj();
    if (ChatBubble::BubbleLayout(CommentLayout(), Shown(), bubble.open, bubble.warm)) {   // R34: one rule
        m.Set("mode", Str(std::string("bubble"))); m.Set("maxWidth", SJ::Value::Int(BubbleWidthCss)); m.Set("maxHeight", SJ::Value::Int(bubble.roomCss > 0 ? bubble.roomCss : std::min(BubbleMaxHeightCss, FreeHeightCss())));   // R38
        m.Set("side", Str(std::string(SideName(bubble.side)))); if (!bubble.label.empty()) m.Set("element", Str(bubble.label)); m.Set("open", SJ::Value::Bool(openNow));
        {   // F6 (P's contract): the element's stable key — the page keeps a bubble's draft per element until its first send
            std::string key = bubble.selector; if (key.empty()) if (const auto* h = AnchoredOf(bubble.conv)) key = h->anchorSelector.empty() ? h->anchorSource : h->anchorSelector;
            if (!key.empty()) m.Set("elementKey", Str(ClipUtf8(key, 1000)));
        }
        if (bubble.resizeMax.width > 0) {   // R40: the handle's bounds (the anchored corner stays where it is)
            SJ::Value mx = SJ::Value::Obj(); mx.Set("width", SJ::Value::Int(std::max(BubbleWidthCss, bubble.resizeMax.width))); mx.Set("height", SJ::Value::Int(bubble.resizeMax.height)); m.Set("resizeMax", std::move(mx));
            SJ::Value mn = SJ::Value::Obj(); mn.Set("width", SJ::Value::Int(BubbleWidthCss)); mn.Set("height", SJ::Value::Int(bubble.baseHCss > 0 ? bubble.baseHCss : bubble.sizeH)); m.Set("resizeMin", std::move(mn));
        }
        if (bubble.surface.W() > 0) {   // E4 (b): where a menu may really go out of the surface — the page area's edges, not only the window's
            const auto rc = RoomForMenus();
            SJ::Value r = SJ::Value::Obj(); r.Set("top", SJ::Value::Int(rc[0])); r.Set("right", SJ::Value::Int(rc[1]));
            r.Set("bottom", SJ::Value::Int(rc[2])); r.Set("left", SJ::Value::Int(rc[3])); m.Set("room", std::move(r));
            bubble.roomSent = RoomKey(rc);
        }
        {   SJ::Value in = SJ::Value::Obj(); in.Set("top", SJ::Value::Int(bubble.inset.top)); in.Set("right", SJ::Value::Int(bubble.inset.right)); in.Set("bottom", SJ::Value::Int(bubble.inset.bottom)); in.Set("left", SJ::Value::Int(bubble.inset.left));
            m.Set("inset", std::move(in)); }   // R3: where the surface sits in the window (0 at rest: Paper's bubble has no shadow)
        // sauts #3: the height (CSS px) this inset was placed for — the page draws a new height at once and, for a bubble
        // above its element, keeps the bottom where the host has it (inset top + this height)
        if (bubble.sizeH > 0) m.Set("height", SJ::Value::Int(bubble.resized ? bubble.sizeH : std::clamp(bubble.sizeH, 40, BubbleMaxHeightCss)));
    } else m.Set("mode", Str(std::string("panel")));
    Send("layout", std::move(m));
}
// R39 (Q: the page's scroll reached the host 85 ms late at worst): is the UI thread held up? While a bubble is open a
// small thread posts a beat every 10 ms; a beat handled more than 40 ms late is logged with the last thing the chat ran.
// O11: a diagnostic of the TEST mode only (UiWatchWanted) — the published browser starts no such thread.
// R18: the click's early opening (its « selecting »), and the opening time by phase
struct EarlyOpen { bool on = false; std::int64_t seq = -1; std::string conv; double at = 0; double clickLag = -1; } early;
struct UiWatch { std::atomic<HWND> to{nullptr}; std::atomic<bool> started{false}; double worst = 0, since = 0; } uiWatch;
const char* uiLast = "-";
// opening time: a part of the opening that holds the UI thread more than 8 ms is logged (by name)
struct UiSlow { const char* what; double t0; UiSlow(const char* w) : what(w), t0(Ann::NowMs()) { uiLast = w; }
    ~UiSlow() { const double d = Ann::NowMs() - t0; if (d > 8 && bubble.open) Diag(L"UI thread: " + W(std::string(what)) + L" took " + Ann::Ms(d) + L" ms"); } };   // i18n-exempt: log detail
// O11: only under BROWSER_ANNOTATIONS_TEST (the QA reads « UI thread held up »). BROWSER_CHAT_UI_WATCH=0 turns it off there
// too: the idle measure of what the published browser does (tests/chat/chat_qa_idle_bubble.py).
bool UiWatchWanted() { static const bool on = TestMode() && Ann::EnvVar(L"BROWSER_CHAT_UI_WATCH") != L"0"; return on; }
void UiWatchStart() {
    if (!UiWatchWanted() || uiWatch.started.exchange(true)) return;
    Diag(L"UI thread watch started (test mode only)");   // i18n-exempt: log detail
    std::thread([] {
        for (;;) {
            Sleep(10);
            const HWND h = uiWatch.to.load(); if (!h) { Sleep(40); continue; }
            FILETIME ft; GetSystemTimePreciseAsFileTime(&ft); ULARGE_INTEGER u{}; u.LowPart = ft.dwLowDateTime; u.HighPart = ft.dwHighDateTime;
            PostMessageW(h, WM_APP + 5, WPARAM(u.QuadPart & 0xFFFFFFFFFFFFull), 0);
        }
    }).detach();
}
void UiBeat(WPARAM sent) {
    FILETIME ft; GetSystemTimePreciseAsFileTime(&ft); ULARGE_INTEGER u{}; u.LowPart = ft.dwLowDateTime; u.HighPart = ft.dwHighDateTime;
    const double late = double((u.QuadPart & 0xFFFFFFFFFFFFull) - (unsigned long long)sent) / 10000.0;
    static double loggedAt = -1e9; const double now = Ann::NowMs();   // one line per hold-up (its late beats come together)
    if (late > 40 && late < 60000 && now - loggedAt > 100) loggedAt = now, Diag(L"UI thread held up " + Ann::Ms(late) + L" ms (last: " + W(std::string(uiLast)) + L")");   // i18n-exempt: log detail
}
void PlaceBubble(bool scrolling);
// E4 / #130 C rules 5 and 10 (lot 4): the scroll (or the reflow) settled, SettleMs after the element's last move. The full
// placement once — the height offered (below its element: the room there, rule 10; a side that no longer holds it), the
// handle's bounds — and the page told the room for its menus where the bubble is NOW (before: only at the next click, the
// bubble grew at that click and the Effort sub-menu was sized for the room of before the scroll). Nothing for an element
// out of the screen (rule 6: its bubble left with it, nothing to measure).
void SettleBubble() {
    if (!bubble.open || !bubble.hwnd || !bubble.known || !bubble.anchor.set || bubble.waitingAck || bubble.opening || bubble.lost) return;
    const RECT a = PageArea();
    if (!ChatBubble::OnScreen({bubble.element.left, bubble.element.top, bubble.element.right, bubble.element.bottom}, {a.left, a.top, a.right, a.bottom})) return;
    PlaceBubble(false);
    if (panelReady && bubble.surface.W() > 0 && RoomKey(RoomForMenus()) != bubble.roomSent) SendLayout(false);
}
// R29: near the end of the document (the page cannot scroll further), a bubble that would be cut moves up once.
void AskDocumentEnd() {
    bubble.endAsked = true; auto t = ChatTab(); if (!t) t = Active(); if (!t || !t->view.p) return;
    const std::string conv = bubble.conv;
    auto cb = Callback<ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR>([conv](HRESULT hr, LPCWSTR result) -> HRESULT {
        if (!bubble.open || bubble.conv != conv || FAILED(hr) || !result || wcscmp(result, L"true") != 0) return S_OK;
        const RECT a = PageArea(); const float k = Dpi(); const int margin = int(std::lround(BubbleMarginCss * k));
        const int h = bubble.h ? bubble.h : int(std::lround(BubbleStartHeightCss * k));
        const auto r = ChatBubble::Anchored(bubble.anchor, {bubble.element.left, bubble.element.top, bubble.element.right, bubble.element.bottom}, 1, h);
        const int shift = ChatBubble::BottomShift(r, {a.left, a.top, a.right, a.bottom}, margin, true);
        if (shift > 0) { bubble.anchor.dy -= shift; Diag(L"the bubble at the end of the document moves up once by " + std::to_wstring(shift) + L" px"); PlaceBubble(); }
        return S_OK; });
    if (FAILED(t->view->ExecuteScript(L"(function(){var s=document.scrollingElement||document.documentElement;return s.scrollHeight-innerHeight-scrollY<4})()", cb))) {}
    cb->Release();
}
// Decision (R44 at the opening): the height the bubble WILL have — its conversation's last height (saved with it), else 520
// when the conversation has content, else its current one (a new conversation: the composer)
int PlannedHeightPx(float k) {
    const auto& head = aside.on ? aside.c.data.head : convo.data.head;
    if (head.id == bubble.conv && head.bubbleHeight > 0) return int(std::lround(std::min(head.bubbleHeight, BubbleMaxHeightCss) * k));
    if (const auto* h = AnchoredOf(bubble.conv); h && h->bubbleHeight > 0) return int(std::lround(std::min(h->bubbleHeight, BubbleMaxHeightCss) * k));
    const Convo* mine = convo.data.head.id == bubble.conv ? &convo : (aside.on && aside.c.data.head.id == bubble.conv ? &aside.c : nullptr);
    if (!mine) { const auto it = parked.find(bubble.conv); if (it != parked.end()) mine = &it->second; }
    return mine && !mine->data.items.empty() ? int(std::lround(BubbleMaxHeightCss * k)) : 0;   // real window: the bubble's own conversation, not the one shown
}
// The bubble changing side (Designer, 15 Dec 2026, « la bulle ne passe jamais par-dessus son élément »): it fades out in
// place (its page, 60 ms), then appears on the other side (100 ms fade + 4 px slide from the element); at once with
// « Réduire les animations ». Before, the change of side was lot 4's 120 ms glide — across its element.
void SendSide(const char* phase, ChatBubble::Side side, bool moved) {
    if (!panelReady || !bubble.open) return;
    SJ::Value m = SJ::Value::Obj(); m.Set("phase", Str(std::string(phase))); m.Set("side", Str(std::string(SideName(side)))); if (moved) m.Set("moved", SJ::Value::Bool(true));
    Send("bubble.side", std::move(m));
}
// While it fades out it stays where it was on screen — pushed along only if its element comes at it (never over it).
ChatBubble::Rect SwapHold(ChatBubble::Rect r, const ChatBubble::Rect& el, ChatBubble::Side side, int gap) {
    int dx = 0, dy = 0;
    if (side == ChatBubble::Side::Below && r.top < el.bottom + gap) dy = el.bottom + gap - r.top;
    else if (side == ChatBubble::Side::Above && r.bottom > el.top - gap) dy = el.top - gap - r.bottom;
    else if (side == ChatBubble::Side::Right && r.left < el.right + gap) dx = el.right + gap - r.left;
    else if (side == ChatBubble::Side::Left && r.right > el.left - gap) dx = el.left - gap - r.right;
    return {r.left + dx, r.top + dy, r.right + dx, r.bottom + dy};
}
void SwapLand() {   // its page has faded out (`bubble.sideOut`, or the 250 ms safety): placed on its new side, then its page fades in
    if (!bubble.swap.out) return;
    bubble.swap.out = false; if (bubble.hwnd) KillTimer(bubble.hwnd, 0xB9);
    if (!bubble.open) return;
    bubble.swap.landing = true; PlaceBubble(false); bubble.swap.landing = false;
    SendSide("in", bubble.side, true);
}
void PlaceBubble(bool scrolling) {   // scrolling (R39): the element moved — the window only follows it, nothing else
    if (!bubble.hwnd || !bubble.open) return;
    // Lot 4 (monkey seed 3 #98 #173, « R39: a scroll step changed the bubble's frame »): a move of the element while the bubble
    // is not shown yet (its opening waits for the page) or has no window is not a scroll step: it is placed (and the page told
    // its new frame), never moved in a window that does not exist — the page drew its surface at the old inset.
    if (scrolling && (bubble.waitingAck || bubble.win.right <= bubble.win.left)) scrolling = false;
    UiSlow slowPlace(scrolling ? "place (scroll)" : "place"); uiWatch.to = bubble.hwnd;
    const RECT a = PageArea(); const float k = Dpi();
    int w = bubble.w ? bubble.w : int(std::lround(BubbleWidthCss * k)), h = bubble.h ? bubble.h : int(std::lround(BubbleStartHeightCss * k));
    const ChatBubble::Rect area{a.left, a.top, a.right, a.bottom}; const int margin = int(std::lround(BubbleMarginCss * k)), gap = int(std::lround(BubbleGapCss * k));
    if (!bubble.resized) ChatBubble::Fit(w, h, area, margin, int(std::lround(BubbleWidthCss * k)), int(std::lround(BubbleMaxHeightCss * k)));   // R40: a size chosen with the handle is kept
    // no element known yet (opened from the history, or waiting for the page): the bottom right corner of the page
    const RECT e = bubble.known ? bubble.element : RECT{a.right - margin, a.bottom - margin, a.right - margin, a.bottom - margin};
    const ChatBubble::Rect er{e.left, e.top, e.right, e.bottom};
    ChatBubble::Placement p; bool placedNow = false;
    // M15 (Q's real window): the page area changed size (the window was resized, not scrolled) and the bubble, where its anchor
    // keeps it, is no longer whole in it: placed again by the opening's rules (R44), whole, at its natural height
    if (!scrolling && bubble.anchor.set && bubble.known && !EqualRect(&a, &bubble.anchorArea)) {
        const auto where = ChatBubble::Anchored(bubble.anchor, er, w, h);
        if (!ChatBubble::FullyVisible(where, area)) {
            Diag(L"the page area changed size and the bubble is no longer whole in it: placed again");   // i18n-exempt: log detail
            bubble.anchor = ChatBubble::Anchor{}; bubble.side = ChatBubble::Side::Right;
        }
        bubble.anchorArea = a;
    }
    // #130 (the user: « la bulle reste toujours entièrement dans la fenêtre », wins over R29): R29's anchor held while the bubble
    // grew, so an element low in the page had its bubble (an authorization's Refuser / Autoriser) past the bottom of the window,
    // where the page cannot always scroll. A new size (never a scroll step, R39; never a size chosen with the handle, R40) that
    // takes it closer than 8 px to the bottom while its element is on screen: variant C (Paper, validated) — at its side it
    // slides up along its element by what is missing, never higher than 8 px under the banner, never over the element.
    if (!scrolling && bubble.anchor.set && bubble.known && !bubble.resized && !bubble.lost &&
        (bubble.anchor.side == ChatBubble::Side::Right || bubble.anchor.side == ChatBubble::Side::Left)) {
        const auto where = ChatBubble::Anchored(bubble.anchor, er, w, h);
        if (ChatBubble::PastBottom(where, er, area, margin)) {
            // lot 4: only what its own growth asks is kept in the anchor; what a scroll took (Stay, below) goes back with the scroll
            if (const int up = ChatBubble::GrowthSlide(ChatBubble::SlideUp(where, area, margin), h, bubble.surface.H()); up > 0) {
                bubble.anchor.dy -= up;
                Diag(L"the bubble grew past the bottom of the page area: slid up along its element by " + std::to_wstring(up) + L" px (#130 C)");   // i18n-exempt: log detail
            }
        }
    }
    // #130 C rule 10 (Paper « C règles (validées) »): below or above an element with no free side, the bubble never goes over
    // the element — as high as its side allows and the other side holding more, it switches side (below <-> above); else its
    // height stays limited to its side's room and its thread scrolls (rule 4). Never at a scroll step, never resized by hand.
    // T4 (comment_v4b, end of the document): the new side is only what Place() prefers — `bubble.side` keeps the side the
    // bubble is on until it is placed, so this flip is a change of side like any other (sideChanged below), never taken for
    // a move on the same side.
    ChatBubble::Side prefer = bubble.side;
    if (!scrolling && bubble.anchor.set && bubble.known && !bubble.resized && !bubble.lost &&
        (bubble.anchor.side == ChatBubble::Side::Below || bubble.anchor.side == ChatBubble::Side::Above)) {
        const ChatBubble::Side to = ChatBubble::FlipSide(bubble.anchor.side, h, int(std::lround(bubble.roomCss * k)), ChatBubble::RoomBelow(er, area, gap, margin), ChatBubble::RoomAbove(er, area, gap, margin));
        if (to != bubble.anchor.side) {
            Diag(to == ChatBubble::Side::Above ? L"the bubble below its element has no more room: it goes above it (#130 C rule 10)" : L"the bubble above its element has no more room: it goes below it (#130 C rule 10)");   // i18n-exempt: log detail
            bubble.anchor = ChatBubble::Anchor{}; prefer = to; bubble.roomCss = 0;
        }
    }
    if (!bubble.anchor.set) {   // R29: the first placement chooses the side and the anchor (#130 C: then it only slides up along its element to stay whole)
        // R44: the side is chosen for the height the bubble may take (520), so that it is whole in the visible area
        p = ChatBubble::Place(er, w, h, area, gap, margin, prefer, int(std::lround(BubbleLeadCss * k)),
                              PlannedHeightPx(k), bubble.click, int(std::lround(BubbleGapCss * k)), int(std::lround(BubbleMinRoomCss * k)));   // r44: a conversation with content may take 520; #130 C rules 9 / 10: no free side
        if (bubble.known) {
            bubble.anchor = ChatBubble::AnchorOf(p, er); placedNow = true; bubble.anchorArea = a;
            if (p.slid > 0) Diag(p.side == ChatBubble::Side::Inside ? L"bubble over the element slid " + std::to_wstring(p.slid) + L" px to be whole in the visible area (it may go past the element)"   // decision (whole first)   // i18n-exempt: log detail
                                                                     : L"bubble slid " + std::to_wstring(p.slid) + L" px along its side to be fully visible");   // decision (1)   // i18n-exempt: log detail
            Diag(std::wstring(L"bubble placed ") + W(std::string(p.why)) + L" (element " + std::to_wstring(er.W()) + L"x" + std::to_wstring(er.H()) + L", visible area " + std::to_wstring(area.W()) + L"x" + std::to_wstring(area.H()) + L")");   // i18n-exempt: log detail
        }
    } else { p.side = bubble.anchor.side; p.fromRight = bubble.anchor.fromRight; p.fromBottom = bubble.anchor.fromBottom; p.rect = ChatBubble::Anchored(bubble.anchor, er, w, h); }
    // Lot 4 — #130 C rules 5, 6, 10 and 11 (Paper « C règles (validées) »): while the page scrolls or reflows the place is
    // recomputed. A side that no longer holds the bubble (below <-> above: cut by the page area's edge while the other side
    // holds it; right / left: out of the page area's sides after a reflow) is changed with a slide; at its side it is kept
    // whole by the page area's edges while its element is on screen and leaves with it (Stay). Not for a bubble whose element
    // is lost (C3: kept at its last place), nor one resized by hand (R40) for the change of side.
    const ChatBubble::Rect before = bubble.surface;
    const bool shownBefore = !bubble.waitingAck && !bubble.opening && before.W() > 0 && !IsRectEmpty(&bubble.region) && !BubbleHidden();
    bool slide = placedNow && shownBefore;   // M15 / rule 10 / a repair placed it again while it was on screen: no jump (rule 5)
    if (scrolling && bubble.anchor.set && bubble.known && !bubble.lost && !bubble.resized) {
        const auto c = ChatBubble::ScrollSide(p.side, ChatBubble::Stay(p.rect, er, area, margin, p.side), er, area, gap, margin);
        if (c.side != p.side) {
            p = ChatBubble::OtherSide(c.side, er, w, h, area, gap, margin, int(std::lround(BubbleLeadCss * k)));
            Diag(c.side == ChatBubble::Side::Above ? L"the bubble below its element is cut by the bottom of the page area during the scroll: it goes above it (#130 C rules 5 and 10)"   // i18n-exempt: log detail
                                                   : L"the bubble above its element is cut by the top of the page area during the scroll: it goes below it (#130 C rules 5 and 10)");   // i18n-exempt: log detail
            bubble.anchor = ChatBubble::AnchorOf(p, er); slide = shownBefore;
        } else if (c.replace) {
            p = ChatBubble::Place(er, w, h, area, gap, margin, p.side, int(std::lround(BubbleLeadCss * k)), h, ChatBubble::Point{}, gap, int(std::lround(BubbleMinRoomCss * k)));
            Diag(std::wstring(L"the bubble's side no longer holds it after the page reflowed: placed again ") + W(std::string(p.why)) + L" (#130 C rule 5)");   // i18n-exempt: log detail
            bubble.anchor = ChatBubble::AnchorOf(p, er); slide = shownBefore;
        }
    }
    if (bubble.anchor.set && bubble.known && !bubble.lost) {
        const ChatBubble::Rect s = ChatBubble::Stay(p.rect, er, area, margin, p.side);
        const bool held = s.left != p.rect.left || s.top != p.rect.top || s.right != p.rect.right || s.bottom != p.rect.bottom;
        if (held != bubble.held) {
            bubble.held = held;
            Diag(held ? L"the bubble is kept whole by the page area's edge while its element scrolls (#130 C rule 5)" : L"the bubble is back at its place next to its element (#130 C rule 5)");   // i18n-exempt: log detail
        }
        p.rect = s;
    }
    // Designer (15 Dec 2026): a change of SIDE is never a slide (it crossed the element) — the page fades out in place first.
    // Held at its old side (and corner) until its page says it has faded (SwapLand); the room coming back meanwhile: it stays,
    // its page fades back in from where it is. A move on the same side keeps lot 4's slide. Reduced motion: at once, as before.
    bool holding = false;
    if (bubble.swap.out) {
        if (p.side == bubble.swap.from) { bubble.swap.out = false; KillTimer(bubble.hwnd, 0xB9); SendSide("in", p.side, false); }
        else { holding = true; slide = false; }
    } else if (!bubble.swap.landing && shownBefore && p.side != bubble.side && !Ann::Reduced()) {
        bubble.swap = {true, false, bubble.fromRightNow, bubble.fromBottom, bubble.side, before};
        bubble.glide.on = false; KillTimer(bubble.hwnd, 0xB6); SetTimer(bubble.hwnd, 0xB9, 250, nullptr);
        holding = true; slide = false;
        Diag(L"the bubble changes side: its page fades out in place first (60 ms), then it appears on the other side");   // i18n-exempt: log detail
        SendSide("out", bubble.side, false);
    }
    if (holding) {
        bubble.swap.held = SwapHold(bubble.swap.held, er, bubble.swap.from, gap);
        p.rect = bubble.swap.held; p.side = bubble.swap.from; p.fromRight = bubble.swap.fromRight; p.fromBottom = bubble.swap.fromBottom;
    }
    if (bubble.swap.landing) { slide = false; bubble.glide.on = false; KillTimer(bubble.hwnd, 0xB6); }   // it appears at its place (its page fades in)
    // rule 11: « Réduire les animations » — at once; else what is left of the slide is added to where it must be now (in a
    // continuous scroll it keeps sticking to its element while it slides)
    if (slide && !Ann::Reduced()) {
        const int ox = before.left - p.rect.left, oy = before.top - p.rect.top;
        if (std::abs(ox) > 1 || std::abs(oy) > 1) { bubble.glide = {true, Ann::NowMs(), ox, oy}; Diag(L"the bubble slides to its new place (" + std::to_wstring(ox) + L", " + std::to_wstring(oy) + L" px, at most 120 ms, #130 C rule 5)"); }   // i18n-exempt: log detail
    }
    ChatBubble::Rect shown = p.rect;
    if (bubble.glide.on) {
        const double t = Ann::NowMs() - bubble.glide.t0;
        if (t >= ChatBubble::GlideMs || Ann::Reduced()) { bubble.glide.on = false; KillTimer(bubble.hwnd, 0xB6); }
        else {
            const int ox = ChatBubble::GlideOffset(bubble.glide.dx, t), oy = ChatBubble::GlideOffset(bubble.glide.dy, t);
            shown = {p.rect.left + ox, p.rect.top + oy, p.rect.right + ox, p.rect.bottom + oy};
            SetTimer(bubble.hwnd, 0xB6, 8, nullptr);   // its next image
        }
    }
    const bool sideChanged = p.side != bubble.side; bubble.side = p.side; bubble.fromBottom = p.fromBottom; bubble.fromRightNow = p.fromRight; bubble.surface = shown;
    if (!scrolling) {   // R38 / R40: the room and the handle's bounds are told on a new size, never at each scroll step (R39)
        const bool areaResized = area.H() != bubble.roomAreaH; bubble.roomAreaH = area.H();   // M15: a new page area size measures it again
        // R38 / R47 (the user): the height offered is the room from the bubble's fixed edge to the page area's far side,
        // measured when it is placed and kept with the anchor — its composer and an authorization stay on screen (r47: past
        // the visible area « Autoriser » could not be clicked); its position stays Paper's, never moved
        (void)placedNow;   // R29 (the user, coordinator's decision): natural height — never bounded by the room under the fixed edge, at most the page area − 16 px (#130 C: past the bottom it slides up along its element, see above)
        int room = std::min(BubbleMaxHeightCss, std::max(BubbleMinRoomCss, int(area.H() / k) - 2 * BubbleMarginCss));
        if (p.side == ChatBubble::Side::Below) room = std::min(room, std::max(BubbleMinRoomCss, int((area.bottom - margin - p.rect.top) / k)));   // #130 C rule 10: below its element it never goes past the page area's bottom (nor over the element): its thread scrolls
        if (p.fromBottom) room = std::min(room, std::max(BubbleMinRoomCss, int((p.rect.bottom - area.top - margin) / k)));   // M15 (Q 0.3.542): growing up, never past the page area's top (it was cut 150 px above it); #130 C: 8 px under the banner
        const auto rm = ChatBubble::ResizeRoom(p.rect, p.fromRight, p.fromBottom, area, margin, k);
        if (room != bubble.roomCss || rm.width != bubble.resizeMax.width || rm.height != bubble.resizeMax.height) {
            if (room != bubble.roomCss) Diag(L"bubble: height offered " + std::to_wstring(room) + L" CSS px (page area " + std::to_wstring(area.H()) + L" px" + (areaResized ? L", resized" : L"") + L")");   // M15 diagnostics   // i18n-exempt: log detail
            bubble.roomCss = room; bubble.resizeMax = rm; if (panelReady && bubble.open && !bubble.waitingAck && !bubble.opening) SendLayout(false);
        }
    }
    // R29: the one exception — the document's end; lot 4 (rule 6): never for an element out of the screen (it took its bubble along)
    if (!scrolling && bubble.anchor.set && !bubble.endAsked && p.rect.bottom > area.bottom - margin && !p.fromBottom && ChatBubble::OnScreen(er, area)) AskDocumentEnd();
    // R19: the window is the surface + a fixed transparent margin, as tall as the surface may grow; a menu or a tooltip
    // out of the surface only widens the window's region (nothing moves: same image before and after, to the pixel)
    MONITORINFO mi{sizeof(mi)}; GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &mi);
    // R39: a scroll step carries the same window (size, inset): only a move. Re-framed to the screen (a new inset told to
    // the page, a new WebView size) at the next change of size — never at each image of a scroll.
    // E4 (review R): not only a scroll step — every placement of this opening carries the window chosen at its opening
    // (relative to the surface's fixed corner): framed again only when the surface or its overflow does not fit any more
    // Lot 4 (rule 5): a slide to a new place, the surface's size unchanged, carries the window too (nothing told to the page)
    const bool carry = (scrolling || holding || (bubble.glide.on && shown.W() == before.W() && shown.H() == before.H())) && !bubble.waitingAck && bubble.win.right > bubble.win.left;
    if (placedNow && !carry) bubble.frameKept = false;
    ChatBubble::Kept kept;
    if (carry) kept = ChatBubble::ScrollFrame(shown, p.fromRight, p.fromBottom, bubble.frameKept, bubble.frameRel, bubble.inset, bubble.win.right - bubble.win.left, bubble.win.bottom - bubble.win.top, k, bubble.over);   // R39: a scroll only moves the same window
    else if (bubble.frameKept) kept = ChatBubble::FrameKept(shown, p.fromRight, p.fromBottom, bubble.frameRel, k, bubble.over);
    const auto f = kept.ok ? kept.f
                           : ChatBubble::FrameBubble(shown, int(std::lround(std::min(BubbleMaxHeightCss, FreeHeightCss()) * k)), p.fromBottom,
                                                     {mi.rcWork.left, mi.rcWork.top, mi.rcWork.right, mi.rcWork.bottom}, k, bubble.over);
    if (!kept.ok || carry) { bubble.frameKept = true; bubble.frameRel = ChatBubble::RelativeTo(f.window, ChatBubble::CornerOf(shown, p.fromRight, p.fromBottom)); }   // lot 4: carried, it stays relative to the (maybe new) fixed corner
    const bool insetChanged = !(f.inset == bubble.inset); bubble.inset = f.inset;
    if (insetChanged) Diag(L"bubble frame: inset " + std::to_wstring(f.inset.left) + L"," + std::to_wstring(f.inset.top) + L" window " + std::to_wstring(f.window.left) + L"," + std::to_wstring(f.window.top) +
                           L" " + std::to_wstring(f.window.W()) + L"x" + std::to_wstring(f.window.H()) + L" surface " + std::to_wstring(shown.left) + L"," + std::to_wstring(shown.top) + L" " + std::to_wstring(shown.W()) + L"x" + std::to_wstring(shown.H()) +
                           (kept.ok ? L" (carried)" : L" (framed)") + (scrolling ? L", scrolling: told at the next layout" : L""));   // E4 / M15 diagnostics   // i18n-exempt: log detail
    {   // Q's invariant (region == surface): where the page will draw the surface (its CAP on the inset) is where the host shows it
        auto px = [&](int c) { return int(c * k + .5f); };
        const int dx = f.window.left + px(std::min(f.inset.left, ChatBubble::PageInsetCapCss)) - shown.left, dy = f.window.top + px(std::min(f.inset.top, ChatBubble::PageInsetCapCss)) - shown.top;
        if (std::abs(dx) > 1 || std::abs(dy) > 1) Diag(L"bubble drawn away from its region (" + std::to_wstring(dx) + L", " + std::to_wstring(dy) + L" px): inset " + std::to_wstring(f.inset.left) + L"," + std::to_wstring(f.inset.top));   // i18n-exempt: log detail
    }
    const RECT wr{f.window.left, f.window.top, f.window.right, f.window.bottom};
    const auto vis = ChatBubble::Clip(f.region, {a.left - f.window.left, a.top - f.window.top, a.right - f.window.left, a.bottom - f.window.top});   // R29: never over the bars
    const RECT rg{vis.left, vis.top, vis.right, vis.bottom};
    const bool regionChanges = !bubble.waitingAck && !EqualRect(&rg, &bubble.region);
    if (!EqualRect(&wr, &bubble.win)) {
        const bool sized = wr.right - wr.left != bubble.win.right - bubble.win.left || wr.bottom - wr.top != bubble.win.bottom - bubble.win.top;
        if (scrolling && (sized || insetChanged)) Diag(L"R39: a scroll step changed the bubble's frame (it must only move it)");   // Q's invariant, never expected   // i18n-exempt: log detail
        bubble.win = wr;
        // R39b: the window moves AND its region changes (the element passes under an edge of the page area). Between the two
        // calls the old region would ride with the window over the browser's bars for an image: first the part both regions
        // share (inside the page area at the old place and at the new one), then the move, then the new region.
        if (regionChanges && !BubbleHidden()) {
            RECT both{}; if (!IntersectRect(&both, &bubble.region, &rg)) both = RECT{};
            SetWindowRgn(bubble.hwnd, CreateRectRgn(both.left, both.top, both.right, both.bottom), FALSE);
        }
        // R39: a move (scroll) is only a move — no z-order, no copy of the old pixels, no WebView bounds
        SetWindowPos(bubble.hwnd, nullptr, wr.left, wr.top, wr.right - wr.left, wr.bottom - wr.top, SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOOWNERZORDER | (sized ? 0 : SWP_NOSIZE));
        if (sized) { UiSlow slowBounds("the WebView's new size"); view.Place({0, 0, wr.right - wr.left, wr.bottom - wr.top}); }
    }
    if (bubble.waitingAck) bubble.region = rg;   // R18: kept for the reveal; the window shows nothing until then
    else if (regionChanges) { bubble.region = rg; if (!BubbleHidden()) SetWindowRgn(bubble.hwnd, CreateRectRgn(rg.left, rg.top, rg.right, rg.bottom), FALSE); }   // R41: no repaint for a region (no flash); the system owns it now
    if (!scrolling && (sideChanged || insetChanged) && panelReady && !bubble.opening) SendLayout(false);   // lot 1b: an opening sends its own layout (OpenBubble)
}
// R39 (measured frame by frame): the page posts « anchor » from its scroll listener, before the compositor's image of
// that scroll reaches the screen; a window moved at once lands one screen image AHEAD of the content. The move waits
// for the next composition (DwmFlush, on a small thread of its own), then lands with the page's image. Only the latest
// position counts: anchors that arrive meanwhile only update the element. BROWSER_CHAT_FOLLOW_FRAMES=0 moves at once.
struct Follower { HANDLE wake = nullptr; std::atomic<HWND> to{nullptr}; std::atomic<bool> pending{false}; std::atomic<unsigned> gen{0}; } follower;
// F11 (review R): the positions the page sent, by generation — each wait places the one it waited for, a newer one waits for its own
struct FollowPos { unsigned gen = 0; RECT r{}; double pageT = 0, hostT = 0, sy = 0; };   // R39 trace: the page's clock, the host's (ms since 1970)
std::deque<FollowPos> followPositions;
double EpochMs() { FILETIME ft; GetSystemTimePreciseAsFileTime(&ft); ULARGE_INTEGER u{}; u.LowPart = ft.dwLowDateTime; u.HighPart = ft.dwHighDateTime; return double(u.QuadPart) / 10000.0 - 11644473600000.0; }
// R39, image by image (BROWSER_CHAT_FOLLOW_TRACE=1, or the test mode): for each move of the window — the page's scroll
// (its clock) -> the host, the host -> the move, the thread's wait for the composition, the move -> the next composition,
// how many positions it took. Kept in memory, written 30 moves at a time (the log is written synchronously).
bool FollowTrace() {
    static const int on = [] { wchar_t v[8] = L""; return (GetEnvironmentVariableW(L"BROWSER_CHAT_FOLLOW_TRACE", v, 8) && v[0] == L'1') || (GetEnvironmentVariableW(L"BROWSER_ANNOTATIONS_TEST", v, 8) && v[0] == L'1') ? 1 : 0; }();
    return on != 0;
}
// R39 prediction (BROWSER_CHAT_FOLLOW_PREDICT=1, off by default: measured before / after): the window placed where the
// element will be at the next composition, from its speed; the true position placed after 40 ms without a new one.
bool FollowPredict() { static const int on = [] { wchar_t v[8] = L""; return GetEnvironmentVariableW(L"BROWSER_CHAT_FOLLOW_PREDICT", v, 8) && v[0] == L'1' ? 1 : 0; }(); return on != 0; }
std::wstring followTrace; int followTraced = 0; FollowPos followLastPlaced;
void FlushFollowTrace() { if (!followTrace.empty()) { Diag(L"follow trace (page -> host, host -> move, wait, move -> next composition, taken, dy):" + followTrace); followTrace.clear(); followTraced = 0; } }   // i18n-exempt: log detail
double MsToNextComposition() {
    DWM_TIMING_INFO ti{}; ti.cbSize = sizeof(ti); LARGE_INTEGER now{}, fq{};
    if (FAILED(DwmGetCompositionTimingInfo(nullptr, &ti)) || !ti.qpcRefreshPeriod || !QueryPerformanceCounter(&now) || !QueryPerformanceFrequency(&fq)) return -1;
    long long next = (long long)ti.qpcVBlank; while (next <= now.QuadPart) next += (long long)ti.qpcRefreshPeriod;
    return double(next - now.QuadPart) * 1000.0 / double(fq.QuadPart);
}
double CompositionPeriodMs() {
    DWM_TIMING_INFO ti{}; ti.cbSize = sizeof(ti); LARGE_INTEGER fq{};
    if (FAILED(DwmGetCompositionTimingInfo(nullptr, &ti)) || !ti.qpcRefreshPeriod || !QueryPerformanceFrequency(&fq)) return 16.7;
    return double(ti.qpcRefreshPeriod) * 1000.0 / double(fq.QuadPart);
}
int FollowFrames() {
    static const int n = [] { wchar_t v[8] = L""; return GetEnvironmentVariableW(L"BROWSER_CHAT_FOLLOW_FRAMES", v, 8) ? std::clamp(_wtoi(v), 0, 3) : 0; }();   // R39 (real window 0.3.547, comment-v5): at once — wheel 7-10 px like 04514f5, bar 1/30; waiting a composition (1) was one image late, the prediction worse
    return n;
}
void FollowLater() {
    if (!follower.wake) {
        follower.wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!follower.wake) { PlaceBubble(true); return; }
        std::thread([] {
            for (;;) {
                WaitForSingleObject(follower.wake, INFINITE);
                const ULONGLONG w0 = GetTickCount64();
                for (int i = 0; i < FollowFrames(); ++i) DwmFlush();   // R39: the page's image of the positions sent so far is on screen
                const unsigned gen = follower.gen.load();
                if (const HWND h = follower.to.load()) PostMessageW(h, WM_APP + 4, WPARAM(gen), LPARAM(GetTickCount64() - w0));   // the wait, for the trace
            }
        }).detach();
    }
    static double askedAt = 0;   // a move asked but never delivered (the window went away meanwhile) does not block the next ones
    if (follower.to.load() != bubble.hwnd || Ann::NowMs() - askedAt > 200) follower.pending = false;
    follower.to = bubble.hwnd;
    if (!follower.pending.exchange(true)) { askedAt = Ann::NowMs(); SetEvent(follower.wake); }
}
RECT BubbleScreenRect() { RECT r{}; if (bubble.hwnd) GetWindowRect(bubble.hwnd, &r); return r; }
// M10: what of the bubble is on screen and takes the clicks (its region: surface + overflow asked), screen px
RECT BubbleRegionScreen() { const RECT w = BubbleScreenRect(); return RECT{w.left + bubble.region.left, w.top + bubble.region.top, w.left + bubble.region.right, w.top + bubble.region.bottom}; }
// Another application in front (test réel: a window of another program took the foreground): the bubble is not closed —
// it stays open (its conversation, its draft, its place). One state: open + away; every opening, closing and click clears it.
// Owner's trial 0.3.952 (24 Nov 2026, decision A): it is NOT hidden any more. Hidden, the click that brought the browser
// back where the bubble had been fell on the page: another element was selected, the request being answered left with
// the bubble and came back at the next click on its element (« asked twice »). The bubble is a window owned by the
// browser's: it stays on it and goes behind the other application with it, like the chat panel. While `away` it never
// takes the foreground nor the keyboard (KeyboardTry, WM_APP + 2); the browser coming back gives them back (BubbleBack).
// (BubbleHidesBehindOthers / BubbleHidden: declared with the bubble's state, above.)
void KeyboardToBubble(const wchar_t* why); bool MouseDown();
// r47 (Q's real window): a click on « Autoriser » in the bubble put the foreground on a window of the WebView2 process
// (Chrome_WidgetWin_1, another pid): taken for another application, the bubble was hidden and the click lost. A window of
// this browser = of this process, owned by one of its windows, or of a process this browser started (its WebView2).
bool OursWindow(HWND h) {
    if (!h) return false;
    DWORD pid = 0; GetWindowThreadProcessId(h, &pid); const DWORD me = GetCurrentProcessId();
    if (pid == me) return true;
    if (const HWND owner = GetAncestor(h, GA_ROOTOWNER)) { DWORD op = 0; GetWindowThreadProcessId(owner, &op); if (op == me) return true; }
    static std::map<DWORD, bool> known; if (const auto it = known.find(pid); it != known.end()) return it->second;
    bool child = false;   // its parent process (or its grand-parent: the WebView2 browser process starts the renderers) is this one
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        std::map<DWORD, DWORD> parent; PROCESSENTRY32W e{}; e.dwSize = sizeof(e);
        for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e)) parent[e.th32ProcessID] = e.th32ParentProcessID;
        CloseHandle(snap);
        DWORD p0 = pid; for (int i = 0; i < 3 && !child; ++i) { const auto it = parent.find(p0); if (it == parent.end()) break; p0 = it->second; child = p0 == me; }
    }
    if (known.size() > 64) known.clear();
    known[pid] = child; return child;
}
void BubbleAway(const wchar_t* who) {
    if (!bubble.open || bubble.away || !bubble.hwnd) return;
    bubble.away = true;
    if (BubbleHidesBehindOthers) SetWindowRgn(bubble.hwnd, CreateRectRgn(0, 0, 0, 0), TRUE);   // an empty region, not SW_HIDE: hiding the active window would give the activation back to the browser (« back » at once)
    Diag(std::wstring(L"the bubble lost the foreground to another application (") + who + (BubbleHidesBehindOthers ? L"): hidden, shown again when the browser is back in front" : L"): it stays where it is, without the keyboard"));
}
void BubbleBack(const wchar_t* why) {
    if (!bubble.open || !bubble.away || !bubble.hwnd) return;
    bubble.away = false;
    PlaceBubble();   // the page may have moved meanwhile
    if (BubbleHidesBehindOthers && !bubble.waitingAck) { const RECT rg = bubble.region; SetWindowRgn(bubble.hwnd, CreateRectRgn(rg.left, rg.top, rg.right, rg.bottom), TRUE); ShowWindow(bubble.hwnd, SW_SHOWNA); SendShown(); }
    if (bubble.hadKeyboard && !bubble.waitingAck && !MouseDown()) KeyboardToBubble(L"shown again");   // M4 (a): checked and retried   // i18n-exempt: log detail
    Diag(std::wstring(BubbleHidesBehindOthers ? L"the bubble is shown again (" : L"the browser is back with its bubble (") + why + L")");
}
// M4 (Q's real window, twice): the keyboard given to the bubble is checked — the browser's own activation may take it back
// right after (its last focused window): up to 3 tries, 60 ms apart, until the bubble is the foreground window; logged.
int keyboardTries = 0;
void KeyboardToBubble(const wchar_t* why) {
    if (!bubble.open || !bubble.hwnd || bubble.waitingAck) return;
    keyboardTries = 3; SetTimer(bubble.hwnd, 0xB3, 150, nullptr);   // case 3: a click in the page (its selection) cancels it meanwhile
    Diag(std::wstring(L"the keyboard goes back to the bubble (") + why + L")");   // i18n-exempt: log detail
}
void KeyboardTry() {
    if (!bubble.open || bubble.away || bubble.waitingAck || !bubble.hwnd) { KillTimer(bubble.hwnd, 0xB3); return; }
    if (GetForegroundWindow() != bubble.hwnd) SetForegroundWindow(bubble.hwnd);
    view.Focus();
    const HWND fg = GetForegroundWindow(); const bool ok = fg == bubble.hwnd;
    if (ok || --keyboardTries <= 0) {
        KillTimer(bubble.hwnd, 0xB3); keyboardTries = 0;
        wchar_t cls[64] = L""; if (fg) GetClassNameW(fg, cls, 64);
        Diag(ok ? std::wstring(L"the keyboard is in the bubble") : L"the keyboard could not be given to the bubble (foreground: " + std::wstring(cls) + L")");   // i18n-exempt: log detail
    } else SetTimer(bubble.hwnd, 0xB3, 60, nullptr);
}
bool MouseDown() { return (GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON) | GetAsyncKeyState(VK_MBUTTON)) & 0x8000; }
// M4 panel, 2nd part (Q): after a chip (the site's page had the keyboard), another application, back — the browser's own
// activation gives the keyboard back to the site's page after the hook: the panel's composer gets it at 120 ms and again at
// 320 ms (unless a mouse button is down: a click in the page is the user's)
int panelKeyboardTries = 0;
void PanelKeyboardTry() {
    if (!post || !Open() || bubble.open || !panelReady || MouseDown()) { if (post) KillTimer(post, PanelFocusTimer); panelKeyboardTries = 0; return; }
    view.Focus(); SJ::Value f = SJ::Value::Obj(); f.Set("target", Str(std::string("composer"))); Send("focus", std::move(f));
    if (--panelKeyboardTries <= 0) { KillTimer(post, PanelFocusTimer); Diag(L"the keyboard is in the panel's composer"); } else SetTimer(post, PanelFocusTimer, 200, nullptr);   // i18n-exempt: log detail
}
void PanelKeyboardBack() {
    if (!post) return;
    panelKeyboardTries = 2; SetTimer(post, PanelFocusTimer, 120, nullptr);
    Diag(L"the browser is back in front: the keyboard goes back to the panel");   // i18n-exempt: log detail
}
void CALLBACK ForegroundChanged(HWINEVENTHOOK, DWORD, HWND fg, LONG, LONG, DWORD, DWORD) {
    static bool lastOurs = true;   // the previous foreground window was one of this browser's
    DWORD pid = 0; if (fg) GetWindowThreadProcessId(fg, &pid);
    const bool ours = fg && OursWindow(fg), cameBack = ours && !lastOurs; if (fg) lastOurs = ours;
    // M4, panel (Q's monkey): « Chat à droite » open, back from another application (not a click): its composer gets the keys
    if (cameBack && Open() && !bubble.open && panelReady && !MouseDown()) PanelKeyboardBack();   // M4 panel (1 and 2)
    if (!bubble.open || !fg || !bubble.hwnd) return;
    {   wchar_t cls[64] = L""; GetClassNameW(fg, cls, 64); Diag(std::wstring(L"foreground: ") + cls + (ours ? (cameBack ? L" (the browser, back)" : L" (the browser)") : L" (another application)") + (bubble.away ? (BubbleHidesBehindOthers ? L", bubble hidden" : L", bubble without the keyboard") : L"") + (MouseDown() ? L", mouse button down" : L"")); }   // case 3 diagnostics   // i18n-exempt: log detail
    if (ours) {
        if (bubble.away) BubbleBack(L"the browser is back in front");   // i18n-exempt: log detail
        // M4 (Q's real window): back from another application — whatever window of the browser it activates (the harness's
        // Alt taps, Alt+Tab, a click on the title bar), the open bubble gets the keyboard; not when a mouse button is down (a
        // click in the page is a selection), not between the browser's own windows
        if (cameBack && fg != bubble.hwnd && !bubble.waitingAck && !MouseDown()) KeyboardToBubble(L"the browser is back in front");   // i18n-exempt: log detail
        return;
    }
    // another application in front while the browser's window (not the bubble) had it: the same check as WM_ACTIVATE's
    if (!bubble.away && !bubble.modal) PostMessageW(bubble.hwnd, WM_APP + 1, 0, 0);
}
void BubbleModal(bool on) { bubble.modal = on; }
void CloseBubble(bool focusPage); void RevealBubble(const wchar_t* why); void FinishOpening();
LRESULT CALLBACK BubbleProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    // A click elsewhere — the page, the browser's chrome, another window — takes the activation from the bubble: it closes
    // (its agent goes on). Not while one of our own dialogs is up (image picker, folder picker).
    // Another application takes the foreground: the bubble closes. The browser's own windows do not count: a click in the
    // page is a selection (TakeCommentSelection closes the bubble, or opens the element's), and the mode's capture and
    // focus moves activate the browser window without any click.
    if (m == WM_ACTIVATE && (LOWORD(w) == WA_ACTIVE || LOWORD(w) == WA_CLICKACTIVE) && bubble.open) { bubble.hadKeyboard = true; view.Focus(); }   // M4 (a): activated — its page gets the keyboard
    if (m == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE && bubble.open) {   // M4 (a): to a window of this browser, the keyboard is the browser's
        DWORD p0 = 0; HWND to0 = reinterpret_cast<HWND>(l); (void)p0; if (to0 && OursWindow(to0)) bubble.hadKeyboard = false;
    }
    if (m == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE && bubble.open && !bubble.modal) {
        DWORD pid = 0; HWND to = reinterpret_cast<HWND>(l); if (to) GetWindowThreadProcessId(to, &pid);
        (void)pid; if (!to || !OursWindow(to)) PostMessageW(h, WM_APP + 1, 0, 0);
        return 0;
    }
    // the selection that opened it ends by giving the page the keyboard (Ann::Resume): not a click elsewhere
    // R9: the foreground may be nobody for a moment (a process starting, the agent's own helpers): looked at again before
    // closing, and a window of this browser keeps the bubble. The log says who took it (a bubble closed right after a
    // message was sent was the start of the user's stuck turn).
    if (m == WM_APP + 1 || (m == WM_TIMER && w == 0xB1)) {
        if (m == WM_TIMER) KillTimer(h, 0xB1);
        if (!bubble.open || bubble.modal) return 0;
        if (const double since = Ann::NowMs() - bubble.openedAt; since <= 500) { SetTimer(h, 0xB1, UINT(520 - since), nullptr); return 0; }   // just opened: looked at again after, not dropped
        const HWND fg = GetForegroundWindow(); DWORD pid = 0; if (fg) GetWindowThreadProcessId(fg, &pid);
        if (!fg) { if (m == WM_APP + 1) SetTimer(h, 0xB1, 250, nullptr); else BubbleAway(L"nobody"); return 0; }
        if (fg == h || OursWindow(fg)) return 0;   // r47: the browser's WebView windows too
        wchar_t cls[64] = L""; GetClassNameW(fg, cls, 64);
        BubbleAway((std::wstring(cls) + L", pid " + std::to_wstring(pid)).c_str()); return 0;
    }
    if (m == WM_APP + 2) { if (bubble.open && !bubble.away) { UiSlow slow("keyboard to the bubble"); SetForegroundWindow(h); view.Focus(); } return 0; }   // the keyboard to the bubble, once the selection is over
    if (m == WM_APP + 3) { FinishOpening(); return 0; }   // R18: after the opening layout
    if (m == WM_APP + 4) {   // R39: the page's image is on screen — the window takes the LATEST position known now (04514f5, green)
        follower.pending = false; const unsigned gen = unsigned(w); bool any = false; FollowPos at; int taken = 0;
        const bool all = ChatBubble::FollowSample == ChatBubble::FollowAt::Move;
        while (!followPositions.empty() && (all || followPositions.front().gen <= gen)) { at = followPositions.front(); followPositions.pop_front(); any = true; ++taken; }
        if (any) {
            const double movedAt = EpochMs(); int lead = 0;
            bubble.element = at.r;
            if (FollowPredict() && followLastPlaced.gen) {   // the element where it will be at the next composition
                lead = ChatBubble::PredictShift(followLastPlaced.r.top, followLastPlaced.pageT, at.r.top, at.pageT, CompositionPeriodMs());   // one image ahead
                OffsetRect(&bubble.element, 0, lead); SetTimer(h, 0xB4, 40, nullptr);   // the true position after a quiet moment
            }
            if (bubble.open && bubble.known && bubble.anchor.set) PlaceBubble(true);
            if (FollowTrace()) {
                auto ms = [](double v) { return std::to_wstring(int(std::lround(v))); };
                followTrace += L" | " + ms(at.hostT - at.pageT) + L"," + ms(movedAt - at.hostT) + L"," + std::to_wstring(int(l)) + L"," + ms(MsToNextComposition()) + L"," + std::to_wstring(taken) + L"," +
                               std::to_wstring(followLastPlaced.gen ? int(at.r.top - followLastPlaced.r.top) : 0) + (lead ? L",lead " + std::to_wstring(lead) : std::wstring());
                if (++followTraced >= 30) FlushFollowTrace();
                SetTimer(h, 0xB5, 300, nullptr);   // the rest written once the scroll is over
            }
            followLastPlaced = at;
        }
        if (!followPositions.empty()) FollowLater();
        return 0;
    }
    if (m == WM_TIMER && w == 0xB4) { KillTimer(h, 0xB4); if (followLastPlaced.gen && followPositions.empty()) { bubble.element = followLastPlaced.r; if (bubble.open && bubble.known && bubble.anchor.set) PlaceBubble(true); } return 0; }   // R39 prediction: the true position
    if (m == WM_TIMER && w == 0xB5) { KillTimer(h, 0xB5); FlushFollowTrace(); followLastPlaced = FollowPos{}; return 0; }
    if (m == WM_TIMER && w == 0xB6) { KillTimer(h, 0xB6); if (bubble.open && bubble.glide.on) PlaceBubble(true); return 0; }   // lot 4 (#130 C rule 5): the slide's next image
    if (m == WM_TIMER && w == 0xB7) { KillTimer(h, 0xB7); SettleBubble(); return 0; }   // lot 4 (E4): the element stopped moving
    if (m == WM_TIMER && w == 0xB9) { KillTimer(h, 0xB9); SwapLand(); return 0; }   // change of side: its page never said it faded — placed anyway
    if (m == WM_APP + 5) { UiBeat(w); return 0; }   // R39: the UI thread watch
    if (m == WM_TIMER && w == 0xB3) { KeyboardTry(); return 0; }   // M4
    if (m == WM_TIMER && w == 0xB8) { KillTimer(h, 0xB8); if (!bubble.open) SetWindowRgn(h, CreateRectRgn(0, 0, 0, 0), TRUE); return 0; }   // sauts #1: the page's exit has played
    if (m == WM_TIMER && w == 0xB2) { KillTimer(h, 0xB2);
        // C1 (« chat page delayed by 4 s », replayed on a hidden desktop): a click before the chat's page exists — its page was
        // ready 2.1 s after its request on a busy machine, the 2 s safety came first and showed an EMPTY bubble for ~0.1 s.
        // A page still being created shows nothing: the bubble waits for it (its « ready » sends the opening layout and the
        // thread, and the surface comes with its acknowledgement: the conversation in its first image), at most
        // BubblePageWaitMs — then shown as before (a page that never comes).
        if (!panelReady && bubble.open && bubble.waitingAck && Ann::NowMs() - bubble.openedAt < BubblePageWaitMs) {
            static double saidFor = 0; if (saidFor != bubble.openedAt) { saidFor = bubble.openedAt; Diag(L"bubble ready to show, its page is still being created: shown with its page"); }   // i18n-exempt: log detail
            SetTimer(h, 0xB2, 250, nullptr); return 0;
        }
        if (bubble.holdForMeasure) { bubble.holdForMeasure = false; Diag(L"no measure from the page: shown on the click's rectangle"); } RevealBubble(L"without acknowledgement (safety delay)"); return 0; }   // i18n-exempt: log detail
    if (m == WM_CLOSE) { CloseBubble(true); return 0; }
    {   LRESULT r = 0; if (view.HostMessage(h, m, w, l, r)) return r; }   // R1: the page is a visual of this window: mouse, cursor, UI Automation
    if (m == WM_ERASEBKGND) return 1;   // no redirection surface: what the page does not paint is see-through
    return DefWindowProcW(h, m, w, l);
}
bool EnsureBubbleWindow() {
    if (bubble.hwnd) return true;
    WNDCLASSEXW wc{sizeof(wc)}; wc.lpfnWndProc = BubbleProc; wc.hInstance = instance; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW); wc.lpszClassName = L"BrowserChatBubble"; RegisterClassExW(&wc);
    // R1: no redirection bitmap — the window shows only its DirectComposition content (the page, transparent around its
    // 16 px antialiased corners); no DWM rounding (it would bring a shadow Paper does not draw, and its own 8 px radius),
    // no border, no region (stair-stepped).
    bubble.hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP, wc.lpszClassName, TR(chat_bubble_title), WS_POPUP | WS_CLIPCHILDREN, 0, 0, 10, 10, window, nullptr, instance, nullptr);
    if (!bubble.hwnd) return false;
    {   const int corner = 1 /*DWMWCP_DONOTROUND*/; DwmSetWindowAttribute(bubble.hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof(corner));
        const COLORREF none = 0xFFFFFFFE /*DWMWA_COLOR_NONE*/; DwmSetWindowAttribute(bubble.hwnd, 34 /*DWMWA_BORDER_COLOR*/, &none, sizeof(none)); }
    view.HostDirectly(bubble.hwnd);
    static HWINEVENTHOOK foreground = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, ForegroundChanged, 0, 0, WINEVENT_OUTOFCONTEXT);   // the bubble hidden by another application comes back with the browser
    (void)foreground;
    return true;
}
// R18 (< 100 ms from the click to the slide): while Mode Commentaire is on, the bubble's WebView is created and loaded
// in advance, in the bubble's window, shown with an EMPTY region (nothing on screen, nothing clickable, the page renders).
// A click then only places the window, sends the opening layout and reveals the surface on the page's acknowledgement.
void WarmBubble() {
    auto t = Active(); if (!t || !Ann::s.active || Ann::ModeTab() != t || halted || !AskAvailable(t) || !CommentLayout() || Shown() || bubble.open) return;   // R34: not while the panel slides out
    if (WarmHeldBack()) return;   // QA only
    EnsureInit(); if (!EnsureBubbleWindow()) return;
    if (post) KillTimer(post, DestroyTimer);
    const RECT a = PageArea(); const float k = Dpi(); const int w = int(std::lround((BubbleWidthCss + 2 * BubbleMarginCss) * k)), h = int(std::lround(BubbleMaxHeightCss * k));
    KillTimer(bubble.hwnd, 0xB8); SetWindowRgn(bubble.hwnd, CreateRectRgn(0, 0, 0, 0), FALSE);
    SetWindowPos(bubble.hwnd, HWND_TOP, a.left, a.top, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    bubble.win = RECT{}; bubble.region = RECT{};
    if (!view.Usable(environment.p)) { view.Destroy(); panelReady = false; stats.requestedAt = stats.createdAt = stats.readyAt = 0;   // made in advance: no opening to time
        if (!view.Create(environment.p, bubble.hwnd, {0, 0, w, h})) return; Diag(L"bubble WebView created in advance (Mode Commentaire)"); }
    else if (view.Parent() != bubble.hwnd) view.Reparent(bubble.hwnd, {0, 0, w, h});
    else view.Place({0, 0, w, h});
    view.Show(true);
    if (!bubble.warm) { bubble.warm = true; if (panelReady) SendLayout(false); }
}
void CoolBubble() {   // Mode Commentaire left (or the panel chosen): the window goes away; the WebView is destroyed when idle, as before
    if (!bubble.warm || bubble.open) return;
    bubble.warm = false; if (bubble.hwnd) { KillTimer(bubble.hwnd, 0xB8); ShowWindow(bubble.hwnd, SW_HIDE); }
    if (!Open()) { view.Show(false); if (post) SetTimer(post, DestroyTimer, PanelIdleMs(), nullptr); }
}
void FinishOpening();
// C1: the page of a bubble that waited for it is ready (its « ready » just sent the opening layout and the thread): it now
// answers as a ready page does — the surface with its acknowledgement, the usual short safety after it.
void BubblePageReady() { if (bubble.open && bubble.waitingAck && bubble.hwnd) SetTimer(bubble.hwnd, 0xB2, 300, nullptr); }
// R44: a click on the element whose bubble is open never does nothing: the bubble is brought to the front, and placed
// again (R44 rules) when it is not whole in the visible area.
void EnsureOnScreen(const wchar_t* why) {
    if (!bubble.open || !bubble.hwnd || bubble.waitingAck) return;
    const RECT a = PageArea(); const ChatBubble::Rect area{a.left, a.top, a.right, a.bottom};
    if (!ChatBubble::FullyVisible(bubble.surface, area) || !IsWindowVisible(bubble.hwnd) || IsRectEmpty(&bubble.region)) {
        Diag(std::wstring(L"the bubble was not whole on screen (") + why + L"): placed again");   // i18n-exempt: log detail
        POINT c{}; bubble.click = GetCursorPos(&c) && PtInRect(&bubble.element, c) ? ChatBubble::Point{c.x, c.y, true} : ChatBubble::Point{};
        bubble.anchor = ChatBubble::Anchor{}; bubble.side = ChatBubble::Side::Right;
        PlaceBubble();
        const RECT rg = bubble.region; SetWindowRgn(bubble.hwnd, CreateRectRgn(rg.left, rg.top, rg.right, rg.bottom), TRUE); ShowWindow(bubble.hwnd, SW_SHOWNA); SendShown();
    }
    SetForegroundWindow(bubble.hwnd); PostMessageW(bubble.hwnd, WM_APP + 2, 0, 0);
}
void OpenBubble(const std::string& conv, const RECT* element, const std::string& selector, bool followCurrent, const std::string& label) {
    auto t = Active(); if (!t || !Ann::s.active || Ann::ModeTab() != t || halted || !AskAvailable(t)) return;
    UiSlow slowStart("opening: the panel's close and the window");   // monkey 0.3.561: host -> opened 40-50 ms right after a switch
    ModelReadBusy();   // « Ton agent » × #128 v2: a bubble opens — no model read before the chat is calm
    if (Open()) ClosePanel();
    if (panelState == PanelState::Closing) FinishClose();   // M5 (review R): the panel's slide ends now — it would move and hide the view the bubble takes
    EnsureInit(); if (!EnsureBubbleWindow()) return;
    PrepareChat(t);   // once per page (cheap again)
    if (post) KillTimer(post, DestroyTimer);
    bubble.followCurrent = followCurrent;
    // Bug « clic, pas de bulle » (test réel, 0.3.473): the bubble of A was open, a click on B (its own conversation) came
    // here with `again` and kept A's anchor, side and region — for a wide B the bubble landed out of the page area, clipped
    // to nothing, and no reveal was asked. Only the SAME element (the click's full « select » after its « selecting »)
    // keeps the open bubble; another element is a new opening (placement, region and reveal from scratch).
    const bool again = bubble.open && ChatBubble::SameBubble(bubble.conv, bubble.selector, conv, selector);
    if (bubble.open && !again) Diag(L"the bubble moves to another element: opened again from scratch");
    if (bubble.away) BubbleBack(L"a click on an element");   // i18n-exempt: log detail
    bubble.open = true; bubble.conv = conv; bubble.selector = selector; bubble.label = label;
    bubble.known = element != nullptr; if (element) bubble.element = *element;
    if (!again) {   // R44: the pointer is still where the user clicked
        POINT c{}; bubble.click = ChatBubble::Point{};
        if (element && GetCursorPos(&c) && PtInRect(element, c)) bubble.click = ChatBubble::Point{c.x, c.y, true};
        bubble.fromBottom = false; bubble.surface = ChatBubble::Rect{}; bubble.measured = false; bubble.lost = false; bubble.frameKept = false;
        bubble.glide = {}; bubble.held = false; bubble.roomSent.clear(); if (bubble.hwnd) { KillTimer(bubble.hwnd, 0xB6); KillTimer(bubble.hwnd, 0xB7); }   // lot 4: a new opening starts with no slide
        bubble.swap = {}; if (bubble.hwnd) KillTimer(bubble.hwnd, 0xB9);   // nor a change of side (A → B: no exit of A)
    }
    if (!again) { bubble.side = ChatBubble::Side::Right; bubble.h = 0; bubble.over = bubble.inset = ChatBubble::Edges{}; bubble.sizeW = bubble.sizeH = -1; bubble.anchor = ChatBubble::Anchor{}; bubble.endAsked = false; bubble.roomCss = 0; bubble.resized = false; bubble.baseHCss = 0; bubble.resizeMax = ChatBubble::ResizeMax{}; }
    stats = OpenStats{}; stats.requestedAt = Ann::NowMs();
    UiSlow slowOpen("open");
    // Sauts #19: an opening on the bubble already open (`again`) kept its window — its WebView was set to 10 x 10 and never
    // placed back (PlaceBubble only places it when the window changes): it keeps its bounds now
    const bool keepShown = again && IsWindowVisible(bubble.hwnd) && !bubble.waitingAck;
    if (!view.Usable(environment.p)) { view.Destroy(); panelReady = false; if (!view.Create(environment.p, bubble.hwnd, {0, 0, 10, 10})) { bubble.open = false; Diag(L"bubble WebView creation refused"); return; } }
    else if (!keepShown) view.Reparent(bubble.hwnd, {0, 0, 10, 10});
    if (!again) { bubble.win = RECT{}; bubble.region = RECT{}; }
    // Sauts #7: from A's bubble to element B, the region was set at B's place (A's old surface for an image there) before
    // it was emptied: the opening waits for its page with an empty region BEFORE it is placed (PlaceBubble then only keeps
    // the region for the reveal)
    if (!keepShown) { KillTimer(bubble.hwnd, 0xB8); bubble.waitingAck = true; SetWindowRgn(bubble.hwnd, CreateRectRgn(0, 0, 0, 0), FALSE); }
    // Lot 1b (real-window monkey of 24 Nov 2026, seed 1 #185 / #219; replayed without a window): placing the bubble told the
    // page its new bounds (layout {open: false}) BEFORE the opening layout. The page answers such a layout at once, with the
    // height of what it still shows — the conversation of before — and the host took that size for the opening's
    // acknowledgement: the bubble was shown at once at a height that was not its own, then corrected (460 -> 250 -> 460 px
    // seen). The opening layout carries the same bounds: it is the only one sent, and the page answers it with its thread drawn.
    bubble.opening = panelReady; PlaceBubble(); bubble.opening = false;
    bubble.openedAt = Ann::NowMs();
    view.Show(true);   // the page renders and measures while the window shows nothing
    if (keepShown) { EnsureOnScreen(L"a click on its element"); }   // i18n-exempt: log detail
    else {   // R18: an empty region (the page renders and measures, set above), the surface revealed at its place once it says its size
        ShowWindow(bubble.hwnd, SW_SHOWNA); SetTimer(bubble.hwnd, 0xB2, panelReady ? 300 : 2000, nullptr);   // a page still being created answers later
    }
    // R18: the opening layout leaves first; everything else waits for the next turn of the message loop
    if (panelReady) {
        SendLayout(true);
        // M2 (review R, P's contract): the region is shown at the page's acknowledgement of this layout (its bubble.size),
        // never before — revealed at once, the page still showed the previous conversation for a few images
        SendState(); SendThread(); SendQueue();
        SJ::Value f = SJ::Value::Obj(); f.Set("target", Str(std::string("composer"))); Send("focus", std::move(f));
    }
    PostMessageW(bubble.hwnd, WM_APP + 3, 0, 0);
    Ann::Announce(TRF(chat_bubble_announce, W(label.empty() ? std::string("—") : label)));
    Diag(L"bubble opened on " + W(label.empty() ? std::string("(no element)") : label) + L" for conversation " + W(conv) + (again ? L" (was open)" : L""));
}
// R18: what the opening does not need before the surface shows (the agent's start, the element's frame, the marks)
// One truth: an open bubble that is neither hidden (another application) nor waiting for its page IS on screen — window
// visible, region not empty. Checked after every opening; a mismatch is repaired (placed again from scratch) and logged.
void CheckBubbleShown() {
    if (!bubble.open || BubbleHidden() || bubble.waitingAck || !bubble.hwnd) return;
    const bool visible = IsWindowVisible(bubble.hwnd) != FALSE, empty = IsRectEmpty(&bubble.region) != FALSE;
    const RECT a = PageArea(); const bool whole = !bubble.known || ChatBubble::FullyVisible(bubble.surface, ChatBubble::Rect{a.left, a.top, a.right, a.bottom});   // R44
    if (visible && !empty && whole) return;
    Diag(std::wstring(L"the bubble was open but not on screen (") + (!visible ? L"window hidden" : empty ? L"empty region" : L"not whole in the visible area") + L"): placed again");   // i18n-exempt: log detail
    bubble.anchor = ChatBubble::Anchor{}; bubble.win = RECT{}; bubble.region = RECT{}; bubble.side = ChatBubble::Side::Right;
    PlaceBubble(); ShowWindow(bubble.hwnd, SW_SHOWNA); SendShown();
}
void FinishOpening() {
    if (!bubble.open) return;
    double t0 = Ann::NowMs(); std::wstring slow;   // opening time: what holds the UI thread here (logged over 8 ms)
    auto step = [&](const char* what) { const double t = Ann::NowMs(); if (t - t0 > 8) slow += L" " + W(std::string(what)) + L" " + Ann::Ms(t - t0) + L" ms"; t0 = t; uiLast = what; };   // i18n-exempt: log detail
    CheckBubbleShown(); step("check shown");
    if (panelReady && !bubble.waitingAck) view.Focus(); step("focus");   // opening time (32 ms in a real window): a bubble still waiting gets the keyboard at its reveal (WM_APP + 2)
    ArmAgentIdle(); SyncChromeBits(); step("chrome bits");
    // sauts #14: the element's frame and the marks in one call of the page script (the old element gets its mark in the
    // same image its frame leaves it; the new one loses its mark in the image its frame comes)
    carried.batching = true; FollowBubbleElement(bubble.followCurrent); carried.batching = false; step("follow");   // the page follows the element (its moves become `anchor` messages)
    SyncMarks(); step("marks + follow");
    MaybeStartSession(); step("agent start");   // R13: its agent starts now (model list, model · effort), as the panel's does
    if (!slow.empty()) Diag(L"opening: slow steps on the UI thread:" + slow);   // i18n-exempt: log detail
}
// The key of a conversation whose element is inside a same-origin iframe (« same-origin||<selector> », no shadow path):
// what the page script can find again in the page's frames. "" for anything else.
std::string FrameKeyOf(const std::string& id) {
    std::string k;
    if (const auto* h = AnchoredOf(id)) k = h->anchorKey;
    else if (convo.data.head.id == id) k = convo.data.head.anchorKey;
    else if (aside.on && aside.c.data.head.id == id) k = aside.c.data.head.anchorKey;
    else if (const auto it = parked.find(id); it != parked.end()) k = it->second.data.head.anchorKey;
    return ChatBubble::FrameKey(k) ? k : std::string();
}
void FollowBubbleElement(bool current) {
    auto t = ChatTab(); if (!t) t = Active(); if (!t || !bubble.open) return;
    std::string sel = bubble.selector;
    if (sel.empty()) if (const auto* h = AnchoredOf(bubble.conv)) sel = h->anchorSelector;
    if (sel.empty() && convo.data.head.id == bubble.conv) sel = convo.data.head.anchorSelector;
    // Lot 1d, case 3 (Paper « Iframes · cas 3 · l'iframe se recharge »): an element of a same-origin iframe has no selector of
    // the page — after a reload of the page it is given back to the script by its key (found again in the page's frames).
    std::string key; if (!current && sel.empty()) key = FrameKeyOf(bubble.conv);
    SJ::Value f = SJ::Value::Obj(); if (current) f.Set("current", SJ::Value::Bool(true)); else if (!sel.empty()) f.Set("selector", Str(sel)); else if (!key.empty()) f.Set("key", Str(key));
    SJ::Value d = SJ::Value::Obj(); d.Set("label", Str(bubble.label)); f.Set("draw", std::move(d));   // D1: the element's frame + its two labels
    if (!current && sel.empty() && key.empty()) { Diag(L"the bubble's element has no selector: not followed"); return; }
    const bool byKey = !current && sel.empty();
    auto said = [current, byKey](bool found) { if (!current) Diag(std::wstring(L"the bubble's element followed by its ") + (byKey ? L"key (an iframe's element): " : L"selector: ") + (found ? L"found" : L"not found")); };   // i18n-exempt: log detail
    if (carried.batching) { carried.on = true; carried.arg = W(SJ::Serialize(f)); carried.done = said; return; }   // sauts #14: sent with the marks
    Query(t, L"follow", W(SJ::Serialize(f)), [said](const std::string& r) { said(r == "true"); });
}
// R18: the window appears once, already at its place and size (the page plays its entrance slide).
void RevealBubble(const wchar_t* why) {
    if (!bubble.open || !bubble.waitingAck || !bubble.hwnd) return;
    if (bubble.holdForMeasure) { Diag(L"bubble ready, held until the page measures its element"); return; }   // H2 6e60162: never shown on a stale rectangle   // i18n-exempt: log detail
    UiSlow slow("reveal");
    bubble.waitingAck = false; KillTimer(bubble.hwnd, 0xB2);
    if (BubbleHidden()) { Diag(L"bubble ready at its place, hidden while another application is in front"); return; }   // BubbleBack shows it
    const RECT rg = bubble.region; SetWindowRgn(bubble.hwnd, CreateRectRgn(rg.left, rg.top, rg.right, rg.bottom), TRUE);   // the surface appears, at its place
    ShowWindow(bubble.hwnd, SW_SHOWNA);   // opening time (24 ms in a real window): the foreground is taken right after, with the keyboard (WM_APP + 2)
    SendShown();   // sauts #2: the page's entrance starts with what is seen
    PostMessageW(bubble.hwnd, WM_APP + 2, 0, 0);   // the caret to the bubble
    Diag(std::wstring(L"bubble shown at its place ") + why + L" after " + Ann::Ms(Ann::NowMs() - bubble.openedAt) + L" ms");
    if (early.conv == bubble.conv && early.at > 0 && bubble.openedAt - early.at < 2000)   // opening time, by phase (section.hero 150 to 167 ms for 150)
        Diag(L"opening time: click -> host " + (early.clickLag >= 0 ? Ann::Ms(early.clickLag) : std::wstring(L"?")) + L" ms, host -> bubble opened " + Ann::Ms(bubble.openedAt - early.at) +
             L" ms (conversation switch / reading), opened -> shown " + Ann::Ms(Ann::NowMs() - bubble.openedAt) + L" ms (the page's layout and acknowledgement)");   // i18n-exempt: log detail
}
// M6 / F5 (review R): a bubble closed with nothing sent (or the panel chosen) leaves no conversation tied to its element —
// the panel showed it titled with the element, and a first message from the panel marked the element; its image is freed
void ForgetUnsent(const std::string& conv) {
    if (conv.empty()) return;
    Convo* c = convo.data.head.id == conv ? &convo : (aside.on && aside.c.data.head.id == conv ? &aside.c : nullptr);
    if (!c || SentConvo(*c) || HasQueued(conv) || (turn.active && c == &convo)) return;
    anchorElements.erase(conv); parked.erase(conv);
    if (c->data.head.anchorSelector.empty() && c->data.head.anchorSource.empty()) return;
    auto& h = c->data.head; h.anchorSelector.clear(); h.anchorLabel.clear(); h.anchorPage.clear(); h.anchorSource.clear(); h.title.clear(); h.anchorKey.clear();
    if (panelReady) SendState();   // M6 #86: the panel shown next never keeps that bubble's title
    Diag(L"nothing was sent from that bubble: its conversation is no longer tied to the element");   // i18n-exempt: log detail
}
void CloseBubble(bool focusPage) {
    if (!bubble.open) return;
    ForgetUnsent(bubble.conv);   // M6 / F5
    const bool wasAway = bubble.away, wasWaiting = bubble.waitingAck;
    bubble.open = false; bubble.away = false; bubble.closedAt = Ann::NowMs(); uiWatch.to = nullptr; bubble.waitingAck = false; if (bubble.hwnd) KillTimer(bubble.hwnd, 0xB2);
    bubble.glide = {}; bubble.held = false; if (bubble.hwnd) { KillTimer(bubble.hwnd, 0xB6); KillTimer(bubble.hwnd, 0xB7); }   // lot 4: no slide, no settle after a close
    bubble.swap = {}; if (bubble.hwnd) KillTimer(bubble.hwnd, 0xB9);   // nor a change of side
    const bool keepWarm = CommentLayout() && Ann::s.active;   // R18: ready for the next click
    // Sauts #1 (Fix's audit): the region was emptied in the same instant — the page's 120 ms exit played in an empty region.
    // A surface on screen now keeps its region for the exit (the page is inert, `bubble.hidden` below), then it is emptied
    // (timer 0xB8 — 0xB6 is the glide of lot 4); an opening meanwhile empties it at once (OpenBubble). Reduced motion, hidden, or not shown yet: at once.
    const bool exitShown = keepWarm && !wasAway && !wasWaiting && !Ann::Reduced() && !IsRectEmpty(&bubble.region);
    if (bubble.hwnd) { if (keepWarm) { if (exitShown) SetTimer(bubble.hwnd, 0xB8, 130, nullptr); else SetWindowRgn(bubble.hwnd, CreateRectRgn(0, 0, 0, 0), TRUE); if (wasAway) ShowWindow(bubble.hwnd, SW_SHOWNA); bubble.win = RECT{}; bubble.region = RECT{}; bubble.warm = true; } else { KillTimer(bubble.hwnd, 0xB8); ShowWindow(bubble.hwnd, SW_HIDE); } }   // warm: shown, empty region
    if (!keepWarm) { view.Show(false); bubble.warm = false; if (post) SetTimer(post, DestroyTimer, PanelIdleMs(), nullptr); }
    // sauts #14 (Fix's audit: « the conversation mark blinks at close: follow null and cmarks in two scripts »): the element's
    // frame + labels left in one call of the page script and its mark came in the next — an image could show the element with
    // neither. « follow null » now rides with the marks (SyncMarks): the mark is drawn in the image the frame leaves.
    if (ChatTab()) { carried.on = true; carried.arg = L"null"; carried.done = nullptr; }
    if (panelReady) Send("bubble.hidden", SJ::Value::Obj());   // M2 / F4 (P's contract): invisible, inert, aria-hidden, thread emptied — never the old one shown again
    ArmAgentIdle(); SyncMarks();
    Diag(L"bubble closed (the agent goes on)");
    if (focusPage && Ann::s.active) { SetForegroundWindow(window); FocusChatPage(); }
}
// #130 C rule 7 (Paper « C règles (validées) »): the browser never scrolls the user's page to show a card (the old R47 fix,
// RevealCard, is removed). The card's buttons are in the bubble's foot, always shown (rule 8); the bubble is whole in the
// page area while its element is on screen (rules 2 to 4, 9, 10).
void OnBubbleSize(int wCss, int hCss, ChatBubble::Edges over, bool resized) {
    if (!bubble.open) return;
    UiSlow slow("bubble.size");
    if (!resized && bubble.resized) Diag(L"the bubble is back to its size (diff closed)");
    bubble.resized = resized;   // R40
    over = ChatBubble::Bounded(over);
    if (wCss == bubble.sizeW && hCss == bubble.sizeH && over == bubble.over) { RevealBubble(L"on the acknowledgement"); return; }   // contract §20: a repeat gets no answer   // i18n-exempt: log detail
    bubble.sizeW = wCss; bubble.sizeH = hCss; bubble.over = over;
    const float k = Dpi();
    if (resized) {   // R40: the handle — width 320 .. its room, height the size before the diff .. its room; the anchored corner stays
        const int maxW = std::max(BubbleWidthCss, bubble.resizeMax.width), maxH = std::max(bubble.baseHCss, bubble.resizeMax.height);
        bubble.w = int(std::lround(std::clamp(wCss, BubbleWidthCss, std::max(BubbleWidthCss, maxW)) * k)); bubble.h = int(std::lround(std::clamp(hCss, std::max(40, bubble.baseHCss), std::max(40, maxH)) * k));
    } else {
        bubble.baseHCss = std::clamp(hCss, 40, BubbleMaxHeightCss);
        {   auto& head = aside.on ? aside.c.data.head : convo.data.head;   // decision: the conversation keeps its bubble's height (its next opening plans with it)
            if (head.id == bubble.conv && !ShownItems().empty()) head.bubbleHeight = std::max(head.bubbleHeight, bubble.baseHCss); }   // real window: never the composer-only first size (a conversation only grows)
        bubble.w = int(std::lround(std::clamp(wCss, 200, BubbleWidthCss) * k)); bubble.h = int(std::lround(std::clamp(hCss, 40, BubbleMaxHeightCss) * k));
    }
    // r44 (Q's real window, section.hero with a long conversation): the side was chosen with the opening's small height; the
    // page's first size (its natural height) comes before the bubble is shown — placed again with it (nothing seen moves)
    if (bubble.waitingAck && !resized && bubble.anchor.set && bubble.known) {
        Diag(L"the bubble's first size: placed with its real height");   // i18n-exempt: log detail
        bubble.anchor = ChatBubble::Anchor{}; bubble.side = ChatBubble::Side::Right;
    }
    const auto before = bubble.inset; PlaceBubble();
    if (bubble.inset == before && panelReady) SendLayout(false);   // R3: every new bubble.size gets its inset (PlaceBubble sent it if it changed)
    RevealBubble(L"on the acknowledgement");   // R18   // i18n-exempt: log detail
}
// The element the bubble follows moved (scroll, layout, reload) or is gone.
// C3: the bubble's conversation works or waits — a turn of it runs, an authorization of it waits, or a message of it is queued
bool BubbleBusy() {
    const bool engine = !aside.on && bubble.conv == convo.data.head.id;
    return (engine && turn.active) || (engine && !waitingPermissions.empty()) || HasQueued(bubble.conv);
}
void OnAnchor(const AH::Envelope& e) {
    if (!bubble.open) return;
    uiLast = "anchor";
    if (e.gone) {   // C3 (review R): never closed while its conversation works or waits — kept at its last place
        if (BubbleBusy()) { if (!bubble.lost) { bubble.lost = true; Diag(L"the bubble's element is not found while its conversation works: the bubble stays at its last place"); } return; }   // i18n-exempt: log detail
        Diag(L"the bubble's element is no longer in the page, nothing runs: closed (its conversation is in the history)"); CloseBubble(false); return;   // i18n-exempt: log detail
    }
    if (bubble.lost) {   // C3: found again — followed and placed again from where it is now
        bubble.lost = false; bubble.anchor = ChatBubble::Anchor{}; bubble.side = ChatBubble::Side::Right; bubble.measured = true;
        Diag(L"the bubble's element is found again: followed");   // i18n-exempt: log detail
    }
    if (!bubble.known) bubble.anchor = ChatBubble::Anchor{};   // R29: the first real position of the element decides the anchor
    const RECT measured = ToScreen(e.x, e.y, e.w, e.h, e.vw);
    if (!bubble.measured) {   // R44: the first measure of the page is the truth; the anchor taken from the click's rectangle is only kept if it is right
        bubble.measured = true;
        const RECT& was = bubble.element;
        if (bubble.known && bubble.anchor.set && (std::abs(was.left - measured.left) > 2 || std::abs(was.top - measured.top) > 2 || std::abs(was.right - measured.right) > 2 || std::abs(was.bottom - measured.bottom) > 2)) {
            Diag(L"the element is not where the click said (" + std::to_wstring(was.left) + L"," + std::to_wstring(was.top) + L" " + std::to_wstring(was.right - was.left) + L"x" + std::to_wstring(was.bottom - was.top) +
                 L" -> " + std::to_wstring(measured.left) + L"," + std::to_wstring(measured.top) + L" " + std::to_wstring(measured.right - measured.left) + L"x" + std::to_wstring(measured.bottom - measured.top) + L"): placed again");   // i18n-exempt: log detail
            bubble.anchor = ChatBubble::Anchor{}; bubble.side = ChatBubble::Side::Right;
        }
    }
    const bool released = bubble.holdForMeasure; if (released) { bubble.holdForMeasure = false; bubble.anchor = ChatBubble::Anchor{}; bubble.side = ChatBubble::Side::Right; }   // H2 6e60162: placed on the page's measure
    // R39: a known element that moved: the window follows, nothing else. Lot 4 (#98 #173): not while the bubble waits for its
    // page (nothing shown, it is placed: PlaceBubble turns such a step into a placement)
    const bool scrolling = bubble.known && bubble.anchor.set;
    bubble.known = true;
    if (scrolling && FollowFrames() > 0) {   // F11: placed when the page's image of THIS position is on screen
        followPositions.push_back(FollowPos{++follower.gen, measured, e.t, EpochMs(), e.sy}); while (followPositions.size() > 8) followPositions.pop_front();
        FollowLater();
    } else { followPositions.clear(); bubble.element = measured; PlaceBubble(scrolling); }
    // E4 / #130 C rule 5 (lot 4): once the element stops moving, the place offered is measured again (SettleBubble)
    if (scrolling && bubble.hwnd) SetTimer(bubble.hwnd, 0xB7, UINT(ChatBubble::SettleMs), nullptr);
    if (released && bubble.waitingAck && bubble.sizeW >= 0) RevealBubble(L"at the page's first measure");   // H2 6e60162: its acknowledgement came first   // i18n-exempt: log detail
    if (scrolling && e.t > 0) {   // R39: the page's scroll (its clock) -> here, summed over 30 steps   // i18n-exempt: log detail
        static int n = 0; static double sum = 0, worst = 0;
        FILETIME ft; GetSystemTimePreciseAsFileTime(&ft); ULARGE_INTEGER u{}; u.LowPart = ft.dwLowDateTime; u.HighPart = ft.dwHighDateTime;
        const double lag = std::max(0.0, double(u.QuadPart) / 10000.0 - 11644473600000.0 - e.t);
        ++n; sum += lag; worst = std::max(worst, lag);
        if (n == 30) { Diag(L"anchor: the page's scroll reached the host " + Ann::Ms(sum / n) + L" ms after it on average, " + Ann::Ms(worst) + L" ms at worst (30 steps); the window moves " + std::to_wstring(FollowFrames()) + L" screen image(s) later"); n = 0; sum = worst = 0; }
    }
}

// ---------------------------------------------------------------- which conversation is shown
void SendQueue();
void RefreshWaitStrip() {
    std::size_t waiting = 0; for (const auto& q : queue) if (aside.on && q.convId == aside.c.data.head.id) ++waiting;
    if (aside.on && waiting) {
        const std::string label = convo.data.head.anchorLabel.empty() ? ChatPrompt::OneLine(convo.data.head.title, 40) : convo.data.head.anchorLabel;
        Strip("wait", "neutral", TRF(chat_wait_after, W(label)));
    } else if (activeStrips.count("wait")) ClearStrip("wait");
    if (!aside.on && activeStrips.count("waitwork")) ClearStrip("waitwork");
}
bool HasQueued(const std::string& id) { for (const auto& q : queue) if ((q.convId.empty() ? convo.data.head.id : q.convId) == id) return true; return false; }
// The conversation shown leaves the screen: kept in memory while a message of it waits, else simply dropped (it is saved).
void ParkAside() {
    if (!aside.on) return;
    const std::string id = aside.c.data.head.id;
    if (HasQueued(id) || aside.c.data.items.empty()) parked[id] = std::move(aside.c);
    aside = Aside{};
}
// Lot 1b (same monkey, #185 / #219: a turn of another element was waiting for its authorization): for a bubble opening
// (`forBubble`) the conversation is NOT sent here — the page still has the layout of the bubble of before, and published the
// new thread's height for THAT layout (up to 520); the host, already waiting for the opening's acknowledgement, took it: the
// side was chosen for a height the bubble does not have (above its element, « limited »), shown, then shrunk and grown
// again. OpenBubble sends it with its opening layout (one sending, as the engine's: switchForBubble); AsideForBubbleShown
// ends it (the strip; everything, when no bubble opened).
void ShowAside(Convo c, bool forBubble = false) {
    ParkAside(); aside.c = std::move(c); aside.on = true;
    if (forBubble) return;
    SendState(); SendThread(); SendQueue(); RefreshWaitStrip();
}
void AsideForBubbleShown(const std::string& id) {
    if (!aside.on || aside.c.data.head.id != id) return;
    if (!(bubble.open && bubble.conv == id)) { SendState(); SendThread(); SendQueue(); }   // no bubble opened on it: the page shows it now
    RefreshWaitStrip();
}
// Shows a conversation (the bubble's): the engine's (A) when it is that one; else, while A works, B « aside »; when nothing
// runs, B becomes the engine's (the agent starts for it). `then` runs once it is in place.
// E5 (review R): the click's early « selecting » and its full « select » both asked to read the same conversation from the
// disk: two readings, two openings, the agent started then stopped. One reading per conversation; the latest « then » wins.
std::string loadingConv; std::function<void()> loadingThen, loadingMissing;
// Opening time (section.hero, 150 to 167 ms for 150): a bubble opened on a click (`forBubble`) sends the conversation's
// state, thread and queue itself with its opening layout, and starts its agent once it is shown (FinishOpening). The switch
// no longer sends them first: a long thread was serialized and rendered twice, and the agent started, before the opening.
bool switchForBubble = false;
// Opening time (Q's monkey: « conversation switch / reading » 64 ms on a click on an element shown a moment before): the
// engine's conversation that leaves is kept in memory (it is the newest copy: the host saves it), the last 8 — a click on
// its element again opens it without reading the disk. Those with a message waiting are never dropped.
std::deque<std::string> keptOrder;
void ForgetKept(const std::string& id) { if (!HasQueued(id)) parked.erase(id); keptOrder.erase(std::remove(keptOrder.begin(), keptOrder.end(), id), keptOrder.end()); }
void KeepInMemory(Convo&& c) {
    const std::string id = c.data.head.id; if (id.empty() || c.data.items.empty()) return;
    parked[id] = std::move(c);
    keptOrder.erase(std::remove(keptOrder.begin(), keptOrder.end(), id), keptOrder.end()); keptOrder.push_back(id);
    for (std::size_t i = 0; keptOrder.size() > 8 && i < keptOrder.size();) {
        const std::string old = keptOrder[i];
        if (HasQueued(old) || old == bubble.conv) { ++i; continue; }
        parked.erase(old); keptOrder.erase(keptOrder.begin() + std::ptrdiff_t(i));
    }
}
void SwitchedShown(bool forBubble) {   // the engine's conversation changed: the page shows it (unless a bubble opening does)
    if (forBubble && bubble.open) { RefreshWaitStrip(); return; }
    SendState(); SendThread(); SendQueue(); RefreshWaitStrip(); MaybeStartSession();
}
void ShowConversation(const std::string& id, std::function<void()> then, std::function<void()> missing = nullptr, bool forBubble = false) {
    if (id == convo.data.head.id) {
        if (aside.on) { ParkAside(); if (!forBubble) { SendState(); SendThread(); SendQueue(); RefreshWaitStrip(); } }
        if (then) then(); if (forBubble && !bubble.open) { SendState(); SendThread(); SendQueue(); RefreshWaitStrip(); } return;
    }
    if (aside.on && aside.c.data.head.id == id) { if (then) then(); return; }
    if (auto it = parked.find(id); it != parked.end()) {
        Convo c = std::move(it->second); parked.erase(it);
        if (turn.active) { const std::string shown = id; ShowAside(std::move(c), forBubble); if (then) then(); if (forBubble) AsideForBubbleShown(shown); return; }
        UiSlow slow("conversation switch");
        ParkAside(); DisposeSession(L"another element");   // i18n-exempt: log reason
        KeepInMemory(std::move(convo)); convo = std::move(c); RebuildTurnMaps();
        if (!forBubble) SwitchedShown(false);
        if (then) then(); if (forBubble) SwitchedShown(true);
        if (HasQueued(convo.data.head.id)) ProcessQueue(); return;
    }
    if (id == loadingConv) { loadingThen = std::move(then); loadingMissing = std::move(missing); switchForBubble = forBubble; Diag(L"conversation already being read: one reading (" + W(id) + L")"); return; }   // E5   // i18n-exempt: log detail
    loadingConv = id; loadingThen = std::move(then); loadingMissing = std::move(missing); switchForBubble = forBubble;
    auto out = std::make_shared<ChatStore::Conversation>(); auto ok = std::make_shared<bool>(false);
    Ann::Run([out, ok, id] { *ok = History().Load(id, *out); },
             [out, ok, id] {
                 if (loadingConv != id) return;   // replaced by another reading meanwhile
                 auto then = std::move(loadingThen); auto missing = std::move(loadingMissing); loadingConv.clear(); loadingThen = nullptr; loadingMissing = nullptr;
                 if (!*ok || out->head.origin != site.origin) {
                     Diag(L"conversation not found: " + W(id));
                     // R6: it is forgotten (its element must not keep a frame that opens nothing)
                     anchored.erase(std::remove_if(anchored.begin(), anchored.end(), [&](const ChatStore::Header& h) { return h.id == id; }), anchored.end());
                     SyncMarks(); if (missing) missing(); return;
                 }
                 Convo c; c.data = std::move(*out); c.preambleSent = c.data.head.promptVersion == ChatPrompt::Version;
                 if (turn.active) { const bool forBubble = switchForBubble; switchForBubble = false; ShowAside(std::move(c), forBubble); if (then) then(); if (forBubble) AsideForBubbleShown(id); return; }
                 UiSlow slow("conversation switch");
                 ParkAside(); DisposeSession(L"another element"); KeepInMemory(std::move(convo)); convo = std::move(c);   // i18n-exempt: log reason
                 if (AgentOf(convo.data.head.agentId)) agentId = convo.data.head.agentId;
                 const bool forBubble = switchForBubble; switchForBubble = false;
                 RebuildTurnMaps(); if (!forBubble) SwitchedShown(false);
                 Diag(L"conversation of an element reopened: " + W(convo.data.head.id));
                 if (then) then(); if (forBubble) SwitchedShown(true);
             });
}
// A new conversation for an element (the engine's when nothing runs, else aside: its first message will wait).
std::string NewAnchoredConversation(const std::string& selector, const std::string& label, const std::string& page, const std::string& source, const std::string& key = "", bool forBubble = false) {
    auto setAnchor = [&](ChatStore::Header& h) { h.anchorSelector = selector; h.anchorKey = selector.empty() ? key : std::string(); h.anchorLabel = label; h.anchorPage = page; h.anchorSource = source; if (!label.empty() && h.title.empty()) h.title = ChatPrompt::OneLine(label, 44); };
    if (!turn.active) {
        ParkAside(); NewConversation(); setAnchor(convo.data.head); SendState(); return convo.data.head.id;
    }
    Convo c; auto& h = c.data.head; h.id = NewId("c_"); h.origin = site.origin; h.siteLabel = site.label; h.agentId = agentId; h.folder = folder; h.createdAt = h.updatedAt = BA::SystemNow();
    setAnchor(h); const std::string id = h.id; ShowAside(std::move(c), forBubble);   // forBubble: the caller opens its bubble, then AsideForBubbleShown
    return id;
}
// #128: another provider's model in a chat that has messages = a new chat (SwitchAgent, after any turn running). The
// panel's: a new conversation, as « Nouveau chat ». An element's: a new conversation on the SAME element (R6's « unreadable »
// path), shown in its open bubble; its element (image, source) goes with it. The old one stays in the history; the element
// opens its newest (FindAnchored) and shows one mark (SyncMarks).
void NewChatForAgent() {
    const ChatStore::Header was = convo.data.head;
    if (!was.Anchored()) { NewConversation(); return; }
    const std::string fresh = NewAnchoredConversation(was.anchorSelector, was.anchorLabel, was.anchorPage, was.anchorSource, was.anchorKey);
    if (auto it = anchorElements.find(was.id); it != anchorElements.end()) anchorElements[fresh] = it->second;
    if (bubble.open && bubble.conv == was.id) bubble.conv = fresh;   // same element, same place: the bubble now shows it
    Diag(L"a new conversation on the same element: " + W(fresh) + L" (was " + W(was.id) + L")");   // i18n-exempt: log detail
}
// Called by ProcessQueue: the next message waiting belongs to another conversation — it becomes the engine's.
bool SwitchEngineTo(const std::string& id) {
    Convo next; bool fromAside = false;
    if (aside.on && aside.c.data.head.id == id) { next = std::move(aside.c); aside = Aside{}; fromAside = true; }
    else if (auto it = parked.find(id); it != parked.end()) { next = std::move(it->second); parked.erase(it); }
    else return false;
    DisposeSession(L"the next element");   // i18n-exempt: log reason
    Convo old = std::move(convo); convo = std::move(next);
    if (AgentOf(convo.data.head.agentId)) agentId = convo.data.head.agentId;
    RebuildTurnMaps();
    // the screen keeps showing what it showed: the old engine's conversation stays shown « aside » if it was the one shown
    if (!fromAside && !old.data.head.id.empty() && (bubble.open ? bubble.conv == old.data.head.id : Open())) { aside.c = std::move(old); aside.on = true; }
    Diag(L"the next element's turn: conversation " + W(convo.data.head.id));
    SendState(); SendThread(); SendQueue(); RefreshWaitStrip();
    return true;
}
// C2 (review R): a conversation shown « aside » (another element's bubble opened while a turn ran) stayed aside after
// that turn: what was sent from it went into the engine's conversation. When nothing runs, it becomes the engine's —
// the same path as a queued message of another element (SwitchEngineTo).
bool TakeShownAside() {
    if (!aside.on || turn.active || aside.c.data.head.id.empty()) return false;
    const std::string id = aside.c.data.head.id;
    Diag(L"nothing runs: the conversation shown (" + W(id) + L") becomes the engine's");   // i18n-exempt: log detail
    return SwitchEngineTo(id);
}
// The bubble's element joins every message of its bubble (contract B 1.8 §19.4: the page does not list it).
// queue #63: a message queued before its element was ready (image, source) gets it when its turn starts
void AttachQueuedAnchor(Queued& q) {
    const std::string qc = convo.data.head.id; bool has = false;
    for (const auto& id : q.elements) if (const auto it = composerElements.find(id); it != composerElements.end() && it->second.anchorFor == qc) has = true;
    const auto a = anchorElements.find(qc); if (has || a == anchorElements.end()) return;
    Element e = a->second; e.id = "el" + std::to_string(++elementSeq); e.annId.clear(); e.annSite.clear(); e.token.clear(); q.elements.insert(q.elements.begin(), e.id); composerElements[e.id] = std::move(e);
}
void AddAnchorElement(std::vector<std::string>& ids) {
    if (!bubble.open) return;
    auto it = anchorElements.find(bubble.conv); if (it == anchorElements.end()) return;
    Element e = it->second; e.id = "el" + std::to_string(++elementSeq); e.annId.clear(); e.annSite.clear(); e.token.clear();
    ids.insert(ids.begin(), e.id); composerElements[e.id] = std::move(e);
}
// A permission the engine's turn waits for while another conversation is shown: said by a strip, « Voir » shows it.
void OnHiddenPermission() {
    const std::string label = convo.data.head.anchorLabel.empty() ? ChatPrompt::OneLine(convo.data.head.title, 40) : convo.data.head.anchorLabel;
    Strip("waitwork", "info", TRF(chat_wait_permission, W(Agent().name), W(label)), "showWork", TR(chat_action_show));
}
void ShowEngineWork() {
    const std::string id = convo.data.head.id, sel = convo.data.head.anchorSelector, label = convo.data.head.anchorLabel;
    auto t = ChatTab(); if (t && !sel.empty() && CommentLayout()) Query(t, L"peek", W(AnnotationHost::PeekArg(sel, true)), nullptr);   // F9: the element on screen first (soft scroll)
    ShowConversation(id, [id, sel, label, t] { if (CommentLayout()) OpenBubble(id, nullptr, sel, false, label); if (t && !sel.empty()) Query(t, L"peek", W(AnnotationHost::PeekArg("", false)), nullptr); });
}

// ---------------------------------------------------------------- the frames + icons of the page (Paper 18IJ-0)
std::string MarkState(const std::string& id) {
    if (turn.active && convo.data.head.id == id) return "working";
    if (HasQueued(id)) return "waiting";
    return "idle";
}
void SyncMarks() {
    auto t = Ann::ModeTab(); if (!t || !Ann::s.active || !Ann::s.injected) { SendCarriedFollow(); return; }
    SJ::Value list = SJ::Value::Arr(); std::set<std::string> found0;   // found0: on the page, drawn by the bubble's frame
    const auto here = ChatLocal::SiteOf(U8(t->uri));
    if (CommentLayout() && here.local) {
        if (anchoredOrigin != here.origin) { SendCarriedFollow(); RefreshAnchored(); return; }   // read first, then drawn
        const std::string page = ChatBubble::PageKey(U8(t->uri));
        std::vector<const ChatStore::Header*> all; for (const auto& h : anchored) all.push_back(&h);
        auto add = [&](const ChatStore::Header& h) { if (!h.Anchored() || !HasQueued(h.id)) return; for (auto* a : all) if (a->id == h.id) return; all.push_back(&h); };   // waiting, not saved yet
        if (aside.on) add(aside.c.data.head);
        for (const auto& p : parked) add(p.second.data.head);
        std::set<std::string> marked;   // #128: an element with several conversations (another provider = a new chat) shows one mark, its newest's (`anchored`: newest first)
        for (const auto* hp : all) { const auto& h = *hp;
            if (h.origin != here.origin || h.anchorPage != page) continue;
            if (bubble.open && bubble.conv == h.id) { found0.insert(h.id); continue; }   // D1: its bubble is open: the frame + labels, not the icon
            if (h.anchorSelector.empty()) {   // Q 6: an element in a frame / web component: no selector of the page
                // lot 1d, case 3 (Paper « Iframes · cas 3 »): inside a same-origin iframe it has its mark too, found by its key in the
                // page's frames — and found again after the iframe reloads; anything else (a web component): no mark, as before
                if (!ChatBubble::FrameKey(h.anchorKey) || !marked.insert(h.anchorKey).second) { found0.insert(h.id); continue; }
                SJ::Value o = SJ::Value::Obj(); o.Set("id", Str(h.id)); o.Set("key", Str(h.anchorKey)); o.Set("state", Str(MarkState(h.id)));
                if (MarkState(h.id) == "waiting") o.Set("waitLabel", Str(T8(I18n::Id::chat_mark_waiting)));
                list.Push(std::move(o)); continue;
            }
            if ((bubble.open && h.anchorSelector == bubble.selector) || !marked.insert(h.anchorSelector).second) { found0.insert(h.id); continue; }   // #128: its element already has its frame or its mark
            SJ::Value o = SJ::Value::Obj(); o.Set("id", Str(h.id)); o.Set("selector", Str(h.anchorSelector)); o.Set("state", Str(MarkState(h.id)));
            if (MarkState(h.id) == "waiting") o.Set("waitLabel", Str(T8(I18n::Id::chat_mark_waiting)));
            list.Push(std::move(o));
        }
    }
    auto got = [found0](const std::string& json) {
        std::set<std::string> found = found0; SJ::Value v; if (SJ::Parse(json, v) && v.IsArray()) for (const auto& i : v.items) if (i.IsString()) found.insert(i.string);
        onPage = std::move(found);   // a conversation whose element is gone stays in the chat's history (« Panneau »)
    };
    if (carried.on) {   // sauts #14: the marks, then the bubble's element, in one call (one image)
        carried.on = false; auto done = std::move(carried.done); carried.done = nullptr;
        QueryMarksFollow(t, W(SJ::Serialize(list)), carried.arg, [got, done](const std::string& json, bool found) { got(json); if (done) done(found); });
        return;
    }
    Query(t, L"cmarks", W(SJ::Serialize(list)), got);
}

// ---------------------------------------------------------------- a click in the page, in this layout
// R18 (< 100 ms from the click): the page posts a light « selecting » (seq, selector, rect) before its full « select »,
// whose description takes longer. The bubble opens on it at once — on the element's conversation, or a new one — and the
// « select » that follows (same seq) only completes it (label, image, source). A « select » that never comes leaves a
// working bubble, anchored by the selector.
// (EarlyOpen: declared with the UI thread watch, above — the opening time reads it)
std::string LabelOfSelector(const std::string& s) {
    std::string last = s; if (const auto p = s.find_last_of(" >"); p != std::string::npos) last = s.substr(p + 1);
    if (const auto c = last.find(':'); c != std::string::npos) last = last.substr(0, c);
    return ChatPrompt::OneLine(last, 60);
}
void CancelKeyboardBack() { if (bubble.hwnd && keyboardTries > 0) { KillTimer(bubble.hwnd, 0xB3); keyboardTries = 0; Diag(L"a click in the page: the keyboard stays with it"); } }   // case 3   // i18n-exempt: log detail
bool OpenEarly(const std::shared_ptr<Tab>& t, const AnnotationHost::Envelope& env) {
    CancelKeyboardBack();
    if (!t || !CommentFirst(t)) return false;   // not the chat's: CommentFirst says why in the log
    // O3 (« clic sans bulle »): the two other silent ways out say why — the full « select » that follows decides
    if (env.selector.empty()) { Diag(L"the click's « selecting » has no selector: the bubble opens at the full selection"); return false; }   // i18n-exempt: log detail
    if (Ann::NowMs() - bubble.closedAt < 400) { Diag(L"the click's « selecting » came right after the bubble closed: left to the full selection"); return false; }   // i18n-exempt: log detail
    // monkey 0.3.561 (div.plans 597 ms): a bubble open on ANOTHER element no longer waits for the full selection — the click
    // opens its element's bubble now (as TakeCommentSelection does later); a click on the open bubble's own element is left to it
    if (!ChatBubble::EarlyOpenAllowed(bubble.open, bubble.selector, env.selector)) return false;
    // Real-window monkey of 24 Nov 2026 (seed 1 #81, #101: « switch then click »): the click came while the chat panel was still on
    // screen (sliding out after « Commentaire »). Its rectangle was measured in the page as it was then (794 px wide); the page
    // widens when the panel is gone (1269 px) — the bubble was shown at the right of the narrow element, then placed again
    // below the wide one: a jump. The page area is about to change: the bubble waits for the page's first measure (as H2 6e60162).
    const bool areaMoving = Shown();
    { UiSlow slowPrep("prepare the chat"); PrepareChat(t); }
    if (bubble.open) { Diag(L"a click on another element: its bubble opens (at the click)"); ForgetUnsent(bubble.conv); }   // i18n-exempt: log detail
    const float k = Dpi() * float(Ann::s.zoom > 0 ? Ann::s.zoom : 1.0); const RECT pa = Ann::PageScreen(t);
    const RECT element{pa.left + LONG(std::lround(env.x * k)), pa.top + LONG(std::lround(env.y * k)), pa.left + LONG(std::lround((env.x + env.w) * k)), pa.top + LONG(std::lround((env.y + env.h) * k))};
    const std::string page = ChatBubble::PageKey(U8(t->uri)), label = LabelOfSelector(env.selector);
    const bool stale = k > 0 && ChatBubble::StaleViewport(env.vw, env.vh, (pa.right - pa.left) / k, (pa.bottom - pa.top) / k);   // H2 6e60162
    if (areaMoving && !stale) Diag(L"the chat panel was still on screen at the click: the bubble is shown at the page's first measure");   // i18n-exempt: log detail
    if (stale) Diag(L"the click's rectangle was measured in another viewport (" + std::to_wstring(int(env.vw)) + L"x" + std::to_wstring(int(env.vh)) + L" CSS px, the page area is " +
                    std::to_wstring(int((pa.right - pa.left) / k)) + L"x" + std::to_wstring(int((pa.bottom - pa.top) / k)) + L"): the bubble is shown at the page's first measure");   // i18n-exempt: log detail
    early = EarlyOpen{true, env.serial, "", Ann::NowMs()}; UiWatchStart();
    Diag(L"the click's « selecting » " + std::to_wstring(env.serial) + L": " + W(env.selector) + L" (" + std::to_wstring(int(env.w)) + L"x" + std::to_wstring(int(env.h)) + L")" +
         (env.px >= 0 ? L" clicked at " + std::to_wstring(int(env.px)) + L"," + std::to_wstring(int(env.py)) : std::wstring()));   // monkey: what the page sent   // i18n-exempt: log detail
    if (env.at > 0) { FILETIME ft; GetSystemTimeAsFileTime(&ft); ULARGE_INTEGER u{}; u.LowPart = ft.dwLowDateTime; u.HighPart = ft.dwHighDateTime;   // R18: the click (page clock) -> here
        const double now = double(u.QuadPart / 10000ULL) - 11644473600000.0; early.clickLag = std::max(0.0, now - env.at); Diag(L"the click's « selecting » reached the host " + Ann::Ms(early.clickLag) + L" ms after the click"); }
    if (const auto* hp = FindAnchored(page, env.selector, "")) {   // its conversation (saved, or only in memory: F6)
        const auto& h = *hp; const std::string id = h.id, l = h.anchorLabel.empty() ? label : h.anchorLabel; early.conv = id;
        const bool hold = stale || areaMoving;
        ShowConversation(id, [id, element, l, hold] { OpenBubble(id, &element, ShownSelector(id), false, l); if (bubble.open && bubble.conv == id) bubble.holdForMeasure = hold; }, nullptr, true);   // opening time: one sending, with the opening
        Diag(L"bubble opened on the click (selecting " + std::to_wstring(env.serial) + L"), the element's conversation");
        return true;
    }
    std::string id; { UiSlow slowNew("new conversation"); id = NewAnchoredConversation(env.selector, label, page, "", "", true); } early.conv = id;
    OpenBubble(id, &element, env.selector, false, label); if (bubble.open && bubble.conv == id) bubble.holdForMeasure = stale || areaMoving;
    AsideForBubbleShown(id);   // lot 1b: one sending, with the opening
    Diag(L"bubble opened on the click (selecting " + std::to_wstring(env.serial) + L")");
    return true;
}
bool TakeCommentSelection(const std::shared_ptr<Tab>& t, std::uint64_t serial, bool captureImpossible) {
    UiSlow slow("full selection");
    CancelKeyboardBack();
    PrepareChat(t);
    if (early.on && early.seq == Ann::s.sel.seq && bubble.open && bubble.conv == early.conv) {   // R18: the bubble is already open: completed
        early.on = false;
        // A click = the element clicked, always (monkey seed 1 step 5: a.btn-primary clicked, a bubble on section.hero). The
        // full selection never moves the bubble to another element: if it names another one, the clicked one stays (logged);
        // it only says whether the click's selector is a safe one (E1: else the element itself is followed).
        const auto& tq = Ann::s.pending.target;
        const bool same = bubble.selector.empty() || tq.selector == bubble.selector;
        if (!same) Diag(L"the full selection names " + W(tq.selector) + L", not the clicked one (" + W(bubble.selector) + L"): the bubble stays on the clicked element");   // i18n-exempt: log detail
        else if (!bubble.selector.empty() && !(Ann::s.sel.frameKind == "main" && tq.shadowPath.empty() && tq.selectorUnique)) {
            Diag(L"the click's selector is not a safe one (frame, shadow or not unique): the bubble follows the element itself");   // i18n-exempt: log detail
            bubble.selector.clear(); FollowBubbleElement(true);
        }
        const auto& tg = Ann::s.pending.target; const std::string label = same ? (tg.path.empty() ? tg.tag : tg.path.back()) : std::string();
        if (!label.empty() && label != bubble.label) {
            bubble.label = label;
            for (auto* h : {&convo.data.head, aside.on ? &aside.c.data.head : nullptr}) if (h && h->id == early.conv) { h->anchorLabel = label; if (!SentConvo(h == &convo.data.head ? convo : aside.c)) h->title = ChatPrompt::OneLine(label, 44); }
            if (panelReady) SendLayout(false);
        }
        if (same && anchorElements.find(early.conv) == anchorElements.end()) { Element e = ElementFromMode(serial); e.captureDone = captureImpossible; e.anchorFor = early.conv; aiming[serial] = std::move(e); QuerySource(t, serial); }
        Diag(L"the click's full selection completes the bubble (" + Ann::Ms(Ann::NowMs() - early.at) + L" ms after it opened)");
        return true;
    }
    early.on = false;
    const auto& tgt = Ann::s.pending.target;
    const std::string sel = Ann::s.sel.frameKind == "main" && tgt.shadowPath.empty() && tgt.selectorUnique ? tgt.selector : std::string();
    const std::string page = ChatBubble::PageKey(U8(t->uri));
    const std::string label = tgt.path.empty() ? tgt.tag : tgt.path.back();
    const RECT element = ToScreen(Ann::s.sel.target.rect.x, Ann::s.sel.target.rect.y, Ann::s.sel.target.rect.width, Ann::s.sel.target.rect.height, Ann::s.sel.target.viewport.width);
    const ChatStore::Header* existing = nullptr;
    if (!sel.empty()) existing = FindAnchored(page, sel, "");   // saved, or only in memory (F6)
    // Q 6 (E1): no safe selector (iframe, web component): its conversation is found again by its key
    const std::string key = sel.empty() ? ChatBubble::UnsafeAnchorKey(Ann::s.sel.frameKind, tgt.selector, tgt.shadowPath) : std::string();
    if (!existing && !key.empty()) existing = FindAnchored(page, "", key);
    for (const Convo* mem : {&convo, aside.on ? &aside.c : nullptr}) if (!existing && mem && !key.empty() && mem->data.head.anchorKey == key && mem->data.head.anchorPage == page && SentConvo(*mem)) existing = &mem->data.head;
    if (existing) {   // its conversation: the bubble opens on it again
        const std::string id = existing->id, s = existing->anchorSelector, l = existing->anchorLabel;
        if (bubble.open && bubble.conv == id) { BubbleBack(L"a click on its element"); EnsureOnScreen(L"a click on its element"); Diag(L"bubble opened on " + W(bubble.label) + L" for conversation " + W(id) + L" (was open: shown, in front)"); return true; }   // already open: shown (hidden by another application meanwhile)   // i18n-exempt: log detail
        if (anchorElements.find(id) == anchorElements.end()) { Element e = ElementFromMode(serial); e.captureDone = captureImpossible; e.anchorFor = id; aiming[serial] = std::move(e); QuerySource(t, serial); }
        const std::string page2 = page;
        ShowConversation(id, [id, element, s, l] { OpenBubble(id, &element, s, s.empty(), l); },   // Q 6: no selector — the element itself is followed
                         [id, element, s, l, page2, serial] {   // R6: unreadable — a new conversation for the element, in its bubble
                             const std::string fresh = NewAnchoredConversation(s, l, page2, "");
                             for (auto& a : aiming) if (a.first == serial && a.second.anchorFor == id) a.second.anchorFor = fresh;
                             if (auto it = anchorElements.find(id); it != anchorElements.end()) { anchorElements[fresh] = it->second; anchorElements.erase(it); }
                             OpenBubble(fresh, &element, s, s.empty(), l);
                         });
        return true;
    }
    // Q pass 1, defect 1 (the user's journey): a click on another element while a bubble is open opens THAT element's bubble
    // (before: it only closed the open one, 3 times out of 4 nothing opened). Only a click right after a close does nothing.
    if (!bubble.open && Ann::NowMs() - bubble.closedAt < 400) { Diag(L"a click right after the bubble closed: nothing opened"); return true; }   // i18n-exempt: log detail
    // O3 (« clic sans bulle », monkey 0.3.611 #116: the old note opened instead of a bubble): in Commentaire a click on an
    // element of a local page is ALWAYS the chat's. The panel's limit of 10 chips being aimed (R35) is not this layout's: a
    // bubble's element is not a chip. Declining here sent the click to the note panel — nothing declines any more.
    if (bubble.open) { Diag(L"a click on another element: its bubble opens"); ForgetUnsent(bubble.conv); }   // i18n-exempt: log detail
    const std::string id = NewAnchoredConversation(sel, label, page, "", key, true);
    Element e = ElementFromMode(serial); e.captureDone = captureImpossible; e.anchorFor = id; aiming[serial] = std::move(e); QuerySource(t, serial);
    OpenBubble(id, &element, sel, sel.empty(), label);
    AsideForBubbleShown(id);   // lot 1b: one sending, with the opening
    return true;
}
// MaybeAttach: the bubble's own element (image, source) is kept for its messages, never a chip of the composer.
// A message sent from the bubble before its element was ready (image, source still coming): it leaves once it is.
struct HeldSend { bool on = false; std::string conv, text; std::vector<std::string> els, atts; double at = 0; } held;
void SendOrQueue(const std::string& text, const std::vector<std::string>& els, const std::vector<std::string>& atts);
bool HeldFor(const std::string& conv, std::string& text) { if (!held.on || held.conv != conv) return false; text = held.text; return true; }
void CancelHeld() { if (!held.on) return; if (post) KillTimer(post, HeldTimer); held = HeldSend{}; Diag(L"the held message was cancelled"); SendQueue(); }   // i18n-exempt: log detail
bool HoldForAnchor(const std::string& text, const std::vector<std::string>& els, const std::vector<std::string>& atts) {
    if (!bubble.open || anchorElements.count(bubble.conv)) return false;
    // queue #63 (monkey seed 3): another element's turn runs — the message waits anyway: queued at once, visible in its bubble;
    // its element is attached when its turn starts (ProcessQueue)
    if (turn.active) return false;
    bool aimingIt = false; for (const auto& a : aiming) aimingIt = aimingIt || a.second.anchorFor == bubble.conv;
    if (!aimingIt) return false;
    if (held.on) ReleaseHeld();   // M14: a second send — the first one leaves now (it was erased)
    held = HeldSend{true, bubble.conv, text, els, atts, Ann::NowMs()};
    if (post) SetTimer(post, HeldTimer, 2000, nullptr);   // M14: never forever — 2 s, then without the element's image
    Diag(L"message held until the bubble's element is ready");
    SendQueue();   // queue #70: shown as waiting in its bubble while held
    return true;
}
void ReleaseHeld() {
    if (post) KillTimer(post, HeldTimer);
    if (!held.on) return;
    HeldSend h = std::move(held); held = HeldSend{};
    if (auto it = anchorElements.find(h.conv); it != anchorElements.end()) {
        Element e = it->second; e.id = "el" + std::to_string(++elementSeq); h.els.insert(h.els.begin(), e.id); composerElements[e.id] = std::move(e);
    }
    SendOrQueue(h.text, h.els, h.atts);
    SendQueue();
}
bool KeepAnchorElement(Element& e) {
    if (e.anchorFor.empty()) return false;
    const std::string id = e.anchorFor;
    for (auto* h : {&convo.data.head, aside.on ? &aside.c.data.head : nullptr}) if (h && h->id == id && h->anchorSource.empty() && e.source.known) { h->anchorSource = e.source.Display(); if (h->source.empty()) h->source = e.source.Display(); }
    Diag(L"the bubble's element is ready: " + W(e.label) + (e.png.empty() ? L", no image" : L", image " + std::to_wstring(e.png.size()) + L" bytes"));
    anchorElements[id] = std::move(e);
    if (held.on && held.conv == id) ReleaseHeld();
    return true;
}

// ---------------------------------------------------------------- the layout switch of the band (Paper 1AYP-0)
void SwitchLayout(bool comment) {
    const bool was = CommentLayout();
    ModelReadBusy();   // « Ton agent » × #128 v2: the warm bubble's page / the panel comes — no model read before it is calm
    if (!comment) ForgetUnsent(convo.data.head.id);   // M6: the panel never shows an element's unsent conversation
    if (comment != was) { projects.layout = comment ? "comment" : "panel"; SaveProjects(); Diag(comment ? L"layout: Commentaire (a bubble on the element)" : L"layout: Panneau (the chat at the right)"); }
    if (comment) {
        if (Ann::s.paused) Ann::SetSelecting(true);   // the switch of V1.4 is a panel thing: the selection is how comments start
        if (Open()) ClosePanel();
        Ann::Announce(TR(chat_layout_comment_on));
    } else {
        CloseBubble(false); CoolBubble();   // R34: the bubble is gone (open or warm) before the panel takes the page
        if (!Open()) OpenPanel(); else if (panelReady) { SendLayout(false); SendThread(); }
    }
    SyncChromeBits(); SyncMarks();
    if (comment) WarmBubble();   // R18 (after the panel's slide: FinishClose warms it if the panel is still on screen)
    SettingsChanged();   // Réglages › Annotations « S'ouvre en » follows the band (one source of truth)
}

} // namespace Chat
