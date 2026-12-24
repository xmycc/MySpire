#include "cli/CliApp.h"
#include "core/model/ContentDatabase.h"
#include "core/model/DamageCalculator.h"
#include "core/model/EventModel.h"
#include "core/model/SaveManager.h"
#include "core/model/ShopModel.h"
#include "core/multiplayer/CoopAuthority.h"
#include "core/multiplayer/CoopCoordinator.h"
#include "core/multiplayer/RunStateSnapshot.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <iostream>
#include <mutex>
#include <sstream>
#include <thread>

namespace spire {

namespace {

std::string toLowerCopy(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

std::string trimCopy(const std::string& s) {
    std::size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    std::size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string stripCommentPreservingIds(const std::string& line) {
    bool inQuote = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char ch = line[i];
        if (ch == '"') {
            inQuote = !inQuote;
            continue;
        }
        if (!inQuote && ch == '#') {
            const bool atStart = (i == 0 || std::isspace(static_cast<unsigned char>(line[i - 1])));
            const bool nextIsDigit = (i + 1 < line.size() && std::isdigit(static_cast<unsigned char>(line[i + 1])));
            if (atStart && !nextIsDigit) {
                return line.substr(0, i);
            }
        }
    }
    return line;
}

std::vector<std::string> splitCommands(const std::string& line) {
    std::vector<std::string> out;
    std::string cur;
    bool inQuote = false;
    for (char ch : line) {
        if (ch == '"') {
            inQuote = !inQuote;
            cur.push_back(ch);
        } else if (ch == ';' && !inQuote) {
            std::string t = trimCopy(cur);
            if (!t.empty()) out.push_back(std::move(t));
            cur.clear();
        } else {
            cur.push_back(ch);
        }
    }
    std::string t = trimCopy(cur);
    if (!t.empty()) out.push_back(std::move(t));
    return out;
}

std::vector<std::string> tokenize(const std::string& cmd) {
    std::vector<std::string> tok;
    std::size_t i = 0;
    while (i < cmd.size()) {
        while (i < cmd.size() && std::isspace(static_cast<unsigned char>(cmd[i]))) ++i;
        if (i >= cmd.size()) break;
        if (cmd[i] == '"') {
            ++i;
            std::string s;
            while (i < cmd.size() && cmd[i] != '"') {
                s.push_back(cmd[i++]);
            }
            if (i < cmd.size() && cmd[i] == '"') ++i;
            tok.push_back(std::move(s));
        } else {
            std::string s;
            while (i < cmd.size() && !std::isspace(static_cast<unsigned char>(cmd[i]))) {
                s.push_back(cmd[i++]);
            }
            tok.push_back(std::move(s));
        }
    }
    return tok;
}

bool parseU64(const std::string& s, std::uint64_t& out) {
    if (s.empty()) return false;
    std::size_t pos = 0;
    try {
        out = std::stoull(s, &pos, 10);
        return pos == s.size();
    } catch (...) {
        return false;
    }
}

bool parseInt(const std::string& s, int& out) {
    if (s.empty()) return false;
    std::size_t pos = 0;
    try {
        long v = std::stol(s, &pos, 10);
        if (pos != s.size()) return false;
        out = static_cast<int>(v);
        return true;
    } catch (...) {
        return false;
    }
}

bool parseHero(const std::string& s, CharacterClass& out) {
    const std::string k = toLowerCopy(s);
    if (k == "0" || k == "i" || k == "ironclad")    { out = CharacterClass::Ironclad; return true; }
    if (k == "1" || k == "s" || k == "silent")      { out = CharacterClass::Silent; return true; }
    if (k == "2" || k == "n" || k == "necro" || k == "necrobinder") { out = CharacterClass::Necrobinder; return true; }
    if (k == "3" || k == "r" || k == "regent")      { out = CharacterClass::Regent; return true; }
    return false;
}

const char* phaseCode(RunPhase p) noexcept {
    switch (p) {
        case RunPhase::MainMenu:         return "MENU";
        case RunPhase::NeowBlessing:     return "NEOW";
        case RunPhase::MapScreen:        return "MAP";
        case RunPhase::InCombat:         return "CMB";
        case RunPhase::PostCombatReward: return "RWD";
        case RunPhase::RestSite:         return "RST";
        case RunPhase::ShopScreen:       return "SHP";
        case RunPhase::TreasureRoom:     return "TRS";
        case RunPhase::EventRoom:        return "EVT";
        case RunPhase::Victory:          return "WIN";
        case RunPhase::Defeat:           return "LOSE";
    }
    return "?";
}

const char* combatPhaseCode(CombatPhase p) noexcept {
    switch (p) {
        case CombatPhase::WaitingForCardChoice: return "WC";
        case CombatPhase::PlayerInput:          return "PI";
        case CombatPhase::Victory:              return "V";
        case CombatPhase::Defeat:               return "D";
        default:                                return "EX";
    }
}

const char* roomCode(RoomType r) noexcept {
    switch (r) {
        case RoomType::Monster:  return "M";
        case RoomType::Elite:    return "E";
        case RoomType::Rest:     return "R";
        case RoomType::Shop:     return "$";
        case RoomType::Treasure: return "T";
        case RoomType::Event:    return "?";
        case RoomType::Boss:     return "B";
    }
    return "?";
}

const char* targetCode(TargetType t) noexcept {
    switch (t) {
        case TargetType::None:        return "N";
        case TargetType::SingleEnemy: return "E";
        case TargetType::AllEnemies:  return "AE";
        case TargetType::Self:        return "S";
        case TargetType::SingleAlly:  return "A";
        case TargetType::AllAllies:   return "AA";
    }
    return "?";
}

const char* cardTypeCode(CardType t) noexcept {
    switch (t) {
        case CardType::Attack: return "A";
        case CardType::Skill:  return "S";
        case CardType::Power:  return "P";
        case CardType::Status: return "ST";
        case CardType::Curse:  return "C";
    }
    return "?";
}

const char* choicePurposeCode(CardChoicePurpose p) noexcept {
    switch (p) {
        case CardChoicePurpose::DiscardFromHand:     return "disc";
        case CardChoicePurpose::ExhaustFromHand:     return "exh";
        case CardChoicePurpose::UpgradeInHand:       return "upg";
        case CardChoicePurpose::PutHandOnDrawTop:    return "h2top";
        case CardChoicePurpose::PutDiscardOnDrawTop: return "d2top";
    }
    return "pick";
}

std::string formatPowersCompact(const PowerCollection& pc) {
    if (pc.entries().empty()) return "";
    std::vector<std::pair<int, std::string>> items;
    items.reserve(pc.entries().size());
    for (const auto& kv : pc.entries()) {
        if (kv.second.amount == 0) continue;
        items.emplace_back(static_cast<int>(kv.first),
                           std::string(powerNameCn(kv.first)) + ":" + std::to_string(kv.second.amount));
    }
    std::sort(items.begin(), items.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::string out;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i > 0) out.push_back(',');
        out += items[i].second;
    }
    return out;
}

std::string formatIntentCompact(const Monster& m, const Player& p) {
    const auto& it = m.intent;
    auto dmgStr = [&]() {
        const int d = DamageCalculator::computeMonsterAttackDamage(it.baseDamage, m, p);
        std::string s = std::to_string(d);
        if (it.hitCount > 1) s += "x" + std::to_string(it.hitCount);
        return s;
    };
    switch (it.type) {
        case IntentType::Attack:       return "ATK" + dmgStr();
        case IntentType::AttackDefend: return "ATK" + dmgStr() + "+DEF" + std::to_string(it.blockGain);
        case IntentType::AttackDebuff: return "ATK" + dmgStr() + "+DEB(" + powerNameCn(it.debuffPower) + std::to_string(it.debuffAmount) + ")";
        case IntentType::AttackBuff:   return "ATK" + dmgStr() + "+BUF(" + powerNameCn(it.buffPower) + std::to_string(it.buffAmount) + ")";
        case IntentType::Defend:       return "DEF" + std::to_string(it.blockGain);
        case IntentType::DefendBuff:   return "DEF" + std::to_string(it.blockGain) + "+BUF";
        case IntentType::Buff:         return std::string("BUF(") + powerNameCn(it.buffPower) + std::to_string(it.buffAmount) + ")";
        case IntentType::Debuff:       return std::string("DEB(") + powerNameCn(it.debuffPower) + std::to_string(it.debuffAmount) + ")";
        case IntentType::StrongDebuff: return std::string("SDEB(") + powerNameCn(it.debuffPower) + std::to_string(it.debuffAmount) + ")";
        case IntentType::Sleep:        return "SLP";
        case IntentType::Escape:       return "ESC";
        case IntentType::Unknown:      return "?";
    }
    return "?";
}

std::string choiceDeckOp(const EventChoiceDef& ch) {
    if (ch.effect.rfind("upgrade_card", 0) == 0) return "upg";
    if (ch.effect.rfind("remove_card", 0) == 0 || ch.effect.rfind("pay_gold_remove", 0) == 0) return "rm";
    if (ch.effect.rfind("transform_card", 0) == 0) return "tr";
    return "";
}

std::string singleLine(std::string s) {
    for (char& ch : s) {
        if (ch == '\n' || ch == '\r') ch = ' ';
    }
    return s;
}

std::uint64_t defaultSeed() {
    return static_cast<std::uint64_t>(
               std::chrono::steady_clock::now().time_since_epoch().count()) &
           0xFFFFFFFFFFFFULL;
}

const char* lobbyPhaseCode(LobbyPhase p) noexcept {
    switch (p) {
        case LobbyPhase::Disconnected:    return "DC";
        case LobbyPhase::WaitingRoom:     return "WAIT";
        case LobbyPhase::CharacterSelect: return "CHAR";
        case LobbyPhase::InGame:          return "GAME";
    }
    return "?";
}

} // namespace

CliApp::CliApp(CliOptions opt) : opt_(std::move(opt)) {
    attachEventLogger();
}

CliApp::~CliApp() {
    if (net_) {
        net_->shutdown();
        net_.reset();
    }
}

void CliApp::attachEventLogger() {
    auto& bus = run_.bus();
    eventSubs_.push_back(bus.subscribe<TurnChangedEvent>([this](const TurnChangedEvent& ev) {
        if (!capturingEvents_) return;
        evLog_.push_back(std::string(ev.isPlayerTurn ? "turn=" : "eturn=") + std::to_string(ev.turnNumber));
    }));
    eventSubs_.push_back(bus.subscribe<DamageDealtEvent>([this](const DamageDealtEvent& ev) {
        if (!capturingEvents_) return;
        if (ev.targetIsPlayer) {
            evLog_.push_back("dmg:P" + std::to_string(ev.playerId.value()) + ":-" +
                             std::to_string(ev.amount) + "(b" + std::to_string(ev.blocked) + ")");
        } else {
            const int idx = monsterIndexByUid(ev.targetMonster);
            evLog_.push_back("dmg:E" + std::to_string(idx) + ":-" +
                             std::to_string(ev.amount) + "(b" + std::to_string(ev.blocked) + ")" +
                             (ev.killed ? "!" : ""));
        }
    }));
    eventSubs_.push_back(bus.subscribe<BlockGainedEvent>([this](const BlockGainedEvent& ev) {
        if (!capturingEvents_) return;
        if (ev.targetIsPlayer) {
            evLog_.push_back("blk:P" + std::to_string(ev.playerId.value()) + ":+" + std::to_string(ev.amount));
        } else {
            evLog_.push_back("blk:E" + std::to_string(monsterIndexByUid(ev.targetMonster)) + ":+" + std::to_string(ev.amount));
        }
    }));
    eventSubs_.push_back(bus.subscribe<HealedEvent>([this](const HealedEvent& ev) {
        if (!capturingEvents_) return;
        if (ev.targetIsPlayer) {
            evLog_.push_back("heal:P" + std::to_string(ev.playerId.value()) + ":+" + std::to_string(ev.amount));
        }
    }));
    eventSubs_.push_back(bus.subscribe<PowerChangedEvent>([this](const PowerChangedEvent& ev) {
        if (!capturingEvents_ || ev.delta == 0) return;
        const std::string tgt = ev.targetIsPlayer
                                    ? ("P" + std::to_string(ev.playerId.value()))
                                    : ("E" + std::to_string(monsterIndexByUid(ev.targetMonster)));
        evLog_.push_back("pw:" + tgt + ":" + powerNameCn(ev.power) + (ev.delta > 0 ? "+" : "") + std::to_string(ev.delta));
    }));
    eventSubs_.push_back(bus.subscribe<MonsterDiedEvent>([this](const MonsterDiedEvent& ev) {
        if (!capturingEvents_) return;
        evLog_.push_back("die:E" + std::to_string(monsterIndexByUid(ev.monsterUid)) + ":" + ev.monsterId);
    }));
    eventSubs_.push_back(bus.subscribe<MonsterSpawnedEvent>([this](const MonsterSpawnedEvent& ev) {
        if (!capturingEvents_) return;
        evLog_.push_back("spawn:E" + std::to_string(monsterIndexByUid(ev.monsterUid)));
    }));
    eventSubs_.push_back(bus.subscribe<CardDrawnEvent>([this](const CardDrawnEvent& ev) {
        if (!capturingEvents_ || ev.playerId != run_.localPlayerId()) return;
        evLog_.push_back("dr:" + ev.cardId + (ev.upgraded ? "+" : ""));
    }));
    eventSubs_.push_back(bus.subscribe<PlayerDownedEvent>([this](const PlayerDownedEvent& ev) {
        if (!capturingEvents_) return;
        evLog_.push_back("down:P" + std::to_string(ev.playerId.value()));
    }));
    eventSubs_.push_back(bus.subscribe<PlayerRevivedEvent>([this](const PlayerRevivedEvent& ev) {
        if (!capturingEvents_) return;
        evLog_.push_back("rev:P" + std::to_string(ev.playerId.value()) + ":" + std::to_string(ev.revivedHp));
    }));
    eventSubs_.push_back(bus.subscribe<CardChoiceRequestedEvent>([this](const CardChoiceRequestedEvent& ev) {
        if (!capturingEvents_ || ev.playerId != run_.localPlayerId()) return;
        evLog_.push_back("pick=" + std::to_string(ev.requiredCount));
    }));
}

void CliApp::logVisualEvents(const std::vector<NetVisualEvent>& events) {
    for (const auto& ev : events) {
        switch (ev.kind) {
            case NetVisualEventKind::TurnChanged:
                evLog_.push_back(std::string(ev.boolA ? "turn=" : "eturn=") + std::to_string(ev.intA));
                break;
            case NetVisualEventKind::DamageDealt:
                if (ev.boolA) {
                    evLog_.push_back("dmg:P" + std::to_string(ev.playerId.value()) + ":-" +
                                     std::to_string(ev.intA) + "(b" + std::to_string(ev.intB) + ")");
                } else {
                    evLog_.push_back("dmg:E" + std::to_string(monsterIndexByUid(ev.targetMonster)) + ":-" +
                                     std::to_string(ev.intA) + "(b" + std::to_string(ev.intB) + ")");
                }
                break;
            case NetVisualEventKind::BlockGained:
                if (ev.boolA) {
                    evLog_.push_back("blk:P" + std::to_string(ev.playerId.value()) + ":+" + std::to_string(ev.intA));
                } else {
                    evLog_.push_back("blk:E" + std::to_string(monsterIndexByUid(ev.targetMonster)) + ":+" + std::to_string(ev.intA));
                }
                break;
            case NetVisualEventKind::Healed:
                if (ev.boolA) {
                    evLog_.push_back("heal:P" + std::to_string(ev.playerId.value()) + ":+" + std::to_string(ev.intA));
                }
                break;
            case NetVisualEventKind::PowerChanged:
                if (ev.intB != 0) {
                    const std::string tgt = ev.boolA
                                                ? ("P" + std::to_string(ev.playerId.value()))
                                                : ("E" + std::to_string(monsterIndexByUid(ev.targetMonster)));
                    evLog_.push_back("pw:" + tgt + ":" + powerNameCn(static_cast<PowerId>(ev.intA)) +
                                     (ev.intB > 0 ? "+" : "") + std::to_string(ev.intB));
                }
                break;
            case NetVisualEventKind::MonsterDied:
                evLog_.push_back("die:E" + std::to_string(monsterIndexByUid(ev.targetMonster)) + ":" + ev.strA);
                break;
            case NetVisualEventKind::PlayerTurnReady:
                evLog_.push_back("rdy:P" + std::to_string(ev.playerId.value()) + ":" + (ev.boolA ? "1" : "0"));
                break;
            case NetVisualEventKind::PlayerDowned:
                evLog_.push_back("down:P" + std::to_string(ev.playerId.value()));
                break;
            case NetVisualEventKind::PlayerRevived:
                evLog_.push_back("rev:P" + std::to_string(ev.playerId.value()) + ":" + std::to_string(ev.intA));
                break;
            case NetVisualEventKind::CardChoiceRequested:
                if (ev.playerId == run_.localPlayerId()) evLog_.push_back("pick=" + std::to_string(ev.intA));
                break;
            case NetVisualEventKind::CombatEnded:
                evLog_.push_back(ev.boolA ? "end=WIN" : "end=LOSE");
                break;
            default:
                break;
        }
    }
}

void CliApp::emitEventLog(std::ostream& out) {
    if (evLog_.empty()) return;
    out << "EV";
    for (const auto& s : evLog_) {
        out << ' ' << s;
    }
    out << '\n';
    evLog_.clear();
}

void CliApp::flushSoloCombat() {
    auto* ce = run_.combat();
    if (!ce || run_.isMultiplayer()) return;
    if (!ce->actions().isIdle() && !ce->hasAnyPendingCardChoice()) {
        ce->flushActions();
    }
    if (ce->isCombatOver() && run_.phase() == RunPhase::InCombat) {
        run_.finishCombat(ce->isVictory());
    }
}

bool CliApp::pollMultiplayer(std::ostream* out) {
    if (!net_) return false;
    bool changed = false;

    StartRunPayload sp;
    if (net_->consumeStartRun(sp) && sp.valid) {
        pendingDeckPick_ = PendingDeckPick{};
        const SessionMode mode = net_->mode();
        const PlayerId localId = net_->localPlayerId();
        run_.startNewCoopRun(sp.seed, sp.members, mode, localId);
        run_.setTransport(std::make_unique<SharedNetTransportAdapter>(net_));
        if (mode == SessionMode::CoopHost) {
            run_.bumpStateVersion();
            const auto initSnap = CoopAuthority::captureSnapshot(run_, true, 0, localId, {});
            net_->broadcastStateSnapshot(initSnap);
        } else if (mode == SessionMode::CoopClient) {
            net_->requestStateSync(0);
        }
        changed = true;
    }

    if (!run_.isMultiplayer()) return changed;

    if (!net_->isConnected()) {
        if (out) {
            *out << "ERR dc " << (net_->disconnectReason().empty() ? "disconnected" : net_->disconnectReason()) << '\n';
        }
        return changed;
    }

    if (net_->mode() == SessionMode::CoopHost) {
        for (PlayerId targetPid : net_->pollSyncRequests()) {
            if (!targetPid.isValid()) continue;
            const auto fullSnap = CoopAuthority::captureSnapshot(run_, true, 0, PlayerId::invalid(), {});
            net_->sendStateSnapshotTo(targetPid, fullSnap);
        }
        for (const auto& cmd : net_->pollIncomingCommands()) {
            AuthoritativeCommandResult res = CoopAuthority::executeCommand(run_, cmd);
            if (!res.applied) {
                CommandRejection rej;
                rej.clientReqId = cmd.clientReqId;
                rej.actorId = cmd.actorId;
                rej.reason = res.rejectReason.empty() ? "rejected" : res.rejectReason;
                rej.currentStateVersion = run_.stateVersion();
                net_->sendCommandRejection(rej);
                continue;
            }
            changed = true;
            net_->broadcastStateSnapshot(res.snapshot);
            logVisualEvents(res.snapshot.visualEvents);
        }
        for (const auto& rej : net_->pollCommandRejections()) {
            if (out) *out << "ERR " << rej.reason << '\n';
        }
    } else if (net_->mode() == SessionMode::CoopClient) {
        for (const auto& rej : net_->pollCommandRejections()) {
            if (out) *out << "ERR " << rej.reason << '\n';
        }
        for (const auto& env : net_->pollIncomingSnapshots()) {
            if (run_.stateVersion() > 0 && env.stateVersion <= run_.stateVersion()) continue;
            if (env.mapVersion != run_.mapVersion() && env.mapJson.empty()) {
                net_->requestStateSync(run_.stateVersion());
                break;
            }
            if (RunStateSnapshot::applySnapshot(run_, env)) {
                changed = true;
                logVisualEvents(env.visualEvents);
            }
        }
    }

    if (out && !evLog_.empty()) {
        emitEventLog(*out);
    }
    return changed;
}

bool CliApp::dispatchGameCommand(GameCommand cmd, std::ostream& out) {
    if (!run_.isMultiplayer() || !net_) {
        cmd.actorId = run_.localPlayerId();
        evLog_.clear();
        capturingEvents_ = true;
        std::string reason;
        const bool ok = CommandDispatcher::apply(run_, cmd, &reason);
        if (ok) flushSoloCombat();
        capturingEvents_ = false;
        emitEventLog(out);
        if (ok) {
            out << "OK\n";
        } else {
            out << "ERR " << (reason.empty() ? "failed" : reason) << '\n';
        }
        return ok;
    }

    cmd.clientReqId = ++nextClientReqId_;
    cmd.actorId = net_->localPlayerId();
    evLog_.clear();
    if (!net_->sendCommand(cmd)) {
        out << "ERR send_failed\n";
        return false;
    }
    pollMultiplayer(&out);
    out << "OK req=" << cmd.clientReqId << '\n';
    return true;
}

int CliApp::monsterIndexByUid(MonsterInstanceId uid) const {
    const auto* ce = run_.combat();
    if (!ce) return -1;
    const auto& ms = ce->monsters();
    for (std::size_t i = 0; i < ms.size(); ++i) {
        if (ms[i].uid == uid) return static_cast<int>(i);
    }
    return -1;
}

MonsterInstanceId CliApp::resolveMonsterTarget(const std::string& tok, bool* outOk) const {
    if (outOk) *outOk = false;
    const auto* ce = run_.combat();
    if (!ce) return MonsterInstanceId::invalid();
    if (tok.empty()) {
        MonsterInstanceId sole;
        int alive = 0;
        for (const auto& m : ce->monsters()) {
            if (m.isAlive()) { sole = m.uid; ++alive; }
        }
        if (alive == 1) {
            if (outOk) *outOk = true;
            return sole;
        }
        return MonsterInstanceId::invalid();
    }
    if (tok[0] == '#') {
        std::uint64_t u = 0;
        if (parseU64(tok.substr(1), u)) {
            MonsterInstanceId id(static_cast<std::uint32_t>(u));
            if (ce->findMonster(id)) {
                if (outOk) *outOk = true;
                return id;
            }
        }
        return MonsterInstanceId::invalid();
    }
    int idx = -1;
    if (parseInt(tok, idx) && idx >= 0 && idx < static_cast<int>(ce->monsters().size())) {
        if (outOk) *outOk = true;
        return ce->monsters()[static_cast<std::size_t>(idx)].uid;
    }
    return MonsterInstanceId::invalid();
}

CardInstanceId CliApp::resolveHandCard(const std::string& tok, bool* outOk) const {
    if (outOk) *outOk = false;
    const auto* ce = run_.combat();
    if (!ce) return CardInstanceId::invalid();
    const auto& hand = ce->handOf(run_.localPlayerId());
    if (tok.empty()) return CardInstanceId::invalid();
    if (tok[0] == '#') {
        std::uint64_t u = 0;
        if (parseU64(tok.substr(1), u)) {
            CardInstanceId id(static_cast<std::uint32_t>(u));
            if (ce->findCardInHand(run_.localPlayerId(), id)) {
                if (outOk) *outOk = true;
                return id;
            }
        }
        return CardInstanceId::invalid();
    }
    int idx = -1;
    if (parseInt(tok, idx) && idx >= 0 && idx < static_cast<int>(hand.size())) {
        if (outOk) *outOk = true;
        return hand[static_cast<std::size_t>(idx)].uid;
    }
    return CardInstanceId::invalid();
}

CardInstanceId CliApp::resolveDeckCard(const std::string& tok, bool* outOk) const {
    if (outOk) *outOk = false;
    const auto& deck = run_.localDeck();
    if (tok.empty()) return CardInstanceId::invalid();
    if (tok[0] == '#') {
        std::uint64_t u = 0;
        if (parseU64(tok.substr(1), u)) {
            CardInstanceId id(static_cast<std::uint32_t>(u));
            if (run_.findPlayerDeckCard(run_.localPlayerId(), id)) {
                if (outOk) *outOk = true;
                return id;
            }
        }
        return CardInstanceId::invalid();
    }
    int idx = -1;
    if (parseInt(tok, idx) && idx >= 0 && idx < static_cast<int>(deck.size())) {
        if (outOk) *outOk = true;
        return deck[static_cast<std::size_t>(idx)].uid;
    }
    return CardInstanceId::invalid();
}

void CliApp::dumpLobbyState(std::ostream& out) const {
    if (!net_) return;
    const LobbyState st = net_->lobbyState();
    out << "MP ph=" << lobbyPhaseCode(st.phase) << " lv=" << st.lobbyVersion
        << " me=P" << net_->localPlayerId().value()
        << " seed=" << st.seed;
    if (!st.roomCode.empty()) out << " code=" << st.roomCode;
    else out << " port=" << st.port;
    out << " |";
    for (const auto& m : st.members) {
        out << " P" << m.playerId.value() << ':' << m.displayName
            << '(' << characterClassKey(m.heroClass) << ','
            << (!m.connected ? "DC" : (m.ready ? "R" : "-")) << ')';
    }
    out << '\n';
}

void CliApp::dumpPendingDeckPick(std::ostream& out) const {
    if (!pendingDeckPick_.active) return;
    const auto& deck = run_.localDeck();
    out << "PICK_DECK op=" << pendingDeckPick_.op << " |";
    for (std::size_t i = 0; i < deck.size(); ++i) {
        const auto& c = deck[i];
        out << ' ' << i << ':' << c.defId << (c.upgraded ? "+" : "") << '(' << c.cost() << ')';
    }
    out << '\n';
}

void CliApp::dumpState(std::ostream& out) const {
    if (net_ && net_->isConnected() && !run_.isMultiplayer()) {
        dumpLobbyState(out);
        return;
    }

    const RunPhase ph = run_.phase();
    const PlayerId myId = run_.localPlayerId();
    const Player& p = run_.localPlayer();

    out << "S ph=" << phaseCode(ph)
        << " a=" << run_.currentAct()
        << " f=" << run_.currentFloor() << '/' << SpireMap::kBossFloor;
    if (run_.isMultiplayer()) {
        out << " v=" << run_.stateVersion();
    }
    out << " | P" << myId.value() << ' ' << characterClassKey(p.characterClass)
        << " hp=" << p.hp() << '/' << p.maxHp()
        << " b=" << p.block();
    if (ph == RunPhase::InCombat) {
        out << " e=" << p.energy << '/' << p.maxEnergy;
    }
    if (p.characterClass == CharacterClass::Regent || p.stars > 0) {
        out << " st=" << p.stars;
    }
    if (p.ostyHp > 0 || p.ostyMaxHp > 0) {
        out << " osty=" << p.ostyHp << '/' << p.ostyMaxHp;
    }
    out << " g=" << p.gold
        << " pot=" << p.potions.size() << '/' << p.maxPotionSlots
        << " rel=";
    for (std::size_t i = 0; i < p.relics.size(); ++i) {
        if (i > 0) out << ',';
        out << p.relics[i].defId;
        if (p.relics[i].counter >= 0) out << '(' << p.relics[i].counter << ')';
    }
    out << '\n';

    const auto* ce = run_.combat();
    if (run_.isMultiplayer()) {
        out << "PT";
        for (const Player* mp : run_.partyPlayers()) {
            if (!mp) continue;
            const char* tag = "-";
            if (!mp->isAlive()) tag = "D";
            else if (ph == RunPhase::InCombat && ce) {
                if (ce->hasPendingCardChoice(mp->uid)) tag = "W";
                else if (ce->isPlayerTurnReady(mp->uid)) tag = "R";
            } else {
                if (run_.isPlayerRoomReady(mp->uid)) tag = "R";
            }
            out << " P" << mp->uid.value() << ':' << mp->hp() << '/' << mp->maxHp()
                << 'b' << mp->block() << ':' << tag;
        }
        out << '\n';
    }

    switch (ph) {
        case RunPhase::InCombat: {
            if (!ce) break;
            out << "T=" << ce->turnNumber()
                << " st=" << combatPhaseCode(ce->phase())
                << " pile=" << ce->drawPileOf(myId).size() << '/'
                << ce->discardPileOf(myId).size() << '/'
                << ce->exhaustPileOf(myId).size()
                << " played=" << ce->cardsPlayedThisTurn(myId);
            const std::string ppw = formatPowersCompact(p.powers());
            if (!ppw.empty()) out << " pw=" << ppw;
            if (ce->isPlayerTurnForcedEnded(myId)) out << " lim=forced";
            else if (ce->isRestrictedByVelvetChoker(myId)) out << " lim=choker";
            else if (ce->isRestrictedByRinging(myId)) out << " lim=ringing";
            out << '\n';

            const auto& ms = ce->monsters();
            for (std::size_t i = 0; i < ms.size(); ++i) {
                const auto& m = ms[i];
                if (!m.isAlive()) continue;
                out << "E " << i << ':' << m.defId
                    << " hp=" << m.hp() << '/' << m.maxHp()
                    << " b=" << m.block()
                    << " int=" << formatIntentCompact(m, p);
                const std::string mpw = formatPowersCompact(m.powers());
                if (!mpw.empty()) out << " pw=" << mpw;
                out << '\n';
            }

            const Monster* firstLiving = nullptr;
            for (const auto& m : ms) {
                if (m.isAlive()) { firstLiving = &m; break; }
            }
            const auto& hand = ce->handOf(myId);
            out << "H";
            for (std::size_t i = 0; i < hand.size(); ++i) {
                const auto& c = hand[i];
                const int cost = ce->effectiveCardCostFor(p, c);
                const TargetType tgt = ce->effectiveCardTargetFor(p, c);
                const int d = ce->previewDamageFor(myId, c, firstLiving);
                const int b = ce->previewBlockFor(myId, c);
                out << ' ' << i << ':' << c.defId << (c.upgraded ? "+" : "") << '(';
                if (c.isXCost()) out << 'X';
                else out << cost;
                if (c.starCost() > 0) out << '+' << c.starCost() << '*';
                out << ',' << targetCode(tgt);
                if (d > 0) out << ",d" << d;
                if (b > 0) out << ",b" << b;
                out << ')';
                if (!ce->canSelectCardAs(myId, c.uid, nullptr)) out << '!';
            }
            out << '\n';

            if (!p.potions.empty()) {
                out << "POT";
                for (std::size_t i = 0; i < p.potions.size(); ++i) {
                    const auto* pd = ContentDatabase::instance().findPotion(p.potions[i].defId);
                    out << ' ' << i << ':' << p.potions[i].defId
                        << '(' << targetCode(pd ? pd->target : TargetType::Self) << ')';
                }
                out << '\n';
            }
            if (ce->hasPendingCardChoice(myId)) {
                const auto& req = ce->pendingCardChoiceOf(myId);
                out << "PICK n=" << req.requiredCount << " p=" << choicePurposeCode(req.purpose) << " |";
                for (std::size_t i = 0; i < req.candidates.size(); ++i) {
                    const auto& c = req.candidates[i];
                    out << ' ' << i << ':' << c.defId << (c.upgraded ? "+" : "") << '(' << c.cost() << ')';
                }
                out << '\n';
            }
            break;
        }
        case RunPhase::MapScreen: {
            out << "MAP a=" << run_.currentAct()
                << " boss=" << run_.map().actBossId
                << " cur=F" << run_.currentFloor()
                << " | NEXT";
            const auto reach = run_.map().reachableNextNodes(run_.currentNodeId());
            for (std::size_t i = 0; i < reach.size(); ++i) {
                const MapNode* n = run_.map().findNode(reach[i]);
                if (!n) continue;
                out << ' ' << i << ":#" << n->id.value()
                    << '(' << roomCode(n->type) << ",c" << n->col << ')';
            }
            out << '\n';
            if (run_.isMultiplayer()) {
                auto& votes = const_cast<RunState&>(run_).mapVote();
                out << "VOTES";
                for (const Player* mp : run_.partyPlayers()) {
                    if (!mp) continue;
                    auto it = votes.votes().find(mp->uid.value());
                    out << " P" << mp->uid.value() << ':';
                    if (it != votes.votes().end() && it->second.isValid()) out << '#' << it->second.value();
                    else out << '-';
                }
                out << '\n';
            }
            break;
        }
        case RunPhase::NeowBlessing:
        case RunPhase::EventRoom: {
            const EventDef* ev = run_.activeEvent();
            out << "EVT id=" << (ev ? ev->id : run_.activeEventId())
                << " t=" << singleLine(ev ? ev->title : "") << '\n';
            if (run_.hasPlayerResolvedEvent(myId)) {
                out << "DONE " << singleLine(run_.eventSummaryForPlayer(myId)) << '\n';
            } else if (ev) {
                for (std::size_t i = 0; i < ev->choices.size(); ++i) {
                    const auto& ch = ev->choices[i];
                    const bool ok = EventModel::isChoiceAvailableForPlayer(run_, myId, ch);
                    out << i << ':' << ch.id << (ok ? "" : "!") << ':' << singleLine(ch.label) << '\n';
                }
            }
            dumpPendingDeckPick(out);
            break;
        }
        case RunPhase::PostCombatReward: {
            const auto& rw = run_.pendingRewardsForPlayer(myId);
            out << "RWD";
            if (!run_.hasClaimedReward(myId, 0) && rw.gold > 0) out << " g=" << rw.gold;
            if (!run_.hasClaimedReward(myId, 1) && !rw.relicId.empty()) out << " r=" << rw.relicId;
            if (!run_.hasClaimedReward(myId, 2) && !rw.extraRelicId.empty()) out << " x=" << rw.extraRelicId;
            if (!run_.hasClaimedReward(myId, 3) && !rw.potionId.empty()) out << " p=" << rw.potionId;
            if (!run_.hasClaimedReward(myId, 4) && !rw.cardChoices.empty()) {
                out << " cards=";
                for (std::size_t i = 0; i < rw.cardChoices.size(); ++i) {
                    if (i > 0) out << ',';
                    out << i << ':' << rw.cardChoices[i].defId << (rw.cardChoices[i].upgraded ? "+" : "");
                }
            }
            if (run_.isMultiplayer()) {
                out << " rdy=" << run_.roomReadyCount() << '/' << run_.requiredRoomReadyCount();
            }
            out << '\n';
            break;
        }
        case RunPhase::RestSite: {
            out << "RST done=" << (run_.hasPlayerTakenRestAction(myId) ? 1 : 0)
                << " heal=+" << run_.restHealAmountForPlayer(myId);
            const std::string& sum = run_.restSummaryForPlayer(myId);
            if (!sum.empty()) out << " sum=" << singleLine(sum);
            out << '\n';
            dumpPendingDeckPick(out);
            break;
        }
        case RunPhase::ShopScreen: {
            const auto& sh = run_.shopForPlayer(myId);
            const int remCost = ShopModel::currentRemovalCostForPlayer(run_, myId);
            out << "SHP g=" << p.gold << " rem=" << (sh.removalUsedThisShop ? "used" : std::to_string(remCost)) << '\n';
            out << "SC";
            for (std::size_t i = 0; i < sh.cards.size(); ++i) {
                const auto& sc = sh.cards[i];
                if (sc.sold) continue;
                out << " c" << i << ':' << sc.card.defId << (sc.card.upgraded ? "+" : "")
                    << '@' << sc.price << (sc.onSale ? "*" : "");
            }
            out << '\n';
            out << "SR";
            for (std::size_t i = 0; i < sh.relics.size(); ++i) {
                const auto& sr = sh.relics[i];
                if (sr.sold) continue;
                out << " r" << i << ':' << sr.relicId << '@' << sr.price;
            }
            out << '\n';
            out << "SP";
            for (std::size_t i = 0; i < sh.potions.size(); ++i) {
                const auto& sp = sh.potions[i];
                if (sp.sold) continue;
                out << " p" << i << ':' << sp.potionId << '@' << sp.price;
            }
            out << '\n';
            dumpPendingDeckPick(out);
            break;
        }
        case RunPhase::TreasureRoom: {
            if (run_.isMultiplayer()) {
                auto& draft = const_cast<RunState&>(run_).treasureDraft();
                const auto& rw = run_.pendingRewardsForPlayer(myId);
                out << "TRS pool=";
                for (std::size_t i = 0; i < draft.offeredRelics().size(); ++i) {
                    if (i > 0) out << ' ';
                    const PlayerId owner = draft.ownerOfSlot(static_cast<int>(i));
                    out << i << ':' << draft.offeredRelics()[i] << '('
                        << (owner.isValid() ? ("P" + std::to_string(owner.value())) : "free") << ')';
                }
                if (!run_.hasClaimedReward(myId, 0) && rw.gold > 0) out << " g=" << rw.gold;
                out << " rdy=" << run_.roomReadyCount() << '/' << run_.requiredRoomReadyCount() << '\n';
            } else {
                out << "TRS opened=" << (run_.isTreasureOpened() ? 1 : 0) << '\n';
                if (run_.isTreasureOpened()) {
                    const auto& rw = run_.pendingRewardsForPlayer(myId);
                    out << "RWD";
                    if (!rw.goldClaimed && rw.gold > 0) out << " g=" << rw.gold;
                    if (!rw.relicClaimed && !rw.relicId.empty()) out << " r=" << rw.relicId;
                    if (!rw.potionClaimed && !rw.potionId.empty()) out << " p=" << rw.potionId;
                    out << '\n';
                }
            }
            break;
        }
        case RunPhase::Victory:
        case RunPhase::Defeat: {
            const auto& st = run_.stats();
            out << "END res=" << (ph == RunPhase::Victory ? "WIN" : "LOSE")
                << " a=" << run_.currentAct()
                << " f=" << run_.currentFloor()
                << " kill=" << st.monstersSlain << '/' << st.elitesSlain
                << " dmg=" << st.totalDamageDealt
                << " cards=" << st.cardsPlayed
                << " g=" << st.goldEarned << '\n';
            break;
        }
        case RunPhase::MainMenu:
            out << "MENU n [i|s|n|r] [seed] | l [path] | mp host|join|cloud\n";
            break;
    }
}

void CliApp::dumpHelp(std::ostream& out) const {
    out << "n [i|s|n|r|0-3] [seed] : new solo run\n"
        << "l [path] | w [path]    : load/save run\n"
        << "p <c> [t] [-a <pid>]   : play hand card (idx|#uid)\n"
        << "u <slot> [t] [-a <pid>]: use potion; u -d <slot> / rm <slot> discard\n"
        << "k <i...> | k -         : pick combat choice or pending deck pick\n"
        << "e [0|1]                : end turn (co-op toggle/set)\n"
        << "g <idx|#id|->          : go/vote map node\n"
        << "c <arg> [deckIdx]      : room action (evt idx|id, rwd g|r|x|p|idx|-|*, rst h|s|m <pid>, shp c<i>|r<i>|p<i>|d, trs o|idx)\n"
        << "f [0|1]                : forward/ready room\n"
        << "s | ls [d|dr|ds|ex|r|p|m|c] | cat <id> : state / lists / lookup\n"
        << "mp host|join|cloud|char|hero|rdy|start|poll|sync|dc\n"
        << "x | h | q              : abandon / help / quit\n";
}

void CliApp::dumpList(const std::string& what, std::ostream& out) const {
    std::string k = toLowerCopy(what);
    if (k.empty()) k = (run_.phase() == RunPhase::InCombat) ? "c" : "d";
    const PlayerId myId = run_.localPlayerId();
    const Player& p = run_.localPlayer();
    const auto* ce = run_.combat();

    auto dumpCards = [&](const std::vector<CardInstance>& cards, bool withDesc) {
        for (std::size_t i = 0; i < cards.size(); ++i) {
            const auto& c = cards[i];
            const auto* def = c.def();
            out << i << ":#" << c.uid.value() << ' ' << c.defId << (c.upgraded ? "+" : "")
                << ' ' << cardTypeCode(def ? def->type : CardType::Skill)
                << ' ' << (c.isXCost() ? std::string("X") : std::to_string(c.cost()));
            if (c.starCost() > 0) out << '+' << c.starCost() << '*';
            out << ' ' << (def ? def->name : c.defId);
            if (withDesc) {
                const int d = ce ? ce->previewDamageFor(myId, c, nullptr) : -1;
                const int b = ce ? ce->previewBlockFor(myId, c) : -1;
                out << " | " << singleLine(c.formatDescription(d, b));
            }
            out << '\n';
        }
    };

    if (k == "d" || k == "deck") {
        dumpCards(run_.localDeck(), true);
    } else if (k == "c" || k == "h" || k == "hand") {
        if (!ce) { out << "ERR no_combat\n"; return; }
        dumpCards(ce->handOf(myId), true);
    } else if (k == "dr" || k == "draw") {
        if (!ce) { out << "ERR no_combat\n"; return; }
        dumpCards(ce->drawPileOf(myId), false);
    } else if (k == "ds" || k == "discard") {
        if (!ce) { out << "ERR no_combat\n"; return; }
        dumpCards(ce->discardPileOf(myId), false);
    } else if (k == "ex" || k == "exhaust") {
        if (!ce) { out << "ERR no_combat\n"; return; }
        dumpCards(ce->exhaustPileOf(myId), false);
    } else if (k == "r" || k == "relic") {
        for (std::size_t i = 0; i < p.relics.size(); ++i) {
            const auto* rd = ContentDatabase::instance().findRelic(p.relics[i].defId);
            out << i << ':' << p.relics[i].defId;
            if (p.relics[i].counter >= 0) out << '(' << p.relics[i].counter << ')';
            out << ' ' << (rd ? rd->name : "") << " | " << singleLine(rd ? rd->desc : "") << '\n';
        }
    } else if (k == "p" || k == "pot") {
        for (std::size_t i = 0; i < p.potions.size(); ++i) {
            const auto* pd = ContentDatabase::instance().findPotion(p.potions[i].defId);
            out << i << ':' << p.potions[i].defId << ' ' << (pd ? pd->name : "")
                << " | " << singleLine(pd ? pd->desc : "") << '\n';
        }
    } else if (k == "m" || k == "map") {
        for (int fl = SpireMap::kBossFloor; fl >= 1; --fl) {
            const auto nodes = run_.map().nodesOnFloor(fl);
            if (nodes.empty()) continue;
            out << 'F' << fl << ':';
            for (const MapNode* n : nodes) {
                out << " #" << n->id.value() << roomCode(n->type) << (n->visited ? "*" : "")
                    << (n->id == run_.currentNodeId() ? "@" : "") << "->";
                for (std::size_t j = 0; j < n->nextNodes.size(); ++j) {
                    if (j > 0) out << ',';
                    out << n->nextNodes[j].value();
                }
            }
            out << '\n';
        }
    } else {
        out << "ERR ls [d|dr|ds|ex|r|p|m|c]\n";
    }
}

bool CliApp::dumpLookup(const std::string& defId, std::ostream& out) const {
    const auto& db = ContentDatabase::instance();
    if (const auto* c = db.findCard(defId)) {
        out << "CARD " << c->id << ' ' << c->name << " cls=" << c->cardClass
            << " t=" << cardTypeCode(c->type) << " tgt=" << targetCode(c->target)
            << " cost=" << (c->xCost ? std::string("X") : std::to_string(c->cost))
            << '/' << (c->xCost ? std::string("X") : std::to_string(c->upgradedCost))
            << " d=" << c->damage << '/' << c->upgradedDamage
            << " b=" << c->block << '/' << c->upgradedBlock
            << " m=" << c->magic << '/' << c->upgradedMagic
            << " | " << singleLine(c->desc) << '\n';
        return true;
    }
    if (const auto* m = db.findMonster(defId)) {
        out << "MON " << m->id << ' ' << m->name << " act=" << m->act
            << " hp=" << m->minHp << '-' << m->maxHp << " moves=" << m->moves.size() << '\n';
        return true;
    }
    if (const auto* r = db.findRelic(defId)) {
        out << "REL " << r->id << ' ' << r->name << " cls=" << r->relicClass
            << " | " << singleLine(r->desc) << '\n';
        return true;
    }
    if (const auto* pd = db.findPotion(defId)) {
        out << "POT " << pd->id << ' ' << pd->name << " tgt=" << targetCode(pd->target)
            << " val=" << pd->value << " | " << singleLine(pd->desc) << '\n';
        return true;
    }
    if (const auto* ev = db.findEvent(defId)) {
        out << "EVT " << ev->id << ' ' << ev->title << " act=" << ev->act
            << " ch=" << ev->choices.size() << '\n';
        return true;
    }
    out << "ERR not_found " << defId << '\n';
    return false;
}

bool CliApp::handleNew(const std::vector<std::string>& args, std::ostream& out) {
    CharacterClass cls = CharacterClass::Ironclad;
    std::uint64_t seed = defaultSeed();
    if (args.size() >= 2 && !parseHero(args[1], cls)) {
        out << "ERR bad_hero " << args[1] << '\n';
        return false;
    }
    if (args.size() >= 3 && !parseU64(args[2], seed)) {
        out << "ERR bad_seed " << args[2] << '\n';
        return false;
    }
    if (net_) {
        net_->shutdown();
        net_.reset();
    }
    pendingDeckPick_ = PendingDeckPick{};
    run_.startNewRun(seed, cls);
    out << "OK new " << characterClassKey(cls) << " seed=" << seed << '\n';
    return true;
}

bool CliApp::handleLoad(const std::vector<std::string>& args, std::ostream& out) {
    const std::string path = args.size() >= 2 ? args[1] : opt_.savePath;
    if (net_) {
        net_->shutdown();
        net_.reset();
    }
    std::string err;
    if (!SaveManager::loadFromFile(run_, path, &err)) {
        out << "ERR load " << (err.empty() ? path : err) << '\n';
        return false;
    }
    pendingDeckPick_ = PendingDeckPick{};
    run_.prepareLoadedRoom();
    flushSoloCombat();
    out << "OK load " << path << '\n';
    return true;
}

bool CliApp::handleSave(const std::vector<std::string>& args, std::ostream& out) {
    const std::string path = args.size() >= 2 ? args[1] : opt_.savePath;
    if (!SaveManager::saveToFile(run_, path)) {
        out << "ERR save " << path << '\n';
        return false;
    }
    out << "OK save " << path << '\n';
    return true;
}

bool CliApp::handlePlay(const std::vector<std::string>& args, std::ostream& out) {
    if (args.size() < 2) { out << "ERR usage: p <c> [t] [-a <pid>]\n"; return false; }
    const auto* ce = run_.combat();
    if (!ce) { out << "ERR no_combat\n"; return false; }

    bool cardOk = false;
    const CardInstanceId cid = resolveHandCard(args[1], &cardOk);
    if (!cardOk) { out << "ERR bad_card " << args[1] << '\n'; return false; }

    MonsterInstanceId targetM;
    PlayerId targetAlly = PlayerId::invalid();
    std::string monTok;
    for (std::size_t i = 2; i < args.size(); ++i) {
        if (args[i] == "-a" && i + 1 < args.size()) {
            std::uint64_t ap = 0;
            if (!parseU64(args[++i], ap)) { out << "ERR bad_ally\n"; return false; }
            targetAlly = PlayerId(static_cast<std::uint32_t>(ap));
        } else if (monTok.empty()) {
            monTok = args[i];
        }
    }
    const CardInstance* cptr = ce->findCardInHand(run_.localPlayerId(), cid);
    const TargetType ttype = cptr ? ce->effectiveCardTargetFor(run_.localPlayer(), *cptr) : TargetType::None;
    if (!monTok.empty()) {
        bool mOk = false;
        targetM = resolveMonsterTarget(monTok, &mOk);
        if (!mOk) { out << "ERR bad_target " << monTok << '\n'; return false; }
    } else if (ttype == TargetType::SingleEnemy) {
        bool mOk = false;
        targetM = resolveMonsterTarget("", &mOk);
        if (!mOk) { out << "ERR need_target\n"; return false; }
    }

    GameCommand cmd;
    cmd.type = CommandType::PlayCard;
    cmd.cardUid = cid;
    cmd.targetMonster = targetM;
    cmd.targetAlly = targetAlly;
    return dispatchGameCommand(cmd, out);
}

bool CliApp::handlePotion(const std::vector<std::string>& args, std::ostream& out) {
    if (args.size() < 2) { out << "ERR usage: u <slot> [t] [-a <pid>] | u -d <slot>\n"; return false; }
    if (args[1] == "-d" || args[1] == "--discard") {
        if (args.size() < 3) { out << "ERR usage: u -d <slot>\n"; return false; }
        int slot = -1;
        if (!parseInt(args[2], slot)) { out << "ERR bad_slot\n"; return false; }
        GameCommand cmd;
        cmd.type = CommandType::DiscardPotion;
        cmd.slotIndex = slot;
        return dispatchGameCommand(cmd, out);
    }
    int slot = -1;
    if (!parseInt(args[1], slot)) { out << "ERR bad_slot\n"; return false; }

    MonsterInstanceId targetM;
    PlayerId targetAlly = PlayerId::invalid();
    std::string monTok;
    for (std::size_t i = 2; i < args.size(); ++i) {
        if (args[i] == "-a" && i + 1 < args.size()) {
            std::uint64_t ap = 0;
            if (!parseU64(args[++i], ap)) { out << "ERR bad_ally\n"; return false; }
            targetAlly = PlayerId(static_cast<std::uint32_t>(ap));
        } else if (monTok.empty()) {
            monTok = args[i];
        }
    }
    const auto& pots = run_.localPlayer().potions;
    if (slot < 0 || slot >= static_cast<int>(pots.size())) { out << "ERR bad_slot\n"; return false; }
    const auto* pd = ContentDatabase::instance().findPotion(pots[static_cast<std::size_t>(slot)].defId);
    if (run_.combat()) {
        if (!monTok.empty()) {
            bool mOk = false;
            targetM = resolveMonsterTarget(monTok, &mOk);
            if (!mOk) { out << "ERR bad_target " << monTok << '\n'; return false; }
        } else if (pd && pd->target == TargetType::SingleEnemy) {
            bool mOk = false;
            targetM = resolveMonsterTarget("", &mOk);
            if (!mOk) { out << "ERR need_target\n"; return false; }
        }
    }
    GameCommand cmd;
    cmd.type = CommandType::UsePotion;
    cmd.slotIndex = slot;
    cmd.targetMonster = targetM;
    cmd.targetAlly = targetAlly;
    return dispatchGameCommand(cmd, out);
}

bool CliApp::handlePick(const std::vector<std::string>& args, std::ostream& out) {
    if (args.size() < 2) { out << "ERR usage: k <i...> | k -\n"; return false; }
    if (pendingDeckPick_.active) {
        if (args[1] == "-") {
            pendingDeckPick_ = PendingDeckPick{};
            out << "OK cancel\n";
            return true;
        }
        bool dOk = false;
        const CardInstanceId uid = resolveDeckCard(args[1], &dOk);
        if (!dOk) { out << "ERR bad_deck_card " << args[1] << '\n'; return false; }
        GameCommand cmd;
        cmd.cardUid = uid;
        if (pendingDeckPick_.isRest) {
            cmd.type = CommandType::RestSmith;
        } else if (pendingDeckPick_.isShop) {
            cmd.type = CommandType::ShopAction;
            cmd.choiceId = "remove_card";
        } else {
            cmd.type = pendingDeckPick_.isNeow ? CommandType::CompleteNeow : CommandType::VoteEventChoice;
            cmd.choiceId = pendingDeckPick_.choiceId;
        }
        pendingDeckPick_ = PendingDeckPick{};
        return dispatchGameCommand(cmd, out);
    }

    const auto* ce = run_.combat();
    if (!ce || !ce->hasPendingCardChoice(run_.localPlayerId())) {
        out << "ERR no_pick\n";
        return false;
    }
    const auto& req = ce->pendingCardChoiceOf(run_.localPlayerId());
    GameCommand cmd;
    cmd.type = CommandType::ResolveCardChoice;
    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string& tok = args[i];
        if (tok[0] == '#') {
            std::uint64_t u = 0;
            if (!parseU64(tok.substr(1), u)) { out << "ERR bad_pick\n"; return false; }
            cmd.chosenCardUids.push_back(CardInstanceId(static_cast<std::uint32_t>(u)));
        } else {
            int idx = -1;
            if (!parseInt(tok, idx) || idx < 0 || idx >= static_cast<int>(req.candidates.size())) {
                out << "ERR bad_pick " << tok << '\n';
                return false;
            }
            cmd.chosenCardUids.push_back(req.candidates[static_cast<std::size_t>(idx)].uid);
        }
    }
    return dispatchGameCommand(cmd, out);
}

