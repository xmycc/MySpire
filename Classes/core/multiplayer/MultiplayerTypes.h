#pragma once

#include "core/model/Types.h"
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace spire {

inline constexpr int kMaxCoopPlayers = 4;
inline constexpr std::uint16_t kDefaultMultiplayerPort = 27555;
inline constexpr std::uint16_t kDefaultLanDiscoveryPort = 27556;
inline constexpr const char* kDefaultCloudServerAddress = "47.111.227.221:27555";

enum class SessionMode {
    SinglePlayer = 0,
    CoopHost,
    CoopClient
};

enum class LobbyPhase {
    Disconnected = 0,
    WaitingRoom,
    CharacterSelect,
    InGame
};

enum class RpsMove {
    None = 0,
    Rock,
    Paper,
    Scissors
};

struct CoopMemberSlot {
    PlayerId playerId = PlayerId(1);
    std::string displayName = "玩家1";
    CharacterClass heroClass = CharacterClass::Ironclad;
    bool connected = true;
    bool ready = false;
};

struct DiscoveredLanRoom {
    std::string hostIp;
    std::uint16_t port = kDefaultMultiplayerPort;
    std::string roomName;
    std::string hostName;
    int playerCount = 1;
    int maxPlayers = kMaxCoopPlayers;
    bool joinable = true;
    std::uint64_t lastSeenMs = 0;
};

struct CloudRoomSummary {
    std::string roomCode;
    std::string roomName;
    std::string hostName;
    int playerCount = 1;
    int maxPlayers = kMaxCoopPlayers;
    bool joinable = true;
    LobbyPhase phase = LobbyPhase::WaitingRoom;
};

struct LobbyState {
    std::string roomCode;
    std::string roomName;
    LobbyPhase phase = LobbyPhase::Disconnected;
    std::uint64_t seed = 0;
    std::uint16_t port = kDefaultMultiplayerPort;
    std::vector<CoopMemberSlot> members;
};

struct StartRunPayload {
    bool valid = false;
    std::uint64_t seed = 0;
    std::vector<CoopMemberSlot> members;
};

class CoopScaling {
public:
    static float enemyHpMultiplier(int partySize) noexcept {
        switch (partySize) {
            case 2:  return 2.5f;
            case 3:  return 3.5f;
            case 4:  return 4.5f;
            default: return (partySize <= 1) ? 1.0f : (1.0f + static_cast<float>(partySize) * 0.9f);
        }
    }

    static int scaleEnemyHp(int baseHp, int partySize) noexcept {
        return std::max(1, static_cast<int>(static_cast<float>(baseHp) * enemyHpMultiplier(partySize) + 0.5f));
    }

    static int reviveHpAfterCombat(int maxHp) noexcept {
        return std::max(1, (maxHp * 20) / 100);
    }
};

enum class CommandType {
    PlayCard = 0,
    UsePotion,
    DiscardPotion,
    ResolveCardChoice,
    SetTurnReady,
    VoteMapNode,
    MapPing,
    RestHeal,
    RestSmith,
    RestMendAlly,
    TreasurePickRelic,
    TreasureRpsChoice,
    VoteEventChoice,
    CompleteNeow,
    EnterMapNode,
    ClaimReward,
    ShopAction,
    RoomReady,
    AbandonRun
};

struct GameCommand {
    std::uint64_t sequence = 0;
    PlayerId actorId = PlayerId(1);
    CommandType type = CommandType::SetTurnReady;
    CardInstanceId cardUid;
    std::vector<CardInstanceId> chosenCardUids;
    MonsterInstanceId targetMonster;
    PlayerId targetAlly;
    MapNodeId mapNodeId;
    int slotIndex = -1;
    bool readyFlag = true;
    float pingX = 0.0f;
    float pingY = 0.0f;
    RpsMove rpsMove = RpsMove::None;
    std::string choiceId;
    std::string extraParam;
};

std::string serializeCommandToJson(const GameCommand& cmd);
bool deserializeCommandFromJson(const std::string& jsonText, GameCommand& outCmd);

} // namespace spire
