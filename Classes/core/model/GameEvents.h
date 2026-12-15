#pragma once

#include "core/model/Types.h"
#include <string>

namespace spire {

struct CombatStartedEvent {
    bool isElite = false;
    bool isBoss = false;
};

struct TurnChangedEvent {
    int turnNumber = 1;
    bool isPlayerTurn = true;
};

struct EnergyChangedEvent {
    int current = 0;
    int max = 3;
    PlayerId playerId = PlayerId(1);
};

struct StarChangedEvent {
    int stars = 0;
    PlayerId playerId = PlayerId(1);
};

struct OstyChangedEvent {
    int hp = 0;
    int maxHp = 0;
    PlayerId playerId = PlayerId(1);
};

struct HandChangedEvent {
    std::size_t handCount = 0;
    PlayerId playerId = PlayerId(1);
};

struct PilesChangedEvent {
    std::size_t drawCount = 0;
    std::size_t discardCount = 0;
    std::size_t exhaustCount = 0;
    PlayerId playerId = PlayerId(1);
};

struct CardPlayedEvent {
    CardInstanceId cardUid;
    std::string cardId;
    MonsterInstanceId targetMonster;
    bool exhausted = false;
    CardType cardType = CardType::Attack;
    bool isAoe = false;
    PlayerId playerId = PlayerId(1);
};

struct DamageDealtEvent {
    bool targetIsPlayer = false;
    MonsterInstanceId targetMonster;
    MonsterInstanceId sourceMonster;
    int amount = 0;
    int blocked = 0;
    DamageType type = DamageType::Normal;
    bool killed = false;
    PlayerId playerId = PlayerId(1);
};

struct BlockGainedEvent {
    bool targetIsPlayer = true;
    MonsterInstanceId targetMonster;
    int amount = 0;
    int totalBlock = 0;
    PlayerId playerId = PlayerId(1);
};

struct BlockClearedEvent {
    bool targetIsPlayer = true;
    MonsterInstanceId targetMonster;
    int previousBlock = 0;
    PlayerId playerId = PlayerId(1);
};

struct HealedEvent {
    bool targetIsPlayer = true;
    MonsterInstanceId targetMonster;
    int amount = 0;
    PlayerId playerId = PlayerId(1);
};

struct PowerChangedEvent {
    bool targetIsPlayer = true;
    MonsterInstanceId targetMonster;
    PowerId power = PowerId::Strength;
    int newAmount = 0;
    int delta = 0;
    PlayerId playerId = PlayerId(1);
};

struct MonsterIntentChangedEvent {
    MonsterInstanceId monsterUid;
};

struct MonsterAttackAnimEvent {
    MonsterInstanceId monsterUid;
    IntentType intentType = IntentType::Attack;
    int hitCount = 1;
};

struct MonsterDiedEvent {
    MonsterInstanceId monsterUid;
    std::string monsterId;
};

struct MonsterSpawnedEvent {
    MonsterInstanceId monsterUid;
};

struct RelicTriggeredEvent {
    std::string relicId;
    PlayerId playerId = PlayerId(1);
};

struct PotionUsedEvent {
    int slot = 0;
    std::string potionId;
    PlayerId playerId = PlayerId(1);
};

struct PlayerTurnReadyEvent {
    PlayerId playerId = PlayerId(1);
    bool ready = true;
};

struct PlayerDownedEvent {
    PlayerId playerId = PlayerId(1);
};

struct PlayerRevivedEvent {
    PlayerId playerId = PlayerId(1);
    int revivedHp = 1;
};

struct CombatEndedEvent {
    bool victory = false;
};

struct CardChoiceRequestedEvent {
    CardChoicePurpose purpose = CardChoicePurpose::DiscardFromHand;
    int requiredCount = 1;
    std::string promptTitle;
};

struct CardChoiceResolvedEvent {
    CardChoicePurpose purpose = CardChoicePurpose::DiscardFromHand;
    int chosenCount = 0;
};

struct RunStateChangedEvent {
    RunPhase phase = RunPhase::MainMenu;
    int floor = 0;
};

} // namespace spire