bool CliApp::handleEndTurn(const std::vector<std::string>& args, std::ostream& out) {
    const auto* ce = run_.combat();
    if (!ce) { out << "ERR no_combat\n"; return false; }
    bool flag = true;
    if (run_.isMultiplayer()) {
        if (args.size() >= 2) {
            if (args[1] == "0") flag = false;
            else if (args[1] == "1") flag = true;
            else { out << "ERR usage: e [0|1]\n"; return false; }
        } else {
            flag = !ce->isPlayerTurnReady(run_.localPlayerId());
        }
    }
    GameCommand cmd;
    cmd.type = CommandType::SetTurnReady;
    cmd.readyFlag = flag;
    return dispatchGameCommand(cmd, out);
}

bool CliApp::handleGo(const std::vector<std::string>& args, std::ostream& out) {
    if (args.size() < 2) { out << "ERR usage: g <idx|#id|->\n"; return false; }
    if (run_.phase() != RunPhase::MapScreen) { out << "ERR not_map\n"; return false; }

    MapNodeId target;
    if (args[1] == "-") {
        if (!run_.isMultiplayer()) { out << "ERR solo_no_vote\n"; return false; }
    } else if (args[1][0] == '#') {
        std::uint64_t u = 0;
        if (!parseU64(args[1].substr(1), u)) { out << "ERR bad_node\n"; return false; }
        target = MapNodeId(static_cast<std::uint32_t>(u));
    } else {
        const auto reach = run_.map().reachableNextNodes(run_.currentNodeId());
        int idx = -1;
        if (!parseInt(args[1], idx) || idx < 0 || idx >= static_cast<int>(reach.size())) {
            out << "ERR bad_node " << args[1] << '\n';
            return false;
        }
        target = reach[static_cast<std::size_t>(idx)];
    }

    GameCommand cmd;
    cmd.type = run_.isMultiplayer() ? CommandType::VoteMapNode : CommandType::EnterMapNode;
    cmd.mapNodeId = target;
    return dispatchGameCommand(cmd, out);
}

