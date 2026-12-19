#pragma once
// QC chat 5 (Designer, board « Proposition — QC Chat 5 · Raison d'un échec d'installation », values in
// qc-dessins/chat-b/valeurs-chat-b.md): why an agent's install or sign-in failed, one sentence per cause (what happened,
// then what to do), the SAME for the chat's « Choisissez votre agent » block (src/chat-ton-agent.h), Réglages › Agents
// (src/chat-agents-view.h → src/settings-panel.h) and the tutorial's « Ton agent » screen (src/annotation-onboarding.h).
// The raw cause (AgentStatus::Status::detail, « never shown » until now) only goes in the reason's tooltip, cleaned by
// ChatReason::Clean (no path of the PC, user name, token or address; any doubt: no tooltip), cut at 200 characters.
// Header-only; the catalogue has every word.
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

#include "i18n.h"
#include "agent-status.h"
#include "chat-reason.h"

namespace AgentReasonText {

inline const wchar_t* Name(AgentStatus::Agent a) { return a == AgentStatus::Agent::Codex ? TR(brand_codex) : TR(agents_brand_claude_code); }

// The sentence under « Échec de l'installation » / « Échec de la connexion »; "" when the agent did not fail (Cancelled is
// not a failure: nothing).
inline std::wstring Text(const AgentStatus::Status& s) {
    using R = AgentStatus::Reason;
    if (s.state != AgentStatus::State::Error) return std::wstring();
    const std::wstring n = Name(s.agent);
    switch (s.reason) {
    case R::Cancelled: return std::wstring();
    case R::Network: return TR(ton_agent_reason_network);
    case R::FileInUse: return TRF(ton_agent_reason_file_in_use, n);
    case R::ExecutionPolicy: return TRF(ton_agent_reason_policy, n);
    case R::Timeout: return TR(ton_agent_reason_timeout);
    case R::Disk: return TR(ton_agent_reason_disk);
    case R::NotFoundAfterInstall: return TRF(ton_agent_reason_not_found, n);
    case R::SignInFailed: return s.agent == AgentStatus::Agent::Codex ? TR(ton_agent_reason_signin_codex) : TR(ton_agent_reason_signin_claude);
    case R::SignInTimeout: return TR(ton_agent_reason_signin_timeout);
    default: return TR(ton_agent_reason_installer);   // InstallerFailed, and an install error without a known cause
    }
}
// « Installer moi-même ↗ » comes first, as the strong button (the profile's accent), when trying again cannot help: PowerShell
// is blocked by an administrator's rule. Otherwise « Réessayer » (neutral) stays first, the link next to it.
inline bool ManualFirst(const AgentStatus::Status& s) { return s.state == AgentStatus::State::Error && s.reason == AgentStatus::Reason::ExecutionPolicy; }

// UTF-8 → UTF-16 without Windows (code points from ChatReason's own decoder).
inline std::wstring Wide(std::string_view u8) {
    std::vector<char32_t> cps; if (!ChatReason::detail::Decode(u8, cps)) return std::wstring();
    std::wstring w; w.reserve(cps.size());
    for (char32_t c : cps) { if (c >= 0x10000) { c -= 0x10000; w += wchar_t(0xD800 + (c >> 10)); w += wchar_t(0xDC00 + (c & 0x3FF)); } else w += wchar_t(c); }
    return w;
}
// This PC's user name as UTF-8 (never shown: ChatReason::Clean takes it out of a detail); "" when unknown.
inline std::string UserName() {
    static const std::string name = [] {
        std::wstring w; size_t n = 0;
        if (_wgetenv_s(&n, nullptr, 0, L"USERNAME") == 0 && n > 1) { w.resize(n); if (_wgetenv_s(&n, w.data(), w.size(), L"USERNAME") != 0) w.clear(); while (!w.empty() && w.back() == L'\0') w.pop_back(); }
        std::string o;
        for (size_t i = 0; i < w.size(); ++i) {
            char32_t c = w[i];
            if (c >= 0xD800 && c <= 0xDBFF && i + 1 < w.size()) { c = 0x10000 + ((c - 0xD800) << 10) + (w[++i] - 0xDC00); }
            ChatReason::detail::Encode(c, o);
        }
        return o;
    }();
    return name;
}
// The tooltip of the reason: the raw detail, cleaned, in technical English as it came, 200 characters at most; "" = no
// tooltip (no detail, or any doubt).
inline std::wstring Detail(const AgentStatus::Status& s) {
    if (s.state != AgentStatus::State::Error || s.reason == AgentStatus::Reason::Cancelled || s.detail.empty()) return std::wstring();
    return Wide(ChatReason::Clean(s.detail, UserName(), 200));
}

}  // namespace AgentReasonText
