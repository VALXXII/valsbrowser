#pragma once
// B05 « Réglages › Mots de passe » as a stand-alone DEMONSTRATION surface (Paper p-D-0, EX3-0):
// list → detail → inline delete confirmation, fed ONLY by fictitious accounts held in memory.
// Nothing is stored, nothing is read from a page, nothing is captured; every view carries the
// « Démonstration » badge. Paper draws it as a 332 DIP sub-view of the Réglages panel; the
// Réglages panel is not touched here (file ownership), so it is a Modal::Dialog (same material,
// zero shadow, 332 DIP, centred over the window scrim) reusing the settings vocabulary.
//
// API:
//   NativeChrome::PasswordDemo::Window (alias of Demo)
//     bool Create(HINSTANCE, HWND owner, const std::wstring& root, Hooks{wake, announce})
//     void Dispose()
//     bool Show(RECT area, std::function<void()> closed = {}) // list view; false if already open
//     void Hide()                                              // closes (closed() runs once)
//     bool Visible() const; HWND Window() const; const std::vector<Account>& Accounts() const;
//     void SetReal(accounts, remove)   // remove(id) -> RemoveResult (a bool converts: true = removed)
//     Motion::Wake NextWake(Motion::Time) const; void Frame(Motion::Time); void SetReducedMotion(bool)
// Keyboard: Tab cycles, Entrée/Espace open a row or press a button, Échap closes the surface
// (from a detail or confirmation it closes too: one surface, one Échap). Focus returns to
// whatever had it before Show.
#include "modal.h"