bool CliApp::handleChoice(const std::vector<std::string>& args, std::ostream& out) {
    if (args.size() < 2) { out << "ERR usage: c <arg> [deckIdx]\n"; return false; }
    const RunPhase ph = run_.phase();
    const PlayerId myId = run_.localPlayerId();
    const std::string& arg = args[1];
    const std::string low = toLowerCopy(arg);

    if (ph == RunPhase::NeowBlessing || ph == RunPhase::EventRoom) {
        const EventDef* ev = run_.activeEvent();
        if (!ev) { out << "ERR no_event\n"; return false; }
        const EventChoiceDef* ch = nullptr;
        int idx = -1;
        if (parseInt(arg, idx) && idx >= 0 && idx < static_cast<int>(ev->choices.size())) {
            ch = &ev->choices[static_cast<std::size_t>(idx)];
        } else {
            for (const auto& c : ev->choices) {
                if (c.id == arg) { ch = &c; break; }
            }
        }
        if (!ch) { out << "ERR bad_choice " << arg << '\n'; return false; }
        if (!EventModel::isChoiceAvailableForPlayer(run_, myId, *ch)) {
            out << "ERR choice_unavailable\n";
            return false;
        }
        const std::string op = choiceDeckOp(*ch);
        GameCommand cmd;
        cmd.type = (ph == RunPhase::NeowBlessing) ? CommandType::CompleteNeow : CommandType::VoteEventChoice;
        cmd.choiceId = ch->id;
        if (!op.empty()) {
            if (args.size() >= 3) {
                bool dOk = false;
                cmd.cardUid = resolveDeckCard(args[2], &dOk);
                if (!dOk) { out << "ERR bad_deck_card " << args[2] << '\n'; return false; }
            } else {
                pendingDeckPick_ = PendingDeckPick{true, ph == RunPhase::NeowBlessing, false, false, ch->id, op};
                dumpPendingDeckPick(out);
                return true;
            }
        }
        return dispatchGameCommand(cmd, out);
    }

    if (ph == RunPhase::PostCombatReward || (ph == RunPhase::TreasureRoom && !run_.isMultiplayer())) {
        if (ph == RunPhase::TreasureRoom && !run_.isTreasureOpened()) {
            run_.setTreasureOpened(true);
            if (low == "o" || low == "open") {
                out << "OK opened\n";
                return true;
            }
        }
        if (low == "*") {
            const auto& rw = run_.pendingRewardsForPlayer(myId);
            bool any = false;
            auto tryClaim = [&](const char* kind, int flagIdx, bool avail) {
                if (!avail || run_.hasClaimedReward(myId, flagIdx)) return;
                GameCommand cmd;
                cmd.type = CommandType::ClaimReward;
                cmd.choiceId = kind;
                if (dispatchGameCommand(cmd, out)) any = true;
            };
            tryClaim("gold", 0, rw.gold > 0);
            tryClaim("relic", 1, !rw.relicId.empty());
            tryClaim("extra_relic", 2, !rw.extraRelicId.empty());
            const auto& pl = run_.localPlayer();
            if (!rw.potionId.empty() && static_cast<int>(pl.potions.size()) < pl.maxPotionSlots) {
                tryClaim("potion", 3, true);
            }
            if (!any) out << "OK none\n";
            return true;
        }
        GameCommand cmd;
        cmd.type = CommandType::ClaimReward;
        if (low == "g" || low == "gold") {
            cmd.choiceId = "gold";
        } else if (low == "r" || low == "relic") {
            cmd.choiceId = "relic";
        } else if (low == "x" || low == "extra") {
            cmd.choiceId = "extra_relic";
        } else if (low == "p" || low == "pot" || low == "potion") {
            cmd.choiceId = "potion";
        } else if (arg == "-") {
            cmd.choiceId = "card";
            cmd.slotIndex = -1;
        } else {
            int slot = -1;
            if (!parseInt(arg, slot)) { out << "ERR usage: c g|r|x|p|<cardIdx>|-|*\n"; return false; }
            cmd.choiceId = "card";
            cmd.slotIndex = slot;
        }
        return dispatchGameCommand(cmd, out);
    }

    if (ph == RunPhase::TreasureRoom && run_.isMultiplayer()) {
        if (low == "g" || low == "gold") {
            GameCommand cmd;
            cmd.type = CommandType::ClaimReward;
            cmd.choiceId = "gold";
            return dispatchGameCommand(cmd, out);
        }
        int slot = -1;
        if (!parseInt(arg, slot)) { out << "ERR usage: c <slotIdx>|g\n"; return false; }
        GameCommand cmd;
        cmd.type = CommandType::TreasurePickRelic;
        cmd.slotIndex = slot;
        return dispatchGameCommand(cmd, out);
    }

    if (ph == RunPhase::RestSite) {
        if (low == "h" || low == "heal") {
            GameCommand cmd;
            cmd.type = CommandType::RestHeal;
            return dispatchGameCommand(cmd, out);
        }
        if (low == "s" || low == "smith") {
            if (args.size() >= 3) {
                bool dOk = false;
                const CardInstanceId uid = resolveDeckCard(args[2], &dOk);
                if (!dOk) { out << "ERR bad_deck_card " << args[2] << '\n'; return false; }
                GameCommand cmd;
                cmd.type = CommandType::RestSmith;
                cmd.cardUid = uid;
                return dispatchGameCommand(cmd, out);
            }
            pendingDeckPick_ = PendingDeckPick{true, false, true, false, "", "upg"};
            dumpPendingDeckPick(out);
            return true;
        }
        if (low == "m" || low == "mend") {
            if (args.size() < 3) { out << "ERR usage: c m <pid>\n"; return false; }
            std::uint64_t ap = 0;
            if (!parseU64(args[2], ap)) { out << "ERR bad_ally\n"; return false; }
            GameCommand cmd;
            cmd.type = CommandType::RestMendAlly;
            cmd.targetAlly = PlayerId(static_cast<std::uint32_t>(ap));
            return dispatchGameCommand(cmd, out);
        }
        out << "ERR usage: c h|s [deckIdx]|m <pid>\n";
        return false;
    }

    if (ph == RunPhase::ShopScreen) {
        if (low == "d" || low == "del" || low == "rm") {
            if (args.size() >= 3) {
                bool dOk = false;
                const CardInstanceId uid = resolveDeckCard(args[2], &dOk);
                if (!dOk) { out << "ERR bad_deck_card " << args[2] << '\n'; return false; }
                GameCommand cmd;
                cmd.type = CommandType::ShopAction;
                cmd.choiceId = "remove_card";
                cmd.cardUid = uid;
                return dispatchGameCommand(cmd, out);
            }
            pendingDeckPick_ = PendingDeckPick{true, false, false, true, "", "rm"};
            dumpPendingDeckPick(out);
            return true;
        }
        if (low.size() >= 2 && (low[0] == 'c' || low[0] == 'r' || low[0] == 'p')) {
            int idx = -1;
            if (!parseInt(low.substr(1), idx)) { out << "ERR bad_shop_idx\n"; return false; }
            GameCommand cmd;
            cmd.type = CommandType::ShopAction;
            cmd.slotIndex = idx;
            cmd.choiceId = (low[0] == 'c') ? "buy_card" : (low[0] == 'r' ? "buy_relic" : "buy_potion");
            return dispatchGameCommand(cmd, out);
        }
        out << "ERR usage: c c<i>|r<i>|p<i>|d [deckIdx]\n";
        return false;
    }

    out << "ERR no_room_choice\n";
    return false;
}

