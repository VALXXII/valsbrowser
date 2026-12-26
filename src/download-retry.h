#pragma once
#include <random>
// QA 16/12 Téléchargements 1: « Réessayer » a download the engine cannot resume (cancelled, failed, stopped on close, also
// after a restart): a new download from the http or https address the row kept, through the engine's own download path
// (SmartScreen and every engine verdict apply; a download blocked for safety offers no retry, DL::RetryFor), the row kept
// in place (TrackDownload retryOf), in the same folder under the same name (« (1) » when it is taken), never a path from
// the address. WebView2 has no « download this address » call: a hidden view of the row's profile (a private window's
// InPrivate profile: nothing written to disk) loads a blank page of the file's own origin, served here (no request leaves
// for it), holding a link with the download attribute, and clicks it: the engine saves the answer instead of showing it.
// Page scripts stay off (the click is ours), pop-ups, permissions, sign-in and certificate prompts and external
// applications are refused, sound is muted, nothing is recorded in the history; http/https only, checked again at every
// redirect. The view goes as soon as the download starts (the download keeps it until it ends, as a closed tab's), fails,
// or after 30 s without an answer. An HTML page instead of a file that was not one (an expired link, a sign-in page) is
// refused: « Refusé par le site »; content shown instead of sent: « Non envoyé par le site ».
struct RetryJob {
    int id = 0; Workspace* owner = nullptr;
    std::wstring uri, page, target;   // target: chosen in « Réessayer ailleurs… », else the row's folder and name
    std::shared_ptr<Com<ICoreWebView2Controller>> view; Com<ICoreWebView2> web;
    bool clicked = false, done = false;
    bool answered = false;   // after the click: the site answered (a download or a page)
    bool draining = false;   // ended before that answer: its view stays to refuse it (CloseDrain)
};
std::vector<std::shared_ptr<RetryJob>> retryJobs, retryDrains;
std::shared_ptr<RetryJob> RetryOf(int id) { for (auto& j : retryJobs) if (j->id == id && j->owner == WorkspaceNow()) return j; return nullptr; }
bool Retrying(int id) { return RetryOf(id) != nullptr; }
// Closes a job's view: later, from the message loop (never inside the view's own events, where most ends happen), held
// until then; now: the window or the profile closing.
void CloseRetryView(const std::shared_ptr<RetryJob>& job, bool now) {
    retryDrains.erase(std::remove(retryDrains.begin(), retryDrains.end(), job), retryDrains.end());
    job->draining = false;
    if (job->view && job->view->p) {
        if (now) job->view->p->Close();
        else Defer([view = job->view] { if (view->p) view->p->Close(); });
    }
    job->web.set(nullptr); job->view.reset();
}
// Ends a job; keep: its view goes on with the download (TrackDownload holds it). Ended after its click and before the
// site's answer (×, the 30 s): the link's request belongs to the engine's downloads, not to the page (nothing stops it),
// and its answer, once the view is gone, would be saved by the engine with no event here (no row, none of our checks).
// So the view stays, refuses that answer (RetryDownloadStarting), then closes; 10 minutes at most.
void EndRetry(const std::shared_ptr<RetryJob>& job, bool keep = false, bool now = false) {
    if (!job) return;
    job->done = true; retryJobs.erase(std::remove(retryJobs.begin(), retryJobs.end(), job), retryJobs.end());
    if (keep) { job->web.set(nullptr); job->view.reset(); return; }
    if (!now && job->clicked && !job->answered && job->view && job->view->p) {
        job->draining = true; retryDrains.push_back(job); std::weak_ptr<RetryJob> weak = job;
        DeferAfter(10 * 60 * 1000, [weak] { if (auto j = weak.lock(); j && j->draining) { Log(L"DOWNLOAD retry: no late answer in 10 min, its view closed"); CloseRetryView(j, false); } });
        return;
    }
    CloseRetryView(job, now);
}
// No download came: the row says why (its sentence in the tooltip), Réessayer stays where it applies.
void RetryFailed(const std::shared_ptr<RetryJob>& job, I18n::Id reason) {
    if (!job || job->done) return;
    const int id = job->id; EndRetry(job);
    auto* item = FindDownload(id); if (!item) return;
    item->state = DL::State::Failed; item->canResume = false; item->retrying = false; item->reason = DL::ReasonCode(reason);
    Log(L"DOWNLOAD retry failed (" + std::wstring(I18n::EntryOf(reason).en) + L"): " + DL::FileName(item->path));
    SaveDownloads(); DownloadsChanged(); UpdateDownloadIcon(false);
}
// A profile closed or made cold (called in its scope): its retries go at once, their rows « Coupé à la fermeture ».
// The window closing (owner null): the views go at once, StopDownloadsOnClose then stops every row.
void DropRetries(Workspace* owner) {
    bool changed = false;
    { auto drains = retryDrains; for (auto& d : drains) if (!owner || d->owner == owner) CloseRetryView(d, true); }
    auto jobs = retryJobs;
    for (auto& j : jobs) {
        if (owner && j->owner != owner) continue;
        const int id = j->id; EndRetry(j, false, true);
        if (!owner) continue;
        if (auto* item = FindDownload(id); item && item->retrying) { DL::StopOnClose(*item); changed = true; Log(L"DOWNLOAD retry stopped with its profile: " + DL::FileName(item->path)); }
    }
    if (changed) SaveDownloads();
}
// × while the site has not answered: back to « Annulé ».
void CancelRetry(int id) {
    auto job = RetryOf(id); if (!job) return;
    EndRetry(job);
    auto* item = FindDownload(id); if (!item || !item->retrying) return;
    item->state = DL::State::Cancelled; item->retrying = false; item->received = 0; item->endTime = 0;
    Log(L"DOWNLOAD retry cancelled: " + DL::FileName(item->path));
    SaveDownloads(); DownloadsChanged(); UpdateDownloadIcon(false);
}
// The address's origin as the engine writes it (lower case, no user name, no default port): the page must match it exactly.
std::wstring RetryOrigin(const std::wstring& uri) {
    const auto scheme = uri.find(L"://"); if (scheme == std::wstring::npos) return L"";
    const auto end = uri.find_first_of(L"/?#", scheme + 3);
    std::wstring head = uri.substr(0, scheme), host = uri.substr(scheme + 3, end == std::wstring::npos ? std::wstring::npos : end - scheme - 3);
    if (const auto at = host.rfind(L'@'); at != std::wstring::npos) host = host.substr(at + 1);
    for (auto& c : head) c = static_cast<wchar_t>(std::towlower(c)); for (auto& c : host) c = static_cast<wchar_t>(std::towlower(c));
    if ((head == L"https" && host.size() > 4 && host.compare(host.size() - 4, 4, L":443") == 0) || (head == L"http" && host.size() > 3 && host.compare(host.size() - 3, 3, L":80") == 0)) host = host.substr(0, host.rfind(L':'));
    return head + L"://" + host;
}
std::wstring HtmlAttribute(const std::wstring& text) {
    std::wstring out; for (wchar_t c : text) { switch (c) { case L'&': out += L"&amp;"; break; case L'"': out += L"&quot;"; break; case L'<': out += L"&lt;"; break; case L'>': out += L"&gt;"; break; case L'\'': out += L"&#39;"; break; default: out += c; } }
    return out;
}
bool HtmlMime(const std::wstring& mime) { return mime.rfind(L"text/html", 0) == 0 || mime.rfind(L"application/xhtml", 0) == 0; }
bool HtmlFile(const DL::Item& item) {
    if (HtmlMime(DL::CleanMime(item.mime))) return true;
    std::wstring ext = std::filesystem::path(item.path).extension().wstring(); for (auto& c : ext) c = static_cast<wchar_t>(std::towlower(c));
    return ext == L".htm" || ext == L".html" || ext == L".xhtml" || ext == L".mht" || ext == L".mhtml";
}
void AnnounceDownloadRestarted(const std::wstring& file);
// The download starts in the hidden view: through the usual checks, in the row's folder under its name, the row kept.
HRESULT RetryDownloadStarting(const std::weak_ptr<RetryJob>& weak, ICoreWebView2DownloadStartingEventArgs* args) {
    if (!halted && DownloadTakenUpAgain(args)) return args->put_Handled(TRUE);   // #254: the retried download itself, after an interruption (its job is over)
    auto job = weak.lock();
    if (job) job->answered = true;
    if (!job || job->done || halted) {
        args->put_Cancel(TRUE);
        if (job && job->draining) { Log(L"DOWNLOAD retry: a late answer refused (after × or the timeout)"); CloseRetryView(job, false); }
        return S_OK;
    }
    if (const HRESULT hr = args->put_Handled(TRUE); FAILED(hr)) Log(L"DOWNLOADS put_Handled failed hr=" + std::to_wstring((unsigned long)hr));   // the native list, never the engine's flyout
    auto* item = FindDownload(job->id); if (!item) { args->put_Cancel(TRUE); EndRetry(job); return S_OK; }
    std::wstring mime; { Com<ICoreWebView2DownloadOperation> op; LPWSTR text = nullptr; if (SUCCEEDED(args->get_DownloadOperation(&op.p)) && op.p && SUCCEEDED(op->get_MimeType(&text)) && text) mime = DL::CleanMime(text); CoTaskMemFree(text); }
    if (HtmlMime(mime) && !HtmlFile(*item)) { args->put_Cancel(TRUE); Log(L"DOWNLOAD retry refused: an HTML page instead of the file"); RetryFailed(job, I18n::Id::download_error_server); return S_OK; }
    std::wstring target = job->target;
    if (target.empty()) {
        const auto folder = std::filesystem::path(item->path).parent_path().wstring(); const DWORD a = folder.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(folder.c_str());
        if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) target = UniqueDownloadPath(folder, item->path);
        else if (!downloadFolderOnProfile && !settings.downloadFolder.empty()) { LPWSTR text = nullptr; if (SUCCEEDED(args->get_ResultFilePath(&text)) && text) target = UniqueDownloadPath(settings.downloadFolder, item->path); CoTaskMemFree(text); }
    }
    if (!target.empty() && FAILED(args->put_ResultFilePath(target.c_str()))) Log(L"DOWNLOADS put_ResultFilePath failed " + target);
    const int id = job->id; auto view = job->view; EndRetry(job, true);
    TrackDownload(args, 0, view, id);
    if (auto* now = FindDownload(id)) { Log(L"DOWNLOAD retried from its address: " + DL::FileName(now->path)); AnnounceDownloadRestarted(DL::FileName(now->path)); }
    return S_OK;
}
// The hidden view's answers: our page loaded (click the link), or a page shown or failed instead of a download.
void RetryNavigated(const std::weak_ptr<RetryJob>& weak, ICoreWebView2NavigationCompletedEventArgs* args) {
    auto job = weak.lock(); if (!job) return;
    BOOL ok = FALSE; args->get_IsSuccess(&ok);
    COREWEBVIEW2_WEB_ERROR_STATUS error = COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN; args->get_WebErrorStatus(&error);
    if (job->clicked && (ok || error != COREWEBVIEW2_WEB_ERROR_STATUS_OPERATION_CANCELED)) {   // a page or a failure: the site answered
        job->answered = true;
        if (job->draining) { CloseRetryView(job, false); return; }   // late, and not a download: nothing to refuse
    }
    if (job->done || !job->web.p) return;
    if (!job->clicked) {
        if (!ok) { RetryFailed(job, I18n::Id::download_error_interrupted); return; }
        job->clicked = true;
        auto cb = Callback<ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR>([weak](HRESULT hr, LPCWSTR json) -> HRESULT { if (FAILED(hr) || !json || std::wstring(json) != L"true") RetryFailed(weak.lock(), I18n::Id::download_error_interrupted); return S_OK; });
        if (FAILED(job->web->ExecuteScript(L"(()=>{const a=document.getElementById('d');if(!a)return false;a.click();return true;})()", cb))) RetryFailed(job, I18n::Id::download_error_interrupted);
        cb->Release(); return;
    }
    if (!ok) {
        if (error == COREWEBVIEW2_WEB_ERROR_STATUS_OPERATION_CANCELED) return;   // a download took over, or a redirect we refused (already said)
        RetryFailed(job, error == COREWEBVIEW2_WEB_ERROR_STATUS_DISCONNECTED ? I18n::Id::download_error_offline
                         : error == COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN ? I18n::Id::download_error_server : I18n::Id::download_error_network);
        return;
    }
    int status = 0; { Com<ICoreWebView2NavigationCompletedEventArgs2> a2; if (SUCCEEDED(args->QueryInterface(IID_ICoreWebView2NavigationCompletedEventArgs2, (void**)&a2.p)) && a2.p) a2->get_HttpStatusCode(&status); }
    if (status >= 400) { RetryFailed(job, I18n::Id::download_error_server); return; }
    // Shown instead of sent: a page (an expired link, a sign-in page) or the file itself (a PDF, an image).
    auto cb = Callback<ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR>([weak](HRESULT, LPCWSTR json) -> HRESULT {
        auto job = weak.lock(); if (!job || job->done) return S_OK;
        const std::wstring type = json ? json : L""; const auto* item = FindDownload(job->id);
        RetryFailed(job, type.find(L"text/html") != std::wstring::npos && item && !HtmlFile(*item) ? I18n::Id::download_error_server : I18n::Id::download_error_not_sent);
        return S_OK; });
    if (FAILED(job->web->ExecuteScript(L"document.contentType", cb))) RetryFailed(job, I18n::Id::download_error_not_sent);
    cb->Release();
}
void WireRetryView(const std::shared_ptr<RetryJob>& job) {
    std::weak_ptr<RetryJob> weak = job; auto* w = job->web.p; EventRegistrationToken token{};
    { Com<ICoreWebView2Settings> st; if (SUCCEEDED(w->get_Settings(&st.p)) && st.p) {
        st->put_IsScriptEnabled(FALSE); st->put_AreDefaultScriptDialogsEnabled(FALSE); st->put_IsStatusBarEnabled(FALSE); st->put_AreDevToolsEnabled(FALSE);
        st->put_AreDefaultContextMenusEnabled(FALSE); st->put_IsWebMessageEnabled(FALSE); st->put_AreHostObjectsAllowed(FALSE); st->put_IsBuiltInErrorPageEnabled(FALSE); } }
    { Com<ICoreWebView2_8> v8; if (SUCCEEDED(w->QueryInterface(IID_ICoreWebView2_8, (void**)&v8.p)) && v8.p) v8->put_IsMuted(TRUE); }
    // Our page, from memory, at its one address on the file's origin.
    w->AddWebResourceRequestedFilter(job->page.c_str(), COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT);
    { auto h = Callback<ICoreWebView2WebResourceRequestedEventHandler, ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs*>([weak](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* a) -> HRESULT {
        auto job = weak.lock(); if (!job || job->done) return S_OK;
        Com<ICoreWebView2WebResourceRequest> request; LPWSTR raw = nullptr;
        if (FAILED(a->get_Request(&request.p)) || !request.p || FAILED(request->get_Uri(&raw)) || !raw) { CoTaskMemFree(raw); return S_OK; }
        const bool ours = _wcsicmp(job->page.c_str(), raw) == 0; CoTaskMemFree(raw); if (!ours) return S_OK;
        // Referer: the origin only (sites that check it still see their own), never this page's path.
        const std::wstring html = L"<!doctype html><meta charset=\"utf-8\"><meta name=\"referrer\" content=\"origin\"><a id=\"d\" href=\"" + HtmlAttribute(job->uri) + L"\" download></a>";
        const std::string body = DL::ToUtf8(html);
        IStream* stream = SHCreateMemStream(reinterpret_cast<const BYTE*>(body.data()), static_cast<UINT>(body.size()));
        Com<ICoreWebView2WebResourceResponse> response;
        if (stream && SUCCEEDED(environment->CreateWebResourceResponse(stream, 200, L"OK", L"Content-Type: text/html; charset=utf-8\r\nCache-Control: no-store", &response.p)) && response.p) a->put_Response(response.p);   // i18n-exempt: HTTP reason phrase and headers
        if (stream) stream->Release();
        return S_OK; });
      w->add_WebResourceRequested(h, &token); h->Release(); }
    { auto h = Callback<ICoreWebView2NavigationStartingEventHandler, ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs*>([weak](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* a) -> HRESULT {
        auto job = weak.lock(); if (!job || job->done) { a->put_Cancel(TRUE); return S_OK; }
        LPWSTR raw = nullptr; a->get_Uri(&raw); const std::wstring uri = raw ? raw : L""; CoTaskMemFree(raw);
        if (uri == job->page || DL::RetryableUri(uri)) return S_OK;
        a->put_Cancel(TRUE); Log(L"DOWNLOAD retry: an address that is not http or https refused"); RetryFailed(job, I18n::Id::download_error_invalid_link); return S_OK; });
      w->add_NavigationStarting(h, &token); h->Release(); }
    { auto h = Callback<ICoreWebView2NavigationCompletedEventHandler, ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*>([weak](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* a) -> HRESULT { RetryNavigated(weak, a); return S_OK; });
      w->add_NavigationCompleted(h, &token); h->Release(); }
    { auto h = Callback<ICoreWebView2NewWindowRequestedEventHandler, ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs*>([](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* a) -> HRESULT { a->put_Handled(TRUE); return S_OK; });
      w->add_NewWindowRequested(h, &token); h->Release(); }
    { auto h = Callback<ICoreWebView2PermissionRequestedEventHandler, ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs*>([](ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs* a) -> HRESULT { a->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY); return S_OK; });
      w->add_PermissionRequested(h, &token); h->Release(); }
    { Com<ICoreWebView2_10> v10; if (SUCCEEDED(w->QueryInterface(IID_ICoreWebView2_10, (void**)&v10.p)) && v10.p) {
        auto h = Callback<ICoreWebView2BasicAuthenticationRequestedEventHandler, ICoreWebView2*, ICoreWebView2BasicAuthenticationRequestedEventArgs*>([](ICoreWebView2*, ICoreWebView2BasicAuthenticationRequestedEventArgs* a) -> HRESULT { a->put_Cancel(TRUE); return S_OK; });
        v10->add_BasicAuthenticationRequested(h, &token); h->Release(); } }
    { Com<ICoreWebView2_5> v5; if (SUCCEEDED(w->QueryInterface(IID_ICoreWebView2_5, (void**)&v5.p)) && v5.p) {
        auto h = Callback<ICoreWebView2ClientCertificateRequestedEventHandler, ICoreWebView2*, ICoreWebView2ClientCertificateRequestedEventArgs*>([](ICoreWebView2*, ICoreWebView2ClientCertificateRequestedEventArgs* a) -> HRESULT { a->put_Cancel(TRUE); return S_OK; });
        v5->add_ClientCertificateRequested(h, &token); h->Release(); } }
    { Com<ICoreWebView2_18> v18; if (SUCCEEDED(w->QueryInterface(IID_ICoreWebView2_18, (void**)&v18.p)) && v18.p) {
        auto h = Callback<ICoreWebView2LaunchingExternalUriSchemeEventHandler, ICoreWebView2*, ICoreWebView2LaunchingExternalUriSchemeEventArgs*>([](ICoreWebView2*, ICoreWebView2LaunchingExternalUriSchemeEventArgs* a) -> HRESULT { a->put_Cancel(TRUE); return S_OK; });
        v18->add_LaunchingExternalUriScheme(h, &token); h->Release(); } }
    { Com<ICoreWebView2_4> v4; if (SUCCEEDED(w->QueryInterface(IID_ICoreWebView2_4, (void**)&v4.p)) && v4.p) {
        auto h = Callback<ICoreWebView2DownloadStartingEventHandler, ICoreWebView2*, ICoreWebView2DownloadStartingEventArgs*>([weak](ICoreWebView2*, ICoreWebView2DownloadStartingEventArgs* a) -> HRESULT { return RetryDownloadStarting(weak, a); });
        v4->add_DownloadStarting(h, &token); h->Release(); } }
}
// « Réessayer » without the engine's own resume. target: from « Réessayer ailleurs… », else empty. A second click while
// one runs starts nothing.
void StartRetry(int id, const std::wstring& target) {
    auto* item = FindDownload(id);
    if (!item || halted || windowClosing || Retrying(id) || !DL::RetryableUri(item->uri) || !environment.p) return;
    auto job = std::make_shared<RetryJob>(); job->id = id; job->owner = WorkspaceNow(); job->uri = item->uri; job->target = target;
    { std::random_device random; wchar_t tag[17]{}; swprintf_s(tag, L"%08x%08x", random(), random()); job->page = RetryOrigin(item->uri) + L"/.browser-retry-" + tag; }   // nothing about this process
    retryJobs.push_back(job); std::weak_ptr<RetryJob> weak = job;
    Log(L"DOWNLOAD retry from its address: " + DL::FileName(item->path));
    // At once: the in-progress look at 0, only × (until the site answers, up to 30 s).
    item->state = DL::State::InProgress; item->retrying = true; item->canResume = false; item->held = false; item->checking = false; item->received = 0; item->endTime = 0;
    SaveDownloads(); DownloadsChanged(); UpdateDownloadIcon(false);
    auto done = Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT, ICoreWebView2Controller*>([weak](HRESULT hr, ICoreWebView2Controller* c) -> HRESULT {
        auto job = weak.lock();
        if (!job || job->done) { if (c) c->Close(); return S_OK; }
        if (FAILED(hr) || !c) { RetryFailed(job, I18n::Id::download_error_interrupted); return S_OK; }
        job->view = std::make_shared<Com<ICoreWebView2Controller>>(); job->view->set(c);
        c->put_IsVisible(FALSE);
        if (FAILED(c->get_CoreWebView2(&job->web.p)) || !job->web.p) { RetryFailed(job, I18n::Id::download_error_interrupted); return S_OK; }
        WireRetryView(job);
        if (FAILED(job->web->Navigate(job->page.c_str()))) RetryFailed(job, I18n::Id::download_error_interrupted);
        return S_OK; });
    HRESULT hr = E_FAIL;
    if (privateWindow) {   // the private window's own InPrivate profile, never the live one
        Com<ICoreWebView2Environment10> env10; Com<ICoreWebView2ControllerOptions> options;
        if (SUCCEEDED(environment->QueryInterface(IID_ICoreWebView2Environment10, (void**)&env10.p)) && env10.p && SUCCEEDED(env10->CreateCoreWebView2ControllerOptions(&options.p)) && options.p
            && SUCCEEDED(options->put_IsInPrivateModeEnabled(TRUE)) && SUCCEEDED(options->put_ProfileName(PrivateProfileName)))
            hr = env10->CreateCoreWebView2ControllerWithOptions(window, options.p, done);
    } else hr = environment->CreateCoreWebView2Controller(window, done);
    done->Release();
    if (FAILED(hr)) { RetryFailed(job, I18n::Id::download_error_interrupted); return; }
    DeferAfter(30000, [weak] { auto job = weak.lock(); if (job && !job->done) { Log(L"DOWNLOAD retry: no answer in 30 s"); RetryFailed(job, I18n::Id::download_error_network); } });
}
// « Réessayer ailleurs… »: the save dialog on the row's own folder, then the same retry to the chosen place.
void RetryElsewhere(int id) {
    auto* item = FindDownload(id); if (!item || Retrying(id)) return;
    std::wstring path = item->path; const auto folder = std::filesystem::path(item->path).parent_path().wstring();
    if (!AskDownloadPath(path, folder)) return;
    if (FindDownload(id)) StartRetry(id, path);
}
