#pragma once

#include "core/generic/ActionPipeline.h"
#include "core/generic/EventBus.h"
#include "core/generic/Random.h"
#include "core/generic/StateMachine.h"
#include "core/generic/StrongId.h"
#include "core/model/Card.h"
#include "core/model/Combatant.h"
#include "core/model/GameEvents.h"
#include "core/multiplayer/CoopCoordinator.h"
#include <optional>
#include <vector>

namespace spire {

enum class PileDestination;

struct PendingCardChoice {
    bool active = false;
    CardChoicePurpose purpose = CardChoicePurpose::DiscardFromHand;
    int requiredCount = 0;
    std::string promptTitle;
    std::vector<CardInstance> candidates;
};

struct PlayerCombatSlot {
    Player* player = nullptr;
    std::vector<CardInstance> drawPile;
    std::vector<CardInstance> hand;
    std::vector<CardInstance> discardPile;
    std::vector<CardInstance> exhaustPile;
    PendingCardChoice pendingChoice;
    std::optional<CardInstance> inFlightCard;
    bool inFlightIsAttack = false;
    bool inFlightIsPower = false;
    MonsterInstanceId inFlightTarget;
    PlayerId inFlightTargetAlly;
    bool discardedThisTurn = false;
    bool turnEnded = false;
    bool turnForcedEnded = false;
    int cardsPlayedThisTurn = 0;
};

/**
 * @brief Pure C++17 Slay the Spire combat simulation engine supporting both solo and up to 4-player co-op.
 */
class CombatEngine {
    friend class RunStateSnapshot;
public:
    static constexpr std::size_t kMaxHandSize = 10;

    CombatEngine(Player& player, TypedEventBus& bus, ScopedRng& rng);
    CombatEngine(std::vector<Player*> partyPlayers, TypedEventBus& bus, ScopedRng& rng);

    void startCombat(const std::vector<CardInstance>& masterDeck,
                     std::vector<Monster> encounterMonsters,
                     bool isElite = false,
                     bool isBoss = false);

    void startCoopCombat(const std::vector<std::vector<CardInstance>>& masterDecks,
                         std::vector<Monster> encounterMonsters,
                         bool isElite = false,
                         bool isBoss = false);

    // Player actions (solo defaults to primary player slots_[0])
    bool canPlayCard(CardInstanceId cardUid, MonsterInstanceId target = MonsterInstanceId::invalid(), std::string* outReason = nullptr) const;
    bool playCard(CardInstanceId cardUid, MonsterInstanceId target = MonsterInstanceId::invalid());
    bool resolvePendingCardChoice(const std::vector<CardInstanceId>& chosenUids);
    bool usePotion(int slotIndex, MonsterInstanceId target = MonsterInstanceId::invalid());
    bool endPlayerTurn();

    // Multiplayer-aware player actions
    bool canPlayCardAs(PlayerId actorId,
                       CardInstanceId cardUid,
                       MonsterInstanceId target = MonsterInstanceId::invalid(),
                       PlayerId targetAlly = PlayerId::invalid(),
                       std::string* outReason = nullptr) const;
    bool canSelectCardAs(PlayerId actorId,
                         CardInstanceId cardUid,
                         std::string* outReason = nullptr) const;
    bool playCardAs(PlayerId actorId,
                    CardInstanceId cardUid,
                    MonsterInstanceId target = MonsterInstanceId::invalid(),
                    PlayerId targetAlly = PlayerId::invalid());
    bool resolvePendingCardChoiceAs(PlayerId actorId, const std::vector<CardInstanceId>& chosenUids);
    bool usePotionAs(PlayerId actorId,
                     int slotIndex,
                     MonsterInstanceId target = MonsterInstanceId::invalid(),
                     PlayerId targetAlly = PlayerId::invalid());
    bool endPlayerTurnAs(PlayerId actorId);
    bool setPlayerTurnReady(PlayerId actorId, bool ready);

