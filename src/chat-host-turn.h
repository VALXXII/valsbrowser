#pragma once
// Chat intégré — agent session and turns (included by src/chat-host.h; see its header for the whole picture).
namespace Chat {

void ProcessQueue(); bool TakeShownAside(); void AttachQueuedAnchor(Queued& q); void ApplyMark(const char* state, const std::string& selector); void AfterTurnPage(const std::vector<std::string>& paths); void ArmAgentIdle(); void StopTurn();
void StartTurn(const std::string& text, const std::vector<std::string>& elementIds, const std::vector<std::string>& attachmentIds);
void DisposeSession(const wchar_t* why);
void SendPrompt(); void ModeSettled(); void ModeRefused(const Acp::Event& e);   // SEC-13
void ReleaseHeldQueue(const wchar_t* why);   // « Ton agent »: the messages held behind an agent that stopped
void MaybeReadModels();                      // #128 v2: an agent's model list read before its first chat
void ChatSetupReady(AgentStatus::Agent a);   // « Ton agent »: an agent set up from the chat's block is ready (src/chat-ton-agent.h)
void ModelReadBusy();                        // « Ton agent » × #128 v2: a start event — the read waits for a calm chat
void StopModelReadForStart();                // the chat's own session starts: a read still running stops

// ---------------------------------------------------------------- « Ton agent »: the agents' one status (src/agent-status.h)
// The chat never detects agents on its own any more: it shows AgentStatus (src/chat-agent-status.h maps it), the same
// status the tutorial, Réglages › Agents and the band read. Started once with the browser (ChatAgentsStartup, main).
std::wstring ChatAgentText(ChatAgentStatus::Text t) {
    using T = ChatAgentStatus::Text;
    switch (t) {
    case T::NotInstalled: return TR(chat_agent_not_installed);
    case T::TooOld: return TR(chat_agent_too_old);
    case T::NotConnected: return TR(chat_agent_not_connected);
    case T::Starting: return TR(chat_agent_starting);
    case T::Installing: return TR(agents_installing);
    case T::SigningIn: return TR(agents_status_signing_in);
    case T::Installed: return TR(chat_agent_installed);
    case T::FirstUse: return TR(chat_agent_first_use);
    case T::None: break;
    }
    return L"";
}
void ApplyStatus(const std::string& id, const AgentStatus::Status& s) {
    auto& a = agentInfo[id]; const auto v = ChatAgentStatus::Of(s);
    a.known = v.known; a.cli = v.cli; a.prepared = s.runtimeReady;
    if (s.state == AgentStatus::State::Ready) a.signedIn = true;   // lot R (530a287): « jamais connecté » vs « plus connecté »
    if (sessionReady && id == agentId) return;   // a live session says more than a detection
    if (sessionStarting && id == agentId) return;
    if (preparing && a.status == "preparing" && s.state != AgentStatus::State::Installing) return;   // the chat's own download shows its progress
    a.status = v.status; a.detail = ChatAgentText(v.text); a.progress = -1;
}
// The agent is chosen without a screen: this site's last one or the user's pick (agentChosen); else, once BOTH agents are
// detected (never the one whose detection answered first: the hub tells them one by one), a ready one — Claude Code
// first —, else an installed one. Never under a conversation, a session or a turn; a ready current agent is kept.
void ChooseInstalledAgent() {
    if (agentChosen || turn.active || !convo.data.items.empty() || session) return;
    for (const auto& def : Agents) if (AgentStatus::Get(def.rt).state == AgentStatus::State::Unknown) return;
    const AgentDef* best = nullptr;
    for (const auto& def : Agents) if (AgentStatus::Get(def.rt).Ready()) { best = &def; break; }
    if (!best) for (const auto& def : Agents) if (agentInfo[def.id].cli) { best = &def; break; }
    const AgentDef* now = AgentOf(agentId);
    if (!best || best == now || (now && AgentStatus::Get(now->rt).Ready()) || (now && agentInfo[agentId].cli && !AgentStatus::Get(best->rt).Ready())) return;
    agentId = best->id; convo.data.head.agentId = agentId;
    ::Log(std::wstring(L"AGENTS the chat's agent chosen by itself (") + (AgentStatus::Get(best->rt).Ready() ? L"ready" : L"the only one installed") + L"): " + W(best->id));   // i18n-exempt: log detail; may run before any chat opening: never « CHAT »
}
void ApplyAllStatuses() { for (const auto& def : Agents) ApplyStatus(def.id, AgentStatus::Get(def.rt)); }
void StartSession();
// A sign-in that ended well (from the chat's « Se connecter », the « Ton agent » screen or Réglages): the chat's agent starts
// again, as it did when its own sign-in console closed.
std::map<AgentRuntime::Agent, AgentStatus::State> lastAgentState;
void AfterAgentChange(const AgentStatus::Status& s, AgentStatus::State before) {
    if (before != AgentStatus::State::SigningIn || !s.Ready()) return;
    for (const auto& def : Agents)
        if (def.rt == s.agent && def.id == agentId && !sessionReady) {
            Diag(L"sign-in " + W(def.id) + L" over: the agent starts again");   // i18n-exempt: log detail
            session.reset(); sessionStarting = false; if (Usable()) StartSession();
        }
}
void EnsureAgentStatus() {
    static bool started = false; if (started) return; started = true;
    AgentStatus::Host h;
    h.dataRoot = Ann::DataRoot();
    h.run = [](std::function<void()> work, std::function<void()> done) { Ann::Run(std::move(work), std::move(done)); };
    h.log = [](const std::wstring& s) { ::Log(s); };   // its own lines (« AGENTS … »), never « CHAT »: the hub starts with the browser, the chat does nothing before it is used (chat_qa_run « rest »)
    h.environment = [] { return RtEnv(); };
    // Every change (an install from the tutorial, a sign-in from Réglages…) reaches the panel at once.
    AgentStatus::Subscribe([](const AgentStatus::Status& s) {
        const auto seen = lastAgentState.find(s.agent); const auto before = seen == lastAgentState.end() ? AgentStatus::State::Unknown : seen->second;
        lastAgentState[s.agent] = s.state;
        for (const auto& def : Agents) if (def.rt == s.agent) ApplyStatus(def.id, s);
        ChooseInstalledAgent(); SendState();
        AfterAgentChange(s, before);
        if (s.Ready()) for (const auto& def : Agents) if (def.rt == s.agent && def.id == agentId) ReleaseHeldQueue(L"the agent is ready again");   // i18n-exempt: log detail
        if (s.Ready() && before != AgentStatus::State::Ready) ChatSetupReady(s.agent);   // set up from the chat's block: the keys back to its input
        MaybeReadModels();   // #128 v2: an agent just ready (an install, a sign-in, a detection elsewhere) may have its models read
    });
    AgentStatus::Init(std::move(h));
}
// #128 v2 (chat-model-probe.h): the model list of an agent that never had a session here, read from the agent itself —
// installed and signed in, models unknown, no session of it starting or running; its adapter prepared first (downloaded as
// at a first use) when it is not here yet (Val's option A, ChatModelProbe::PrepareForModels); one at a time, in a thread
// of its own (never the UI thread, never the annotations' pool); the answer comes back through AcpWake. Once per launch
// when it works; a failure is tried again at the next detection (the next opening of the chat / start of the mode), at
// most ChatModelProbe::MaxTries times per launch. The menu meanwhile shows the built-in list (chat-known-models.h).
struct ModelRead { std::set<std::string> done; std::map<std::string, int> failures; std::string agent; bool prepare = false; } modelRead;   // UI thread only
// the read's answer, handed over by its thread (never freed: a read still running when the browser exits finds it)
struct ModelReadMail { std::mutex mu; std::shared_ptr<ChatModelProbe::Result> result; };
ModelReadMail& ModelMail() { static auto* m = new ModelReadMail; return *m; }
void SaveOptionsCache();   // chat-host-ui.h
// The calm gate (ChatModelProbe::Calm): every start event pushes the read CalmMs further; the timer comes back then.
ChatModelProbe::Calm modelReadCalm;
std::shared_ptr<std::atomic<bool>> modelReadCancel;   // the running read's (its thread holds it too)
void ModelReadBusy() {
    modelReadCalm.Busy(GetTickCount64());
    if (post) SetTimer(post, ModelReadTimer, ChatModelProbe::CalmMs, nullptr);   // re-armed: counted from the last start event
}
void StopModelReadForStart() {
    if (!modelRead.agent.empty() && modelReadCancel && !modelReadCancel->exchange(true)) Diag(L"models of " + W(modelRead.agent) + L": the read stops for the chat's own start (again once calm)");   // i18n-exempt: log detail
    ModelReadBusy();
}
void MaybeReadModels() {
    if (!modelRead.agent.empty() || !post) return;
    if (const auto now = GetTickCount64(); !modelReadCalm.Ready(now, sessionStarting || preparing, turn.active)) {   // a start, a turn: later
        SetTimer(post, ModelReadTimer, std::max(500u, modelReadCalm.Wait(now)), nullptr); return;
    }
    for (const auto& def : Agents) {
        const auto& a = agentInfo[def.id];
        ChatModelProbe::Facts f;
        const auto& st = AgentStatus::Get(def.rt);   // « Ton agent »: the agents' one status — signed in as its CLI says (not « unknown »)
        f.installed = a.cli; f.prepared = a.prepared; f.signedIn = st.Ready() && st.signedIn;
        f.modelsKnown = Acp::FindModelOption(a.options) != nullptr; f.readThisLaunch = modelRead.done.count(def.id) > 0;
        f.sessionOfThisAgent = (session || sessionStarting) && agentId == def.id;
        const auto action = ChatModelProbe::Decide(f);
        if (action == ChatModelProbe::Action::None) continue;
        modelRead.agent = def.id; modelRead.prepare = action == ChatModelProbe::Action::PrepareThenRead;
        const auto env = RtEnv(); const auto rt = def.rt;
        Acp::StartOptions o; o.resolve = AgentResolver(env, rt); o.clientName = "browser";
#ifdef BROWSER_VERSION_TEXT
        o.clientVersion = BROWSER_VERSION_TEXT;
#endif
        const HWND target = post; const bool prepare = modelRead.prepare;
        auto cancel = std::make_shared<std::atomic<bool>>(false); modelReadCancel = cancel;
        if (prepare) Diag(L"prepare " + W(def.id) + L" in the background, for its model list (first use: the private Node and its adapter are downloaded into <data>\\agents)");   // i18n-exempt: log detail
        Diag(L"reading the models of " + W(std::string(def.name)) + L" (installed, signed in, never started here): a session opened and closed in a temporary folder, no message");   // i18n-exempt: log detail
        std::thread([o, target, prepare, env, rt, cancel]() mutable {
            auto r = std::make_shared<ChatModelProbe::Result>();
            std::function<bool(std::string&)> ready;
            if (prepare) ready = [env, rt](std::string& log) {   // as PrepareAgent does it (same pins, same folder), without its progress strip
                const auto p = AgentRuntime::Prepare(env, rt);
                log = std::string(AgentRuntime::PrepareErrorName(p.error)) + (p.detail.empty() ? "" : " — " + p.detail);
                return p.Ok();
            };
            const std::wstring dir = ChatModelProbe::MakeFolder();
            if (dir.empty()) r->why = "no temporary folder";
            else { o.cwd = U8(dir); *r = ChatModelProbe::Read(std::move(o), 90000, ready, cancel.get()); if (!ChatModelProbe::RemoveFolder(dir)) r->why += r->why.empty() ? "temporary folder left" : ", temporary folder left"; }
            { auto& m = ModelMail(); std::lock_guard<std::mutex> g(m.mu); m.result = r; }
            PostMessageW(target, AcpWake, 0, 0);
        }).detach();
        return;
    }
}
void PumpModelRead() {
    std::shared_ptr<ChatModelProbe::Result> r;
    { auto& m = ModelMail(); std::lock_guard<std::mutex> g(m.mu); r = std::move(m.result); m.result.reset(); }
    if (!r || modelRead.agent.empty()) return;
    const std::string id = modelRead.agent; modelRead.agent.clear();
    auto& a = agentInfo[id];
    if (r->prepareTried) {   // logged as the panel's own preparation is (PrepareAgent)
        Diag(L"prepare " + W(id) + L": " + W(r->prepareLog) + L" (in the background, for its model list)");   // i18n-exempt: log detail
        if (r->prepared) {
            a.prepared = true; if (a.status == "ready") a.detail = TR(chat_agent_installed);
            if (const auto* def = AgentOf(id)) AgentStatus::Refresh(def->rt);   // « Ton agent »: the one status learns its runtime is here (else a later change would say « first use » again)
        }
    }
    const auto* mo = Acp::FindModelOption(r->options);
    if (r->ok && mo && !Acp::FindModelOption(a.options)) {   // a real session of it that started meanwhile says more: kept
        a.options = r->options; SaveOptionsCache();
        Diag(L"models of " + W(id) + L" read: " + std::to_wstring(mo->choices.size()) + L" (the agent stopped)");   // i18n-exempt: log detail
    } else Diag(L"models of " + W(id) + L" not read: " + (r->ok ? std::wstring(mo ? L"already known" : L"the agent gave no model list") : W(r->why)));   // i18n-exempt: log detail
    modelReadCancel.reset();
    if (r->cancelled) { Diag(L"models of " + W(id) + L": stopped for the chat's own start, read again once the chat is calm"); ModelReadBusy(); }   // i18n-exempt: log detail
    else {
        if (!r->ok) ++modelRead.failures[id];
        if (ChatModelProbe::Settled(r->ok, modelRead.failures[id])) modelRead.done.insert(id);
        else { Diag(L"models of " + W(id) + L": tried again once the chat is calm (" + std::to_wstring(modelRead.failures[id]) + L" / " + std::to_wstring(ChatModelProbe::MaxTries) + L")"); ModelReadBusy(); }   // i18n-exempt: log detail; never at once, never in a loop
    }
    SendState();   // the agent's own list for the next opening (an open model menu keeps its list until it closes: panel.js holdModelLists)
    MaybeReadModels();
}
void DetectAgents(std::function<void()> then = nullptr) {
    EnsureAgentStatus();
    AgentStatus::Refresh([then] {
        ApplyAllStatuses();
        for (const auto& def : Agents) { const auto& s = AgentStatus::Get(def.rt); Diag(std::wstring(L"agent ") + W(def.id) + L": " + W(AgentStatus::StateName(s.state)) + (s.version.empty() ? L"" : L" " + W(s.version)) + L", runtime " + (s.runtimeReady ? L"ready" : L"absent")); }
        ChooseInstalledAgent(); SendState(); if (then) then();
        MaybeReadModels();   // #128 v2: after `then` (a session it starts is not read)
    });
}
void StartSession();
// Downloads the private Node and the adapter (pinned fingerprints), with the progress in the panel, then starts.
std::shared_ptr<std::atomic<bool>> prepareCancel;
// QC chat 3: the strip's words for a failed download — the step and its cause, the strip's « Réessayer » is the next step
std::wstring PrepareFailedText(AgentRuntime::PrepareError e) {
    using PW = ChatAgentStatus::PrepareWhy; const PW why = ChatAgentStatus::WhyPrepareFailed(e);
    return TRF(chat_agent_prepare_failed, why == PW::Network ? TR(chat_agent_why_network) : why == PW::Disk ? TR(chat_agent_why_disk) : why == PW::Damaged ? TR(chat_agent_why_damaged) : TR(chat_agent_why_misc));
}
void PrepareAgent(const std::string& id, std::function<void(bool)> then) {
    const auto* def = AgentOf(id); if (!def || preparing) { if (then) then(false); return; }
    // « Ton agent » (Val's decision via Fix, 24/11): without a usable CLI — missing, too old, Claude Desktop only, a failed
    // install — the chat's runtime download is useless (about 60 MB). The CLI is looked for again (it may just have been
    // installed); still none → the « Ton agent » screen, which installs only on its strong button's click. Nothing downloaded.
    if (const auto& st = AgentStatus::Get(def->rt); st.state != AgentStatus::State::Unknown && !st.Installed()) {
        Diag(L"prepare " + W(id) + L": no usable CLI (" + W(AgentStatus::StateName(st.state)) + L") — looked for again, nothing downloaded");   // i18n-exempt: log detail
        const auto rt = def->rt;
        DetectAgents([id, then, rt] {
            if (AgentStatus::Get(rt).Installed()) { PrepareAgent(id, then); return; }
            Diag(L"prepare " + W(id) + L": still no usable CLI — the « Ton agent » screen");   // i18n-exempt: log detail
            OpenTonAgent(TonAgentFrom::Chat);
            if (then) then(false);
        });
        return;
    }
    preparing = true; prepareCancel = std::make_shared<std::atomic<bool>>(false);
    // no bar until something really moves: « Préparation de Claude… » alone (never an empty grey bar)
    SetAgentStatus(id, "preparing", TRF(chat_agent_prepare_start, AgentShort(id)), -1);
    struct Shared { std::atomic<int> permille{0}, stage{0}; AgentRuntime::PrepareResult result; };
    auto shared = std::make_shared<Shared>(); const auto rt = def->rt; auto cancel = prepareCancel; const HWND target = post;
    Ann::Run([shared, rt, cancel, target] {
            const auto env = RtEnv();
            std::lock_guard<std::mutex> once(ChatModelProbe::PrepareLock());   // #128 v2: a background preparation of the model read waits or goes first
            shared->result = AgentRuntime::Prepare(env, rt, [&](const AgentRuntime::Progress& p) {
                // each stage its own label and its own progress (PrepareProgress): Node's download (bytes), then its
                // unpacking (no measure: no bar), then the adapter's packages (count, and the bytes of the current one)
                using St = AgentRuntime::Progress::Stage;
                double f = -1; int stage = 0;
                if (p.stage == St::Node) {
                    if (p.total && p.received >= p.total) stage = 2;   // downloaded: unpacked and checked now
                    else { stage = 1; if (p.total) f = double(p.received) / double(p.total); }
                } else if (p.stage == St::Adapter) {
                    stage = 3;
                    if (p.itemCount) f = (double(p.item) + (p.total ? std::min(1.0, double(p.received) / double(p.total)) : 0.0)) / double(p.itemCount);
                } else if (p.stage == St::Done) stage = 4;
                shared->stage = stage; shared->permille = f < 0 ? -1 : int(std::min(1.0, f) * 1000);
                if (target) PostMessageW(target, WM_APP + 22, 0, 0);
            }, cancel.get());
        },
        [shared, id, then] {
            preparing = false;
            const bool ok = shared->result.Ok();
            Diag(L"prepare " + W(id) + L": " + W(AgentRuntime::PrepareErrorName(shared->result.error)) + (shared->result.detail.empty() ? L"" : L" — " + W(shared->result.detail)));
            auto& a = agentInfo[id]; a.progress = -1;
            if (ok || shared->result.error == AgentRuntime::PrepareError::Cancelled) {
                // « Ton agent » (the « Installé » bug): this download is only the chat's own runtime (private Node + adapter);
                // whether the agent is installed is the agents' one status — never « Installé » while claude.exe / codex.exe is
                // missing. A new detection follows (it also learns that the runtime is in place).
                if (const auto* def = AgentOf(id)) { AgentStatus::Status s = AgentStatus::Get(def->rt); s.runtimeReady = ok; ApplyStatus(id, s); AgentStatus::Refresh(def->rt); }
                a.prepared = ok;
            }
            else { a.status = "error"; a.prepareError = shared->result.error; a.detail = PrepareFailedText(shared->result.error);   // QC chat 3: « Préparation échouée : <cause> », never « Indisponible »
                if (!turn.active) { Acp::Error e; e.code = Acp::ErrorCode::NeedsPrepare; SendError(ProblemFor(e, id), std::string(AgentRuntime::PrepareErrorName(shared->result.error)) + " " + shared->result.detail); } }   // a waiting turn says it itself
            SendState(); if (then) then(ok);
        });
    preparePermille = [shared] { return shared->permille.load(); }; prepareStage = [shared] { return shared->stage.load(); };
}
void PrepareProgress() {
    if (!preparing || !preparePermille) return;
    const int p = preparePermille(), stage = prepareStage ? prepareStage() : 0; auto& a = agentInfo[agentId]; const std::wstring who = AgentShort(agentId);
    // a bar only from 1 %: below, the label alone (an empty bar says nothing)
    const double bar = p >= 10 ? p / 1000.0 : -1; const std::wstring pct = std::to_wstring(std::max(0, p) / 10);
    a.status = "preparing"; a.progress = -1;
    switch (stage) {
    case 1: a.detail = bar < 0 ? TR(chat_agent_node_connect) : TRF(chat_agent_node_download, pct); a.progress = bar; break;
    case 2: a.detail = TR(chat_agent_node_install); break;
    case 3: a.detail = bar < 0 ? TRF(chat_agent_adapter_start, who) : TRF(chat_agent_adapter_install, who, pct); a.progress = bar; break;
    case 4: a.detail = TRF(chat_agent_launching, who); break;
    default: a.detail = TRF(chat_agent_prepare_start, who); break;
    }
    SendState();
}

// ---------------------------------------------------------------- session (one agent process per conversation)
void DisposeSession(const wchar_t* why) {
    defaultsApplied = false;   // R28: the next session shows the browser's choices until they are applied
    choicesOwed = 0;           // M: owed to the session that leaves — the next one gets the choices at its start
    askedModel = askedEffort = askedMode = ChatOptions::Asked{};   // R46
    modeAwaited.clear(); modeRefused = false;   // SEC-13: the next session's mode is asked again at its start
    if (!session) return;
    session->Dispose(); disposed.push_back(std::move(session)); session.reset();   // kept until its threads have ended (Shutdown waits)
    sessionReady = sessionStarting = false; afterReady = nullptr;
    if (post) KillTimer(post, AgentIdleTimer);
    // Unambiguous (test réel): a stop for another element / a new conversation only ever happens with no turn running —
    // a working agent keeps working (the other conversation is shown aside, its message waits in the queue).
    Diag(std::wstring(L"agent stopped (") + why + (turn.active ? L"; a turn was running: stopped with it)" : L"; no turn was running: the agent was idle)"));
    disposed.erase(std::remove_if(disposed.begin(), disposed.end(), [](const std::unique_ptr<Acp::Session>& s) { return s->WaitStopped(0); }), disposed.end());
}
// One entry of the panel's mode list -> the agent: a session mode, the option that carries the modes, or the plan option.
void SetAgentMode(const std::string& id) {
    if (!session || !sessionReady) { pendingMode = id; return; }
    const auto mv = ModesOf(agentId, agentInfo[agentId]);
    askedMode = ChatOptions::Asked{id, Ann::NowMs()};   // R46: shown until the agent confirms it
    Diag(L"mode asked: « " + W(id) + L" »");
    modeAwaited = id; modeRefused = false;   // SEC-13: no prompt until the session confirms it
    if (id == PlanOptionId) { session->SetConfigOption(mv.map.planOption, mv.map.planOn); return; }
    if (mv.current == PlanOptionId) session->SetConfigOption(mv.map.planOption, mv.map.planOff);   // leaving « Planifier » held by an option
    if (mv.viaOption) session->SetConfigOption(mv.optionId, id); else session->SetMode(id);
}
// D6: the turn's `turn.start` item gets the model and the effort the session runs with, when they were not known at its
// start (a new conversation's session starts with its first turn). Never replaces a kept value.
void FillTurnHeader() {
    if (turn.startItem >= convo.data.items.size()) return;
    auto& item = convo.data.items[turn.startItem]; const auto* ty = item.Get("type"); if (!ty || !ty->IsString() || ty->string != "turn.start") return;
    const auto& info = agentInfo[agentId];
    auto field = [&](const char* k) { const auto* v = item.Get(k); return v && v->IsString() ? v->string : std::string(); };
    std::string model = field("model"), effort = field("effort");
    const bool m = ChatOptions::CorrectTurnLabel(model, LabelOf(Acp::FindModelOption(info.options), agentId)), e = ChatOptions::CorrectTurnLabel(effort, LabelOf(Acp::FindEffortOption(info.options)));
    if (m) item.Set("model", Str(model));
    if (e) item.Set("effort", Str(effort));
    if (m || e) {
        Diag(L"turn " + W(turn.id) + L" header kept: " + W(model) + (effort.empty() ? L"" : L" · " + W(effort)));
        Send("turn.start", item);   // the same turnId again: the page updates the header it already shows (contract B §20.12)
    }
}
// What ApplyDefaults will set (R28 shows it before): the effort chosen last for this site (or just now), else Medium.
std::string WantedEffort(const Acp::ConfigOption* e) {
    if (!e) return "";
    std::string remembered = pendingEffort; if (remembered.empty()) if (auto it = projects.sites.find(site.origin); it != projects.sites.end()) remembered = it->second.effort;
    const std::string want = ChatOptions::EffortToApply(e->choices, e->currentValue, remembered);
    return want;
}
// E2 / M9: what the user chose last for this site ("" = nothing)
std::string RememberedChoice(std::string ChatStore::Project::* field) {
    if (site.origin.empty()) return "";
    const auto it = projects.sites.find(site.origin); return it == projects.sites.end() ? std::string() : it->second.*field;
}
// M: what a new session of this site gets (the choice just made, else the site's): the model when the agent still offers it
// ("" = the agent's own), the effort when offered (else Medium).
std::string NewSessionModel(const Acp::ConfigOption* m) { return m ? ChatOptions::ModelForNewSession(m->choices, ChatOptions::ChoiceForNewSession(pendingModel, RememberedChoice(&ChatStore::Project::model))) : std::string(); }
std::string NewSessionEffort(const Acp::ConfigOption* e) { return e ? ChatOptions::EffortForNewSession(e->choices, ChatOptions::ChoiceForNewSession(pendingEffort, RememberedChoice(&ChatStore::Project::effort))) : std::string(); }
// M: a mode, a model or an effort the user chose is the site's from then on — also when it was chosen before the site had
// its folder (kept in `pending…` until a session starts: ApplyDefaults) or through another provider's model (SwitchAgent).
void RememberSetting(std::string ChatStore::Project::* field, const std::string& id) {
    void RememberChoices();
    if (id.empty() || site.origin.empty() || (folder.empty() && !projects.sites.count(site.origin))) return;   // no entry without a folder: `pending…` keeps the choice
    if (projects.sites[site.origin].*field == id) return;
    projects.sites[site.origin].*field = id; RememberChoices();
}
// Réglages › Annotations « Pour un nouveau site »: the agent's mode on the line a new site starts in ("" = none chosen there,
// or this agent has no such line).
std::string NewSiteMode(const ModeView& mv) {
    if (pendingModeKind.empty()) return "";
    std::vector<std::pair<std::string, std::string>> keys; for (const auto& m : mv.list) keys.push_back({m.kind, m.id});
    return ChatOptions::ModeOnLine(keys, pendingModeKind);
}
// …and the mode: the one chosen for this site, else the one Réglages gives a new site, else the agent's « ask » mode.
std::string WantedMode(const ModeView& mv) {
    auto has = [&](const std::string& id) { for (const auto& m : mv.list) if (m.id == id) return true; return false; };
    if (const std::string c = ChatOptions::ChoiceForNewSession(pendingMode, RememberedChoice(&ChatStore::Project::mode)); !c.empty() && has(c)) return c;   // M9
    if (const std::string k = NewSiteMode(mv); !k.empty()) return k;
    for (const auto& id : mv.map.ask) if (has(id)) return id;
    for (const auto& m : mv.list) if (m.kind == "ask") return m.id;
    return "";
}
void ApplyDefaults() {   // the site's remembered choices, else « Demander » (decision 4): never a hard-coded id, the agent's own lists
    if (!session || !sessionReady) return;
    auto& info = agentInfo[agentId];
    RememberSetting(&ChatStore::Project::model, pendingModel); RememberSetting(&ChatStore::Project::effort, pendingEffort); RememberSetting(&ChatStore::Project::mode, pendingMode);   // M: chosen before the session — the site's from now on (every next element)
    auto choose = [&](const Acp::ConfigOption* o, std::string& wanted) {
        if (!o || wanted.empty()) { wanted.clear(); return; }
        if (wanted != o->currentValue) for (const auto& c : o->choices) if (c.value == wanted) { session->SetConfigOption(o->id, wanted); askedModel = ChatOptions::Asked{wanted, Ann::NowMs()}; break; }
        wanted.clear();
    };
    pendingModel = ChatOptions::ChoiceForNewSession(pendingModel, RememberedChoice(&ChatStore::Project::model));   // E2: every session, not the first one only
    choose(Acp::FindModelOption(info.options), pendingModel);
    if (const auto* e = Acp::FindEffortOption(info.options)) {   // V1.2: never the agent's « Default »; the effort chosen last for this site, else Medium
        std::string remembered = pendingEffort; if (remembered.empty()) if (auto it = projects.sites.find(site.origin); it != projects.sites.end()) remembered = it->second.effort;
        const std::string want = ChatOptions::EffortToApply(e->choices, e->currentValue, remembered);
        if (!want.empty()) { session->SetConfigOption(e->id, want); askedEffort = ChatOptions::Asked{want, Ann::NowMs()}; Diag(L"effort set to « " + W(want) + L" » (the session started with « " + W(e->currentValue) + L" »)"); }
        else Diag(L"effort « " + W(e->currentValue) + L" » kept");
    }
    pendingEffort.clear();
    // The session starts in the mode the user's own agent configuration picks (seen: Claude « auto », Codex « agent »).
    // Ours is « Demander » unless this site remembers another choice: set here, right after Started, before any prompt.
    const auto mv = ModesOf(agentId, info); std::string want = ChatOptions::ChoiceForNewSession(pendingMode, RememberedChoice(&ChatStore::Project::mode)); pendingMode.clear();   // M9
    auto has = [&](const std::string& id) { for (const auto& m : mv.list) if (m.id == id) return true; return false; };
    if (want.empty() || !has(want)) {
        want.clear();
        if (const std::string k = NewSiteMode(mv); !k.empty()) { want = k; RememberSetting(&ChatStore::Project::mode, k); }   // Réglages' start for a new site: the site's own from now on
        for (const auto& id : mv.map.ask) if (want.empty() && has(id)) want = id;                       // the agent's own « ask » mode, as mapped
        for (const auto& m : mv.list) if (want.empty() && m.kind == "ask") want = m.id;                // an agent the map does not know
    }
    if (!want.empty() && want != mv.current) { SetAgentMode(want); Diag(L"mode set to « " + W(want) + L" » (the session started in « " + W(mv.current) + L" »)"); }
    else Diag(L"mode « " + W(mv.current) + L" » kept");
    defaultsApplied = true;   // R28: from now on the composer shows the session's own values (the same, once applied)
    choicesOwed = 0;
}
// M (coordinator): « Lancer le plan » accepted the agent's plan (its own gate) — the mode the agent goes to then is the user's
// choice from now on (the site's): the next element does not start in « Planifier » again. Only a mode the chat offers.
void KeepModeAfterPlan() {
    if (!turn.planLaunched) return;
    const auto mv = ModesOf(agentId, agentInfo[agentId]);
    const std::string kept = ChatOptions::ModeAfterPlan(true, mv.current, KindOfMode(mv, mv.current)); if (kept.empty()) return;   // still in Plan
    turn.planLaunched = false;
    if (std::none_of(mv.list.begin(), mv.list.end(), [&](const ModeEntry& m) { return m.id == kept; })) return;   // a mode never offered is never kept
    RememberSetting(&ChatStore::Project::mode, kept); Diag(L"plan launched: the mode that follows, « " + W(kept) + L" », is kept as the user's choice");   // i18n-exempt: log detail
}
// M / E3: a choice made in a conversation shown aside never touched the turn that ran; that turn has ended — its session,
// if it stays, gets the choices now (what the composer has shown since), before any next message.
void GiveOwedChoices() {
    const int owed = choicesOwed; choicesOwed = 0;
    if (!owed || !session || !sessionReady) return;
    auto& info = agentInfo[agentId];
    if (owed & OwedModel) if (const auto* o = Acp::FindModelOption(info.options)) {
        const std::string want = NewSessionModel(o); if (!want.empty()) pendingModel.clear();   // "": not a model of this agent (another provider's, chosen aside) — kept as it was
        if (!want.empty() && want != o->currentValue) { session->SetConfigOption(o->id, want); askedModel = ChatOptions::Asked{want, Ann::NowMs()}; Diag(L"model set to « " + W(want) + L" » (chosen while this session's turn ran)"); } }   // i18n-exempt: log detail
    if (owed & OwedEffort) if (const auto* e = Acp::FindEffortOption(info.options)) {
        const std::string want = NewSessionEffort(e); pendingEffort.clear();
        if (!want.empty() && want != e->currentValue) { session->SetConfigOption(e->id, want); askedEffort = ChatOptions::Asked{want, Ann::NowMs()}; Diag(L"effort set to « " + W(want) + L" » (chosen while this session's turn ran)"); } }   // i18n-exempt: log detail
    if (owed & OwedMode) {
        const auto mv = ModesOf(agentId, info); const std::string want = WantedMode(mv); pendingMode.clear();
        if (!want.empty() && want != mv.current) { SetAgentMode(want); Diag(L"mode set to « " + W(want) + L" » (chosen while this session's turn ran)"); } }   // i18n-exempt: log detail
}
void OnStarted(const Acp::StartResult& r) {
    sessionStarting = false; auto& info = agentInfo[agentId]; started = r;
    ModelReadBusy();   // the chat just started: a model read waits until it is calm
    Diag(std::wstring(L"session start: ") + (r.state == Acp::StartState::Ready ? (r.resumed ? L"ready (resumed)" : L"ready (new)") : W(Acp::ErrorCodeName(r.error.code))) + (r.error.detail.empty() ? L"" : L" — " + W(ClipUtf8(r.error.detail, 300))));
    switch (r.state) {
    case Acp::StartState::Ready: {
        sessionReady = true; info.status = "ready"; info.detail = TR(chat_agent_installed); info.progress = -1; info.auth.clear(); info.cli = info.prepared = true; info.signedIn = true;
        info.options = r.configOptions; info.modes = r.modes; info.caps = r.capabilities; info.commands = r.commands;
        if (const auto* mo = Acp::FindModelOption(info.options); mo && !agentFirstModel.count(agentId)) agentFirstModel[agentId] = mo->currentValue;
        { void SaveOptionsCache(); SaveOptionsCache(); }   // R13: shown from the next launch's first opening
        if (!r.resumed || convo.data.head.promptVersion != ChatPrompt::Version) convo.preambleSent = false;
        convo.data.head.sessionId = r.sessionId; convo.data.head.agentId = agentId;
        ClearStrip("auth"); ApplyDefaults(); SendState(); SendCommands();
        if (stats.sessionAt == 0) stats.sessionAt = Ann::NowMs();
        ArmAgentIdle();
        if (auto go = std::move(afterReady)) { afterReady = nullptr; go(); }
        return; }
    case Acp::StartState::NeedsPrepare:
        session.reset();
        PrepareAgent(agentId, [](bool ok) { if (ok) StartSession(); else if (turn.active) { Acp::Error e; e.code = Acp::ErrorCode::NeedsPrepare; turn.failure = e; afterReady = nullptr; FinishTurn(turn.cancelled ? "cancelled" : "error"); } });
        return;
    case Acp::StartState::AuthRequired:
        info.status = "notConnected"; info.detail = TR(chat_agent_not_connected); info.auth = r.authMethods;
        Strip("auth", "danger", TRF(chat_strip_disconnected, W(Agent().name)), "connect", TR(chat_action_connect));
        break;
    case Acp::StartState::NotInstalled: info.status = "notInstalled"; info.detail = TR(chat_agent_not_installed); break;
    default: info.status = "error"; info.detail = r.error.code == Acp::ErrorCode::CliTooOld ? TR(chat_agent_too_old) : TRF(chat_agent_unavailable, W(Agent().name)); break;   // QC chat 3: « X n'a pas pu démarrer », never « Indisponible »
    }
    // not ready: no process is left. The object is kept after AuthRequired only (Session::Authenticate starts from it).
    if (session && r.state != Acp::StartState::AuthRequired) { session->Dispose(); disposed.push_back(std::move(session)); session.reset(); }
    afterReady = nullptr; SendState();
    if (turn.active) { turn.failure = r.error; FinishTurn("error"); }
    else if (r.state != Acp::StartState::AuthRequired) SendError(ProblemFor(r.error, agentId), r.error.detail);
}
void StartSession() {
    if (session && !sessionReady && !sessionStarting) { session->Dispose(); disposed.push_back(std::move(session)); session.reset(); }   // an object left by AuthRequired
    if (session || sessionStarting || !Usable()) return;
    StopModelReadForStart();   // « Ton agent » × #128 v2: never a model read's session next to the chat's own start
    const auto* def = AgentOf(agentId); if (!def) return;
    session = std::make_unique<Acp::Session>();
    const HWND target = post; session->SetWake([target] { if (target) PostMessageW(target, AcpWake, 0, 0); });
    Acp::StartOptions o; o.resolve = AgentResolver(RtEnv(), def->rt); o.cwd = U8(folder);
    o.instructions = ChatPrompt::Instructions();   // lot 5 (Codex in « Demander »): an edit that needs the user's approval is asked for, never refused — sent only to an agent that takes instructions
    o.resumeSessionId = convo.data.head.agentId == agentId ? convo.data.head.sessionId : std::string();
    o.clientName = "browser";
#ifdef BROWSER_VERSION_TEXT
    o.clientVersion = BROWSER_VERSION_TEXT;
#endif
    // our MCP bridge over the annotation store, restricted to this site: the agent can list / claim / resolve annotations.
    // Never for a local FILE (lot R): the store has no site for it, the bridge would not be restricted (« --site » with
    // no origin = every site).
    if (!site.file) {
        const auto target2 = Ann::ConnectTarget();
        if (GetFileAttributesW(target2.bridgeExe.c_str()) != INVALID_FILE_ATTRIBUTES) {
            Acp::McpServer m; m.name = Ann::ServerName(); m.command = U8(target2.bridgeExe); m.args = {"--store", U8(target2.storeRoot), "--site", site.origin}; o.mcpServers.push_back(std::move(m));
        }
    }
    sessionStarting = true; sessionReady = false;
    if (!session->Start(std::move(o))) { sessionStarting = false; session.reset(); Diag(L"session start refused"); return; }
    SetAgentStatus(agentId, "starting", TR(chat_agent_starting));
    Diag(L"session starting: " + W(agentId) + L" in " + folder);
}
void EnsureSession(std::function<void()> ready) {
    if (sessionReady && session) { ready(); return; }
    afterReady = std::move(ready);
    if (!sessionStarting && !preparing) StartSession();   // M13: an object left by « sign-in needed » counts as none (StartSession disposes it)
    if (!session && !sessionStarting && !preparing && turn.active) {   // M13: nothing could start — the turn ends in error instead of waiting forever
        afterReady = nullptr; Acp::Error e; e.code = Acp::ErrorCode::NotReady; turn.failure = e; Diag(L"no session could start: the turn ends in error"); FinishTurn("error");   // i18n-exempt: log detail
    }
}
void ArmAgentIdle() { if (post && !turn.active) SetTimer(post, AgentIdleTimer, Open() || BubbleOpen() || (CommentLayout() && Ann::s.active) ? AgentIdleMs() : PanelIdleMs(), nullptr); }

// ---------------------------------------------------------------- diffs
SJ::Value DiffJson(const std::string& path, const CS::FileDiff& d) {
    SJ::Value o = SJ::Value::Obj(); o.Set("path", Str(path)); o.Set("added", SJ::Value::Int(d.additions)); o.Set("removed", SJ::Value::Int(d.deletions));
    SJ::Value lines = SJ::Value::Arr(); std::size_t n = 0; bool truncated = d.truncated; std::size_t at = 0; const std::string& u = d.unified;
    while (at < u.size()) {
        std::size_t end = u.find('\n', at); if (end == std::string::npos) end = u.size();
        const std::string line = u.substr(at, end - at); at = end + 1;
        if (line.rfind("--- ", 0) == 0 || line.rfind("+++ ", 0) == 0 || line.rfind("\\ ", 0) == 0) continue;
        if (n >= 400) { truncated = true; break; }
        SJ::Value l = SJ::Value::Obj(); const char op = line.empty() ? ' ' : line[0];
        l.Set("op", Str(std::string(1, op == '+' || op == '-' || op == '@' ? op : ' '))); l.Set("text", Str(ClipUtf8(op == '@' ? line : (line.empty() ? line : line.substr(1)), 2000)));
        lines.Push(std::move(l)); ++n;
    }
    o.Set("lines", std::move(lines)); if (truncated) o.Set("truncated", SJ::Value::Bool(true));
    return o;
}
std::string RelPath(const std::string& path) {   // a path of the agent, shown relative to the project folder
    std::string p = path; for (auto& c : p) if (c == '\\') c = '/';
    std::string root = U8(folder); for (auto& c : root) if (c == '\\') c = '/';
    if (!root.empty() && p.size() > root.size() + 1 && ChatPrompt::detail::StartsWithFolded(p, root + "/")) return p.substr(root.size() + 1);
    return p;
}
std::string FileName(const std::string& path) { const auto s = path.find_last_of("/\\"); return s == std::string::npos ? path : path.substr(s + 1); }
SJ::Value AgentDiff(const Acp::Diff& d) {
    const auto fd = CS::DiffContents(d.path, d.hasOldText ? &d.oldText : nullptr, &d.newText, true, 96 * 1024);
    SJ::Value o = DiffJson(RelPath(d.path), fd); if (d.truncated) o.Set("truncated", SJ::Value::Bool(true)); return o;
}

// ---------------------------------------------------------------- agent events -> panel
void CloseThought() {
    if (turn.thoughtId.empty()) return;
    const int ms = int(Ann::NowMs() - turn.thoughtStart);
    SJ::Value m = SJ::Value::Obj(); m.Set("turnId", Str(turn.id)); m.Set("id", Str(turn.thoughtId)); m.Set("text", Str(std::string())); m.Set("done", SJ::Value::Bool(true)); m.Set("durationMs", SJ::Value::Int(ms));
    Send("thought", std::move(m));
    if (auto it = turn.itemOf.find(turn.thoughtId); it != turn.itemOf.end()) { auto& item = convo.data.items[it->second]; item.Set("done", SJ::Value::Bool(true)); item.Set("durationMs", SJ::Value::Int(ms)); }
    turn.thoughtId.clear();
}
// PERF-20: appended in place (one copy of the chunk, not of the whole message), and capped: what is kept with the
// conversation stops growing at MaxKeptText (the panel still gets every chunk as it comes).
constexpr std::size_t MaxKeptText = 1u << 20;
void AppendText(const std::string& id, const std::string& more) {
    auto it = turn.itemOf.find(id); if (it == turn.itemOf.end()) return;
    auto& item = convo.data.items[it->second];
    SJ::Value* t = nullptr; for (auto& f : item.members) if (f.first == "text") t = &f.second;
    if (!t || !t->IsString()) t = &item.Set("text", Str(std::string()));
    if (t->string.size() >= MaxKeptText) return;
    t->string += more;
    if (t->string.size() > MaxKeptText) t->string = ClipUtf8(t->string, MaxKeptText);
}
// A step the agent names by a fixed English title we know is said in the browser's language, with the same sentence in
// the thread and on the card (Designer, 25 Nov 2026) — codex-acp's « Additional sandbox permissions »: « Codex demande plus
// d'accès à cet ordinateur ». Empty for every other title: what the agent sends stays as it is.
std::wstring KnownStepTitle(const std::string& title) {
    return ChatTools::SameTitle(title, "Additional sandbox permissions") ? TRF(chat_perm_sandbox, AgentShort(agentId)) : std::wstring();
}
// Chat compact B (contract B 1.11): what a step's tool was given, read from its raw input as the agent sent it — the
// command line, the text and the folder searched, the page fetched. Only these four, bounded; absent when the agent gave
// none of them (nothing is guessed: a count of results, a page's title are not in the input).
SJ::Value ArgsJson(const Acp::ToolCall& t) {
    SJ::Value v; if (t.rawInput.empty() || !SJ::Parse(t.rawInput, v) || !v.IsObject()) return SJ::Value();
    SJ::Value out = SJ::Value::Obj();
    const auto text = [&](std::initializer_list<const char*> keys) -> std::string {
        for (const char* k : keys) if (const auto* f = v.Get(k)) {
            if (f->IsString() && !f->string.empty()) return ClipUtf8(f->string, 1000);
            if (f->IsArray() && !f->items.empty()) {   // Codex: the command as an argument list
                std::string all; for (const auto& a : f->items) if (a.IsString()) { if (!all.empty()) all += ' '; all += a.string; }
                if (!all.empty()) return ClipUtf8(all, 1000);
            }
        }
        return std::string();
    };
    if (const std::string c = text({"command", "cmd"}); !c.empty()) out.Set("command", Str(c));   // i18n-exempt: tool argument names
    if (const std::string q = text({"pattern", "query"}); !q.empty()) out.Set("pattern", Str(q));   // i18n-exempt: tool argument names
    if (const std::string d = text({"path"}); !d.empty() && t.kind == "search") out.Set("path", Str(RelPath(d)));   // i18n-exempt: tool argument name
    if (const std::string u = text({"url"}); !u.empty() && (u.rfind("http://", 0) == 0 || u.rfind("https://", 0) == 0)) out.Set("url", Str(u));   // i18n-exempt: tool argument name
    return out.members.empty() ? SJ::Value() : out;
}
// This PC's user name (never shown in a reason): USERNAME, else the last folder of USERPROFILE; "" when unknown.
std::string ThisUserName() {
    static const std::string name = [] {
        wchar_t b[256] = {};
        if (GetEnvironmentVariableW(L"USERNAME", b, 256) && b[0]) return U8(b);
        if (GetEnvironmentVariableW(L"USERPROFILE", b, 256) && b[0]) { std::wstring p = b; const auto at = p.find_last_of(L"\\/"); return U8(at == std::wstring::npos ? p : p.substr(at + 1)); }
        return std::string();
    }();
    return name;
}
SJ::Value ToolJson(const Acp::ToolCall& t, bool update) {
    SJ::Value m = SJ::Value::Obj(); m.Set("id", Str(t.id));
    const std::wstring known = KnownStepTitle(t.title);   // the sentence is the whole step: its kind's own wording (« A lancé … ») must not replace it
    if (!update || t.hasTitle) m.Set("title", known.empty() ? Str(ClipUtf8(t.title.empty() ? t.kind : t.title, 400)) : Str(known));
    if (!update) m.Set("kind", Str(!known.empty() || t.kind.empty() || t.kind == "switch_mode" ? std::string("other") : t.kind));
    if (!update || t.hasStatus) m.Set("status", Str(t.status.empty() ? std::string("pending") : t.status));
    if (t.hasLocations || (!update && !t.locations.empty())) { SJ::Value ls = SJ::Value::Arr(); for (const auto& l : t.locations) { if (ls.items.size() >= 20) break; SJ::Value o = SJ::Value::Obj(); o.Set("path", Str(RelPath(l.path))); if (l.line >= 0) o.Set("line", SJ::Value::Int(l.line)); ls.Push(std::move(o)); } m.Set("locations", std::move(ls)); }
    if (SJ::Value a = ArgsJson(t); a.IsObject()) m.Set("args", std::move(a));
    // compact B, a failed step: the agent's words about it, only once cleaned (src/chat-reason.h); none when in doubt — the panel
    // then shows « Échec · raison inconnue ». The raw text is never sent nor kept.
    if (t.status == "failed" && (!update || t.hasStatus || t.hasContent) && !t.text.empty()) {
        if (const std::string why = ChatReason::Clean(t.text, ThisUserName()); !why.empty()) m.Set("reason", Str(why));
        // its kind, recognised even when the text itself is refused (a path in it): then the kind alone, never the text
        if (const ChatReason::Known k = ChatReason::KindOf(t.text); k.kind != ChatReason::Kind::None) {
            m.Set("reasonKind", Str(std::string(ChatReason::KindName(k.kind))));
            if (k.kind == ChatReason::Kind::Exit) m.Set("reasonCode", SJ::Value::Int(k.code));
        }
    }
    if (!t.diffs.empty()) {   // SEC-14: kept with the conversation: a file that may hold secrets (.env, *.pem, .npmrc…) keeps its name and counts, never its lines
        SJ::Value d = AgentDiff(t.diffs.front());
        if (CS::MayHoldSecrets(FileName(t.diffs.front().path))) d.Set("lines", SJ::Value::Arr());
        m.Set("diff", std::move(d));
    }
    return m;
}
// ---- tools in words (better-writing: verb first, one whole sentence per case, the product's own nouns)
// « … » of a step or a card: the annotation's note, short. Empty when this session never saw it.
std::wstring NoteOf(const std::string& annotation) {
    if (annotation.empty()) return L"";
    for (const auto& e : turn.elements) if (e.annId == annotation) return W(ChatPrompt::OneLine(turn.text, 40));
    if (auto it = annotationNotes.find(annotation); it != annotationNotes.end()) return W(ChatPrompt::OneLine(it->second, 40));
    return L"";
}
// What one of our annotation tools does (asked: the infinitive of the card and of a running step) or did (the step once done).
std::wstring OurToolTitle(ChatTools::Ours tool, const std::string& annotation, bool done, int count = -1) {
    const std::wstring note = NoteOf(annotation); const bool named = !note.empty();
    switch (tool) {
    case ChatTools::Ours::List: return !done ? std::wstring(TR(chat_tool_list)) : count < 0 ? std::wstring(TR(chat_tool_list_done)) : count == 0 ? std::wstring(TR(chat_tool_list_done_none)) : TRP(chat_tool_list_done, count);
    case ChatTools::Ours::Get: return done ? (named ? TRF(chat_tool_get_done, note) : std::wstring(TR(chat_tool_get_done_any))) : (named ? TRF(chat_tool_get, note) : std::wstring(TR(chat_tool_get_any)));
    case ChatTools::Ours::Claim: return done ? (named ? TRF(chat_tool_claim_done, note) : std::wstring(TR(chat_tool_claim_done_any))) : (named ? TRF(chat_tool_claim, note) : std::wstring(TR(chat_tool_claim_any)));
    case ChatTools::Ours::Resolve: return done ? (named ? TRF(chat_tool_resolve_done, note) : std::wstring(TR(chat_tool_resolve_done_any))) : (named ? TRF(chat_tool_resolve, note) : std::wstring(TR(chat_tool_resolve_any)));
    case ChatTools::Ours::Release: return done ? (named ? TRF(chat_tool_release_done, note) : std::wstring(TR(chat_tool_release_done_any))) : (named ? TRF(chat_tool_release, note) : std::wstring(TR(chat_tool_release_any)));
    default: return L"";
    }
}
// How a finished step of ours is said inside the folded summary of a group of steps (contract B 1.3, « summary »):
// the verb in the past without its subject, then what it was done to. The panel merges equal verbs (« a lu 3
// annotations ») and lists the rest; a group of one step shows the step's own title (OurToolTitle) as it is.
SJ::Value OurToolSummary(ChatTools::Ours tool, const std::string& annotation, int count) {
    SJ::Value s = SJ::Value::Obj(); const std::wstring note = NoteOf(annotation);
    const auto counted = [&](int n) { s.Set("object", Str(TRP(chat_sum_count, n))); s.Set("count", SJ::Value::Int(n)); s.Set("one", Str(std::wstring(TR(chat_sum_unit_single)))); s.Set("many", Str(std::wstring(TR(chat_sum_unit_plural)))); };
    const auto about = [&](const wchar_t* verb) {   // one annotation: by its note when we know it, else counted
        s.Set("verb", Str(std::wstring(verb)));
        if (!note.empty()) s.Set("object", Str(TRF(chat_sum_named, note))); else counted(1);
    };
    switch (tool) {
    case ChatTools::Ours::List:
        if (count == 0) { s.Set("verb", Str(std::wstring(TR(chat_sum_found)))); s.Set("object", Str(std::wstring(TR(chat_sum_none)))); }
        else { s.Set("verb", Str(std::wstring(TR(chat_sum_read)))); if (count > 0) counted(count); else s.Set("object", Str(std::wstring(TR(chat_sum_pending)))); }
        break;
    case ChatTools::Ours::Get: about(TR(chat_sum_opened)); break;
    case ChatTools::Ours::Claim: about(TR(chat_sum_claimed)); break;
    case ChatTools::Ours::Resolve: about(TR(chat_sum_marked)); s.Set("after", Str(std::wstring(TR(chat_sum_done)))); s.Set("afterMany", Str(std::wstring(TR(chat_sum_done_many)))); break;
    case ChatTools::Ours::Release: about(TR(chat_sum_released)); break;
    default: break;
    }
    return s;
}
// The files an agent's tool call writes (ACP: kind edit / delete / move, its locations and diffs; the raw input's file
// path when it gives none). Only these count as the turn's changes: a file changed meanwhile by another program or
// another agent working in the same folder is never counted, nor undone.
void NoteAgentFiles(const Acp::ToolCall& t) {
    if (t.hasKind && !t.kind.empty()) turn.toolKinds[t.id] = t.kind;
    const auto k = turn.toolKinds.find(t.id); const std::string kind = k == turn.toolKinds.end() ? std::string() : k->second;
    const bool writes = kind == "edit" || kind == "delete" || kind == "move";
    std::vector<std::string> named;
    for (const auto& d : t.diffs) named.push_back(d.path);
    if (writes) {
        for (const auto& l : t.locations) named.push_back(l.path);
        SJ::Value v;
        if (!t.rawInput.empty() && SJ::Parse(t.rawInput, v) && v.IsObject())
            for (const char* key : {"file_path", "filePath", "path", "notebook_path", "new_path", "old_path"}) if (const auto* f = v.Get(key); f && f->IsString()) named.push_back(f->string);   // i18n-exempt: tool argument names
    }
    const std::string root = U8(folder);
    for (const auto& f : named) {
        const std::string rel = ChatPrompt::ProjectRelative(f, root);
        if (!rel.empty() && std::find(turn.agentFiles.begin(), turn.agentFiles.end(), rel) == turn.agentFiles.end() && turn.agentFiles.size() < 5000) turn.agentFiles.push_back(rel);
    }
}
ChatTools::Ours OurToolOf(const Acp::ToolCall& t) { return ChatTools::OurTool(ChatTools::ParseMcpName(t.title), Ann::ServerName()); }
// Notes seen in a tool's result (the list names every annotation it returns): remembered for the next step lines.
void LearnNotes(const std::string& resultText) {
    if (resultText.empty()) return;
    for (auto& a : ChatTools::AnnotationsIn(resultText)) { if (annotationNotes.size() > 2000) annotationNotes.clear(); if (!a.second.empty()) annotationNotes[a.first] = ClipUtf8(a.second, 400); }
    for (auto& t : ChatTools::TargetsIn(resultText)) { if (annotationTargets.size() > 2000) annotationTargets.clear(); t.name = ChatPrompt::OneLine(t.name, 120); annotationTargets[t.id] = std::move(t); }
}
std::wstring PermissionTitle(const Acp::ToolCall& t) {
    const std::wstring who = AgentShort(agentId); std::string file;
    const auto mcp = ChatTools::ParseMcpName(t.title);
    if (const auto ours = ChatTools::OurTool(mcp, Ann::ServerName()); ours != ChatTools::Ours::None) return OurToolTitle(ours, ChatTools::AnnotationIdOf(t.rawInput), false);
    if (mcp.mcp) return TRF(chat_perm_mcp, who, W(mcp.tool), W(mcp.server));   // another MCP server: its tool and its name, as they are
    // Codex asks to leave its sandbox for a step (codex-acp: « Additional sandbox permissions », options allow_permissions_turn /
    // allow_permissions_session / reject_permissions): said in the browser's language, whatever kind the step has
    if (const std::wstring known = KnownStepTitle(t.title); !known.empty()) return known;
    if (!t.diffs.empty()) file = FileName(t.diffs.front().path); else if (!t.locations.empty()) file = FileName(t.locations.front().path);
    if (t.kind == "edit" && !file.empty()) return TRF(chat_perm_edit, who, W(file));
    if (t.kind == "delete" && !file.empty()) return TRF(chat_perm_delete, who, W(file));
    if (t.kind == "read" && !file.empty()) return TRF(chat_perm_read, who, W(file));
    if (t.kind == "execute") return TRF(chat_perm_run, who);
    if (t.kind == "fetch") return TRF(chat_perm_fetch, who);
    if (t.kind == "switch_mode") return TRF(chat_perm_mode, who);
    return t.title.empty() ? TRF(chat_perm_generic, who) : W(ClipUtf8(t.title, 200));
}
std::string CommandOf(const Acp::ToolCall& t) {
    SJ::Value v; if (t.rawInput.empty() || !SJ::Parse(t.rawInput, v) || !v.IsObject()) return "";
    for (const char* k : {"command", "cmd"}) if (const auto* c = v.Get(k); c && c->IsString()) return ClipUtf8(c->string, 2000);
    return "";
}
std::string CurrentModeKind() { const auto mv = ModesOf(agentId, agentInfo[agentId]); return KindOfMode(mv, mv.current); }
void SendPlan(const std::vector<Acp::PlanEntry>& entries, bool proposed) {
    SJ::Value m = SJ::Value::Obj(); m.Set("turnId", Str(turn.id)); if (turn.planId.empty()) turn.planId = "plan-" + turn.id; m.Set("id", Str(turn.planId));
    SJ::Value arr = SJ::Value::Arr();
    for (const auto& e : entries) { if (arr.items.size() >= 60) break; SJ::Value o = SJ::Value::Obj(); o.Set("content", Str(ClipUtf8(e.content, 600))); o.Set("status", Str(e.status == "in_progress" || e.status == "completed" ? e.status : std::string("pending"))); arr.Push(std::move(o)); }
    m.Set("entries", std::move(arr)); if (proposed) m.Set("proposed", SJ::Value::Bool(true));
    if (auto it = turn.itemOf.find(turn.planId); it != turn.itemOf.end()) convo.data.items[it->second] = Item("plan", m); else turn.itemOf[turn.planId] = Keep("plan", m);
    Send("plan", std::move(m));
}
// A plan written as text (the tool call that asks to leave Plan mode carries it): one entry per list line.
std::vector<Acp::PlanEntry> PlanFromText(const std::string& text) {
    std::vector<Acp::PlanEntry> out; std::size_t at = 0;
    while (at < text.size() && out.size() < 40) {
        std::size_t end = text.find('\n', at); if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at); at = end + 1;
        std::size_t i = 0; while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        std::size_t j = i; while (j < line.size() && line[j] >= '0' && line[j] <= '9') ++j;
        const bool numbered = j > i && j < line.size() && (line[j] == '.' || line[j] == ')'); const bool bullet = i < line.size() && (line[i] == '-' || line[i] == '*') && i + 1 < line.size() && line[i + 1] == ' ';
        if (!numbered && !bullet) continue;
        line = line.substr(numbered ? j + 1 : i + 2); while (!line.empty() && line[0] == ' ') line.erase(0, 1);
        if (!line.empty()) { Acp::PlanEntry e; e.content = line; e.status = "pending"; out.push_back(std::move(e)); }
    }
    return out;
}
// The step line of one of our annotation tools: what it does while it runs, what it did once done (« A lu 2 annotations »).
void WordOurCall(Turn::OurCall& call, const Acp::ToolCall& t, SJ::Value& message) {
    const bool reads = call.tool == ChatTools::Ours::List || call.tool == ChatTools::Ours::Get;
    // Claude's adapter announces the call with "{}" (or a part of its arguments) and sends them whole in a later update: the
    // richest arguments are kept, a later "" or "{}" never erases them (BetterArgs)
    if (t.rawInput.size() <= 64 * 1024 && ChatTools::BetterArgs(call.input, t.rawInput)) {
        call.input = t.rawInput; if (auto id = ChatTools::AnnotationIdOf(call.input); !id.empty()) call.annotation = std::move(id);
    }
    if (t.hasContent || !t.text.empty()) {
        call.result = t.text.size() <= 512 * 1024 ? t.text : t.text.substr(0, 512 * 1024);
        LearnNotes(t.text); if (call.tool == ChatTools::Ours::List) { const int n = ChatTools::ListCount(t.text); if (n >= 0) call.count = n; }
        if (reads) for (const auto& a : ChatTools::AnnotationsIn(t.text)) if (call.read.size() < 500) call.read.insert(a.first);
    }
    if (t.hasStatus || !t.status.empty()) call.done = t.status == "completed";
    // One of the bridge's errors (not found, conflict, wrong token…) reported « completed » by the agent's adapter: the call
    // failed — no claim, resolve or release counted, no annotation read. (Claude's adapter already reports it « failed ».)
    if (call.done && !ChatTools::OurResultOk(call.tool, call.result, call.annotation)) {
        call.done = false; message.Set("status", Str(std::string("failed")));
        if (const std::string why = ChatReason::Clean(call.result, ThisUserName()); !why.empty()) message.Set("reason", Str(why));   // the bridge's words, cleaned
    }
    message.Set("title", Str(OurToolTitle(call.tool, call.annotation, call.done, call.count)));
    // « other », never « read »: the panel folds finished steps into a count by kind, and « read » is counted as files
    // (« A lu 1 fichier »). An annotation is not a file: the folded line says « 1 étape », the step itself says the rest.
    message.Set("kind", Str(std::string("other")));
    message.Set("annotationTool", Str(std::string(ChatTools::OursName(call.tool))));   // a failed list / get: a failed read of annotations (case 14)
    if (call.done) message.Set("summary", OurToolSummary(call.tool, call.annotation, call.count));
    // Case 15: a claim, resolve or release that worked, once — its annotation's last state in the turn (a refused or failed call:
    // nothing). The agent's words (the release's « reason », the summary of « to precise » / « dismissed ») only once cleaned.
    if (call.done && !call.counted && !call.annotation.empty() && !turn.refusedTools.count(t.id)) {
        const auto why = [&](const char* key) { return ChatReason::Clean(ChatTools::TextArg(call.input, key, 8 * 1024), ThisUserName(), ChatReason::NoteReasonChars); };
        if (call.tool == ChatTools::Ours::Claim) { turn.notes.Claimed(call.annotation); call.counted = true; }
        else if (call.tool == ChatTools::Ours::Release) { turn.notes.Released(call.annotation, why("reason")); call.counted = true; }
        else if (call.tool == ChatTools::Ours::Resolve) {
            const std::string outcome = ChatTools::TextArg(call.input, "outcome", 32);
            if (turn.notes.Resolved(call.annotation, outcome, outcome == "resolved" ? std::string() : why("summary"))) call.counted = true;
        }
    }
    // The annotations a finished list / get read, by id (« notesRead »): the panel counts each once in the « lus » chip,
    // apart from the files (case 1a). Claim, resolve and release send none: they are not drawn there.
    if (call.done && reads) {
        if (call.tool == ChatTools::Ours::Get && !call.annotation.empty() && call.read.size() < 500) call.read.insert(call.annotation);
        SJ::Value ids = SJ::Value::Arr(); for (const auto& id : call.read) ids.Push(Str(id));
        if (!ids.items.empty()) message.Set("notesRead", std::move(ids));
    }
}
// The step a request was for, once the request is over without an agreement. Refused by the user: the step never happened
// — it is kept as `refused` in the conversation and the page says nothing of it (no « A modifié », no « échec »), now and
// when the conversation is opened again. Withdrawn unanswered (the turn stopped while the card waited): the same, once
// the agent reports the step as failed.
void MarkRefused(const std::string& toolId) {
    if (toolId.empty() || !turn.refusedTools.insert(toolId).second) return;
    if (auto it = turn.itemOf.find("tool:" + toolId); it != turn.itemOf.end()) convo.data.items[it->second].Set("refused", SJ::Value::Bool(true));
    SJ::Value m = SJ::Value::Obj(); m.Set("id", Str(toolId)); m.Set("refused", SJ::Value::Bool(true)); Send("toolCallUpdate", std::move(m));
}
std::string AskedTool(const SJ::Value& asked) { const auto* t = asked.Get("toolCallId"); return t && t->IsString() ? t->string : std::string(); }
bool RefusingOption(const SJ::Value& asked, const std::string& option) {
    const auto* opts = asked.Get("options"); if (!opts || !opts->IsArray()) return false;
    for (const auto& o : opts->items) { const auto* id = o.Get("optionId"); const auto* kind = o.Get("kind"); if (id && kind && id->IsString() && kind->IsString() && id->string == option) return kind->string.rfind("reject", 0) == 0; }
    return false;
}
void OnPermission(const Acp::PermissionRequest& p) {
    if (!turn.active) { if (session) session->RespondPermission(p.requestId, ""); return; }
    CloseThought(); turn.lastMessageId.clear();
    // Plan mode: the agent asks to leave it with its plan -> the card « Plan proposé » (Lancer le plan / Modifier).
    if (!p.question && p.toolCall.kind == "switch_mode" && CurrentModeKind() == "plan") {
        auto entries = turn.lastPlan.empty() ? PlanFromText(p.toolCall.text) : turn.lastPlan;
        if (!entries.empty()) { turn.planPermission = p.requestId; turn.planOptions = p.options; SendPlan(entries, true); return; }
    }
    // Our own annotation tools only read and write the annotation store (never the code, never a command): allowed once,
    // without a card, in every mode — the step line in the thread says what was done (design/chat-integration.md).
    // Never « always »: each call is answered here, so nothing is left configured in the agent.
    const auto mcp = p.question ? ChatTools::McpName{} : ChatTools::ParseMcpName(p.toolCall.title);
    if (const auto ours = ChatTools::OurTool(mcp, Ann::ServerName()); ours != ChatTools::Ours::None && session && ChatTools::LooksLikeOurs(ours, p.toolCall.kind, p.toolCall.rawInput)) {   // SEC-28: not on the title alone
        for (const auto& o : p.options) if (o.kind == "allow_once" && ChatStore::ValidId(o.id)) {
            session->RespondPermission(p.requestId, o.id);
            if (!p.toolCall.id.empty() && !turn.ourCalls.count(p.toolCall.id)) { auto& call = turn.ourCalls[p.toolCall.id]; call.tool = ours; call.annotation = ChatTools::AnnotationIdOf(p.toolCall.rawInput); if (p.toolCall.rawInput.size() <= 64 * 1024 && ChatTools::BetterArgs(call.input, p.toolCall.rawInput)) call.input = p.toolCall.rawInput; }
            Diag(L"annotation tool allowed without a card: " + W(mcp.tool));
            return;
        }
    }
    SJ::Value m = SJ::Value::Obj(); m.Set("requestId", Str(p.requestId)); if (!p.toolCall.id.empty()) m.Set("toolCallId", Str(p.toolCall.id));
    m.Set("title", p.question ? Str(ClipUtf8(p.toolCall.title, 300)) : Str(PermissionTitle(p.toolCall)));
    if (mcp.mcp) {   // « Détails » of the card (contract B 1.2): the raw name, and what we know of it
        SJ::Value tool = SJ::Value::Obj(); tool.Set("name", Str(ClipUtf8(p.toolCall.title, 300))); tool.Set("server", Str(mcp.server));
        if (const auto ours = ChatTools::OurTool(mcp, Ann::ServerName()); ours != ChatTools::Ours::None) { tool.Set("label", Str(OurToolTitle(ours, ChatTools::AnnotationIdOf(p.toolCall.rawInput), false))); tool.Set("serverLabel", Str(T8(I18n::Id::chat_tool_server_label))); }
        m.Set("tool", std::move(tool));
    }
    if (!p.question && !p.toolCall.rawInput.empty() && p.toolCall.rawInput != "{}") m.Set("input", Str(ClipUtf8(p.toolCall.rawInput, 4000)));
    m.Set("kind", Str(p.toolCall.kind.empty() || p.toolCall.kind == "switch_mode" ? std::string("other") : p.toolCall.kind));
    if (!p.toolCall.diffs.empty()) m.Set("diff", AgentDiff(p.toolCall.diffs.front()));
    if (const std::string cmd = CommandOf(p.toolCall); !cmd.empty()) m.Set("command", Str(cmd));
    SJ::Value opts = SJ::Value::Arr(); bool first = true;
    const auto neverModes = ModesOf(agentId, agentInfo[agentId]).map.never;   // SEC-02 (review): a mode that asks for nothing is never offered on a card
    for (const auto& o : p.options) {
        if (!ChatStore::ValidId(o.id) || In(neverModes, o.id)) continue; SJ::Value v = SJ::Value::Obj(); v.Set("optionId", Str(o.id)); v.Set("name", Str(ClipUtf8(o.name.empty() ? o.id : o.name, 200)));
        std::string kind = o.kind;   // a question's choices: the first (« skip ») refuses, the others answer
        if (kind != "allow_once" && kind != "allow_always" && kind != "reject_once" && kind != "reject_always") kind = p.question && first ? "reject_once" : "allow_once";
        v.Set("kind", Str(kind)); opts.Push(std::move(v)); first = false;
    }
    m.Set("options", std::move(opts));
    waitingPermissions[p.requestId] = m;   // shown again if the panel's WebView is created (or re-created) while it waits
    Send("permission.request", std::move(m));
    Diag(L"permission asked: " + W(p.toolCall.kind) + (mcp.mcp ? L" " + W(ClipUtf8(p.toolCall.title, 120)) : std::wstring()));   // SEC-14: an MCP tool's name, never a command line or a file's text
}
void OnEvent(const Acp::Event& e) {
    using T = Acp::Event::Type; auto& info = agentInfo[agentId];
    switch (e.type) {
    case T::Started: OnStarted(e.started); break;
    case T::MessageChunk: {
        if (!turn.active || e.text.empty()) break;
        CloseThought();
        if (turn.lastMessageId.empty()) { turn.lastMessageId = "m" + turn.id + "-" + std::to_string(++turn.messageSeq); SJ::Value item = SJ::Value::Obj(); item.Set("turnId", Str(turn.id)); item.Set("messageId", Str(turn.lastMessageId)); item.Set("text", Str(std::string())); turn.itemOf[turn.lastMessageId] = Keep("message.agentChunk", item); turn.summaryText.clear(); }
        AppendText(turn.lastMessageId, e.text); turn.summaryText += e.text;
        FillTurnHeader();   // D6: the session is ready by now: its model and effort go with the turn
        if (stats.firstTextAt == 0 && stats.sendAt > 0) { stats.firstTextAt = Ann::NowMs(); Diag(L"first agent text " + Ann::Ms(stats.firstTextAt - stats.sendAt) + L" ms after the send"); }
        SJ::Value m = SJ::Value::Obj(); m.Set("turnId", Str(turn.id)); m.Set("messageId", Str(turn.lastMessageId)); m.Set("text", Str(e.text)); Send("message.agentChunk", std::move(m));
        break; }
    case T::ThoughtChunk: {
        if (!turn.active || e.text.empty()) break;
        turn.lastMessageId.clear();
        if (turn.thoughtId.empty()) { turn.thoughtId = "th" + turn.id + "-" + std::to_string(++turn.thoughtSeq); turn.thoughtStart = Ann::NowMs(); SJ::Value item = SJ::Value::Obj(); item.Set("turnId", Str(turn.id)); item.Set("id", Str(turn.thoughtId)); item.Set("text", Str(std::string())); item.Set("done", SJ::Value::Bool(true)); turn.itemOf[turn.thoughtId] = Keep("thought", item); }
        AppendText(turn.thoughtId, e.text);
        SJ::Value m = SJ::Value::Obj(); m.Set("turnId", Str(turn.id)); m.Set("id", Str(turn.thoughtId)); m.Set("text", Str(e.text)); Send("thought", std::move(m));
        break; }
    case T::ToolCall: {
        if (!turn.active || !ChatStore::ValidId(e.tool.id)) break;
        CloseThought(); turn.lastMessageId.clear(); NoteAgentFiles(e.tool);
        SJ::Value m = ToolJson(e.tool, false); m.Set("turnId", Str(turn.id));
        if (turn.refusedTools.count(e.tool.id)) m.Set("refused", SJ::Value::Bool(true));
        else if (e.tool.status == "failed" && turn.cancelled) m.Set("notStarted", SJ::Value::Bool(true));   // Designer (15 Dec): reported failed after « Arrêter », never started: not counted
        if (const auto ours = OurToolOf(e.tool); ours != ChatTools::Ours::None) {   // one of our annotation tools: the step says it in words
            auto& call = turn.ourCalls[e.tool.id]; call.tool = ours; if (call.annotation.empty()) call.annotation = ChatTools::AnnotationIdOf(e.tool.rawInput);
            WordOurCall(call, e.tool, m);
        }
        if (auto it = turn.itemOf.find("tool:" + e.tool.id); it != turn.itemOf.end()) convo.data.items[it->second] = Item("toolCall", m); else turn.itemOf["tool:" + e.tool.id] = Keep("toolCall", m);
        Send("toolCall", std::move(m));
        break; }
    case T::ToolCallUpdate: {
        if (!turn.active || !ChatStore::ValidId(e.tool.id)) break;
        NoteAgentFiles(e.tool);
        SJ::Value m = ToolJson(e.tool, true);
        if (e.tool.status == "failed" && turn.droppedTools.count(e.tool.id)) turn.refusedTools.insert(e.tool.id);   // its request was withdrawn unanswered: it never happened
        if (turn.refusedTools.count(e.tool.id)) m.Set("refused", SJ::Value::Bool(true));
        // Designer (15 Dec 2026): a step the agent reports failed AFTER « Arrêter » was asked is not a failure — cut while it ran
        // (`stopped`: a command counts, « arrêtée ») or never started (`notStarted`: not counted at all); kept in the saved item
        else if (e.tool.status == "failed" && turn.cancelled) {
            std::string was; if (auto it = turn.itemOf.find("tool:" + e.tool.id); it != turn.itemOf.end()) if (const auto* st = convo.data.items[it->second].Get("status"); st && st->IsString()) was = st->string;
            m.Set(was == "in_progress" ? "stopped" : "notStarted", SJ::Value::Bool(true));
        }
        if (auto call = turn.ourCalls.find(e.tool.id); call != turn.ourCalls.end() && call->second.tool != ChatTools::Ours::None) {
            if (call->second.annotation.empty()) call->second.annotation = ChatTools::AnnotationIdOf(e.tool.rawInput);
            WordOurCall(call->second, e.tool, m);
        }
        if (auto it = turn.itemOf.find("tool:" + e.tool.id); it != turn.itemOf.end()) { auto& item = convo.data.items[it->second]; for (const auto& f : m.members) if (f.first != "diff") item.Set(f.first, f.second); }
        else { SJ::Value full = ToolJson(e.tool, false); full.Set("turnId", Str(turn.id)); if (turn.refusedTools.count(e.tool.id)) full.Set("refused", SJ::Value::Bool(true)); else if (e.tool.status == "failed" && turn.cancelled) full.Set("notStarted", SJ::Value::Bool(true)); turn.itemOf["tool:" + e.tool.id] = Keep("toolCall", full); Send("toolCall", std::move(full)); break; }
        Send("toolCallUpdate", std::move(m));
        break; }
    case T::Plan: if (turn.active) { turn.lastPlan = e.plan; SendPlan(e.plan, false); } break;
    case T::PermissionRequest: OnPermission(e.permission); break;
    case T::PermissionDismissed: {
        if (e.permission.requestId == turn.planPermission) { turn.planPermission.clear(); break; }
        if (const auto w = waitingPermissions.find(e.permission.requestId); w != waitingPermissions.end()) if (const std::string tool = AskedTool(w->second); !tool.empty()) turn.droppedTools.insert(tool);
        waitingPermissions.erase(e.permission.requestId);
        SJ::Value m = SJ::Value::Obj(); m.Set("requestId", Str(e.permission.requestId)); Send("permission.cancel", std::move(m)); break; }
    case T::ModesChanged: info.modes = e.modes; KeepModeAfterPlan(); SendState(); ModeSettled(); break;
    case T::ConfigOptionsChanged: { info.options = e.configOptions; KeepModeAfterPlan(); SendState(); void SaveOptionsCache(); SaveOptionsCache(); ModeSettled(); break; }
    case T::CommandsChanged: info.commands = e.commands; SendCommands(); break;
    case T::SessionTitle: if (!e.text.empty()) { convo.data.head.title = ChatPrompt::OneLine(e.text, 60); SendState(); } break;
    case T::Usage: {   // context gauge (contract B 1.2): relayed as it comes (also after a compaction), kept with the conversation
        auto& h = convo.data.head; const std::int64_t used = std::max<std::int64_t>(0, e.usage.used), size = std::max<std::int64_t>(0, e.usage.size);
        if (used != h.usedTokens || size != h.windowTokens) Diag(L"usage " + std::to_wstring(used) + L" / " + std::to_wstring(size));
        h.usedTokens = used; h.windowTokens = size;
        SJ::Value m = SJ::Value::Obj(); m.Set("used", SJ::Value::Int(h.usedTokens)); m.Set("size", SJ::Value::Int(h.windowTokens)); Send("usage", std::move(m));
        break; }
    case T::AuthStatus:   // Claude's adapter answers « ready » even when signed out: its own status is what tells
        Diag(L"agent login: " + W(ClipUtf8(e.text, 40)));
        if (e.text == "none") { info.status = "notConnected"; info.detail = TR(chat_agent_not_connected); if (info.auth.empty()) info.auth = started.authMethods;
            Strip("auth", "danger", TRF(chat_strip_disconnected, W(Agent().name)), "connect", TR(chat_action_connect)); SendState(); }
        else if (info.status == "notConnected") { info.status = "ready"; info.detail = TR(chat_agent_installed); ClearStrip("auth"); SendState(); }
        break;
    case T::Notice: Diag(L"agent notice (" + W(e.severity) + L"): " + W(ClipUtf8(e.text, 300))); break;
    case T::TurnEnded: if (turn.active) { turn.failure = e.error; FinishTurn(e.error.Ok() ? (e.stopReason.empty() ? std::string("end_turn") : e.stopReason) : std::string("error")); } break;
    case T::RequestFailed: Diag(L"agent refused " + W(e.request) + L": " + W(Acp::ErrorCodeName(e.error.code)) + L" " + W(ClipUtf8(e.error.detail, 200))); ModeRefused(e); SendState(); break;
    case T::Warning: Diag(L"agent line ignored: " + W(ClipUtf8(e.text, 200))); break;
    case T::Exited:
        Diag(L"agent exited (" + std::to_wstring(e.exitCode) + L"): " + W(ClipUtf8(e.error.detail, 300)));
        sessionReady = sessionStarting = false; modeAwaited.clear(); modeRefused = false; if (session) { disposed.push_back(std::move(session)); session.reset(); }
        // idle: the agent's state is the one status again (« Ton agent »: never « Installé » by itself), checked anew
        if (turn.active) { turn.failure = e.error; FinishTurn("error"); }
        else if (const auto* def = AgentOf(agentId)) { ApplyStatus(agentId, AgentStatus::Get(def->rt)); AgentStatus::Refresh(def->rt); SendState(); }
        break;
    }
}
void PumpEvents() {
    PumpModelRead();   // #128 v2: the model list read in its own thread
    if (!session) return;
    std::vector<Acp::Event> events; session->Poll(events);
    for (const auto& e : events) { if (!session && e.type != Acp::Event::Type::Started) break; OnEvent(e); }
}