bool CliApp::handleForward(const std::vector<std::string>& args, std::ostream& out) {
    const RunPhase ph = run_.phase();
    if (ph != RunPhase::PostCombatReward && ph != RunPhase::RestSite &&
        ph != RunPhase::ShopScreen && ph != RunPhase::TreasureRoom &&
        ph != RunPhase::EventRoom && ph != RunPhase::NeowBlessing) {
        out << "ERR cannot_forward\n";
        return false;
    }
    pendingDeckPick_ = PendingDeckPick{};
    if (!run_.isMultiplayer()) {
        if (ph == RunPhase::NeowBlessing) run_.completeNeowAndOpenMap();
        else run_.completeNonCombatRoomAndOpenMap();
        out << "OK\n";
        return true;
    }
    bool flag = !run_.isPlayerRoomReady(run_.localPlayerId());
    if (args.size() >= 2) {
        if (args[1] == "0") flag = false;
        else if (args[1] == "1") flag = true;
        else { out << "ERR usage: f [0|1]\n"; return false; }
    }
    GameCommand cmd;
    cmd.type = CommandType::RoomReady;
    cmd.readyFlag = flag;
    return dispatchGameCommand(cmd, out);
}

bool CliApp::handleMp(const std::vector<std::string>& args, std::ostream& out) {
    if (args.size() < 2) { out << "ERR usage: mp host|join|cloud|char|hero|rdy|start|poll|sync|dc\n"; return false; }
    const std::string sub = toLowerCopy(args[1]);
    std::string err;

    if (sub == "host") {
        const std::string name = args.size() >= 3 ? args[2] : "CLIHost";
        std::uint16_t port = kDefaultMultiplayerPort;
        if (args.size() >= 4) {
            int pv = 0;
            if (!parseInt(args[3], pv) || pv <= 0 || pv > 65535) { out << "ERR bad_port\n"; return false; }
            port = static_cast<std::uint16_t>(pv);
        }
        std::uint64_t seed = defaultSeed();
        if (args.size() >= 5 && !parseU64(args[4], seed)) { out << "ERR bad_seed\n"; return false; }
        net_ = std::make_shared<NetMultiplayerTransport>();
        if (!net_->startHost(name, name + "_cli", port, seed, 0, &err)) {
            net_.reset();
            out << "ERR host " << err << '\n';
            return false;
        }
        out << "OK host port=" << net_->boundPort() << " seed=" << seed << '\n';
        return true;
    }

    if (sub == "join") {
        if (args.size() < 3) { out << "ERR usage: mp join <ip[:port]> [name]\n"; return false; }
        std::string hostIp;
        std::uint16_t port = kDefaultMultiplayerPort;
        if (!NetUtils::parseHostPort(args[2], hostIp, port, kDefaultMultiplayerPort)) {
            out << "ERR bad_addr\n";
            return false;
        }
        const std::string name = args.size() >= 4 ? args[3] : "CLIClient";
        net_ = std::make_shared<NetMultiplayerTransport>();
        if (!net_->connectToHost(hostIp, port, name, &err)) {
            net_.reset();
            out << "ERR join " << err << '\n';
            return false;
        }
        out << "OK join P" << net_->localPlayerId().value() << '\n';
        return true;
    }

    if (sub == "cloud") {
        if (args.size() < 3) { out << "ERR usage: mp cloud ls|create|join\n"; return false; }
        const std::string csub = toLowerCopy(args[2]);
        if (csub == "ls") {
            const std::string addr = args.size() >= 4 ? args[3] : kDefaultCloudServerAddress;
            std::string h; std::uint16_t p = kDefaultMultiplayerPort;
            if (!NetUtils::parseHostPort(addr, h, p, kDefaultMultiplayerPort)) { out << "ERR bad_addr\n"; return false; }
            std::vector<CloudRoomSummary> rooms;
            if (!NetUtils::fetchCloudRooms(h, p, rooms, &err, 3000)) {
                out << "ERR cloud_ls " << err << '\n';
                return false;
            }
            for (const auto& r : rooms) {
                out << r.roomCode << " " << r.playerCount << '/' << r.maxPlayers
                    << " " << (r.joinable ? "open" : "full") << " " << r.roomName << '\n';
            }
            if (rooms.empty()) out << "EMPTY\n";
            return true;
        }
        if (csub == "create") {
            const std::string name = args.size() >= 4 ? args[3] : "CLIHost";
            const std::string addr = args.size() >= 5 ? args[4] : kDefaultCloudServerAddress;
            std::uint64_t seed = defaultSeed();
            if (args.size() >= 6 && !parseU64(args[5], seed)) { out << "ERR bad_seed\n"; return false; }
            std::string h; std::uint16_t p = kDefaultMultiplayerPort;
            if (!NetUtils::parseHostPort(addr, h, p, kDefaultMultiplayerPort)) { out << "ERR bad_addr\n"; return false; }
            net_ = std::make_shared<NetMultiplayerTransport>();
            if (!net_->createCloudRoom(h, p, name, name + "_cli", seed, true, &err)) {
                net_.reset();
                out << "ERR cloud_create " << err << '\n';
                return false;
            }
            out << "OK cloud code=" << net_->roomCode() << " seed=" << seed << '\n';
            return true;
        }
        if (csub == "join") {
            if (args.size() < 4) { out << "ERR usage: mp cloud join <code> [name] [host:port]\n"; return false; }
            const std::string code = args[3];
            const std::string name = args.size() >= 5 ? args[4] : "CLIClient";
            const std::string addr = args.size() >= 6 ? args[5] : kDefaultCloudServerAddress;
            std::string h; std::uint16_t p = kDefaultMultiplayerPort;
            if (!NetUtils::parseHostPort(addr, h, p, kDefaultMultiplayerPort)) { out << "ERR bad_addr\n"; return false; }
            net_ = std::make_shared<NetMultiplayerTransport>();
            if (!net_->joinCloudRoom(h, p, code, name, &err)) {
                net_.reset();
                out << "ERR cloud_join " << err << '\n';
                return false;
            }
            out << "OK cloud_join code=" << net_->roomCode() << " P" << net_->localPlayerId().value() << '\n';
            return true;
        }
        out << "ERR usage: mp cloud ls|create|join\n";
        return false;
    }

    if (!net_) { out << "ERR no_mp\n"; return false; }

    if (sub == "char") {
        if (!net_->hostEnterCharacterSelect()) { out << "ERR cannot_char\n"; return false; }
        out << "OK char\n";
        return true;
    }
    if (sub == "hero") {
        CharacterClass cls = CharacterClass::Ironclad;
        if (args.size() < 3 || !parseHero(args[2], cls)) { out << "ERR usage: mp hero <i|s|n|r|0-3>\n"; return false; }
        if (!net_->setLocalHero(cls)) { out << "ERR cannot_hero\n"; return false; }
        out << "OK hero " << characterClassKey(cls) << '\n';
        return true;
    }
    if (sub == "rdy") {
        bool ready = true;
        if (args.size() >= 3) ready = (args[2] != "0");
        if (!net_->setLocalReady(ready)) { out << "ERR cannot_rdy\n"; return false; }
        out << "OK rdy " << (ready ? 1 : 0) << '\n';
        return true;
    }
    if (sub == "start") {
        std::uint64_t seed = 0;
        if (args.size() >= 3 && !parseU64(args[2], seed)) { out << "ERR bad_seed\n"; return false; }
        if (!net_->hostStartGame(seed)) { out << "ERR cannot_start\n"; return false; }
        pollMultiplayer(&out);
        out << "OK start\n";
        return true;
    }
    if (sub == "poll") {
        pollMultiplayer(&out);
        dumpState(out);
        return true;
    }
    if (sub == "sync") {
        if (!net_->requestStateSync(run_.stateVersion())) { out << "ERR cannot_sync\n"; return false; }
        out << "OK sync\n";
        return true;
    }
    if (sub == "dc") {
        net_->shutdown();
        net_.reset();
        pendingDeckPick_ = PendingDeckPick{};
        run_.setSessionMode(SessionMode::SinglePlayer);
        run_.allies().clear();
        run_.allyDecks().clear();
        run_.setLocalPlayerId(PlayerId(1));
        run_.setPhase(RunPhase::MainMenu);
        out << "OK dc\n";
        return true;
    }

    out << "ERR mp_subcmd " << sub << '\n';
    return false;
}