    bool hasPendingCardChoice() const noexcept { return slots_[0].pendingChoice.active; }
    bool hasPendingCardChoice(PlayerId actorId) const;
    bool hasAnyPendingCardChoice() const noexcept;
    PlayerId pendingCardChoicePlayer() const noexcept;
    bool isPlayerTurnForcedEnded(PlayerId actorId) const;
    const PendingCardChoice& pendingCardChoice() const noexcept { return slots_[0].pendingChoice; }

    // Execution control
    void flushActions();
    bool stepVisual(float dt); // Returns true while actions remain or delay timer active

    // Accessors
    CombatPhase phase() const noexcept { return fsm_.currentState(); }
    void forcePhase(CombatPhase p) noexcept { fsm_.forceState(p); }
    bool isCombatOver() const noexcept {
        return fsm_.currentState() == CombatPhase::Victory || fsm_.currentState() == CombatPhase::Defeat;
    }
    bool isVictory() const noexcept { return fsm_.currentState() == CombatPhase::Victory; }
    bool isDefeat() const noexcept { return fsm_.currentState() == CombatPhase::Defeat; }
    int turnNumber() const noexcept { return turnNumber_; }
    bool isElite() const noexcept { return isElite_; }
    bool isBoss() const noexcept { return isBoss_; }
    bool isMultiplayer() const noexcept { return slots_.size() > 1; }
    int totalDamageDealt() const noexcept { return totalDamageDealt_; }
    int monstersKilled() const noexcept { return monstersKilled_; }

    Player& player() noexcept { return *slots_[0].player; }
    const Player& player() const noexcept { return *slots_[0].player; }
    std::vector<Player*> party() const;
    std::vector<Player*> livingPlayers() const;
    Player* findPlayer(PlayerId id);
    const Player* findPlayer(PlayerId id) const;
    PlayerCombatSlot* slotFor(PlayerId id);
    const PlayerCombatSlot* slotFor(PlayerId id) const;

    TypedEventBus& bus() noexcept { return bus_; }
    ActionPipeline<CombatEngine>& actions() noexcept { return actions_; }
    const ActionPipeline<CombatEngine>& actions() const noexcept { return actions_; }
    ScopedRng& rng() noexcept { return rng_; }
    TurnSyncBarrier& turnBarrier() noexcept { return turnBarrier_; }

    const std::vector<Monster>& monsters() const noexcept { return monsters_; }
    std::vector<Monster>& monsters() noexcept { return monsters_; }
    Monster* findMonster(MonsterInstanceId uid);
    const Monster* findMonster(MonsterInstanceId uid) const;
    Monster* pickRandomLivingMonster();

    const std::vector<CardInstance>& hand() const noexcept { return slots_[0].hand; }
    const std::vector<CardInstance>& drawPile() const noexcept { return slots_[0].drawPile; }
    const std::vector<CardInstance>& discardPile() const noexcept { return slots_[0].discardPile; }
    const std::vector<CardInstance>& exhaustPile() const noexcept { return slots_[0].exhaustPile; }
    const std::vector<CardInstance>& handOf(PlayerId actorId) const;
    const std::vector<CardInstance>& drawPileOf(PlayerId actorId) const;
    const std::vector<CardInstance>& discardPileOf(PlayerId actorId) const;
    const std::vector<CardInstance>& exhaustPileOf(PlayerId actorId) const;
    const PendingCardChoice& pendingCardChoiceOf(PlayerId actorId) const;
    bool isPlayerTurnReady(PlayerId actorId) const;
    int livingReadyCount() const;
    int livingPlayerCount() const;
    std::vector<CardInstance> allCombatCards() const;
    std::vector<CardInstance> allCombatCards(PlayerId actorId) const;