namespace NativeChrome {
namespace PasswordDemo {
struct Account { std::wstring site, user, password /* fictitious */, page, modified; std::uint64_t id = 0; /* real mode: the vault entry (review F1) */ };
// Paper B05 sample rows, with every identifier and secret fictitious. (Paper's ameli.fr row
// shows a number shaped like a real social security number: replaced by an obvious fake.)
inline std::vector<Account> SampleAccounts() {
    return {
        {L"github.com", L"valxxii", L"Lumen-atelier-2026!", L"github.com/login", TRF(vault_modified_on, L"12", TR(month_long_3), L"2026")},
        {L"github.com", L"atelier-lumen-bot", L"exemple-robot-0000", L"github.com/login", TRF(vault_modified_on, L"2", TR(month_long_2), L"2026")},
        {L"ameli.fr", L"0 00 00 00 000 000", L"exemple-ameli-0000", L"ameli.fr/assure", TRF(vault_modified_on, L"5", TR(month_long_1), L"2026")},
        {L"sncf-connect.com", L"v.mercier@exemple.fr", L"exemple-train-0000", L"sncf-connect.com/connexion", TRF(vault_modified_on, L"9", TR(month_long_10), L"2025")},
        {L"mail.proton.me", L"v.mercier@exemple.fr", L"exemple-mail-0000", L"account.proton.me/login", TRF(vault_modified_on, L"21", TR(month_long_8), L"2025")},
    };
}
class Demo {
public:
    struct Hooks { std::function<void()> wake; std::function<void(const std::wstring&)> announce; };
    enum class View { List, Detail, Confirm };
    // QC Réglages 16: why a removal did not happen, as the host's removal already reports it (read here, never re-decided).
    enum class Removal { Removed, NotWritten, Gone, Unreadable };
    struct RemoveResult { Removal why = Removal::NotWritten; RemoveResult(bool removed) : why(removed ? Removal::Removed : Removal::NotWritten) {} RemoveResult(Removal w) : why(w) {} };
    static std::wstring RemovalText(Removal why) { return why == Removal::Gone ? TR(vault_account_gone) : why == Removal::Unreadable ? TR(vault_file_unreadable) : TR(vault_delete_not_written); }
private:
    enum : int { BackButton = 20, DeleteButton = 21, ConfirmButton = 22, KeepButton = 23, EngineLink = 24 };
    Modal::Dialog dialog_; Hooks hooks_; std::vector<Account> accounts_ = SampleAccounts();
    // B05 REAL mode (E8, vault): the vault's accounts WITHOUT any decrypted secret (no reveal), removal
    // through `remove_` (the vault transaction; false = not removed, said so). No « Démonstration » badge.
    bool real_ = false, readOnly_ = false; std::function<RemoveResult(std::uint64_t)> remove_;
    // Owner decision « option A »: the engine's old saved passwords. `engineOffer_`: the deletion is offered (30 days of use,
    // « Mots de passe » on, vault readable; never in a read-only list); `engineDeleted_`: the person deleted them.
    bool engineOffer_ = false, engineDeleted_ = false; std::function<void()> engineAsk_;
    bool savingOffered_ = true;   // QC Réglages 22: the « Mots de passe » switch (Browser offers to save only while it is on)
    std::function<void()> closed_; View view_ = View::List; size_t current_ = 0;
    Modal::Spec Base() const {
        Modal::Spec s; s.kind = Modal::Kind::Passwords; s.scope = Modal::Scope::Window; s.width = 332; s.demo = !real_; s.closeButton = true;
        s.onButton = [this](int id) { const_cast<Demo*>(this)->OnButton(id); };
        return s;
    }
    Modal::Spec ListSpec() const {
        Modal::Spec s = Base(); s.automationId = real_ ? L"PasswordList" : L"PasswordDemoList"; s.title = TR(settings_passwords);
        s.subtitle = readOnly_ ? std::wstring(TR(vault_list_read_only)) : real_ ? std::wstring(engineDeleted_ || (engineOffer_ && !readOnly_) ? TR(vault_list_subtitle_short) : TR(vault_list_subtitle))   /* the offer's own line speaks of the engine */ : std::wstring(TR(vault_demo_subtitle));
        // Option A: no Paper frame for this offer (flagged). Built from the small popups (A10, PUX-0): the explanation as an
        // info line (B05's PW-COEXIST footer line), then the family's 32 DIP link row « label  › » (Paper QM2-0) that leads
        // to the confirmation; both sit together above the list. No destructive button here: the danger is in the dialog.
        if (real_ && !readOnly_ && engineOffer_ && !engineDeleted_) {
            s.notices.push_back({DialogKit::Glyph::info, TR(vault_engine_offer_text), false});
            s.links.push_back({EngineLink, TR(vault_engine_offer_action), L"VaultEngineOffer"});
        } else if (real_ && engineDeleted_) s.notices.push_back({DialogKit::Glyph::checkCircle, TR(vault_engine_deleted), false});
        s.accountsTitle = TRF(vault_saved_count, std::to_wstring(accounts_.size())); s.accountsNavigate = true;
        for (auto& a : accounts_) s.accounts.push_back({a.site + L" · " + a.user, std::wstring(12, L'\x2022')});
        if (accounts_.empty()) s.accountsTitle = real_ ? TR(vault_list_empty) : TR(vault_demo_list_empty);
        if (accounts_.empty() && real_ && !readOnly_) s.accountsHint = savingOffered_ ? TR(vault_list_empty_hint) : TR(vault_list_empty_off_hint);   // QC 22: how it fills; private: unchanged
        return s;
    }
    Modal::Spec DetailSpec(bool confirm) const {
        const Account& a = accounts_[current_];
        Modal::Spec s = Base(); s.automationId = confirm ? L"PasswordDemoConfirm" : L"PasswordDemoDetail"; s.title = a.site;
        Modal::Field user; user.label = TR(auth_user); user.value = a.user; user.automationId = L"PasswordDemoUser";
        Modal::Field pass; pass.label = TR(settings_passwords_singular); pass.value = real_ ? std::wstring(12, L'\x2022') : a.password; pass.password = true; pass.reveal = !real_; pass.automationId = L"PasswordDemoPassword";   // real: never decrypted here
        s.fields = {user, pass};
        const std::wstring when = real_ ? a.modified : TRF(vault_used_on, a.page, a.modified);   // real: no usage trace is kept
        if (!when.empty()) s.notices.push_back({DialogKit::Glyph::info, when, false});   // no date: no row (never a lone « i »)
        if (confirm) {   // Paper F7Q-0: confirmation inside the panel, no modal; focus on « Supprimer »
            s.danger = {TR(vault_delete_title), L"", TRF(vault_delete_body, a.user, a.site), true};
            Modal::Button keep = Modal::Make(KeepButton, TR(common_cancel), Modal::Role::Secondary, false, false, false, L"PasswordDemoKeep"); keep.closes = false;
            Modal::Button del = Modal::Make(ConfirmButton, TR(common_delete), Modal::Role::Danger, false, false, true, L"PasswordDemoDelete"); del.closes = false;
            s.buttons = {keep, del}; s.stretchButtons = true;
        } else {
            Modal::Button del = Modal::Make(DeleteButton, TR(vault_delete_ask), Modal::Role::Danger, false, false, false, L"PasswordDemoAskDelete"); del.closes = false; del.leading = true;
            Modal::Button back = Modal::Make(BackButton, TR(common_back), Modal::Role::Secondary, false, false, true, L"PasswordDemoBack"); back.closes = false;
            s.buttons = {del, back}; s.softButtons = true;
            if (readOnly_) { s.buttons = {back}; s.notices.push_back({DialogKit::Glyph::info, TR(vault_delete_private), false}); }   // §6: no inert action
        }
        return s;
    }
    void Go(View v) { view_ = v; dialog_.Update(v == View::List ? ListSpec() : DetailSpec(v == View::Confirm)); }
    void OnButton(int id) {
        if (id >= Modal::Dialog::AccountHit(0) && id < Modal::Dialog::AccountHit(0) + 700) { current_ = static_cast<size_t>(id - Modal::Dialog::AccountHit(0)); if (current_ < accounts_.size()) Go(View::Detail); return; }
        switch (id) {
        case BackButton: Go(View::List); break;
        case DeleteButton: Go(View::Confirm); break;
        case KeepButton: Go(View::Detail); break;
        case ConfirmButton: {
            if (current_ < accounts_.size()) {
                const std::wstring user = accounts_[current_].user, site = accounts_[current_].site;   // « {0} sur {1} »: one message, two values
                // QC Réglages 16: a removal that did not happen keeps the row and says why in the sheet's red line (Modal SetError,
                // announced once by the window itself), with what to do next.
                if (real_) { const RemoveResult r = remove_ ? remove_(accounts_[current_].id) : RemoveResult(false); if (r.why != Removal::Removed) { Go(View::Detail); dialog_.SetError(RemovalText(r.why)); break; } }
                SecureZeroMemory(accounts_[current_].password.data(), accounts_[current_].password.size() * sizeof(wchar_t));
                accounts_.erase(accounts_.begin() + static_cast<std::ptrdiff_t>(current_));
                if (hooks_.announce) hooks_.announce(real_ ? TRF(vault_deleted_said, user, site) : TRF(vault_deleted_demo_said, user, site));
            }
            Go(View::List); break;
        }
        }
    }
public:
    ~Demo() { Dispose(); }
    bool Create(HINSTANCE instance, HWND owner, const std::wstring& root, Hooks hooks = {}) {
        hooks_ = std::move(hooks);
        Modal::Dialog::Hooks h; h.wake = hooks_.wake;
        return dialog_.Create(instance, owner, root, std::move(h));
    }
    void Dispose() { dialog_.Dispose(); for (auto& a : accounts_) SecureZeroMemory(a.password.data(), a.password.size() * sizeof(wchar_t)); closed_ = nullptr; }
    bool Show(RECT area, std::function<void()> closed = {}) {
        if (dialog_.Visible()) return false;
        closed_ = std::move(closed); view_ = View::List;
        // The offer's link closes the list (one surface at a time) and then asks the host for the confirmation.
        return dialog_.Show(ListSpec(), area, [this](const Modal::Result& r) { auto c = std::move(closed_); closed_ = nullptr; if (c) c();
            if (r.button == EngineLink && engineOffer_ && !engineDeleted_ && engineAsk_) { auto ask = engineAsk_; ask(); } });
    }
    void Hide() { dialog_.Abort(); }
    bool Visible() const { return dialog_.Visible(); }
    HWND Window() const { return dialog_.Window(); }
    View CurrentView() const { return view_; }
    const std::vector<Account>& Accounts() const { return accounts_; }
    // Real mode: `accounts` carry no secret (password empty); `remove(i)` removes the i-th from the vault.
    void SetReadOnly(bool readOnly) { readOnly_ = readOnly; }
    void SetSavingOffered(bool on) { savingOffered_ = on; }   // QC 22: the host's « Mots de passe » switch, read when the list opens
    void SetReal(std::vector<Account> accounts, std::function<RemoveResult(std::uint64_t)> remove) { for (auto& a : accounts_) SecureZeroMemory(a.password.data(), a.password.size() * sizeof(wchar_t)); accounts_ = std::move(accounts); for (auto& a : accounts_) a.password.clear(); remove_ = std::move(remove); real_ = true; }
    bool Real() const { return real_; }
    // Option A: whether the deletion of the engine's old passwords is offered, and what the button asks the host.
    void SetEngineOffer(bool offered, std::function<void()> ask) { engineOffer_ = offered; engineAsk_ = std::move(ask); engineDeleted_ = false; }
    // The person deleted them: the offer goes, the list says so (this time it is shown).
    void EngineDeleted() { engineDeleted_ = true; engineOffer_ = false; if (dialog_.Visible() && view_ == View::List) Go(View::List); }
    Modal::Spec ListSpecForTest() const { return ListSpec(); }
    // Back to the fictitious demonstration (the sandbox): never shows real accounts.
    void SetDemo() { for (auto& a : accounts_) SecureZeroMemory(a.password.data(), a.password.size() * sizeof(wchar_t)); accounts_ = SampleAccounts(); remove_ = nullptr; real_ = false; readOnly_ = false; }
    Modal::Dialog& Surface() { return dialog_; }   // tests
    Motion::Wake NextWake(Motion::Time now) const { return dialog_.NextWake(now); }
    void Frame(Motion::Time now) { dialog_.Frame(now); }
    void SetReducedMotion(bool reduced) { dialog_.SetReducedMotion(reduced); }
};
// The lead's integration names the type Window (a class cannot have a Window() member).
using Window = Demo;
} // namespace PasswordDemo
} // namespace NativeChrome