bool CliApp::executeCommand(const std::string& cmdLine, std::ostream& out, bool* outMutated) {
    if (outMutated) *outMutated = false;
    const auto args = tokenize(cmdLine);
    if (args.empty()) return true;
    const std::string verb = toLowerCopy(args[0]);

    auto markMutated = [&]() {
        if (outMutated) *outMutated = true;
    };

    if (verb == "q" || verb == "quit" || verb == "exit") {
        quitRequested_ = true;
        return true;
    }
    if (verb == "h" || verb == "help" || verb == "?") {
        dumpHelp(out);
        return true;
    }
    if (verb == "s" || verb == "st" || verb == "state") {
        pollMultiplayer(&out);
        dumpState(out);
        return true;
    }
    if (verb == "ls") {
        dumpList(args.size() >= 2 ? args[1] : "", out);
        return true;
    }
    if (verb == "cat") {
        if (args.size() < 2) { out << "ERR usage: cat <defId>\n"; return false; }
        return dumpLookup(args[1], out);
    }
    if (verb == "n" || verb == "new") {
        const bool ok = handleNew(args, out);
        if (ok) markMutated();
        return ok;
    }
    if (verb == "l" || verb == "load") {
        const bool ok = handleLoad(args, out);
        if (ok) markMutated();
        return ok;
    }
    if (verb == "w" || verb == "save") {
        return handleSave(args, out);
    }
    if (verb == "p" || verb == "play") {
        const bool ok = handlePlay(args, out);
        if (ok) markMutated();
        return ok;
    }
    if (verb == "u" || verb == "pot") {
        const bool ok = handlePotion(args, out);
        if (ok) markMutated();
        return ok;
    }
    if (verb == "rm") {
        if (args.size() < 2) { out << "ERR usage: rm <slot>\n"; return false; }
        const bool ok = handlePotion({"u", "-d", args[1]}, out);
        if (ok) markMutated();
        return ok;
    }
    if (verb == "k" || verb == "pick") {
        const bool ok = handlePick(args, out);
        if (ok) markMutated();
        return ok;
    }
    if (verb == "e" || verb == "end") {
        const bool ok = handleEndTurn(args, out);
        if (ok) markMutated();
        return ok;
    }
    if (verb == "g" || verb == "go") {
        const bool ok = handleGo(args, out);
        if (ok) markMutated();
        return ok;
    }
    if (verb == "c" || verb == "ch") {
        const bool ok = handleChoice(args, out);
        if (ok) markMutated();
        return ok;
    }
    if (verb == "f" || verb == "next") {
        const bool ok = handleForward(args, out);
        if (ok) markMutated();
        return ok;
    }
    if (verb == "mp") {
        const bool ok = handleMp(args, out);
        if (ok && args.size() >= 2 && toLowerCopy(args[1]) != "poll" &&
            !(args.size() >= 3 && toLowerCopy(args[1]) == "cloud" && toLowerCopy(args[2]) == "ls")) {
            markMutated();
        }
        return ok;
    }
    if (verb == "x" || verb == "abandon") {
        GameCommand cmd;
        cmd.type = CommandType::AbandonRun;
        const bool ok = dispatchGameCommand(cmd, out);
        if (ok) markMutated();
        return ok;
    }

    out << "ERR unknown " << verb << " (h for help)\n";
    return false;
}