// ---------------------------------------------------------------- annotations (decision 6: one story)
// Each element sent becomes an annotation of the store, claimed at once by the chat's agent; resolved with the agent's
// last words at the end of the turn, released with the reason when the turn stops or fails.
void CloseAnnotations(const std::vector<Element>& elements, bool resolved, const std::string& summary);
void WriteAnnotations(std::vector<Element>& elements, const std::string& note) {
    const std::string actor = Agent().actor, origin = site.origin; const std::wstring pid = profileId;
    std::wstring pname = DefaultProfileLook().name; if (const auto* p = CurrentProfile()) pname = p->name;
    for (auto& e : elements) {
        BA::Annotation a = e.pending; a.note = ClipUtf8(note, 3900); a.id = BA::NewAnnotationId(); a.site = origin;
        a.source.profileId = U8(pid); a.source.profileName = U8(pname); BA::Sanitize(a);
        // a private window: listed in its ledger first (erased when the window closes); no line, no annotation
        if (privateWindow && !Ann::RecordPrivate(a)) { Diag(L"private window: the ledger could not be written, the element is not stored"); continue; }
        auto png = e.png.empty() ? nullptr : std::make_shared<std::string>(e.png);
        if (png) { a.screenshot.scale = e.shotScale; a.screenshot.crop = e.shotCrop; }
        e.annId = a.id; if (!a.note.empty()) annotationNotes[a.id] = ClipUtf8(a.note, 400);   // case 15: its row says the note as written
        struct Out { BA::Outcome write, claim; BA::ClaimResult lease; std::string siteKey; };
        auto out = std::make_shared<Out>(); const std::string elementId = e.id, turnId = turn.id;
        Ann::Run([a, png, out, actor]() mutable {
                std::lock_guard<std::mutex> g(Ann::writeLock);
                out->write = Ann::Store().WriteAnnotation(a, png.get(), false); out->siteKey = a.siteKey;
                if (out->write.ok()) out->claim = Ann::Store().Claim(a.siteKey, a.id, actor, "", out->lease);
            },
            [out, elementId, turnId, id = a.id] {
                Diag(L"annotation " + W(id) + L": write " + W(BA::CodeName(out->write.code)) + L", claim " + W(BA::CodeName(out->claim.code)));
                if (!out->write.ok()) return;
                auto settle = [&](Element& el) { el.annSite = out->siteKey; el.token = out->claim.ok() ? out->lease.token : std::string(); };
                if (turn.active && turn.id == turnId) { for (auto& el : turn.elements) if (el.id == elementId) settle(el); }
                else for (auto it = orphanAnnotations.begin(); it != orphanAnnotations.end(); ++it) if (it->annId == id) {   // its turn is over: close it now
                    settle(*it); const Element late = *it; orphanAnnotations.erase(it);
                    if (!late.token.empty()) CloseAnnotations({late}, late.closeResolved, late.closeSummary);
                    break; }
            });
    }
}
void CloseAnnotations(const std::vector<Element>& elements, bool resolved, const std::string& summary) {
    const std::string actor = Agent().actor;
    for (const auto& e : elements) {
        if (e.annId.empty()) continue;
        if (e.annSite.empty() || e.token.empty()) { Element late = e; late.closeResolved = resolved; late.closeSummary = summary; late.png.clear(); orphanAnnotations.push_back(std::move(late)); continue; }   // still being written: closed when its write comes back
        const std::string site2 = e.annSite, id = e.annId, token = e.token; auto r = std::make_shared<BA::Outcome>();
        Ann::Run([=] { std::lock_guard<std::mutex> g(Ann::writeLock); *r = resolved ? Ann::Store().Resolve(site2, id, token, "resolved", summary, actor) : Ann::Store().Release(site2, id, token, actor, summary); },
                 [=] { Diag(L"annotation " + W(id) + (resolved ? L": resolved " : L": released ") + W(BA::CodeName(r->code))); });
    }
}
std::string LastParagraph(const std::string& text) {
    std::string t = text; while (!t.empty() && (t.back() == '\n' || t.back() == ' ' || t.back() == '\r')) t.pop_back();
    const auto cut = t.rfind("\n\n"); if (cut != std::string::npos && t.size() - cut > 12) t = t.substr(cut + 2);
    return ClipUtf8(ChatPrompt::OneLine(t, 600), 1500);
}