    const CardInstance* findCardInHand(CardInstanceId uid) const;
    const CardInstance* findCardInHand(PlayerId actorId, CardInstanceId uid) const;
    int effectiveCardCost(const CardInstance& card) const;
    int effectiveCardCostFor(const Player& p, const CardInstance& card) const;
    TargetType effectiveCardTarget(const CardInstance& card) const;
    TargetType effectiveCardTargetFor(const Player& p, const CardInstance& card) const;
    bool isRestrictedByRinging() const noexcept { return isRestrictedByRinging(PlayerId(1)); }
    bool isRestrictedByRinging(PlayerId actorId) const noexcept;
    bool isRestrictedByVelvetChoker() const noexcept {
        return isRestrictedByVelvetChoker(slots_.empty() || !slots_[0].player ? PlayerId(1) : slots_[0].player->uid);
    }
    bool isRestrictedByVelvetChoker(PlayerId actorId) const noexcept;
    int cardsPlayedThisTurn(PlayerId actorId) const noexcept;
    int previewDamage(const CardInstance& card, const Monster* target) const;
    int previewDamageFor(PlayerId actorId, const CardInstance& card, const Monster* target) const;
    int previewBlock(const CardInstance& card) const;
    int previewBlockFor(PlayerId actorId, const CardInstance& card) const;

    // Internal callbacks invoked by CombatActions
    void drawCardsImmediate(int count, PlayerId actorId = PlayerId(1));
    void addTempCard(const std::string& cardId, int pileDestInt, bool upgraded, PlayerId actorId = PlayerId(1));
    void addTempCard(const std::string& cardId, PileDestination dest, bool upgraded, PlayerId actorId = PlayerId(1));
    bool hasCardInCombatPiles(const std::string& defId, PlayerId actorId = PlayerId(1)) const;
    bool retrieveCardToHand(const std::string& defId, PlayerId actorId = PlayerId(1));
    void refreshHandDisplay(PlayerId actorId = PlayerId(1));
    void exhaustCard(CardInstance card, PlayerId actorId = PlayerId(1));
    void exhaustRandomCardFromHand(PlayerId actorId = PlayerId(1));
    void discardRandomCardsFromHand(int count, PlayerId actorId = PlayerId(1));
    void upgradeCardsInHand(bool allCards, PlayerId actorId = PlayerId(1));
    void upgradeAllCombatCards(PlayerId actorId = PlayerId(1));
    void addDiscoveryCard(bool zeroCostThisTurn, PlayerId actorId = PlayerId(1));
    void addRandomCardToHand(CardType filterType,
                             bool anyType,
                             bool colorlessOnly,
                             bool zeroCostThisTurn,
                             bool upgraded,
                             PlayerId actorId = PlayerId(1));
    void randomizeHandCosts(PlayerId actorId = PlayerId(1));
    void playTopDrawPileCards(int count, PlayerId actorId = PlayerId(1));
    void discardAllAndDraw(PlayerId actorId = PlayerId(1));
    void shuffleAllToDrawPile(PlayerId actorId = PlayerId(1));
    void makeRandomHandCardFree(PlayerId actorId = PlayerId(1));
    void seekFromDrawToHand(int count, PlayerId actorId = PlayerId(1));
    void retrieveFromDiscardToHand(int count, bool freeThisTurn, PlayerId actorId = PlayerId(1));
    void exhaustEntireHand(PlayerId actorId = PlayerId(1));

    // God mode / arena controls
    MonsterInstanceId spawnMonster(Monster m, bool initAiAndIntent = true);
    bool instakillMonster(MonsterInstanceId uid, bool bypassUnawakened = true);
    bool setMonsterIntent(MonsterInstanceId uid, MonsterIntent intent, bool lockIntent = false);
    void beginCardChoice(CardChoicePurpose purpose, int count, const std::string& promptTitle, PlayerId actorId = PlayerId(1));
    void finishInFlightCardPlay(PlayerId actorId = PlayerId(1));
    void spawnSplitSlimes(MonsterInstanceId parentUid);

    // Defect Orb mechanics
    void channelOrb(OrbType type, PlayerId actorId = PlayerId(1));
    void evokeOrb(PlayerId actorId = PlayerId(1));
    void evokeAllOrbs(PlayerId actorId = PlayerId(1));
    void increaseOrbSlots(int delta, PlayerId actorId = PlayerId(1));
    void triggerStartOfTurnOrbs(Player& p);
    void triggerEndOfTurnOrbs(Player& p);