bool CliApp::executeLine(const std::string& line, std::ostream& out) {
    const std::string cleaned = trimCopy(stripCommentPreservingIds(line));
    if (cleaned.empty()) {
        if (net_) pollMultiplayer(&out);
        return true;
    }
    const auto cmds = splitCommands(cleaned);
    bool allOk = true;
    bool anyMutated = false;
    bool lastPrintedState = false;
    for (const auto& c : cmds) {
        if (quitRequested_) break;
        const auto toks = tokenize(c);
        const std::string v = toks.empty() ? "" : toLowerCopy(toks[0]);
        const bool isReadCmd = (v == "s" || v == "st" || v == "state" || v == "h" || v == "help" ||
                                v == "?" || v == "ls" || v == "cat" ||
                                (v == "mp" && toks.size() >= 2 && toLowerCopy(toks[1]) == "poll"));
        bool mut = false;
        const bool ok = executeCommand(c, out, &mut);
        if (!ok) allOk = false;
        if (mut) anyMutated = true;
        lastPrintedState = isReadCmd;
    }
    if (anyMutated && !opt_.quiet && !quitRequested_ && !lastPrintedState && !pendingDeckPick_.active) {
        dumpState(out);
    }
    out.flush();
    return allOk;
}

int CliApp::runInteractive(std::istream& in, std::ostream& out) {
    if (!opt_.quiet && run_.phase() != RunPhase::MainMenu) {
        dumpState(out);
    } else if (!opt_.quiet && opt_.showPrompt) {
        out << "SPIRE_CLI h=help q=quit\n";
    }
    out.flush();

    std::mutex ioMu;
    std::atomic<bool> stopPoll{false};
    std::uint64_t lastLobbyVer = net_ ? net_->lobbyState().lobbyVersion : 0;
    std::uint64_t lastStateVer = run_.stateVersion();

    auto syncVersionsLocked = [&]() {
        if (net_) {
            lastLobbyVer = net_->lobbyState().lobbyVersion;
        }
        lastStateVer = run_.stateVersion();
    };

    std::thread pollThread;
    if (opt_.autoPoll) {
        pollThread = std::thread([&]() {
            while (!stopPoll.load()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(40));
                if (stopPoll.load()) break;
                std::lock_guard<std::mutex> lk(ioMu);
                if (!net_) continue;
                const bool changed = pollMultiplayer(&out);
                if (run_.isMultiplayer()) {
                    const std::uint64_t sv = run_.stateVersion();
                    if (changed || sv != lastStateVer) {
                        lastStateVer = sv;
                        if (!opt_.quiet) {
                            dumpState(out);
                        }
                        out.flush();
                    }
                } else if (net_->isConnected()) {
                    const std::uint64_t lv = net_->lobbyState().lobbyVersion;
                    if (lv != lastLobbyVer) {
                        lastLobbyVer = lv;
                        if (!opt_.quiet) {
                            dumpLobbyState(out);
                        }
                        out.flush();
                    }
                } else if (changed) {
                    out.flush();
                }
            }
        });
    }

    std::string line;
    for (;;) {
        if (quitRequested_) break;
        {
            std::lock_guard<std::mutex> lk(ioMu);
            if (net_) {
                pollMultiplayer(&out);
                out.flush();
            }
            syncVersionsLocked();
            if (opt_.showPrompt) {
                out << "> " << std::flush;
            }
        }
        if (!std::getline(in, line)) break;
        {
            std::lock_guard<std::mutex> lk(ioMu);
            executeLine(line, out);
            syncVersionsLocked();
        }
    }

    stopPoll.store(true);
    if (pollThread.joinable()) {
        pollThread.join();
    }
    return 0;
}

} // namespace spire