// ---------------------------------------------------------------- one turn
std::shared_ptr<CS::Store> Snapshots() { if (!snapshots) snapshots = std::make_shared<CS::Store>(ChatFilesRoot() + L"\\" + CS::StoreFolderName); return snapshots; }
// SEC-13: the prompt goes only in the mode the browser asked (« Demander » unless the user chose another one). false: held
// (the mode's confirmation sends it: ModeSettled) or the turn ended in error.
bool PromptModeReady() {
    const auto mv = ModesOf(agentId, agentInfo[agentId]);
    switch (ChatOptions::PromptGateFor(mv.current, modeAwaited, modeRefused, In(mv.map.never, mv.current))) {
    case ChatOptions::PromptGate::Go: turn.modeWait = false; return true;
    case ChatOptions::PromptGate::Wait: if (!turn.modeWait) Diag(L"prompt held until the session is in « " + W(modeAwaited) + L" » (now « " + W(mv.current) + L" »)"); turn.modeWait = true; return false;   // i18n-exempt: log detail
    case ChatOptions::PromptGate::Fix: break;
    }
    const std::string want = WantedMode(mv);
    if (turn.modeFixed || want.empty()) {
        Diag(L"prompt refused: the session stays in « " + W(mv.current) + L" » (" + (modeRefused ? L"mode change refused" : L"a mode that asks for nothing") + L")");   // i18n-exempt: log detail
        turn.modeWait = false; Acp::Error e; e.code = Acp::ErrorCode::Protocol; e.detail = "session/set_mode"; turn.failure = e; turn.problem = ModeProblem(); FinishTurn("error"); return false;
    }
    turn.modeFixed = turn.modeWait = true; SetAgentMode(want); return false;
}
// SEC-13: the session announced its mode (or refused to change it).
void ModeSettled() {
    const auto mv = ModesOf(agentId, agentInfo[agentId]);
    if (!modeAwaited.empty() && mv.current == modeAwaited) modeAwaited.clear();
    if (modeAwaited.empty() && In(mv.map.never, mv.current) && session && sessionReady) {   // SEC-02: the agent went to a mode that asks for nothing
        const std::string want = WantedMode(mv);
        if (!want.empty()) { Diag(L"the session went to « " + W(mv.current) + L" », a mode that asks for nothing: set back to « " + W(want) + L" »"); SetAgentMode(want); }   // i18n-exempt: log detail
    }
    if (turn.active && turn.modeWait && !turn.promptSent) SendPrompt();
}
void ModeRefused(const Acp::Event& e) {
    const auto mv = ModesOf(agentId, agentInfo[agentId]);
    if (modeAwaited.empty() || (e.request == "set_config_option" && !mv.viaOption && mv.map.planOption.empty())) return;   // a model or an effort, not the mode
    modeAwaited.clear(); modeRefused = true;
    if (turn.active && turn.modeWait && !turn.promptSent) { turn.modeWait = false; Diag(L"prompt refused: the mode was not applied"); turn.failure = e.error; if (turn.failure.Ok()) turn.failure.code = Acp::ErrorCode::Protocol; turn.problem = ModeProblem(); FinishTurn("error"); }   // i18n-exempt: log detail
}
void SendPrompt() {
    if (!turn.active || !session || !sessionReady) return;
    if (!PromptModeReady()) return;
    std::vector<Acp::ContentBlock> blocks;
    if (!convo.preambleSent) {
        ChatPrompt::PreambleInput in; in.site = site.origin; in.folder = U8(folder); in.browser = "the browser";
        blocks.push_back(Acp::ContentBlock::Text(ChatPrompt::Preamble(in))); convo.preambleSent = true; convo.data.head.promptVersion = ChatPrompt::Version;
    }
    if (!convo.recap.empty()) { blocks.push_back(Acp::ContentBlock::Text(convo.recap)); convo.recap.clear(); Diag(L"the conversation so far given to the agent that took the chat over"); }   // R42
    const bool images = agentInfo[agentId].caps.image;
    for (const auto& e : turn.elements) {
        ChatPrompt::ElementInput in; const auto& t = e.pending.target;
        in.url = e.pending.source.url; in.viewportW = t.viewport.width; in.viewportH = t.viewport.height; in.tag = t.tag; in.text = t.selectionText ? *t.selectionText : t.text; in.selector = t.selector;
        in.role = t.role; in.name = t.accessibleName; in.x = t.rect.x; in.y = t.rect.y; in.w = t.rect.width; in.h = t.rect.height;
        for (const auto& s : t.styles) in.styles.emplace_back(s.name, s.value);
        in.spacing = BA::SpacingText(t.spacing); in.components = e.components; in.source = e.source; in.nearest = e.nearest; in.crossOriginFrame = e.sel.frameKind == "cross-origin"; in.hasImage = images && !e.png.empty();
        blocks.push_back(Acp::ContentBlock::Text(ChatPrompt::ElementBlock(in, RandomHex(8))));
        if (in.hasImage) blocks.push_back(Acp::ContentBlock::Image("image/png", Base64(e.png)));
    }
    blocks.push_back(Acp::ContentBlock::Text(turn.text));
    if (images) for (const auto& a : turn.attachments) blocks.push_back(Acp::ContentBlock::Image(a.mime, a.base64));
    stats.sendAt = Ann::NowMs(); stats.firstTextAt = 0;
    if (!session->Prompt(std::move(blocks))) { Acp::Error e; e.code = Acp::ErrorCode::NotReady; turn.failure = e; FinishTurn("error"); return; }
    turn.promptSent = true;
    Diag(L"prompt sent: " + std::to_wstring(turn.elements.size()) + L" element(s), " + std::to_wstring(turn.attachments.size()) + L" image(s)");
}
void BeginSnapshotThenPrompt() {
    if (!turn.active) return;
    struct Out { CS::Result r; std::string id; CS::ScanStats stats; };
    auto out = std::make_shared<Out>(); auto store = Snapshots(); const std::wstring dir = folder; const std::string turnId = turn.id;
    Ann::Run([out, store, dir] { out->r = store->BeginTurn(dir, &out->id, &out->stats); },
             [out, turnId] {
                 if (!turn.active || turn.id != turnId) { if (out->r.ok()) { auto s = Snapshots(); Ann::Run([s] { const std::vector<std::string> none; s->EndTurn(nullptr, nullptr, &none); }, nullptr); } return; }
                 Diag(L"snapshot before the turn: " + W(CS::StatusName(out->r.status)) + L", " + std::to_wstring(out->stats.files) + L" files, " + Ann::Ms(out->stats.milliseconds) + L" ms" + (out->r.detail.empty() ? L"" : L" — " + W(out->r.detail)));
                 turn.snapshot = out->r.ok(); turn.snapshotTurn = out->id;
                 if (out->r.status == CS::Status::TurnOpen) { Problem p; p.title = TR(chat_err_folder_busy_title); p.message = TR(chat_strip_other_window); turn.problem = p; FinishTurn("error"); return; }
                 if (!turn.snapshot) Strip("undo", "neutral", TR(chat_strip_no_undo)); else ClearStrip("undo");
                 if (turn.cancelled) { FinishTurn("cancelled"); return; }
                 SendPrompt();
             });
}
void StartTurn(const std::string& text, const std::vector<std::string>& elementIds, const std::vector<std::string>& attachmentIds) {
    if (turn.active) return;
    if (!Usable()) { Diag(L"send ignored: no project folder or not a local site"); return; }
    turn = Turn{}; turn.active = true; turn.id = "t" + std::to_string(++convo.turnSeq); turn.text = text; turn.startedMs = Ann::NowMs();
    for (const auto& id : elementIds) if (auto it = composerElements.find(id); it != composerElements.end()) { turn.elements.push_back(std::move(it->second)); composerElements.erase(it); }
    for (const auto& id : attachmentIds) if (auto it = composerAttachments.find(id); it != composerAttachments.end()) { turn.attachments.push_back(std::move(it->second)); composerAttachments.erase(it); }
    KeepSentParts(turn.id, turn.elements, turn.attachments);   // QC chat 13: « Modifier » sends them again
    if (auto t = ChatTab()) turn.navStamp = t->navStamp;
    auto& head = convo.data.head; const auto now = BA::SystemNow();
    // the user's own words: the request without the chips' labels (they sit in the text where they were typed)
    std::string words = text; for (const auto& e : turn.elements) for (auto at = words.find(e.label); !e.label.empty() && at != std::string::npos; at = words.find(e.label)) words.erase(at, e.label.size());
    while (!words.empty() && (words.back() == ' ' || words.back() == '\n' || words.back() == '\r' || words.back() == '\t')) words.pop_back();
    if (head.title.empty()) {   // the first request names the conversation
        head.title = ChatPrompt::OneLine(words, 44); if (head.title.empty() && !turn.elements.empty()) head.title = ChatPrompt::OneLine(U8(AH::ElementLabel(turn.elements.front().pending.target)), 44);
    }
    if (head.source.empty()) for (const auto& e : turn.elements) if (e.source.known) { head.source = e.source.Display(); break; }
    {   SJ::Value m = SJ::Value::Obj(); m.Set("id", Str("u" + turn.id)); m.Set("text", Str(text));
        SJ::Value els = SJ::Value::Arr(); for (const auto& e : turn.elements) els.Push(ElementRef(e)); m.Set("elements", std::move(els));
        SJ::Value ats = SJ::Value::Arr(); for (const auto& a : turn.attachments) ats.Push(AttachmentRef(a)); m.Set("attachments", std::move(ats));
        m.Set("at", Str(Iso(now))); Keep("message.user", m);
        Send("message.user", std::move(m)); }
    const auto& info = agentInfo[agentId];
    {   // D6: the header says at once what the composer shows — the choice made before the session (pending), else the
        // agent's current one; the session confirms it later (FillTurnHeader), or corrects it if it announces another
        auto chosen = [](const Acp::ConfigOption* o, const std::string& pending, const std::string& agent) {
            if (o && !pending.empty()) for (const auto& c : o->choices) if (c.value == pending && !ChatOptions::IsAlias(c)) return c.name.empty() ? c.value : c.name;
            return LabelOf(o, agent); };
        SJ::Value m = SJ::Value::Obj(); m.Set("turnId", Str(turn.id)); m.Set("model", Str(chosen(Acp::FindModelOption(info.options), pendingModel, agentId)));
        const std::string effort = chosen(Acp::FindEffortOption(info.options), pendingEffort, ""); if (!effort.empty()) m.Set("effort", Str(effort));
        m.Set("agentId", Str(agentId)); m.Set("at", Str(Iso(now))); turn.startItem = Keep("turn.start", m); Send("turn.start", std::move(m)); }
    if (post) KillTimer(post, AgentIdleTimer);
    SendState(); SyncChromeBits();
    {   SJ::Value m = SJ::Value::Obj(); m.Set("active", SJ::Value::Bool(picking && !Ann::s.paused)); Send("pick.state", std::move(m)); }   // V1.2: a click during the turn still goes to the chat (next message)
    // the element shows who works on it (Paper 6.10): only an element of the top document with a unique selector
    doneMarkSelector.clear(); turn.markSelector.clear();
    for (const auto& e : turn.elements) if (e.sel.frameKind == "main" && e.pending.target.shadowPath.empty() && e.pending.target.selectorUnique && !e.pending.target.selector.empty()) { turn.markSelector = e.pending.target.selector; break; }
    ApplyMark(turn.markSelector.empty() ? "clear" : "working", turn.markSelector);
    if (!turn.elements.empty()) WriteAnnotations(turn.elements, words.find_first_not_of(" \t\r\n") == std::string::npos ? text : words);   // the annotation's note: what the user wrote, not the chips' technical names
    SaveConvo();
    GiveOwedChoices();   // M: a choice still owed to this session (made aside, no turn ended since) — before its prompt, never during a turn
    EnsureSession([] { BeginSnapshotThenPrompt(); });
    Diag(L"turn " + W(turn.id) + L" started");
}
// « Ton agent »: a failed turn's card. When the agent stopped answering (its CLI closed — « Query closed before response
// received » —, the process ended, a sign-in refused) the agents' one status is asked again first: ONE card then says the real
// cause with its action (src/chat-agent-status.h FailureCause) — never the generic « Quelque chose n'a pas fonctionné ».
// The messages waiting behind that turn wait on (held, still in the queue): sent to an agent that is gone, each would only
// add the same card. They go once the agent is ready again (still ready after the check, a sign-in, an install), or at
// « Envoyer maintenant ».
bool queueHeldForAgent = false;
void ReleaseHeldQueue(const wchar_t* why) {
    if (!queueHeldForAgent) return;
    queueHeldForAgent = false; Diag(std::wstring(L"the waiting messages go on: ") + why);   // i18n-exempt: log detail
    ProcessQueue();
}
void ShowTurnFailure(const Acp::Error& failure, const std::string& agent, const std::string& turnId) {
    auto show = [agent, turnId](const Acp::Error& e) {
        SendError(ProblemFor(e, agent), e.detail, "thread", true, turnId);
        if (e.code == Acp::ErrorCode::AuthRequired) Strip("auth", "danger", TRF(chat_strip_disconnected, W(Agent().name)), "connect", TR(chat_action_connect));
    };
    const auto* def = AgentOf(agent);
    if (!def || !ChatAgentStatus::Rechecked(failure.code)) { show(failure); return; }
    const auto rt = def->rt;
    Diag(L"turn failed (" + W(Acp::ErrorCodeName(failure.code)) + L"): the agent is checked again before saying why");   // i18n-exempt: log detail
    queueHeldForAgent = true;   // until the check says: the next waiting message must not fail the same way first
    AgentStatus::Refresh([failure, rt, show] {
        Acp::Error e = failure; e.code = ChatAgentStatus::FailureCause(AgentStatus::Get(rt), failure.code);
        Diag(L"turn failure shown as " + W(Acp::ErrorCodeName(e.code)) + L" (agent " + W(AgentStatus::StateName(AgentStatus::Get(rt).state)) + L")");   // i18n-exempt: log detail
        show(e);
        if (AgentStatus::Get(rt).Ready()) ReleaseHeldQueue(L"the agent is still ready");   // i18n-exempt: log detail
        else if (!queue.empty()) Diag(L"the waiting messages are held until the agent is ready again");   // i18n-exempt: log detail
    });
}
void CompleteTurn(const std::string& stopReason, const CS::TurnSummary* summary, const std::vector<std::pair<std::string, CS::FileDiff>>* diffs = nullptr) {
    const bool failed = stopReason == "error"; const double ms = Ann::NowMs() - turn.startedMs;
    if (stopReason == "end_turn" && !turn.lastPlan.empty() && turn.planPermission.empty() && CurrentModeKind() == "plan") SendPlan(turn.lastPlan, true);   // Paper 6.12: « Plan proposé » waits for « Lancer le plan »
    SJ::Value m = SJ::Value::Obj(); m.Set("turnId", Str(turn.id)); m.Set("stopReason", Str(stopReason == "max_turn_requests" ? std::string("max_tokens") : stopReason)); m.Set("durationMs", SJ::Value::Int(std::int64_t(ms)));
    bool changed = false;
    if (summary) {
        SJ::Value changes = SJ::Value::Arr();
        for (const auto& c : summary->changes) { if (changes.items.size() >= 200) break; SJ::Value o = SJ::Value::Obj(); o.Set("path", Str(c.path)); o.Set("status", Str(std::string(CS::ChangeKindName(c.kind)))); o.Set("added", SJ::Value::Int(c.additions)); o.Set("removed", SJ::Value::Int(c.deletions));
            if (!c.renamedFrom.empty()) o.Set("from", Str(c.renamedFrom)); if (!c.renamedTo.empty()) o.Set("to", Str(c.renamedTo));   // a move (contract B 1.11)
            if (diffs) for (const auto& d : *diffs) if (d.first == c.path) o.Set("diff", DiffJson(c.path, d.second));   // « Voir les changements » (contract B: FileChange.diff)
            changes.Push(std::move(o)); }
        changed = !summary->changes.empty();
        m.Set("changes", std::move(changes));
        if (!summary->checkpointId.empty()) { m.Set("checkpointId", Str(summary->checkpointId)); checkpointOfTurn[turn.id] = summary->checkpointId; }
        m.Set("undoable", SJ::Value::Bool(changed && !summary->checkpointId.empty()));
        m.Set("snapshotTurn", Str(summary->turnId)); snapshotOfTurn[turn.id] = summary->turnId;   // host field: kept with the history for « Tout annuler » after a restart
    } else m.Set("undoable", SJ::Value::Bool(false));
    if (!turn.summaryText.empty()) m.Set("copyText", Str(ClipUtf8(turn.summaryText, 60000)));
    const bool done = stopReason == "end_turn";
    // Lot 5's real Codex trial: an annotation is « resolved » only when the turn changed something (a plan, an answer, a
    // refusal are not a change: it goes back to waiting, with the reason). Without a snapshot, the files the agent's own
    // edit calls named are the only sign there is.
    const bool worked = summary ? changed : !turn.agentFiles.empty();
    const auto outcome = ChatOptions::AnnotationOutcome(stopReason, worked, CurrentModeKind() == "plan");
    const bool resolved = outcome == ChatOptions::AnnotationEnd::Resolved;
    {   // Case 15: the chip of finished annotations — each annotation's last state in the turn, kept with the turn's end
        // Designer (cas-15-valeurs §7, 17 Dec 2026): the element sent with the message is left out when the agent only answered
        // (nothing changed, a plan included); a failed answer gives its annotations back with the short reason the chat shows
        // (its card's title: « Limite d'utilisation atteinte »), cleaned, or none — the panel says « l'agent n'a pas pu terminer »
        using End = ChatOptions::AnnotationEnd;
        const bool failedEnd = outcome == End::Failed, answeredOnly = outcome == End::Unchanged || outcome == End::Planned;
        std::string failWhy;
        if (failedEnd) {
            const std::wstring title = !turn.problem.title.empty() ? turn.problem.title : ChatAgentStatus::Rechecked(turn.failure.code) ? std::wstring() : ProblemFor(turn.failure, agentId).title;
            // the review of 18 Dec: nor the agent's refusal with no cause of its own (« Claude Code a renvoyé une erreur »: ProblemFor's default)
            if (!title.empty() && title != std::wstring(TR(chat_err_generic_title)) && title != ProblemFor(Acp::Error{}, agentId).title) failWhy = ChatReason::Clean(U8(title), ThisUserName(), ChatReason::NoteReasonChars);
        }
        const std::string stopped = U8(std::wstring(TR(chat_ann_turn_stopped)));   // « tour arrêté » (Designer's row)
        const std::string endWhy = outcome == End::Stopped ? stopped : failWhy;
        const std::string elementWhy = resolved ? std::string() : outcome == End::Stopped ? stopped : failWhy;
        std::vector<std::string> elementIds;
        for (const auto& e : turn.elements) if (!e.annId.empty()) {
            if (!answeredOnly) elementIds.push_back(e.annId);
            auto& f = annotationTargets[e.annId]; f.id = e.annId; if (f.name.empty()) f.name = ChatPrompt::OneLine(e.text.empty() ? e.label : e.text, 120); if (f.selector.empty()) f.selector = e.selector;
        }
        SJ::Value notes = SJ::Value::Arr();
        for (const auto& n : turn.notes.Final(endWhy, elementIds, resolved, elementWhy)) {
            if (answeredOnly && n.byEnd && std::any_of(turn.elements.begin(), turn.elements.end(), [&](const auto& e) { return e.annId == n.id; })) continue;   // §7.1: only answered
            SJ::Value o = SJ::Value::Obj(); o.Set("id", Str(n.id)); o.Set("state", Str(std::string(ChatTools::NoteStateName(n.state))));
            if (failedEnd && n.byEnd) o.Set("end", Str(std::string("failed")));   // §7.5: « non traitée · l'agent n'a pas pu terminer… »
            if (!n.reason.empty()) o.Set("reason", Str(n.reason));
            if (const auto it = annotationNotes.find(n.id); it != annotationNotes.end() && !it->second.empty()) o.Set("note", Str(ChatPrompt::OneLine(it->second, 200)));
            if (const auto it = annotationTargets.find(n.id); it != annotationTargets.end() && !it->second.name.empty()) o.Set("name", Str(it->second.name));
            notes.Push(std::move(o));
        }
        if (!notes.items.empty()) m.Set("notesDone", std::move(notes));
    }
    Keep("turn.end", m); Send("turn.end", std::move(m));
    if (failed) { if (!turn.problem.title.empty()) SendError(turn.problem, ""); else ShowTurnFailure(turn.failure, agentId, turn.id); }
    if (done && !resolved) Diag(std::wstring(L"the turn changed nothing: its annotation is given back, not resolved (") + (outcome == ChatOptions::AnnotationEnd::Planned ? L"a plan" : L"no file changed") + L")");   // i18n-exempt: log detail
    CloseAnnotations(turn.elements, resolved, resolved ? (LastParagraph(turn.summaryText).empty() ? U8(TRF(chat_resolve_default, AgentShort(agentId))) : LastParagraph(turn.summaryText))
                                               : U8(outcome == ChatOptions::AnnotationEnd::Planned ? std::wstring(TR(chat_release_planned)) : outcome == ChatOptions::AnnotationEnd::Unchanged ? std::wstring(TR(chat_release_unchanged))
                                                    : outcome == ChatOptions::AnnotationEnd::Stopped ? std::wstring(TR(chat_release_stopped)) : std::wstring(TR(chat_release_failed))));
    Diag(L"turn " + W(turn.id) + L" ended: " + W(stopReason) + L" in " + Ann::Ms(ms) + L" ms" + (summary ? L", " + std::to_wstring(summary->changes.size()) + L" file(s) changed (+" + std::to_wstring(summary->additions) + L" -" + std::to_wstring(summary->deletions) + L")" : L", no snapshot"));
    FillTurnHeader();   // D6: kept with the turn (given back after a reload, in the history)
    const std::string markSelector = turn.markSelector; turnNavStamp = turn.navStamp;
    turn = Turn{}; doneMarkSelector = changed && done ? markSelector : std::string();
    GiveOwedChoices();   // M / E3: chosen aside while this turn ran
    SendState(); SyncChromeBits(); SaveConvo();
    {   SJ::Value p = SJ::Value::Obj(); p.Set("active", SJ::Value::Bool(picking && Open() && !Ann::s.paused)); Send("pick.state", std::move(p)); }
    {   std::vector<std::string> paths; if (summary) for (const auto& c : summary->changes) paths.push_back(c.path);
        AfterTurnPage(paths); }   // R36: the transition picks its way from the files changed
    void CheckFolderMatchesPage(); CheckFolderMatchesPage();   // the page's files must be in the folder the agent worked in (else the card says it)
    ArmAgentIdle();
    if (auto next = std::move(afterTurn)) { afterTurn = nullptr; next(); }
    ProcessQueue();
}
void FinishTurn(const std::string& stopReason) {
    if (!turn.active || turn.ending) return;
    turn.ending = true; CloseThought(); waitingPermissions.clear();
    if (!turn.planPermission.empty()) turn.planPermission.clear();
    if (!turn.snapshot) { CompleteTurn(stopReason, nullptr); return; }
    struct Out { CS::Result r; CS::TurnSummary summary; CS::ScanStats stats; std::vector<std::pair<std::string, CS::FileDiff>> diffs; };
    auto out = std::make_shared<Out>(); auto store = Snapshots(); auto agentFiles = std::make_shared<std::vector<std::string>>(turn.agentFiles);
    Ann::Run([out, store, agentFiles] {
            for (int attempt = 0; attempt < 5; ++attempt) { out->r = store->EndTurn(&out->summary, &out->stats, agentFiles.get()); if (out->r.status != CS::Status::Busy) break; Sleep(200); }
            if (out->r.ok() && !out->summary.checkpointId.empty())   // the first files' diffs travel with the turn's end (the others on demand)
                for (const auto& c : out->summary.changes) { if (out->diffs.size() >= 6) break; CS::FileDiff d; if (!c.binary && store->Diff(c.path, out->summary.checkpointId, &d, 64 * 1024).ok()) out->diffs.emplace_back(c.path, std::move(d)); }
        },
             [out, stopReason] {
                 Diag(L"snapshot after the turn: " + W(CS::StatusName(out->r.status)) + L", " + Ann::Ms(out->stats.milliseconds) + L" ms" + (out->r.detail.empty() ? L"" : L" — " + W(out->r.detail)));
                 if (!turn.active) return;
                 CompleteTurn(stopReason, out->r.ok() ? &out->summary : nullptr, &out->diffs);
             });
}
void StopTurn() {
    if (!turn.active) return;
    // M1 (review R): an agent that does not answer « cancel » — a second « Arrêter », or 5 s, ends the turn anyway
    if (turn.cancelled) { if (post) KillTimer(post, StopTimer); DisposeSession(L"stop not answered (second stop)"); if (turn.active) FinishTurn("cancelled"); return; }   // i18n-exempt: log reason
    if (post) SetTimer(post, StopTimer, 5000, nullptr);
    turn.cancelled = true;
    if (turn.promptSent && session) session->Cancel();          // -> TurnEnded{cancelled}
    else if (!sessionReady && !sessionStarting && !preparing) FinishTurn("cancelled");
    else if (sessionStarting || preparing) { afterReady = nullptr; if (prepareCancel) *prepareCancel = true; FinishTurn("cancelled"); }
    else if (turn.modeWait) FinishTurn("cancelled");   // SEC-13: held for the mode, never sent
    // else: the snapshot is being taken; BeginSnapshotThenPrompt ends the turn
}
void ProcessQueue() {
    if (!turn.active && queue.empty()) TakeShownAside();   // C2: nothing waits — the conversation shown becomes the engine's
    if (turn.active || queue.empty()) { SendQueue(); return; }
    if (queueHeldForAgent) { SendQueue(); return; }   // « Ton agent »: the agent stopped (ShowTurnFailure) — they wait for it
    // Mode Commentaire: the next message may belong to another element's conversation — it becomes the engine's first
    if (const std::string c = queue.front().convId; !c.empty() && c != convo.data.head.id && !SwitchEngineTo(c)) { queue.pop_front(); ProcessQueue(); return; }
    Queued q = std::move(queue.front()); queue.pop_front(); SendQueue(); RefreshWaitStrip();
    AttachQueuedAnchor(q);   // queue #63: queued before its element was ready — its element (image, source) joins it now
    StartTurn(q.text, q.elements, q.attachments);
}

