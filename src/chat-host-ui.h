#pragma once
// Chat intégré — the panel (open / close / layout), the picker, the folder, the history and the panel's messages
// (included by src/chat-host.h; see its header for the whole picture).
namespace Chat {

void OpenPanel(); void ClosePanel(); void NewConversation(); void MaybeStartSession(); void SendHistory(const std::string& query);
// Keyboard focus back to the page of the chat. Never through the host's FocusPage(): its Check() treats a refusal of
// MoveFocus as fatal (it stops the whole browser), and WebView2 does refuse while a modal owns the window.
void FocusChatPage() {
    auto t = ChatTab(); if (!t || t->closed || !t->controller.p || halted || t != Active() || !PageShown(*t)) return;
    if (GetForegroundWindow() != window || !IsWindowEnabled(window)) return;
    SetFocus(window); t->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);   // result ignored on purpose
}

// ---------------------------------------------------------------- images
// A PNG data: URL of at most maxW x maxH from any image WIC can read (the chip's thumbnail; contract B: <= 256 KiB).
std::string ThumbDataUrl(const std::string& bytes, unsigned maxW = 192, unsigned maxH = 128) {
    namespace D = AnnotationCapture::detail; D::Com com; D::Ptr<IWICImagingFactory> wic; if (!D::Factory(wic)) return "";
    D::Ptr<IStream> in; in.p = SHCreateMemStream(reinterpret_cast<const BYTE*>(bytes.data()), UINT(bytes.size())); if (!in.p) return "";
    D::Ptr<IWICBitmapDecoder> dec; D::Ptr<IWICBitmapFrameDecode> frame; UINT w = 0, h = 0;
    if (FAILED(wic->CreateDecoderFromStream(in.p, nullptr, WICDecodeMetadataCacheOnDemand, &dec.p)) || FAILED(dec->GetFrame(0, &frame.p)) || FAILED(frame->GetSize(&w, &h)) || !w || !h || w > 20000 || h > 20000) return "";
    const double k = std::min(1.0, std::min(double(maxW) / w, double(maxH) / h)); const UINT tw = std::max<UINT>(1, UINT(std::lround(w * k))), th = std::max<UINT>(1, UINT(std::lround(h * k)));
    D::Ptr<IWICFormatConverter> conv; if (FAILED(wic->CreateFormatConverter(&conv.p)) || FAILED(conv->Initialize(frame.p, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return "";
    D::Ptr<IWICBitmapScaler> scaler; if (FAILED(wic->CreateBitmapScaler(&scaler.p)) || FAILED(scaler->Initialize(conv.p, tw, th, WICBitmapInterpolationModeFant))) return "";
    std::string png; if (!D::Encode(wic.p, scaler.p, png) || png.size() > 180 * 1024) return "";
    return "data:image/png;base64," + Base64(png);
}

// ---------------------------------------------------------------- the page (queries through the mode's script)
void Query(const std::shared_ptr<Tab>& t, const std::wstring& what, const std::wstring& arg, std::function<void(const std::string&)> done) {
    if (!t || !t->view.p || t->closed || !Ann::s.active || Ann::ModeTab() != t || !Ann::s.injected) { if (done) done(""); return; }
    auto cb = Callback<ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR>([done](HRESULT hr, LPCWSTR result) -> HRESULT {
        std::string out; if (SUCCEEDED(hr) && result) { SJ::Value v; if (SJ::Parse(U8(result), v) && v.IsString()) out = v.string; }
        if (done) done(out); return S_OK; });
    if (FAILED(t->view->ExecuteScript(AUI::PageQuery(W(Ann::s.nonce), what, arg).c_str(), cb)) && done) done("");
    cb->Release();
}
// Sauts #14 (Fix's audit): the conversation marks and the bubble's element (« follow ») in ONE call of the page script — two
// calls are two tasks of the page, and an image could be drawn between them: at a close the element had neither its bubble's
// frame nor its mark (a blink); at an opening the old element lost its frame before its mark came. The marks first, then the
// follow (the frame drawn with the marks of the same image: R27's single contour). `done(marksJson, followFound)`.
void QueryMarksFollow(const std::shared_ptr<Tab>& t, const std::wstring& marksJson, const std::wstring& followJson, std::function<void(const std::string&, bool)> done) {
    if (!t || !t->view.p || t->closed || !Ann::s.active || Ann::ModeTab() != t || !Ann::s.injected) { if (done) done("", false); return; }
    const std::wstring js = L"(function(){try{var h=window[Symbol.for('browser.annotation')];if(h&&h.nonce==='" + W(Ann::s.nonce) + L"'){var m=h.cmd('cmarks'," + marksJson +
        L")||[];var f=!!h.cmd('follow'," + followJson + L");return JSON.stringify({m:m,f:f});}}catch(e){}return '';})()";
    auto cb = Callback<ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR>([done](HRESULT hr, LPCWSTR result) -> HRESULT {
        std::string marks; bool found = false;
        if (SUCCEEDED(hr) && result) { SJ::Value v, o; if (SJ::Parse(U8(result), v) && v.IsString() && SJ::Parse(v.string, o) && o.IsObject()) {
            if (const auto* m = o.Get("m")) marks = SJ::Serialize(*m);
            if (const auto* f = o.Get("f"); f && f->IsBool()) found = f->boolean; } }
        if (done) done(marks, found); return S_OK; });
    if (FAILED(t->view->ExecuteScript(js.c_str(), cb)) && done) done("", false);
    cb->Release();
}
// state: "working" (Paper 6.10: « ⟳ titre - modèle » above the element), "done" (6.11: frame + check), "clear".
void ApplyMark(const char* state, const std::string& selector) {
    auto t = ChatTab(); if (!t || t != Ann::ModeTab()) return;
    if (CommentLayout() && strcmp(state, "show") != 0) { SyncMarks(); return; }   // Mode Commentaire: the conversations' own frames + icons say it
    SJ::Value a = SJ::Value::Obj(); a.Set("state", Str(std::string(state))); a.Set("selector", Str(selector));
    a.Set("title", Str(ChatPrompt::OneLine(convo.data.head.title.empty() ? T8(I18n::Id::chat_title_new) : convo.data.head.title, 32))); a.Set("sub", Str(LabelOf(Acp::FindModelOption(agentInfo[agentId].options), agentId)));
    const std::string what = state;
    Query(t, L"mark", W(SJ::Serialize(a)), [what](const std::string& r) { if (what != "clear") Diag(L"mark « " + W(what) + L" » on the element: " + (r == "true" ? L"found" : L"not found (no mark)")); });
}
// After a turn that changed files: the page must show them. A dev server that reloads by itself (HMR client in the
// page, or a navigation that already happened during the turn) is left alone; otherwise the chat reloads the page.
// M3 (review R): a turn that changed only CSS glides the values in place, no reload — nothing re-armed the page, so the
// « en cours » mark stayed, spinning. The transition says how it ended: a glide puts the « done » mark (a reload keeps the
// usual re-arming path, which puts it).
ChatTransition::Done GlidedDone() {
    const std::string sel = doneMarkSelector;
    return [sel](ChatTransition::Outcome o) {
        if (o != ChatTransition::Outcome::Glided) return;
        if (!sel.empty()) ApplyMark("done", sel); else ApplyMark("clear", "");
        Diag(L"the page glided its new values (no reload): mark « done »");   // i18n-exempt: log detail
    };
}
void AfterTurnPage(const std::vector<std::string>& paths) {   // R36: the files the turn changed (relative, « / »)
    const bool changed = !paths.empty();
    auto t = ChatTab(); if (!t || t->closed || !t->view.p) return;
    if (!changed) { ApplyMark("clear", ""); return; }
    if (ChatLocal::SiteOf(U8(t->uri)).origin != site.origin) return;   // the tab went elsewhere: nothing to reload
    if (t->navStamp != turnNavStamp || rearmOwed) { Diag(L"page already reloaded during the turn (dev server): no reload"); if (!rearmOwed && !doneMarkSelector.empty()) ApplyMark("done", doneMarkSelector); return; }
    std::weak_ptr<Tab> weak = t;
    auto cb = Callback<ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR>([weak, paths](HRESULT hr, LPCWSTR result) -> HRESULT {
        auto tab = weak.lock(); if (!tab || tab->closed || !tab->view.p) return S_OK;
        const bool hmr = SUCCEEDED(hr) && result && wcscmp(result, L"true") == 0;
        if (hmr) { Diag(L"dev server with hot reload detected: no reload"); if (post) SetTimer(post, MarkTimer, 700, nullptr); }
        else { Diag(L"files changed and no dev server reload: the page shows them (transition)"); 
#if CHAT_HAS_TRANSITION
            ChatTransition::Reload(tab->controller.p, tab->view.p, paths, motion.ReducedMotion(), GlidedDone());   // R36 (H2); M3: a glide marks « done »
#else
            tab->view->Reload();
#endif
        }
        return S_OK; });
    const wchar_t* probe = L"(function(){try{return !!(document.querySelector('script[src*=\"/@vite/client\"],script[src*=\"webpack-dev-server\"],script[src*=\"/_next/static/chunks/webpack\"],astro-dev-toolbar')"
                           L"||window.__vite_plugin_react_preamble_installed__||window.webpackHotUpdate||window.__webpack_hash__||window.__NEXT_DATA__||window.$RefreshReg$)}catch(e){return false}})()";
#if CHAT_HAS_TRANSITION
    if (FAILED(t->view->ExecuteScript(probe, cb))) ChatTransition::Reload(t->controller.p, t->view.p, paths, motion.ReducedMotion(), GlidedDone());   // R36 (H2); M3
#else
    if (FAILED(t->view->ExecuteScript(probe, cb))) t->view->Reload();
#endif
    cb->Release();
}
void DoRearm() {
    if (post) KillTimer(post, RearmTimer);
    if (!rearmOwed) return; rearmOwed = false; rearmTries = 0;
    auto t = ChatTab(); if (!t || t != Ann::ModeTab() || !Ann::s.active) return;
    if (ChatLocal::SiteOf(U8(t->uri)).origin != site.origin) { Ann::Exit(L"navigation"); return; }   // another site: the mode (and the panel) end, as before
    Ann::Rearm(t, [](bool ok) {
        if (!ok) return;
        if (CommentLayout()) { ScriptReady(); return; }   // D1: the marks, and the open bubble's element WITH its frame + labels (a bare follow lost them)
        if (turn.active && !turn.markSelector.empty()) ApplyMark("working", turn.markSelector);
        else if (!doneMarkSelector.empty()) ApplyMark("done", doneMarkSelector);
    });
}

// ---------------------------------------------------------------- aiming from the chat
Element ElementFromMode(std::uint64_t serial) {
    Element e; e.id = "el" + std::to_string(++elementSeq); e.serial = serial; e.sel = Ann::s.sel; e.pending = Ann::s.pending; const auto& t = e.pending.target;
    e.label = t.path.empty() ? t.tag : t.path.back(); e.selector = t.selector;
    std::string type; for (const auto& a : t.attributes) if (a.name == "type") type = a.value;
    e.kind = ChatPrompt::KindOf(t.tag, t.role, type);
    e.text = ChatPrompt::OneLine(t.selectionText ? *t.selectionText : (t.text.empty() ? t.accessibleName : t.text), 120); e.hint = ChatPrompt::OneLine(e.text, 40);
    return e;
}
void ResolveElementSource(Element& e) {
    if (folder.empty()) return;
    e.nearest = {};
    e.source = ChatPrompt::ResolveSource(e.rawSource, U8(folder), [](const std::string& abs) { const DWORD a = GetFileAttributesW(W(abs).c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }, &e.nearest);
}
void MaybeAttach(std::uint64_t serial) {
    auto it = aiming.find(serial); if (it == aiming.end() || !it->second.captureDone || !it->second.sourceDone) return;
    Element e = std::move(it->second); aiming.erase(it); const std::string id = e.id;
    if (KeepAnchorElement(e)) return;   // Mode Commentaire: the bubble's element (contract B 1.8 §19.4: no element.attached)
    Diag(L"element aimed: " + W(e.label) + (e.source.known ? L" — source " + W(e.source.Full()) + L" (" + W(e.source.from) + L")" : e.nearest.known ? L" — no source of its own (nearest ancestor " + W(e.nearest.Full()) + L")" : L" — no source") + (e.png.empty() ? L", no image" : L", image " + std::to_wstring(e.png.size()) + L" bytes"));
    if (convo.data.head.source.empty() && e.source.known && convo.data.items.empty()) { convo.data.head.source = e.source.Display(); SendState(); }
    SJ::Value m = SJ::Value::Obj(); m.Set("element", ElementRef(e)); composerElements[id] = std::move(e); Send("element.attached", std::move(m));
    {   SJ::Value p = SJ::Value::Obj(); p.Set("active", SJ::Value::Bool(picking && !Ann::s.paused)); Send("pick.state", std::move(p)); }
    if (Open() && panelReady) { SJ::Value f = SJ::Value::Obj(); f.Set("target", Str(std::string("composer"))); Send("focus", std::move(f)); view.Focus(); Diag(L"chip added: the caret goes to the composer"); }
}
void QuerySource(const std::shared_ptr<Tab>& t, std::uint64_t serial) {
    Query(t, L"source", L"null", [serial](const std::string& json) {
        auto it = aiming.find(serial); if (it == aiming.end()) return;
        auto& e = it->second;
        if (!json.empty() && ChatPrompt::ParsePageSource(json, e.rawSource)) { e.components = e.rawSource.components; ResolveElementSource(e); }
        e.sourceDone = true; MaybeAttach(serial);
    });
}
void TakeImage(std::uint64_t serial, const std::string& png, double scale, const std::string& crop) {
    auto it = aiming.find(serial); if (it == aiming.end()) return;
    it->second.png = png; it->second.shotScale = scale; it->second.shotCrop = crop;
    auto thumb = std::make_shared<std::string>(); auto copy = std::make_shared<std::string>(png);
    Ann::Run([thumb, copy] { *thumb = ThumbDataUrl(*copy); }, [thumb, serial] { if (auto e = aiming.find(serial); e != aiming.end()) { e->second.thumb = *thumb; e->second.captureDone = true; MaybeAttach(serial); } });
}
void OnSelection(const std::shared_ptr<Tab>& t, std::uint64_t serial, bool captureImpossible) {
    Element e = ElementFromMode(serial); e.captureDone = captureImpossible; aiming[serial] = std::move(e);
    if (!doneMarkSelector.empty()) { doneMarkSelector.clear(); ApplyMark("clear", ""); }
    QuerySource(t, serial);
}
bool OnCaptured(std::uint64_t serial, const AnnotationCapture::Result& r) {
    auto it = aiming.find(serial); if (it == aiming.end()) return false;
    if (r.ok && !r.png.empty()) TakeImage(serial, r.png, r.scale, r.crop); else { it->second.captureDone = true; MaybeAttach(serial); }
    return true;
}
// Lot R (decision A, 2026-11-24): the chat is on wherever the mode is — a local project, a local file (its folder is
// its site: ChatLocal::SiteOf) and a private window too (what it keeps there is erased with the window: ChatRoot).
bool AskAvailable(const std::shared_ptr<Tab>& t) { return t && ChatLocal::SiteOf(U8(t->uri)).local && (!privateWindow || !ChatRoot().empty()); }
// In the annotation mode a click on an element ALWAYS goes to the chat (lot R: the note panel is gone) — in « Panneau »
// the panel opens if it is closed, the element becomes a chip, the caret goes to the composer (once the chip is there);
// in « Commentaire » a bubble opens on the element. False (nothing opens, the mode says why in the log): the chat
// cannot open, or 10 elements already in the composer.
bool CommentFirst(const std::shared_ptr<Tab>& t) {
    const bool ok = AskAvailable(t) && !halted && !Ann::s.paused && CommentLayout();
    // monkey 0.3.611 #116 (the note opened instead of a bubble, nothing said): in Commentaire, why a click is not the chat's
    if (!ok && CommentLayout()) Diag(std::wstring(L"a click in Commentaire is not the chat's (") + (!AskAvailable(t) ? L"not a local page" : halted ? L"halted" : L"selection paused") + L")");   // i18n-exempt: log detail
    return ok;
}
// Lot R (validated by the owner, 2026-11-24): « Panneau » holds 10 elements at most. An 11th click adds nothing — no
// frame, no shot, no chip — and the neutral strip above the composer says why for 4 s (again at each extra click).
inline constexpr std::size_t ComposerMax = 10; inline constexpr UINT LimitStripMs = 4000;
bool ComposerFull() { return !CommentLayout() && composerElements.size() + aiming.size() >= ComposerMax; }
void SayComposerFull() {
    Strip("limit", "neutral", TR(chat_strip_limit));
    if (post) SetTimer(post, LimitTimer, LimitStripMs, nullptr);
    Diag(L"an element beyond the 10 of the composer was clicked: nothing added, the strip says why");
}
bool TakeSelection(const std::shared_ptr<Tab>& t, std::uint64_t serial, bool captureImpossible) {
    if (!AskAvailable(t) || halted || Ann::s.paused) return false;
    if (CommentLayout()) return TakeCommentSelection(t, serial, captureImpossible);   // Mode Commentaire: a bubble on the element
    if (composerElements.size() + aiming.size() >= ComposerMax) { if (!Open()) OpenPanel(); SayComposerFull(); return false; }   // the panel was closed on its 10 elements: it comes back to say why
    if (!Open()) { OpenPanel(); if (!Open()) return false; Diag(L"a click on an element opens the chat"); }
    OnSelection(t, serial, captureImpossible);
    return true;
}
// ---------------------------------------------------------------- site -> folder
void LoadProjects() {
    if (projectsLoaded) return;
    projects = ChatStore::Projects::Load(ProjectsFile()); projectsLoaded = true;
    // a private window starts from the layout chosen last in the normal windows (a preference, not a trace of the
    // browsing); what it then remembers stays in its own folder
    if (privateWindow && projects.layout.empty()) projects.layout = ChatStore::Projects::Load(Ann::DataRoot() + L"\\annotations-chat\\projects.json").layout;
}
void SaveProjects() {
    auto copy = std::make_shared<ChatStore::Projects>(projects); const std::wstring file = ProjectsFile();
    Ann::Run([copy, file] { ChatStore::EnsureDir(file.substr(0, file.find_last_of(L'\\'))); copy->Save(file); }, nullptr);
}
void RememberChoices() {
    if (site.origin.empty() || folder.empty()) return;
    auto& p = projects.sites[site.origin]; p.folder = folder; p.chosen = folderChosen; p.instead = folderChosen ? folderInstead : std::wstring(); p.agentId = agentId; p.usedAt = BA::SystemNow(); SaveProjects();
}
// `byUser`: picked in the Windows dialog or confirmed with « Utiliser » (kept until the user changes it); false: found
// by the detection, sure enough to be used without asking (replaced if the site is later served from elsewhere).
void SetFolder(const std::wstring& path, bool byUser = true) {
    const std::wstring dir = ChatFolder::detail::Trim(path);
    if (dir.empty() || !ChatFolder::detail::IsDir(dir) || ChatFolder::detail::Refused(dir)) { Problem p; p.title = TR(chat_err_folder_title); p.message = TR(chat_err_folder); p.retry = false; SendError(p, "", "composer", false); return; }
    if (dir != folder) DisposeSession(L"project folder changed");   // i18n-exempt: log reason
    // the user's own choice is kept even against a sure detection: what the detection proposed at that moment is
    // remembered, so the question does not come back at every opening while the server stays where it is
    folderInstead = byUser && ChatFolder::detail::Fold(suggestion.folder) != ChatFolder::detail::Fold(dir) ? suggestion.folder : std::wstring();
    // SEC-08: the mode remembered for this site was chosen for its folder: another folder starts in « Demander » again
    if (auto it = projects.sites.find(site.origin); it != projects.sites.end() && !it->second.folder.empty() && ChatFolder::detail::Fold(it->second.folder) != ChatFolder::detail::Fold(dir) && !it->second.mode.empty()) {
        Diag(L"another folder for " + W(site.origin) + L": its remembered mode « " + W(it->second.mode) + L" » is not carried over");   // i18n-exempt: log detail
        it->second.mode.clear();
    }
    folder = dir; folderChosen = byUser; folderAsk = false; RememberChoices();
    for (auto& e : composerElements) ResolveElementSource(e.second);
    convo.data.head.folder = folder;
    Diag(L"site " + W(site.origin) + L" linked to " + folder);
    SendState(); MaybeStartSession();
}
// The detection decided (contract B 1.4). Sure, and the page's own file marks agree: the folder is used at once, no
// screen. Anything else: « Où est le code de ce site ? » with the folder found, if any, as a suggestion.
void FolderDecided(bool sure, const std::wstring& doubt) {
    const bool same = !folder.empty() && ChatFolder::detail::Fold(folder) == ChatFolder::detail::Fold(suggestion.folder);
    if (!folder.empty()) {   // a folder remembered for this site: only a sure detection of ANOTHER folder says something
        if (same || (!sure && suggestion.folder.empty())) return;
        if (turn.active) return;
        if (!sure) {   // SEC-08: an unsure detection that names ANOTHER folder: asked, never kept without a word (unless the user already chose against it)
            if (folderChosen && !folderInstead.empty() && ChatFolder::detail::Fold(folderInstead) == ChatFolder::detail::Fold(suggestion.folder)) return;
            Diag(L"the site may now be served from " + suggestion.folder + L", not from its folder (" + folder + L"): asking"); folder.clear(); folderAsk = true; DisposeSession(L"project folder to confirm"); SendState(); return;   // i18n-exempt: log reason
        }
        if (folderChosen && !folderInstead.empty() && ChatFolder::detail::Fold(folderInstead) == ChatFolder::detail::Fold(suggestion.folder)) return;   // the user already chose against this very folder
        if (folderChosen) { Diag(L"the site is now served from " + suggestion.folder + L", not from the folder chosen for it (" + folder + L"): asking"); folder.clear(); folderAsk = true; DisposeSession(L"project folder to confirm"); SendState(); return; }   // i18n-exempt: log reason
        Diag(L"the site is now served from another folder: " + suggestion.folder + L" (was " + folder + L")");
        if (!convo.data.items.empty()) NewConversation();
        SetFolder(suggestion.folder, false); return;
    }
    if (sure) { Diag(L"folder used without asking (sure): " + suggestion.folder); SetFolder(suggestion.folder, false); return; }
    folderAsk = true; Diag(L"folder to confirm: " + (doubt.empty() ? std::wstring(L"nothing found") : doubt)); SendState();
}
bool EnsurePost();
// « Cette page ne semble pas venir de <dossier> » — in the thread, once per folder and conversation, with « Choisir le
// bon dossier » (the Windows picker). The page's files are not in the folder the chat works in.
std::wstring mismatchShownFor;
void ShowFolderMismatch() {
    if (folder.empty()) return;
    const std::wstring key = ChatFolder::detail::Fold(folder) + L"|" + W(convo.data.head.id);
    if (mismatchShownFor == key) return;
    mismatchShownFor = key;
    Diag(L"the page does not seem to come from the chat's folder (" + folder + L"): card shown");   // i18n-exempt: log detail
    Problem p; p.title = TRF(chat_folder_mismatch, ChatFolder::Name(folder)); p.message = TR(chat_folder_mismatch_hint); p.retry = false; p.chooseFolder = true;
    SendError(p, "", "thread", false);
}
// What the page says about a folder: its debug marks (Astro, React) and the files it is served from.
struct FolderVerdict { ChatPrompt::Marks marks = ChatPrompt::Marks::None; ChatFolder::Served served = ChatFolder::Served::None; std::size_t named = 0, files = 0; };
inline FolderVerdict VerdictFor(const std::vector<std::string>& marks, const std::vector<std::string>& served, const std::wstring& dir) {
    FolderVerdict v; if (dir.empty()) return v;
    v.marks = ChatPrompt::MarksInFolder(marks, U8(dir), [](const std::string& p) { const DWORD a = GetFileAttributesW(W(p).c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); });
    v.served = ChatFolder::ServedInFolder(served, dir); v.named = marks.size(); v.files = ChatFolder::ServedFiles(served).size();
    return v;
}
inline bool Verified(const FolderVerdict& v) { return v.marks != ChatPrompt::Marks::Outside && v.served == ChatFolder::Served::Inside; }
inline bool Against(const FolderVerdict& v) { return v.marks == ChatPrompt::Marks::Outside || v.served == ChatFolder::Served::Outside; }
// Asks the page for its marks and served files (empty lists when the mode's script is not in the page: the verdicts
// are then « None », impossible to say).
void AskPageFiles(std::function<void(std::shared_ptr<std::vector<std::string>>, std::shared_ptr<std::vector<std::string>>)> done) {
    auto t = ChatTab();
    auto marks = std::make_shared<std::vector<std::string>>(), served = std::make_shared<std::vector<std::string>>();
    if (!t) { done(marks, served); return; }
    Query(t, L"sources", L"null", [t, marks, served, done](const std::string& json) {
        *marks = ChatPrompt::ParsePageSources(json);
        Query(t, L"served", L"null", [marks, served, done](const std::string& json2) { *served = ChatPrompt::ParsePageSources(json2); done(marks, served); });
    });
}
// Judges `dirs` off the UI thread.
void JudgeFolders(const std::vector<std::wstring>& dirs, std::function<void(const std::vector<FolderVerdict>&)> done) {
    AskPageFiles([dirs, done](std::shared_ptr<std::vector<std::string>> marks, std::shared_ptr<std::vector<std::string>> served) {
        auto out = std::make_shared<std::vector<FolderVerdict>>(dirs.size());
        Ann::Run([marks, served, out, dirs] { for (std::size_t i = 0; i < dirs.size(); ++i) (*out)[i] = VerdictFor(*marks, *served, dirs[i]); },
                 [out, done] { done(*out); });
    });
}
// The search for the site's folder (« Site ↔ dossier »): the page's own files decide, never the port alone.
//   kept      the folder remembered for the site (checked again at every opening)
//   found     the project of the process serving the port (its working folder)
//   matches   the candidates holding the page's files, in order of trust: first what the server says (its working
//             folder, the folders of its command line), then the other worktrees of the same repositories and the
//             folders used recently. `sureMatch`: the one to use without asking (the only match of what the server
//             says, else the only match of all); empty when none or several match.
struct FolderSearch { FolderVerdict kept, found; std::vector<std::wstring> matches; std::wstring sureMatch; bool checkable = false; };
void PageJudged(const FolderSearch& r) {
    // i18n-exempt-begin: log details
    if (r.found.marks == ChatPrompt::Marks::Inside) Diag(L"the page's file marks agree with the folder (" + std::to_wstring(r.found.named) + L" file(s) named)");
    if (r.found.served == ChatFolder::Served::Inside) Diag(L"the page's files are in the folder found (" + std::to_wstring(r.found.files) + L" file(s) served)");
    for (const auto& m : r.matches) Diag(L"the page's files are in " + m);
    std::wstring doubt = suggestion.folder.empty() ? suggestion.why : suggestion.doubt;
    if (!suggestion.folder.empty() && Against(r.found)) {
        doubt = r.found.marks == ChatPrompt::Marks::Outside ? L"the page's file marks point outside the folder found" : L"the page's files are not in the folder found";
        Diag(L"folder suggestion dropped: " + doubt + L" (" + suggestion.folder + L")");
        suggestion.folder.clear(); suggestion.sure = false;
    }
    // what the search found replaces the port's guess: used without asking when it is the only match
    if (!r.sureMatch.empty()) {
        if (!folder.empty() && ChatFolder::detail::Fold(folder) == ChatFolder::detail::Fold(r.sureMatch) && (Verified(r.kept))) return;   // the remembered folder, confirmed
        if (turn.active) { if (!folder.empty() && !Verified(r.kept)) ShowFolderMismatch(); return; }
        Diag(L"the page's files designate one folder: " + r.sureMatch + (folder.empty() ? L"" : L" (was " + folder + L")"));
        if (!folder.empty() && ChatFolder::detail::Fold(folder) != ChatFolder::detail::Fold(r.sureMatch) && !convo.data.items.empty()) NewConversation();
        suggestion.folder = r.sureMatch; suggestion.sure = true;
        if (ChatFolder::detail::Fold(folder) != ChatFolder::detail::Fold(r.sureMatch)) { folder.clear(); folderChosen = false; }
        Diag(L"folder used without asking (sure): " + r.sureMatch); SetFolder(r.sureMatch, false); return;
    }
    if (!folder.empty()) {
        if (Verified(r.kept)) return;   // the page's files are there (and nowhere else that the server names)
        const bool keptOk = folderChosen && !Against(r.kept);   // a folder the user chose stays when the page cannot say
        if (!keptOk) {
            if (turn.active) { ShowFolderMismatch(); return; }
            Diag(L"the remembered folder " + folder + (Against(r.kept) ? L" does not hold the page's files" : L" cannot be checked against the page") + L": not used");
            if (!r.checkable && suggestion.sure && !suggestion.folder.empty()) { if (ChatFolder::detail::Fold(suggestion.folder) != ChatFolder::detail::Fold(folder) && !convo.data.items.empty()) NewConversation(); SetFolder(suggestion.folder, false); return; }
            folder.clear(); folderChosen = false; folderAsk = true; DisposeSession(L"project folder to confirm");
            if (!r.matches.empty()) { suggestion.folder = r.matches.front(); suggestion.sure = false; }
            SendState(); return;
        }
    }
    if (!r.matches.empty()) {   // several folders hold the page's files: the user says which one (the first one proposed)
        suggestion.folder = r.matches.front(); suggestion.sure = false; doubt = std::to_wstring(r.matches.size()) + L" folders hold the page's files";
    }
    // nothing on the page can be checked (routes, /_next/…): the port's detection decides, as before
    FolderDecided(!r.checkable && suggestion.sure && !suggestion.folder.empty(), doubt);
    // i18n-exempt-end
}
// Once the mode's script is in the page (the chat may open while the mode is still starting, Ctrl+Maj+D from outside it).
void AskPageMarks(const std::string& origin, int tries) {
    if (origin != site.origin) return;
    if (ChatTab() && !Ann::s.injected && tries > 0 && EnsurePost()) { folderMarksOrigin = origin; folderMarksTries = tries - 1; SetTimer(post, FolderTimer, 150, nullptr); return; }
    // the candidates, in order of trust (see FolderSearch)
    std::vector<std::wstring> server; if (!suggestion.folder.empty()) server.push_back(suggestion.folder);
    for (const auto& a : suggestion.argFolders) server.push_back(a);
    std::vector<std::wstring> others; if (!folder.empty()) others.push_back(folder);
    {   std::vector<std::pair<std::int64_t, std::wstring>> recent;
        for (const auto& sp : projects.sites) if (!sp.second.folder.empty()) recent.push_back({sp.second.usedAt, sp.second.folder});
        std::sort(recent.begin(), recent.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        for (std::size_t i = 0; i < recent.size() && i < 12; ++i) others.push_back(recent[i].second); }
    const std::wstring kept = folder, found = suggestion.folder; std::wstring cwdRoot = suggestion.cwd;
    AskPageFiles([origin, server, others, kept, found, cwdRoot](std::shared_ptr<std::vector<std::string>> marks, std::shared_ptr<std::vector<std::string>> served) {
        auto out = std::make_shared<FolderSearch>();
        Ann::Run([out, marks, served, server, others, kept, found, cwdRoot] {
            out->kept = VerdictFor(*marks, *served, kept); out->found = VerdictFor(*marks, *served, found);
            out->checkable = !ChatFolder::ServedFiles(*served).empty() || !marks->empty();
            if (!out->checkable) return;
            std::vector<std::wstring> seen;
            const auto fresh = [&](const std::wstring& d) {
                if (d.empty() || seen.size() > 60) return false;
                const std::wstring f = ChatFolder::detail::Fold(ChatFolder::detail::Trim(d));
                if (std::find(seen.begin(), seen.end(), f) != seen.end()) return false;
                seen.push_back(f); return true;
            };
            std::vector<std::wstring> serverMatches, allMatches;
            for (const auto& d : server) if (fresh(d) && Verified(VerdictFor(*marks, *served, d))) { serverMatches.push_back(d); allMatches.push_back(d); }
            // the other worktrees of the repositories involved, then the recent folders
            std::vector<std::wstring> more;
            for (const auto& d : server) for (const auto& w : ChatFolder::RepoWorktrees(d)) more.push_back(w);
            if (!cwdRoot.empty()) for (const auto& w : ChatFolder::RepoWorktrees(cwdRoot)) more.push_back(w);
            for (const auto& d : others) { more.push_back(d); for (const auto& w : ChatFolder::RepoWorktrees(d)) more.push_back(w); }
            for (const auto& d : more) if (fresh(d) && Verified(VerdictFor(*marks, *served, d))) allMatches.push_back(d);
            // a folder holding another match is not another candidate: the most precise one is kept (the site's own
            // folder, not the repository around it)
            const auto prune = [](std::vector<std::wstring>& v) {
                std::vector<std::wstring> keep;
                for (const auto& a : v) {
                    const std::wstring fa = ChatFolder::detail::Fold(ChatFolder::detail::Trim(a)) + L"\\";
                    bool outer = false; for (const auto& b : v) { const std::wstring fb = ChatFolder::detail::Fold(ChatFolder::detail::Trim(b)) + L"\\"; if (fb.size() > fa.size() && fb.rfind(fa, 0) == 0) outer = true; }
                    if (!outer) keep.push_back(a);
                }
                v = keep;
            };
            prune(serverMatches); prune(allMatches);
            out->matches = allMatches;
            if (serverMatches.size() == 1) out->sureMatch = serverMatches.front();
            else if (serverMatches.empty() && allMatches.size() == 1) out->sureMatch = allMatches.front();
            // contract B 1.4: only a folder that looks like a project is used without asking (a loose folder, the
            // Desktop, a temp folder is proposed, never taken)
            if (!out->sureMatch.empty() && (!ChatFolder::detail::HasMarker(out->sureMatch) || ChatFolder::detail::TooWide(out->sureMatch) || ChatFolder::detail::Refused(out->sureMatch))) out->sureMatch.clear();
        }, [out, origin] { if (origin == site.origin) PageJudged(*out); });
    });
}
// After a turn, or a folder picked by hand: the page's files must be in the folder, else the card says it.
void CheckFolderMatchesPage() {
    if (folder.empty() || !site.local || site.file || !Ann::s.injected) return;   // a file is not « served »: nothing to compare
    const std::string origin = site.origin; const std::wstring dir = folder;
    JudgeFolders({dir}, [origin, dir](const std::vector<FolderVerdict>& v) {
        if (origin != site.origin || dir != folder || v.empty()) return;
        if (Against(v[0])) ShowFolderMismatch();
    });
}
// The Windows folder picker (« Choisir le dossier… », the choose screen's « Choisir un autre dossier… », the card).
void ChooseFolder() {
    struct Modal { Modal() { extern void BubbleModal(bool); BubbleModal(true); } ~Modal() { extern void BubbleModal(bool); BubbleModal(false); } } modal;
    const std::wstring picked = ChatFolder::PickFolder(window, TR(chat_folder_pick_title), !folder.empty() ? folder : !suggestion.folder.empty() ? suggestion.folder : projects.Recent());
    if (!picked.empty()) { const bool changed = ChatFolder::detail::Fold(picked) != ChatFolder::detail::Fold(folder); SetFolder(picked); if (changed) CheckFolderMatchesPage(); }
    if (Open()) view.Focus();
}
void DetectFolder() {
    if (suggestionAsked || !site.local) return;
    if (site.file) {
        // Lot R (decision A): the code of a local file is where the file is — its own folder, never one above it. A wide
        // folder (Desktop, Documents, Downloads…) is only proposed, a refused one (a drive root, the profile, a system
        // folder) not even: the user decides on the « Où est le code de ce site ? » screen, as for a detected folder.
        suggestionAsked = true; suggestion = {};
        const std::wstring dir = ChatFolder::detail::Trim(fileFolder);
        const bool refused = dir.empty() || !ChatFolder::detail::IsDir(dir) || ChatFolder::detail::Refused(dir), wide = !refused && ChatFolder::detail::TooWide(dir);
        if (!refused) { suggestion.folder = dir; suggestion.cwd = dir; }
        suggestion.sure = !refused && !wide;
        suggestion.doubt = refused ? L"the file's folder is refused" : wide ? L"the file's folder is a wide folder" : L"";   // i18n-exempt: log detail
        Diag(suggestion.folder.empty() ? L"local file: no folder proposed (" + suggestion.doubt + L")" : L"local file: its folder " + suggestion.folder + (suggestion.sure ? L"" : L" (to confirm: " + suggestion.doubt + L")"));
        FolderDecided(suggestion.sure, suggestion.doubt);
        return;
    }
    suggestionAsked = true; auto out = std::make_shared<ChatFolder::Guess>(); const int port = site.port; const std::string origin = site.origin;
    Ann::Run([out, port] { *out = ChatFolder::Detect(port); },
             [out, origin] {
                 if (origin != site.origin) return;   // another site since
                 suggestion = *out;
                 Diag(suggestion.folder.empty() ? L"no folder suggestion: " + suggestion.why : L"folder suggestion from the process listening on the site's port (pid " + std::to_wstring(suggestion.pid) + L"): " + suggestion.folder);
                 AskPageMarks(origin, 20);   // the page's own files must be in the folder (3 s at most for the mode's script)
             });
}
// ---------------------------------------------------------------- conversations
void RebuildTurnMaps() {
    checkpointOfTurn.clear(); snapshotOfTurn.clear(); convo.turnSeq = 0;
    for (const auto& item : convo.data.items) {
        const auto* ty = item.Get("type"); const auto* id = item.Get("turnId"); if (!ty || !id || !id->IsString()) continue;
        if (id->string.size() > 1 && id->string[0] == 't') convo.turnSeq = std::max(convo.turnSeq, atoi(id->string.c_str() + 1));
        if (ty->string != "turn.end") continue;
        if (const auto* c = item.Get("checkpointId"); c && c->IsString()) checkpointOfTurn[id->string] = c->string;
        if (const auto* s = item.Get("snapshotTurn"); s && s->IsString()) snapshotOfTurn[id->string] = s->string;
    }
}
void NewConversation() {
    DisposeSession(L"new conversation");   // i18n-exempt: log reason
    convo = Convo{}; auto& h = convo.data.head; h.id = NewId("c_"); h.origin = site.origin; h.siteLabel = site.label; h.agentId = agentId; h.folder = folder; h.createdAt = h.updatedAt = BA::SystemNow();
    queue.clear(); RebuildTurnMaps(); doneMarkSelector.clear(); annWhereIds.clear();   // the composer (text, chips, images) is the user's draft: it stays
    ClearStrip("auth"); ClearStrip("undo"); ClearStrip("save"); ClearStrip("open"); waitingPermissions.clear();
    SendState(); SendThread(); SendQueue();
}
void SendHistory(const std::string& query) {
    auto out = std::make_shared<std::vector<ChatStore::Header>>();
    Ann::Run([out] { *out = History().List(); },
             [out, query] {
                 std::wstring needle = W(query); for (auto& c : needle) c = towlower(c);
                 SJ::Value items = SJ::Value::Arr();
                 for (const auto& h : *out) {
                     if (h.origin != site.origin) continue;   // V1: the conversations of this site
                     std::wstring title = W(h.title); for (auto& c : title) c = towlower(c);
                     if (!needle.empty() && title.find(needle) == std::wstring::npos) continue;
                     SJ::Value o = SJ::Value::Obj(); o.Set("id", Str(h.id)); o.Set("title", Str(h.title.empty() ? T8(I18n::Id::chat_title_new) : h.title));
                     if (!h.source.empty()) o.Set("subtitle", Str(h.source));
                     o.Set("siteLabel", Str(h.siteLabel)); o.Set("thisSite", SJ::Value::Bool(true)); o.Set("agentIcon", Str(std::string(AgentOf(h.agentId) ? AgentOf(h.agentId)->icon : "generic")));
                     o.Set("updatedAt", Str(Iso(h.updatedAt))); o.Set("running", SJ::Value::Bool(turn.active && h.id == convo.data.head.id)); o.Set("current", SJ::Value::Bool(h.id == convo.data.head.id));
                     items.Push(std::move(o));
                 }
                 SJ::Value m = SJ::Value::Obj(); m.Set("items", std::move(items)); if (!query.empty()) m.Set("query", Str(query));
                 // QC chat 17: the store keeps 200 conversations, all sites together (ChatStore::MaxConversations): the total,
                 // and from 190 on the next one deleted (the oldest written) — the history's last line says it
                 m.Set("total", SJ::Value::Int(static_cast<int>(out->size()))); m.Set("max", SJ::Value::Int(static_cast<int>(ChatStore::MaxConversations)));
                 if (out->size() >= ChatStore::MaxConversations - 10 && !out->empty()) {
                     const auto& h = out->back(); SJ::Value o = SJ::Value::Obj(); o.Set("id", Str(h.id)); o.Set("title", Str(h.title.empty() ? T8(I18n::Id::chat_title_new) : h.title));
                     o.Set("siteLabel", Str(h.siteLabel)); o.Set("updatedAt", Str(Iso(h.updatedAt))); o.Set("thisSite", SJ::Value::Bool(h.origin == site.origin)); m.Set("oldest", std::move(o));
                 }
                 Send("history", std::move(m));
             });
}
// QC chat 17: « Ouvrir « … » » on the next conversation deleted, of another site: its site in a new tab; the chat prepared
// for that site within a minute opens it (PrepareChat). Of this site, the panel opens it as a row of the list.
struct PendingOpen { std::string origin, id; double at = 0; } pendingOpen;
void SelectHistory(const std::string& id);
void OpenOldest(const std::string& id) {
    if (id.empty()) return;
    auto out = std::make_shared<std::vector<ChatStore::Header>>();
    Ann::Run([out] { *out = History().List(); },
             [out, id] {
                 for (const auto& h : *out) if (h.id == id) {
                     if (h.origin == site.origin) { if (!turn.active) SelectHistory(id); return; }
                     if (h.origin.rfind("http://", 0) != 0 && h.origin.rfind("https://", 0) != 0) { Diag(L"the next conversation deleted is of a site that cannot be opened again"); return; }   // i18n-exempt: log detail
                     pendingOpen = PendingOpen{h.origin, id, Ann::NowMs()};
                     ::NewTab(W(h.origin));
                     return;
                 }
             });
}
void ForgetKept(const std::string& id);   // chat-comment.h
void SelectHistory(const std::string& id) {
    if (id == convo.data.head.id) { SendState(); SendThread(); return; }
    auto out = std::make_shared<ChatStore::Conversation>(); auto ok = std::make_shared<bool>(false);
    Ann::Run([out, ok, id] { *ok = History().Load(id, *out); },
             [out, ok, id] {
                 // QC chat 16: a conversation whose file can no longer be read says so (never a silent closed history)
                 if (!*ok) { Diag(L"conversation " + W(id) + L" could not be read: its file is missing or damaged"); Strip("open", "neutral", TR(chat_strip_not_opened)); return; }   // i18n-exempt: log detail
                 if (out->head.origin != site.origin || turn.active) return;
                 ClearStrip("open"); ClearStrip("save");
                 DisposeSession(L"another conversation"); convo = Convo{}; convo.data = std::move(*out); convo.preambleSent = convo.data.head.promptVersion == ChatPrompt::Version;   // i18n-exempt: log reason
                 ForgetKept(convo.data.head.id);   // a copy kept in memory (opening time) would be an older one from now on
                 if (AgentOf(convo.data.head.agentId)) agentId = convo.data.head.agentId;
                 queue.clear(); RebuildTurnMaps(); annWhereIds.clear();   // the review of 18 Dec: its finished-annotations list is gone
                 SendState(); SendThread(); SendQueue(); MaybeStartSession();
                 Diag(L"conversation reopened: " + W(convo.data.head.id) + L" (" + std::to_wstring(convo.data.items.size()) + L" items)");
             });
}
void MaybeStartSession() {
    const auto& a = agentInfo[agentId];
    if (Usable() && (Open() || BubbleOpen() || (panelWarm && Ann::s.active && !CommentLayout())) && !session && !sessionStarting && !preparing && a.known && a.cli && a.prepared) StartSession();
}
// R42: what the conversation said and did so far, for the agent that takes it over (another provider, same chat).
std::string ConversationRecap(const std::string& previousAgent) {
    std::vector<ChatPrompt::RecapTurn> turns;
    for (const auto& item : convo.data.items) {
        const auto* ty = item.Get("type"); if (!ty || !ty->IsString()) continue;
        if (ty->string == "message.user") {
            ChatPrompt::RecapTurn t; if (const auto* x = item.Get("text"); x && x->IsString()) t.user = x->string;
            if (const auto* els = item.Get("elements"); els && els->IsArray()) for (const auto& e : els->items) if (const auto* l = e.Get("label"); l && l->IsString()) t.elements.push_back(l->string);
            turns.push_back(std::move(t));
        } else if (ty->string == "turn.end" && !turns.empty()) {
            if (const auto* x = item.Get("copyText"); x && x->IsString()) turns.back().reply = x->string;
            if (const auto* ch = item.Get("changes"); ch && ch->IsArray()) for (const auto& c : ch->items) if (const auto* p = c.Get("path"); p && p->IsString()) turns.back().files.push_back(p->string);
        }
    }
    return ChatPrompt::Recap(turns, previousAgent, RandomHex(8));
}
// R42: a discreet mark in the thread, « Passé à Opus · Moyen » (the page words it): the model (and the agent) the next
// message goes to. Only in a chat that has messages; kept with the conversation.
std::string ChoiceName(const Acp::ConfigOption* o, const std::string& value) {
    if (o) for (const auto& c : o->choices) if (c.value == value) return c.name.empty() ? c.value : c.name;
    return value;
}
void MarkSwitch(const std::string& agent, const std::string& model) {
    auto& shown = aside.on ? aside.c : convo;   // E3: the mark belongs to the conversation shown (aside: not the engine's)
    if (shown.data.items.empty()) return;
    const auto& info = agentInfo[agent]; const auto* def = AgentOf(agent);
    SJ::Value m = SJ::Value::Obj(); m.Set("agentId", Str(agent)); if (def) m.Set("agentName", Str(std::string(def->name)));
    if (!model.empty()) { m.Set("modelId", Str(model)); m.Set("model", Str(ChoiceName(Acp::FindModelOption(info.options), model))); }
    if (const auto* eo = Acp::FindEffortOption(info.options)) {
        const std::string e = agent == agentId && !pendingEffort.empty() ? pendingEffort : eo->currentValue;
        if (!e.empty()) { m.Set("effortId", Str(e)); m.Set("effort", Str(ChoiceName(eo, e))); }
    }
    m.Set("at", Str(Iso(BA::SystemNow())));
    if (aside.on) shown.data.items.push_back(Item("model.switch", m)); else Keep("model.switch", m);
    Send("model.switch", std::move(m));
}
// #128 (was R42: the same chat, with the conversation so far as context): another provider's model, without a confirmation,
// in a chat that has messages = a NEW chat with that agent — the page says so under the model's name (« Passer à Codex
// ouvre un nouveau chat »). The conversation so far stays in the history; an element's conversation (Mode Commentaire)
// starts again on the same element, in its open bubble (NewChatForAgent). An empty chat only changes its agent. A turn
// running is never stopped for it: the change waits for its end (its queue too). Another model of the same provider
// stays in the same chat (setModel).
void NewChatForAgent();   // chat-comment.h
void SwitchAgent(const std::string& id, const std::string& model) {
    if (!AgentOf(id)) return;
    auto go = [id, model] {
        if (id != agentId) {
            const bool newChat = !convo.data.items.empty();
            agentId = id; agentChosen = true; RememberChoices();
            DisposeSession(newChat ? L"provider changed, new conversation" : L"provider changed");   // i18n-exempt: log reason
            if (newChat) NewChatForAgent();   // its header takes `agentId` (NewConversation)
            else { convo.data.head.agentId = id; convo.data.head.sessionId.clear(); convo.preambleSent = false; convo.recap.clear(); }
            Diag(L"agent: " + W(std::string(AgentOf(id)->name)) + (newChat ? L" (a new conversation; the previous one stays in the history)" : L""));
        }
        pendingModel = model; MarkSwitch(id, model); SendState(); DetectAgents([] { MaybeStartSession(); });
    };
    if (turn.active) { auto prev = std::move(afterTurn); afterTurn = [prev, go] { if (prev) prev(); go(); }; Diag(L"the agent changes after the turn running"); } else go();
}
void Connect(const std::string& id, const std::string& methodId) {
    const auto* def = AgentOf(id); if (!def) return;
    auto& info = agentInfo[id]; const Acp::AuthMethod* method = nullptr;
    for (const auto& m : info.auth) if (!methodId.empty() && m.id == methodId) method = &m;
    if (!method) method = AgentRuntime::PreferredSignIn(info.auth);
    // « Ton agent »: the CLI's own sign-in goes through the agents' one status (AgentStatus::SignIn) — the same console, but
    // every screen sees « Connexion… », « Annuler » works (CancelSignIn) and the chat's session starts again once it is
    // over (AfterAgentChange). The agent's own non-terminal methods (an API key asked by the session) stay below.
    if ((!method || method->terminal) && AgentStatus::SignIn(def->rt)) { Diag(L"sign-in " + W(id) + L": the CLI's own, through the agents' status"); return; }   // i18n-exempt: log detail
    // O8 (first launch, signed out): the CLI itself says « signed out » (detection) and no session of this launch has named
    // a sign-in method yet. Starting one only to learn them downloaded Node.js and the adapter first, then came back to the
    // same « Se connecter »: a first click for nothing. The CLI's own sign-in needs neither (AgentRuntime::DefaultTerminalSignIn).
    Acp::AuthMethod own; if (!method && info.auth.empty() && info.status == "notConnected" && info.cli) { own = AgentRuntime::DefaultTerminalSignIn(def->rt); method = &own; Diag(L"sign-in " + W(id) + L": no method named yet, the CLI's own sign-in"); }   // i18n-exempt: log detail
    if (!method) { if (id == agentId) { session.reset(); MaybeStartSession(); if (!session) StartSession(); } return; }   // no method known yet: a new start tells
    if (!method->terminal) {
        if (session && id == agentId && session->Authenticate(method->id)) { sessionStarting = true; SetAgentStatus(id, "starting", TR(chat_agent_starting)); }
        return;
    }
    // a terminal method: the CLI's own sign-in in a visible console; the session starts again once it closes
    auto signIn = std::make_shared<AgentRuntime::SignIn>(); auto error = std::make_shared<std::string>(); const Acp::AuthMethod copy = *method; const auto rt = def->rt;
    SetAgentStatus(id, "starting", TR(chat_agent_starting));
    Ann::Run([signIn, error, copy, rt] { *signIn = AgentRuntime::RunTerminalSignIn(RtEnv(), rt, copy, error.get()); if (signIn->Started()) signIn->Wait(15 * 60 * 1000); },
             [signIn, error, id] { Diag(L"terminal sign-in " + W(id) + (signIn->Started() ? L": console closed" : L": could not start — " + W(*error)));
                                   signIn->Close(); if (id == agentId && !sessionReady) { session.reset(); sessionStarting = false; if (Usable()) StartSession(); else DetectAgents(); }
                                   else if (id != agentId) DetectAgents(); });   // another agent's sign-in (the menu): its line says what is true now, never « starting » for ever
}

// ---------------------------------------------------------------- panel window, layout, motion
// Hover tooltips (contract B 1.5): the WebView does not always get a mouse leave when the pointer goes straight to the
// page, the band or another window. While the panel says a tooltip is up (`hover`), the cursor is compared with the
// panel's rectangle every 80 ms; outside, the panel gets `pointer.leave` and the watch stops. Nothing runs otherwise.
RECT PanelRect(float shown);
bool PointerInPanel() {
    POINT p{}; if (!GetCursorPos(&p) || (!Open() && !BubbleOpen())) return false;   // M10: in the bubble too
    if (BubbleOpen()) { extern RECT BubbleRegionScreen(); const RECT br = BubbleRegionScreen(); return p.x >= br.left && p.x < br.right && p.y >= br.top && p.y < br.bottom; }   // M10: its region, not the transparent window
    RECT r = PanelRect(1.f); POINT a{r.left, r.top}, b{r.right, r.bottom}; ClientToScreen(window, &a); ClientToScreen(window, &b);
    return p.x >= a.x && p.x < b.x && p.y >= a.y && p.y < b.y && WindowFromPoint(p) && (GetAncestor(WindowFromPoint(p), GA_ROOT) == window);
}
void WatchHover(bool on) {
    if (!EnsurePost()) return;
    if (on) SetTimer(post, HoverTimer, 80, nullptr); else KillTimer(post, HoverTimer);
}
LRESULT CALLBACK PostProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == AcpWake) { PumpEvents(); return 0; }
    if (m == WM_APP + 22) { PrepareProgress(); return 0; }
    if (m == WM_TIMER) {
        if (w == DestroyTimer) { KillTimer(h, DestroyTimer); if (panelState == PanelState::Closed && !BubbleOpen() && !BubbleWarm() && !Ann::s.active && view.Exists()) { view.Destroy(); panelReady = false; Diag(L"panel WebView destroyed (closed for " + std::to_wstring(PanelIdleMs()) + L" ms)"); } return 0; }
        if (w == LimitTimer) { KillTimer(h, LimitTimer); ClearStrip("limit"); return 0; }   // « 10 éléments au maximum » leaves after 4 s
        if (w == ModelReadTimer) { KillTimer(h, ModelReadTimer); MaybeReadModels(); return 0; }   // « Ton agent » × #128 v2: the chat is calm (or it re-arms)
        if (w == WarmTimer) { void WarmPanel(); void WarmBubble(); KillTimer(h, WarmTimer); WarmPanel(); WarmBubble(); return 0; }   // QA: the warm-up held back is done now
        if (w == AgentIdleTimer) { KillTimer(h, AgentIdleTimer); if (!turn.active && session) DisposeSession(L"idle"); return 0; }   // i18n-exempt: log reason
        if (w == RearmTimer) { auto t = ChatTab(); if (!rearmOwed || !t) { KillTimer(h, RearmTimer); rearmOwed = false; } else if (t->navInFlight == 0 || ++rearmTries > 60) DoRearm(); return 0; }
        if (w == MarkTimer) { KillTimer(h, MarkTimer); if (!doneMarkSelector.empty()) ApplyMark("done", doneMarkSelector); return 0; }
        if (w == FolderTimer) { KillTimer(h, FolderTimer); AskPageMarks(folderMarksOrigin, folderMarksTries); return 0; }
        if (w == PanelFocusTimer) { void PanelKeyboardTry(); PanelKeyboardTry(); return 0; }   // M4 panel (2)
        if (w == KeysBackTimer) { void KeysBackTick(); KeysBackTick(); return 0; }   // « Ton agent »: the browser back in front after a sign-in console
        if (w == HeldTimer) { KillTimer(h, HeldTimer); ReleaseHeld(); return 0; }   // M14: the element never came: the message leaves without it
#if CHAT_HAS_TRANSITION
        if (w == PeekTimer) { KillTimer(h, PeekTimer); if (auto t = ChatTab()) Query(t, L"peek", W(AnnotationHost::PeekArg("", false)), nullptr); return 0; }   // case 15: the frame of « annotation.show » goes
#endif
        if (w == StopTimer) { KillTimer(h, StopTimer); if (turn.active && turn.cancelled) { DisposeSession(L"stop not answered"); if (turn.active) FinishTurn("cancelled"); } return 0; }   // M1   // i18n-exempt: log reason
        if (w == HoverTimer) { if ((!Open() && !BubbleOpen()) || !panelReady) { KillTimer(h, HoverTimer); return 0; } if (!PointerInPanel()) { KillTimer(h, HoverTimer); Send("pointer.leave"); Diag(L"pointer left the panel: hover tooltip closed"); } return 0; }
    }
    return DefWindowProcW(h, m, w, l);
}
bool EnsurePost() {
    if (post) return true;
    WNDCLASSEXW wc{sizeof(wc)}; wc.lpfnWndProc = PostProc; wc.hInstance = instance; wc.lpszClassName = L"BrowserChatPost"; RegisterClassExW(&wc);
    post = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, nullptr);
    return post != nullptr;
}
RECT PanelRect(float shown) {   // client pixels; shown 0 (off the right edge) .. 1 (in place)
    RECT c{}; GetClientRect(window, &c); const int w = S(PanelDip());
    if (chrome.floating) {   // Mode Focus (Paper 203J-0): the card, 4 DIP from the window's right and bottom edges, under the banner
        const auto card = FocusChatCard(PanelDip()); const int in = S(NativeChrome::FocusMode::chatInset), right = c.right - S(chrome.ClientWidth() - card.right);   // Mode Focus motion: the card's right edge follows the entry / exit (FocusChatCard), W - 4 at rest
        const int left = right - w + int(std::lround((1 - shown) * (w + in)));
        return {left, S(card.top), left + w, S(card.bottom)};
    }
    if (chrome.sidebar) {   // #127: the card (CardInset from the right and bottom; left of an open drawer unless DrawerOverChat)
        const int in = S(CardInset), right = c.right - in - (DrawerOverChat || chrome.sidebarReserve <= 0 ? 0 : S(chrome.sidebarReserve + CardInset));
        const int left = right - w + int(std::lround((1 - shown) * (w + in)));
        return {left, S(FocusMotionChatTop()), left + w, c.bottom - in + (AnnotationBandSliding() ? S(chrome.annotationBand) : 0)};   // Mode Focus motion: the card's top glides with the page's (src/main.cpp)
    }
    const int left = c.right - w + int(std::lround((1 - shown) * w));
    return {left, S(chrome.ContentTop()), left + w, c.bottom + (AnnotationBandSliding() ? S(chrome.annotationBand) : 0)};
}
// The chat card, one helper for Mode Focus (src/focus-mode.h chatRadius / chatBorder / chatBorderRgb; Paper 203J-0 /
// 20MM-0: radius 6) and the side panel layouts (#127, Paper 1YJQ-0: radius 8, src/chat-host.h CardRadius): four layered
// masks over the card's corners, like the page's: the canvas outside the arc and the 1 DIP #262626 ring, antialiased (no
// window region); the chat's WebView sits 1 DIP inside the frame, the chrome painting the ring's straight sides
// (Chrome::chatFrame / DrawChatFrame).
bool CardOn() { return chrome.floating || chrome.sidebar; }
float CardRadiusDip() { return chrome.floating ? NativeChrome::FocusMode::chatRadius : CardRadius; }
std::vector<HWND> chatMasks; int chatMaskSize = 0; UINT chatMaskDpi = 0; float chatMaskRadius = 0;
void RenderChatCorner(HWND g, int k, int size, UINT dpi) {
    namespace FM = NativeChrome::FocusMode;
    BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = size; bi.bmiHeader.biHeight = -size; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    HDC screen = GetDC(nullptr); HDC mem = CreateCompatibleDC(screen); void* bits = nullptr; HBITMAP bmp = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) { if (bmp) DeleteObject(bmp); DeleteDC(mem); ReleaseDC(nullptr, screen); return; }
    HGDIOBJ old = SelectObject(mem, bmp); auto* px = static_cast<std::uint32_t*>(bits); const float s = dpi / 96.f, r = CardRadiusDip() * s, b = FM::chatBorder * s;
    const float canvas = GetRValue(BG), ring = (FM::chatBorderRgb >> 16) & 255; const bool right = (k & 1) != 0, bottom = (k & 2) != 0;
    for (int y = 0; y < size; ++y) for (int x = 0; x < size; ++x) {
        const float ex = right ? size - (x + .5f) : x + .5f, ey = bottom ? size - (y + .5f) : y + .5f;
        const float dx = std::max(r - ex, 0.f), dy = std::max(r - ey, 0.f), sd = std::hypot(dx, dy) - r;   // signed distance to the card's rounded edge (< 0 inside)
        const float out = std::clamp(sd + .5f, 0.f, 1.f), in = std::clamp(-(sd + b) + .5f, 0.f, 1.f), rc = std::clamp(1 - out - in, 0.f, 1.f);
        const auto A = static_cast<std::uint32_t>(std::lround((out + rc) * 255)), C = static_cast<std::uint32_t>(std::lround(canvas * out + ring * rc)); px[y * size + x] = (A << 24) | (C << 16) | (C << 8) | C;
    }
    POINT src{0, 0}; SIZE sz{size, size}; BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA}; UpdateLayeredWindow(g, screen, nullptr, &sz, mem, &src, 0, &blend, ULW_ALPHA);
    SelectObject(mem, old); DeleteObject(bmp); DeleteDC(mem); ReleaseDC(nullptr, screen);
}
void SyncChatCorners() {
    const auto f = chrome.chatFrame; const bool on = window && !halted && CardOn() && f.right > f.left && f.bottom > f.top;
    if (!on) { for (HWND g : chatMasks) if (GetWindowLongW(g, GWL_STYLE) & WS_VISIBLE) ShowWindow(g, SW_HIDE); return; }
    const UINT dpi = GetDpiForWindow(window); const int size = int(std::ceil(CardRadiusDip() * dpi / 96.f)) + 1;
    while (chatMasks.size() < 4) {
        WNDCLASSW wc{}; wc.lpfnWndProc = CornerProc; wc.hInstance = instance ? instance : GetModuleHandleW(nullptr); wc.lpszClassName = L"BrowserPageCorner"; RegisterClassW(&wc);   // fails harmlessly once registered
        HWND g = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE, L"BrowserPageCorner", L"", WS_CHILD, 0, 0, 1, 1, window, nullptr, wc.hInstance, nullptr); if (!g) return; chatMasks.push_back(g); chatMaskSize = 0;
    }
    const bool fresh = size != chatMaskSize || dpi != chatMaskDpi || CardRadiusDip() != chatMaskRadius; chatMaskSize = size; chatMaskDpi = dpi; chatMaskRadius = CardRadiusDip();
    for (int k = 0; k < 4; ++k) {
        const int x = (k & 1) ? S(f.right) - size : S(f.left), y = (k & 2) ? S(f.bottom) - size : S(f.top);
        SetWindowPos(chatMasks[k], HWND_TOP, x, y, size, size, SWP_NOACTIVATE | SWP_SHOWWINDOW); if (fresh) RenderChatCorner(chatMasks[k], k, size, dpi);
    }
}
// The WebView's place inside the card (1 DIP in from its frame, for the ring); the frame itself without a card (top bar).
RECT CardView(RECT r) { if (!CardOn()) return r; const int b = S(NativeChrome::FocusMode::chatBorder); return {r.left + b, r.top + b, r.right - b, r.bottom - b}; }
// The card's frame and radius for the chrome painter (the ring) and its corner masks; empty without a card. Called after the
// WebView is placed: the masks go back above it.
void SyncCardFrame(RECT r) {
    D2D1_RECT_F f{};
    if (CardOn() && Shown() && r.right > r.left) { const float d = GetDpiForWindow(window) / 96.f; f = {r.left / d, r.top / d, r.right / d, r.bottom / d}; }
    chrome.chatRadius = CardRadiusDip();
    if (f.left != chrome.chatFrame.left || f.top != chrome.chatFrame.top || f.right != chrome.chatFrame.right || f.bottom != chrome.chatFrame.bottom) { chrome.chatFrame = f; InvalidateRect(window, nullptr, FALSE); }
    SyncChatCorners();
    ::SyncResizeGrips();   // the window's resize border back above the chat's WebView (src/resize-border.h)
}
void FinishClose();
struct SlideClient : AUI::Animator::Client {
    bool Frame(NativeChrome::Motion::Time now) override {
        if (!Shown()) return false;
        { const RECT r = PanelRect(slide.Value(now)); view.Place(CardView(r)); ::KeepChatAbovePages(); SyncCardFrame(r); }
        if (slide.Moving(now)) return true;
        if (panelState == PanelState::Opening) { panelState = PanelState::Open; Diag(L"panel in place " + Ann::Ms(Ann::NowMs() - stats.requestedAt) + L" ms after the request"); }
        else if (panelState == PanelState::Closing) FinishClose();
        return false;
    }
} slideClient;
void Layout() { if (Shown() && view.Exists()) { const RECT r = PanelRect(slide.Value(NativeChrome::Motion::Now())); view.Place(CardView(r)); ::KeepChatAbovePages(); SyncCardFrame(r); } else SyncCardFrame({}); if (BubbleOpen()) PlaceBubble(); }
void SyncChromeBits() {
    if (!Ann::uiReady) return;
    Ann::banner.SetChat(Ann::s.active && AskAvailable(Ann::ModeTab()), CommentLayout());   // Paper 1AYP-0: the layout switch
    Ann::SyncReminder();   // « Ton agent » (worker C): the band's reminder is the chat's, and steps back while the chat is open
}
void OnPanelMessage(const std::string& json);
// The page's hello (its first message, and again when « Réduire les animations » or Windows' animation switch changes while
// the browser runs: the page's hello handler toggles its reduce-motion class both ways). One place for both.
int helloReduced = -1;       // the value the page last heard (HelloMessage)
SJ::Value HelloMessage() {
    SJ::Value hello = SJ::Value::Obj(); hello.Set("locale", Str(std::string(I18n::Current() == I18n::Locale::En ? "en" : "fr"))); hello.Set("platform", Str(std::string("windows"))); hello.Set("reducedMotion", SJ::Value::Bool(Ann::Reduced())); helloReduced = int(Ann::Reduced());
    hello.Set("bubbleShown", SJ::Value::Bool(true));   // sauts #2: this host sends `bubble.shown`
    hello.Set("regionAck", SJ::Value::Bool(true));     // region handshake: this host answers `bubble.region {seq}` (panel.js whenRegion)
    hello.Set("strings", PanelStrings());   // compact B (contract B 1.10): the panel's words, every hello (a resend keeps the language)
    return hello;
}
unsigned helloResends = 0;   // tests: the hellos sent again for a motion change
void ReducedMotionChanged() { if (!panelReady || helloReduced == int(Ann::Reduced())) return; Send("hello", HelloMessage()); ++helloResends; Diag(std::wstring(L"reduced motion ") + (Ann::Reduced() ? L"on" : L"off") + L": the page told again (hello)"); }
// R13: the lists each agent announced last, saved after every session start and change, read at the chat's first use:
// the model picker and the current model · effort show from the first opening, before any session of this launch.
void SaveOptionsCache() {
    SJ::Value agents = SJ::Value::Obj();
    for (const auto& a : agentInfo) if (!a.second.options.empty() && ChatStore::ValidId(a.first)) agents.Set(a.first, ChatStore::OptionsToJson(a.second.options));
    SJ::Value modes = SJ::Value::Obj();   // M8 (review R): the modes too — the mode button is there from the first opening
    for (const auto& a : agentInfo) if (!a.second.modes.available.empty() && ChatStore::ValidId(a.first)) {
        SJ::Value list = SJ::Value::Arr(); for (const auto& md : a.second.modes.available) { if (list.items.size() >= 16) break; SJ::Value o = SJ::Value::Obj(); o.Set("id", Str(md.id)); o.Set("name", Str(md.name)); o.Set("description", Str(ClipUtf8(md.description, 300))); list.Push(std::move(o)); }
        SJ::Value x = SJ::Value::Obj(); x.Set("current", Str(a.second.modes.currentId)); x.Set("available", std::move(list)); modes.Set(a.first, std::move(x));
    }
    SJ::Value v = SJ::Value::Obj(); v.Set("v", SJ::Value::Int(1)); v.Set("agents", std::move(agents)); v.Set("modes", std::move(modes));
    auto text = std::make_shared<std::string>(SJ::Serialize(v) + "\n"); const std::wstring file = OptionsCacheFile();
    Ann::Run([text, file] { ChatStore::EnsureDir(file.substr(0, file.find_last_of(L'\\'))); ChatStore::WriteFileAtomic(file, *text); }, nullptr);
}
void SettingsChanged();
void LoadOptionsCache() {
    static bool asked = false; if (asked) return; asked = true;   // the chat's first use or Réglages › Annotations, whichever comes first
    auto out = std::make_shared<std::string>(); const std::wstring file = OptionsCacheFile();
    Ann::Run([out, file] { HANDLE f = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); if (f == INVALID_HANDLE_VALUE) return;
                           LARGE_INTEGER n{}; if (GetFileSizeEx(f, &n) && n.QuadPart > 0 && n.QuadPart < (1 << 20)) { out->resize(size_t(n.QuadPart)); DWORD got = 0; if (!ReadFile(f, out->data(), DWORD(out->size()), &got, nullptr) || got != out->size()) out->clear(); } CloseHandle(f); },
             [out] {
                 SJ::Value v; if (out->empty() || !SJ::Parse(*out, v) || !v.IsObject()) return;
                 const auto* agents = v.Get("agents"); if (!agents || !agents->IsObject()) return; int n = 0;
                 for (const auto& a : agents->members) { auto& info = agentInfo[a.first]; if (!AgentOf(a.first) || !info.options.empty()) continue; info.options = ChatStore::OptionsFromJson<Acp::ConfigOption>(a.second); ++n; }
                 if (const auto* ms = v.Get("modes"); ms && ms->IsObject()) for (const auto& a : ms->members) {   // M8
                     auto& info = agentInfo[a.first]; if (!AgentOf(a.first) || !info.modes.available.empty() || !a.second.IsObject()) continue;
                     const auto* av = a.second.Get("available"); if (!av || !av->IsArray()) continue;
                     for (const auto& o : av->items) { const auto* id = o.Get("id"); if (!id || !id->IsString() || id->string.empty() || info.modes.available.size() >= 16) continue;
                         Acp::Mode md; md.id = id->string; if (const auto* nm = o.Get("name"); nm && nm->IsString()) md.name = nm->string; if (const auto* d = o.Get("description"); d && d->IsString()) md.description = d->string; info.modes.available.push_back(md); }
                     if (const auto* c = a.second.Get("current"); c && c->IsString()) info.modes.currentId = c->string; ++n;
                 }
                 if (n) { Diag(L"the agents' last model and effort lists read (" + std::to_wstring(n) + L")"); if (panelReady) SendState(); SettingsChanged(); }
             });
}
// ---------------------------------------------------------------- Réglages › Annotations · B (src/annotation-entry.h)
// The section shows and changes the chat's OWN remembered values (projects.json): « S'ouvre en » is `layout` (the band's
// switch), « Pour un nouveau site » is `newSite`. One source of truth: every change, wherever it comes from (the band,
// Ctrl+Maj+D, Réglages), reaches the section through SettingsChanged().
std::vector<std::function<void()>> settingsWatchers;
void SettingsChanged() { for (const auto& f : settingsWatchers) if (f) f(); }
void SwitchLayout(bool comment);
// « S'ouvre en » from Réglages: while the band shows its switch in this window, it IS that switch (the bubble or the panel
// follows at once, as from the band); otherwise only the remembered layout changes and nothing opens.
void SetLayoutFromSettings(bool comment) {
    LoadProjects(); if (comment == CommentLayout()) return;
    if (Ann::s.active && AskAvailable(Ann::ModeTab())) { Diag(L"layout chosen in Réglages: the band's switch"); SwitchLayout(comment); return; }   // i18n-exempt: log detail
    projects.layout = comment ? "comment" : "panel"; SaveProjects(); SyncChromeBits();
    Diag(comment ? L"layout: Commentaire (chosen in Réglages)" : L"layout: Panneau (chosen in Réglages)");
    SettingsChanged();
}
AnnotationSettings::NewSite NewSiteNow() { LoadProjects(); const auto& d = projects.newSite; AnnotationSettings::NewSite v; v.agent = d.agentId; v.model = d.model; v.effort = d.effort; v.mode = d.mode; return v; }
void SetNewSite(const AnnotationSettings::NewSite& v) {
    LoadProjects(); ChatStore::NewSite n;
    n.agentId = v.agent == "claude" || v.agent == "codex" ? v.agent : std::string();
    n.model = ChatStore::ValidId(v.model) ? v.model : std::string(); n.effort = ChatStore::ValidId(v.effort) ? v.effort : std::string();
    n.mode = ChatStore::NewSite::Kind(v.mode) ? v.mode : std::string();
    const auto& o = projects.newSite; if (o.agentId == n.agentId && o.model == n.model && o.effort == n.effort && o.mode == n.mode) return;
    projects.newSite = n; SaveProjects();
    Diag(L"new sites start with: " + W(n.agentId.empty() ? "(agent: first ready)" : n.agentId) + L", " + W(n.model.empty() ? "(agent's model)" : n.model) + L" · " + W(n.effort.empty() ? "(medium)" : n.effort) + L", " + W(n.mode.empty() ? "(ask)" : n.mode));   // i18n-exempt: log detail
    SettingsChanged();
}
// One agent's lists as the chat's model picker shows them: its own (a session, the background read or the R13 cache), else
// the built-in ones (src/chat-known-models.h) — never the « Default » alias. The cache is asked for here (read once).
AnnotationSettings::Lists NewSiteLists(const std::string& agent) {
    LoadOptionsCache();
    AnnotationSettings::Lists l; static const AgentInfo none; const auto it = agentInfo.find(agent); const auto& info = it == agentInfo.end() ? none : it->second;
    const Acp::ConfigOption* mo = Acp::FindModelOption(info.options); if (!mo) mo = ChatKnownModels::For(agent);
    if (mo) { for (const auto& c : mo->choices) if (ChatStore::ValidId(c.value) && !ChatOptions::IsAlias(c)) l.models.push_back({c.value, W(c.name), W(c.description)}); l.defaultModel = DefaultModelOf(agent, mo); }
    const Acp::ConfigOption* eo = Acp::FindEffortOption(info.options); if (!eo) eo = ChatKnownModels::EffortFor(agent);
    if (eo) for (const auto& c : eo->choices) if (ChatStore::ValidId(c.value) && !ChatOptions::IsAlias(c)) l.efforts.push_back({c.value, W(c.name), W(c.description)});
    return l;
}
// Réglages › Annotations « Pour un nouveau site » (Paper « Réglages › Annotations · B »): a site the chat remembers nothing
// for starts with the choices made there (agent, model · effort, mode line), as if just chosen for it; its first session
// makes them the site's own (ApplyDefaults → RememberSetting), so a later change in Réglages never touches a site that
// already has its own choices (« Chaque site garde ensuite son propre choix. »). Nothing chosen there: the chat's own start.
void SeedNewSite() {
    const auto start = projects.StartFor(site.origin, agentId); if (!start.fromNewSite) return;   // the site has its own choices: they win
    if (!turn.active && convo.data.items.empty() && AgentOf(start.agentId)) { agentId = start.agentId; agentChosen = true; }
    if (!sessionReady && pendingModel.empty()) pendingModel = start.model;      // model and effort: only for the agent they were chosen for
    if (!sessionReady && pendingEffort.empty()) pendingEffort = start.effort;
    pendingMode.clear(); pendingModeKind = start.modeKind;
    Diag(L"a new site: it starts with Réglages' choices for new sites");   // i18n-exempt: log detail
}
void EnsureInit() {
    if (uiInit) return; uiInit = true; EnsurePost(); LoadOptionsCache();
    ChatPanelView::Hooks h;
    h.message = [](const std::string& json) { OnPanelMessage(json); };
    // a page made in advance has no opening to time: its « created in N ms » counted from the browser's start (~68 h, general test of 24 Nov 2026)
    h.created = [](bool ok) { stats.createdAt = Ann::NowMs(); Diag(!ok ? std::wstring(L"panel WebView could not be created") : stats.requestedAt > 0 ? L"panel WebView created in " + Ann::Ms(stats.createdAt - stats.requestedAt) + L" ms" : std::wstring(L"panel WebView created in advance")); if (!ok) { if (BubbleOpen()) CloseBubble(true); ClosePanel(); } else Layout(); };   // F7: a bubble without its WebView closes
    h.first = [](int vk, bool repeat) { return ::DownloadsHoverEscape(UINT(vk), repeat); };
    h.accelerator = [](int vk) { const int cmd = Key(UINT(vk)); if (cmd) { view.AcceleratorHandled(); PostMessageW(window, Shortcut, WPARAM(cmd), 0); } };
    // its page was lost (src/chat-panel-view.h PageLost; never called from inside the view's own event): the chat's closed
    // state, as when its WebView could not be made (F7: an open bubble without its page closes too)
    h.crashed = [] { Diag(L"panel renderer failed: the panel is rebuilt at the next opening"); panelReady = false; if (BubbleOpen()) CloseBubble(true); if (Open()) ClosePanel(); view.Destroy(); };
    std::wstring exe = Ann::BrowserExe(); const auto slash = exe.find_last_of(L'\\');
    view.Init(std::move(h), (slash == std::wstring::npos ? std::wstring(L".") : exe.substr(0, slash)) + L"\\assets", !Ann::EnvVar(L"BROWSER_CHAT_DEVTOOLS").empty() && TestMode());
}
std::string preparedNonce;        // the mode's page the chat was last prepared for (Mode Commentaire: once per page, not per bubble)
// `force` (the panel's opening): every opening looks again (folder detection: a port is reused by other projects).
void PrepareChat(const std::shared_ptr<Tab>& t, bool force = false) {
    EnsureInit();
    ModelReadBusy();   // « Ton agent » × #128 v2: the chat's page / a bubble is being prepared — no model read before it is calm
    const auto now = ChatLocal::SiteOf(U8(t->uri));
    fileFolder = now.file ? W(ChatLocal::FolderOfFile(U8(t->uri)).folder) : std::wstring();
    if (!force && ChatTab() == t && now.origin == site.origin && preparedNonce == Ann::s.nonce) return;
    chatTab = t; preparedNonce = Ann::s.nonce;
    suggestion = {}; suggestionAsked = false;   // every opening looks again: a port is reused by other projects from one day to the next
    site = now; LoadProjects(); folder.clear(); folderAsk = false; folderChosen = false; folderInstead.clear(); pendingModeKind.clear();
    if (site.local && !projects.sites.count(site.origin)) SeedNewSite();   // Réglages › Annotations: nothing remembered for this site yet
    if (site.local) if (auto it = projects.sites.find(site.origin); it != projects.sites.end()) {
        if (ChatFolder::detail::IsDir(it->second.folder)) { folder = it->second.folder; folderChosen = it->second.chosen; folderInstead = it->second.instead; }
        if (!turn.active && convo.data.items.empty() && AgentOf(it->second.agentId)) { agentId = it->second.agentId; agentChosen = true; }
        pendingMode.clear();
        if (!sessionReady && pendingModel.empty()) pendingModel = it->second.model;
        if (!sessionReady && pendingEffort.empty()) pendingEffort = it->second.effort;   // V1.2: else Medium (ApplyDefaults)   // the model chosen for this site last time (applied when the session starts, if the agent still offers it)
    }
    if (!turn.active && (convo.data.head.id.empty() || convo.data.head.origin != site.origin)) NewConversation();
    if (!pendingOpen.id.empty() && (Ann::NowMs() - pendingOpen.at > 60000 || pendingOpen.origin == site.origin)) {   // QC chat 17: « Ouvrir « … » »
        const std::string id = pendingOpen.origin == site.origin && Ann::NowMs() - pendingOpen.at <= 60000 ? pendingOpen.id : std::string();
        pendingOpen = PendingOpen{};
        if (!id.empty() && !turn.active) SelectHistory(id);
    }
    if (post) KillTimer(post, DestroyTimer);
    if (Ann::connect.Visible()) Ann::connect.Close(false);   // the chat was asked for: the « Connecter un agent » modal (MCP) steps back
    DetectAgents([] { MaybeStartSession(); }); DetectFolder(); RefreshAnchored();
}
void OpenPanel() {
    auto t = Active(); if (!t || !Ann::s.active || Ann::ModeTab() != t || halted || !AskAvailable(t)) return;
    if (Open()) return;
    if (BubbleOpen()) CloseBubble(false);
    stats = OpenStats{}; stats.requestedAt = Ann::NowMs();
    PrepareChat(t, true);
    const bool reduced = Ann::Reduced(); const auto at = NativeChrome::Motion::Now();
    panelState = PanelState::Opening; slide.Snap(reduced ? 1.f : 0.f); slide.Set(1.f, at, reduced ? 0 : SlideInMs, AUI::Curves::band);
    ArmAgentIdle();   // an open panel gives the agent its long idle delay back
    if (!view.Usable(environment.p)) { view.Destroy(); panelReady = false; if (!view.Create(environment.p, window, CardView(PanelRect(slide.Value(at))))) { panelState = PanelState::Closed; Diag(L"panel WebView creation refused"); return; } }
    else view.Reparent(window, CardView(PanelRect(slide.Value(at))));   // Mode Commentaire: it may come back from the bubble
    view.Show(true);
    ::Layout();   // the page shrinks at once (one layout); the panel then slides over the canvas
    picking = site.local;
    SyncChromeBits();
    if (reduced) panelState = PanelState::Open; else AUI::Animator::Get().Request(&slideClient);
    if (panelReady) {
        SendLayout(false); SendThread(); SendState(); SJ::Value p = SJ::Value::Obj(); p.Set("active", SJ::Value::Bool(picking && !Ann::s.paused)); Send("pick.state", std::move(p));
        if (quietOpening) quietOpening = false;   // opened by the mode's start: the keyboard stays where it is
        else { SJ::Value f = SJ::Value::Obj(); f.Set("target", Str(std::string("composer"))); Send("focus", std::move(f)); view.Focus(); }
    }
    Ann::Announce(site.local ? std::wstring(TR(chat_announce_open)) : TRF(chat_announce_unavailable, TR(chat_disabled_not_local)));
    Diag(L"panel opened on " + W(site.origin) + (site.local ? L"" : L" (not local: disabled)") + (folder.empty() ? L", no folder yet" : L", folder " + folder));
}
void WarmBubble();
void FinishClose() {
    panelState = PanelState::Closed; if (!BubbleOpen()) view.Show(false);   // M5: the bubble may have taken the view during the slide
    ::Layout(); SyncChromeBits();
    if (post) SetTimer(post, DestroyTimer, PanelIdleMs(), nullptr);
    ArmAgentIdle();
    if (CommentLayout()) WarmBubble();   // R34 / R18: the panel is off screen: the page becomes the warm bubble now
}
void ClosePanel() {
    if (!Open()) return;
    const bool reduced = Ann::Reduced(); picking = false; aiming.clear(); ReleaseHeld(); if (post) KillTimer(post, HoverTimer);
    panelState = PanelState::Closing; slide.Set(0.f, NativeChrome::Motion::Now(), reduced ? 0 : SlideOutMs, AUI::Curves::band);
    openedByMode = quietOpening = false;
    if (reduced || !view.Exists()) FinishClose(); else AUI::Animator::Get().Request(&slideClient);
    Ann::Announce(TR(chat_announce_closed)); Diag(L"panel closed");
    if (Ann::s.active && Ann::s.paused) { Ann::Exit(L"chat closed while the selection was off"); return; }   // i18n-exempt: log reason — V1.4: nothing of the mode is left
    if (Ann::s.active) FocusChatPage();
}
void Toggle(bool keyboard) {
    (void)keyboard;
    // Lot R: the panel the mode opened by itself (« Panneau ») was never asked for: the first Ctrl+Maj+D asks for it —
    // the caret goes to its composer — and only the next one closes it.
    if (Open() && openedByMode) { openedByMode = quietOpening = false; SJ::Value f = SJ::Value::Obj(); f.Set("target", Str(std::string("composer"))); Send("focus", std::move(f)); view.Focus(); Diag(L"Ctrl+Maj+D on the panel opened with the mode: the caret goes to the composer"); return; }
    if (Open()) { ClosePanel(); return; }
    if (!Ann::s.active) { AnnotationCommand(AnnotateCommand); if (!Ann::s.active) return; }
    openedByMode = quietOpening = false;   // asked for by the user (even when the mode's start already opened it): its page takes the caret when it is ready
    if (CommentLayout() && Ann::ModeTab() == Active()) { SwitchLayout(false); return; }   // Ctrl+Maj+D: the chat panel (the band's « Panneau »)
    else if (Ann::ModeTab() != Active()) return;
    if (Open()) { SJ::Value f = SJ::Value::Obj(); f.Set("target", Str(std::string("composer"))); Send("focus", std::move(f)); view.Focus(); return; }   // the mode's start opened it: Ctrl+Maj+D puts the caret in it
    OpenPanel();
}
// O1 (R28 for the panel): in « Chat à droite », the panel's page is created and loaded (hidden) as soon as the mode is on,
// so its first image already shows the agent, its logo, the model · effort and the mode (never « ☆ Agent »).
void WarmPanel() {
    auto t = Active(); if (!t || !Ann::s.active || Ann::ModeTab() != t || halted || CommentLayout() || Shown() || !AskAvailable(t)) return;
    if (WarmHeldBack()) return;   // QA only
    EnsureInit(); PrepareChat(t);
    if (view.Usable(environment.p) || view.Creating()) return;
    view.Destroy(); panelReady = false;
    stats.requestedAt = stats.createdAt = stats.readyAt = 0;   // made in advance: no opening to time (the log said ~68 h)
    if (view.Create(environment.p, window, CardView(PanelRect(0.f)))) { view.Show(false); panelWarm = true; Diag(L"panel WebView created in advance (Chat a droite)"); }   // i18n-exempt: log detail
    DetectAgents([] { MaybeStartSession(); });   // O1: its agent too: the model and effort are known before the panel shows
}
// Lot R (owner's request, 2026-11-24): in « Panneau » the chat is there as soon as the mode starts — its empty view with
// its suggestions — so the page keeps its box when the first element is picked (it used to shrink at that click).
// Opened by the mode, not asked for by the user: the keyboard stays where it is (the page, the « Connecter un agent »
// modal or the tutorial that may follow) and the mode's launch rules still see « no chat asked » (AskedFor).
// « Commentaire »: unchanged, no panel (the bubble).
void OpenAtModeStart() {
    if (Open() || CommentLayout()) return;
    quietOpening = true; OpenPanel();
    if (Open()) { openedByMode = true; Diag(L"panel opened with the mode (Panneau): the page keeps its box at the first element"); }
    else quietOpening = false;
}
bool AskedFor() { return Open() && !openedByMode; }
void ModeEntered() { ModelReadBusy(); SyncChromeBits(); if (CommentLayout()) { if (auto t = Active(); t && AskAvailable(t)) PrepareChat(t); SyncMarks(); } else OpenAtModeStart(); }   // M16: the chat's tab is set at once (a reload before the first click kept the mode off)
void CoolBubble();
void ModeExited() { openedByMode = quietOpening = false; rearmOwed = false; if (post) { KillTimer(post, RearmTimer); KillTimer(post, MarkTimer); } CloseBubble(false); CoolBubble(); ForgetPage(); if (Open()) ClosePanel(); if (Ann::uiReady) Ann::banner.SetChat(false, false); }
bool KeepsMode(const std::shared_ptr<Tab>& t) { return (Open() || CommentLayout()) && t && ChatTab() == t; }   // Mode Commentaire: the frames of the page's conversations come back after a reload
void PageNavigating(const std::shared_ptr<Tab>&) { rearmOwed = true; rearmTries = 0; aiming.clear(); ReleaseHeld(); if (EnsurePost()) SetTimer(post, RearmTimer, 250, nullptr); }