    // Fool Arrow / Aim / Impaled / Dislodge mechanics
    void shootArrow(MonsterInstanceId target, int baseDamage, PlayerId actorId = PlayerId(1));
    void dislodgeArrows(MonsterInstanceId target, PlayerId actorId = PlayerId(1));
    void dislodgeOneArrowFromMonster(MonsterInstanceId target);
    void returnArrowsFromMonster(Monster& m);
    void gainArrow(int delta, PlayerId actorId = PlayerId(1));

    // Lumine Elemental Aura & Reaction mechanics (Genshin-inspired)
    ElementType effectiveCardElement(const Player& p, const CardDef& def) const;
    void executeElementalAttack(MonsterInstanceId target,
                                int baseDamage,
                                ElementType elem,
                                int gauge,
                                bool heavyHit,
                                PlayerId actorId = PlayerId(1),
                                int extraFlat = 0,
                                bool ignoreBlock = false,
                                int shatterMult = 1,
                                bool* outReacted = nullptr);
    void applyElementToMonster(MonsterInstanceId target,
                               ElementType elem,
                               int gauge,
                               PlayerId actorId = PlayerId(1),
                               bool heavyHit = false,
                               bool fromSwirl = false,
                               int swirlDepth = 0,
                               int shatterMult = 1,
                               bool* outReacted = nullptr);
    void gainDendroCore(int count, PlayerId actorId = PlayerId(1));
    void detonateDendroCores(int maxCount,
                             ElementType catalyst,
                             MonsterInstanceId preferredTarget = MonsterInstanceId::invalid(),
                             PlayerId actorId = PlayerId(1));
    void onElementalReaction(Player& p,
                             Monster& m,
                             ElementalReactionType reaction,
                             ElementType triggerElem,
                             ElementType auraElem,
                             int bonusVal = 0);
    int countMonsterElementAuras(const Monster& m) const;
    void doubleMonsterElementAuras(MonsterInstanceId target, PlayerId actorId = PlayerId(1));
    void triggerMonsterElectroChargedTick(MonsterInstanceId target, PlayerId actorId = PlayerId(1));

    void onPlayerLostHp(int amount, PlayerId playerId = PlayerId(1));
    void recordPlayerDamageDealt(int dmg) noexcept { totalDamageDealt_ += dmg; }
    void onMonsterTookUnblockedDamage(Monster& m, int dmg, DamageType type = DamageType::Normal, PlayerId attackerId = PlayerId(1));
    void onMonsterDied(Monster& m);
    void onAllEnemiesFinishedTurn();
    void checkEndOfCombatConditions();

private:
    void setupStateMachine();
    void beginPlayerTurn();
    void finishPlayerTurn();
    void beginEnemyTurn();
    void reshuffleDiscardIntoDraw(PlayerCombatSlot& slot);
    void publishPileCounts(const PlayerCombatSlot& slot);
    void applyChoiceToCards(PlayerCombatSlot& slot, CardChoicePurpose purpose, const std::vector<CardInstanceId>& chosenUids);
    void triggerSlyOnDiscard(PlayerCombatSlot& slot, const CardInstance& discardedCard);
    bool dispatchCardEffects(PlayerCombatSlot& slot,
                             const CardInstance& card,
                             MonsterInstanceId target,
                             PlayerId targetAlly,
                             int xValue);

    std::vector<PlayerCombatSlot> slots_;
    TypedEventBus& bus_;
    ScopedRng& rng_;

    GenericStateMachine<CombatEngine, CombatPhase> fsm_;
    ActionPipeline<CombatEngine> actions_;
    TurnSyncBarrier turnBarrier_;
    IdGenerator<CardTag> cardIdGen_{1000};
    IdGenerator<MonsterTag> monsterIdGen_{100};

    std::vector<Monster> monsters_;

    int turnNumber_ = 0;
    bool isElite_ = false;
    bool isBoss_ = false;
    int totalDamageDealt_ = 0;
    int monstersKilled_ = 0;
    float visualWaitTimer_ = 0.0f;
    int slyDepth_ = 0;
};

} // namespace spire