// ---------------------------------------------------------------- undo (contract C)
// QC chat 6 (and 13, 14): why an undo or a « Revenir » did not go through, in words the person can act on — its kind, the
// first file concerned (its NAME only: no path on screen) and the store's technical words (cleaned: the tooltip of 13 / 14,
// the log). A file held open or read-only is not « changed since » (the store refuses it before touching anything: InUse).
struct UndoWhy { std::string kind, file, detail; };
UndoWhy UndoWhyOf(const CS::Result& r) {
    UndoWhy w; const auto name = [](const std::string& p) { const auto at = p.find_last_of("/\\"); return at == std::string::npos ? p : p.substr(at + 1); };
    const auto first = [&](CS::ConflictReason why) -> const CS::Conflict* { for (const auto& c : r.conflicts) if (c.reason == why) return &c; return nullptr; };
    switch (r.status) {
    case CS::Status::Conflict:
        if (const auto* c = first(CS::ConflictReason::InUse)) { w.kind = "locked"; w.file = name(c->path); w.detail = std::string(CS::ConflictReasonName(c->reason)) + " · " + c->path; }
        else if (const auto* l = first(CS::ConflictReason::SnapshotLost)) { w.kind = "damaged"; w.file = name(l->path); w.detail = std::string(CS::ConflictReasonName(l->reason)) + " · " + l->path; }
        else { w.kind = "conflict"; if (!r.conflicts.empty()) { w.file = name(r.conflicts.front().path); w.detail = std::string(CS::ConflictReasonName(r.conflicts.front().reason)) + " · " + r.conflicts.front().path; } }
        break;
    case CS::Status::Partial: w.kind = "partial"; if (!r.failed.empty()) w.file = name(r.failed.front()); break;   // the others went back: the turns are undone
    case CS::Status::NotFound: case CS::Status::AlreadyUndone: w.kind = "gone"; break;
    case CS::Status::TurnOpen: w.kind = "busy"; break;
    case CS::Status::Busy: w.kind = "storeBusy"; break;
    case CS::Status::Corrupt: w.kind = "damaged"; break;
    default: w.kind = "store"; break;   // IoError, NoProject, InvalidProject: Browser's own copies could not be read or written
    }
    if (w.detail.empty()) w.detail = r.detail;
    w.detail = ChatReason::Clean(w.detail, ThisUserName(), 200);   // never a user's folder, a secret, markup
    return w;
}
// The sentence of « Tout annuler » for each kind: the cause, then what to do (the Revenir surfaces word their own, 13 / 14)
std::wstring UndoSentence(const UndoWhy& w) {
    const std::wstring f = W(w.file);
    if (w.kind == "locked") return TRF(chat_undo_locked, f);
    if (w.kind == "damaged") return TR(chat_undo_damaged);
    if (w.kind == "partial") return TRF(chat_undo_partial, f);
    if (w.kind == "gone") return TR(chat_undo_gone);
    if (w.kind == "busy") return TR(chat_undo_busy);
    if (w.kind == "storeBusy") return TR(chat_undo_store_busy);
    if (w.kind == "conflict") return TR(chat_undo_conflict);
    return TR(chat_err_undo);
}
void SendUndoFailed(const std::string& panelTurn, const UndoWhy& w, const CS::Result* r) {
    SJ::Value m = SJ::Value::Obj(); m.Set("turnId", Str(panelTurn)); m.Set("ok", SJ::Value::Bool(false));
    if (w.kind == "conflict" && r) { SJ::Value cs = SJ::Value::Arr(); for (const auto& c : r->conflicts) { if (cs.items.size() >= 30) break; cs.Push(Str(c.path)); } m.Set("conflicts", std::move(cs)); }
    m.Set("message", Str(UndoSentence(w))); m.Set("why", Str(w.kind));
    if (!w.file.empty()) m.Set("file", Str(w.file));
    if (!w.detail.empty()) m.Set("detail", Str(w.detail));
    Send("turn.undone", std::move(m));
}
// `once` (an edit's restore, a « Revenir »): a failure is answered once, to the turn that asked — a partial restore names
// the turns it did undo, which may not hold that turn, and the panel shows the failure in its editor or its question.
// `then` (an edit's resend): told this undo's own result — the review of 18 Dec: never a global one another undo's refusal
// could take (the files back, the message never resent)
void Undo(const std::string& panelTurn, const std::string& checkpoint, bool once = false, std::function<void(bool)> then = nullptr) {
    auto fail = [&](const char* kind) { UndoWhy w; w.kind = kind; Diag(L"undo refused: " + W(std::string(kind))); SendUndoFailed(panelTurn, w, nullptr); if (then) then(false); };   // i18n-exempt: log detail
    if (turn.active) { fail("busy"); return; }
    if (folder.empty()) { fail("gone"); return; }
    std::string snapshotTurn; if (checkpoint.empty()) { auto it = snapshotOfTurn.find(panelTurn); if (it == snapshotOfTurn.end()) { fail("gone"); return; } snapshotTurn = it->second; }
    auto out = std::make_shared<CS::Result>(); auto store = Snapshots(); const std::wstring dir = folder;
    Ann::Run([out, store, dir, snapshotTurn, checkpoint] {
            *out = store->Open(dir); if (out->status != CS::Status::Ok && out->status != CS::Status::Conflict) return;
            *out = checkpoint.empty() ? store->UndoTurn(snapshotTurn) : store->Restore(checkpoint);
        },
        [out, panelTurn, checkpoint, once, then] {
            Diag(std::wstring(checkpoint.empty() ? L"undo turn: " : L"restore checkpoint: ") + W(CS::StatusName(out->status)) + L", " + std::to_wstring(out->restored.size()) + L" file(s) put back" + (out->detail.empty() ? L"" : L" — " + W(out->detail)));
            // every panel turn whose snapshot turn was undone
            std::vector<std::string> turns; for (const auto& id : out->undoneTurns) for (const auto& p : snapshotOfTurn) if (p.second == id) turns.push_back(p.first);
            if (turns.empty() && !panelTurn.empty()) turns.push_back(panelTurn);
            const bool ok = out->ok();
            const UndoWhy why = ok ? UndoWhy{} : UndoWhyOf(*out);
            if (!ok && once) turns.assign(1, panelTurn);
            for (const auto& t : turns) {
                if (!ok) { SendUndoFailed(t, why, out.get()); continue; }   // QC chat 6: its cause and what to do
                SJ::Value m = SJ::Value::Obj(); m.Set("turnId", Str(t)); m.Set("ok", SJ::Value::Bool(ok));
                for (auto& item : convo.data.items) { const auto* ty = item.Get("type"); const auto* id = item.Get("turnId"); if (ty && ty->string == "turn.end" && id && id->string == t) { item.Set("undoable", SJ::Value::Bool(false)); item.Set("undone", SJ::Value::Bool(true)); } }
                Send("turn.undone", std::move(m));
            }
            if (ok) { SaveConvo(); doneMarkSelector.clear(); ApplyMark("clear", ""); if (auto t = ChatTab()) turnNavStamp = t->navStamp; AfterTurnPage(out->restored); }
            if (then) then(ok);
        });
}
// M7 (review R): the checkpoint of a turn of the conversation SHOWN — aside, its own turns (their ids are the engine's too)
std::string CheckpointOf(const std::string& turnId) {
    if (!aside.on) { const auto it = checkpointOfTurn.find(turnId); return it == checkpointOfTurn.end() ? std::string() : it->second; }
    for (const auto& item : aside.c.data.items) { const auto* ty = item.Get("type"); const auto* id = item.Get("turnId"); const auto* cp = item.Get("checkpointId");
        if (ty && ty->IsString() && ty->string == "turn.end" && id && id->IsString() && id->string == turnId && cp && cp->IsString()) return cp->string; }
    return "";
}
void ViewChanges(const std::string& panelTurn, const std::string& path) {
    const std::string cpId = CheckpointOf(panelTurn); if (cpId.empty() || folder.empty()) return;   // M7: of the conversation shown
    std::vector<std::string> files;
    if (!path.empty()) files.push_back(path);
    else for (const auto& item : ShownItems()) { const auto* ty = item.Get("type"); const auto* id = item.Get("turnId"); const auto* ch = item.Get("changes");
        if (ty && ty->string == "turn.end" && id && id->string == panelTurn && ch && ch->IsArray()) for (const auto& c : ch->items) if (const auto* p = c.Get("path"); p && p->IsString() && files.size() < 20) files.push_back(p->string); }
    if (files.empty()) return;
    struct Out { std::vector<std::pair<std::string, CS::FileDiff>> diffs; }; auto out = std::make_shared<Out>(); auto store = Snapshots(); const std::wstring dir = folder; const std::string checkpoint = cpId;
    Ann::Run([out, store, dir, files, checkpoint] {
            if (!store->HasProject()) store->Open(dir);
            for (const auto& f : files) { CS::FileDiff d; if (store->Diff(f, checkpoint, &d, 96 * 1024).ok()) out->diffs.emplace_back(f, std::move(d)); }
        },
        [out, panelTurn] {
            SJ::Value arr = SJ::Value::Arr(); for (const auto& d : out->diffs) arr.Push(DiffJson(d.first, d.second));
            SJ::Value m = SJ::Value::Obj(); m.Set("turnId", Str(panelTurn)); m.Set("diffs", std::move(arr)); Send("changes.diff", std::move(m));
        });
}

} // namespace Chat

// « Ton agent » (design/ton-agent-interface.md): the agents' status starts with the browser, its work stops with it.
void ChatAgentsStartup() { Chat::EnsureAgentStatus(); }
void ChatAgentsShutdown() { AgentStatus::Shutdown(); }
