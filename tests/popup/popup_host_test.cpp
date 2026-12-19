// Native fakes for the window.open request lifecycle (src/popup-target.h): no WebView2, no window.
// Build/run: python -I tests/popup/run_host_test.py
//
// A fake deferral counts its completions; a fake target records drops. Every path must complete the deferral
// exactly once, leave no pending entry, and drop the target exactly when the request did not succeed.
#include <cstdio>
#include <memory>
#include <string>

#include "../../src/popup-target.h"

namespace {
int checks = 0, failures = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

struct Fake {
    int completed = 0, dropped = 0, released = 0, ready = 0;
    std::shared_ptr<int> com = std::make_shared<int>(7);   // stands for the retained args/environment
};
PopupHost::RequestPtr Make(PopupHost::Registry& reg, Fake& f, const void* owner, unsigned opener, unsigned target) {
    auto r = std::make_shared<PopupHost::Request>();
    r->owner = owner; r->opener = opener; r->target = target;
    r->complete = [&f] { ++f.completed; };
    r->dropTarget = [&f] { ++f.dropped; };
    r->release = [&f] { ++f.released; };
    r->com = f.com;
    reg.Add(r);
    return r;
}
const int ownerA = 0, ownerB = 0;   // distinct addresses
}  // namespace

int main() {
    // Success: barrier controller + 3 scripts, assignment, finish once; late steps and finishes are no-ops.
    {
        PopupHost::Registry reg; Fake f; auto r = Make(reg, f, &ownerA, 1, 2);
        std::weak_ptr<int> com = f.com; f.com.reset();
        r->ready = [&] { ++f.ready; r->assigned = true; reg.Finish(r, true); };
        PopupHost::Registry::Arm(r, 1);                 // controller
        PopupHost::Registry::Arm(r, 3);                 // scrollbar, vault, audio
        reg.Step(r, true); reg.Step(r, true); reg.Step(r, true);
        CHECK(f.ready == 0 && reg.Size() == 1 && reg.Pending(&ownerA));
        reg.Step(r, true);                              // last one: ready runs
        CHECK(f.ready == 1 && f.completed == 1 && f.dropped == 0 && f.released == 1 && reg.Size() == 0 && !reg.Pending(&ownerA));
        CHECK(com.expired());                           // retained COM state released by Finish
        CHECK(!reg.Finish(r, false) && !reg.Finish(r, true));
        reg.Step(r, true); reg.Step(r, false);          // late completions after the end
        CHECK(f.completed == 1 && f.dropped == 0 && f.ready == 1);
    }
    // A failed script / null controller / failed assignment: failure once, target dropped once.
    for (int failAt = 0; failAt < 4; ++failAt) {
        PopupHost::Registry reg; Fake f; auto r = Make(reg, f, &ownerA, 1, 2);
        r->ready = [&] { ++f.ready; reg.Finish(r, true); };
        PopupHost::Registry::Arm(r, 4);
        for (int i = 0; i < 4; ++i) reg.Step(r, i != failAt);
        CHECK(f.ready == 0 && f.completed == 1 && f.dropped == 1 && f.released == 1 && reg.Size() == 0);
    }
    // Ready itself failing (assignment / post-assignment hook): finishes as failure, once.
    {
        PopupHost::Registry reg; Fake f; auto r = Make(reg, f, &ownerA, 1, 2);
        r->ready = [&] { reg.Finish(r, false); reg.Finish(r, true); };
        PopupHost::Registry::Arm(r, 1); reg.Step(r, true);
        CHECK(f.completed == 1 && f.dropped == 1 && reg.Size() == 0);
    }
    // Cancellation by tab identity: the opener closing, or the pending target closing; others untouched.
    {
        PopupHost::Registry reg; Fake f1, f2, f3;
        auto a = Make(reg, f1, &ownerA, 10, 11), b = Make(reg, f2, &ownerA, 20, 21), c = Make(reg, f3, &ownerB, 10, 31);
        CHECK(reg.CancelTab(10) == 2);                  // opener 10 owns a and c
        CHECK(f1.completed == 1 && f3.completed == 1 && f2.completed == 0 && reg.Size() == 1);
        CHECK(reg.CancelTab(21) == 1 && f2.completed == 1 && f2.dropped == 1 && reg.Size() == 0);
        CHECK(reg.CancelTab(10) == 0 && reg.CancelTab(0) == 0);
        (void)a; (void)b; (void)c;
    }
    // Cancellation by owner (cold / disposal / engine failure) and of everything (window close, halt).
    {
        PopupHost::Registry reg; Fake f1, f2, f3;
        Make(reg, f1, &ownerA, 1, 2); Make(reg, f2, &ownerB, 3, 4); Make(reg, f3, &ownerA, 5, 6);
        CHECK(reg.Pending(&ownerA) && reg.Pending(&ownerB));
        CHECK(reg.CancelOwner(&ownerA) == 2 && !reg.Pending(&ownerA) && reg.Pending(&ownerB));
        CHECK(f1.completed == 1 && f3.completed == 1 && f2.completed == 0);
        CHECK(reg.CancelAll() == 1 && f2.completed == 1 && reg.Size() == 0);
        CHECK(reg.CancelAll() == 0);
    }
    // Reentrancy: completing the deferral runs nested code that cancels again: still once.
    {
        PopupHost::Registry reg; Fake f; auto r = Make(reg, f, &ownerA, 1, 2);
        r->complete = [&] { ++f.completed; reg.CancelAll(); reg.Finish(r, false); reg.CancelTab(2); };
        r->dropTarget = [&] { ++f.dropped; reg.CancelOwner(&ownerA); };
        CHECK(reg.CancelTab(1) == 1);
        CHECK(f.completed == 1 && f.dropped == 1 && reg.Size() == 0 && reg.Finished() == 1);
    }
    // A request cancelled while its controller is still being created: the late barrier steps do nothing.
    {
        PopupHost::Registry reg; Fake f; auto r = Make(reg, f, &ownerA, 1, 2);
        r->ready = [&] { ++f.ready; };
        PopupHost::Registry::Arm(r, 2);
        reg.CancelOwner(&ownerA);
        PopupHost::Registry::Arm(r, 1);                 // arming after the end is ignored
        reg.Step(r, true); reg.Step(r, true); reg.Step(r, true);
        CHECK(f.ready == 0 && f.completed == 1 && f.dropped == 1);
    }
    // Admission: unchanged HTTP(S), the exact blank document; everything else refused.
    {
        auto sandbox = [](const std::wstring& u) { return u.rfind(L"https://browser-debug.invalid", 0) == 0; };
        bool (*isSandbox)(const std::wstring&) = sandbox;
        CHECK(PopupHost::AdmitInitialUri(L"https://example.com/pay", isSandbox));
        CHECK(PopupHost::AdmitInitialUri(L"http://127.0.0.1:8080/x", isSandbox));
        CHECK(PopupHost::AdmitInitialUri(L"about:blank", isSandbox));
        for (const wchar_t* bad : {L"", L"about:blank#x", L"about:srcdoc", L"file:///C:/x", L"data:text/html,x", L"javascript:1",
                                   L"https://browser-debug.invalid/", L"edge://settings", L"ms-settings:", L"HTTPS://example.com"})
            CHECK(!PopupHost::AdmitInitialUri(bad, isSandbox));
    }
    // A refused window toward an application (figma links « open in the app »): asked like the same link in the page,
    // only on a click, never for the engine's own schemes.
    {
        for (const wchar_t* app : {L"figma://file/abc", L"FIGMA://file/abc", L"zoommtg://zoom.us/join?confno=1", L"mailto:a@b.test",
                                   L"ms-settings:privacy", L"msteams:/l/meetup-join/x", L"web+app.v2:x"})
            CHECK(PopupHost::ExternalAppWindow(app, true));
        CHECK(!PopupHost::ExternalAppWindow(L"figma://file/abc", false));   // no click: dropped, as Chrome's popup blocker does
        for (const wchar_t* own : {L"", L"figma", L"c:\\x.exe", L"x:y", L"http://a.test/", L"HTTPS://a.test/", L"about:srcdoc", L"blob:https://a.test/1",
                                   L"data:text/html,x", L"file:///C:/x", L"javascript:1", L"edge://settings", L"chrome://gpu",
                                   L"chrome-extension://id/x", L"devtools://devtools/x", L"view-source:https://a.test/", L"wss://a.test/"})
            CHECK(!PopupHost::ExternalAppWindow(own, true));
    }
    // QA Fenêtres 17: a document the opener's own site made (window.open(URL.createObjectURL(pdf))) opens; another
    // origin's, an opaque one, data: and the rest stay refused.
    {
        CHECK(PopupHost::WebOrigin(L"https://Shop.Example.com:8443/a?b#c") == L"https://shop.example.com:8443");
        CHECK(PopupHost::WebOrigin(L"HTTP://user@a.test/x") == L"http://a.test" && PopupHost::WebOrigin(L"blob:https://a.test/1").empty() && PopupHost::WebOrigin(L"about:blank").empty());
        const std::wstring page = L"https://factures.example.com/compte/123";
        CHECK(PopupHost::AdmitOwnBlob(L"blob:https://factures.example.com/0b8f2c1e-6a4d-4f7e-9d3a-2b1c5e7f9a10", page, L""));
        CHECK(PopupHost::AdmitOwnBlob(L"blob:https://factures.example.com/0b8f", page, L"https://factures.example.com/compte/123"));
        CHECK(PopupHost::AdmitOwnBlob(L"BLOB:https://FACTURES.example.com/0b8f", page, L""));
        for (const wchar_t* bad : {L"blob:https://ads.other.test/0b8f", L"blob:http://factures.example.com/0b8f", L"blob:https://factures.example.com:444/0b8f",
                                   L"blob:null/0b8f", L"blob:", L"blob:https://", L"blob:https://factures.example.com.evil.test/1",
                                   L"data:application/pdf;base64,JVBERi0=", L"file:///C:/x.pdf", L"javascript:1", L"https://factures.example.com/x"})
            CHECK(!PopupHost::AdmitOwnBlob(bad, page, L""));
        CHECK(!PopupHost::AdmitOwnBlob(L"blob:https://factures.example.com/0b8f", page, L"https://ads.other.test/frame"));   // asked by another site's frame
        CHECK(!PopupHost::AdmitOwnBlob(L"blob:https://factures.example.com/0b8f", page, L"about:srcdoc"));                    // a frame of no web origin: refused
        CHECK(!PopupHost::AdmitOwnBlob(L"blob:https://factures.example.com/0b8f", L"about:blank", L""));                      // an opener of no web origin
    }
    // QA Fenêtres 17, « Document non ouvert »: which card a refused window the person clicked for gets, the address its
    // tooltip shows (60 characters, never a file: path), a data: document's size and the name it is saved under.
    {
        using RD = PopupHost::RefusedDocument;
        const std::wstring page = L"https://factures.example.com/compte/123";
        CHECK(PopupHost::ClassifyRefused(L"data:application/pdf;base64,JVBERi0=", page) == RD::Data);
        CHECK(PopupHost::ClassifyRefused(L"DATA:text/plain,hello", page) == RD::Data);
        CHECK(PopupHost::ClassifyRefused(L"blob:https://ads.other.test/0b8f", page) == RD::OtherSite);
        CHECK(PopupHost::ClassifyRefused(L"blob:https://factures.example.com/0b8f", page) == RD::Other);   // the page's site, asked by another site's frame
        CHECK(PopupHost::ClassifyRefused(L"blob:null/0b8f", page) == RD::Other);
        for (const wchar_t* other : {L"file:///C:/x.pdf", L"javascript:void(0)", L"about:srcdoc", L"edge://settings", L"chrome://version", L"view-source:https://a.test/"})
            CHECK(PopupHost::ClassifyRefused(other, page) == RD::Other);
        for (const wchar_t* none : {L"about:blank#x", L"https://factures.example.com/x", L"mailto:a@b.test", L"figma://file/abc", L""})
            CHECK(PopupHost::ClassifyRefused(none, page) == RD::None);
        const std::wstring longPdf = L"data:application/pdf;base64,JVBERi0xLjcKJeLjz9MKMSAwIG9iago8PC9UeXBlL0NhdGFsb2cvUGFnZXMgMiAwIFI+PgplbmRvYmoK";
        CHECK(PopupHost::RefusedAddressShown(longPdf) == longPdf.substr(0, 60) + L"\u2026");
        CHECK(PopupHost::RefusedAddressShown(L"blob:https://ads.other.test/0b8f") == L"blob:https://ads.other.test/0b8f");   // short: no « … »
        CHECK(PopupHost::RefusedAddressShown(L"file:///C:/Users/x/facture.pdf").empty() && PopupHost::RefusedAddressShown(L"FILE:///C:/a").empty());
        CHECK(PopupHost::RefusedAddressShown(L"data:text/plain,a\nb") == L"data:text/plain,a b");
        std::wstring pair = std::wstring(59, L'a') + L"\U0001F600" + L"zz";                                                // never cut inside a surrogate pair
        CHECK(PopupHost::RefusedAddressShown(pair) == std::wstring(59, L'a') + L"\u2026");
        CHECK(PopupHost::DataUriBytes(L"data:application/pdf;base64,JVBERi0=") == 5);    // « %PDF- »
        CHECK(PopupHost::DataUriBytes(L"data:application/pdf;BASE64,JVBE%0ARi0=") == 5); // a percent-escaped line break is not data
        CHECK(PopupHost::DataUriBytes(L"data:,hello%20you") == 9);
        CHECK(PopupHost::DataUriBytes(L"data:text/plain;charset=utf-8,\u00e9t\u00e9") == 5);
        CHECK(PopupHost::DataUriBytes(L"data:,") == 0 && PopupHost::DataUriBytes(L"data:nocomma") == 0 && PopupHost::DataUriBytes(L"blob:x") == -1);
        CHECK(PopupHost::DataUriBytes(L"data:application/octet-stream;base64," + std::wstring(1677722, L'A')) == 1258291);   // ~1,2 Mo
        CHECK(PopupHost::DataUriMime(L"data:Application/PDF;base64,JVBE") == L"application/pdf");
        CHECK(PopupHost::DataUriMime(L"data:,hello") == L"text/plain" && PopupHost::DataUriMime(L"data:;base64,AA==") == L"text/plain");
        CHECK(PopupHost::DataUriMime(L"blob:https://a.test/1").empty());
        CHECK(PopupHost::DocumentFileName(L"application/pdf") == L"document.pdf" && PopupHost::DocumentFileName(L"image/jpeg") == L"document.jpg");
        CHECK(PopupHost::DocumentFileName(L"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet") == L"document.xlsx");
        CHECK(PopupHost::DocumentFileName(L"text/plain") == L"document.txt" && PopupHost::DocumentFileName(L"application/x-unknown") == L"document");
    }
    std::printf("popup_host_test: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
