#include "core/multiplayer/CoopCoordinator.h"
#include "core/model/CombatEngine.h"
#include "core/model/Potion.h"
#include "core/model/RunState.h"
#include "json/document.h"
#include "json/stringbuffer.h"
#include "json/writer.h"
#include <algorithm>

namespace spire {

namespace {

int rpsOutcome(RpsMove a, RpsMove b) noexcept {
    if (a == b || a == RpsMove::None || b == RpsMove::None) return 0;
    if ((a == RpsMove::Rock && b == RpsMove::Scissors) ||
        (a == RpsMove::Paper && b == RpsMove::Rock) ||
        (a == RpsMove::Scissors && b == RpsMove::Paper)) {
        return 1;
    }
    return -1;
}

std::uint64_t hashU64(std::uint64_t h, std::uint64_t v) noexcept {
    for (int i = 0; i < 8; ++i) {
        h ^= ((v >> (i * 8)) & 0xFFULL);
        h *= 1099511628211ULL;
    }
    return h;
}

std::uint64_t hashStr(std::uint64_t h, const std::string& s) noexcept {
    for (unsigned char c : s) {
        h ^= static_cast<std::uint64_t>(c);
        h *= 1099511628211ULL;
    }
    return h;
}

} // namespace

std::string serializeCommandToJson(const GameCommand& cmd) {
    rapidjson::StringBuffer sb;
    rapidjson::Writer<rapidjson::StringBuffer> w(sb);
    w.StartObject();
    w.Key("seq"); w.Uint64(cmd.sequence);
    w.Key("actor"); w.Uint(cmd.actorId.value());
    w.Key("type"); w.Int(static_cast<int>(cmd.type));
    w.Key("cardUid"); w.Uint(cmd.cardUid.value());
    w.Key("chosenCardUids");
    w.StartArray();
    for (const auto& cid : cmd.chosenCardUids) w.Uint(cid.value());
    w.EndArray();
    w.Key("targetMonster"); w.Uint(cmd.targetMonster.value());
    w.Key("targetAlly"); w.Uint(cmd.targetAlly.value());
    w.Key("mapNodeId"); w.Uint(cmd.mapNodeId.value());
    w.Key("slotIndex"); w.Int(cmd.slotIndex);
    w.Key("ready"); w.Bool(cmd.readyFlag);
    w.Key("pingX"); w.Double(cmd.pingX);
    w.Key("pingY"); w.Double(cmd.pingY);
    w.Key("rpsMove"); w.Int(static_cast<int>(cmd.rpsMove));
    w.Key("choiceId"); w.String(cmd.choiceId.c_str());
    w.EndObject();
    return sb.GetString();
}

bool deserializeCommandFromJson(const std::string& jsonText, GameCommand& outCmd) {
    rapidjson::Document doc;
    doc.Parse(jsonText.c_str());
    if (doc.HasParseError() || !doc.IsObject()) return false;

    outCmd = GameCommand{};
    if (doc.HasMember("seq") && doc["seq"].IsUint64()) outCmd.sequence = doc["seq"].GetUint64();
    if (doc.HasMember("actor") && doc["actor"].IsUint()) outCmd.actorId = PlayerId(doc["actor"].GetUint());
    if (doc.HasMember("type") && doc["type"].IsInt()) outCmd.type = static_cast<CommandType>(doc["type"].GetInt());
    if (doc.HasMember("cardUid") && doc["cardUid"].IsUint()) outCmd.cardUid = CardInstanceId(doc["cardUid"].GetUint());
    if (doc.HasMember("chosenCardUids") && doc["chosenCardUids"].IsArray()) {
        for (const auto& c : doc["chosenCardUids"].GetArray()) {
            if (c.IsUint()) outCmd.chosenCardUids.push_back(CardInstanceId(c.GetUint()));
        }
    }
    if (doc.HasMember("targetMonster") && doc["targetMonster"].IsUint()) outCmd.targetMonster = MonsterInstanceId(doc["targetMonster"].GetUint());
    if (doc.HasMember("targetAlly") && doc["targetAlly"].IsUint()) outCmd.targetAlly = PlayerId(doc["targetAlly"].GetUint());
    if (doc.HasMember("mapNodeId") && doc["mapNodeId"].IsUint()) outCmd.mapNodeId = MapNodeId(doc["mapNodeId"].GetUint());
    if (doc.HasMember("slotIndex") && doc["slotIndex"].IsInt()) outCmd.slotIndex = doc["slotIndex"].GetInt();
    if (doc.HasMember("ready") && doc["ready"].IsBool()) outCmd.readyFlag = doc["ready"].GetBool();
    if (doc.HasMember("pingX") && doc["pingX"].IsNumber()) outCmd.pingX = static_cast<float>(doc["pingX"].GetDouble());
    if (doc.HasMember("pingY") && doc["pingY"].IsNumber()) outCmd.pingY = static_cast<float>(doc["pingY"].GetDouble());
    if (doc.HasMember("rpsMove") && doc["rpsMove"].IsInt()) outCmd.rpsMove = static_cast<RpsMove>(doc["rpsMove"].GetInt());
    if (doc.HasMember("choiceId") && doc["choiceId"].IsString()) outCmd.choiceId = doc["choiceId"].GetString();
    return true;
}

void TurnSyncBarrier::reset(const std::vector<PlayerId>& livingPlayers) {
    readyByPlayer_.clear();
    for (const PlayerId pid : livingPlayers) {
        readyByPlayer_[pid.value()] = false;
    }
}

void TurnSyncBarrier::setPlayerReady(PlayerId playerId, bool ready) {
    if (readyByPlayer_.find(playerId.value()) != readyByPlayer_.end()) {
        readyByPlayer_[playerId.value()] = ready;
    }
}

bool TurnSyncBarrier::isPlayerReady(PlayerId playerId) const {
    auto it = readyByPlayer_.find(playerId.value());
    return it != readyByPlayer_.end() && it->second;
}

bool TurnSyncBarrier::allLivingReady() const {
    if (readyByPlayer_.empty()) return false;
    for (const auto& kv : readyByPlayer_) {
        if (!kv.second) return false;
    }
    return true;
}

void TurnSyncBarrier::onPlayerDowned(PlayerId playerId) {
    readyByPlayer_.erase(playerId.value());
}

void MapVoteSession::clear() {
    votes_.clear();
}

void MapVoteSession::castVote(PlayerId playerId, MapNodeId nodeId) {
    votes_[playerId.value()] = nodeId;
}

bool MapVoteSession::hasMajorityOrFull(int livingOrConnectedCount) const {
    if (livingOrConnectedCount <= 0) return false;
    return static_cast<int>(votes_.size()) >= livingOrConnectedCount;
}

MapNodeId MapVoteSession::resolveTarget(const std::vector<MapNodeId>& reachableCandidates, RngStream& rng) const {
    if (reachableCandidates.empty()) return MapNodeId::invalid();
    std::unordered_map<std::uint32_t, int> counts;
    for (const auto& kv : votes_) {
        if (std::find(reachableCandidates.begin(), reachableCandidates.end(), kv.second) != reachableCandidates.end()) {
            counts[kv.second.value()] += 1;
        }
    }
    int bestCount = 0;
    std::vector<MapNodeId> tied;
    for (const auto& cand : reachableCandidates) {
        const int c = counts[cand.value()];
        if (c > bestCount) {
            bestCount = c;
            tied = {cand};
        } else if (c > 0 && c == bestCount) {
            tied.push_back(cand);
        }
    }
    if (tied.empty()) return reachableCandidates.front();
    if (tied.size() == 1) return tied.front();
    return tied[static_cast<std::size_t>(rng.nextInt(0, static_cast<int>(tied.size()) - 1))];
}

void TreasureRpsDraft::begin(const std::vector<PlayerId>& players, std::vector<std::string> offeredRelics) {
    players_ = players;
    relics_ = std::move(offeredRelics);
    pickedIndex_.clear();
    rpsMoves_.clear();
    awarded_.clear();
    resolved_ = false;
}

bool TreasureRpsDraft::pickRelic(PlayerId playerId, int relicIndex) {
    if (resolved_ || relicIndex < 0 || relicIndex >= static_cast<int>(relics_.size())) return false;
    if (std::find(players_.begin(), players_.end(), playerId) == players_.end()) return false;
    pickedIndex_[playerId.value()] = relicIndex;
    return true;
}

bool TreasureRpsDraft::submitRps(PlayerId playerId, RpsMove move) {
    if (resolved_ || move == RpsMove::None) return false;
    rpsMoves_[playerId.value()] = move;
    return true;
}

bool TreasureRpsDraft::needsRpsTiebreak() const {
    if (resolved_) return false;
    std::unordered_map<int, int> counts;
    for (const auto& kv : pickedIndex_) {
        if (awarded_.find(kv.first) == awarded_.end()) {
            counts[kv.second] += 1;
            if (counts[kv.second] > 1) return true;
        }
    }
    return false;
}

bool TreasureRpsDraft::tryResolve(const std::vector<std::string>& fallbackRelics, RngStream& rng) {
    if (resolved_) return true;
    if (players_.empty()) {
        resolved_ = true;
        return true;
    }
    // Wait until every active player picks a relic
    for (PlayerId pid : players_) {
        if (pickedIndex_.find(pid.value()) == pickedIndex_.end() &&
            awarded_.find(pid.value()) == awarded_.end()) {
            return false;
        }
    }

    // Group remaining undecided players by picked relic index
    std::unordered_map<int, std::vector<PlayerId>> contenders;
    for (PlayerId pid : players_) {
        if (awarded_.find(pid.value()) != awarded_.end()) continue;
        contenders[pickedIndex_[pid.value()]].push_back(pid);
    }

    std::size_t fallbackCursor = 0;
    auto nextFallback = [&](const std::string& avoid) -> std::string {
        while (fallbackCursor < fallbackRelics.size()) {
            const std::string cand = fallbackRelics[fallbackCursor++];
            if (cand != avoid) return cand;
        }
        return relics_.empty() ? std::string("vajra") : relics_.front();
    };

    for (auto& kv : contenders) {
        const std::string& wantedRelic = relics_[static_cast<std::size_t>(kv.first)];
        const auto& group = kv.second;
        if (group.size() == 1) {
            awarded_[group.front().value()] = wantedRelic;
            continue;
        }
        // Contested relic: check all contenders submitted RPS
        for (PlayerId pid : group) {
            auto it = rpsMoves_.find(pid.value());
            if (it == rpsMoves_.end() || it->second == RpsMove::None) {
                return false;
            }
        }
        // Determine RPS winner; if draw, deterministic RNG breaks tie
        PlayerId winner = group.front();
        bool tied = false;
        for (std::size_t i = 1; i < group.size(); ++i) {
            const int cmp = rpsOutcome(rpsMoves_[group[i].value()], rpsMoves_[winner.value()]);
            if (cmp > 0) {
                winner = group[i];
                tied = false;
            } else if (cmp == 0) {
                tied = true;
            }
        }
        if (tied) {
            winner = group[static_cast<std::size_t>(rng.nextInt(0, static_cast<int>(group.size()) - 1))];
        }
        for (PlayerId pid : group) {
            if (pid == winner) {
                awarded_[pid.value()] = wantedRelic;
            } else {
                awarded_[pid.value()] = nextFallback(wantedRelic);
            }
        }
    }

    resolved_ = (awarded_.size() >= players_.size());
    return resolved_;
}

bool CommandDispatcher::apply(RunState& run, const GameCommand& cmd) {
    switch (cmd.type) {
        case CommandType::PlayCard: {
            auto* ce = run.combat();
            if (!ce) return false;
            return ce->playCardAs(cmd.actorId, cmd.cardUid, cmd.targetMonster, cmd.targetAlly);
        }
        case CommandType::UsePotion: {
            if (auto* ce = run.combat()) {
                return ce->usePotionAs(cmd.actorId, cmd.slotIndex, cmd.targetMonster, cmd.targetAlly);
            }
            return PotionExecutor::useOutsideCombat(run, cmd.slotIndex, cmd.targetAlly);
        }
        case CommandType::DiscardPotion:
            return run.discardPotionForPlayer(cmd.actorId, cmd.slotIndex);
        case CommandType::ResolveCardChoice: {
            auto* ce = run.combat();
            if (!ce) return false;
            return ce->resolvePendingCardChoiceAs(cmd.actorId, cmd.chosenCardUids);
        }
        case CommandType::SetTurnReady: {
            auto* ce = run.combat();
            if (!ce) return false;
            return ce->setPlayerTurnReady(cmd.actorId, cmd.readyFlag);
        }
        case CommandType::VoteMapNode: {
            run.mapVote().castVote(cmd.actorId, cmd.mapNodeId);
            return true;
        }
        case CommandType::RestHeal:
            return (cmd.actorId == run.player().uid) ? run.applyRestHeal() : false;
        case CommandType::RestMendAlly:
            return run.applyRestMend(cmd.actorId, cmd.targetAlly);
        case CommandType::TreasurePickRelic:
            return run.treasureDraft().pickRelic(cmd.actorId, cmd.slotIndex);
        case CommandType::TreasureRpsChoice:
            return run.treasureDraft().submitRps(cmd.actorId, cmd.rpsMove);
        case CommandType::MapPing:
        case CommandType::RestSmith:
        case CommandType::VoteEventChoice:
            return true;
    }
    return false;
}

std::uint64_t CommandDispatcher::computeRunStateHash(const RunState& run) {
    std::uint64_t h = 14695981039346656037ULL;
    h = hashU64(h, run.rng().masterSeed());
    h = hashU64(h, static_cast<std::uint64_t>(run.phase()));
    h = hashU64(h, static_cast<std::uint64_t>(run.currentFloor()));
    for (const Player* p : run.partyPlayers()) {
        if (!p) continue;
        h = hashU64(h, p->uid.value());
        h = hashU64(h, static_cast<std::uint64_t>(p->hp()));
        h = hashU64(h, static_cast<std::uint64_t>(p->maxHp()));
        h = hashU64(h, static_cast<std::uint64_t>(p->block()));
        h = hashU64(h, static_cast<std::uint64_t>(p->gold));
        h = hashU64(h, static_cast<std::uint64_t>(p->energy));
        h = hashU64(h, static_cast<std::uint64_t>(p->ostyHp));
        for (const auto& r : p->relics) {
            h = hashStr(h, r.defId);
        }
    }
    if (const auto* ce = run.combat()) {
        h = hashU64(h, static_cast<std::uint64_t>(ce->turnNumber()));
        for (const auto& m : ce->monsters()) {
            h = hashU64(h, m.uid.value());
            h = hashU64(h, static_cast<std::uint64_t>(m.hp()));
            h = hashU64(h, static_cast<std::uint64_t>(m.block()));
        }
    }
    return h;
}

} // namespace spire
