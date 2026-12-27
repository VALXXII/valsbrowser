// « Nouveautés » release notes (src/release-notes.h, src/modal.h Spec::notes, Paper p-L-0 142E-0 / 144O-0).
//  A. model: read state format, `previous` syntax, the history of notes per version (sorted, empty or invalid
//     entries left out), « seen up to version X » (a version, the fixed id of builds <= 0.3.840, a notes hash of
//     builds 0.3.842-0.3.898), the cumulative selection (newest first, de-duplicated, 4 per section), the automatic
//     decision (fresh install, update skipping several versions, versions without notes, already seen, repair, dev,
//     ordinary launch, damaged / future state, portable, the owner's case), notes content (sections, languages);
//  B. read state on disk: written only over a missing or own-format file, never over a damaged/future one;
//  C. logo: the real assets/lottie/logo-spin.json through the production ThorVG player: refused by the
//     default limits (other assets keep them), loaded with the opt-in ones, visible ink at several instants
//     and at 20 DIP for 96/144/192 DPI, frames really change, one frame of memory;
//  D. the real modal (offscreen-free window + RenderForTest PNGs): Mini 343 x 218 / Full height to content,
//     Paper geometry, balanced wrapping, focus order, « Voir tout », X / Échap, focus restored, done once,
//     onShown only when really shown, UIA nodes, logo clock only while shown, reduced motion poster,
//     short windows (Full scrolls), FR / EN, 96 / 144 / 192 DPI — on the Paper sample text;
//  E. the build's own notes (release-notes/notes.json and its history, when the runner compiled them in): every
//     line of every version on at most two lines of the card, FR and EN; renders of the card a catch-up shows;
//  F. the catch-up card (Paper 26KK-0 Full / 26MU-0 Mini): « Depuis la version … » under the title only for several
//     versions, the fixed head and its rule, at most 480 high, body scrolling to 40 above the bottom under the 48 fade,
//     the thin bar only while scrolling, « Voir les N nouveautés » / « Voir la nouveauté », FR / EN, UIA.
//  G. « fête des icônes » A (Paper 09 · Cartes, « Nouveautés · fête des icônes »): the notes' « fete » marker reaches
//     the card only for the version that carries it (also in a catch-up); three glass icons of 18, gap 4, top 16 in
//     the padding box, ending 8 before the close's 24 box, the title's box stopping 6 before them; nothing else moves
//     (head, close, body, height, focus order, UIA); the cascade (150 ms, then 180 ms each, 60 ms apart) at its start,
//     middle and end, only for the Mini and once ever: the « played » marker saved with « seen » (model, disk, the
//     first Mini saving it, after a restart the Mini, À propos, Voir tout and a catch-up with the icons at once,
//     reduced motion saving it too, a failed write leaving the card as it is); green, violet and grey profiles; widths
//     343 and 320; English; a long title; a card without the marker. Renders at 2x in <out>\fete-*.png.
// Usage: release_notes_test.exe <repo root> <output dir>
#include <windows.h>
#include <wincodec.h>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include "../../src/chrome.h"
#include "../../src/modal.h"
#include "../../src/release-notes.h"

using namespace NativeChrome;
namespace RN = ReleaseNotes;
static int failures = 0, checks = 0;
static void Check(bool ok, const char* what) { ++checks; if (!ok) { ++failures; std::printf("FAIL %s\n", what); } else std::printf("ok   %s\n", what); std::fflush(stdout); }
static void Pump(int ms = 30) { const DWORD end = GetTickCount() + ms; MSG m; while (static_cast<int>(end - GetTickCount()) > 0) while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } }
static std::string Bytes(const std::wstring& path) { std::ifstream f(std::filesystem::path(path), std::ios::binary); return std::string((std::istreambuf_iterator<char>(f)), {}); }
static void Put(const std::wstring& path, const std::string& bytes) { std::ofstream f(std::filesystem::path(path), std::ios::binary | std::ios::trunc); f << bytes; }

// PNG pixels (BGRA) through WIC.
struct Image { UINT w = 0, h = 0; std::vector<BYTE> px; BYTE At(UINT x, UINT y, int c) const { return px[(static_cast<size_t>(y) * w + x) * 4 + c]; } };
static Image Load(const std::wstring& png) {
    Image img; IWICImagingFactory* f = nullptr; IWICBitmapDecoder* d = nullptr; IWICBitmapFrameDecode* fr = nullptr; IWICFormatConverter* cv = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) && SUCCEEDED(f->CreateDecoderFromFilename(png.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &d))
        && SUCCEEDED(d->GetFrame(0, &fr)) && SUCCEEDED(f->CreateFormatConverter(&cv)) && SUCCEEDED(cv->Initialize(fr, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))
        && SUCCEEDED(cv->GetSize(&img.w, &img.h))) { img.px.resize(static_cast<size_t>(img.w) * img.h * 4); if (FAILED(cv->CopyPixels(nullptr, img.w * 4, static_cast<UINT>(img.px.size()), img.px.data()))) img.px.clear(); }
    if (cv) cv->Release(); if (fr) fr->Release(); if (d) d->Release(); if (f) f->Release();
    return img;
}
// Pixels in a DIP rectangle brighter than the #171717 surface by more than `delta`; bounding box returned.
struct Ink { int count = 0; float l = 1e9f, t = 1e9f, r = -1, b = -1; int peak = 0; };
static Ink InkIn(const Image& img, float scale, D2D1_RECT_F dip, int delta = 12) {
    Ink k; if (img.px.empty()) return k;
    for (UINT y = static_cast<UINT>(std::max(0.f, dip.top * scale)); y < std::min<float>(img.h, dip.bottom * scale); ++y)
        for (UINT x = static_cast<UINT>(std::max(0.f, dip.left * scale)); x < std::min<float>(img.w, dip.right * scale); ++x) {
            const int v = img.At(x, y, 1); if (v - 0x17 > delta) { ++k.count; k.peak = std::max(k.peak, v); k.l = std::min(k.l, x / scale); k.t = std::min(k.t, y / scale); k.r = std::max(k.r, (x + 1) / scale); k.b = std::max(k.b, (y + 1) / scale); }
        }
    return k;
}
// The Paper sample (142E-0 / 144O-0; the text validated on 2026-11-22, shipped once): the card's geometry is checked
// on it. The release's own notes come from release-notes/notes.json (section E).
static const std::string kId = "notes-0123456789abcdef";
static RN::Content Sample() {
    RN::Content c; c.id = "notes-paper-sample";
    c.added.push_back({L"Mode Commentaire : discutez d’un élément de la page avec votre agent.", L"Comment mode: talk about any element of the page with your agent."});
    c.added.push_back({L"Infobulles centrées, enfin visibles dans les panneaux.", L"Tooltips centered, and now visible in panels."});
    c.fixed.push_back({L"Un téléchargement n’affiche plus de page d’erreur.", L"A download no longer shows an error page."});
    c.fixed.push_back({L"Ctrl+A sélectionne tout dans chaque champ.", L"Ctrl+A selects all in every field."});
    c.fixed.push_back({L"Saisie sans scintillement dans les champs de texte.", L"Typing without flicker in text fields."});
    return c;
}
static Modal::Spec NotesSpecOf(const RN::Content& content, const std::wstring& root, bool mini) {
    std::vector<Modal::NoteSection> sections; const auto notes = RN::Sections(content);
    for (const auto& s : notes) sections.push_back({s.kind == RN::Kind::Fixed, s.title, s.items});
    return Modal::ReleaseNotesSpec(std::move(sections), RN::Spoken(notes), root + L"\\assets\\lottie\\logo-spin.json", mini);
}
static Modal::Spec NotesSpec(const std::wstring& root, bool mini) { return NotesSpecOf(Sample(), root, mini); }

