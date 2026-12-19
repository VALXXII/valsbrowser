// Screen readers (QA 16/12 Téléchargements 6, src/download-announce.h): a download that finishes, fails (a block
// included) or waits for a decision is said once with its name and its row's words; progress, pause, cancel and rows
// read from the history say nothing; several changes together make one message, never more than three names.
#include "../../src/download-announce.h"
#include <cstdio>

using namespace NativeChrome::Downloads;
namespace A = NativeChrome::Downloads::Announce;
static int failures = 0;
static void Expect(bool ok, const char* what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++failures; }
static Item Running(const wchar_t* path) { Item i; i.path = path; i.state = State::InProgress; i.total = 1000; return i; }

int main() {
    for (auto locale : {I18n::Locale::Fr, I18n::Locale::En}) {
        I18n::SetForProcess(locale);
        // A new download is seen running: nothing; its progress steps: nothing.
        Item a = Running(L"C:\\dl\\rapport.pdf");
        Expect(A::Observe(a).empty(), "first seen running: nothing said");
        for (int step = 1; step < 10; ++step) { a.received = step * 100; Expect(A::Observe(a).empty(), "a progress step: nothing said"); }
        a.state = State::Paused; Expect(A::Observe(a).empty(), "paused by the person: nothing said");
        a.state = State::InProgress; Expect(A::Observe(a).empty(), "resumed: nothing said");
        // Finished: once, with the name and the row's word.
        a.state = State::Completed; a.received = 1000;
        Expect(A::Observe(a) == TRF(a11y_status_and_prefix, L"rapport.pdf", TR(downloads_state_completed)), "finished: « rapport.pdf, Terminé »");
        Expect(A::Observe(a).empty(), "finished: said once only");
        a.missing = true; Expect(A::Observe(a).empty(), "the file found gone later: not said again");
        // Failed with its displayed reason; a block reads as its row does.
        Item b = Running(L"C:\\dl\\data.zip"); A::Observe(b);
        b.state = State::Failed; b.reason = TR(download_error_disk_full);
        // (built from the catalogue, never from the row's wording: the row may show the reason alone or « Échec · reason »)
        Expect(A::Observe(b) == TRF(a11y_status_and_prefix, L"data.zip", TRF(downloads_announce_failed, TR(download_error_disk_full))), "failed: « data.zip, Échec · <reason> »");
        Expect(A::Observe(b).empty(), "failed: said once only");
        Item c = Running(L"C:\\dl\\setup.exe"); A::Observe(c);
        c.state = State::Failed; c.reason = ReasonCode(I18n::Id::download_blocked_dangerous);
        const auto blocked = A::Observe(c);
        Expect(blocked == TRF(a11y_status_and_prefix, L"setup.exe", TR(download_blocked_dangerous)), "blocked: « setup.exe, Bloqué · fichier dangereux », no « Échec » added");
        Item n = Running(L"C:\\dl\\vide.bin"); A::Observe(n); n.state = State::Failed; n.reason.clear();
        Expect(A::Observe(n) == TRF(a11y_status_and_prefix, L"vide.bin", TR(downloads_failed)), "failed without a reason: « vide.bin, Échec », never doubled");
        Item aside = Running(L"C:\\dl\\rapport-annuel.pdf"); aside.held = true; A::Observe(aside); aside.held = false; aside.state = State::Failed; aside.reason = KeptReason(false); aside.kept = L"C:\\p\\kept-downloads\\aside\\1-1-rapport-annuel.pdf";
        Expect(A::Observe(aside).empty(), "N1: a keep kept aside: not said here (its own sentence, « … n’a pas pu être placé ; il est gardé à part »)");
        Item r = Running(L"C:\\dl\\scan.exe"); A::Observe(r); r.state = State::Failed; r.reason = ReasonCode(I18n::Id::download_removed_during_check);
        Expect(A::Observe(r) == TRF(a11y_status_and_prefix, L"scan.exe", TR(download_removed_during_check)), "removed during the scan: read as its row");
        // Waiting for a decision, then kept: both said once.
        Item d = Running(L"C:\\dl\\outil.exe"); A::Observe(d);
        d.held = true; d.received = 1000;
        Expect(A::Observe(d) == TRF(a11y_status_and_prefix, L"outil.exe", TR(downloads_state_held)), "held: « outil.exe, À confirmer »");
        Expect(A::Observe(d).empty(), "held: said once only");
        d.held = false; d.state = State::Completed;
        Expect(!A::Observe(d).empty(), "kept after the decision: its end is said");
        // Retry after a failure: the new end is said again (a new state).
        b.state = State::InProgress; b.reason.clear(); Expect(A::Observe(b).empty(), "retried: nothing said while it runs");
        b.state = State::Completed; Expect(!A::Observe(b).empty(), "retried then finished: said");
        // Cancelled by the person: nothing.
        Item e = Running(L"C:\\dl\\gros.iso"); A::Observe(e); e.state = State::Cancelled; Expect(A::Observe(e).empty(), "cancelled: nothing said");
        // Rows this session creates start « seen running » (Started): an end before the list was ever observed is said once.
        Item f; A::Started(f); f.path = L"C:\\dl\\petit.txt"; f.state = State::Completed;
        Expect(A::Observe(f) == TRF(a11y_status_and_prefix, L"petit.txt", TR(downloads_state_completed)), "instant completion: said");
        Expect(A::Observe(f).empty(), "instant completion: said once only");
        Item g; A::Started(g); g.path = L"C:\\dl\\virus.exe"; g.state = State::Failed; g.reason = TR(download_error_network);
        Expect(A::Observe(g) == TRF(a11y_status_and_prefix, L"virus.exe", TRF(downloads_announce_failed, TR(download_error_network))), "failed at the start: « Échec · <reason> »");
        Item k; A::Started(k); k.path = L"C:\\dl\\outil2.exe"; k.state = State::InProgress; k.held = true;
        Expect(A::Observe(k) == TRF(a11y_status_and_prefix, L"outil2.exe", TR(downloads_state_held)), "held at the start: said");
        Item pdf; pdf.path = L"C:\\dl\\page.pdf"; pdf.state = State::Completed; A::Started(pdf);
        Expect(A::Observe(pdf) == TRF(a11y_status_and_prefix, L"page.pdf", TR(downloads_state_completed)) && A::Observe(pdf).empty(), "a page saved as PDF: said once");
        // Rows read from the history (never seen running): nothing, whatever their state.
        Item h1; h1.path = L"C:\\dl\\vieux.pdf"; h1.state = State::Completed;
        Item h2; h2.path = L"C:\\dl\\vieux.zip"; h2.state = State::Failed; h2.reason = TR(download_error_network);
        Expect(A::Observe(h1).empty() && A::Observe(h2).empty(), "history rows: nothing said");
        // Batches: one sentence each up to three; past three, two names then how many more.
        Expect(A::Batch({}).empty(), "no change: no message");
        Expect(A::Batch({L"a.pdf, x"}) == L"a.pdf, x.", "one change: one sentence");
        Expect(A::Batch({L"a", L"b", L"c"}) == L"a. b. c.", "three changes: three sentences, one message");
        const auto many = A::Batch({L"a", L"b", L"c", L"d", L"e"});
        Expect(many == L"a. b. " + TRP(downloads_announce_more, 3), "five changes: two names, then « and 3 more »");
        Expect(A::Batch({L"a", L"b", L"c", L"d"}) == L"a. b. " + TRP(downloads_announce_more, 2), "four changes: two names, then « and 2 more »");
    }
    std::printf("%s download announcements: %d failed\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