// ---------------------------------------------------------------- panel -> host (contract B §5)
struct Msg {
    const SJ::Value& v;
    std::string Text(const char* key, std::size_t max) const { const auto* p = v.Get(key); return p && p->IsString() && p->string.size() <= max ? p->string : std::string(); }
    std::string Id(const char* key) const { const std::string s = Text(key, 128); return ChatStore::ValidId(s) ? s : std::string(); }
    bool Has(const char* key) const { return v.Get(key) != nullptr; }
    bool Flag(const char* key) const { const auto* p = v.Get(key); return p && p->IsBool() && p->boolean; }
    std::vector<std::string> Ids(const char* key, std::size_t max) const { std::vector<std::string> out; if (const auto* p = v.Get(key); p && p->IsArray()) for (const auto& i : p->items) if (i.IsString() && ChatStore::ValidId(i.string) && out.size() < max) out.push_back(i.string); return out; }
};
std::string LastUserText() { for (auto it = convo.data.items.rbegin(); it != convo.data.items.rend(); ++it) { const auto* ty = it->Get("type"); const auto* tx = it->Get("text"); if (ty && ty->string == "message.user" && tx && tx->IsString()) return tx->string; } return ""; }
void SendOrQueue(const std::string& text, const std::vector<std::string>& els, const std::vector<std::string>& atts) {
    if (text.find_first_not_of(" \t\r\n") == std::string::npos && els.empty() && atts.empty()) return;
    if (!Usable()) return;
    TakeShownAside();   // C2: shown aside and nothing runs any more: its message goes to ITS conversation
    if (turn.active) { Queued q{NewId("q_"), text, els, atts}; if (aside.on) q.convId = aside.c.data.head.id; queue.push_back(std::move(q)); SendQueue(); RefreshWaitStrip(); SyncMarks(); }
    else StartTurn(text, els, atts);
}
void AddAttachment(const std::string& name, const std::string& mime, std::string base64) {
    static const char* allowed[] = {"image/png", "image/jpeg", "image/webp", "image/gif"}; bool ok = false; for (auto* m : allowed) ok = ok || mime == m;
    auto bytes = std::make_shared<std::string>(); auto thumb = std::make_shared<std::string>(); auto data = std::make_shared<std::string>(std::move(base64));
    auto refuse = [] { Problem p; p.title = TR(chat_err_image_title); p.message = TR(chat_err_image); p.retry = false; SendError(p, "", "composer", false); };
    // QC chat 2: the 11th image says its own reason (10 at most), not the size and kinds of an image
    if (composerAttachments.size() >= 10) { Problem p; p.title = TR(chat_err_image_title); p.message = TR(chat_err_image_count); p.retry = false; SendError(p, "", "composer", false); return; }
    if (!ok || data->empty() || data->size() > (12u << 20)) { refuse(); return; }   // 12 MiB of base64 = the 9 MiB of a file
    Ann::Run([bytes, thumb, data] { if (AH::Base64Decode(*data, *bytes)) *thumb = ThumbDataUrl(*bytes, 160, 160); },
             [thumb, data, name, mime, refuse] {
                 if (thumb->empty()) { refuse(); return; }
                 Attachment a; a.id = NewId("at_"); a.name = ChatPrompt::OneLine(name.empty() ? "image" : name, 120); a.mime = mime; a.base64 = std::move(*data); a.thumb = *thumb;
                 SJ::Value m = SJ::Value::Obj(); m.Set("attachment", AttachmentRef(a)); composerAttachments[a.id] = std::move(a); Send("attachment.added", std::move(m));
             });
}
void PickImage() {
    IFileOpenDialog* dlg = nullptr; std::wstring path;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))) || !dlg) return;
    const std::wstring label = TR(chat_image_pick_title); COMDLG_FILTERSPEC spec[] = {{label.c_str(), L"*.png;*.jpg;*.jpeg;*.webp;*.gif"}};
    dlg->SetFileTypes(1, spec); dlg->SetTitle(label.c_str());
    DWORD opts = 0; dlg->GetOptions(&opts); dlg->SetOptions(opts | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_NOCHANGEDIR);
    if (SUCCEEDED(dlg->Show(window))) { IShellItem* item = nullptr; if (SUCCEEDED(dlg->GetResult(&item)) && item) { PWSTR p = nullptr; if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p)) && p) { path = p; CoTaskMemFree(p); } item->Release(); } }
    dlg->Release(); if (path.empty()) return;
    std::string bytes; if (!ChatStore::ReadFile(path, bytes, 9u << 20)) {
        WIN32_FILE_ATTRIBUTE_DATA fa{}; const bool heavy = GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fa) && ((std::uint64_t(fa.nFileSizeHigh) << 32) | fa.nFileSizeLow) > (9u << 20);
        Problem p; p.title = TR(chat_err_image_title); p.message = heavy ? TR(chat_err_image_heavy) : TR(chat_err_image); p.retry = false; SendError(p, "", "composer", false); return; }   // QC chat 2: too heavy says so
    std::wstring ext = path.substr(path.find_last_of(L'.') + 1); for (auto& c : ext) c = towlower(c);
    AddAttachment(U8(ChatFolder::Name(path)), ext == L"png" ? "image/png" : ext == L"gif" ? "image/gif" : ext == L"webp" ? "image/webp" : "image/jpeg", Base64(bytes));
}
void Mentions(const std::string& query) {
    struct Out { std::vector<std::pair<std::string, std::string>> files; }; auto out = std::make_shared<Out>(); const std::wstring dir = folder;
    std::wstring needle = W(query); for (auto& c : needle) c = towlower(c);
    SJ::Value els = SJ::Value::Arr(); for (const auto& e : composerElements) els.Push(ElementRef(e.second));
    auto reply = [query, out](SJ::Value elements) {
        SJ::Value files = SJ::Value::Arr(); for (const auto& f : out->files) { SJ::Value o = SJ::Value::Obj(); o.Set("path", Str(f.first)); o.Set("dir", Str(f.second)); files.Push(std::move(o)); }
        SJ::Value m = SJ::Value::Obj(); m.Set("query", Str(query)); m.Set("elements", std::move(elements)); m.Set("files", std::move(files)); Send("mentions", std::move(m)); };
    if (dir.empty()) { reply(std::move(els)); return; }
    auto shared = std::make_shared<SJ::Value>(std::move(els));
    Ann::Run([out, dir, needle] {   // bounded walk of the project folder: 6 levels, 6000 entries, the snapshot store's excluded folders
            const auto excluded = CS::DefaultExcludedDirectories(); int visited = 0;
            std::function<void(const std::wstring&, const std::wstring&, int)> walk = [&](const std::wstring& abs, const std::wstring& rel, int depth) {
                WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW((abs + L"\\*").c_str(), &fd); if (h == INVALID_HANDLE_VALUE) return;
                do {
                    const std::wstring name = fd.cFileName; if (name == L"." || name == L".." || ++visited > 6000 || out->files.size() >= 20) continue;
                    if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
                    const std::wstring r = rel.empty() ? name : rel + L"/" + name;
                    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                        bool skip = false; std::string low = U8(name); for (auto& c : low) c = char(std::tolower(static_cast<unsigned char>(c))); for (const auto& x : excluded) skip = skip || low == x;
                        if (!skip && depth < 6) walk(abs + L"\\" + name, r, depth + 1);
                    } else { std::wstring low = r; for (auto& c : low) c = towlower(c); if (needle.empty() || low.find(needle) != std::wstring::npos) out->files.emplace_back(U8(r), U8(rel)); }
                } while (FindNextFileW(h, &fd));
                FindClose(h); };
            walk(dir, L"", 0);
        },
        [reply, shared] { reply(std::move(*shared)); });
}
// QC chat 13 (Designer, board « Modifier un message, images et éléments gardés »): the editor says before the send which
// files would go back (a switch, on by default), sends the message's elements and images again, and stays open until
// the answer — a failure keeps the text, the parts and the queue (`edit.failed`, or the restore's own `turn.undone`).
// The files changed since a message: those of the turns after it not already undone. `index`: the message's item.
std::vector<std::string> EditFiles(const std::string& messageId, std::size_t& index) {
    index = convo.data.items.size(); std::vector<std::string> files;
    for (std::size_t i = 0; i < convo.data.items.size(); ++i) {
        const auto& item = convo.data.items[i]; const auto* ty = item.Get("type"); if (!ty) continue;
        if (ty->string == "message.user") { const auto* id = item.Get("id"); if (id && id->string == messageId) index = i; }
        if (index < convo.data.items.size() && ty->string == "turn.end") { const auto* un = item.Get("undone"); const auto* ch = item.Get("changes");
            if (!(un && un->IsBool() && un->boolean) && ch && ch->IsArray()) for (const auto& c : ch->items) if (const auto* p = c.Get("path"); p && p->IsString() && files.size() < 40 && std::find(files.begin(), files.end(), p->string) == files.end()) files.push_back(p->string); }
    }
    return files;
}
void EditFailed(const std::string& messageId, const char* why, const std::wstring& message) {
    SJ::Value m = SJ::Value::Obj(); m.Set("messageId", Str(messageId)); m.Set("why", Str(std::string(why))); m.Set("message", Str(message));
    Diag(L"edit not sent: " + W(std::string(why)));   // i18n-exempt: log detail
    Send("edit.failed", std::move(m));
}
// The editor opens: the files that would go back (none when nothing can: no snapshot of the turn after it).
void EditOpen(const std::string& messageId) {
    if (messageId.size() < 2 || messageId[0] != 'u') return;
    std::size_t index = 0; auto files = EditFiles(messageId, index);
    if (index >= convo.data.items.size()) return;
    if (!snapshotOfTurn.count(messageId.substr(1))) files.clear();
    SJ::Value m = SJ::Value::Obj(); m.Set("messageId", Str(messageId)); SJ::Value fs = SJ::Value::Arr(); for (const auto& f : files) fs.Push(Str(f)); m.Set("files", std::move(fs));
    Send("edit.files", std::move(m));
}
void EditMessage(const std::string& messageId, const std::string& text, const std::vector<std::string>& elementIds, const std::vector<std::string>& attachmentIds, bool restore) {
    if (messageId.size() < 2 || messageId[0] != 'u') return;
    if (turn.active) { EditFailed(messageId, "busy", TR(chat_edit_fail_busy)); return; }
    // the review of 18 Dec: a site that is not local is not « no project folder » — its own cause, its own next step
    if (!Usable()) { if (!site.local) EditFailed(messageId, "notLocal", TR(chat_edit_fail_not_local)); else EditFailed(messageId, "unusable", TR(chat_edit_fail_unusable)); return; }
    const std::string turnId = messageId.substr(1); std::size_t index = 0; EditFiles(messageId, index);
    if (index >= convo.data.items.size()) { EditFailed(messageId, "gone", TR(chat_edit_fail_message_gone)); return; }
    // the parts the editor kept, as they were sent (never the thread's names and thumbnails only)
    SentParts parts; const auto kept = sentPartsConvo == convo.data.head.id ? sentParts.find(turnId) : sentParts.end(); bool missing = false;
    for (const auto& id : elementIds) { const Element* e = nullptr; if (kept != sentParts.end()) for (const auto& x : kept->second.elements) if (x.id == id) e = &x; if (e) parts.elements.push_back(*e); else missing = true; }
    for (const auto& id : attachmentIds) { const Attachment* a = nullptr; if (kept != sentParts.end()) for (const auto& x : kept->second.attachments) if (x.id == id) a = &x; if (a) parts.attachments.push_back(*a); else missing = true; }
    if (missing) { EditFailed(messageId, "parts", TR(chat_edit_fail_parts)); return; }
    auto resend = [index, text, parts, messageId]() mutable {
        if (turn.active || !Usable()) { if (turn.active) EditFailed(messageId, "busy", TR(chat_edit_fail_busy)); else if (!site.local) EditFailed(messageId, "notLocal", TR(chat_edit_fail_not_local)); else EditFailed(messageId, "unusable", TR(chat_edit_fail_unusable)); return; }   // nothing erased: the editor keeps it all
        if (index < convo.data.items.size()) convo.data.items.erase(convo.data.items.begin() + std::ptrdiff_t(index), convo.data.items.end());
        RebuildTurnMaps(); SendThread();
        std::vector<std::string> els, atts;
        for (auto& e : parts.elements) { e.annId.clear(); e.annSite.clear(); e.token.clear(); e.closeResolved = false; e.closeSummary.clear(); els.push_back(e.id); composerElements[e.id] = std::move(e); }   // a new request: its own annotation
        for (auto& a : parts.attachments) { atts.push_back(a.id); composerAttachments[a.id] = std::move(a); }
        StartTurn(text, els, atts);
    };
    // a restore that fails says why with its own `turn.undone` (the panel shows it in the editor); nothing is sent then
    // asked to put the files back but the turn's snapshot is gone (since the editor opened): said, nothing resent — never a
    // resend that silently puts nothing back (the panel turns its switch off)
    if (restore && !snapshotOfTurn.count(turnId)) { EditFailed(messageId, "restoreGone", TR(chat_edit_fail_gone)); return; }
    if (restore) Undo(turnId, "", true, [resend](bool ok) mutable { if (ok) resend(); }); else resend();
}
// Designer (17 Dec 2026): the finished-annotations list asks where each element is (`annotation.where`): on the page shown
// (« here »), gone from it, or on another page (its site and path, no query nor fragment). The host asks again for the
// last list when the page changes (ScriptReady: a navigation, a reload), and for one row when its click finds nothing.
// No polling. A page whose script cannot answer leaves its rows clickable (as before).
std::string PageNoQuery(const std::string& url) { const auto cut = url.find_first_of("?#"); return cut == std::string::npos ? url : url.substr(0, cut); }
std::string PathOfPage(const std::string& url) {
    const std::string p = PageNoQuery(url); const auto o = p.find("://"); const auto slash = p.find('/', o == std::string::npos ? 0 : o + 3);
    return slash == std::string::npos ? std::string("/") : p.substr(slash);
}
bool SamePage(const std::string& a, const std::string& b) { const auto o = BA::SiteOrigin(a); return !o.empty() && o == BA::SiteOrigin(b) && PathOfPage(a) == PathOfPage(b); }
std::string PageLabelOf(const std::string& url) {   // « localhost:5173/checkout »: the site and the path only
    std::string host = BA::SiteOrigin(url); if (const auto s = host.find("://"); s != std::string::npos) host = host.substr(s + 3);
    const std::string path = PathOfPage(url);
    return path == "/" ? host : host + path;
}
void AnnWhere(const std::vector<std::string>& ids, bool remember) {
    if (remember) annWhereIds = ids;
    auto t = ChatTab(); if (!t || ids.empty()) return;
    struct Fact { std::string id, selector, url; };
    auto facts = std::make_shared<std::vector<Fact>>(); for (const auto& id : ids) facts->push_back(Fact{id, "", ""});
    const std::string page = U8(t->uri);
    Ann::Run([facts] {
                std::lock_guard<std::mutex> g(Ann::writeLock);
                for (auto& f : *facts) { BA::Entry e; if (f.id.rfind("ann_", 0) == 0 && Ann::Store().Find(f.id, e).ok()) { f.selector = e.annotation.target.selector; f.url = e.annotation.source.url; } }
            }, [facts, page] {
                auto t = ChatTab(); if (!t || U8(t->uri) != page) return;   // another page meanwhile: its own evaluation answers
                for (auto& f : *facts) if (f.selector.empty()) if (const auto it = annotationTargets.find(f.id); it != annotationTargets.end()) f.selector = it->second.selector;   // learnt in this session
                SJ::Value sels = SJ::Value::Arr(); auto asked = std::make_shared<std::vector<std::size_t>>();
                for (std::size_t i = 0; i < facts->size(); ++i) { const auto& f = (*facts)[i]; if (!f.selector.empty() && (f.url.empty() || SamePage(f.url, page))) { sels.Push(Str(f.selector)); asked->push_back(i); } }
                auto answer = [facts, page, asked](const std::string& json) {
                    SJ::Value v; const bool known = !json.empty() && SJ::Parse(json, v) && v.IsArray();
                    std::vector<char> here(facts->size(), 0);
                    for (std::size_t k = 0; k < asked->size(); ++k) here[(*asked)[k]] = !known || (k < v.items.size() && v.items[k].IsBool() && v.items[k].boolean);
                    SJ::Value items = SJ::Value::Arr(); int off = 0;
                    for (std::size_t i = 0; i < facts->size(); ++i) {
                        const auto& f = (*facts)[i]; SJ::Value o = SJ::Value::Obj(); o.Set("id", Str(f.id));
                        if (here[i]) o.Set("at", Str(std::string("here")));
                        else if (!f.selector.empty() && !f.url.empty() && !SamePage(f.url, page)) { o.Set("at", Str(std::string("other"))); o.Set("page", Str(PageLabelOf(f.url))); ++off; }
                        else { o.Set("at", Str(std::string("gone"))); ++off; }
                        items.Push(std::move(o));
                    }
                    if (off) Diag(L"annotation.where: " + std::to_wstring(off) + L" of " + std::to_wstring(facts->size()) + L" elements not on the page shown");   // i18n-exempt: log detail
                    SJ::Value m = SJ::Value::Obj(); m.Set("items", std::move(items)); Send("annotation.where", std::move(m));
                };
                if (asked->empty()) { answer("[]"); return; }
                Query(t, L"has", W(SJ::Serialize(sels)), answer);
            });
}
void SendTonAgent(); bool TonAgentMessage(const std::string& type, const SJ::Value& v);   // « Ton agent »: the first message's block (src/chat-ton-agent.h)
void OnPanelMessage(const std::string& json) {
    SJ::Limits lim; lim.maxBytes = 13u << 20; lim.maxStringBytes = 13u << 20; lim.maxDepth = 12; lim.maxItems = 4096;
    SJ::Value v; if (!SJ::Parse(json, v, nullptr, lim) || !v.IsObject()) { Diag(L"panel message unreadable: ignored"); return; }
    const Msg m{v}; const std::string type = m.Text("type", 64);
    const auto* ver = v.Get("v"); if (!ver || !ver->IsNumber() || !ver->integral || ver->integer != 1) { Diag(L"panel message with another protocol version: ignored"); return; }
    if (json.size() > (256u << 10) && type != "attachImage") { Diag(L"panel message too large (" + W(type) + L"): ignored"); return; }
    if (type == "ready") {
        panelReady = true; stats.readyAt = Ann::NowMs();
        Diag((stats.requestedAt > 0 ? L"panel ready " + Ann::Ms(stats.readyAt - stats.requestedAt) + L" ms after the request" : std::wstring(L"panel ready in advance")) + L" (build " + W(m.Text("build", 64)) + L")");
        Send("hello", HelloMessage()); if (BubbleOpen()) SendLayout(true); else SendLayout(false);   // R34: the layout the page needs, always first
        if (BubbleOpen()) BubblePageReady();   // C1: a bubble that waited for this page shows with its acknowledgement (never empty)
        SendState(); SendThread(); SendTonAgent(); SendCommands(); SendQueue();   // C1 (review R): were left in the comment above — a bubble opened before the page was ready got no thread; « Ton agent »'s block after the thread (journeys C1, night of 25/11: the bubble's size published before its conversation)
        if (!BubbleOpen() && !BubbleWarm())   // R35: the panel's draft (its chips) stays the panel's
            for (const auto& e : composerElements) { SJ::Value a = SJ::Value::Obj(); a.Set("element", ElementRef(e.second)); Send("element.attached", std::move(a)); }
        for (const auto& a : composerAttachments) { SJ::Value x = SJ::Value::Obj(); x.Set("attachment", AttachmentRef(a.second)); Send("attachment.added", std::move(x)); }
        for (const auto& s : activeStrips) Send("strip", s.second);
        // the cards still waiting were sent again by SendThread (after its thread.reset)
        {   SJ::Value p = SJ::Value::Obj(); p.Set("active", SJ::Value::Bool(picking && !Ann::s.paused)); Send("pick.state", std::move(p)); }
        if (quietOpening && !BubbleOpen()) quietOpening = false;   // the panel opened by the mode's start: no focus taken (the page, a modal or the tutorial has it)
        else if (Open() || BubbleOpen()) { SJ::Value f = SJ::Value::Obj(); f.Set("target", Str(std::string("composer"))); Send("focus", std::move(f)); view.Focus(); }
        return;
    }
    if (!panelReady) return;
    if (TonAgentMessage(type, v)) return;   // « Ton agent »: agents.setup.*
    if (type == "send") {
        const std::string text = m.Text("text", 400000);
        { auto ids = m.Ids("elements", 10); extern bool HoldForAnchor(const std::string&, const std::vector<std::string>&, const std::vector<std::string>&); if (HoldForAnchor(text, ids, m.Ids("attachments", 10))) return; AddAnchorElement(ids); SendOrQueue(text, ids, m.Ids("attachments", 10)); } return;   // Mode Commentaire: + the bubble's element
    }
    if (type == "element.hover") {   // R26 (P -> H, H2's peek): the element of a chip, shown in the page while it is hovered
        const std::string id = m.Text("id", 64); const auto* a = v.Get("active"); const bool active = a && a->IsBool() && a->boolean;
        std::string selector;
        if (auto it = composerElements.find(id); it != composerElements.end()) selector = it->second.selector;
        else for (const auto& e : turn.elements) if (e.id == id) { selector = e.selector; break; }
        if (active && selector.empty()) return;
#if CHAT_HAS_TRANSITION
        Query(ChatTab(), L"peek", W(AnnotationHost::PeekArg(selector, active)), nullptr);
#else
        (void)active;
#endif
        return;
    }
    // Case 15 (contract 1.4 « annotation.show »): a row of the « terminées » chip — its element brought on screen (soft scroll)
    // and framed a moment, as the chips' peek does (R26). Its selector comes from this session (the element sent with the
    // message, a list / get result) or else from the annotation store by its id; gone, or on another page: nothing on screen, the log says why.
    if (type == "annotation.show") {
        const std::string id = m.Text("id", 64);
        const auto show = [id](const std::string& selector) {
#if CHAT_HAS_TRANSITION
            // Designer (17 Dec 2026): its element left since the list asked (or the page changed): the row says why
            auto t = ChatTab(); if (!t) return;
            SJ::Value one = SJ::Value::Arr(); one.Push(Str(selector));
            Query(t, L"has", W(SJ::Serialize(one)), [id, selector](const std::string& r) {
                if (r == "[false]") { Diag(L"annotation.show: its element is not on the page shown"); AnnWhere({id}, false); return; }   // i18n-exempt: log detail
                if (auto t2 = ChatTab()) { Query(t2, L"peek", W(AnnotationHost::PeekArg(selector, true)), nullptr); if (post) SetTimer(post, PeekTimer, 1600, nullptr); }
            });
#else
            (void)selector; (void)id;
#endif
        };
        if (const auto it = annotationTargets.find(id); it != annotationTargets.end() && !it->second.selector.empty()) { show(it->second.selector); return; }
        // Not learnt in this session (a conversation opened again): read from the annotation store by its id, off the UI thread.
        // Gone, or its element on another page: the same as the message's element card — nothing on screen, the log says why.
        if (id.rfind("ann_", 0) != 0) { Diag(L"annotation.show: not an annotation id"); return; }   // i18n-exempt: log detail
        auto found = std::make_shared<ChatTools::TargetFacts>();
        Ann::Run([id, found] {
                BA::Entry e; std::lock_guard<std::mutex> g(Ann::writeLock);
                if (Ann::Store().Find(id, e).ok()) { found->id = id; found->selector = e.annotation.target.selector; found->name = e.annotation.target.accessibleName; }
            }, [id, found, show] {
                if (found->selector.empty()) { Diag(L"annotation.show: annotation not in the store, or without a selector"); AnnWhere({id}, false); return; }   // i18n-exempt: log detail
                if (annotationTargets.size() < 2000) annotationTargets[id] = *found;
                show(found->selector);
            });
        return;
    }
    if (type == "annotation.where") { AnnWhere(m.Ids("ids", 50), true); return; }   // Designer 17 Dec: the finished-annotations list opened
    if (type == "bubble.size") {   // contract B 1.8, + R3 overflow (§20)
        const auto* w = v.Get("width"); const auto* h = v.Get("height"); if (!w || !h || !w->IsNumber() || !h->IsNumber()) return;
        auto edge = [&](const char* k) { const auto* e = v.Get(k); return e && e->IsNumber() && e->number >= 0 && e->number <= 10000 ? int(e->number) : 0; };
        const auto* rz = v.Get("resized");   // R40: a size chosen with the handle
        OnBubbleSize(int(w->number), int(h->number), {edge("overflowTop"), edge("overflowRight"), edge("overflowBottom"), edge("overflowLeft")}, rz && rz->IsBool() && rz->boolean);
        // Region handshake: the region this size asks for is on the window now (or kept for the reveal, nothing shown before
        // it): the page may draw a menu out of the surface (it waited for this, unseen — panel.js whenRegion)
        if (const auto* sq = v.Get("seq"); sq && sq->IsNumber() && sq->number >= 1 && sq->number <= 9007199254740991.0 && sq->number == std::floor(sq->number)) {
            SJ::Value a = SJ::Value::Obj(); a.Set("seq", SJ::Value::Int(std::int64_t(sq->number))); Send("bubble.region", std::move(a));
        }
        return;
    }
    if (type == "stop") { StopTurn(); return; }
    if (type == "queue.sendNow") { const std::string id = m.Id("id"); for (auto it = queue.begin(); it != queue.end(); ++it) if (it->id == id) { Queued q = std::move(*it); queue.erase(it); queue.push_front(std::move(q)); break; } queueHeldForAgent = false; if (turn.active) StopTurn(); else ProcessQueue(); SendQueue(); return; }   // « Ton agent »: the person's choice lifts a hold
    if (type == "queue.remove" && m.Id("id") == "held") { void CancelHeld(); CancelHeld(); return; }   // queue: the cross of a held message
    if (type == "queue.remove") { const std::string id = m.Id("id"); queue.erase(std::remove_if(queue.begin(), queue.end(), [&](const Queued& q) { return q.id == id; }), queue.end()); SendQueue(); return; }
    if (type == "permission.respond") {
        const std::string request = m.Id("requestId"), option = m.Id("optionId"); if (request.empty() || !session) return;
        if (In(ModesOf(agentId, agentInfo[agentId]).map.never, option)) { Diag(L"permission answer refused: a mode that asks for nothing"); return; }   // SEC-02 (review): never forwarded, whatever the page sends
        // one answer per request: a request that no longer waits (answered, withdrawn) is answered nothing more
        const auto asked = waitingPermissions.find(request);
        if (asked == waitingPermissions.end()) { Diag(L"permission answer ignored: the request no longer waits"); return; }
        const bool refused = RefusingOption(asked->second, option); const std::string tool = AskedTool(asked->second);
        session->RespondPermission(request, option); waitingPermissions.erase(request); Diag(L"permission answered: " + W(option));
        if (refused) MarkRefused(tool);
        if (const std::string text = m.Text("message", 400000); text.find_first_not_of(" \t\r\n") != std::string::npos) { queue.push_front({NewId("q_"), text, {}, {}}); SendQueue(); }
        return;
    }
    if (type == "setModel") {
        const std::string id = m.Id("id"), agent = m.Id("agentId"); if (id.empty()) return;
        if (aside.on) {   // E3: another element's turn runs — never its session; this conversation gets it at its own start
            pendingModel = id; RememberSetting(&ChatStore::Project::model, id); if (session) choicesOwed |= OwedModel;   // M: the running session gets it when its turn ends
            MarkSwitch(agent.empty() ? agentId : agent, id); SendState(); return;
        }
        if (!agent.empty() && agent != agentId) { SwitchAgent(agent, id); return; }
        const auto* o = Acp::FindModelOption(agentInfo[agentId].options);
        const bool changed = id != (pendingModel.empty() ? (o ? o->currentValue : std::string()) : pendingModel);
        if (session && sessionReady && o) { session->SetConfigOption(o->id, id); askedModel = ChatOptions::Asked{id, Ann::NowMs()}; } else pendingModel = id;
        RememberSetting(&ChatStore::Project::model, id);   // M: the site's from now on — every new session, bubble or panel
        if (changed) MarkSwitch(agentId, id);   // R42: the same agent, another model — the next message, the same session
        return;
    }
    if (type == "setEffort") {
        const std::string id = m.Id("id"); const auto* o = Acp::FindEffortOption(agentInfo[agentId].options); if (id.empty()) return;
        if (aside.on) { pendingEffort = id; RememberSetting(&ChatStore::Project::effort, id); if (session) choicesOwed |= OwedEffort; SendState(); return; }   // E3; M: the running session gets it when its turn ends
        if (session && sessionReady && o) { session->SetConfigOption(o->id, id); askedEffort = ChatOptions::Asked{id, Ann::NowMs()}; } else pendingEffort = id;
        RememberSetting(&ChatStore::Project::effort, id);   // V1.2: the next sessions start with it (else Medium)
        return;
    }
    if (type == "setMode") {
        const std::string id = m.Id("id"); if (id.empty()) return; const auto mv = ModesOf(agentId, agentInfo[agentId]);
        if (!mv.list.empty() && KindOfMode(mv, id) == "other" && std::none_of(mv.list.begin(), mv.list.end(), [&](const ModeEntry& e) { return e.id == id; })) return;   // not a mode the agent offers
        RememberSetting(&ChatStore::Project::mode, id);   // M9 (coordinator): remembered for the site, given to every new session
        if (aside.on) { pendingMode = id; if (session) choicesOwed |= OwedMode; Diag(L"mode chosen aside: « " + W(id) + L" » (the running session gets it when its turn ends)"); SendState(); return; }   // E3: never the running session of another element   // i18n-exempt: log detail
        SetAgentMode(id);
        return;
    }
    if (type == "setAgent") { SwitchAgent(m.Id("id"), ""); return; }
    if (type == "agent.connect") { Connect(m.Id("agentId").empty() ? agentId : m.Id("agentId"), m.Id("methodId")); return; }
    if (type == "agent.prepare") { const std::string id = m.Id("agentId").empty() ? agentId : m.Id("agentId"); PrepareAgent(id, [](bool ok) { if (ok) MaybeStartSession(); }); return; }
    if (type == "pickElement") { Ann::SetSelecting(m.Flag("active")); SelectionChanged(); return; }   // V1.4: the aim button switches the selection on / off (the chat stays)
    if (type == "element.remove") { composerElements.erase(m.Id("id")); return; }
    if (type == "attachImage") { if (m.Text("source", 16) == "picker") { struct Modal { Modal() { extern void BubbleModal(bool); BubbleModal(true); } ~Modal() { extern void BubbleModal(bool); BubbleModal(false); } } modal; PickImage(); } else AddAttachment(m.Text("name", 300), m.Text("mime", 40), m.Text("data", 13u << 20)); return; }
    if (type == "attachment.remove") { composerAttachments.erase(m.Id("id")); return; }
    if (type == "mention.query") { Mentions(m.Text("query", 200)); return; }
    if ((type == "folder.use" || type == "folder.choose") && !site.local) return;   // no folder for a site that is not local
    if ((type == "folder.use" || type == "folder.choose") && turn.active) { Diag(L"folder change asked during a turn: ignored"); return; }
    if (type == "folder.use") { const std::wstring path = W(m.Text("path", 2048)); if (!suggestion.folder.empty() && path == suggestion.folder) SetFolder(path); else Diag(L"folder.use with a path that was not proposed: ignored"); return; }
    if (type == "folder.choose") { ChooseFolder(); return; }
    if (type == "undo.turn") { Undo(m.Id("turnId"), ""); return; }
    // QC chat 14: « Revenir » sends its turn too — the answer to a checkpoint the host no longer maps still reaches its question
    if (type == "checkpoint.restore") { const std::string cp = m.Id("checkpointId"); std::string t; for (const auto& p : checkpointOfTurn) if (p.second == cp) t = p.first; if (t.empty()) t = m.Id("turnId"); if (!cp.empty()) Undo(t, cp, true); return; }
    if (type == "checkpoint.viewChanges") { ViewChanges(m.Id("turnId"), m.Text("path", 1024)); return; }
    if (type == "plan.run") {
        if (turn.active && !turn.planPermission.empty() && session) {   // M: the mode the agent goes to is kept (KeepModeAfterPlan)
            // SEC-02: by id, the option that keeps every next change asking (never « bypass permissions », never by position)
            const auto mv = ModesOf(agentId, agentInfo[agentId]); const std::string allow = ChatOptions::PlanRunOption(turn.planOptions, mv.map.ask, mv.map.automatic, mv.map.never);
            if (allow.empty() || !ChatStore::ValidId(allow)) {   // none: the gate keeps asking, the plan's buttons come back
                Diag(L"plan gate: no option keeps the permissions, nothing answered");   // i18n-exempt: log detail
                if (auto it = turn.itemOf.find(turn.planId); it != turn.itemOf.end()) { SJ::Value again = SJ::Value::Obj(); for (const auto& f : convo.data.items[it->second].members) if (f.first != "type") again.Set(f.first, f.second); Send("plan", std::move(again)); }
                return;
            }
            turn.planLaunched = true; session->RespondPermission(turn.planPermission, allow); turn.planPermission.clear(); Diag(L"plan launched with « " + W(allow) + L" »"); return; }   // i18n-exempt: log detail
        // a plan given as plain updates (no gate): leave Plan mode for the first « ask » mode, then say go
        const auto mv = ModesOf(agentId, agentInfo[agentId]); std::string next; for (const auto& md : mv.list) if (next.empty() && md.kind == "ask") next = md.id; for (const auto& md : mv.list) if (next.empty() && md.kind != "plan") next = md.id;
        RememberSetting(&ChatStore::Project::mode, ChatOptions::ModeAfterPlan(true, next, KindOfMode(mv, next)));   // M: the user launched the plan — the next element does not start in « Planifier » again
        if (!next.empty() && session && sessionReady) SetAgentMode(next);
        SendOrQueue(T8(I18n::Id::chat_prompt_run_plan), {}, {}); return;
    }
    if (type == "plan.edit") { if (turn.active && !turn.planPermission.empty() && session) { std::string reject; for (const auto& o : turn.planOptions) if (reject.empty() && o.kind.rfind("reject", 0) == 0) reject = o.id; session->RespondPermission(turn.planPermission, reject); turn.planPermission.clear(); } return; }
    if (type == "conversation.rename") {   // R11: a double click on the title, then Entrée
        const std::string id = m.Id("id"), title = ChatPrompt::RenameTitle(m.Text("title", 2048)); if (id.empty() || title.empty()) { Diag(L"rename refused (empty or longer than 120 characters)"); return; }
        Convo* mem = convo.data.head.id == id ? &convo : aside.on && aside.c.data.head.id == id ? &aside.c : nullptr;
        if (mem) {
            mem->data.head.title = title;
            if (!mem->data.items.empty()) { auto copy = std::make_shared<ChatStore::Conversation>(mem->data); Ann::Run([copy] { History().Save(*copy); }, [] { RefreshAnchored(); }); }
            SendState(); Diag(L"conversation renamed: " + W(id));
            return;
        }
        auto c = std::make_shared<ChatStore::Conversation>(); auto ok = std::make_shared<bool>(false);   // a row of the history list
        Ann::Run([c, ok, id, title] { if ((*ok = History().Load(id, *c))) { c->head.title = title; *ok = History().Save(*c); } },
                 [ok, id] { Diag(*ok ? L"conversation renamed: " + W(id) : L"rename: conversation not found"); if (*ok) { SendHistory(""); RefreshAnchored(); } });
        return;
    }
    if (type == "history.open") { SendHistory(""); return; }
    if (type == "history.openOldest") { OpenOldest(m.Id("id")); return; }   // QC chat 17
    if (type == "history.search") { SendHistory(m.Text("query", 200)); return; }
    if (type == "history.select") { const std::string id = m.Id("id"); if (id.empty()) return; if (turn.active) { queue.clear(); afterTurn = [id] { SelectHistory(id); }; StopTurn(); } else SelectHistory(id); return; }
    if (type == "newChat") { if (turn.active) { queue.clear(); afterTurn = [] { NewConversation(); MaybeStartSession(); }; StopTurn(); } else { NewConversation(); MaybeStartSession(); } return; }
    if (type == "message.edit") { EditMessage(m.Id("messageId"), m.Text("text", 400000), m.Ids("elements", 10), m.Ids("attachments", 10), m.Flag("restore")); return; }   // QC chat 13
    if (type == "message.editOpen") { EditOpen(m.Id("messageId")); return; }
    if (type == "retry") { const std::string t = m.Id("turnId"); std::string text; for (const auto& item : ShownItems()) { const auto* ty = item.Get("type"); const auto* id = item.Get("id"); const auto* tx = item.Get("text"); if (ty && ty->string == "message.user" && id && id->string == "u" + t && tx && tx->IsString()) text = tx->string; } if (text.empty()) text = LastUserText(); if (!text.empty()) SendOrQueue(text, {}, {}); return; }
    if (type == "error.action" || type == "strip.action") {
        const std::string action = m.Id("actionId");
        if (action == "retry") { const std::string text = LastUserText(); if (!text.empty()) SendOrQueue(text, {}, {}); else MaybeStartSession(); }
        else if (action == "connect") Connect(agentId, "");
        else if (action == "newChat") { if (turn.active) { queue.clear(); afterTurn = [] { NewConversation(); MaybeStartSession(); }; StopTurn(); } else { NewConversation(); MaybeStartSession(); } }   // F3: as the composer's « Nouveau chat »
        else if (action == "chooseFolder") ChooseFolder();   // « Cette page ne semble pas venir de… »
        else if (action == "install") OpenTonAgent(TonAgentFrom::Chat);   // « Ton agent »: the screen, where the click is the consent
        else if (action == "showWork") ShowEngineWork();   // Mode Commentaire: the work under way asks for a permission
        return;
    }
    if (type == "suggestion.run") {
        const std::string id = m.Id("id");
        SendOrQueue(T8(id == "mobile" ? I18n::Id::chat_prompt_mobile : I18n::Id::chat_prompt_contrast), {}, {});
        return;
    }
    // the refusal's own code, read where it happened (main.cpp CopyToClipboard)
    if (type == "copy") { DWORD why = 0; const bool ok = ::CopyToClipboard(W(m.Text("text", 400000)), why); if (!ok) Diag(why ? L"copy: the clipboard refused (error " + std::to_wstring(why) + L")" : std::wstring(L"copy: nothing to copy")); SJ::Value r = SJ::Value::Obj(); r.Set("ok", SJ::Value::Bool(ok)); Send("copy.done", std::move(r)); return; }
    if (type == "link.open") { const std::string url = m.Text("url", 2000); if (url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0) CreateTab(W(url), -1, TR(tab_new), nullptr); else Diag(L"link refused: " + W(ClipUtf8(url, 120))); return; }
    if (type == "file.open") {   // shown in the Explorer (never executed): a file of the project folder only
        std::string rel = m.Text("path", 1024), abs; if (rel.empty() || folder.empty()) return;
        // from the changes view (« Ouvrir le fichier »): only a file that this turn changed, as its turn.end lists it
        if (const std::string turnId = m.Id("turnId"); !turnId.empty()) {
            auto same = [](std::string a, std::string b) { for (auto& c : a) if (c == '\\') c = '/'; for (auto& c : b) if (c == '\\') c = '/'; return a == b; };
            bool ofTurn = false;
            for (const auto& item : ShownItems()) { const auto* ty = item.Get("type"); const auto* id = item.Get("turnId"); const auto* ch = item.Get("changes");
                if (ty && ty->IsString() && ty->string == "turn.end" && id && id->IsString() && id->string == turnId && ch && ch->IsArray())
                    for (const auto& c : ch->items) if (const auto* p = c.Get("path"); p && p->IsString() && same(p->string, rel)) ofTurn = true; }
            if (!ofTurn) { Diag(L"file.open: not a file of that turn, ignored"); return; }   // i18n-exempt: log detail
        }
        std::string root = U8(folder); for (auto& c : root) if (c == '\\') c = '/'; for (auto& c : rel) if (c == '\\') c = '/';
        if (!ChatPrompt::detail::Normalize(ChatPrompt::detail::Absolute(rel) ? rel : root + "/" + rel, abs) || !ChatPrompt::detail::StartsWithFolded(abs, root + "/")) return;
        std::wstring w = W(abs); for (auto& c : w) if (c == L'/') c = L'\\';
        if (GetFileAttributesW(w.c_str()) != INVALID_FILE_ATTRIBUTES) ShellExecuteW(window, L"open", L"explorer.exe", (L"/select,\"" + w + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
        return;
    }
    if (type == "close") { if (BubbleOpen()) CloseBubble(true); else ClosePanel(); return; }   // in the bubble: closes it, the agent goes on
    if (type == "bubble.sideOut") { SwapLand(); return; }   // the bubble's page faded out for its change of side: it can move
    if (type == "hover") { WatchHover(m.Flag("active")); return; }   // contract B 1.5: a hover tooltip is up / down
    if (type == "panel.log") { Diag(L"panel " + W(m.Text("level", 8)) + L": " + W(ClipUtf8(m.Text("message", 2048), 600))); return; }
    Diag(L"panel message of an unknown type ignored: " + W(ClipUtf8(type, 60)));
}

void SelectionChanged() { SJ::Value p = SJ::Value::Obj(); p.Set("active", SJ::Value::Bool(picking && !Ann::s.paused)); Send("pick.state", std::move(p)); }
void Shutdown() {
    if (prepareCancel) *prepareCancel = true;
    if (turn.active && !convo.data.head.id.empty()) {   // M11 (review R): the turn running ends, written now — it never shows « Travaille… » again
        SJ::Value m = SJ::Value::Obj(); m.Set("turnId", Str(turn.id)); m.Set("status", Str(std::string("cancelled"))); m.Set("stopReason", Str(std::string("cancelled")));
        Keep("turn.end", m); convo.data.head.updatedAt = BA::SystemNow(); History().Save(convo.data);   // synchronous: the process is ending
        turn.active = false; Diag(L"the browser closes during a turn: it is written as interrupted");   // i18n-exempt: log detail
    }
    if (session) { session->Dispose(); disposed.push_back(std::move(session)); session.reset(); }
    for (auto& s : disposed) s->WaitStopped(3000);
    // Lot R, private window (found 25 Nov 2026, hidden-desktop run): a turn still open when the window closes kept the
    // snapshot store's « turn.lock » open in the window's own folder — the folder could not be removed, so the conversation's
    // folder and the ledger stayed until the next start instead of going with the window. The store lets go here (its
    // open turn is left « interrupted », as when the browser stops), before AnnotationShutdown erases.
    snapshots.reset(); checkpointOfTurn.clear(); snapshotOfTurn.clear();
    disposed.clear(); view.Destroy(); panelReady = false; panelState = PanelState::Closed;
    if (post) { DestroyWindow(post); post = nullptr; }
}
} // namespace Chat

// ---------------------------------------------------------------- host entry points (declared at the top of main.cpp)
float ChatInsetDip() { return Chat::InsetDip(); }
// src/main.cpp KeepChatAbovePages: the chat's WebView window while it is the panel in the browser window, and its corner
// masks back above it.
HWND ChatHostWindow() { return Chat::Shown() && Chat::view.Exists() && Chat::view.Parent() == window ? Chat::view.HostWindow() : nullptr; }
void ChatCornersOnTop() { Chat::SyncChatCorners(); }
void ChatNavigationCompleted(const std::shared_ptr<Tab>& t) { if (Chat::rearmOwed && t && Chat::ChatTab() == t) Chat::DoRearm(); }
void ChatShutdown() { Chat::Shutdown(); }

#include "chat-ton-agent.h"   // « Ton agent » (worker B): the first message's block, OpenTonAgent