int wmain(int argc, wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 2;
    INITCOMMONCONTROLSEX cc{sizeof cc, ICC_STANDARD_CLASSES}; InitCommonControlsEx(&cc);
    const std::wstring root = argc > 1 ? argv[1] : L".", out = argc > 2 ? argv[2] : L"build/release-notes";
    std::filesystem::create_directories(std::filesystem::path(out));
    const std::wstring logoPath = root + L"\\assets\\lottie\\logo-spin.json";

    // ---- A. model ------------------------------------------------------------------------------------
    {
        Check(RN::Parse("").status == RN::Status::Missing, "state: empty = missing");
        const auto ok = RN::Parse(RN::Format("abc-1"));
        Check(ok.status == RN::Status::Ok && ok.seen == "abc-1", "state: own format round trip");
        Check(RN::Parse("\xEF\xBB\xBF" "browser-release-notes 1\r\nseen=abc-1\r\n").status == RN::Status::Ok, "state: BOM and CRLF accepted");
        Check(RN::Parse("browser-release-notes 2\nseen=abc\n").status == RN::Status::UnknownVersion, "state: future format recognised");
        Check(RN::Parse("garbage").status == RN::Status::Invalid, "state: garbage = invalid");
        Check(RN::Parse("browser-release-notes 1\nseen=a\nseen=b\n").status == RN::Status::Invalid, "state: two seen lines = invalid");
        Check(RN::Parse("browser-release-notes 1\nseen=Bad Id\n").status == RN::Status::Invalid, "state: invalid id = invalid");
        Check(RN::Parse("browser-release-notes 1\n").status == RN::Status::Invalid, "state: header only = invalid");
        Check(RN::ValidId(kId) && RN::ValidId("notes-e353c1c9aaae864a") && !RN::ValidId(""), "ids: a notes id is valid, an empty one is not");

        using PK = RN::Previous::Kind;
        Check(RN::ParsePrevious("").kind == PK::None, "previous: absent = none (first install)");
        { const auto p = RN::ParsePrevious("installed 0.3.379\n"); Check(p.kind == PK::Installed && p.version == "0.3.379", "previous: installed M.m.B"); }
        Check(RN::ParsePrevious("installed 0.3.379\r\n").kind == PK::Installed, "previous: CRLF");
        Check(RN::ParsePrevious("portable C:\\Users\\x\\browser\n").kind == PK::Portable, "previous: portable path");
        for (const char* bad : {"installed 0.3\n", "installed 0.3.x\n", "installed 0..3\n", "installed 0.3.1.2\n", "installed  0.3.1\n", "portable \n", "repair 0.3.1\n", "installed 0.3.1\nportable x\n", "installed 0.3.1234567\n"})
            Check(RN::ParsePrevious(bad).kind == PK::Invalid, (std::string("previous: invalid syntax refused: ") + bad).c_str());

        // A history as tools/release/release_notes.py generates it (given unsorted here, with an empty and an invalid entry).
        static const RN::Line a842[] = {{L"Impression avec aperçu.", L"Print preview."}, {L"Partage d’écran.", L"Screen sharing."}, {L"Emoji en couleur.", L"Colour emoji."}, {nullptr, nullptr}};
        static const RN::Line f842[] = {{L"La bulle suit l’élément.", L"The bubble follows."}, {nullptr, nullptr}};
        static const RN::Line a898[] = {{L"Onglets sur le côté.", L"Tabs on the side."}, {nullptr, nullptr}};
        static const RN::Line none0[] = {{nullptr, nullptr}};
        static const RN::Line a950[] = {{L"Mode Focus.", L"Focus mode."}, {L"Impression avec aperçu.", L"Print preview."}, {nullptr, nullptr}};
        static const RN::Line f950[] = {{L"Téléchargements fiables.", L"Reliable downloads."}, {L"Historique instantané.", L"Instant history."}, {nullptr, nullptr}};
        static const RN::RawEntry raw[] = {{"0.3.898", "notes-hash898", a898, none0}, {"0.3.950", "notes-hash950", a950, f950}, {"0.3.999", "notes-empty", none0, none0},
                                           {"0.3.x", "notes-bad", a898, none0}, {"0.3.842", "notes-hash842", a842, f842}, {nullptr, nullptr, nullptr, nullptr}};
        const auto H = RN::FromRaw(raw);
        Check(H.size() == 3 && H[0].version == "0.3.950" && H[1].version == "0.3.898" && H[2].version == "0.3.842" && H[0].added.size() == 2 && H[0].fixed.size() == 2 && H[1].fixed.empty(),
              "history: newest first, an entry without lines or with a bad version left out");
        Check(RN::CompareVersions("0.3.950", "0.3.1000") < 0 && RN::CompareVersions("0.4.1", "0.3.999") > 0 && RN::CompareVersions("0.3.898", "0.3.898") == 0, "versions compared as numbers");
        const auto st = [](const char* seen) { return RN::State{seen, RN::Status::Ok}; };
        Check(RN::SeenVersion(st("0.3.898"), H) == "0.3.898" && RN::SeenVersion(st(RN::LegacyId), H) == "0.3.646" && RN::SeenVersion(st("notes-hash842"), H) == "0.3.842"
              && RN::SeenVersion(st("notes-unknown"), H).empty() && RN::SeenVersion(RN::State{}, H).empty(),
              "seen up to: a version; the fixed id of builds <= 0.3.840 = 0.3.646; a notes hash = its version; else unknown");
        const auto frs = [](const std::vector<RN::Line>& v) { std::wstring s; for (const auto& l : v) s += std::wstring(l.fr) + L"|"; return s; };
        {
            const auto one = RN::Unseen(H, "0.3.898", "0.3.950");
            Check(one.id == "0.3.950" && frs(one.added) == L"Mode Focus.|Impression avec aperçu.|" && frs(one.fixed) == L"Téléchargements fiables.|Historique instantané.|", "unseen: one version");
            const auto all = RN::Unseen(H, "0.3.646", "0.3.950");
            Check(frs(all.added) == L"Mode Focus.|Impression avec aperçu.|Onglets sur le côté.|Partage d’écran.|Emoji en couleur.|" && frs(all.fixed) == L"Téléchargements fiables.|Historique instantané.|La bulle suit l’élément.|",
                  "unseen: several versions merged, newest first, the repeated line once");
            Check(all.versions == 3 && all.since == "0.3.646" && one.versions == 1 && one.since == "0.3.898", "unseen: how many versions, since which one");
            Check(frs(RN::Unseen(H, "0.3.646", "0.3.950", 4).added) == L"Mode Focus.|Impression avec aperçu.|Onglets sur le côté.|Partage d’écran.|", "unseen: a cap keeps the newest lines (the oldest extra line left out)");
            Check(RN::DisplayLines == 10 && RN::Unseen(H, "0.3.646", "0.3.950", 0).added.size() == 5, "unseen: 10 lines per section (Paper 26KJ-0); no cap = every line once");
            const auto latest = RN::Latest(H);
            Check(latest.id == "0.3.950" && latest.versions == 1 && latest.since.empty() && frs(latest.added) == L"Mode Focus.|Impression avec aperçu.|", "latest (À propos): the newest version alone");
            I18n::SetForProcess(I18n::Locale::Fr);
            Check(RN::Subtitle(all) == L"Depuis la version 0.3.646" && RN::Subtitle(one).empty() && RN::Subtitle(latest).empty() && RN::Subtitle(RN::Unseen(H, "", "0.3.950")).empty(),
                  "subtitle FR: « Depuis la version 0.3.646 » for several versions; one version or no known start: none (Paper 26KJ-0)");
            I18n::SetForProcess(I18n::Locale::En);
            Check(RN::Subtitle(all) == L"Since version 0.3.646", "subtitle EN: « Since version 0.3.646 »");
            I18n::SetForProcess(I18n::Locale::Fr);
            Check(frs(RN::Unseen(H, "", "0.3.900").added) == L"Onglets sur le côté.|Impression avec aperçu.|Partage d’écran.|Emoji en couleur.|", "unseen: nothing newer than the build itself");
            Check(RN::Unseen(H, "0.3.950", "0.3.960").Empty() && RN::Unseen(H, "", "dev").Empty() && RN::Unseen({}, "", "0.3.950").Empty(), "unseen: none after the last notes, a dev build, no history");
        }

        const RN::State missing{}, damaged{"", RN::Status::Invalid};
        RN::Previous inst; inst.kind = PK::Installed; inst.version = "0.3.898";
        RN::Previous same = inst; same.version = "0.3.950";
        RN::Previous p840 = inst; p840.version = "0.3.840";
        RN::Previous p950 = inst; p950.version = "0.3.950";
        RN::Previous port; port.kind = PK::Portable;
        RN::Previous none, invalid; invalid.kind = PK::Invalid;
        using D = RN::Decision;
        RN::Content card;
        Check(RN::Decide(true, none, "0.3.950", missing, H, &card) == D::Baseline && card.Empty(), "decide: fresh install -> no card, this version recorded as seen (baseline)");
        Check(RN::Decide(true, none, "0.3.950", st("0.3.898"), H) == D::Hidden, "decide: fresh install over an existing state -> nothing");
        Check(RN::Decide(true, p840, "0.3.950", st("0.3.840"), H, &card) == D::Show && card.id == "0.3.950" && card.added.size() == 5 && card.fixed.size() == 3 && card.versions == 3 && card.since == "0.3.840",
              "decide: update skipping several versions (0.3.840 -> 0.3.950) -> one card with 0.3.842 + 0.3.898 + 0.3.950");
        Check(RN::Decide(true, inst, "0.3.950", st(RN::LegacyId), H, &card) == D::Show && frs(card.added) == L"Mode Focus.|Impression avec aperçu.|Onglets sur le côté.|Partage d’écran.|Emoji en couleur.|" && card.since == "0.3.646",
              "decide: the owner's case (fixed id of 0.3.646 seen, update from 0.3.898) -> everything since 0.3.646");
        Check(RN::Decide(true, inst, "0.3.950", st("notes-hash898"), H, &card) == D::Show && frs(card.added) == L"Mode Focus.|Impression avec aperçu.|",
              "decide: notes of 0.3.898 seen (hash of builds 0.3.842-0.3.898) -> only 0.3.950");
        Check(RN::Decide(true, inst, "0.3.920", st("0.3.898"), H, &card) == D::Hidden && card.Empty(), "decide NEGATIVE: versions without notes since the last seen -> no card (generic notification)");
        Check(RN::Decide(true, inst, "0.3.950", st("0.3.898"), H, &card) == D::Show && frs(card.added) == L"Mode Focus.|Impression avec aperçu.|", "decide: 0.3.898 -> 0.3.950 over a version without notes -> 0.3.950's notes");
        Check(RN::Decide(true, inst, "0.3.950", missing, H, &card) == D::Show && frs(card.added) == L"Mode Focus.|Impression avec aperçu.|" && card.since == "0.3.898", "decide: no state -> what is newer than the previous installed version");
        Check(RN::Decide(true, inst, "0.3.950", st("notes-unknown"), H, &card) == D::Show && frs(card.added) == L"Mode Focus.|Impression avec aperçu.|", "decide: unknown seen id -> newer than the previous installed version");
        Check(RN::Decide(true, p950, "0.3.960", missing, H) == D::Hidden, "decide NEGATIVE: nothing newer than the previous installed version -> no card");
        Check(RN::Decide(true, inst, "0.3.950", st("0.3.950"), H) == D::Hidden && RN::Decide(true, inst, "0.3.950", st("0.3.960"), H) == D::Hidden, "decide NEGATIVE: already seen up to this version (or later)");
        Check(RN::Decide(true, p840, "0.3.900", st("0.3.840"), H, &card) == D::Show && card.id == "0.3.900" && frs(card.added) == L"Onglets sur le côté.|Impression avec aperçu.|Partage d’écran.|Emoji en couleur.|",
              "decide: notes newer than the running build are never shown");
        {   // The numbers of one step per release (0.6.2, 0.6.3...) after those counted in commits (up to 0.3.2103).
            static const RN::Line a2043[] = {{L"Deux mille quarante-trois.", L"Two thousand forty-three."}, {nullptr, nullptr}};
            static const RN::Line a2082[] = {{L"Deux mille quatre-vingt-deux.", L"Two thousand eighty-two."}, {nullptr, nullptr}};
            static const RN::Line a62[] = {{L"Six deux.", L"Six two."}, {nullptr, nullptr}}, a69[] = {{L"Six neuf.", L"Six nine."}, {nullptr, nullptr}}, a610[] = {{L"Six dix.", L"Six ten."}, {nullptr, nullptr}};
            static const RN::RawEntry steps[] = {{"0.6.9", "notes-69", a69, none0}, {"0.3.2043", "notes-2043", a2043, none0}, {"0.6.10", "notes-610", a610, none0},
                                                 {"0.3.2082", "notes-2082", a2082, none0}, {"0.6.2", "notes-62", a62, none0}, {nullptr, nullptr, nullptr, nullptr}};
            const auto S = RN::FromRaw(steps);
            Check(S.size() == 5 && S[0].version == "0.6.10" && S[1].version == "0.6.9" && S[2].version == "0.6.2" && S[3].version == "0.3.2082", "new numbers: 0.6.10, 0.6.9, 0.6.2, then the old ones");
            RN::Previous p2103 = inst, p2043 = inst, p62 = inst; p2103.version = "0.3.2103"; p2043.version = "0.3.2043"; p62.version = "0.6.2";
            Check(RN::Decide(true, p2103, "0.6.2", st("0.3.2103"), S, &card) == D::Show && frs(card.added) == L"Six deux.|", "new numbers: 0.3.2103 -> 0.6.2 shows the notes of 0.6.2");
            Check(RN::Decide(true, p2043, "0.6.2", st("0.3.2043"), S, &card) == D::Show && frs(card.added) == L"Six deux.|Deux mille quatre-vingt-deux.|" && card.since == "0.3.2043", "new numbers: 0.3.2043 -> 0.6.2 shows everything since 0.3.2043");
            Check(RN::Decide(true, p62, "0.6.10", st("0.6.2"), S, &card) == D::Show && frs(card.added) == L"Six dix.|Six neuf.|", "new numbers: 0.6.2 -> 0.6.10 shows 0.6.9 and 0.6.10");
            Check(RN::Decide(true, p62, "0.3.2103", st("0.6.2"), S) == D::Hidden && RN::Decide(true, p2103, "0.6.2", st("0.6.2"), S) == D::Hidden, "new numbers NEGATIVE: back to an old one, or already seen -> nothing");
        }
        Check(RN::Decide(true, port, "0.3.950", missing, H, &card) == D::Show && card.added.size() == 5 && card.since.empty() && RN::Subtitle(card).empty(), "decide: update from a portable copy -> every version's notes, no « Depuis » (start unknown)");
        Check(RN::Decide(true, inst, "0.3.950", missing, {}) == D::Hidden, "decide NEGATIVE: a build without notes -> no card (generic notification)");
        Check(RN::Decide(false, inst, "0.3.950", missing, H) == D::Hidden, "decide NEGATIVE: ordinary launch / another window (no Installed at start)");
        Check(RN::Decide(true, inst, "dev", missing, H) == D::Hidden, "decide NEGATIVE: dev build (no M.m.B version)");
        Check(RN::Decide(true, same, "0.3.950", missing, H) == D::Hidden, "decide NEGATIVE: previous = this version (repair)");
        Check(RN::Decide(true, invalid, "0.3.950", missing, H) == D::Hidden, "decide NEGATIVE: unreadable/invalid previous");
        Check(RN::Decide(true, inst, "0.3.950", RN::State{"", RN::Status::UnknownVersion}, H) == D::Hidden, "decide NEGATIVE: future state format");
        Check(RN::Decide(true, inst, "0.3.950", damaged, H) == D::Hidden, "decide NEGATIVE: damaged state");
        Check(RN::Decide(true, inst, "0.3.950", RN::State{"", RN::Status::Unreadable}, H) == D::Hidden, "decide NEGATIVE: unreadable state");

        // Content: the Paper text (FR), the same structure in EN.
        I18n::SetForProcess(I18n::Locale::Fr);
        auto fr = RN::Sections(Sample());
        Check(fr.size() == 2 && fr[0].kind == RN::Kind::Added && fr[0].items.size() == 2 && fr[1].kind == RN::Kind::Fixed && fr[1].items.size() == 3, "content: Ajouts 2 + Corrections 3");
        Check(fr[0].title == L"Ajouts" && fr[1].title == L"Corrections" && fr[0].items[0] == L"Mode Commentaire : discutez d’un élément de la page avec votre agent." && fr[0].items[1] == L"Infobulles centrées, enfin visibles dans les panneaux."
              && fr[1].items[0] == L"Un téléchargement n’affiche plus de page d’erreur." && fr[1].items[1] == L"Ctrl+A sélectionne tout dans chaque champ." && fr[1].items[2] == L"Saisie sans scintillement dans les champs de texte.", "content FR: the validated text verbatim");
        Check(std::wstring(TR(release_notes_title)) == L"Nouveautés" && TRP(release_notes_show_count, 20) == L"Voir les 20 nouveautés" && TRP(release_notes_show_count, 1) == L"Voir la nouveauté",
              "content FR: title, « Voir les 20 nouveautés », « Voir la nouveauté » (Paper 26MU-0)");
        I18n::SetForProcess(I18n::Locale::En);
        auto en = RN::Sections(Sample());
        Check(en.size() == 2 && en[0].items.size() == 2 && en[1].items.size() == 3 && en[0].title == L"Added" && en[1].title == L"Fixed" && TRP(release_notes_show_count, 20) == L"See all 20 changes" && TRP(release_notes_show_count, 1) == L"See what’s new", "content EN: same structure, « See all 20 changes » / « See what’s new », English text");
        bool differ = true; for (size_t s = 0; s < 2; ++s) for (size_t i = 0; i < en[s].items.size(); ++i) differ = differ && en[s].items[i] != fr[s].items[i];
        Check(differ, "content EN: every item translated");
        const auto spoken = RN::Spoken(en);
        Check(spoken.find(L"Added.") != std::wstring::npos && spoken.find(L"Typing without flicker in text fields.") != std::wstring::npos, "spoken: all sections and items");
        I18n::SetForProcess(I18n::Locale::Fr);
        RN::Content onlyFixed = Sample(); onlyFixed.added.clear();
        const auto of = RN::Sections(onlyFixed);
        Check(of.size() == 1 && of[0].kind == RN::Kind::Fixed && of[0].title == L"Corrections", "content: an empty section is left out (Corrections only)");
        RN::Content noId = Sample(); noId.id.clear(); RN::Content noLines; noLines.id = kId;
        Check(noId.Empty() && noLines.Empty() && RN::Sections(noId).empty() && RN::Sections(noLines).empty() && !Sample().Empty(), "content: no id or no line = no notes");
#ifdef BROWSER_RELEASE_NOTES_HISTORY
        { bool sorted = !RN::History().empty(); for (size_t i = 1; i < RN::History().size(); ++i) sorted = sorted && RN::CompareVersions(RN::History()[i - 1].version, RN::History()[i].version) > 0;
          Check(sorted, "content: the build's notes compiled in, one entry per version, newest first (release-notes/notes.json and its history)"); }
#else
        Check(RN::History().empty(), "content: a build without the generated header has no notes");
#endif
    }

    // ---- B. read state on disk ----------------------------------------------------------------------------
    {
        const std::wstring dir = out + L"\\state"; std::filesystem::remove_all(std::filesystem::path(dir)); std::filesystem::create_directories(std::filesystem::path(dir));
        const std::wstring file = RN::PathIn(dir);
        Check(RN::Load(dir).status == RN::Status::Missing, "disk: missing file");
        Check(RN::MarkSeen(dir, kId) && RN::Load(dir).seen == kId && Bytes(file) == RN::Format(kId), "disk: MarkSeen writes the own format");
        Check(RN::MarkSeen(dir, "0.3.950") && RN::Load(dir).seen == "0.3.950" && Bytes(file) == "browser-release-notes 1\nseen=0.3.950\n", "disk: « seen up to version » in the same format");
        Check(RN::MarkSeen(dir, "next-notes") && RN::Load(dir).seen == "next-notes", "disk: a newer content id replaces the old one");
        bool noTemp = true; for (auto& e : std::filesystem::directory_iterator(std::filesystem::path(dir))) noTemp = noTemp && e.path().filename().wstring().find(L".tmp") == std::wstring::npos;
        Check(noTemp, "disk: no temp file left");
        const std::string future = "browser-release-notes 7\nseen=x\nwhatever\n"; Put(file, future);
        Check(!RN::MarkSeen(dir, kId) && Bytes(file) == future, "disk: a future format is never overwritten");
        const std::string damaged = "\x01\x02 not ours"; Put(file, damaged);
        Check(!RN::MarkSeen(dir, kId) && Bytes(file) == damaged, "disk: a damaged file is never overwritten");
        std::filesystem::remove(std::filesystem::path(file)); std::filesystem::create_directories(std::filesystem::path(file));   // a folder where the file should be
        Check(RN::Load(dir).status == RN::Status::Unreadable && !RN::MarkSeen(dir, kId), "disk: unreadable target -> nothing written");
        Check(RN::Load(L"").status == RN::Status::Unreadable && !RN::MarkSeen(L"", kId), "disk: no data root -> nothing written");
        Check(!RN::MarkSeen(dir + L"\\missing-folder", kId) && !std::filesystem::exists(std::filesystem::path(dir + L"\\missing-folder")), "disk: write failure reported, no folder created");
    }

    // ---- C. logo through the production ThorVG player --------------------------------------------------
    {
        Check(std::filesystem::file_size(std::filesystem::path(logoPath)) == 1143955, "logo: repository copy has the source size (byte identity checked by SHA-256 in the runner)");
        Lottie::Asset defaults; Check(!defaults.Load(logoPath), "logo: refused by the DEFAULT limits (256 KiB / 120 frames still protect other assets)");
        for (const auto* name : {L"refresh", L"copy-link", L"audio-meter", L"download-arrow"}) { Lottie::Asset a; Check(a.Load(root + L"\\assets\\lottie\\" + name + L".json") && a.CacheBytes() == 0, "logo: existing assets still load with the defaults"); }
        Lottie::Limits tight; tight.maxBytes = 2u * 1024 * 1024; tight.maxFrames = 200;
        Lottie::Asset few; Check(!few.Load(logoPath, tight), "logo: a frame ceiling below 255 still refuses it");
        Lottie::Limits lim; lim.maxBytes = 2u * 1024 * 1024; lim.maxFrames = 256; lim.cacheFrames = false;
        Lottie::Asset logo; Check(logo.Load(logoPath, lim), "logo: loads with the opt-in limits");
        Check(logo.FrameCount() == 255 && std::fabs(logo.Duration() - 4.25) < 1e-3, "logo: 255 frames, 4.25 s (ip 0 / op 255 at 60 fps)");
        Check(!logo.Sample(0, 65) && !logo.Sample(0, 0), "logo: sizes outside 1..64 px refused");
        for (unsigned side : {20u, 30u, 40u}) {
            std::vector<uint32_t> first; int changed = 0;
            for (double p : {0.0, .125, .25, .5, .75, .999}) {
                const auto* f = logo.Sample(p, side);
                if (!f || f->bgra.size() != side * side) { Check(false, "logo: frame rendered"); continue; }
                int ink = 0, l = 999, r = -1, t = 999, b = -1;
                for (unsigned y = 0; y < side; ++y) for (unsigned x = 0; x < side; ++x) if ((f->bgra[y * side + x] >> 24) > 32) { ++ink; l = std::min<int>(l, x); r = std::max<int>(r, x); t = std::min<int>(t, y); b = std::max<int>(b, y); }
                char what[160]; std::snprintf(what, sizeof what, "logo: %u px, progress %.3f: visible ink %d px, box %dx%d inside the slot", side, p, ink, r - l + 1, b - t + 1);
                Check(ink > static_cast<int>(side * side) / 12 && l >= 0 && r < static_cast<int>(side) && (r - l + 1) >= static_cast<int>(side) / 4, what);
                if (first.empty()) first = f->bgra; else if (f->bgra != first) ++changed;
            }
            Check(changed >= 3, "logo: frames really change along the turn");
            Check(logo.CacheBytes() <= static_cast<size_t>(side) * side * 4 * 2, "logo: memory stays one frame (+ scratch), never 255 cached frames");
        }
    }

    // ---- D. the real modal ---------------------------------------------------------------------------
    HINSTANCE hi = GetModuleHandleW(nullptr);
    WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = hi; wc.lpszClassName = L"NotesTestOwner"; RegisterClassW(&wc);
    HWND owner = CreateWindowExW(0, wc.lpszClassName, L"owner", WS_POPUP | WS_VISIBLE, 100, 100, 1000, 700, nullptr, nullptr, hi, nullptr);
    HWND ownerEdit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE, 10, 10, 200, 24, owner, nullptr, hi, nullptr);
    using D = Modal::Dialog;
    Modal::Dialog d; Check(d.Create(hi, owner, root, {}), "Dialog::Create");
    d.SetReducedMotion(false);
    const RECT area{100, 100, 1100, 800};
    for (I18n::Locale lang : {I18n::Locale::Fr, I18n::Locale::En}) {
        I18n::SetForProcess(lang); const std::wstring tag = lang == I18n::Locale::Fr ? L"fr" : L"en"; const bool fr = lang == I18n::Locale::Fr;
        int calls = 0, button = -9, shown = 0;
        SetFocus(ownerEdit);
        auto spec = NotesSpec(root, true); spec.onShown = [&] { ++shown; };
        Check(d.Show(spec, area, [&](const Modal::Result& r) { ++calls; button = r.button; }), "mini: Show");
        Check(shown == 1, "mini: onShown once, when really shown");
        { auto again = NotesSpec(root, true); int shown2 = 0; again.onShown = [&] { ++shown2; }; Check(!d.Show(again, area, [](const Modal::Result&) {}) && shown2 == 0, "mini: a refused Show never reports shown"); }
        d.FinishAnimationsForTest(); Pump(40);
        Check(std::fabs(d.WidthForTest() - 343) < .01f && std::fabs(d.HeightForTest() - 218) < .01f, "mini: 343 x 218 DIP (Paper 142E-0)");
        Check(d.FocusForTest() == D::NotesExpandHit, "mini: initial focus on Voir tout");
        const auto btn = d.BoxForTest(D::NotesExpandHit), close = d.BoxForTest(D::CloseHit);
        Check(std::fabs(btn.top - 170) < .01f && std::fabs(btn.bottom - 202) < .01f && std::fabs(btn.left - 17) < .01f && std::fabs(btn.right - 326) < .01f, "mini: Voir tout 309 x 32 at y 170 (footer padding 16)");
        Check(std::fabs(close.left - 307.6f) < .01f && std::fabs(close.top - 11.8f) < .01f && std::fabs(close.right - close.left - 24) < .01f, "mini/full: close 24 at top 10.8 / right 10.4 in the padding box");
        const auto blocks = d.NoteBlocksForTest();   // rule, heading, item, item, rule, heading, item, item, item
        Check(blocks.size() == 9 && std::fabs(blocks[0].top - 53) < .01f && std::fabs(blocks[1].top - 70) < .01f && std::fabs(blocks[2].top - 106) < .01f, "layout: rule at 53, heading at 70, first item at 106 (16 gaps, 20 rows)");
        // The items' wrapping depends on the release's text (the Paper sample wrapped 2/2 then 1/2/2: 390 DIP); what is
        // fixed is the box: 20 DIP rows, and the Full height = 210 DIP of Paper chrome, gaps and rules + the items.
        float expectFull = 0;
        if (blocks.size() == 9) {
            const float h[] = {blocks[2].bottom - blocks[2].top, blocks[3].bottom - blocks[3].top, blocks[6].bottom - blocks[6].top, blocks[7].bottom - blocks[7].top, blocks[8].bottom - blocks[8].top};
            bool rows = true; for (float v : h) rows = rows && v >= 20 && v <= 60 && std::fabs(v - 20 * std::round(v / 20)) < .01f;
            expectFull = 210 + h[0] + h[1] + h[2] + h[3] + h[4];
            char what[200]; std::snprintf(what, sizeof what, "layout %ls: items on whole 20 DIP rows, 1 to 3 lines (got %.0f %.0f / %.0f %.0f %.0f)", tag.c_str(), h[0], h[1], h[2], h[3], h[4]);
            Check(rows, what);
        }
        auto nodes = d.NodesForTest(); int texts = 0, hidden = 0; bool group = false, showAll = false, closeNode = false;
        for (auto& n : nodes) { if (n.role == Accessibility::Role::Text) { ++texts; if (n.offscreen) ++hidden; } if (n.key == 1 && n.name == (fr ? L"Nouveautés" : L"What’s new") && n.help.find(fr ? L"Saisie sans scintillement dans les champs de texte." : L"Typing without flicker in text fields.") != std::wstring::npos) group = true; if (n.key == D::NotesExpandHit && n.automationId == L"ReleaseNotesShowAll") showAll = true; if (n.key == D::CloseHit && n.automationId == L"DialogClose") closeNode = true; }
        Check(group && showAll && closeNode && texts == 7, "uia mini: named group with every item in its description, 7 text nodes, Voir tout, Fermer");
        Check(hidden >= 3, "uia mini: items under the fade are offscreen (not claimed visible)");
        Check(d.LogoAnimatingForTest(), "logo: the clock runs while the dialog is shown");
        Check(d.NextWake(Motion::Now()).frames, "logo: frames requested while shown");
        for (UINT dpi : {96u, 144u, 192u}) {
            const float scale = dpi / 96.f; int i = 0;
            for (double at : {0.0, 1.0, 2.1, 3.3}) {
                d.LogoAtForTest(at); const std::wstring png = out + L"\\mini-" + tag + L"-" + std::to_wstring(dpi) + (at == 0 ? L"" : L"-t" + std::to_wstring(i)) + L".png"; ++i;
                Check(d.RenderForTest(png, dpi), "render mini");
                const auto img = Load(png); const auto ink = InkIn(img, scale, {17, 17, 37, 37});
                char what[200]; std::snprintf(what, sizeof what, "pixels %ls %u dpi t=%.1fs: %ux%u px, logo ink %d px (box %.1f..%.1f x %.1f..%.1f DIP)", tag.c_str(), dpi, at, img.w, img.h, ink.count, ink.l, ink.r, ink.t, ink.b);
                Check(std::abs(static_cast<int>(img.w) - 343 * scale) <= 1 && std::abs(static_cast<int>(img.h) - 218 * scale) <= 1 && ink.count > static_cast<int>(20 * scale * 20 * scale / 12) && ink.l >= 17 && ink.r <= 37 && ink.peak >= 0x60 && ink.peak <= 0x9A, what);
            }
            const auto img = Load(out + L"\\mini-" + tag + L"-" + std::to_wstring(dpi) + L".png");
            Check(InkIn(img, scale, {43, 17, 160, 37}).count > 50, "pixels: title drawn right of the logo (x 43)");
            Check(InkIn(img, scale, {20, 172, 323, 200}, 8).count > 20 && img.At(static_cast<UINT>(30 * scale), static_cast<UINT>(186 * scale), 1) == 0x29, "pixels: Voir tout raised #292929 with its label");
            Check(InkIn(img, scale, {17, 205, 326, 216}).count == 0, "pixels: the fade hides the content under the button");
            Check(InkIn(img, scale, {43, 106, 326, 125}).count > 50, "pixels: first item visible above the fade");
        }
        // Keyboard: Tab cycles Voir tout <-> Fermer; Entrée on Voir tout expands in place.
        d.KeyForTest(VK_TAB); Check(d.FocusForTest() == D::CloseHit, "keyboard: Tab -> Fermer");
        d.KeyForTest(VK_TAB); Check(d.FocusForTest() == D::NotesExpandHit, "keyboard: Tab wraps to Voir tout");
        d.KeyForTest(VK_RETURN);
        Check(calls == 0 && d.Visible() && !d.NotesCollapsedForTest(), "Voir tout: same dialog, Full view, nothing answered");
        {   // N4: no jump. The card starts at the Mini's 218 and grows with the update card's spring (0.3 s, no bounce).
            const auto t0 = d.NotesExpandedAtForTest(); const float target = d.NotesTargetForTest();
            const float h0 = d.NotesHeightAtForTest(t0), h120 = d.NotesHeightAtForTest(t0 + Motion::Milliseconds(120)), h441 = d.NotesHeightAtForTest(t0 + Motion::Milliseconds(441));
            const float k = (h120 - 218) / std::max(1.f, target - 218);
            char what[220]; std::snprintf(what, sizeof what, "N4: Voir tout grows from 218 (%.1f now, card %.1f), %.0f %% at 120 ms (Paper 71 %%), %.1f of %.1f at 441 ms, never past it", h0, d.HeightForTest(), k * 100, h441, target);
            Check(d.NotesGrowingForTest() && std::fabs(h0 - 218) < .5f && d.HeightForTest() < 219 && k > .66f && k < .76f && std::fabs(h441 - target) < 1 && d.NotesHeightAtForTest(t0 + Motion::Milliseconds(250)) <= target + .01f, what);
            Check(d.NextWake(Motion::Now()).frames, "N4: frames while the card grows");
            Check(d.BoxForTest(D::NotesExpandHit).bottom == 0, "N4: the leaving button takes no click");
            d.FinishAnimationsForTest();
            Check(!d.NotesGrowingForTest() && std::fabs(d.HeightForTest() - target) < .01f, "N4: the growth ends exactly on the Full height");
        }
        Check(d.FocusForTest() == D::CloseHit, "Voir tout: focus moves to Fermer (the button is gone)");
        const float full = d.HeightForTest();
        { char what[160]; std::snprintf(what, sizeof what, "full: height to content %.0f DIP = 210 (Paper 144O-0 chrome) + items %.0f", full, expectFull - 210); Check(full > 300 && std::fabs(full - expectFull) < .5f && d.ScrollMaxForTest() == 0, what); }
        nodes = d.NodesForTest(); texts = hidden = 0; bool noShowAll = true;
        for (auto& n : nodes) { if (n.role == Accessibility::Role::Text) { ++texts; if (n.offscreen) ++hidden; } if (n.key == D::NotesExpandHit) noShowAll = false; }
        Check(texts == 7 && hidden == 0 && noShowAll, "uia full: every item on screen, no Voir tout");
        for (UINT dpi : {96u, 144u, 192u}) {
            const float scale = dpi / 96.f; const std::wstring png = out + L"\\full-" + tag + L"-" + std::to_wstring(dpi) + L".png";
            Check(d.RenderForTest(png, dpi), "render full");
            const auto img = Load(png);
            Check(std::abs(static_cast<int>(img.h) - full * scale) <= 1 && InkIn(img, scale, {43, full - 17 - 20, 326, full - 17}).count > 30, "pixels full: last item drawn at the bottom padding");
        }
        d.KeyForTest(VK_ESCAPE);
        Check(calls == 1 && button == -1 && !d.Visible(), "Échap closes once (-1)");
        Check(GetFocus() == ownerEdit, "focus restored to the owner's control");
        d.FinishAnimationsForTest();
        Check(!d.LogoAnimatingForTest() && !d.NextWake(Motion::Now()).frames && !d.NextWake(Motion::Now()).delay && !d.LogoLoadedForTest() && d.LogoBytesForTest() == 0, "closed: no clock, player and pixels released");
    }
    I18n::SetForProcess(I18n::Locale::Fr);
    {   // X closes; Full view (manual reopening) starts on Fermer; done once.
        int calls = 0, button = -9;
        d.Show(NotesSpec(root, false), area, [&](const Modal::Result& r) { ++calls; button = r.button; }); d.FinishAnimationsForTest();
        Check(d.FocusForTest() == D::CloseHit && !d.NotesCollapsedForTest(), "full (À propos): opens on Fermer");
        d.ActivateForTest(D::CloseHit); d.ActivateForTest(D::CloseHit);
        Check(calls == 1 && button == -1, "X closes once (-1)");
        d.FinishAnimationsForTest();
    }
    {   // Bottom-right card (user request 2026-11-16): 14 DIP from the owner client's right and bottom edges, no scrim,
        // and the automatic card (activate = false) leaves the keyboard where it was; it is not light-dismissed.
        SetFocus(ownerEdit); int calls = 0;
        auto spec = NotesSpec(root, true); spec.activate = false;
        Check(spec.scope == Modal::Scope::Corner, "card: Scope::Corner");
        d.Show(spec, area, [&](const Modal::Result&) { ++calls; }); d.FinishAnimationsForTest();
        RECT client{}; GetClientRect(owner, &client); MapWindowPoints(owner, nullptr, reinterpret_cast<POINT*>(&client), 2);
        RECT card{}; GetWindowRect(d.Window(), &card); const float s = GetDpiForWindow(owner) / 96.f;
        char what[200]; std::snprintf(what, sizeof what, "card: bottom-right, %ld / %ld px from the client's right / bottom edges (14 DIP = %.0f px)", client.right - card.right, client.bottom - card.bottom, 14 * s);
        Check(std::abs((client.right - card.right) - 14 * s) <= 1 && std::abs((client.bottom - card.bottom) - 14 * s) <= 1, what);
        Check(!IsWindowVisible(d.Scrim()) && !d.BlocksWindow(), "card: no scrim, the window stays usable");
        Check(GetFocus() == ownerEdit && GetForegroundWindow() != d.Window(), "card (automatic): the keyboard stays where it was");
        SetFocus(ownerEdit); Pump(60);
        Check(d.Visible(), "card: not dismissed when the owner is used");
        d.ActivateForTest(D::NotesExpandHit); Check(!d.NotesCollapsedForTest() && d.Visible(), "card: Voir tout (click) expands in place");
        { RECT now{}; GetWindowRect(d.Window(), &now); Check(now.bottom == card.bottom && now.top == card.top, "N4: at the click the card has not jumped yet"); }
        d.Frame(d.NotesExpandedAtForTest() + Motion::Milliseconds(120));
        { RECT mid{}; GetWindowRect(d.Window(), &mid); Check(mid.bottom == card.bottom && mid.right == card.right && mid.top < card.top, "N4: half-way the card is taller, its bottom-right corner fixed"); }
        d.FinishAnimationsForTest();
        RECT full{}; GetWindowRect(d.Window(), &full);
        Check(full.bottom == card.bottom && full.right == card.right && full.top < card.top, "card: the Full view grows upwards, same corner");
        d.ActivateForTest(D::CloseHit);
        Check(calls == 1 && GetFocus() == ownerEdit, "card: X closes once and leaves the focus where it was");
        d.FinishAnimationsForTest();
    }
    {   // The keyboard is in another window when the card closes: nothing is given back, nothing comes to the front. Once for a
        // card that never had the keyboard, once for a card that had it before the person went to the other window.
        HWND other = CreateWindowExW(0, wc.lpszClassName, L"other", WS_POPUP | WS_VISIBLE, 100, 820, 300, 60, nullptr, nullptr, hi, nullptr);
        HWND otherEdit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE, 10, 10, 200, 24, other, nullptr, hi, nullptr);
        for (const bool had : {false, true}) {
            SetFocus(ownerEdit); int calls = 0;
            auto spec = NotesSpec(root, true); spec.activate = false;
            d.Show(spec, area, [&](const Modal::Result&) { ++calls; }); d.FinishAnimationsForTest();
            if (had) { d.ActivateForTest(D::NotesExpandHit); d.FinishAnimationsForTest(); Check(GetFocus() == d.Window(), "card, other window: the card had the keyboard first"); }
            SetFocus(otherEdit); const HWND front = GetForegroundWindow();
            d.ActivateForTest(D::CloseHit);
            Check(calls == 1 && GetFocus() == otherEdit && GetForegroundWindow() == front, had ? "card, other window: closed after it had the keyboard, takes nothing from the other window" : "card, other window: closed without ever having the keyboard, takes nothing from the other window");
            d.FinishAnimationsForTest();
        }
        DestroyWindow(other);
    }
    {   // The entrance's frames come late (the browser is starting): the card still ends 14 DIP from the bottom.
        const float s = GetDpiForWindow(owner) / 96.f;
        const auto gap = [&] { RECT client{}, card{}; GetClientRect(owner, &client); MapWindowPoints(owner, nullptr, reinterpret_cast<POINT*>(&client), 2); GetWindowRect(d.Window(), &card); return client.bottom - card.bottom; };
        auto spec = NotesSpec(root, true); spec.activate = false; char what[200];
        d.Show(spec, area, [](const Modal::Result&) {}); const LONG start = gap(); Sleep(200);
        const bool asked = d.NextWake(Motion::Now()).frames; d.Frame(Motion::Now()); const LONG after = gap();
        std::snprintf(what, sizeof what, "card, late frame: %ld px from the bottom at first, %ld after one frame past the 150 ms (14 DIP = %.0f px)", start, after, 14 * s);
        Check(asked && start < std::lround(14 * s) && after == std::lround(14 * s), what);
        d.Abort(); d.FinishAnimationsForTest();
        // « Voir tout » pressed during the entrance, then no frame before it is over: the card grows from its own place.
        auto again = NotesSpec(root, true); again.activate = false;
        d.Show(again, area, [](const Modal::Result&) {}); d.ActivateForTest(D::NotesExpandHit); d.Frame(Motion::Now()); const LONG early = gap(); Sleep(200);
        d.Frame(Motion::Now()); const LONG growing = gap();
        std::snprintf(what, sizeof what, "card, late frame while it grows: %ld px from the bottom, then %ld (14 DIP = %.0f px)", early, growing, 14 * s);
        Check(growing == std::lround(14 * s), what);
        d.Abort(); d.FinishAnimationsForTest();
    }
    {   // Reduced motion: no clock, frame 0 poster really visible.
        d.SetReducedMotion(true); int calls = 0;
        d.Show(NotesSpec(root, true), area, [&](const Modal::Result&) { ++calls; }); d.FinishAnimationsForTest();
        Check(!d.LogoAnimatingForTest() && !d.NextWake(Motion::Now()).frames, "reduced motion: no logo frames");
        for (UINT dpi : {96u, 144u, 192u}) {
            const std::wstring png = out + L"\\mini-reduced-" + std::to_wstring(dpi) + L".png"; d.RenderForTest(png, dpi);
            const auto ink = InkIn(Load(png), dpi / 96.f, {17, 17, 37, 37});
            Check(d.LogoLoadedForTest() && ink.count > static_cast<int>(dpi * dpi / 96.f / 96.f * 400 / 12), "reduced motion: poster (frame 0) visible in the slot");
        }
        d.ActivateForTest(D::NotesExpandHit);
        Check(!d.NotesGrowingForTest() && d.HeightForTest() > 300 && d.NextWake(Motion::Now()).frames, "N4 reduced motion: the Full height at once, the 120 ms fades kept");
        d.Abort(); d.FinishAnimationsForTest(); d.SetReducedMotion(false);
        Check(calls == 1, "Abort answers once");
    }
    {   // Short window: the Full view is capped and its body scrolls; nothing becomes unreachable.
        int calls = 0; const RECT small{100, 100, 700, 100 + 260};
        SetWindowPos(owner, nullptr, 100, 100, 600, 260, SWP_NOZORDER | SWP_NOACTIVATE);   // browser dialogs fit the owner's client area
        d.Show(NotesSpec(root, false), small, [&](const Modal::Result&) { ++calls; }); d.FinishAnimationsForTest();
        const float h = d.HeightForTest(), max = d.ScrollMaxForTest();
        { char what[120]; std::snprintf(what, sizeof what, "short window: full height capped (%.0f) and scrollable (%.0f DIP)", h, max); Check(h <= 260 - 32 + .5f && max > 0, what); }
        for (int k = 0; k < 40 && d.ScrollForTest() < max - .5f; ++k) d.KeyForTest(VK_NEXT);
        Check(std::fabs(d.ScrollForTest() - max) < .5f, "short window: Pg↓ reaches the last item");
        auto nodes = d.NodesForTest(); bool lastOn = false; for (auto& n : nodes) if (n.role == Accessibility::Role::Text && n.name == L"Saisie sans scintillement dans les champs de texte.") lastOn = !n.offscreen;
        Check(lastOn, "short window: last item on screen after scrolling (UIA)");
        Check(d.RenderForTest(out + L"\\full-short-scrolled-144.png", 144), "render short scrolled");
        for (int k = 0; k < 40 && d.ScrollForTest() > 0; ++k) d.KeyForTest(VK_PRIOR);
        Check(d.ScrollForTest() == 0, "short window: Pg↑ back to the top");
        d.KeyForTest(VK_ESCAPE); Check(calls == 1, "short window: Échap closes");
        d.FinishAnimationsForTest();
        // Mini in a very short window: smaller than 218, Voir tout stays on screen.
        const RECT tiny{100, 100, 700, 100 + 200};
        SetWindowPos(owner, nullptr, 100, 100, 600, 200, SWP_NOZORDER | SWP_NOACTIVATE);
        d.Show(NotesSpec(root, true), tiny, [](const Modal::Result&) {}); d.FinishAnimationsForTest();
        const auto b = d.BoxForTest(D::NotesExpandHit);
        Check(d.HeightForTest() < 218 && b.bottom <= d.HeightForTest() - 16 + .01f && b.top > 0, "tiny window: Mini shrinks, Voir tout still inside");
        d.Abort(); d.FinishAnimationsForTest();
        SetWindowPos(owner, nullptr, 100, 100, 1000, 700, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    {   // Missing logo: the Paper still glyph is drawn instead of an empty slot.
        auto spec = NotesSpec(root, true); spec.notes.logo = root + L"\\assets\\lottie\\missing.json";
        d.Show(spec, area, [](const Modal::Result&) {}); d.FinishAnimationsForTest();
        const std::wstring png = out + L"\\mini-no-lottie-144.png"; d.RenderForTest(png, 144);
        Check(!d.LogoLoadedForTest() && !d.LogoAnimatingForTest() && InkIn(Load(png), 1.5f, {17, 17, 37, 37}).count > 40, "missing Lottie: static Paper glyph, no clock");
        d.Abort(); d.FinishAnimationsForTest();
    }
    // ---- E. the release's own notes -----------------------------------------------------------------------
    if (!RN::History().empty()) {
        const auto& h = RN::History();
        const RN::Content every = RN::Unseen(h, "", h.front().version, 0), shown = RN::Unseen(h, RN::LegacyVersion, h.front().version);   // the owner's card
        Check(shown.added.size() <= RN::DisplayLines && shown.fixed.size() <= RN::DisplayLines, "release notes: the card shows at most 10 lines per section");
        for (I18n::Locale lang : {I18n::Locale::Fr, I18n::Locale::En}) {
            I18n::SetForProcess(lang); const std::wstring tag = lang == I18n::Locale::Fr ? L"fr" : L"en";
            const auto sections = RN::Sections(every);
            d.Show(NotesSpecOf(every, root, false), area, [](const Modal::Result&) {}); d.FinishAnimationsForTest(); Pump(20);
            const auto blocks = d.NoteBlocksForTest(); size_t at = 0; bool twoLines = true, shape = true; float worst = 0;
            for (const auto& s : sections) {
                at += 2;   // rule, heading
                for (size_t i = 0; i < s.items.size(); ++i, ++at) {
                    if (at >= blocks.size()) { shape = false; break; }
                    const float hh = blocks[at].bottom - blocks[at].top; worst = std::max(worst, hh);
                    if (hh > 40.01f) { twoLines = false; std::printf("     too long (%.0f DIP): %ls\n", hh, s.items[i].c_str()); }
                }
            }
            char what[220]; std::snprintf(what, sizeof what, "release notes %ls: every line of every version fits two lines of the card (%zu lines, tallest %.0f DIP)", tag.c_str(), every.added.size() + every.fixed.size(), worst);
            Check(shape && at == blocks.size() && twoLines, what);
            d.Abort(); d.FinishAnimationsForTest();
            SetWindowPos(owner, nullptr, 100, 100, 1000, 1100, SWP_NOZORDER | SWP_NOACTIVATE);
            const RECT tall{100, 100, 1100, 1200};
            { auto es = NotesSpecOf(shown, root, false); es.notes.subtitle = RN::Subtitle(shown); d.Show(es, tall, [](const Modal::Result&) {}); } d.FinishAnimationsForTest(); Pump(20);
            { char full[200]; std::snprintf(full, sizeof full, "release notes %ls: the owner's catch-up card rendered (%zu lines, %.0f DIP, scrolls %.0f)", tag.c_str(), shown.Lines(), d.HeightForTest(), d.ScrollMaxForTest());
              Check(d.RenderForTest(out + L"\\release-full-" + tag + L"-144.png", 144), full); }
            d.ScrollForTestBy(1e4f);
            Check(d.RenderForTest(out + L"\\release-full-end-" + tag + L"-144.png", 144), "release notes: the same card scrolled to its end rendered");
            d.Abort(); d.FinishAnimationsForTest();
            d.Show(NotesSpecOf(shown, root, true), tall, [](const Modal::Result&) {}); d.FinishAnimationsForTest();
            Check(d.RenderForTest(out + L"\\release-mini-" + tag + L"-144.png", 144) && std::fabs(d.HeightForTest() - 218) < .01f, "release notes: Mini 343 x 218 rendered");
            d.Abort(); d.FinishAnimationsForTest();
            SetWindowPos(owner, nullptr, 100, 100, 1000, 700, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        I18n::SetForProcess(I18n::Locale::Fr);
    } else std::printf("note release notes: none compiled in (run through test-release-notes.ps1 to check release-notes/notes.json)\n");
    // ---- F. the catch-up card (Paper 26KK-0 / 26MU-0) -----------------------------------------------------------------
    {
        // 10 + 10 lines of the size of a real catch-up, from 3 versions.
        static const wchar_t* frLines[] = {L"Mode Focus : la page prend toute la place, les onglets se cachent.", L"Mode Annotation : un tutoriel, la bulle Commentaire ou le chat en panneau.",
            L"Onglets sur le côté : en panneau ou en colonne compacte.", L"Nouvelles fenêtres : impression avec aperçu, pages d’erreur, onglet planté.", L"Mots de passe et infos enregistrées proposés sous les champs.",
            L"Pastille « Local » pour les projets ouverts depuis cet ordinateur.", L"Menu des modèles : Claude et Codex réunis, avec leurs vrais modèles.", L"Partage d’écran : un site peut être bloqué une fois pour toutes.",
            L"Emoji en couleur dans les favoris, les onglets et les menus.", L"La fenêtre s’anime quand vous la réduisez ou l’agrandissez."};
        static std::vector<RN::Line> lines; lines.clear();
        for (const auto* l : frLines) lines.push_back({l, l});
        RN::Content big; big.id = "0.3.950"; big.since = "0.3.646"; big.versions = 3; big.added = lines; big.fixed = lines;
        RN::Content single = big; single.versions = 1; single.since.clear();
        SetWindowPos(owner, nullptr, 100, 100, 1000, 1100, SWP_NOZORDER | SWP_NOACTIVATE);
        const RECT tall{100, 100, 1100, 1200};
        for (I18n::Locale lang : {I18n::Locale::Fr, I18n::Locale::En}) {
            I18n::SetForProcess(lang); const bool fr = lang == I18n::Locale::Fr; const std::wstring tag = fr ? L"fr" : L"en";
            auto spec = NotesSpecOf(big, root, false); spec.notes.subtitle = RN::Subtitle(big);
            Check(spec.notes.subtitle == (fr ? L"Depuis la version 0.3.646" : L"Since version 0.3.646"), "catch-up: subtitle text");
            d.Show(spec, tall, [](const Modal::Result&) {}); d.FinishAnimationsForTest(); Pump(20);
            const auto sub = d.NoteSubtitleForTest(), rule = d.NoteHeadRuleForTest(); const auto blocks = d.NoteBlocksForTest();
            char what[220];
            std::snprintf(what, sizeof what, "catch-up %ls: subtitle at 41 (18 high, text at 43), head rule at 79, body from 80, first heading at 96 (got %.1f %.1f %.1f %.1f %.1f)", tag.c_str(), sub.top, sub.bottom - sub.top, rule.top, d.NotesBodyTopForTest(), blocks.empty() ? -1.f : blocks[0].top);
            Check(std::fabs(sub.top - 41) < .01f && std::fabs(sub.bottom - sub.top - 18) < .01f && std::fabs(sub.left - 17) < .01f && std::fabs(rule.top - 79) < .01f && std::fabs(rule.bottom - 80) < .01f
                  && std::fabs(d.NotesBodyTopForTest() - 80) < .01f && !blocks.empty() && std::fabs(blocks[0].top - 96) < .01f, what);
            std::snprintf(what, sizeof what, "catch-up %ls: 343 x 480 (Paper max), the body scrolls (%.0f DIP more)", tag.c_str(), d.ScrollMaxForTest());
            Check(std::fabs(d.WidthForTest() - 343) < .01f && std::fabs(d.HeightForTest() - 480) < .01f && d.ScrollMaxForTest() > 0, what);
            const auto now = Motion::Now();
            Check(d.NotesBarAlphaForTest(now) == 0, "catch-up: no scroll bar before scrolling");
            Check(d.RenderForTest(out + L"\\catchup-full-" + tag + L"-144.png", 144), "catch-up: render (top)");
            d.ScrollForTestBy(60);
            const auto t1 = Motion::Now();
            Check(d.NotesBarAlphaForTest(t1) == 1 && d.NotesBarAlphaForTest(t1 + Motion::Milliseconds(1500)) == 0 && d.NextWake(t1).delay.has_value(), "catch-up: the thin bar shows while scrolling, then goes (a wake is armed)");
            Check(d.RenderForTest(out + L"\\catchup-scrolling-" + tag + L"-144.png", 144), "catch-up: render while scrolling (bar)");
            d.ScrollForTestBy(1e4f);
            const auto end = d.NoteBlocksForTest(); const float lastBottom = end.back().bottom - d.ScrollForTest();
            std::snprintf(what, sizeof what, "catch-up %ls: at the end the last line stops 40 above the bottom edge, under the 48 fade (%.1f, card %.0f)", tag.c_str(), lastBottom, d.HeightForTest());
            Check(std::fabs(lastBottom - (480 - 1 - 40)) < .51f, what);
            Check(d.RenderForTest(out + L"\\catchup-end-" + tag + L"-144.png", 144), "catch-up: render (end)");
            auto nodes = d.NodesForTest(); bool subNode = false; for (auto& n : nodes) if (n.role == Accessibility::Role::Text && n.name == spec.notes.subtitle) subNode = true;
            Check(subNode, "catch-up: the subtitle is a UIA text node");
            d.Abort(); d.FinishAnimationsForTest();

            // Mini (26MU-0): unchanged but its button; no subtitle there.
            auto mini = NotesSpecOf(big, root, true); mini.notes.subtitle = RN::Subtitle(big);
            Check(mini.notes.showAll == (fr ? L"Voir les 20 nouveautés" : L"See all 20 changes"), "catch-up Mini: « Voir les 20 nouveautés » (every line of the card)");
            d.Show(mini, tall, [](const Modal::Result&) {}); d.FinishAnimationsForTest();
            Check(std::fabs(d.HeightForTest() - 218) < .01f && d.NoteSubtitleForTest().bottom == 0, "catch-up Mini: 343 x 218, no subtitle");
            Check(d.RenderForTest(out + L"\\catchup-mini-" + tag + L"-144.png", 144), "catch-up Mini: render");
            d.ActivateForTest(D::NotesExpandHit);
            {   // N4: the body starts where the Mini drew it and descends under the subtitle with the same spring.
                const auto t0 = d.NotesExpandedAtForTest(); const float s0 = d.NotesShiftAtForTest(t0), s120 = d.NotesShiftAtForTest(t0 + Motion::Milliseconds(120));
                std::snprintf(what, sizeof what, "catch-up N4: the body starts %.1f DIP up (the subtitle's room), %.1f at 120 ms, 0 at the end", s0, s120);
                Check(s0 < -20 && s120 > s0 && s120 < 0 && std::fabs(d.NotesShiftAtForTest(t0 + Motion::Milliseconds(600))) < .1f, what);
                Check(d.RenderForTest(out + L"\\catchup-growing-" + tag + L"-144.png", 144), "catch-up N4: render while growing");
            }
            d.FinishAnimationsForTest();
            Check(!d.NotesCollapsedForTest() && std::fabs(d.HeightForTest() - 480) < .01f && std::fabs(d.NoteSubtitleForTest().top - 41) < .01f, "catch-up: Voir les 20 nouveautés expands in place to the 480 card with its subtitle");
            d.Abort(); d.FinishAnimationsForTest();

            // One version: no subtitle, the card as before (144O-0) — still at most 480 when it is that long.
            d.Show(NotesSpecOf(single, root, false), tall, [](const Modal::Result&) {}); d.FinishAnimationsForTest();
            const auto sb = d.NoteBlocksForTest();
            Check(d.NoteSubtitleForTest().bottom == 0 && sb.size() > 2 && std::fabs(sb[0].top - 53) < .01f && std::fabs(sb[1].top - 70) < .01f && std::fabs(d.HeightForTest() - 480) < .01f,
                  "one long version: no subtitle, the rule at 53 and heading at 70 as before, at most 480");
            d.Abort(); d.FinishAnimationsForTest();
            RN::Content one; one.id = "0.3.950"; one.versions = 1; one.added = {lines[0]};
            auto oneMini = NotesSpecOf(one, root, true);
            Check(oneMini.notes.showAll == (fr ? L"Voir la nouveauté" : L"See what’s new"), "one line: « Voir la nouveauté » / « See what’s new »");
        }
        I18n::SetForProcess(I18n::Locale::Fr);
        SetWindowPos(owner, nullptr, 100, 100, 1000, 700, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    // ---- G. « fête des icônes » A ------------------------------------------------------------------------------
    {
        {   // The marker: from the generated table onto its version, then onto every card that gathers that version.
            static const RN::Line a[] = {{L"Icônes.", L"Icons."}, {nullptr, nullptr}}, b[] = {{L"Verre.", L"Glass."}, {nullptr, nullptr}}, c[] = {{L"Après.", L"After."}, {nullptr, nullptr}}, none[] = {{nullptr, nullptr}};
            static const RN::RawEntry raw[] = {{"0.3.900", "notes-a", a, none}, {"0.3.950", "notes-b", b, none}, {"0.3.990", "notes-c", c, none}, {nullptr, nullptr, nullptr, nullptr}};
            static const RN::RawFete fetes[] = {{"0.3.950", "icones-verre"}, {nullptr, nullptr}};
            const auto H = RN::FromRaw(raw, fetes);
            Check(H.size() == 3 && H[0].fete.empty() && H[1].fete == RN::FeteGlassIcons && H[2].fete.empty() && RN::FromRaw(raw)[1].fete.empty(), "fête: the generated table marks only its own version");
            Check(RN::Unseen(H, "0.3.900", "0.3.950").fete == RN::FeteGlassIcons, "fête: the card of that version shows it");
            Check(RN::Unseen(H, "0.3.800", "0.3.990").fete == RN::FeteGlassIcons, "fête: a catch-up gathering that version shows it");
            Check(RN::Unseen(H, "0.3.950", "0.3.990").fete.empty() && RN::Unseen(H, "", "0.3.900").fete.empty() && RN::Latest(H).fete.empty(), "fête: later and earlier versions keep today's card");
            Check(RN::Latest(std::vector<RN::Entry>(H.begin() + 1, H.end())).fete == RN::FeteGlassIcons, "fête: À propos (the latest notes) shows it while that version is the latest");
        }
        {   // « Once » = once ever: the « played » marker in the read state, beside « seen ».
            const auto withMarker = RN::Parse("browser-release-notes 1\r\nseen=0.3.950\r\nplayed=icones-verre\r\n");
            Check(withMarker.status == RN::Status::Ok && withMarker.seen == "0.3.950" && RN::Played(withMarker, RN::FeteGlassIcons), "fête state: « played=icones-verre » read beside « seen » (CRLF too)");
            Check(RN::Format("0.3.950", {"icones-verre"}) == "browser-release-notes 1\nseen=0.3.950\nplayed=icones-verre\n" && RN::Format("0.3.950") == "browser-release-notes 1\nseen=0.3.950\n", "fête state: written after « seen »; without it, today's file byte for byte");
            const auto old = RN::Parse("browser-release-notes 1\nseen=0.3.900\n");
            Check(old.status == RN::Status::Ok && !RN::Played(old, RN::FeteGlassIcons), "fête state: a file of an earlier build: never played");
            const auto twice = RN::Parse("browser-release-notes 1\nplayed=icones-verre\nseen=0.3.950\nplayed=icones-verre\n");
            Check(twice.status == RN::Status::Ok && twice.played.size() == 1, "fête state: any order, a repeated marker counted once");
            Check(RN::Parse("browser-release-notes 1\nplayed=icones-verre\n").status == RN::Status::Invalid && RN::Parse("browser-release-notes 1\nplayed=icones-verre\n").played.empty(), "fête state NEGATIVE: a marker without « seen » is not our file");
            Check(RN::Parse("browser-release-notes 1\nseen=0.3.950\nplayed=Icônes verre\n").status == RN::Status::Invalid && !RN::ValidFete("") && !RN::ValidFete("A") && RN::ValidFete("icones-verre"), "fête state NEGATIVE: a malformed marker = a damaged file");
            RN::Content card; card.id = "0.3.950"; card.fete = RN::FeteGlassIcons; RN::Content plain; plain.id = "0.3.990";
            Check(RN::FeteCascade(card, RN::State{}) && RN::FeteCascade(card, old) && !RN::FeteCascade(card, withMarker) && !RN::FeteCascade(plain, RN::State{}), "fête state: the cascade only for a card with the fête never played");
            const std::wstring sd = out + L"\\fete-state"; std::filesystem::remove_all(std::filesystem::path(sd)); std::filesystem::create_directories(std::filesystem::path(sd));
            const std::wstring sf = RN::PathIn(sd);
            Check(RN::MarkSeen(sd, "0.3.950", RN::FeteGlassIcons) && Bytes(sf) == "browser-release-notes 1\nseen=0.3.950\nplayed=icones-verre\n", "fête disk: the first card saves « seen » and « played » in one write, in the same file");
            Check(!RN::FeteCascade(card, RN::Load(sd)), "fête disk: after a restart the read state says played: no cascade");
            Check(RN::MarkSeen(sd, "0.3.990") && Bytes(sf) == "browser-release-notes 1\nseen=0.3.990\nplayed=icones-verre\n", "fête disk: a later card (no fête) keeps the marker");
            Check(RN::MarkSeen(sd, "0.3.990", RN::FeteGlassIcons) && Bytes(sf) == "browser-release-notes 1\nseen=0.3.990\nplayed=icones-verre\n", "fête disk: saving it again changes nothing");
            const std::string future = "browser-release-notes 2\nseen=0.3.990\n"; Put(sf, future);
            Check(!RN::MarkSeen(sd, "0.3.995", RN::FeteGlassIcons) && Bytes(sf) == future, "fête disk NEGATIVE: a future file is never overwritten for the marker");
            Check(!RN::MarkSeen(sd + L"\\missing-folder", "0.3.950", RN::FeteGlassIcons) && !std::filesystem::exists(std::filesystem::path(sd + L"\\missing-folder")), "fête disk: a failed write is reported (false), no folder created");
            Check(!RN::MarkSeen(sd, "0.3.995", "Pas un nom"), "fête disk NEGATIVE: a malformed fête name is never written");
        }
        I18n::SetForProcess(I18n::Locale::Fr);
        const unsigned long green = 0x6FD087, violet = 0xB49BFF, grey = 0xB3B3B3;   // --color-profile-vert, the lightened violet, « Personnel »
        auto fete = [&](bool mini, unsigned long ink, bool cascade = false) { auto sp = NotesSpec(root, mini); sp.notes.fete = true; sp.notes.feteInk = ink; sp.notes.feteCascade = cascade; return sp; };
        // The host's « seen » write (ReleaseNotesAtStartup): « seen » and « played » once the card is on screen.
        RN::Content feteCard = Sample(); feteCard.id = "0.3.950"; feteCard.fete = RN::FeteGlassIcons;
        const std::wstring stateDir = out + L"\\fete-state-card"; std::filesystem::remove_all(std::filesystem::path(stateDir)); std::filesystem::create_directories(std::filesystem::path(stateDir));
        int saves = 0; bool saved = false;
        auto hostFete = [&](const std::wstring& dir, bool reduced) {
            auto sp = fete(true, green, RN::FeteCascade(feteCard, RN::Load(dir))); (void)reduced;
            sp.onShown = [&, dir] { ++saves; saved = RN::MarkSeen(dir, feteCard.id, feteCard.fete); };
            return sp; };
        auto render = [&](const std::wstring& name) { const std::wstring png = out + L"\\fete-" + name + L".png"; d.LogoAtForTest(0); Check(d.RenderForTest(png, 192), ("fête: render " + std::string(name.begin(), name.end())).c_str()); return Load(png); };
        // Mean colour of the icon's bright pixels (the glass body), 2x image.
        struct Mean { double r = 0, g = 0, b = 0; int n = 0; };
        auto meanIn = [](const Image& img, D2D1_RECT_F dip) { Mean m; if (img.px.empty()) return m;
            for (UINT y = static_cast<UINT>(dip.top * 2); y < std::min<UINT>(img.h, static_cast<UINT>(dip.bottom * 2)); ++y) for (UINT x = static_cast<UINT>(dip.left * 2); x < std::min<UINT>(img.w, static_cast<UINT>(dip.right * 2)); ++x) {
                const int bl = img.At(x, y, 0), gr = img.At(x, y, 1), rd = img.At(x, y, 2); if (std::max({bl, gr, rd}) < 0x50) continue; m.r += rd; m.g += gr; m.b += bl; ++m.n; }
            if (m.n) { m.r /= m.n; m.g /= m.n; m.b /= m.n; } return m; };
        const D2D1_RECT_F trio{237.6f, 17, 299.6f, 39};

        // Today's card (no marker): nothing in the free room; its layout is the reference for « nothing moves ».
        d.Show(NotesSpec(root, true), area, [](const Modal::Result&) {}); d.FinishAnimationsForTest();
        const auto plainBlocks = d.NoteBlocksForTest(); const auto plainClose = d.BoxForTest(D::CloseHit); const auto plainOrder = d.OrderForTest(); const size_t plainNodes = d.NodesForTest().size();
        Check(!d.FeteAnimatesForTest() && InkIn(render(L"sans-repere-343"), 2, trio).count == 0, "fête: a card without the marker draws nothing in the free room");
        d.Abort(); d.FinishAnimationsForTest();

        // The first Mini with the marker: the cascade, frames at its start, middle and end.
        saves = 0; saved = false;
        d.Show(hostFete(stateDir, false), area, [](const Modal::Result&) {});
        Check(d.FeteAnimatesForTest() && d.FeteMovingForTest() && d.NextWake(Motion::Now()).frames, "fête: the first Mini plays the cascade (frames requested)");
        Check(saves == 1 && saved && RN::Played(RN::Load(stateDir), RN::FeteGlassIcons) && RN::Load(stateDir).seen == "0.3.950", "fête: the first Mini, on screen, saves the « played » marker with « seen »");
        d.FinishAnimationsForTest();   // the card's own 150 ms; the icons keep their own clock (fixed below)
        bool boxes = true; for (int i = 0; i < 3; ++i) { const auto r = d.FeteBoxForTest(i); boxes = boxes && std::fabs(r.left - (237.6f + 22 * i)) < .01f && std::fabs(r.right - r.left - 18) < .01f && std::fabs(r.top - 19) < .01f && std::fabs(r.bottom - 37) < .01f; }
        Check(boxes, "fête: icons of 18 at x 237.6 / 259.6 / 281.6, y 19 (a 62 x 22 row ending at 299.6, 43.4 from the right edge; top 16 in the padding box)");
        Check(std::fabs(plainClose.left - d.BoxForTest(D::CloseHit).left) < .01f && std::fabs(plainClose.left - 307.6f) < .01f && std::fabs(d.BoxForTest(D::CloseHit).left - d.FeteBoxForTest(2).right - 8) < .01f, "fête: the close does not move (its 24 box at 307.6), the row ends 8 before it");
        { const auto bl = d.NoteBlocksForTest(); bool same = bl.size() == plainBlocks.size(); for (size_t i = 0; same && i < bl.size(); ++i) same = std::fabs(bl[i].top - plainBlocks[i].top) < .01f && std::fabs(bl[i].bottom - plainBlocks[i].bottom) < .01f;
          Check(same && std::fabs(d.HeightForTest() - 218) < .01f, "fête: the body and the 218 card are where they were (nothing jumps)"); }
        Check(d.OrderForTest() == plainOrder && d.NodesForTest().size() == plainNodes, "fête: decorative: the same focus order and the same UIA nodes");
        d.FeteAtForTest(0);
        Check(d.FeteProgressForTest(0) == 0 && d.FeteProgressForTest(2) == 0 && InkIn(render(L"vert-343-debut"), 2, trio).count == 0, "fête: start (0 ms, the card appearing): no icon yet");
        d.FeteAtForTest(150 + 90);
        { const float p0 = d.FeteProgressForTest(0), p1 = d.FeteProgressForTest(1), p2 = d.FeteProgressForTest(2); render(L"vert-343-milieu");
          char what[200]; std::snprintf(what, sizeof what, "fête: middle (240 ms): house %.2f, star folder %.2f, heart folder %.2f (one after the other)", p0, p1, p2);
          Check(p0 > .5f && p0 < 1 && p1 > 0 && p1 < p0 && p2 == 0, what); }
        d.FeteAtForTest(450);
        const auto end = render(L"vert-343-fin");
        Check(d.FeteProgressForTest(0) == 1 && d.FeteProgressForTest(2) == 1, "fête: end (450 ms): every icon in place");
        { const auto m = meanIn(end, {237.6f, 19, 255.6f, 37}); char what[200]; std::snprintf(what, sizeof what, "fête green: the house in the profile's green (mean %.0f %.0f %.0f over %d px)", m.r, m.g, m.b, m.n);
          Check(m.n > 200 && m.g > m.r + 30 && m.g > m.b + 30, what); }
        for (int i = 0; i < 3; ++i) Check(InkIn(end, 2, d.FeteBoxForTest(i)).count > 150, "fête: each icon drawn in its box");
        Check(InkIn(end, 2, {43, 17, 237.6f, 37}).r <= 231.6f && InkIn(end, 2, {43, 17, 160, 37}).count > 50, "fête: the title in place, its box ending 6 before the row (x 231.6)");
        d.FeteAtForTest(-1); Pump(520);
        Check(!d.FeteMovingForTest() && d.FeteProgressForTest(2) == 1, "fête: still after about 450 ms, nothing moves any more");
        // Mini -> Full: the icons stay, no replay.
        d.ActivateForTest(D::NotesExpandHit); d.FinishAnimationsForTest();
        Check(!d.FeteMovingForTest() && d.FeteProgressForTest(0) == 1 && InkIn(render(L"vert-343-grande"), 2, trio).count > 300, "fête: Voir tout keeps the icons, no new cascade");
        d.Abort(); d.FinishAnimationsForTest();
        // Once ever: after a restart (the read state saved above) the Mini, Voir tout, À propos and a catch-up show them at once.
        d.Show(hostFete(stateDir, false), area, [](const Modal::Result&) {}); d.FinishAnimationsForTest(); d.FeteAtForTest(0);
        { const auto img = render(L"vert-343-apres-redemarrage");
          Check(!d.FeteAnimatesForTest() && d.FeteProgressForTest(0) == 1 && d.FeteProgressForTest(2) == 1 && !d.FeteMovingForTest() && InkIn(img, 2, trio).count == InkIn(end, 2, trio).count, "fête after a restart: the Mini shows the icons at once (the saved marker), as at the end of the cascade"); }
        d.FeteAtForTest(-1); d.ActivateForTest(D::NotesExpandHit); d.FinishAnimationsForTest();
        Check(!d.FeteMovingForTest() && d.FeteProgressForTest(0) == 1 && InkIn(render(L"vert-343-apres-redemarrage-grande"), 2, trio).count > 300, "fête after a restart: Voir tout keeps the icons at once");
        d.Abort(); d.FinishAnimationsForTest();
        d.Show(fete(false, green, true), area, [](const Modal::Result&) {}); d.FinishAnimationsForTest();
        Check(!d.FeteAnimatesForTest() && d.FeteProgressForTest(0) == 1, "fête: the Full view (À propos) never plays the cascade, the icons at once");
        d.Abort(); d.FinishAnimationsForTest();
        { std::vector<Modal::NoteSection> sections; const auto notes = RN::Sections(Sample()); for (const auto& s : notes) sections.push_back({s.kind == RN::Kind::Fixed, s.title, s.items});
          auto sp = Modal::ReleaseNotesSpec(std::move(sections), RN::Spoken(notes), root + L"\\assets\\lottie\\logo-spin.json", true, L"Depuis la version 0.3.900");
          sp.notes.fete = true; sp.notes.feteInk = green; sp.notes.feteCascade = RN::FeteCascade(feteCard, RN::Load(stateDir));
          d.Show(sp, area, [](const Modal::Result&) {}); d.FinishAnimationsForTest();
          Check(!sp.notes.feteCascade && !d.FeteAnimatesForTest() && d.FeteProgressForTest(0) == 1 && !d.FeteMovingForTest(), "fête after a restart: a catch-up Mini gathering that version shows the icons at once"); }
        d.Abort(); d.FinishAnimationsForTest();
        // Reduced motion at the first appearance: there at once, and the marker saved all the same (never played later).
        const std::wstring reducedDir = out + L"\\fete-state-reduced"; std::filesystem::remove_all(std::filesystem::path(reducedDir)); std::filesystem::create_directories(std::filesystem::path(reducedDir));
        d.SetReducedMotion(true); saves = 0; saved = false;
        d.Show(hostFete(reducedDir, true), area, [](const Modal::Result&) {}); d.FinishAnimationsForTest(); d.FeteAtForTest(0);
        { const auto img = render(L"vert-343-mouvement-reduit");
          Check(d.FeteProgressForTest(0) == 1 && d.FeteProgressForTest(2) == 1 && !d.FeteMovingForTest() && InkIn(img, 2, trio).count == InkIn(end, 2, trio).count, "fête reduced motion: the icons there at once, as at the end of the cascade");
          Check(saves == 1 && saved && !RN::FeteCascade(feteCard, RN::Load(reducedDir)), "fête reduced motion: the marker saved at the first appearance too (it never plays later)"); }
        d.Abort(); d.FinishAnimationsForTest(); d.SetReducedMotion(false); d.FeteAtForTest(-1);
        // A write that fails (no such folder): the card opens and draws as usual; the cascade simply stays to play.
        saves = 0; saved = true;
        d.Show(hostFete(out + L"\\fete-state-missing\\nowhere", false), area, [](const Modal::Result&) {});
        Check(saves == 1 && !saved && d.Visible() && d.FeteAnimatesForTest(), "fête: a failed « seen » write leaves the card open, the cascade playing");
        d.FinishAnimationsForTest(); d.FeteAtForTest(450);
        Check(InkIn(render(L"vert-343-ecriture-ratee"), 2, trio).count == InkIn(end, 2, trio).count && d.HeightForTest() > 217, "fête: after the failed write the card and its icons are drawn whole");
        d.Abort(); d.FinishAnimationsForTest(); d.FeteAtForTest(-1);

        // Colours and widths: green, violet, grey at 343 and 320; English; a long title.
        auto still = [&](const Modal::Spec& sp, const RECT& at) { d.Show(sp, at, [](const Modal::Result&) {}); d.FinishAnimationsForTest(); d.FeteAtForTest(450); };
        const RECT narrow{100, 100, 100 + 348, 800};
        for (int w : {343, 320}) {
            const bool slim = w == 320; const RECT& at = slim ? narrow : area;
            if (slim) SetWindowPos(owner, nullptr, 100, 100, 348, 700, SWP_NOZORDER | SWP_NOACTIVATE);
            const float left = slim ? 214.6f : 237.6f; const D2D1_RECT_F row{left, 17, left + 62, 39};   // 8 before the close's box (284.6 / 307.6)
            for (auto ink : {green, violet, grey}) {
                const std::wstring tint = ink == green ? L"vert" : ink == violet ? L"violet" : L"gris";
                still(fete(true, ink), at);
                const auto img = render(tint + L"-" + std::to_wstring(w));
                const auto m = meanIn(img, d.FeteBoxForTest(0)); const auto mf = meanIn(img, d.FeteBoxForTest(1));
                const bool hue = ink == green ? m.g > m.r + 30 && m.g > m.b + 30 && mf.g > mf.r + 30
                               : ink == violet ? m.b > m.g + 30 && m.r > m.g && mf.b > mf.g + 30
                               : std::fabs(m.r - m.g) < 10 && std::fabs(m.g - m.b) < 10 && std::fabs(mf.r - mf.b) < 10;
                char what[260]; std::snprintf(what, sizeof what, "fête %ls %d: width %.0f, row at x %.1f, house mean %.0f %.0f %.0f, star folder %.0f %.0f %.0f, title ink to x %.1f",
                    tint.c_str(), w, d.WidthForTest(), d.FeteBoxForTest(0).left, m.r, m.g, m.b, mf.r, mf.g, mf.b, InkIn(img, 2, {43, 17, left, 37}).r);
                Check(std::fabs(d.WidthForTest() - w) < .01f && std::fabs(d.FeteBoxForTest(0).left - left) < .01f && std::fabs(d.BoxForTest(D::CloseHit).left - d.FeteBoxForTest(2).right - 8) < .01f
                      && hue && InkIn(img, 2, row).count > 600 && InkIn(img, 2, {43, 17, left, 37}).r <= left - 6, what);
                d.Abort(); d.FinishAnimationsForTest();
            }
            I18n::SetForProcess(I18n::Locale::En);
            still(fete(true, green), at);
            { const auto img = render(L"vert-" + std::to_wstring(w) + L"-anglais"); Check(InkIn(img, 2, {43, 17, left, 37}).count > 50 && InkIn(img, 2, {43, 17, left, 37}).r <= left - 6 && InkIn(img, 2, row).count > 600, "fête EN: « What’s new » and the icons side by side"); }
            d.Abort(); d.FinishAnimationsForTest();
            I18n::SetForProcess(I18n::Locale::Fr);
            { auto sp = fete(true, green); sp.title = L"Nouveautés de la grande version du mois de décembre"; still(sp, at);
              const auto img = render(L"vert-" + std::to_wstring(w) + L"-titre-long");
              char what[200]; std::snprintf(what, sizeof what, "fête: a long title stops 6 before the icons (ink to x %.1f, row from %.1f), the icons whole", InkIn(img, 2, {43, 17, 343, 37}).r, left);
              Check(InkIn(img, 2, {left - 6, 17, left, 39}).count == 0 && InkIn(img, 2, row).count > 600, what); }
            d.Abort(); d.FinishAnimationsForTest();
            if (slim) SetWindowPos(owner, nullptr, 100, 100, 1000, 700, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        d.FeteAtForTest(-1);
    }
    d.Dispose(); DestroyWindow(owner); CoUninitialize();
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
