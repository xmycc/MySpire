#include "core/model/CombatEngine.h"
#include "core/model/CombatActions.h"
#include "core/model/ContentDatabase.h"
#include "core/model/DamageCalculator.h"
#include "core/model/DeveloperApi.h"
#include "core/model/MonsterAI.h"
#include "core/model/Potion.h"
#include "core/model/Relic.h"
#include "core/multiplayer/MultiplayerTypes.h"
#include <algorithm>
#include <cmath>

namespace spire {

CombatEngine::CombatEngine(Player& player, TypedEventBus& bus, ScopedRng& rng)
    : bus_(bus), rng_(rng), fsm_(*this, CombatPhase::Init) {
    PlayerCombatSlot s;
    s.player = &player;
    slots_.push_back(std::move(s));
    setupStateMachine();
}

CombatEngine::CombatEngine(std::vector<Player*> partyPlayers, TypedEventBus& bus, ScopedRng& rng)
    : bus_(bus), rng_(rng), fsm_(*this, CombatPhase::Init) {
    for (Player* p : partyPlayers) {
        if (!p) continue;
        PlayerCombatSlot s;
        s.player = p;
        slots_.push_back(std::move(s));
    }
    setupStateMachine();
}

void CombatEngine::setupStateMachine() {
    fsm_.registerLambdaState(CombatPhase::Init);
    fsm_.registerLambdaState(CombatPhase::PlayerTurnStart, [this](CombatEngine&) {
        beginPlayerTurn();
    });
    fsm_.registerLambdaState(CombatPhase::PlayerInput);
    fsm_.registerLambdaState(CombatPhase::ResolvingActions);
    fsm_.registerLambdaState(CombatPhase::WaitingForCardChoice);
    fsm_.registerLambdaState(CombatPhase::PlayerTurnEnd, [this](CombatEngine&) {
        finishPlayerTurn();
    });
    fsm_.registerLambdaState(CombatPhase::EnemyTurn, [this](CombatEngine&) {
        beginEnemyTurn();
    });
    fsm_.registerLambdaState(CombatPhase::Victory, [this](CombatEngine&) {
        actions_.clear();
        for (auto& s : slots_) {
            s.pendingChoice = PendingCardChoice{};
            s.inFlightCard.reset();
        }
        RelicHooks::onVictory(*this);
        for (auto& s : slots_) {
            if (!s.player) continue;
            s.player->powers().clear();
            s.player->clearBlock();
            s.player->downedInCombat = false;
        }
        bus_.publish(CombatEndedEvent{true});
    });
    fsm_.registerLambdaState(CombatPhase::Defeat, [this](CombatEngine&) {
        actions_.clear();
        for (auto& s : slots_) {
            s.pendingChoice = PendingCardChoice{};
            s.inFlightCard.reset();
        }
        bus_.publish(CombatEndedEvent{false});
    });
}

void CombatEngine::startCombat(const std::vector<CardInstance>& masterDeck,
                               std::vector<Monster> encounterMonsters,
                               bool isElite,
                               bool isBoss) {
    startCoopCombat({masterDeck}, std::move(encounterMonsters), isElite, isBoss);
}

void CombatEngine::startCoopCombat(const std::vector<std::vector<CardInstance>>& masterDecks,
                                   std::vector<Monster> encounterMonsters,
                                   bool isElite,
                                   bool isBoss) {
    isElite_ = isElite;
    isBoss_ = isBoss;
    turnNumber_ = 0;
    totalDamageDealt_ = 0;
    monstersKilled_ = 0;
    visualWaitTimer_ = 0.0f;
    actions_.clear();

    std::uint32_t maxUid = 1;
    for (std::size_t idx = 0; idx < slots_.size(); ++idx) {
        auto& s = slots_[idx];
        Player& p = *s.player;
        p.clearBlock();
        p.powers().clear();
        p.downedInCombat = !p.isAlive();
        p.combatHpLossCount = 0;
        p.attacksPlayedThisCombat = 0;
        p.attacksPlayedThisTurn = 0;
        p.hpLostThisTurn = 0;
        p.starsGainedThisTurn = 0;
        p.stars = 0;
        p.forgeBonus = 0;
        p.ostyHp = 0;
        p.ostyMaxHp = 0;
        p.cardsExhaustedThisCombat = 0;
        p.slyPlayedThisTurn = 0;
        p.orbs.clear();
        p.maxOrbSlots = (p.characterClass == CharacterClass::Defect) ? 3 : 0;
        if (p.characterClass == CharacterClass::Fool) {
            p.maxArrows = 1;
            p.arrows = 1;
        } else {
            p.maxArrows = 0;
            p.arrows = 0;
        }
        // Per-combat Lumine counters
        p.dendroCores = 0;
        p.maxDendroCores = 5;
        p.reactionsTriggeredThisTurn = 0;
        p.reactionsTriggeredThisCombat = 0;
        p.distinctReactionsMaskThisTurn = 0;
        p.starResonanceDrawsThisTurn = 0;
        p.pyroRefundUsedThisTurn = 0;
        p.wandererEnergyUsedThisTurn = false;
        p.primPrismUsedThisTurn = false;
        p.dullBladeUsedThisTurn = false;
        p.firstReactionThisTurn = false;
        p.firstReactionThisCombat = false;
        p.lotusEnhancedThisTurn = false;
        p.energy = p.maxEnergy;

        s.discardedThisTurn = false;
        s.turnEnded = false;
        s.turnForcedEnded = false;
        s.cardsPlayedThisTurn = 0;
        s.pendingChoice = PendingCardChoice{};
        s.inFlightCard.reset();
        s.inFlightIsAttack = false;
        s.inFlightIsPower = false;
        s.inFlightTarget = MonsterInstanceId::invalid();
        s.inFlightTargetAlly = PlayerId::invalid();
        s.drawPile.clear();
        s.hand.clear();
        s.discardPile.clear();
        s.exhaustPile.clear();

        if (idx < masterDecks.size()) {
            std::vector<CardInstance> innateCards;
            std::vector<CardInstance> normalCards;
            for (CardInstance c : masterDecks[idx]) {
                c.combatCostDelta = 0;
                c.combatDamageBonus = 0;
                c.tempTurnCost = -1;
                if (!c.uid.isValid()) {
                    c.uid = CardInstanceId(maxUid++);
                } else if (c.uid.value() >= maxUid) {
                    maxUid = c.uid.value() + 1;
                }
                if (c.isInnate()) {
                    innateCards.push_back(std::move(c));
                } else {
                    normalCards.push_back(std::move(c));
                }
            }
            rng_.stream(RngChannel::Shuffle).shuffle(normalCards);
            rng_.stream(RngChannel::Shuffle).shuffle(innateCards);
            s.drawPile = std::move(normalCards);
            for (auto& ic : innateCards) {
                s.drawPile.push_back(std::move(ic));
            }
        }
    }
    cardIdGen_.reset(std::max<std::uint32_t>(1000, maxUid + 10));

    monsters_ = std::move(encounterMonsters);
    const int partyCount = static_cast<int>(slots_.size());
    std::uint32_t maxM = 1;
    for (int i = 0; i < static_cast<int>(monsters_.size()); ++i) {
        auto& m = monsters_[i];
        m.slotIndex = i;
        if (partyCount > 1) {
            const int scaledMax = CoopScaling::scaleEnemyHp(m.maxHp(), partyCount);
            const int scaledHp = CoopScaling::scaleEnemyHp(m.hp(), partyCount);
            m.initHp(scaledHp, scaledMax);
        }
        if (!m.uid.isValid()) {
            m.uid = MonsterInstanceId(maxM++);
        } else if (m.uid.value() >= maxM) {
            maxM = m.uid.value() + 1;
        }
        MonsterAIRegistry::initMonster(m, *this, rng_.stream(RngChannel::CombatAI));
        MonsterAIRegistry::rollIntent(m, player(), rng_.stream(RngChannel::CombatAI));
    }
    monsterIdGen_.reset(std::max<std::uint32_t>(100, maxM + 10));

    fsm_.start(CombatPhase::Init);
    bus_.publish(CombatStartedEvent{isElite_, isBoss_});
    RelicHooks::onCombatStart(*this);
    fsm_.transitionTo(CombatPhase::PlayerTurnStart);
}

void CombatEngine::beginPlayerTurn() {
    if (isCombatOver()) return;
    turnNumber_ += 1;

    for (auto& m : monsters_) {
        m.attacksReceivedByPlayerThisTurn.clear();
        if (m.powers().has(PowerId::Flanking)) {
            m.powers().remove(PowerId::Flanking);
            bus_.publish(PowerChangedEvent{false, m.uid, PowerId::Flanking, 0, -1});
        }
        m.flankingSource = PlayerId::invalid();
    }

    std::vector<PlayerId> livingIds;
    for (auto& s : slots_) {
        Player& p = *s.player;
        if (!p.isAlive()) {
            s.turnEnded = true;
            s.turnForcedEnded = false;
            continue;
        }
        livingIds.push_back(p.uid);
        s.discardedThisTurn = false;
        s.turnEnded = false;
        s.turnForcedEnded = false;
        s.cardsPlayedThisTurn = 0;
        p.attacksPlayedThisTurn = 0;
        p.hpLostThisTurn = 0;
        p.starsGainedThisTurn = 0;
        p.reactionsTriggeredThisTurn = 0;
        p.distinctReactionsMaskThisTurn = 0;
        p.starResonanceDrawsThisTurn = 0;
        p.pyroRefundUsedThisTurn = 0;
        p.wandererEnergyUsedThisTurn = false;
        p.primPrismUsedThisTurn = false;
        p.dullBladeUsedThisTurn = false;
        p.firstReactionThisTurn = false;
        p.lotusEnhancedThisTurn = false;

        if (p.powers().has(PowerId::FlameBarrier)) {
            p.powers().remove(PowerId::FlameBarrier);
            bus_.publish(PowerChangedEvent{true, MonsterInstanceId::invalid(), PowerId::FlameBarrier, 0, -1, p.uid});
        }

        if (!p.powers().has(PowerId::Barricade)) {
            if (p.powers().has(PowerId::Blur)) {
                p.powers().apply(PowerId::Blur, -1, false);
                bus_.publish(PowerChangedEvent{true, MonsterInstanceId::invalid(), PowerId::Blur, p.powers().get(PowerId::Blur), -1, p.uid});
            } else if (p.powers().has(PowerId::LumineRockRetain)) {
                const int retainCap = p.powers().get(PowerId::LumineRockRetain);
                const int prevBlock = p.block();
                const int keep = std::min(prevBlock, retainCap);
                p.setBlock(keep);
                if (prevBlock > keep) {
                    bus_.publish(BlockClearedEvent{true, MonsterInstanceId::invalid(), prevBlock - keep, p.uid});
                }
            } else {
                const int prevBlock = p.block();
                p.clearBlock();
                if (prevBlock > 0) {
                    bus_.publish(BlockClearedEvent{true, MonsterInstanceId::invalid(), prevBlock, p.uid});
                }
            }
        }
        p.energy = p.maxEnergy;
        if (p.powers().has(PowerId::NextTurnEnergy)) {
            p.energy += p.powers().get(PowerId::NextTurnEnergy);
            p.powers().remove(PowerId::NextTurnEnergy);
            bus_.publish(PowerChangedEvent{true, MonsterInstanceId::invalid(), PowerId::NextTurnEnergy, 0, -1, p.uid});
        }
        triggerStartOfTurnOrbs(p);
        bus_.publish(EnergyChangedEvent{p.energy, p.maxEnergy, p.uid});
    }

    turnBarrier_.reset(livingIds);
    bus_.publish(TurnChangedEvent{turnNumber_, true});

    for (auto& s : slots_) {
        Player& p = *s.player;
        if (!p.isAlive()) continue;
        const PlayerId pid = p.uid;

        if (p.powers().has(PowerId::NextTurnBlock)) {
            const int ntb = p.powers().get(PowerId::NextTurnBlock);
            p.powers().remove(PowerId::NextTurnBlock);
            actions_.emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), ntb, pid);
        }
        if (p.powers().has(PowerId::DemonForm)) {
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Strength,
                                                     p.powers().get(PowerId::DemonForm), false, pid);
        }
        if (p.powers().has(PowerId::NoxiousFumes)) {
            const int fumes = p.powers().get(PowerId::NoxiousFumes);
            for (const auto& m : monsters_) {
                if (m.isAlive()) {
                    actions_.emplaceBottom<ApplyPoisonAction>(m.uid, fumes, false, pid);
                }
            }
        }
        if (p.powers().has(PowerId::InfiniteBlades)) {
            actions_.emplaceBottom<AddTempCardAction>("shiv", PileDestination::Hand, false,
                                                      p.powers().get(PowerId::InfiniteBlades), pid);
        }
        if (p.powers().has(PowerId::Reanimate)) {
            const int rAmt = p.powers().get(PowerId::Reanimate);
            actions_.emplaceBottom<SummonOstyAction>(rAmt, pid);
            actions_.emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), rAmt, pid);
        }
        if (p.powers().has(PowerId::NextTurnStars)) {
            const int nts = p.powers().get(PowerId::NextTurnStars);
            p.powers().remove(PowerId::NextTurnStars);
            bus_.publish(PowerChangedEvent{true, MonsterInstanceId::invalid(), PowerId::NextTurnStars, 0, -nts, pid});
            actions_.emplaceBottom<GainStarsAction>(nts, pid);
        }
        if (p.powers().has(PowerId::Furnace)) {
            actions_.emplaceBottom<ForgeAction>(p.powers().get(PowerId::Furnace), pid);
        }
        if (p.powers().has(PowerId::Genesis)) {
            actions_.emplaceBottom<GainStarsAction>(p.powers().get(PowerId::Genesis), pid);
        }
        if (p.powers().has(PowerId::LichForm)) {
            const int lf = p.powers().get(PowerId::LichForm);
            actions_.emplaceBottom<SummonOstyAction>(4, pid);
            for (const auto& m : monsters_) {
                if (m.isAlive()) {
                    actions_.emplaceBottom<ApplyPowerAction>(false, m.uid, PowerId::Doom, lf, false, pid);
                }
            }
        }
        if (p.powers().has(PowerId::StarEmperor)) {
            const int se = p.powers().get(PowerId::StarEmperor);
            actions_.emplaceBottom<GainStarsAction>(1, pid);
            actions_.emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), se, pid);
            actions_.emplaceBottom<DrawCardsAction>(1, pid);
        }
        if (p.powers().has(PowerId::LumineDendroMastery)) {
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::ElementalMastery,
                                                     p.powers().get(PowerId::LumineDendroMastery), false, pid);
        }
        if (p.powers().has(PowerId::LumineLotusLamp)) {
            const int ll = p.powers().get(PowerId::LumineLotusLamp);
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::ElementalMastery, ll, false, pid);
            for (const auto& m : monsters_) {
                if (m.isAlive()) {
                    actions_.emplaceBottom<ApplyElementAction>(m.uid, ElementType::Dendro, 1, pid);
                }
            }
        }
        if (p.powers().has(PowerId::LuminePrimordialPower)) {
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::ElementalMastery,
                                                     p.powers().get(PowerId::LuminePrimordialPower), false, pid);
        }
        if (p.powers().has(PowerId::CreativeAI)) {
            const int ca = p.powers().get(PowerId::CreativeAI);
            for (int i = 0; i < ca; ++i) {
                addRandomCardToHand(CardType::Power, false, false, false, false, pid);
            }
        }
        if (p.powers().has(PowerId::HelloWorld)) {
            const int hw = p.powers().get(PowerId::HelloWorld);
            auto pool = ContentDatabase::instance().cardsByRarity(CardRarity::Common, p.characterClass, true, isMultiplayer());
            if (!pool.empty()) {
                for (int i = 0; i < hw; ++i) {
                    const CardDef* picked = pool[static_cast<std::size_t>(
                        rng_.stream(RngChannel::Card).nextInt(0, static_cast<int>(pool.size()) - 1))];
                    addTempCard(picked->id, PileDestination::Hand, false, pid);
                }
            }
        }

        int drawCount = 5;
        if (p.powers().has(PowerId::MachineLearning)) {
            drawCount += p.powers().get(PowerId::MachineLearning);
        }
        if (turnNumber_ == 1 && p.hasRelic("big_mushroom")) {
            drawCount = std::max(1, drawCount - 2);
            bus_.publish(RelicTriggeredEvent{"big_mushroom", pid});
        }
        if (p.powers().has(PowerId::NextTurnDraw)) {
            drawCount += p.powers().get(PowerId::NextTurnDraw);
            p.powers().remove(PowerId::NextTurnDraw);
            bus_.publish(PowerChangedEvent{true, MonsterInstanceId::invalid(), PowerId::NextTurnDraw, 0, -1, pid});
        }
        actions_.emplaceBottom<DrawCardsAction>(drawCount, pid);
    }

    RelicHooks::onPlayerTurnStart(*this, turnNumber_);
    fsm_.transitionTo(CombatPhase::PlayerInput);
}

int CombatEngine::effectiveCardCost(const CardInstance& card) const {
    return effectiveCardCostFor(player(), card);
}

int CombatEngine::effectiveCardCostFor(const Player& p, const CardInstance& card) const {
    int c = card.cost();
    if (card.defId == "sovereign_blade" && p.powers().has(PowerId::SeekingEdge) && c > 0) {
        c = std::max(0, c - 1);
    }
    return c;
}

TargetType CombatEngine::effectiveCardTarget(const CardInstance& card) const {
    return effectiveCardTargetFor(player(), card);
}

TargetType CombatEngine::effectiveCardTargetFor(const Player& p, const CardInstance& card) const {
    const auto* d = card.def();
    if (!d) return TargetType::None;
    if (card.defId == "sovereign_blade" && p.powers().has(PowerId::SeekingEdge)) {
        return TargetType::AllEnemies;
    }
    return d->target;
}

bool CombatEngine::isRestrictedByRinging(PlayerId actorId) const noexcept {
    const PlayerCombatSlot* s = slotFor(actorId);
    if (!s || !s->player) return false;
    return s->player->powers().has(PowerId::Ringing) && s->cardsPlayedThisTurn >= 1;
}

bool CombatEngine::isRestrictedByVelvetChoker(PlayerId actorId) const noexcept {
    const PlayerCombatSlot* s = slotFor(actorId);
    if (!s || !s->player) return false;
    return s->player->hasRelic("velvet_choker") && s->cardsPlayedThisTurn >= 6;
}

int CombatEngine::cardsPlayedThisTurn(PlayerId actorId) const noexcept {
    const PlayerCombatSlot* s = slotFor(actorId);
    return s ? s->cardsPlayedThisTurn : 0;
}

bool CombatEngine::canPlayCard(CardInstanceId cardUid, MonsterInstanceId target, std::string* outReason) const {
    return canPlayCardAs(slots_[0].player->uid, cardUid, target, PlayerId::invalid(), outReason);
}

bool CombatEngine::canSelectCardAs(PlayerId actorId,
                                   CardInstanceId cardUid,
                                   std::string* outReason) const {
    if (isCombatOver()) {
        if (outReason) *outReason = "战斗已结束";
        return false;
    }
    const PlayerCombatSlot* slot = slotFor(actorId);
    if (!slot || !slot->player || !slot->player->isAlive()) {
        if (outReason) *outReason = "该玩家已倒地，无法行动";
        return false;
    }
    if (slot->pendingChoice.active) {
        if (outReason) *outReason = "请先完成当前卡牌选择！";
        return false;
    }
    if (hasAnyPendingCardChoice()) {
        const Player* waiter = findPlayer(pendingCardChoicePlayer());
        if (outReason) *outReason = "等待队友 [" + (waiter ? waiter->name() : std::string("队友")) + "] 选择卡牌中...";
        return false;
    }
    if (slot->turnForcedEnded) {
        if (outReason) *outReason = "时间扭曲触发：本回合已强制结束，无法继续出牌！";
        return false;
    }
    if (slot->turnEnded) {
        if (outReason) *outReason = "你已结束回合，点击「取消结束」后可继续出牌！";
        return false;
    }
    if (fsm_.currentState() != CombatPhase::PlayerInput && fsm_.currentState() != CombatPhase::ResolvingActions) {
        if (outReason) *outReason = "当前不是玩家回合！";
        return false;
    }
    if (isRestrictedByRinging(actorId)) {
        if (outReason) *outReason = "耳鸣状态：本回合最多只能打出 1 张牌！";
        return false;
    }
    if (isRestrictedByVelvetChoker(actorId)) {
        if (outReason) *outReason = "天鹅绒颈圈：每回合最多只能打出 6 张牌！";
        return false;
    }
    const CardInstance* card = findCardInHand(actorId, cardUid);
    if (!card) {
        if (outReason) *outReason = "手牌中未找到该卡牌";
        return false;
    }
    if (!card->isPlayableType()) {
        if (outReason) *outReason = "状态/诅咒牌无法打出！";
        return false;
    }
    const Player& p = *slot->player;
    const int c = effectiveCardCostFor(p, *card);
    if (!card->isXCost() && p.energy < c) {
        if (outReason) *outReason = "能量不足！（需要 " + std::to_string(c) + " 点）";
        return false;
    }
    const int sCost = card->starCost();
    if (sCost > 0 && p.stars < sCost) {
        if (outReason) *outReason = "星辰不足！（需要 " + std::to_string(sCost) + " 颗）";
        return false;
    }
    return true;
}

bool CombatEngine::canPlayCardAs(PlayerId actorId,
                                 CardInstanceId cardUid,
                                 MonsterInstanceId target,
                                 PlayerId,
                                 std::string* outReason) const {
    if (!canSelectCardAs(actorId, cardUid, outReason)) {
        return false;
    }
    if (!actions_.isIdle()) {
        if (outReason) *outReason = "动作正在结算中，请稍候";
        return false;
    }
    const PlayerCombatSlot* slot = slotFor(actorId);
    const CardInstance* card = findCardInHand(actorId, cardUid);
    if (!slot || !slot->player || !card) {
        if (outReason) *outReason = "手牌中未找到该卡牌";
        return false;
    }
    const Player& p = *slot->player;
    if (effectiveCardTargetFor(p, *card) == TargetType::SingleEnemy) {
        const Monster* m = findMonster(target);
        if (!m || !m->isAlive()) {
            if (outReason) *outReason = "请选择有效目标敌人！";
            return false;
        }
    }
    return true;
}

bool CombatEngine::playCard(CardInstanceId cardUid, MonsterInstanceId target) {
    return playCardAs(slots_[0].player->uid, cardUid, target, PlayerId::invalid());
}

bool CombatEngine::playCardAs(PlayerId actorId,
                              CardInstanceId cardUid,
                              MonsterInstanceId target,
                              PlayerId targetAlly) {
    if (!canPlayCardAs(actorId, cardUid, target, targetAlly)) {
        return false;
    }
    PlayerCombatSlot* slotPtr = slotFor(actorId);
    if (!slotPtr) return false;
    PlayerCombatSlot& slot = *slotPtr;
    Player& p = *slot.player;

    auto it = std::find_if(slot.hand.begin(), slot.hand.end(),
                           [cardUid](const CardInstance& c) { return c.uid == cardUid; });
    if (it == slot.hand.end()) return false;

    slot.inFlightCard = std::move(*it);
    slot.hand.erase(it);
    CardInstance& card = *slot.inFlightCard;

    const auto* def = card.def();
    if (!def) {
        slot.inFlightCard.reset();
        return false;
    }

    int xValue = 0;
    if (card.isXCost()) {
        xValue = p.energy;
        p.energy = 0;
    } else {
        p.energy = std::max(0, p.energy - effectiveCardCostFor(p, card));
    }
    bus_.publish(EnergyChangedEvent{p.energy, p.maxEnergy, p.uid});

    const int spentStars = card.starCost();
    if (spentStars > 0) {
        p.stars = std::max(0, p.stars - spentStars);
        bus_.publish(StarChangedEvent{p.stars, p.uid});
        if (p.powers().has(PowerId::ChildOfStars)) {
            const int cosBlk = spentStars * p.powers().get(PowerId::ChildOfStars);
            actions_.emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), cosBlk, p.uid);
        }
    }

    slot.cardsPlayedThisTurn += 1;
    slot.inFlightIsAttack = (def->type == CardType::Attack);
    if (slot.inFlightIsAttack) {
        p.attacksPlayedThisTurn += 1;
    }
    slot.inFlightIsPower = (def->type == CardType::Power);
    slot.inFlightTarget = target;
    slot.inFlightTargetAlly = targetAlly;

    // Gremlin Nob Enrage triggers whenever a Skill is played!
    if (def->type == CardType::Skill) {
        for (const auto& m : monsters_) {
            if (m.isAlive() && m.powers().has(PowerId::Enrage)) {
                const int enrageAmt = m.powers().get(PowerId::Enrage);
                actions_.emplaceBottom<ApplyPowerAction>(false, m.uid, PowerId::Strength, enrageAmt, false);
            }
        }
    }

    // Awakened One Curiosity triggers whenever a Power card is played!
    if (def->type == CardType::Power) {
        for (const auto& m : monsters_) {
            if (m.isAlive() && m.powers().has(PowerId::Curiosity)) {
                const int curAmt = m.powers().get(PowerId::Curiosity);
                actions_.emplaceBottom<ApplyPowerAction>(false, m.uid, PowerId::Strength, curAmt, false);
            }
        }
    }

    // Chosen Hex shuffles Dazed when playing non-Attack cards!
    if (def->type != CardType::Attack && p.powers().has(PowerId::Hex)) {
        actions_.emplaceBottom<AddTempCardAction>("dazed", PileDestination::DrawRandom, false, p.powers().get(PowerId::Hex), p.uid);
    }

    // After Image triggers before card effect (e.g. helps Body Slam)
    if (p.powers().has(PowerId::AfterImage)) {
        actions_.emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), p.powers().get(PowerId::AfterImage), p.uid);
    }

    // Mummified Hand: playing a Power makes 1 random card in hand cost 0 this turn
    if (def->type == CardType::Power && p.hasRelic("mummified_hand")) {
        makeRandomHandCardFree(p.uid);
        bus_.publish(RelicTriggeredEvent{"mummified_hand", p.uid});
    }

    // Resolve card-specific effects (supporting Replay & LumineDoubleElem)
    const int effCostPlayed = effectiveCardCostFor(p, card);
    const ElementType playedElem = effectiveCardElement(p, *def);
    int totalPlays = 1;
    if (def->customEffects.empty()) {
        totalPlays += card.totalReplay();
    }
    if (playedElem != ElementType::None && p.powers().has(PowerId::LumineDoubleElem)) {
        const int extra = p.powers().get(PowerId::LumineDoubleElem);
        p.powers().apply(PowerId::LumineDoubleElem, -1, false);
        bus_.publish(PowerChangedEvent{true, MonsterInstanceId::invalid(), PowerId::LumineDoubleElem,
                                       p.powers().get(PowerId::LumineDoubleElem), -1, p.uid});
        if (extra > 0) totalPlays += 1;
    }

    const int blk = previewBlockFor(p.uid, card);
    for (int playIdx = 0; playIdx < totalPlays; ++playIdx) {
        if (blk > 0) {
            actions_.emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), blk, p.uid);
        }
        dispatchCardEffects(slot, card, target, targetAlly, xValue);
    }

    // Lumine passive triggers on card play
    if (def->type == CardType::Attack && playedElem != ElementType::None && !p.dullBladeUsedThisTurn && p.hasRelic("dull_blade_sheath")) {
        p.dullBladeUsedThisTurn = true;
        bus_.publish(RelicTriggeredEvent{"dull_blade_sheath", p.uid});
    }
    if (playedElem != ElementType::None && effCostPlayed >= 2 && p.hasRelic("skyward_blade_relic")) {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::ElementalMastery, 1, false, p.uid);
        bus_.publish(RelicTriggeredEvent{"skyward_blade_relic", p.uid});
    }
    if (def->type == CardType::Attack && p.powers().has(PowerId::LumineElectroBurst)) {
        if (Monster* rm = pickRandomLivingMonster()) {
            actions_.emplaceBottom<ElementalAttackAction>(rm->uid, p.powers().get(PowerId::LumineElectroBurst), ElementType::Electro, 1, false, p.uid);
        }
    }
    if ((effCostPlayed == 0 || def->rarity == CardRarity::Token) && !card.isXCost() && p.powers().has(PowerId::LumineResoundingThunder)) {
        if (Monster* rm = pickRandomLivingMonster()) {
            actions_.emplaceBottom<ElementalAttackAction>(rm->uid, p.powers().get(PowerId::LumineResoundingThunder), ElementType::Electro, 1, false, p.uid);
        }
    }

    // Thousand Cuts triggers on every played card (Thorns damage after card's own effects)
    if (p.powers().has(PowerId::ThousandCuts)) {
        actions_.emplaceBottom<DamageAllEnemiesAction>(p.powers().get(PowerId::ThousandCuts), false, true,
                                                       DamageType::Thorns, p.uid);
    }

    // Time Eater Time Warp countdown (12 -> 0 triggers +2 Strength and forces turn end)
    for (auto& m : monsters_) {
        if (!m.isAlive() || !m.powers().has(PowerId::TimeWarp)) continue;
        const int left = m.powers().get(PowerId::TimeWarp) - 1;
        if (left <= 0) {
            m.powers().set(PowerId::TimeWarp, 12);
            bus_.publish(PowerChangedEvent{false, m.uid, PowerId::TimeWarp, 12, 11});
            actions_.emplaceBottom<ApplyPowerAction>(false, m.uid, PowerId::Strength, 2, false);
            slot.turnEnded = true;
            slot.turnForcedEnded = true;
            turnBarrier_.setPlayerReady(p.uid, true);
            bus_.publish(PlayerTurnReadyEvent{p.uid, true});
        } else {
            m.powers().set(PowerId::TimeWarp, left);
            bus_.publish(PowerChangedEvent{false, m.uid, PowerId::TimeWarp, left, -1});
        }
    }

    // Move played card to destination & consume attack-tracking relics AFTER effects/choices resolve
    actions_.emplaceBottom<FinishCardPlayAction>(p.uid);

    const bool startExhausted = card.isExhaust();
    const CardType startType = def->type;
    const bool startAoe = (def->target == TargetType::AllEnemies);
    bus_.publish(CardPlayStartedEvent{card.uid, card.defId, target, startExhausted, startType, startAoe, p.uid});
    bus_.publish(HandChangedEvent{slot.hand.size(), p.uid});
    publishPileCounts(slot);
    return true;
}

bool CombatEngine::dispatchCardEffects(PlayerCombatSlot& slot,
                                       const CardInstance& card,
                                       MonsterInstanceId target,
                                       PlayerId targetAlly,
                                       int xValue) {
    Player& player = *slot.player;
    const PlayerId pid = player.uid;
    const auto* def = card.def();
    const std::string& id = card.defId;
    if (auto customFn = CardEffectRegistry::findEffect(id)) {
        customFn(*this, card, pid, target, targetAlly, xValue);
        return true;
    }
    const int blk = previewBlockFor(pid, card);
    const int wristBonus = (def && def->type == CardType::Attack && !card.isXCost() &&
                            effectiveCardCostFor(player, card) == 0 && player.hasRelic("wrist_blade"))
                               ? 4
                               : 0;
    CardInstance& mutableCard = *slot.inFlightCard;
    // --- Silent ---
    {
        bool matched = true;
        if (id == "strike_r" || id == "strike_g" || id == "shiv" || id == "slice" || id == "backstab" ||
        id == "carnage" || id == "bludgeon" || id == "dash" || id == "blood_for_blood" ||
        id == "iron_wave") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
    } else if (id == "neutralize" || id == "sucker_punch") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Weak, card.magic(), false, pid);
    } else if (id == "survivor") {
        actions_.emplaceBottom<RequestCardChoiceAction>(CardChoicePurpose::DiscardFromHand, 1,
                                                          "生存者：选择 1 张手牌丢弃", pid);
    } else if (id == "backflip") {
        actions_.emplaceBottom<DrawCardsAction>(card.magic(), pid);
    } else if (id == "acrobatics") {
        actions_.emplaceBottom<DrawCardsAction>(card.magic(), pid);
        actions_.emplaceBottom<RequestCardChoiceAction>(CardChoicePurpose::DiscardFromHand, 1,
                                                          "杂技：选择 1 张手牌丢弃", pid);
    } else if (id == "bane") {
        const Monster* m = findMonster(target);
        const int dmg = previewDamageFor(pid, card, m);
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<BaneSecondHitAction>(target, card.baseDamage(), pid, wristBonus);
    } else if (id == "blade_dance" || id == "cloak_and_dagger") {
        actions_.emplaceBottom<AddTempCardAction>("shiv", PileDestination::Hand, false, card.magic(), pid);
    } else if (id == "dagger_spray") {
        actions_.emplaceBottom<DamageAllEnemiesAction>(card.baseDamage(), false, false, DamageType::Normal, pid, wristBonus);
        actions_.emplaceBottom<DamageAllEnemiesAction>(card.baseDamage(), false, false, DamageType::Normal, pid, wristBonus);
    } else if (id == "dagger_throw") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<DrawCardsAction>(1, pid);
        actions_.emplaceBottom<RequestCardChoiceAction>(CardChoicePurpose::DiscardFromHand, 1,
                                                          "投掷匕首：选择 1 张手牌丢弃", pid);
    } else if (id == "deadly_poison") {
        actions_.emplaceBottom<ApplyPoisonAction>(target, card.magic(), false, pid);
    } else if (id == "dodge_and_roll") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::NextTurnBlock, blk, false, pid);
    } else if (id == "flying_knee") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::NextTurnEnergy, card.magic(), false, pid);
    } else if (id == "piercing_wail") {
        actions_.emplaceBottom<PiercingWailAction>(card.magic(), pid);
    } else if (id == "poisoned_stab") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<ApplyPoisonAction>(target, card.magic(), false, pid);
    } else if (id == "prepared") {
        actions_.emplaceBottom<DrawCardsAction>(card.magic(), pid);
        actions_.emplaceBottom<RequestCardChoiceAction>(
            CardChoicePurpose::DiscardFromHand, card.magic(),
            card.upgraded ? "早有准备+：选择 2 张手牌丢弃" : "早有准备：选择 1 张手牌丢弃", pid);
    } else if (id == "quick_slash") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<DrawCardsAction>(card.magic(), pid);
    } else if (id == "accuracy") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Accuracy, card.magic(), false, pid);
    } else if (id == "blur") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Blur, card.magic(), false, pid);
    } else if (id == "bouncing_flask") {
        for (int i = 0; i < card.magic(); ++i) {
            actions_.emplaceBottom<ApplyPoisonAction>(MonsterInstanceId::invalid(), 3, true, pid);
        }
    } else if (id == "catalyst") {
        const Monster* m = findMonster(target);
        if (m && m->powers().has(PowerId::Poison)) {
            const int curPoison = m->powers().get(PowerId::Poison);
            const int addAmt = curPoison * std::max(1, card.magic() - 1);
            actions_.emplaceBottom<ApplyPoisonAction>(target, addAmt, false, pid);
        }
    } else if (id == "footwork") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Dexterity, card.magic(), false, pid);
    } else if (id == "infinite_blades") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::InfiniteBlades, card.magic(), false, pid);
    } else if (id == "leg_sweep") {
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Weak, card.magic(), false, pid);
    } else if (id == "noxious_fumes") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::NoxiousFumes, card.magic(), false, pid);
    } else if (id == "predator") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::NextTurnDraw, card.magic(), false, pid);
    } else if (id == "skewer") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        for (int i = 0; i < xValue; ++i) {
            actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        }
    } else if (id == "sneaky_strike") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        if (slot.discardedThisTurn) {
            actions_.emplaceBottom<GainEnergyAction>(card.magic(), pid);
        }
    } else if (id == "adrenaline") {
        actions_.emplaceBottom<GainEnergyAction>(card.magic(), pid);
        actions_.emplaceBottom<DrawCardsAction>(2, pid);
    } else if (id == "after_image") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::AfterImage, card.magic(), false, pid);
    } else if (id == "die_die_die") {
        actions_.emplaceBottom<DamageAllEnemiesAction>(card.baseDamage(), false, false, DamageType::Normal, pid, wristBonus);
    } else if (id == "envenom") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Envenom, card.magic(), false, pid);
    } else if (id == "glass_knife") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        const int rawBase = card.upgraded ? def->upgradedDamage : def->damage;
        mutableCard.combatDamageBonus = std::max(-rawBase, mutableCard.combatDamageBonus - card.magic());
    } else if (id == "alchemize") {
        const auto& pots = ContentDatabase::instance().allPotions();
        if (!pots.empty() && static_cast<int>(player.potions.size()) < player.maxPotionSlots) {
            const int pidx = rng_.stream(RngChannel::Potion).nextInt(0, static_cast<int>(pots.size()) - 1);
            const std::string& potId = pots[static_cast<std::size_t>(pidx)].id;
            player.potions.push_back(PotionInstance{potId});
            bus_.publish(PotionUsedEvent{-1, potId, pid});
        }
    } else if (id == "terror") {
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Vulnerable, card.magic(), false, pid);
    } else if (id == "caltrops") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Thorns, card.magic(), false, pid);
    } else if (id == "malaise") {
        const int xAmt = xValue + card.magic();
        if (xAmt > 0) {
            actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Weak, xAmt, false, pid);
            actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Strength, -xAmt, false, pid);
        }
    } else if (id == "thousand_cuts") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::ThousandCuts, card.magic(), false, pid);
    } else {
        matched = false;
    }
    if (matched) return true;
    }
    // --- Ironclad ---
    {
        bool matched = true;
        if (id == "bash") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Vulnerable, card.magic(), false, pid);
    } else if (id == "anger") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<AddTempCardAction>("anger", PileDestination::Discard, card.upgraded, 1, pid);
    } else if (id == "cleave") {
        actions_.emplaceBottom<DamageAllEnemiesAction>(card.baseDamage(), false, false, DamageType::Normal, pid, wristBonus);
    } else if (id == "clothesline") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Weak, card.magic(), false, pid);
    } else if (id == "headbutt") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<RequestCardChoiceAction>(CardChoicePurpose::PutDiscardOnDrawTop, 1,
                                                          "头槌：选择弃牌堆中 1 张牌放到抽牌堆顶", pid);
    } else if (id == "heavy_blade") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
    } else if (id == "perfected_strike") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
    } else if (id == "pommel_strike") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<DrawCardsAction>(card.magic(), pid);
    } else if (id == "sword_boomerang") {
        for (int i = 0; i < card.magic(); ++i) {
            actions_.emplaceBottom<RandomEnemyDamageAction>(card.baseDamage(), pid, wristBonus);
        }
    } else if (id == "twin_strike") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
    } else if (id == "wild_strike") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<AddTempCardAction>("wound", PileDestination::DrawRandom, false, 1, pid);
    } else if (id == "body_slam") {
        actions_.emplaceBottom<BodySlamAction>(target, effectiveCardCostFor(player, card) == 0, pid);
    } else if (id == "armaments") {
        if (card.upgraded) {
            actions_.emplaceBottom<UpgradeHandAction>(true, pid);
        } else {
            actions_.emplaceBottom<RequestCardChoiceAction>(CardChoicePurpose::UpgradeInHand, 1,
                                                              "武装：选择 1 张手牌升级", pid);
        }
    } else if (id == "flex") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Strength, card.magic(), false, pid);
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::LoseStrengthEot, card.magic(), false, pid);
    } else if (id == "shrug_it_off") {
        actions_.emplaceBottom<DrawCardsAction>(1, pid);
    } else if (id == "true_grit") {
        if (card.upgraded) {
            actions_.emplaceBottom<RequestCardChoiceAction>(CardChoicePurpose::ExhaustFromHand, 1,
                                                              "坚毅+：选择 1 张手牌消耗", pid);
        } else {
            actions_.emplaceBottom<ExhaustRandomHandAction>(1, pid);
        }
    } else if (id == "warcry") {
        actions_.emplaceBottom<DrawCardsAction>(card.magic(), pid);
        actions_.emplaceBottom<RequestCardChoiceAction>(CardChoicePurpose::PutHandOnDrawTop, 1,
                                                          "战吼：选择 1 张手牌放到抽牌堆顶", pid);
    } else if (id == "hemokinesis") {
        actions_.emplaceBottom<DamageAction>(MonsterInstanceId::invalid(), card.magic(), DamageType::HpLoss, true, true, MonsterInstanceId::invalid(), pid);
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
    } else if (id == "rampage") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        mutableCard.combatDamageBonus += card.magic();
    } else if (id == "uppercut") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Weak, card.magic(), false, pid);
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Vulnerable, card.magic(), false, pid);
    } else if (id == "whirlwind") {
        for (int i = 0; i < xValue; ++i) {
            actions_.emplaceBottom<DamageAllEnemiesAction>(card.baseDamage(), false, false, DamageType::Normal, pid);
        }
    } else if (id == "battle_trance") {
        actions_.emplaceBottom<DrawCardsAction>(card.magic(), pid);
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::NoDraw, 1, false, pid);
    } else if (id == "disarm") {
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Strength, -card.magic(), false, pid);
    } else if (id == "entrench") {
        actions_.emplaceBottom<EntrenchAction>(pid);
    } else if (id == "flame_barrier") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::FlameBarrier, card.magic(), false, pid);
    } else if (id == "power_through") {
        actions_.emplaceBottom<AddTempCardAction>("wound", PileDestination::Hand, false, 2, pid);
    } else if (id == "seeing_red") {
        actions_.emplaceBottom<GainEnergyAction>(2, pid);
    } else if (id == "shockwave") {
        for (const auto& m : monsters_) {
            if (m.isAlive()) {
                actions_.emplaceBottom<ApplyPowerAction>(false, m.uid, PowerId::Weak, card.magic(), false, pid);
                actions_.emplaceBottom<ApplyPowerAction>(false, m.uid, PowerId::Vulnerable, card.magic(), false, pid);
            }
        }
    } else if (id == "spot_weakness") {
        const Monster* m = findMonster(target);
        if (m && m->isAlive() && m->intent.baseDamage > 0) {
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Strength, card.magic(), false, pid);
        }
    } else if (id == "combust") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Combust, card.magic(), false, pid);
    } else if (id == "dark_embrace") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::DarkEmbrace, card.magic(), false, pid);
    } else if (id == "feel_no_pain") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::FeelNoPain, card.magic(), false, pid);
    } else if (id == "inflame") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Strength, card.magic(), false, pid);
    } else if (id == "metallicize") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Metallicize, card.magic(), false, pid);
    } else if (id == "feed") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false,
                                             MonsterInstanceId::invalid(), pid, false, card.magic(), 0);
    } else if (id == "reaper") {
        actions_.emplaceBottom<DamageAllEnemiesAction>(card.baseDamage(), true, false, DamageType::Normal, pid, wristBonus);
    } else if (id == "limit_break") {
        const int curStr = player.powers().get(PowerId::Strength);
        if (curStr > 0) {
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Strength, curStr, false, pid);
        }
    } else if (id == "offering") {
        actions_.emplaceBottom<DamageAction>(MonsterInstanceId::invalid(), 6, DamageType::HpLoss, true, true, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<GainEnergyAction>(2, pid);
        actions_.emplaceBottom<DrawCardsAction>(card.magic(), pid);
    } else if (id == "barricade") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Barricade, 1, false, pid);
    } else if (id == "demon_form") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::DemonForm, card.magic(), false, pid);
    } else {
        matched = false;
    }
    if (matched) return true;
    }
    // --- Necrobinder ---
    {
        bool matched = true;
        if (id == "strike_n" || id == "defile") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
    } else if (id == "defend_n") {
        // Block handled above
    } else if (id == "bodyguard" || id == "pull_aggro") {
        actions_.emplaceBottom<SummonOstyAction>(card.magic(), pid);
    } else if (id == "legion_of_bone") {
        for (Player* ally : livingPlayers()) {
            actions_.emplaceBottom<SummonOstyAction>(card.magic(), ally->uid);
        }
    } else if (id == "unleash") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        if (player.hasRelic("bone_flute")) {
            actions_.emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), 3, pid);
            bus_.publish(RelicTriggeredEvent{"bone_flute", pid});
        }
    } else if (id == "soul") {
        actions_.emplaceBottom<DrawCardsAction>(card.magic(), pid);
        if (player.powers().has(PowerId::Haunt)) {
            actions_.emplaceBottom<DamageAllEnemiesAction>(player.powers().get(PowerId::Haunt), false, true, DamageType::Thorns, pid);
        }
    } else if (id == "scourge") {
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Doom, card.magic(), false, pid);
        actions_.emplaceBottom<DrawCardsAction>(1, pid);
    } else if (id == "siphon_soul") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<AddTempCardAction>("soul", PileDestination::Hand, false, card.magic(), pid);
    } else if (id == "bone_wall" || id == "osty_guard") {
        actions_.emplaceBottom<SummonOstyAction>(card.magic(), pid);
    } else if (id == "hex_bolt") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Doom, card.magic(), false, pid);
    } else if (id == "grave_dig") {
        actions_.emplaceBottom<AddTempCardAction>("soul", PileDestination::DrawTop, false, card.magic(), pid);
    } else if (id == "rattle_strike") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        for (int i = 0; i < card.magic(); ++i) {
            actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        }
        if (player.hasRelic("bone_flute")) {
            actions_.emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), 3, pid);
            bus_.publish(RelicTriggeredEvent{"bone_flute", pid});
        }
    } else if (id == "severance") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<AddTempCardAction>("soul", PileDestination::DrawRandom, false, card.magic(), pid);
    } else if (id == "dirge") {
        for (int i = 0; i < xValue; ++i) {
            actions_.emplaceBottom<SummonOstyAction>(card.magic(), pid);
            actions_.emplaceBottom<AddTempCardAction>("soul", PileDestination::DrawRandom, false, 1, pid);
        }
    } else if (id == "death_knell") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Doom, card.magic(), false, pid);
    } else if (id == "dread_aura") {
        for (const auto& m : monsters_) {
            if (m.isAlive()) {
                actions_.emplaceBottom<ApplyPowerAction>(false, m.uid, PowerId::Weak, card.magic(), false, pid);
                actions_.emplaceBottom<ApplyPowerAction>(false, m.uid, PowerId::Doom, 5, false, pid);
            }
        }
    } else if (id == "bone_armor") {
        if (player.ostyHp > 0) {
            actions_.emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), player.ostyHp, pid);
        }
        actions_.emplaceBottom<SummonOstyAction>(card.magic(), pid);
    } else if (id == "soul_harvest") {
        actions_.emplaceBottom<DamageAllEnemiesAction>(card.baseDamage(), false, false, DamageType::Normal, pid, wristBonus);
        actions_.emplaceBottom<AddTempCardAction>("soul", PileDestination::Discard, false, card.magic(), pid);
    } else if (id == "wither_curse") {
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Weak, card.magic(), false, pid);
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Vulnerable, card.magic(), false, pid);
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Doom, 8, false, pid);
    } else if (id == "crypt_pact") {
        actions_.emplaceBottom<DamageAction>(MonsterInstanceId::invalid(), 4, DamageType::HpLoss, true, true, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<GainEnergyAction>(2, pid);
        actions_.emplaceBottom<DrawCardsAction>(card.magic(), pid);
    } else if (id == "seance") {
        actions_.emplaceBottom<DrawCardsAction>(card.magic(), pid);
        actions_.emplaceBottom<AddTempCardAction>("soul", PileDestination::Hand, false, 2, pid);
    } else if (id == "haunt") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Haunt, card.magic(), false, pid);
    } else if (id == "eradicate") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        for (int i = 0; i < xValue; ++i) {
            actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
            actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Doom, card.magic(), false, pid);
        }
    } else if (id == "lich_form") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::LichForm, card.magic(), false, pid);
    } else if (id == "judgment_day") {
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Doom, card.magic(), false, pid);
        actions_.emplaceBottom<DoomCheckAction>(target);
    } else if (id == "blight_strike" || id == "reap_doom") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Doom, card.magic(), false, pid);
    } else if (id == "grave_ward") {
        actions_.emplaceBottom<AddTempCardAction>("soul", PileDestination::Discard, false, card.magic(), pid);
    } else if (id == "bone_shards") {
        actions_.emplaceBottom<DamageAllEnemiesAction>(card.baseDamage(), false, false, DamageType::Normal, pid, wristBonus);
        actions_.emplaceBottom<SummonOstyAction>(card.magic(), pid);
    } else if (id == "glimpse_beyond") {
        actions_.emplaceBottom<AddTempCardAction>("soul", PileDestination::DrawRandom, false, card.magic(), pid);
    } else if (id == "no_escape") {
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Doom, card.magic(), false, pid);
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Weak, 1, false, pid);
    } else if (id == "banshee_cry") {
        for (const auto& m : monsters_) {
            if (m.isAlive()) {
                actions_.emplaceBottom<ApplyPowerAction>(false, m.uid, PowerId::Weak, card.upgraded ? 3 : 2, false, pid);
                actions_.emplaceBottom<ApplyPowerAction>(false, m.uid, PowerId::Doom, card.magic(), false, pid);
            }
        }
    } else if (id == "end_of_days") {
        for (const auto& m : monsters_) {
            if (m.isAlive()) {
                actions_.emplaceBottom<ApplyPowerAction>(false, m.uid, PowerId::Doom, card.magic(), false, pid);
            }
        }
    } else if (id == "reanimate") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Reanimate, card.magic(), false, pid);
    } else if (id == "soul_storm") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
    } else {
        matched = false;
    }
    if (matched) return true;
    }
    // --- Regent ---
    {
        bool matched = true;
        if (id == "strike_reg") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
    } else if (id == "defend_reg") {
        // Block handled above
    } else if (id == "venerate" || id == "gather_light") {
        actions_.emplaceBottom<GainStarsAction>(card.magic(), pid);
    } else if (id == "glow") {
        actions_.emplaceBottom<GainStarsAction>(2, pid);
        actions_.emplaceBottom<DrawCardsAction>(card.magic(), pid);
    } else if (id == "falling_star") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Weak, card.magic(), false, pid);
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Vulnerable, card.magic(), false, pid);
    } else if (id == "sovereign_blade") {
        if (player.powers().has(PowerId::SeekingEdge)) {
            actions_.emplaceBottom<DamageAllEnemiesAction>(card.baseDamage() + player.forgeBonus, false, false, DamageType::Normal, pid, wristBonus);
        } else {
            const int dmg = previewDamageFor(pid, card, findMonster(target));
            actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        }
    } else if (id == "solar_strike") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<GainStarsAction>(card.magic(), pid);
    } else if (id == "star_forge") {
        actions_.emplaceBottom<ForgeAction>(card.magic(), pid);
    } else if (id == "astral_pulse") {
        actions_.emplaceBottom<DamageAllEnemiesAction>(card.baseDamage(), false, false, DamageType::Normal, pid, wristBonus);
    } else if (id == "reflect") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Thorns, card.magic(), false, pid);
    } else if (id == "summon_forth") {
        actions_.emplaceBottom<ForgeAction>(card.magic(), pid);
        actions_.emplaceBottom<SummonForthAction>(pid);
    } else if (id == "comet") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Weak, card.magic(), false, pid);
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Vulnerable, card.magic(), false, pid);
    } else if (id == "royal_gamble") {
        actions_.emplaceBottom<DrawCardsAction>(card.magic(), pid);
        actions_.emplaceBottom<GainStarsAction>(card.magic(), pid);
    } else if (id == "child_of_stars") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::ChildOfStars, card.magic(), false, pid);
    } else if (id == "seeking_edge") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::SeekingEdge, 1, false, pid);
        actions_.emplaceBottom<ForgeAction>(card.magic(), pid);
    } else if (id == "conqueror") {
        actions_.emplaceBottom<ForgeAction>(card.magic(), pid);
        actions_.emplaceBottom<DoubleForgeAction>(pid);
    } else if (id == "big_bang") {
        actions_.emplaceBottom<GainEnergyAction>(1, pid);
        actions_.emplaceBottom<GainStarsAction>(card.upgraded ? 2 : 1, pid);
        actions_.emplaceBottom<ForgeAction>(card.magic(), pid);
        actions_.emplaceBottom<DrawCardsAction>(1, pid);
    } else if (id == "hidden_cache") {
        actions_.emplaceBottom<GainStarsAction>(1, pid);
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::NextTurnStars, card.magic(), false, pid);
    } else if (id == "starlight_slash") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<DrawCardsAction>(card.magic(), pid);
    } else if (id == "royal_guard") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::NextTurnStars, card.magic(), false, pid);
    } else if (id == "cosmic_lance") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<ForgeAction>(card.magic(), pid);
    } else if (id == "gleam") {
        actions_.emplaceBottom<GainStarsAction>(card.magic(), pid);
    } else if (id == "polish_blade") {
        actions_.emplaceBottom<ForgeAction>(card.magic(), pid);
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::NextTurnStars, 1, false, pid);
    } else if (id == "stardust_dart") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<GainStarsAction>(card.magic(), pid);
    } else if (id == "furnace") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Furnace, card.magic(), false, pid);
    } else if (id == "radiate") {
        const int hits = std::max(0, player.starsGainedThisTurn);
        for (int i = 0; i < hits; ++i) {
            actions_.emplaceBottom<DamageAllEnemiesAction>(card.baseDamage(), false, false, DamageType::Normal, pid, wristBonus);
        }
    } else if (id == "monologue") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Strength, card.magic(), false, pid);
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::LoseStrengthEot, card.magic(), false, pid);
        actions_.emplaceBottom<GainStarsAction>(1, pid);
    } else if (id == "astral_aegis") {
        actions_.emplaceBottom<ForgeAction>(card.magic(), pid);
        actions_.emplaceBottom<GainStarsAction>(2, pid);
    } else if (id == "nebula_surge") {
        actions_.emplaceBottom<GainEnergyAction>(2, pid);
        actions_.emplaceBottom<DrawCardsAction>(card.magic(), pid);
    } else if (id == "meteor_shower") {
        actions_.emplaceBottom<DamageAllEnemiesAction>(card.baseDamage(), false, false, DamageType::Normal, pid, wristBonus);
        for (const auto& m : monsters_) {
            if (m.isAlive()) {
                actions_.emplaceBottom<ApplyPowerAction>(false, m.uid, PowerId::Weak, card.magic(), false, pid);
            }
        }
    } else if (id == "crown_decree") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::NextTurnDraw, card.magic(), false, pid);
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::NextTurnStars, 1, false, pid);
    } else if (id == "orbit_strike") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        for (int i = 0; i < card.magic(); ++i) {
            actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        }
    } else if (id == "genesis") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Genesis, card.magic(), false, pid);
    } else if (id == "supernova") {
        actions_.emplaceBottom<DamageAllEnemiesAction>(card.baseDamage(), false, false, DamageType::Normal, pid, wristBonus);
    } else if (id == "celestial_anvil") {
        actions_.emplaceBottom<ForgeAction>(card.magic(), pid);
        actions_.emplaceBottom<SummonForthAction>(pid);
    } else if (id == "star_emperor") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::StarEmperor, card.magic(), false, pid);
    } else if (id == "eclipse_blade") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
    } else {
        matched = false;
    }
    if (matched) return true;
    }
    // --- Colorless (16 cards) ---
    {
        bool matched = true;
        if (id == "flash_of_steel") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
        actions_.emplaceBottom<DrawCardsAction>(card.magic(), pid);
    } else if (id == "finesse") {
        actions_.emplaceBottom<DrawCardsAction>(card.magic(), pid);
    } else if (id == "good_instincts" || id == "defend_c") {
        // Block handled above
    } else if (id == "swift_strike" || id == "mind_blast") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
    } else if (id == "blind") {
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Weak, card.magic(), false, pid);
    } else if (id == "trip") {
        actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Vulnerable, card.magic(), false, pid);
    } else if (id == "dramatic_entrance") {
        actions_.emplaceBottom<DamageAllEnemiesAction>(card.baseDamage(), false, false, DamageType::Normal, pid, wristBonus);
    } else if (id == "dark_shackles") {
        actions_.emplaceBottom<TempStrengthDownAction>(target, card.magic(), pid);
    } else if (id == "panacea") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Artifact, card.magic(), false, pid);
    } else if (id == "bandage_up") {
        actions_.emplaceBottom<HealAction>(true, MonsterInstanceId::invalid(), card.magic(), pid);
    } else if (id == "apotheosis") {
        actions_.emplaceBottom<UpgradeAllCombatCardsAction>(pid);
    } else if (id == "master_of_strategy") {
        actions_.emplaceBottom<DrawCardsAction>(card.magic(), pid);
    } else if (id == "hand_of_greed") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false,
                                             MonsterInstanceId::invalid(), pid, false, 0, card.magic());
    } else if (id == "sadistic_nature") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::SadisticNature, card.magic(), false, pid);
    } else if (id == "discovery") {
        for (int i = 0; i < card.magic(); ++i) {
            addDiscoveryCard(true, pid);
        }
    } else {
        matched = false;
    }
    if (matched) return true;
    }
    // --- Lumine (75 pool cards + 4 Token cards) ---
    {
        bool matched = true;
        const ElementType effElem = def ? effectiveCardElement(player, *def) : ElementType::None;
        const int effGauge = (def && def->elementGauge > 0) ? def->elementGauge : 1;
        const bool isHeavy = def && def->heavyHit;
        const int pyroInf = (def && def->type == CardType::Attack && def->element == ElementType::None)
                                ? player.powers().get(PowerId::LuminePyroInfusion) : 0;
        const int sheathBonus = (def && def->type == CardType::Attack && effElem != ElementType::None &&
                                 !player.dullBladeUsedThisTurn && player.hasRelic("dull_blade_sheath")) ? 3 : 0;
        const int flatElemBonus = wristBonus + pyroInf + sheathBonus;
        const int upg = card.upgraded ? 1 : 0;
        const int em = std::max(0, player.powers().get(PowerId::ElementalMastery));

        // Basic (4)
        if (id == "strike_lumine") {
            if (effElem != ElementType::None) {
                actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), effElem, 1, isHeavy, pid, flatElemBonus);
            } else {
                const int dmg = previewDamageFor(pid, card, findMonster(target));
                actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
            }
        } else if (id == "defend_lumine" || id == "drizzle_wave" || id == "sweet_nectar" || id == "surging_spring" || id == "abyssal_poise") {
            if (id == "drizzle_wave") {
                actions_.emplaceBottom<ApplyElementAction>(target, ElementType::Hydro, 2, pid);
            } else if (id == "sweet_nectar") {
                actions_.emplaceBottom<GainDendroCoresAction>(card.magic(), pid);
            } else if (id == "surging_spring") {
                for (const auto& m : monsters_) {
                    if (m.isAlive()) actions_.emplaceBottom<ApplyElementAction>(m.uid, ElementType::Hydro, 2, pid);
                }
            } else if (id == "abyssal_poise") {
                actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::LumineDoubleElem, 1, false, pid);
            }
        } else if (id == "flowfire_blade") {
            actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), ElementType::Pyro, 2, false, pid, flatElemBonus);
        } else if (id == "palm_vortex") {
            bool reacted = false;
            executeElementalAttack(target, card.baseDamage(), ElementType::Anemo, 1, false, pid, flatElemBonus, false, 1, &reacted);
            if (reacted) actions_.emplaceBottom<DrawCardsAction>(card.magic(), pid);
        // Tokens (4)
        } else if (id == "abundant_amulet") {
            actions_.emplaceBottom<GainEnergyAction>(1, pid);
            actions_.emplaceBottom<DrawCardsAction>(1, pid);
        } else if (id == "sourcewater_droplet") {
            actions_.emplaceBottom<HealAction>(true, MonsterInstanceId::invalid(), card.magic(), pid);
            actions_.emplaceBottom<ApplyElementAction>(target, ElementType::Hydro, 1, pid);
        } else if (id == "starfell_meteor") {
            actions_.emplaceBottom<ElementalAttackAllAction>(card.baseDamage(), ElementType::Geo, 1, true, pid, flatElemBonus);
        } else if (id == "frostpierce_blade") {
            actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), ElementType::Cryo, 1, false, pid, flatElemBonus);
        // Common (20)
        } else if (id == "slitting_wind") {
            actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), ElementType::None, 0, false, pid, flatElemBonus);
            actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), ElementType::Anemo, 1, false, pid, flatElemBonus);
        } else if (id == "raging_vortex") {
            actions_.emplaceBottom<ElementalAttackAllAction>(card.baseDamage(), ElementType::Anemo, 1, false, pid, flatElemBonus);
            actions_.emplaceBottom<DrawCardsAction>(1, pid);
        } else if (id == "gentle_breeze") {
            actions_.emplaceBottom<ApplyElementAction>(target, ElementType::Anemo, 1, pid);
        } else if (id == "starfell_sword") {
            bool reacted = false;
            executeElementalAttack(target, card.baseDamage(), ElementType::Geo, 1, true, pid, flatElemBonus, false, 1, &reacted);
            if (reacted) actions_.emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), card.magic(), pid);
        } else if (id == "foreign_rockslide") {
            actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), ElementType::Geo, 1, true, pid, flatElemBonus);
        } else if (id == "rockfall_cleave") {
            actions_.emplaceBottom<ElementalAttackAllAction>(card.baseDamage(), ElementType::Geo, 1, true, pid, flatElemBonus);
        } else if (id == "lightning_blade") {
            for (int i = 0; i < 3; ++i) {
                actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), ElementType::Electro, 1, false, pid, flatElemBonus);
            }
            actions_.emplaceBottom<AddTempCardAction>("abundant_amulet", PileDestination::Hand, false, card.magic(), pid);
        } else if (id == "foreign_thundershock") {
            actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), ElementType::Electro, 1, false, pid, flatElemBonus);
        } else if (id == "fleeting_thunder") {
            for (const auto& m : monsters_) {
                if (m.isAlive()) actions_.emplaceBottom<ApplyElementAction>(m.uid, ElementType::Electro, card.magic(), pid);
            }
            actions_.emplaceBottom<AddTempCardAction>("abundant_amulet", PileDestination::Hand, false, 1, pid);
        } else if (id == "razorgrass_blade") {
            actions_.emplaceBottom<ElementalAttackAllAction>(card.baseDamage(), ElementType::Dendro, card.magic(), false, pid, flatElemBonus);
        } else if (id == "foreign_fieldcleaver") {
            bool reacted = false;
            executeElementalAttack(target, card.baseDamage(), ElementType::Dendro, 2, false, pid, flatElemBonus, false, 1, &reacted);
            if (reacted) actions_.emplaceBottom<DrawCardsAction>(1, pid);
        } else if (id == "aquacrest_saber") {
            actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), ElementType::Hydro, 1, false, pid, flatElemBonus);
            actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), ElementType::Hydro, 2, false, pid, flatElemBonus);
            actions_.emplaceBottom<AddTempCardAction>("sourcewater_droplet", PileDestination::Hand, false, 1, pid);
        } else if (id == "foreign_stream") {
            actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), ElementType::Hydro, 1, false, pid, flatElemBonus);
        } else if (id == "starfire_spark") {
            actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), ElementType::Pyro, card.magic(), false, pid, flatElemBonus);
        } else if (id == "blazing_ignite") {
            for (const auto& m : monsters_) {
                if (m.isAlive()) {
                    actions_.emplaceBottom<ApplyElementAction>(m.uid, ElementType::Pyro, 2, pid);
                    actions_.emplaceBottom<ApplyPowerAction>(false, m.uid, PowerId::ElemBurning, card.magic(), false, pid);
                }
            }
        } else if (id == "ice_fog_piercer") {
            actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), ElementType::Cryo, 2, false, pid, flatElemBonus);
            actions_.emplaceBottom<AddTempCardAction>("frostpierce_blade", PileDestination::Hand, false, 1, pid);
        } else if (id == "foreign_frostglint") {
            actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), ElementType::Cryo, 1, false, pid, flatElemBonus);
            actions_.emplaceBottom<DrawCardsAction>(1, pid);
        } else if (id == "elemental_resonance") {
            actions_.emplaceBottom<DrawCardsAction>(1, pid);
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::ElementalMastery, card.magic(), false, pid);
        } else if (id == "dull_blade_intent") {
            const Monster* m = findMonster(target);
            const int bonus = m ? (countMonsterElementAuras(*m) * card.magic()) : 0;
            if (effElem != ElementType::None) {
                actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), effElem, 1, false, pid, flatElemBonus + bonus);
            } else {
                const int dmg = DamageCalculator::computePlayerAttackDamage(card.baseDamage(), player, m, 1, true, flatElemBonus + bonus);
                actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
            }
        // Uncommon (30)
        } else if (id == "reviving_wind") {
            int healed = 0;
            std::vector<MonsterInstanceId> tgts;
            for (const auto& m : monsters_) if (m.isAlive()) tgts.push_back(m.uid);
            for (MonsterInstanceId uid : tgts) {
                bool reacted = false;
                executeElementalAttack(uid, card.baseDamage(), ElementType::Anemo, 1, false, pid, flatElemBonus, false, 1, &reacted);
                if (reacted) healed += card.magic();
            }
            if (healed > 0) actions_.emplaceBottom<HealAction>(true, MonsterInstanceId::invalid(), healed, pid);
        } else if (id == "intertwining_winds") {
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::LumineSwirlVuln, card.magic(), false, pid);
        } else if (id == "uprising_whirlwind") {
            actions_.emplaceBottom<DrawCardsAction>(card.magic(), pid);
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::LumineDoubleSwirl, 1, false, pid);
        } else if (id == "immovable_basalt") {
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::LumineGeoFortify, card.magic(), false, pid);
        } else if (id == "unstable_lava") {
            actions_.emplaceBottom<AddTempCardAction>("starfell_meteor", PileDestination::Hand, false, card.magic(), pid);
        } else if (id == "steep_rock") {
            std::vector<MonsterInstanceId> tgts;
            for (const auto& m : monsters_) if (m.isAlive()) tgts.push_back(m.uid);
            for (MonsterInstanceId uid : tgts) {
                bool reacted = false;
                executeElementalAttack(uid, card.baseDamage(), ElementType::Geo, 1, true, pid, flatElemBonus, false, 1, &reacted);
                if (reacted) actions_.emplaceBottom<GainEnergyAction>(1, pid);
            }
        } else if (id == "broken_cliff") {
            const Monster* bm = findMonster(target);
            const bool wasFrozen = bm && bm->powers().has(PowerId::ElemFrozen);
            executeElementalAttack(target, card.baseDamage(), ElementType::Geo, 1, true, pid, flatElemBonus, false, 2, nullptr);
            if (wasFrozen) actions_.emplaceBottom<DrawCardsAction>(1, pid);
        } else if (id == "violet_vehemence") {
            const Monster* vm = findMonster(target);
            const bool cond = vm && (vm->powers().has(PowerId::ElemElectro) || vm->powers().has(PowerId::ElemQuicken));
            actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), ElementType::Electro, 1, false, pid, flatElemBonus);
            if (cond) actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Vulnerable, card.magic(), false, pid);
        } else if (id == "world_shaker") {
            bool r1 = false, r2 = false;
            executeElementalAttack(target, card.baseDamage(), ElementType::Electro, 1, false, pid, flatElemBonus, false, 1, &r1);
            if (Monster* m = findMonster(target); m && m->isAlive()) {
                executeElementalAttack(target, card.baseDamage(), ElementType::Electro, 1, false, pid, flatElemBonus, false, 1, &r2);
            }
            if ((r1 || r2) && findMonster(target) && findMonster(target)->isAlive()) {
                actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), ElementType::Electro, 1, false, pid, flatElemBonus);
                actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), ElementType::Electro, 1, false, pid, flatElemBonus);
            }
        } else if (id == "fickle_cloudburst") {
            actions_.emplaceBottom<DrawCardsAction>(2, pid);
            if (player.energy <= 1) {
                actions_.emplaceBottom<GainEnergyAction>(card.magic(), pid);
                actions_.emplaceBottom<AddTempCardAction>("abundant_amulet", PileDestination::Hand, false, 1, pid);
            }
        } else if (id == "resounding_roar") {
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::LumineResoundingThunder, card.magic(), false, pid);
        } else if (id == "verdant_overgrowth") {
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::LumineDendroMastery, card.magic(), false, pid);
        } else if (id == "luxuriant_glebe") {
            actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), ElementType::Dendro, 1, false, pid, flatElemBonus + em * card.magic());
        } else if (id == "parasitic_sprout") {
            bool anyReact = false;
            std::vector<MonsterInstanceId> tgts;
            for (const auto& m : monsters_) if (m.isAlive()) tgts.push_back(m.uid);
            for (MonsterInstanceId uid : tgts) {
                bool r = false;
                applyElementToMonster(uid, ElementType::Dendro, 2, pid, false, false, 0, 1, &r);
                if (r) anyReact = true;
            }
            if (anyReact) actions_.emplaceBottom<GainEnergyAction>(card.magic(), pid);
        } else if (id == "clear_waters") {
            actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), ElementType::Hydro, 2, true, pid, flatElemBonus);
        } else if (id == "spotless_waters") {
            actions_.emplaceBottom<DrawCardsAction>(card.magic(), pid);
            actions_.emplaceBottom<AddTempCardAction>("sourcewater_droplet", PileDestination::Hand, false, 1, pid);
        } else if (id == "blazing_threshold") {
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::LuminePyroThreshold, card.magic(), false, pid);
        } else if (id == "embers_unspent") {
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::LuminePyroRefund, 1, false, pid);
        } else if (id == "scorching_combo") {
            bool r1 = false, r2 = false;
            executeElementalAttack(target, card.baseDamage(), ElementType::Pyro, 1, false, pid, flatElemBonus, false, 1, &r1);
            if (Monster* m = findMonster(target); m && m->isAlive()) {
                executeElementalAttack(target, card.baseDamage(), ElementType::Pyro, 1, false, pid, flatElemBonus, false, 1, &r2);
            }
            if (r1 || r2) actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Weak, 2, false, pid);
        } else if (id == "true_incineration") {
            actions_.emplaceBottom<ElementalAttackAllAction>(card.baseDamage(), ElementType::Pyro, 1, false, pid, flatElemBonus);
            if (player.dendroCores > 0) {
                actions_.emplaceBottom<DetonateDendroCoresAction>(player.dendroCores, ElementType::Pyro, MonsterInstanceId::invalid(), pid);
            }
        } else if (id == "winter_icicle") {
            actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), ElementType::Cryo, 1, false, pid, flatElemBonus);
            actions_.emplaceBottom<DrawCardsAction>(1, pid);
        } else if (id == "lucent_ice") {
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::LumineCryoMastery, card.magic(), false, pid);
        } else if (id == "arctic_domain") {
            for (const auto& m : monsters_) {
                if (m.isAlive()) {
                    actions_.emplaceBottom<ApplyElementAction>(m.uid, ElementType::Cryo, 2, pid);
                    actions_.emplaceBottom<ApplyPowerAction>(false, m.uid, PowerId::Weak, card.magic(), false, pid);
                }
            }
        } else if (id == "shatter_frost") {
            actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), ElementType::None, 0, true, pid, flatElemBonus, false, 2);
        } else if (id == "dual_resonance") {
            doubleMonsterElementAuras(target, pid);
        } else if (id == "mastery_study") {
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::ElementalMastery, card.magic(), false, pid);
        } else if (id == "chain_reaction") {
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::LumineReactionBlock, card.magic(), false, pid);
        // Rare (19)
        } else if (id == "gust_surge") {
            std::vector<MonsterInstanceId> tgts;
            for (const auto& m : monsters_) if (m.isAlive()) tgts.push_back(m.uid);
            for (MonsterInstanceId uid : tgts) {
                executeElementalAttack(uid, card.baseDamage(), ElementType::Anemo, 2, false, pid, flatElemBonus);
            }
            const int primBonus = player.powers().has(PowerId::LuminePrimordialPower) ? 1 : 0;
            const int burstDmg = std::max(1, (5 + em) + primBonus * ((5 + em) / 2));
            actions_.emplaceBottom<DamageAllEnemiesAction>(burstDmg, false, true, DamageType::Thorns, pid);
        } else if (id == "wake_of_earth") {
            actions_.emplaceBottom<ElementalAttackAllAction>(card.baseDamage(), ElementType::Geo, 2, true, pid, flatElemBonus);
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::ElementalMastery, card.magic(), false, pid);
        } else if (id == "bellowing_thunder") {
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::LumineElectroBurst, card.magic(), false, pid);
        } else if (id == "surgent_manifestation") {
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::LumineLotusLamp, card.magic(), false, pid);
        } else if (id == "rising_waters") {
            for (int i = 0; i < 3; ++i) {
                actions_.emplaceBottom<ElementalAttackAllAction>(card.baseDamage(), ElementType::Hydro, (i == 2 ? 2 : 1), false, pid, flatElemBonus);
            }
        } else if (id == "plains_scorcher") {
            bool reacted = false;
            executeElementalAttack(target, card.baseDamage(), ElementType::Pyro, 2, true, pid, flatElemBonus, false, 1, &reacted);
            if (reacted) {
                actions_.emplaceBottom<GainEnergyAction>(1, pid);
                actions_.emplaceBottom<DrawCardsAction>(1, pid);
            }
        } else if (id == "frostbound_javelin") {
            actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), ElementType::Cryo, 2, true, pid,
                                                          flatElemBonus + player.reactionsTriggeredThisCombat * card.magic());
        } else if (id == "eternal_flame") {
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::LuminePyroInfusion, card.magic(), false, pid);
        } else if (id == "everlasting_rock") {
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::LumineRockRetain, card.magic(), false, pid);
        } else if (id == "pure_lotus") {
            player.maxDendroCores = std::max(player.maxDendroCores, 7);
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::LuminePureLotus, card.magic(), false, pid);
            bus_.publish(DendroCoresChangedEvent{pid, player.dendroCores, player.maxDendroCores, false});
        } else if (id == "eternal_ice_coffin") {
            for (const auto& m : monsters_) {
                if (!m.isAlive()) continue;
                const bool hasHydroOrCryo = m.powers().has(PowerId::ElemHydro) || m.powers().has(PowerId::ElemCryo);
                if (hasHydroOrCryo) {
                    actions_.emplaceBottom<DamageAction>(m.uid, card.magic(), DamageType::Thorns, true, false, MonsterInstanceId::invalid(), pid);
                }
                actions_.emplaceBottom<ApplyElementAction>(m.uid, ElementType::Cryo, 2, pid);
                if (!m.powers().has(PowerId::ElemFreezeImmune)) {
                    actions_.emplaceBottom<ApplyPowerAction>(false, m.uid, PowerId::ElemFrozen, 1, false, pid);
                    actions_.emplaceBottom<ApplyPowerAction>(false, m.uid, PowerId::ElemFreezeImmune, 2, false, pid);
                }
            }
        } else if (id == "musou_echo") {
            const Monster* mm = findMonster(target);
            const bool cond = mm && (mm->powers().has(PowerId::ElemQuicken) ||
                                     (mm->powers().has(PowerId::ElemHydro) && mm->powers().has(PowerId::ElemElectro)));
            actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), ElementType::Electro, 2, true, pid, flatElemBonus, cond);
            if (cond) actions_.emplaceBottom<GainEnergyAction>(1, pid);
        } else if (id == "primordial_power") {
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::LuminePrimordialPower, card.magic(), false, pid);
        } else if (id == "seven_convergence") {
            static const ElementType kSeven[7] = {
                ElementType::Pyro, ElementType::Hydro, ElementType::Cryo, ElementType::Electro,
                ElementType::Dendro, ElementType::Anemo, ElementType::Geo
            };
            for (int i = 0; i < 7; ++i) {
                actions_.emplaceBottom<ElementalAttackAllAction>(card.baseDamage(), kSeven[i], 1, i == 6, pid, flatElemBonus);
            }
        } else if (id == "descension_sword") {
            int distinct = 0;
            std::uint32_t mask = player.distinctReactionsMaskThisTurn;
            while (mask) { distinct += static_cast<int>(mask & 1u); mask >>= 1; }
            const int hits = 1 + distinct;
            for (int i = 0; i < hits; ++i) {
                if (effElem != ElementType::None) {
                    actions_.emplaceBottom<ElementalAttackAction>(target, card.baseDamage(), effElem, 1, false, pid, flatElemBonus);
                } else {
                    const int dmg = previewDamageFor(pid, card, findMonster(target));
                    actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
                }
            }
        } else if (id == "astral_resonance") {
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::LumineStarResonance, card.magic(), false, pid);
        } else if (id == "twin_starlight") {
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::LumineDoubleElem, card.magic(), false, pid);
        } else if (id == "elemental_torrent") {
            const int n = xValue + upg;
            static const char* kPool[7] = {
                "starfire_spark", "drizzle_wave", "winter_icicle", "foreign_thundershock",
                "razorgrass_blade", "gentle_breeze", "foreign_rockslide"
            };
            for (int i = 0; i < n; ++i) {
                const char* cid = kPool[(rng_.stream(RngChannel::Card).nextInt(0, 6))];
                addTempCard(cid, PileDestination::Hand, card.upgraded, pid);
                if (!slot.hand.empty()) slot.hand.back().tempTurnCost = 0;
            }
            refreshHandDisplay(pid);
        } else if (id == "constellation_awaken") {
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::ElementalMastery, card.magic(), false, pid);
            upgradeCardsInHand(true, pid);
        // Ancient (2)
        } else if (id == "traveler_star") {
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::ElementalMastery, card.magic(), false, pid);
            actions_.emplaceBottom<GainEnergyAction>(2, pid);
            actions_.emplaceBottom<DrawCardsAction>(2, pid);
        } else if (id == "heavenly_shadow") {
            actions_.emplaceBottom<DamageAllEnemiesAction>(card.baseDamage(), false, false, DamageType::Normal, pid, flatElemBonus);
            for (const auto& m : monsters_) {
                if (!m.isAlive()) continue;
                if (m.powers().has(PowerId::ElemBurning)) {
                    const int b = m.powers().get(PowerId::ElemBurning);
                    actions_.emplaceBottom<DamageAction>(m.uid, b, DamageType::Thorns, true, false, MonsterInstanceId::invalid(), pid);
                }
                if (m.powers().has(PowerId::ElemHydro) && m.powers().has(PowerId::ElemElectro)) {
                    triggerMonsterElectroChargedTick(m.uid, pid);
                }
            }
            if (player.dendroCores > 0) {
                actions_.emplaceBottom<DetonateDendroCoresAction>(player.dendroCores, ElementType::Dendro, MonsterInstanceId::invalid(), pid);
            }
        } else {
            matched = false;
        }
        (void)effGauge;
        if (matched) return true;
    }
    // --- STS2 Co-op Multiplayer Cards ---
    {
        bool matched = true;
        if (id == "gang_up") {
        const int dmg = previewDamageFor(pid, card, findMonster(target));
        actions_.emplaceBottom<DamageAction>(target, dmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), pid);
    } else if (id == "beacon_of_hope") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::BeaconOfHope, card.magic(), false, pid);
    } else if (id == "coop_tank") {
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Tank, card.magic(), false, pid);
    } else if (id == "coop_flanking") {
        if (Monster* fm = findMonster(target)) {
            fm->flankingSource = pid;
            actions_.emplaceBottom<ApplyPowerAction>(false, target, PowerId::Flanking, card.magic(), false, pid);
        }
    } else {
        matched = false;
    }
    if (matched) return true;
    }
    if (def && !def->customEffects.empty()) {
        const int runs = 1 + card.totalReplay();
        bool ok = false;
        for (int r = 0; r < runs; ++r) {
            if (DeveloperApi::executeDeclarativeCardEffects(*this, card, pid, target, targetAlly, xValue)) {
                ok = true;
            }
        }
        return ok;
    }

    return true;
}

bool CombatEngine::usePotion(int slotIndex, MonsterInstanceId target) {
    return usePotionAs(slots_[0].player->uid, slotIndex, target, PlayerId::invalid());
}

bool CombatEngine::usePotionAs(PlayerId actorId,
                               int slotIndex,
                               MonsterInstanceId target,
                               PlayerId targetAlly) {
    if (isCombatOver() || hasPendingCardChoice(actorId) || isPlayerTurnReady(actorId) ||
        fsm_.currentState() != CombatPhase::PlayerInput) {
        return false;
    }
    Player* actor = findPlayer(actorId);
    if (!actor || !actor->isAlive()) return false;
    if (slotIndex < 0 || slotIndex >= static_cast<int>(actor->potions.size())) return false;
    const std::string pid = actor->potions[static_cast<std::size_t>(slotIndex)].defId;
    const PlayerId resolvedAlly = targetAlly.isValid() ? targetAlly : actorId;
    if (!PotionExecutor::useInCombat(*this, pid, target, actorId, resolvedAlly)) {
        return false;
    }
    actor->potions.erase(actor->potions.begin() + slotIndex);
    bus_.publish(PotionUsedEvent{slotIndex, pid, actorId});
    return true;
}

bool CombatEngine::endPlayerTurn() {
    return endPlayerTurnAs(slots_[0].player->uid);
}

bool CombatEngine::endPlayerTurnAs(PlayerId actorId) {
    return setPlayerTurnReady(actorId, true);
}

bool CombatEngine::setPlayerTurnReady(PlayerId actorId, bool ready) {
    if (isCombatOver()) return false;
    const CombatPhase curPhase = fsm_.currentState();
    if (curPhase != CombatPhase::PlayerInput && curPhase != CombatPhase::WaitingForCardChoice) {
        return false;
    }
    PlayerCombatSlot* slot = slotFor(actorId);
    if (!slot || !slot->player || !slot->player->isAlive() || slot->pendingChoice.active) {
        return false;
    }
    if (!ready && slot->turnForcedEnded) {
        return false;
    }
    slot->turnEnded = ready;
    turnBarrier_.setPlayerReady(actorId, ready);
    bus_.publish(PlayerTurnReadyEvent{actorId, ready});
    if (turnBarrier_.allLivingReady() && !hasAnyPendingCardChoice() && actions_.isIdle()) {
        fsm_.transitionTo(CombatPhase::PlayerTurnEnd);
    }
    return true;
}

bool CombatEngine::hasPendingCardChoice(PlayerId actorId) const {
    const PlayerCombatSlot* s = slotFor(actorId);
    return s && s->pendingChoice.active;
}

bool CombatEngine::hasAnyPendingCardChoice() const noexcept {
    for (const auto& s : slots_) {
        if (s.pendingChoice.active) return true;
    }
    return false;
}

PlayerId CombatEngine::pendingCardChoicePlayer() const noexcept {
    for (const auto& s : slots_) {
        if (s.pendingChoice.active && s.player) return s.player->uid;
    }
    return PlayerId::invalid();
}

bool CombatEngine::isPlayerTurnForcedEnded(PlayerId actorId) const {
    const PlayerCombatSlot* s = slotFor(actorId);
    return s && s->turnForcedEnded;
}

const std::vector<CardInstance>& CombatEngine::handOf(PlayerId actorId) const {
    static const std::vector<CardInstance> kEmpty;
    const PlayerCombatSlot* s = slotFor(actorId);
    return s ? s->hand : kEmpty;
}

const std::vector<CardInstance>& CombatEngine::drawPileOf(PlayerId actorId) const {
    static const std::vector<CardInstance> kEmpty;
    const PlayerCombatSlot* s = slotFor(actorId);
    return s ? s->drawPile : kEmpty;
}

const std::vector<CardInstance>& CombatEngine::discardPileOf(PlayerId actorId) const {
    static const std::vector<CardInstance> kEmpty;
    const PlayerCombatSlot* s = slotFor(actorId);
    return s ? s->discardPile : kEmpty;
}

const std::vector<CardInstance>& CombatEngine::exhaustPileOf(PlayerId actorId) const {
    static const std::vector<CardInstance> kEmpty;
    const PlayerCombatSlot* s = slotFor(actorId);
    return s ? s->exhaustPile : kEmpty;
}

const PendingCardChoice& CombatEngine::pendingCardChoiceOf(PlayerId actorId) const {
    static const PendingCardChoice kEmpty;
    const PlayerCombatSlot* s = slotFor(actorId);
    return s ? s->pendingChoice : kEmpty;
}

bool CombatEngine::isPlayerTurnReady(PlayerId actorId) const {
    const PlayerCombatSlot* s = slotFor(actorId);
    return s && s->turnEnded;
}

int CombatEngine::livingPlayerCount() const {
    int c = 0;
    for (const auto& s : slots_) {
        if (s.player && s.player->isAlive()) ++c;
    }
    return c;
}

int CombatEngine::livingReadyCount() const {
    int c = 0;
    for (const auto& s : slots_) {
        if (s.player && s.player->isAlive() && s.turnEnded) ++c;
    }
    return c;
}

std::vector<Player*> CombatEngine::party() const {
    std::vector<Player*> out;
    out.reserve(slots_.size());
    for (const auto& s : slots_) {
        if (s.player) out.push_back(s.player);
    }
    return out;
}

std::vector<Player*> CombatEngine::livingPlayers() const {
    std::vector<Player*> out;
    for (const auto& s : slots_) {
        if (s.player && s.player->isAlive()) out.push_back(s.player);
    }
    return out;
}

Player* CombatEngine::findPlayer(PlayerId id) {
    for (auto& s : slots_) {
        if (s.player && s.player->uid == id) return s.player;
    }
    return nullptr;
}

const Player* CombatEngine::findPlayer(PlayerId id) const {
    for (const auto& s : slots_) {
        if (s.player && s.player->uid == id) return s.player;
    }
    return nullptr;
}

PlayerCombatSlot* CombatEngine::slotFor(PlayerId id) {
    for (auto& s : slots_) {
        if (s.player && s.player->uid == id) return &s;
    }
    return slots_.empty() ? nullptr : &slots_[0];
}

const PlayerCombatSlot* CombatEngine::slotFor(PlayerId id) const {
    for (const auto& s : slots_) {
        if (s.player && s.player->uid == id) return &s;
    }
    return slots_.empty() ? nullptr : &slots_[0];
}

void CombatEngine::finishPlayerTurn() {
    if (isCombatOver()) return;

    for (auto& s : slots_) {
        Player& p = *s.player;
        if (!p.isAlive()) continue;
        if (p.powers().has(PowerId::Metallicize)) {
            actions_.emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(),
                                                     p.powers().get(PowerId::Metallicize), p.uid);
        }
    }

    RelicHooks::onPlayerTurnEnd(*this);

    for (auto& s : slots_) {
        Player& p = *s.player;
        if (!p.isAlive()) continue;
        triggerEndOfTurnOrbs(p);
    }

    for (auto& s : slots_) {
        Player& p = *s.player;
        if (!p.isAlive()) continue;
        const PlayerId pid = p.uid;

        if (p.powers().has(PowerId::Combust)) {
            const int dmg = p.powers().get(PowerId::Combust);
            actions_.emplaceBottom<DamageAction>(MonsterInstanceId::invalid(), 1, DamageType::HpLoss, true, true, MonsterInstanceId::invalid(), pid);
            actions_.emplaceBottom<DamageAllEnemiesAction>(dmg, false, true, DamageType::Thorns, pid);
        }

        // Lumine end-of-turn hooks: Pyro Threshold, Electro-Charged coexistence tick, oldest Dendro Core detonation, clear temp buffs
        if (p.powers().has(PowerId::LuminePyroThreshold)) {
            actions_.emplaceBottom<ElementalAttackAllAction>(p.powers().get(PowerId::LuminePyroThreshold), ElementType::Pyro, 1, false, pid);
        }
        for (const auto& m : monsters_) {
            if (m.isAlive() && m.powers().has(PowerId::ElemHydro) && m.powers().has(PowerId::ElemElectro)) {
                triggerMonsterElectroChargedTick(m.uid, pid);
            }
        }
        if (p.dendroCores > 0) {
            detonateDendroCores(1, ElementType::Dendro, MonsterInstanceId::invalid(), pid);
        }
        if (p.powers().has(PowerId::LumineDoubleSwirl)) {
            p.powers().remove(PowerId::LumineDoubleSwirl);
            bus_.publish(PowerChangedEvent{true, MonsterInstanceId::invalid(), PowerId::LumineDoubleSwirl, 0, -1, pid});
        }
        if (p.powers().has(PowerId::LumineDoubleElem)) {
            p.powers().remove(PowerId::LumineDoubleElem);
            bus_.publish(PowerChangedEvent{true, MonsterInstanceId::invalid(), PowerId::LumineDoubleElem, 0, -1, pid});
        }

        if (p.powers().has(PowerId::LoseStrengthEot)) {
            const int loss = p.powers().get(PowerId::LoseStrengthEot);
            p.powers().remove(PowerId::LoseStrengthEot);
            actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Strength, -loss, false, pid);
        }

        struct EndMoveRec {
            CardInstanceId uid;
            std::string cardId;
            bool upgraded = false;
            CardZone target = CardZone::DiscardPile;
        };
        std::vector<EndMoveRec> endMoves;
        std::vector<CardInstance> retained;
        for (auto& c : s.hand) {
            if (c.defId == "burn") {
                const int burnDmg = c.upgraded ? 4 : 2;
                actions_.emplaceBottom<DamageAction>(MonsterInstanceId::invalid(), burnDmg, DamageType::Thorns, true, true, MonsterInstanceId::invalid(), pid);
            }
            if (c.isRetain() && !c.isEthereal()) {
                retained.push_back(std::move(c));
            } else if (c.isEthereal()) {
                endMoves.push_back(EndMoveRec{c.uid, c.defId, c.upgraded, CardZone::ExhaustPile});
                exhaustCard(std::move(c), pid);
            } else {
                endMoves.push_back(EndMoveRec{c.uid, c.defId, c.upgraded, CardZone::DiscardPile});
                s.discardPile.push_back(std::move(c));
            }
        }
        s.hand = std::move(retained);
        for (auto& c : s.hand) c.tempTurnCost = -1;
        for (auto& c : s.drawPile) c.tempTurnCost = -1;
        for (auto& c : s.discardPile) c.tempTurnCost = -1;
        const int moveTotal = static_cast<int>(endMoves.size());
        for (int mi = 0; mi < moveTotal; ++mi) {
            const auto& rec = endMoves[static_cast<std::size_t>(mi)];
            bus_.publish(CardDiscardedEvent{rec.uid, rec.cardId, rec.upgraded, mi, moveTotal, rec.target, pid});
        }
        bus_.publish(HandChangedEvent{s.hand.size(), pid});
        publishPileCounts(s);

        if (p.powers().has(PowerId::NoDraw)) {
            p.powers().remove(PowerId::NoDraw);
            bus_.publish(PowerChangedEvent{true, MonsterInstanceId::invalid(), PowerId::NoDraw, 0, -1, pid});
        }
        if (p.powers().has(PowerId::Ringing)) {
            p.powers().remove(PowerId::Ringing);
            bus_.publish(PowerChangedEvent{true, MonsterInstanceId::invalid(), PowerId::Ringing, 0, -1, pid});
        }
    }

    fsm_.transitionTo(CombatPhase::EnemyTurn);
}

void CombatEngine::beginEnemyTurn() {
    if (isCombatOver()) return;
    bus_.publish(TurnChangedEvent{turnNumber_, false});

    for (auto& m : monsters_) {
        if (!m.isAlive()) continue;
        actions_.emplaceBottom<EnemyExecuteIntentAction>(m.uid);
    }
    actions_.emplaceBottom<FinishEnemyTurnAction>();
}

void CombatEngine::onAllEnemiesFinishedTurn() {
    if (isCombatOver()) return;
    checkEndOfCombatConditions();
    if (isCombatOver()) return;

    for (auto& s : slots_) {
        Player& p = *s.player;
        if (!p.isAlive()) continue;
        for (PowerId changed : p.powers().tickEndOfRound()) {
            bus_.publish(PowerChangedEvent{true, MonsterInstanceId::invalid(), changed, p.powers().get(changed), -1, p.uid});
        }
    }

    for (auto& m : monsters_) {
        if (m.isAlive()) {
            if (!m.intentLocked) {
                MonsterAIRegistry::rollIntent(m, player(), rng_.stream(RngChannel::CombatAI));
                bus_.publish(MonsterIntentChangedEvent{m.uid});
            }
        }
    }
    fsm_.transitionTo(CombatPhase::PlayerTurnStart);
}

void CombatEngine::flushActions() {
    std::size_t steps = 0;
    while (!actions_.isIdle() && !hasAnyPendingCardChoice() && !isCombatOver() && steps < 4096) {
        actions_.stepOne(*this);
        ++steps;
    }
}

bool CombatEngine::stepVisual(float dt) {
    if (hasAnyPendingCardChoice()) {
        return false;
    }
    if (visualWaitTimer_ > 0.0f) {
        visualWaitTimer_ -= dt;
        if (visualWaitTimer_ > 0.0f) {
            return true;
        }
        visualWaitTimer_ = 0.0f;
    }
    if (!actions_.isIdle()) {
        float delay = 0.0f;
        actions_.stepOne(*this, &delay);
        visualWaitTimer_ = delay;
        return true;
    }
    return false;
}

Monster* CombatEngine::findMonster(MonsterInstanceId uid) {
    for (auto& m : monsters_) {
        if (m.uid == uid) return &m;
    }
    return nullptr;
}

const Monster* CombatEngine::findMonster(MonsterInstanceId uid) const {
    for (const auto& m : monsters_) {
        if (m.uid == uid) return &m;
    }
    return nullptr;
}

Monster* CombatEngine::pickRandomLivingMonster() {
    std::vector<Monster*> alive;
    for (auto& m : monsters_) {
        if (m.isAlive()) alive.push_back(&m);
    }
    if (alive.empty()) return nullptr;
    const int idx = rng_.stream(RngChannel::CombatAI).nextInt(0, static_cast<int>(alive.size()) - 1);
    return alive[static_cast<std::size_t>(idx)];
}

std::vector<CardInstance> CombatEngine::allCombatCards() const {
    return allCombatCards(slots_[0].player->uid);
}

std::vector<CardInstance> CombatEngine::allCombatCards(PlayerId actorId) const {
    const PlayerCombatSlot* s = slotFor(actorId);
    if (!s) return {};
    std::vector<CardInstance> all;
    all.reserve(s->drawPile.size() + s->hand.size() + s->discardPile.size() + (s->inFlightCard.has_value() ? 1 : 0));
    all.insert(all.end(), s->drawPile.begin(), s->drawPile.end());
    all.insert(all.end(), s->hand.begin(), s->hand.end());
    all.insert(all.end(), s->discardPile.begin(), s->discardPile.end());
    if (s->inFlightCard.has_value()) {
        all.push_back(*s->inFlightCard);
    }
    return all;
}

const CardInstance* CombatEngine::findCardInHand(CardInstanceId uid) const {
    return findCardInHand(slots_[0].player->uid, uid);
}

const CardInstance* CombatEngine::findCardInHand(PlayerId actorId, CardInstanceId uid) const {
    const PlayerCombatSlot* s = slotFor(actorId);
    if (!s) return nullptr;
    for (const auto& c : s->hand) {
        if (c.uid == uid) return &c;
    }
    return nullptr;
}

int CombatEngine::previewDamage(const CardInstance& card, const Monster* target) const {
    return previewDamageFor(slots_[0].player->uid, card, target);
}

int CombatEngine::previewDamageFor(PlayerId actorId, const CardInstance& card, const Monster* target) const {
    const PlayerCombatSlot* s = slotFor(actorId);
    if (!s || !s->player) return 0;
    int extra = 0;
    if (card.defId == "soul_storm") {
        int souls = 0;
        for (const auto& c : s->exhaustPile) {
            if (c.defId == "soul") ++souls;
        }
        extra = souls * card.magic();
    } else if (card.defId == "mind_blast") {
        extra = static_cast<int>(s->drawPile.size());
    } else if (card.defId == "death_knell" && target && target->powers().has(PowerId::Doom)) {
        extra = card.baseDamage();
    }
    return DamageCalculator::previewCardDamage(card, *s->player, target, allCombatCards(actorId), extra);
}

int CombatEngine::previewBlock(const CardInstance& card) const {
    return previewBlockFor(slots_[0].player->uid, card);
}

int CombatEngine::previewBlockFor(PlayerId actorId, const CardInstance& card) const {
    const Player* p = findPlayer(actorId);
    return DamageCalculator::previewCardBlock(card, p ? *p : player());
}

void CombatEngine::drawCardsImmediate(int count, PlayerId actorId) {
    PlayerCombatSlot* s = slotFor(actorId);
    if (!s || !s->player || count <= 0 || s->player->powers().has(PowerId::NoDraw)) return;
    struct DrawnRec {
        CardInstanceId uid;
        std::string cardId;
        bool upgraded = false;
        bool afterShuffle = false;
    };
    std::vector<DrawnRec> drawnCards;
    bool shuffledDuringDraw = false;
    int drawn = 0;
    while (drawn < count && s->hand.size() < kMaxHandSize) {
        if (s->drawPile.empty()) {
            if (s->discardPile.empty()) break;
            reshuffleDiscardIntoDraw(*s);
            shuffledDuringDraw = true;
        }
        if (s->drawPile.empty()) break;
        CardInstance card = std::move(s->drawPile.back());
        s->drawPile.pop_back();
        if (s->player->powers().hasCustom("Confused") && !card.isXCost() && card.isPlayableType() && card.def()) {
            card.tempTurnCost = rng_.stream(RngChannel::Card).nextInt(0, 3);
        }
        drawnCards.push_back(DrawnRec{card.uid, card.defId, card.upgraded, shuffledDuringDraw});
        s->hand.push_back(std::move(card));
        ++drawn;
    }
    if (drawn > 0) {
        const PlayerId pid = s->player->uid;
        for (int i = 0; i < drawn; ++i) {
            const auto& rec = drawnCards[static_cast<std::size_t>(i)];
            bus_.publish(CardDrawnEvent{rec.uid, rec.cardId, rec.upgraded, i, drawn,
                                        CardZone::DrawPile, rec.afterShuffle, pid});
        }
        bus_.publish(HandChangedEvent{s->hand.size(), pid});
        publishPileCounts(*s);
    }
}

void CombatEngine::reshuffleDiscardIntoDraw(PlayerCombatSlot& slot) {
    if (slot.discardPile.empty()) return;
    const int moved = static_cast<int>(slot.discardPile.size());
    slot.drawPile = std::move(slot.discardPile);
    slot.discardPile.clear();
    rng_.stream(RngChannel::Shuffle).shuffle(slot.drawPile);
    bus_.publish(DeckShuffledEvent{moved, slot.player ? slot.player->uid : PlayerId(1)});
    publishPileCounts(slot);
}

bool CombatEngine::hasCardInCombatPiles(const std::string& defId, PlayerId actorId) const {
    const PlayerCombatSlot* s = slotFor(actorId);
    if (!s) return false;
    auto inVec = [&](const std::vector<CardInstance>& v) {
        return std::any_of(v.begin(), v.end(), [&](const CardInstance& c) { return c.defId == defId; });
    };
    return inVec(s->hand) || inVec(s->drawPile) || inVec(s->discardPile);
}

bool CombatEngine::retrieveCardToHand(const std::string& defId, PlayerId actorId) {
    PlayerCombatSlot* s = slotFor(actorId);
    if (!s || !s->player || s->hand.size() >= kMaxHandSize) return false;
    const PlayerId pid = s->player->uid;
    auto pullFrom = [&](std::vector<CardInstance>& pile, CardZone srcZone) -> bool {
        auto it = std::find_if(pile.begin(), pile.end(), [&](const CardInstance& c) { return c.defId == defId; });
        if (it == pile.end()) return false;
        CardInstance moved = std::move(*it);
        pile.erase(it);
        const CardInstanceId uid = moved.uid;
        const std::string cardId = moved.defId;
        const bool upg = moved.upgraded;
        s->hand.push_back(std::move(moved));
        bus_.publish(CardDrawnEvent{uid, cardId, upg, 0, 1, srcZone, false, pid});
        bus_.publish(HandChangedEvent{s->hand.size(), pid});
        publishPileCounts(*s);
        return true;
    };
    return pullFrom(s->discardPile, CardZone::DiscardPile) || pullFrom(s->drawPile, CardZone::DrawPile);
}

void CombatEngine::refreshHandDisplay(PlayerId actorId) {
    const PlayerCombatSlot* s = slotFor(actorId);
    if (!s) return;
    bus_.publish(HandChangedEvent{s->hand.size(), s->player->uid});
}

void CombatEngine::addTempCard(const std::string& cardId, int pileDestInt, bool upgraded, PlayerId actorId) {
    addTempCard(cardId, static_cast<PileDestination>(pileDestInt), upgraded, actorId);
}

void CombatEngine::addTempCard(const std::string& cardId, PileDestination dest, bool upgraded, PlayerId actorId) {
    if (!ContentDatabase::instance().findCard(cardId)) return;
    PlayerCombatSlot* s = slotFor(actorId);
    if (!s || !s->player) return;
    const PlayerId pid = s->player->uid;
    CardInstance c;
    c.uid = cardIdGen_.next();
    c.defId = cardId;
    c.upgraded = upgraded;
    const CardInstanceId addedUid = c.uid;
    const std::string addedId = c.defId;
    const bool addedUpg = c.upgraded;

    switch (dest) {
        case PileDestination::DrawTop:
            s->drawPile.push_back(std::move(c));
            bus_.publish(CardAddedToPileEvent{addedUid, addedId, addedUpg, CardZone::Generated, CardZone::DrawPile, pid});
            break;
        case PileDestination::DrawRandom: {
            const std::size_t pos = s->drawPile.empty()
                                        ? 0
                                        : static_cast<std::size_t>(
                                              rng_.stream(RngChannel::Shuffle).nextInt(0, static_cast<int>(s->drawPile.size())));
            s->drawPile.insert(s->drawPile.begin() + static_cast<std::ptrdiff_t>(pos), std::move(c));
            bus_.publish(CardAddedToPileEvent{addedUid, addedId, addedUpg, CardZone::Generated, CardZone::DrawPile, pid});
            break;
        }
        case PileDestination::Hand:
            if (s->hand.size() < kMaxHandSize) {
                s->hand.push_back(std::move(c));
                bus_.publish(CardDrawnEvent{addedUid, addedId, addedUpg, 0, 1, CardZone::Generated, false, pid});
                bus_.publish(HandChangedEvent{s->hand.size(), pid});
            } else {
                s->discardPile.push_back(std::move(c));
                bus_.publish(CardAddedToPileEvent{addedUid, addedId, addedUpg, CardZone::Generated, CardZone::DiscardPile, pid});
            }
            break;
        case PileDestination::Discard:
            s->discardPile.push_back(std::move(c));
            bus_.publish(CardAddedToPileEvent{addedUid, addedId, addedUpg, CardZone::Generated, CardZone::DiscardPile, pid});
            break;
    }
    publishPileCounts(*s);
}

void CombatEngine::exhaustCard(CardInstance card, PlayerId actorId) {
    PlayerCombatSlot* s = slotFor(actorId);
    if (!s || !s->player) return;
    const PlayerId pid = s->player->uid;
    s->exhaustPile.push_back(std::move(card));
    s->player->cardsExhaustedThisCombat += 1;
    if (s->player->powers().has(PowerId::FeelNoPain)) {
        actions_.emplaceTop<GainBlockAction>(true, MonsterInstanceId::invalid(),
                                             s->player->powers().get(PowerId::FeelNoPain), pid);
    }
    if (s->player->powers().has(PowerId::DarkEmbrace)) {
        actions_.emplaceTop<DrawCardsAction>(s->player->powers().get(PowerId::DarkEmbrace), pid);
    }
    if (s->player->hasRelic("dead_branch")) {
        addRandomCardToHand(CardType::Attack, true, false, false, false, pid);
        bus_.publish(RelicTriggeredEvent{"dead_branch", pid});
    }
    publishPileCounts(*s);
}

void CombatEngine::exhaustRandomCardFromHand(PlayerId actorId) {
    PlayerCombatSlot* s = slotFor(actorId);
    if (!s || !s->player || s->hand.empty()) return;
    const PlayerId pid = s->player->uid;
    const int idx = rng_.stream(RngChannel::CombatAI).nextInt(0, static_cast<int>(s->hand.size()) - 1);
    CardInstance c = std::move(s->hand[static_cast<std::size_t>(idx)]);
    const CardInstanceId uid = c.uid;
    const std::string cardId = c.defId;
    const bool upg = c.upgraded;
    s->hand.erase(s->hand.begin() + idx);
    bus_.publish(CardDiscardedEvent{uid, cardId, upg, 0, 1, CardZone::ExhaustPile, pid});
    exhaustCard(std::move(c), actorId);
    bus_.publish(HandChangedEvent{s->hand.size(), pid});
}

void CombatEngine::discardRandomCardsFromHand(int count, PlayerId actorId) {
    PlayerCombatSlot* s = slotFor(actorId);
    if (!s || !s->player) return;
    const PlayerId pid = s->player->uid;
    struct DiscRec {
        CardInstanceId uid;
        std::string cardId;
        bool upgraded = false;
    };
    std::vector<DiscRec> moved;
    std::vector<CardInstance> slyToPlay;
    for (int i = 0; i < count && !s->hand.empty(); ++i) {
        const int idx = rng_.stream(RngChannel::CombatAI).nextInt(0, static_cast<int>(s->hand.size()) - 1);
        CardInstance c = std::move(s->hand[static_cast<std::size_t>(idx)]);
        moved.push_back(DiscRec{c.uid, c.defId, c.upgraded});
        if (c.isSly()) {
            slyToPlay.push_back(c);
        }
        s->discardPile.push_back(std::move(c));
        s->hand.erase(s->hand.begin() + idx);
        s->discardedThisTurn = true;
    }
    if (!moved.empty()) {
        const int total = static_cast<int>(moved.size());
        for (int i = 0; i < total; ++i) {
            const auto& r = moved[static_cast<std::size_t>(i)];
            bus_.publish(CardDiscardedEvent{r.uid, r.cardId, r.upgraded, i, total, CardZone::DiscardPile, pid});
        }
        bus_.publish(HandChangedEvent{s->hand.size(), pid});
        publishPileCounts(*s);
        for (const auto& sc : slyToPlay) {
            triggerSlyOnDiscard(*s, sc);
        }
        if (s->player->hasRelic("tingsha")) {
            for (int i = 0; i < total; ++i) {
                if (Monster* tgt = pickRandomLivingMonster()) {
                    actions_.emplaceBottom<DamageAction>(tgt->uid, 3, DamageType::Thorns, true, false,
                                                         MonsterInstanceId::invalid(), pid);
                }
            }
            bus_.publish(RelicTriggeredEvent{"tingsha", pid});
        }
    }
}

void CombatEngine::upgradeCardsInHand(bool allCards, PlayerId actorId) {
    PlayerCombatSlot* s = slotFor(actorId);
    if (!s || !s->player) return;
    const PlayerId pid = s->player->uid;
    std::vector<std::pair<CardInstanceId, std::string>> upgradedList;
    for (auto& c : s->hand) {
        if (c.canUpgrade()) {
            c.upgrade();
            upgradedList.emplace_back(c.uid, c.defId);
            if (!allCards) break;
        }
    }
    if (!upgradedList.empty()) {
        bus_.publish(HandChangedEvent{s->hand.size(), pid});
        const int total = static_cast<int>(upgradedList.size());
        for (int i = 0; i < total; ++i) {
            bus_.publish(CardUpgradedInCombatEvent{
                upgradedList[static_cast<std::size_t>(i)].first,
                upgradedList[static_cast<std::size_t>(i)].second,
                CardZone::Hand, i, total, pid});
        }
    }
}

void CombatEngine::upgradeAllCombatCards(PlayerId actorId) {
    PlayerCombatSlot* s = slotFor(actorId);
    if (!s || !s->player) return;
    const PlayerId pid = s->player->uid;
    struct UpgRec {
        CardInstanceId uid;
        std::string cardId;
        CardZone zone;
    };
    std::vector<UpgRec> upgradedList;
    auto upgVec = [&](std::vector<CardInstance>& v, CardZone zone) {
        for (auto& c : v) {
            if (c.canUpgrade()) {
                c.upgrade();
                upgradedList.push_back(UpgRec{c.uid, c.defId, zone});
            }
        }
    };
    upgVec(s->hand, CardZone::Hand);
    upgVec(s->drawPile, CardZone::DrawPile);
    upgVec(s->discardPile, CardZone::DiscardPile);
    bus_.publish(HandChangedEvent{s->hand.size(), pid});
    const int total = static_cast<int>(upgradedList.size());
    for (int i = 0; i < total; ++i) {
        const auto& u = upgradedList[static_cast<std::size_t>(i)];
        bus_.publish(CardUpgradedInCombatEvent{u.uid, u.cardId, u.zone, i, total, pid});
    }
}

void CombatEngine::addDiscoveryCard(bool zeroCostThisTurn, PlayerId actorId) {
    addRandomCardToHand(CardType::Attack, true, false, zeroCostThisTurn, false, actorId);
}

void CombatEngine::addRandomCardToHand(CardType filterType,
                                       bool anyType,
                                       bool colorlessOnly,
                                       bool zeroCostThisTurn,
                                       bool upgraded,
                                       PlayerId actorId) {
    PlayerCombatSlot* s = slotFor(actorId);
    if (!s || !s->player) return;
    const PlayerId pid = s->player->uid;
    const auto& db = ContentDatabase::instance();
    std::vector<const CardDef*> pool;
    if (colorlessOnly) {
        for (CardRarity r : {CardRarity::Uncommon, CardRarity::Rare}) {
            auto part = db.colorlessCardsByRarity(r, isMultiplayer());
            for (const auto* d : part) {
                if (d && (anyType || d->type == filterType)) pool.push_back(d);
            }
        }
    } else {
        for (CardRarity r : {CardRarity::Common, CardRarity::Uncommon, CardRarity::Rare}) {
            auto part = db.cardsByRarity(r, s->player->characterClass, true, isMultiplayer());
            for (const auto* d : part) {
                if (d && (anyType || d->type == filterType)) pool.push_back(d);
            }
        }
    }
    if (pool.empty()) return;
    const CardDef* picked = pool[static_cast<std::size_t>(
        rng_.stream(RngChannel::Card).nextInt(0, static_cast<int>(pool.size()) - 1))];
    CardInstance c;
    c.uid = cardIdGen_.next();
    c.defId = picked->id;
    c.upgraded = upgraded && !picked->noUpgrade;
    if (zeroCostThisTurn && !picked->xCost) {
        c.tempTurnCost = 0;
    }
    const CardInstanceId addedUid = c.uid;
    const std::string addedId = c.defId;
    const bool addedUpg = c.upgraded;
    if (s->hand.size() < kMaxHandSize) {
        s->hand.push_back(std::move(c));
        bus_.publish(CardDrawnEvent{addedUid, addedId, addedUpg, 0, 1, CardZone::Generated, false, pid});
        bus_.publish(HandChangedEvent{s->hand.size(), pid});
    } else {
        s->discardPile.push_back(std::move(c));
        bus_.publish(CardAddedToPileEvent{addedUid, addedId, addedUpg, CardZone::Generated, CardZone::DiscardPile, pid});
    }
    publishPileCounts(*s);
}

void CombatEngine::randomizeHandCosts(PlayerId actorId) {
    PlayerCombatSlot* s = slotFor(actorId);
    if (!s || !s->player) return;
    bool changed = false;
    for (auto& c : s->hand) {
        const auto* def = c.def();
        if (!def || c.isXCost() || !c.isPlayableType()) continue;
        const int baseCost = c.upgraded ? def->upgradedCost : def->cost;
        const int rolled = rng_.stream(RngChannel::Card).nextInt(0, 3);
        c.combatCostDelta = rolled - baseCost;
        c.tempTurnCost = -1;
        changed = true;
    }
    if (changed) {
        bus_.publish(HandChangedEvent{s->hand.size(), s->player->uid});
    }
}

void CombatEngine::playTopDrawPileCards(int count, PlayerId actorId) {
    PlayerCombatSlot* s = slotFor(actorId);
    if (!s || !s->player || count <= 0 || isCombatOver()) return;
    const PlayerId pid = s->player->uid;
    for (int i = 0; i < count && !isCombatOver(); ++i) {
        if (s->drawPile.empty()) {
            if (s->discardPile.empty()) break;
            reshuffleDiscardIntoDraw(*s);
        }
        if (s->drawPile.empty()) break;
        CardInstance card = std::move(s->drawPile.back());
        s->drawPile.pop_back();
        const auto* def = card.def();
        if (!def || !card.isPlayableType()) {
            s->discardPile.push_back(std::move(card));
            publishPileCounts(*s);
            continue;
        }
        MonsterInstanceId tgt;
        if (effectiveCardTargetFor(*s->player, card) == TargetType::SingleEnemy) {
            if (Monster* m = pickRandomLivingMonster()) tgt = m->uid;
            else {
                s->discardPile.push_back(std::move(card));
                publishPileCounts(*s);
                continue;
            }
        }
        auto prevInFlight = std::move(s->inFlightCard);
        s->inFlightCard = card;
        const int xVal = card.isXCost() ? s->player->energy : 0;
        const int blk = previewBlockFor(pid, card);
        if (blk > 0) {
            actions_.emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), blk, pid);
        }
        dispatchCardEffects(*s, card, tgt, PlayerId::invalid(), xVal);
        if (card.isExhaust()) {
            exhaustCard(std::move(*s->inFlightCard), pid);
        } else if (def->type != CardType::Power) {
            s->discardPile.push_back(std::move(*s->inFlightCard));
        }
        s->inFlightCard = std::move(prevInFlight);
        publishPileCounts(*s);
    }
}

void CombatEngine::discardAllAndDraw(PlayerId actorId) {
    PlayerCombatSlot* s = slotFor(actorId);
    if (!s || !s->player) return;
    const int n = static_cast<int>(s->hand.size());
    if (n <= 0) return;
    discardRandomCardsFromHand(n, actorId);
    actions_.emplaceBottom<DrawCardsAction>(n, actorId);
}

void CombatEngine::shuffleAllToDrawPile(PlayerId actorId) {
    PlayerCombatSlot* s = slotFor(actorId);
    if (!s || !s->player) return;
    const PlayerId pid = s->player->uid;
    int moved = 0;
    for (auto& c : s->hand) {
        s->drawPile.push_back(std::move(c));
        ++moved;
    }
    s->hand.clear();
    for (auto& c : s->discardPile) {
        s->drawPile.push_back(std::move(c));
        ++moved;
    }
    s->discardPile.clear();
    rng_.stream(RngChannel::Shuffle).shuffle(s->drawPile);
    bus_.publish(DeckShuffledEvent{moved, pid});
    bus_.publish(HandChangedEvent{0, pid});
    publishPileCounts(*s);
}

void CombatEngine::makeRandomHandCardFree(PlayerId actorId) {
    PlayerCombatSlot* s = slotFor(actorId);
    if (!s || !s->player) return;
    std::vector<CardInstance*> candidates;
    for (auto& c : s->hand) {
        if (c.isPlayableType() && !c.isXCost() && effectiveCardCostFor(*s->player, c) > 0) {
            candidates.push_back(&c);
        }
    }
    if (candidates.empty()) return;
    const std::size_t idx = static_cast<std::size_t>(
        rng_.stream(RngChannel::Card).nextInt(0, static_cast<int>(candidates.size()) - 1));
    candidates[idx]->tempTurnCost = 0;
    bus_.publish(HandChangedEvent{s->hand.size(), s->player->uid});
}

void CombatEngine::seekFromDrawToHand(int count, PlayerId actorId) {
    PlayerCombatSlot* s = slotFor(actorId);
    if (!s || !s->player || count <= 0) return;
    const PlayerId pid = s->player->uid;
    int moved = 0;
    while (moved < count && !s->drawPile.empty() && s->hand.size() < kMaxHandSize) {
        CardInstance c = std::move(s->drawPile.back());
        s->drawPile.pop_back();
        const CardInstanceId uid = c.uid;
        const std::string cid = c.defId;
        const bool upg = c.upgraded;
        s->hand.push_back(std::move(c));
        bus_.publish(CardDrawnEvent{uid, cid, upg, moved, count, CardZone::DrawPile, false, pid});
        ++moved;
    }
    if (moved > 0) {
        bus_.publish(HandChangedEvent{s->hand.size(), pid});
        publishPileCounts(*s);
    }
}

void CombatEngine::retrieveFromDiscardToHand(int count, bool freeThisTurn, PlayerId actorId) {
    PlayerCombatSlot* s = slotFor(actorId);
    if (!s || !s->player || count <= 0) return;
    const PlayerId pid = s->player->uid;
    int moved = 0;
    while (moved < count && !s->discardPile.empty() && s->hand.size() < kMaxHandSize) {
        CardInstance c = std::move(s->discardPile.back());
        s->discardPile.pop_back();
        if (freeThisTurn && !c.isXCost()) {
            c.tempTurnCost = 0;
        }
        const CardInstanceId uid = c.uid;
        const std::string cid = c.defId;
        const bool upg = c.upgraded;
        s->hand.push_back(std::move(c));
        bus_.publish(CardDrawnEvent{uid, cid, upg, moved, count, CardZone::DiscardPile, false, pid});
        ++moved;
    }
    if (moved > 0) {
        bus_.publish(HandChangedEvent{s->hand.size(), pid});
        publishPileCounts(*s);
    }
}

void CombatEngine::exhaustEntireHand(PlayerId actorId) {
    PlayerCombatSlot* s = slotFor(actorId);
    if (!s || !s->player || s->hand.empty()) return;
    const PlayerId pid = s->player->uid;
    std::vector<CardInstance> all = std::move(s->hand);
    s->hand.clear();
    const int total = static_cast<int>(all.size());
    for (int i = 0; i < total; ++i) {
        CardInstance& c = all[static_cast<std::size_t>(i)];
        bus_.publish(CardDiscardedEvent{c.uid, c.defId, c.upgraded, i, total, CardZone::ExhaustPile, pid});
        exhaustCard(std::move(c), pid);
    }
    bus_.publish(HandChangedEvent{0, pid});
}

MonsterInstanceId CombatEngine::spawnMonster(Monster m, bool initAiAndIntent) {
    if (!m.uid.isValid()) {
        m.uid = monsterIdGen_.next();
    }
    m.slotIndex = static_cast<int>(monsters_.size());
    const MonsterInstanceId newUid = m.uid;
    monsters_.push_back(std::move(m));
    if (Monster* stored = findMonster(newUid)) {
        if (initAiAndIntent) {
            MonsterAIRegistry::initMonster(*stored, *this, rng_.stream(RngChannel::CombatAI));
            if (!stored->intentLocked) {
                MonsterAIRegistry::rollIntent(*stored, player(), rng_.stream(RngChannel::CombatAI));
            }
        }
    }
    bus_.publish(MonsterSpawnedEvent{newUid});
    return newUid;
}

bool CombatEngine::instakillMonster(MonsterInstanceId uid, bool bypassUnawakened) {
    Monster* m = findMonster(uid);
    if (!m || !m->isAlive()) return false;
    if (bypassUnawakened && m->powers().has(PowerId::Unawakened)) {
        m->powers().remove(PowerId::Unawakened);
    }
    const int prevHp = m->hp();
    m->initHp(0, m->maxHp());
    m->clearBlock();
    recordPlayerDamageDealt(prevHp);
    bus_.publish(DamageDealtEvent{false, m->uid, MonsterInstanceId::invalid(), prevHp, 0, DamageType::HpLoss, true, player().uid});
    onMonsterDied(*m);
    checkEndOfCombatConditions();
    return true;
}

bool CombatEngine::setMonsterIntent(MonsterInstanceId uid, MonsterIntent intent, bool lockIntent) {
    Monster* m = findMonster(uid);
    if (!m || !m->isAlive()) return false;
    m->intent = std::move(intent);
    m->intentLocked = lockIntent;
    bus_.publish(MonsterIntentChangedEvent{m->uid});
    return true;
}

void CombatEngine::beginCardChoice(CardChoicePurpose purpose, int count, const std::string& promptTitle, PlayerId actorId) {
    PlayerCombatSlot* s = slotFor(actorId);
    if (!s || isCombatOver() || count <= 0) return;

    std::vector<CardInstance> candidates;
    if (purpose == CardChoicePurpose::PutDiscardOnDrawTop) {
        candidates = s->discardPile;
    } else if (purpose == CardChoicePurpose::UpgradeInHand) {
        for (const auto& c : s->hand) {
            if (c.canUpgrade()) candidates.push_back(c);
        }
    } else {
        candidates = s->hand;
    }

    if (candidates.empty()) return;

    const int req = std::min(count, static_cast<int>(candidates.size()));
    if (static_cast<int>(candidates.size()) <= req) {
        std::vector<CardInstanceId> autoIds;
        autoIds.reserve(candidates.size());
        for (const auto& c : candidates) autoIds.push_back(c.uid);
        applyChoiceToCards(*s, purpose, autoIds);
        return;
    }

    s->pendingChoice.active = true;
    s->pendingChoice.purpose = purpose;
    s->pendingChoice.requiredCount = req;
    s->pendingChoice.promptTitle = promptTitle;
    s->pendingChoice.candidates = std::move(candidates);
    fsm_.transitionTo(CombatPhase::WaitingForCardChoice);
    bus_.publish(CardChoiceRequestedEvent{purpose, req, promptTitle, s->player ? s->player->uid : PlayerId(1)});
}

bool CombatEngine::resolvePendingCardChoice(const std::vector<CardInstanceId>& chosenUids) {
    return resolvePendingCardChoiceAs(slots_[0].player->uid, chosenUids);
}

bool CombatEngine::resolvePendingCardChoiceAs(PlayerId actorId, const std::vector<CardInstanceId>& chosenUids) {
    PlayerCombatSlot* s = slotFor(actorId);
    if (!s || !s->pendingChoice.active) return false;
    if (static_cast<int>(chosenUids.size()) != s->pendingChoice.requiredCount) return false;

    for (std::size_t i = 0; i < chosenUids.size(); ++i) {
        if (!chosenUids[i].isValid()) return false;
        const bool inCandidates = std::any_of(s->pendingChoice.candidates.begin(), s->pendingChoice.candidates.end(),
                                              [uid = chosenUids[i]](const CardInstance& c) { return c.uid == uid; });
        if (!inCandidates) return false;
        for (std::size_t j = i + 1; j < chosenUids.size(); ++j) {
            if (chosenUids[i] == chosenUids[j]) return false;
        }
    }

    const CardChoicePurpose purpose = s->pendingChoice.purpose;
    const int chosenCount = static_cast<int>(chosenUids.size());
    s->pendingChoice = PendingCardChoice{};

    applyChoiceToCards(*s, purpose, chosenUids);
    if (!isCombatOver() && !hasAnyPendingCardChoice()) {
        fsm_.transitionTo(CombatPhase::PlayerInput);
        if (turnBarrier_.allLivingReady() && actions_.isIdle()) {
            fsm_.transitionTo(CombatPhase::PlayerTurnEnd);
        }
    }
    bus_.publish(CardChoiceResolvedEvent{purpose, chosenCount, actorId});
    return true;
}

void CombatEngine::applyChoiceToCards(PlayerCombatSlot& slot, CardChoicePurpose purpose, const std::vector<CardInstanceId>& chosenUids) {
    bool handChanged = false;
    bool pilesChanged = false;
    const PlayerId pid = slot.player->uid;
    struct HandMoveRec {
        CardInstanceId uid;
        std::string cardId;
        bool upgraded = false;
        CardZone target = CardZone::DiscardPile;
    };
    std::vector<HandMoveRec> handMoves;
    std::vector<std::pair<CardInstanceId, std::string>> handUpgrades;
    std::vector<CardInstance> slyToPlay;

    for (CardInstanceId uid : chosenUids) {
        if (purpose == CardChoicePurpose::PutDiscardOnDrawTop) {
            auto it = std::find_if(slot.discardPile.begin(), slot.discardPile.end(),
                                   [uid](const CardInstance& c) { return c.uid == uid; });
            if (it != slot.discardPile.end()) {
                CardInstance moved = std::move(*it);
                slot.discardPile.erase(it);
                const CardInstanceId mUid = moved.uid;
                const std::string mId = moved.defId;
                const bool mUpg = moved.upgraded;
                slot.drawPile.push_back(std::move(moved));
                pilesChanged = true;
                bus_.publish(CardAddedToPileEvent{mUid, mId, mUpg, CardZone::DiscardPile, CardZone::DrawPile, pid});
            }
            continue;
        }

        auto it = std::find_if(slot.hand.begin(), slot.hand.end(),
                               [uid](const CardInstance& c) { return c.uid == uid; });
        if (it == slot.hand.end()) continue;

        if (purpose == CardChoicePurpose::DiscardFromHand) {
            handMoves.push_back(HandMoveRec{it->uid, it->defId, it->upgraded, CardZone::DiscardPile});
            if (it->isSly()) {
                slyToPlay.push_back(*it);
            }
            slot.discardPile.push_back(std::move(*it));
            slot.hand.erase(it);
            slot.discardedThisTurn = true;
            handChanged = true;
            pilesChanged = true;
        } else if (purpose == CardChoicePurpose::ExhaustFromHand) {
            handMoves.push_back(HandMoveRec{it->uid, it->defId, it->upgraded, CardZone::ExhaustPile});
            CardInstance removed = std::move(*it);
            slot.hand.erase(it);
            exhaustCard(std::move(removed), pid);
            handChanged = true;
            pilesChanged = true;
        } else if (purpose == CardChoicePurpose::UpgradeInHand) {
            if (it->canUpgrade()) {
                it->upgrade();
                handUpgrades.emplace_back(it->uid, it->defId);
            }
            handChanged = true;
        } else if (purpose == CardChoicePurpose::PutHandOnDrawTop) {
            handMoves.push_back(HandMoveRec{it->uid, it->defId, it->upgraded, CardZone::DrawPile});
            slot.drawPile.push_back(std::move(*it));
            slot.hand.erase(it);
            handChanged = true;
            pilesChanged = true;
        }
    }

    if (!handMoves.empty()) {
        const int total = static_cast<int>(handMoves.size());
        for (int i = 0; i < total; ++i) {
            const auto& rec = handMoves[static_cast<std::size_t>(i)];
            bus_.publish(CardDiscardedEvent{rec.uid, rec.cardId, rec.upgraded, i, total, rec.target, pid});
        }
    }
    if (handChanged) {
        bus_.publish(HandChangedEvent{slot.hand.size(), pid});
    }
    if (!handUpgrades.empty()) {
        const int total = static_cast<int>(handUpgrades.size());
        for (int i = 0; i < total; ++i) {
            bus_.publish(CardUpgradedInCombatEvent{
                handUpgrades[static_cast<std::size_t>(i)].first,
                handUpgrades[static_cast<std::size_t>(i)].second,
                CardZone::Hand, i, total, pid});
        }
    }
    if (pilesChanged) {
        publishPileCounts(slot);
    }
    for (const auto& sc : slyToPlay) {
        triggerSlyOnDiscard(slot, sc);
    }
    if (purpose == CardChoicePurpose::DiscardFromHand && !handMoves.empty() && slot.player->hasRelic("tingsha")) {
        for (std::size_t i = 0; i < handMoves.size(); ++i) {
            if (Monster* tgt = pickRandomLivingMonster()) {
                actions_.emplaceBottom<DamageAction>(tgt->uid, 3, DamageType::Thorns, true, false,
                                                     MonsterInstanceId::invalid(), pid);
            }
        }
        bus_.publish(RelicTriggeredEvent{"tingsha", pid});
    }
}

void CombatEngine::triggerSlyOnDiscard(PlayerCombatSlot& slot, const CardInstance& discardedCard) {
    if (!slot.player || !slot.player->isAlive() || isCombatOver() || slyDepth_ >= 4) return;
    const auto* def = discardedCard.def();
    if (!def || !discardedCard.isPlayableType()) return;

    Player& p = *slot.player;
    slyDepth_ += 1;
    p.slyPlayedThisTurn += 1;

    MonsterInstanceId tgtId = MonsterInstanceId::invalid();
    if (effectiveCardTargetFor(p, discardedCard) == TargetType::SingleEnemy) {
        if (Monster* m = pickRandomLivingMonster()) {
            tgtId = m->uid;
        }
    }

    auto prevInFlight = std::move(slot.inFlightCard);
    slot.inFlightCard = discardedCard;

    const int blk = previewBlockFor(p.uid, discardedCard);
    if (blk > 0) {
        actions_.emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), blk, p.uid);
    }
    dispatchCardEffects(slot, discardedCard, tgtId, PlayerId::invalid(), p.energy);

    slot.inFlightCard = std::move(prevInFlight);
    slyDepth_ -= 1;
}

void CombatEngine::finishInFlightCardPlay(PlayerId actorId) {
    PlayerCombatSlot* s = slotFor(actorId);
    if (!s || !s->inFlightCard.has_value() || !s->player) return;

    Player& p = *s->player;
    CardInstance card = std::move(*s->inFlightCard);
    s->inFlightCard.reset();
    const bool isAttack = s->inFlightIsAttack;
    const bool isPower = s->inFlightIsPower;
    const MonsterInstanceId target = s->inFlightTarget;
    s->inFlightIsAttack = false;
    s->inFlightIsPower = false;
    s->inFlightTarget = MonsterInstanceId::invalid();
    s->inFlightTargetAlly = PlayerId::invalid();

    if (isAttack) {
        if (auto* aka = p.findRelic("akabeko")) {
            if (!aka->usedThisCombat && p.attacksPlayedThisCombat == 0) {
                aka->usedThisCombat = true;
                bus_.publish(RelicTriggeredEvent{"akabeko", p.uid});
            }
        }
        p.attacksPlayedThisCombat += 1;
        if (auto* pen = p.findRelic("pen_nib")) {
            if (pen->counter == 9) {
                pen->counter = 0;
                bus_.publish(RelicTriggeredEvent{"pen_nib", p.uid});
            } else {
                pen->counter += 1;
            }
        }
    }

    const bool exhausted = card.isExhaust();
    const auto* def = card.def();
    const CardType ctype = def ? def->type : (isAttack ? CardType::Attack : (isPower ? CardType::Power : CardType::Skill));
    const bool aoe = def && def->target == TargetType::AllEnemies;
    bus_.publish(CardPlayedEvent{card.uid, card.defId, target, exhausted, ctype, aoe, p.uid});
    if (exhausted) {
        exhaustCard(std::move(card), p.uid);
    } else if (!isPower) {
        s->discardPile.push_back(std::move(card));
        publishPileCounts(*s);
    }
    if (!isCombatOver() && !hasAnyPendingCardChoice() && turnBarrier_.allLivingReady() &&
        fsm_.currentState() == CombatPhase::PlayerInput) {
        fsm_.transitionTo(CombatPhase::PlayerTurnEnd);
    }
}

void CombatEngine::onPlayerLostHp(int amount, PlayerId playerId) {
    PlayerCombatSlot* s = slotFor(playerId);
    if (!s || !s->player || amount <= 0) return;
    Player& p = *s->player;
    p.combatHpLossCount += 1;

    if (auto* puzzle = p.findRelic("centennial_puzzle")) {
        if (!puzzle->usedThisCombat) {
            puzzle->usedThisCombat = true;
            actions_.emplaceBottom<DrawCardsAction>(3, p.uid);
            bus_.publish(RelicTriggeredEvent{"centennial_puzzle", p.uid});
        }
    }
    if (p.hasRelic("runic_cube")) {
        actions_.emplaceBottom<DrawCardsAction>(1, p.uid);
        bus_.publish(RelicTriggeredEvent{"runic_cube", p.uid});
    }

    auto reduceBfb = [](std::vector<CardInstance>& pile) {
        for (auto& c : pile) {
            if (c.defId == "blood_for_blood") {
                c.combatCostDelta -= 1;
            }
        }
    };
    reduceBfb(s->hand);
    reduceBfb(s->drawPile);
    reduceBfb(s->discardPile);

    if (!p.isAlive()) {
        for (auto it = p.potions.begin(); it != p.potions.end(); ++it) {
            if (it->defId == "fairy_potion") {
                p.potions.erase(it);
                const int reviveHp = std::max(1, (p.maxHp() * 30) / 100);
                p.initHp(reviveHp, p.maxHp());
                bus_.publish(HealedEvent{true, MonsterInstanceId::invalid(), reviveHp, p.uid});
                return;
            }
        }
        p.downedInCombat = true;
        s->turnEnded = true;
        turnBarrier_.onPlayerDowned(p.uid);
        bus_.publish(PlayerDownedEvent{p.uid});
    }
}

void CombatEngine::onMonsterTookUnblockedDamage(Monster& m, int dmg, DamageType type, PlayerId attackerId) {
    Player* attacker = findPlayer(attackerId);
    if (!attacker) attacker = &player();

    if (type == DamageType::Normal) {
        if (attacker->powers().has(PowerId::Envenom) && m.isAlive()) {
            actions_.emplaceTop<ApplyPoisonAction>(m.uid, attacker->powers().get(PowerId::Envenom), false, attacker->uid);
        }

        if (m.powers().has(PowerId::CurlUp) && m.isAlive()) {
            const int amt = m.powers().get(PowerId::CurlUp);
            m.powers().remove(PowerId::CurlUp);
            actions_.emplaceTop<GainBlockAction>(false, m.uid, amt);
        }

        if (m.powers().has(PowerId::PlatedArmor) && m.isAlive()) {
            const int rem = m.powers().get(PowerId::PlatedArmor) - 1;
            if (rem <= 0) {
                m.powers().remove(PowerId::PlatedArmor);
                bus_.publish(PowerChangedEvent{false, m.uid, PowerId::PlatedArmor, 0, -1});
            } else {
                m.powers().set(PowerId::PlatedArmor, rem);
                bus_.publish(PowerChangedEvent{false, m.uid, PowerId::PlatedArmor, rem, -1});
            }
        }
    }

    if (type != DamageType::HpLoss && m.defId == "lagavulin" && m.asleep && m.isAlive()) {
        m.asleep = false;
        m.powers().remove(PowerId::Sleeping);
        m.aiPhase = 0;
        MonsterAIRegistry::rollIntent(m, player(), rng_.stream(RngChannel::CombatAI));
        bus_.publish(MonsterIntentChangedEvent{m.uid});
    }

    if (type != DamageType::HpLoss && m.defId == "the_guardian" && !m.defensiveMode && m.isAlive()) {
        m.modeShiftRemaining -= dmg;
        if (m.modeShiftRemaining <= 0) {
            m.modeShiftRemaining = 0;
            m.powers().remove(PowerId::ModeShift);
            m.defensiveMode = true;
            m.aiPhase = 0;
            m.gainBlock(20);
            m.powers().set(PowerId::SharpHide, 3);
            MonsterAIRegistry::rollIntent(m, player(), rng_.stream(RngChannel::CombatAI));
            bus_.publish(MonsterIntentChangedEvent{m.uid});
        } else {
            m.powers().set(PowerId::ModeShift, m.modeShiftRemaining);
        }
    }

    if (type == DamageType::Normal && m.powers().has(PowerId::SharpHide) && m.isAlive()) {
        const int thorns = m.powers().get(PowerId::SharpHide);
        actions_.emplaceTop<DamageAction>(MonsterInstanceId::invalid(), thorns, DamageType::Thorns, true, true, m.uid, attacker->uid);
    }

    if (type != DamageType::HpLoss && m.defId == "ceremonial_beast" &&
        m.powers().has(PowerId::Plow) && m.isAlive() && m.hp() <= 150) {
        m.powers().remove(PowerId::Plow);
        bus_.publish(PowerChangedEvent{false, m.uid, PowerId::Plow, 0, -1});
        if (m.powers().get(PowerId::Strength) > 0) {
            const int prevStr = m.powers().get(PowerId::Strength);
            m.powers().remove(PowerId::Strength);
            bus_.publish(PowerChangedEvent{false, m.uid, PowerId::Strength, 0, -prevStr});
        }
        m.aiPhase = 100;
        m.intent = MonsterIntent{};
        m.intent.moveId = 99;
        m.intent.moveName = "破防眩晕";
        m.intent.type = IntentType::Sleep;
        bus_.publish(MonsterIntentChangedEvent{m.uid});
    }

    if ((m.defId == "slime_boss" || m.defId == "acid_slime_l" || m.defId == "spike_slime_l") &&
        !m.splitTriggered && m.isAlive() && m.hp() * 2 <= m.maxHp()) {
        m.splitTriggered = true;
        spawnSplitSlimes(m.uid);
    }
}

void CombatEngine::spawnSplitSlimes(MonsterInstanceId parentUid) {
    Monster* parent = findMonster(parentUid);
    if (!parent) return;

    const int childHp = std::max(1, parent->hp());
    const std::string parentDefId = parent->defId;
    std::string childA = "acid_slime_m";
    std::string childB = "acid_slime_m";
    if (parentDefId == "slime_boss") {
        childA = "acid_slime_l";
        childB = "spike_slime_l";
    } else if (parentDefId == "spike_slime_l") {
        childA = "spike_slime_m";
        childB = "spike_slime_m";
    }

    parent->initHp(0, parent->maxHp());
    parent->clearBlock();
    bus_.publish(MonsterDiedEvent{parentUid, parentDefId});

    const std::string children[2] = {childA, childB};
    for (int i = 0; i < 2; ++i) {
        const auto* def = ContentDatabase::instance().findMonster(children[i]);
        if (!def) continue;
        Monster child;
        child.uid = monsterIdGen_.next();
        child.defId = def->id;
        child.setName(def->name);
        child.spriteKey = def->sprite;
        child.spriteScale = def->scale;
        child.tintR = def->tint[0];
        child.tintG = def->tint[1];
        child.tintB = def->tint[2];
        child.tier = def->tier;
        child.initHp(childHp, childHp);
        const MonsterInstanceId newUid = child.uid;
        monsters_.push_back(std::move(child));
        if (Monster* stored = findMonster(newUid)) {
            MonsterAIRegistry::initMonster(*stored, *this, rng_.stream(RngChannel::CombatAI));
            MonsterAIRegistry::rollIntent(*stored, player(), rng_.stream(RngChannel::CombatAI));
        }
        bus_.publish(MonsterSpawnedEvent{newUid});
    }
}

void CombatEngine::onMonsterDied(Monster& m) {
    if (m.powers().has(PowerId::Unawakened)) {
        m.powers().remove(PowerId::Unawakened);
        m.powers().remove(PowerId::Curiosity);
        m.powers().remove(PowerId::Vulnerable);
        m.powers().remove(PowerId::Weak);
        m.powers().remove(PowerId::Poison);
        m.powers().remove(PowerId::Doom);
        m.clearBlock();
        m.initHp(m.maxHp(), m.maxHp());
        m.aiPhase = 1;
        m.turnCount = 0;
        MonsterAIRegistry::rollIntent(m, player(), rng_.stream(RngChannel::CombatAI));
        bus_.publish(HealedEvent{false, m.uid, m.maxHp(), PlayerId(1)});
        bus_.publish(PowerChangedEvent{false, m.uid, PowerId::Unawakened, 0, -1});
        bus_.publish(MonsterIntentChangedEvent{m.uid});
        return;
    }
    monstersKilled_ += 1;
    if (m.powers().has(PowerId::SporeCloud)) {
        const int vuln = m.powers().get(PowerId::SporeCloud);
        for (Player* p : livingPlayers()) {
            actions_.emplaceTop<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Vulnerable, vuln, true, p->uid);
        }
    }
    if (m.defId == "kin_priest") {
        for (auto& other : monsters_) {
            if (other.uid != m.uid && other.defId == "kin_follower" && other.isAlive()) {
                other.initHp(0, other.maxHp());
                other.clearBlock();
                bus_.publish(MonsterDiedEvent{other.uid, other.defId});
            }
        }
    }
    if (m.defId == "waterfall_giant" && m.powers().has(PowerId::SteamEruption)) {
        const int steamBase = m.powers().get(PowerId::SteamEruption);
        m.powers().remove(PowerId::SteamEruption);
        if (steamBase > 0) {
            for (Player* p : livingPlayers()) {
                int steam = steamBase;
                int absorbed = 0;
                if (p->block() > 0) {
                    absorbed = std::min(p->block(), steam);
                    p->setBlock(p->block() - absorbed);
                    steam -= absorbed;
                }
                if (steam > 0 && p->hasRelic("beating_remnant")) {
                    const int allowed = std::max(0, 20 - p->hpLostThisTurn);
                    if (steam > allowed) {
                        steam = allowed;
                        bus_.publish(RelicTriggeredEvent{"beating_remnant", p->uid});
                    }
                }
                const int hpLost = (steam > 0) ? p->takeUnblockedHpLoss(steam) : 0;
                if (hpLost > 0) {
                    p->hpLostThisTurn += hpLost;
                    onPlayerLostHp(hpLost, p->uid);
                }
                bus_.publish(DamageDealtEvent{true, MonsterInstanceId::invalid(), m.uid, hpLost, absorbed, DamageType::Thorns, !p->isAlive(), p->uid});
            }
        }
    }
    if (m.impaledArrows > 0) {
        returnArrowsFromMonster(m);
    }
    bus_.publish(MonsterDiedEvent{m.uid, m.defId});
}

void CombatEngine::channelOrb(OrbType type, PlayerId actorId) {
    Player* p = findPlayer(actorId);
    if (!p || !p->isAlive()) return;
    if (p->maxOrbSlots <= 0) {
        p->maxOrbSlots = 1; // Official STS2: non-Defect gains 1 slot on first Channel
    }
    if (static_cast<int>(p->orbs.size()) >= p->maxOrbSlots) {
        evokeOrb(actorId);
    }
    OrbInstance orb;
    orb.type = type;
    orb.value = (type == OrbType::Dark) ? 6 : (type == OrbType::Glass ? 4 : 0);
    p->orbs.push_back(orb);
    bus_.publish(OrbChangedEvent{p->uid, type, static_cast<int>(p->orbs.size()) - 1, false, orb.value});
}

void CombatEngine::evokeOrb(PlayerId actorId) {
    Player* p = findPlayer(actorId);
    if (!p || !p->isAlive() || p->orbs.empty()) return;
    // Rightmost (front-most) orb is evoked first in our queue (index 0 = rightmost/oldest)
    const OrbInstance orb = p->orbs.front();
    p->orbs.erase(p->orbs.begin());
    const int focus = p->powers().get(PowerId::Focus);
    switch (orb.type) {
        case OrbType::Lightning: {
            const int dmg = std::max(0, 8 + focus);
            Monster* tgt = pickRandomLivingMonster();
            if (tgt) {
                const int finalDmg = tgt->powers().has(PowerId::LockOn) ? (dmg * 3) / 2 : dmg;
                actions_.emplaceTop<DamageAction>(tgt->uid, finalDmg, DamageType::Thorns, true, false, MonsterInstanceId::invalid(), p->uid);
            }
            break;
        }
        case OrbType::Frost: {
            const int blk = std::max(0, 5 + focus);
            if (blk > 0) {
                actions_.emplaceTop<GainBlockAction>(true, MonsterInstanceId::invalid(), blk, p->uid);
            }
            break;
        }
        case OrbType::Dark: {
            int bestHp = 1 << 30;
            MonsterInstanceId bestUid;
            for (const auto& m : monsters_) {
                if (m.isAlive() && m.hp() < bestHp) {
                    bestHp = m.hp();
                    bestUid = m.uid;
                }
            }
            if (bestUid.isValid()) {
                const Monster* tm = findMonster(bestUid);
                const int finalDmg = (tm && tm->powers().has(PowerId::LockOn)) ? (orb.value * 3) / 2 : orb.value;
                actions_.emplaceTop<DamageAction>(bestUid, std::max(0, finalDmg), DamageType::Thorns, true, false, MonsterInstanceId::invalid(), p->uid);
            }
            break;
        }
        case OrbType::Plasma: {
            actions_.emplaceTop<GainEnergyAction>(2, p->uid);
            break;
        }
        case OrbType::Glass: {
            const int dmg = std::max(0, (orb.value + focus) * 2);
            if (dmg > 0) {
                actions_.emplaceTop<DamageAllEnemiesAction>(dmg, false, true, DamageType::Thorns, p->uid);
            }
            break;
        }
    }
    bus_.publish(OrbChangedEvent{p->uid, orb.type, 0, true, orb.value});
}

void CombatEngine::evokeAllOrbs(PlayerId actorId) {
    Player* p = findPlayer(actorId);
    if (!p) return;
    const int n = static_cast<int>(p->orbs.size());
    for (int i = 0; i < n; ++i) {
        evokeOrb(actorId);
    }
}

void CombatEngine::increaseOrbSlots(int delta, PlayerId actorId) {
    Player* p = findPlayer(actorId);
    if (!p || delta <= 0) return;
    p->maxOrbSlots = std::min(10, p->maxOrbSlots + delta);
}

void CombatEngine::triggerStartOfTurnOrbs(Player& p) {
    for (const auto& orb : p.orbs) {
        if (orb.type == OrbType::Plasma) {
            p.energy += 1;
        }
    }
}

void CombatEngine::triggerEndOfTurnOrbs(Player& p) {
    if (p.orbs.empty()) return;
    const int focus = p.powers().get(PowerId::Focus);
    const int loopBonus = p.powers().get(PowerId::Loop);
    for (std::size_t idx = 0; idx < p.orbs.size(); ++idx) {
        const int repeats = (idx == 0 && loopBonus > 0) ? (1 + loopBonus) : 1;
        for (int r = 0; r < repeats; ++r) {
            auto& orb = p.orbs[idx];
            switch (orb.type) {
                case OrbType::Lightning: {
                    const int dmg = std::max(0, 3 + focus);
                    if (p.powers().has(PowerId::Electrodynamics)) {
                        actions_.emplaceBottom<DamageAllEnemiesAction>(dmg, false, true, DamageType::Thorns, p.uid);
                    } else if (Monster* tgt = pickRandomLivingMonster()) {
                        const int finalDmg = tgt->powers().has(PowerId::LockOn) ? (dmg * 3) / 2 : dmg;
                        actions_.emplaceBottom<DamageAction>(tgt->uid, finalDmg, DamageType::Thorns, true, false, MonsterInstanceId::invalid(), p.uid);
                    }
                    break;
                }
                case OrbType::Frost: {
                    const int blk = std::max(0, 2 + focus);
                    if (blk > 0) {
                        actions_.emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), blk, p.uid);
                    }
                    break;
                }
                case OrbType::Dark: {
                    orb.value = std::max(0, orb.value + 6 + focus);
                    break;
                }
                case OrbType::Glass: {
                    const int dmg = std::max(0, orb.value + focus);
                    if (dmg > 0) {
                        actions_.emplaceBottom<DamageAllEnemiesAction>(dmg, false, true, DamageType::Thorns, p.uid);
                    }
                    if (orb.value > 0) orb.value -= 1;
                    break;
                }
                case OrbType::Plasma:
                    break; // Plasma triggers at start of turn
            }
        }
    }
}

void CombatEngine::shootArrow(MonsterInstanceId target, int baseDamage, PlayerId actorId) {
    Player* p = findPlayer(actorId);
    Monster* m = findMonster(target);
    if (!p || !p->isAlive() || !m || !m->isAlive()) return;
    // STS2 Fool rule: Shots fizzle without hitting or consuming Aim if no Arrow is available
    if (p->arrows <= 0) return;
    p->arrows -= 1;
    const int aimBonus = p->powers().get(PowerId::Aim);
    if (aimBonus > 0) {
        p->powers().remove(PowerId::Aim);
        bus_.publish(PowerChangedEvent{true, MonsterInstanceId::invalid(), PowerId::Aim, 0, -aimBonus, p->uid});
    }
    const int totalDmg = DamageCalculator::computePlayerAttackDamage(baseDamage, *p, m, 1, true, aimBonus);
    actions_.emplaceTop<DamageAction>(m->uid, totalDmg, DamageType::Normal, true, false, MonsterInstanceId::invalid(), p->uid);
    // Impaled ignores Artifact (not a debuff)
    m->impaledArrows += 1;
    m->impaledByPlayer[p->uid.value()] += 1;
    m->powers().set(PowerId::Impaled, m->impaledArrows);
    bus_.publish(ArrowChangedEvent{p->uid, m->uid, p->arrows, p->maxArrows, m->impaledArrows, false});
}

void CombatEngine::dislodgeArrows(MonsterInstanceId target, PlayerId actorId) {
    Player* p = findPlayer(actorId);
    Monster* m = findMonster(target);
    if (!p || !m) return;
    auto it = m->impaledByPlayer.find(p->uid.value());
    if (it == m->impaledByPlayer.end() || it->second <= 0) return;
    const int recovered = it->second;
    it->second = 0;
    m->impaledArrows = std::max(0, m->impaledArrows - recovered);
    m->impaleHitCounter = 0;
    m->powers().set(PowerId::Impaled, m->impaledArrows);
    p->arrows += recovered;
    if (p->arrows > p->maxArrows) p->maxArrows = p->arrows;
    bus_.publish(ArrowChangedEvent{p->uid, m->uid, p->arrows, p->maxArrows, m->impaledArrows, true});
}

void CombatEngine::dislodgeOneArrowFromMonster(MonsterInstanceId target) {
    Monster* m = findMonster(target);
    if (!m || m->impaledArrows <= 0) return;
    for (auto& kv : m->impaledByPlayer) {
        if (kv.second <= 0) continue;
        kv.second -= 1;
        m->impaledArrows = std::max(0, m->impaledArrows - 1);
        m->powers().set(PowerId::Impaled, m->impaledArrows);
        if (Player* owner = findPlayer(PlayerId(kv.first))) {
            owner->arrows += 1;
            if (owner->arrows > owner->maxArrows) owner->maxArrows = owner->arrows;
            bus_.publish(ArrowChangedEvent{owner->uid, m->uid, owner->arrows, owner->maxArrows, m->impaledArrows, true});
        }
        return;
    }
}

void CombatEngine::returnArrowsFromMonster(Monster& m) {
    for (auto& kv : m.impaledByPlayer) {
        if (kv.second <= 0) continue;
        if (Player* owner = findPlayer(PlayerId(kv.first))) {
            owner->arrows += kv.second;
            if (owner->arrows > owner->maxArrows) owner->maxArrows = owner->arrows;
            bus_.publish(ArrowChangedEvent{owner->uid, m.uid, owner->arrows, owner->maxArrows, 0, true});
        }
        kv.second = 0;
    }
    m.impaledArrows = 0;
    m.impaleHitCounter = 0;
    m.powers().remove(PowerId::Impaled);
}

void CombatEngine::gainArrow(int delta, PlayerId actorId) {
    Player* p = findPlayer(actorId);
    if (!p || delta <= 0) return;
    p->maxArrows += delta;
    p->arrows += delta;
    bus_.publish(ArrowChangedEvent{p->uid, MonsterInstanceId::invalid(), p->arrows, p->maxArrows, 0, false});
}

namespace {

PowerId elemToPowerId(ElementType e) {
    switch (e) {
        case ElementType::Pyro:    return PowerId::ElemPyro;
        case ElementType::Hydro:   return PowerId::ElemHydro;
        case ElementType::Cryo:    return PowerId::ElemCryo;
        case ElementType::Electro: return PowerId::ElemElectro;
        case ElementType::Dendro:  return PowerId::ElemDendro;
        default:                   return PowerId::Count;
    }
}

bool isLingeringElement(ElementType e) {
    return e == ElementType::Pyro || e == ElementType::Hydro || e == ElementType::Cryo ||
           e == ElementType::Electro || e == ElementType::Dendro;
}

int countBits32(std::uint32_t v) {
    int c = 0;
    while (v) { c += static_cast<int>(v & 1u); v >>= 1; }
    return c;
}

} // namespace

ElementType CombatEngine::effectiveCardElement(const Player& p, const CardDef& def) const {
    if (def.type == CardType::Attack && def.element == ElementType::None && p.powers().has(PowerId::LuminePyroInfusion)) {
        return ElementType::Pyro;
    }
    return def.element;
}

int CombatEngine::countMonsterElementAuras(const Monster& m) const {
    int c = 0;
    const auto& pw = m.powers();
    if (pw.has(PowerId::ElemPyro)) ++c;
    if (pw.has(PowerId::ElemHydro)) ++c;
    if (pw.has(PowerId::ElemCryo)) ++c;
    if (pw.has(PowerId::ElemElectro)) ++c;
    if (pw.has(PowerId::ElemDendro)) ++c;
    if (pw.has(PowerId::ElemQuicken)) ++c;
    if (pw.has(PowerId::ElemFrozen)) ++c;
    if (pw.has(PowerId::ElemBurning)) ++c;
    return c;
}

void CombatEngine::doubleMonsterElementAuras(MonsterInstanceId target, PlayerId actorId) {
    Monster* m = findMonster(target);
    if (!m || !m->isAlive()) return;
    static const PowerId kAuras[] = {
        PowerId::ElemPyro, PowerId::ElemHydro, PowerId::ElemCryo, PowerId::ElemElectro,
        PowerId::ElemDendro, PowerId::ElemQuicken, PowerId::ElemBurning
    };
    for (PowerId aid : kAuras) {
        const int cur = m->powers().get(aid);
        if (cur > 0) {
            m->powers().set(aid, cur * 2);
            bus_.publish(PowerChangedEvent{false, m->uid, aid, cur * 2, cur, actorId});
        }
    }
}

void CombatEngine::gainDendroCore(int count, PlayerId actorId) {
    Player* p = findPlayer(actorId);
    if (!p || count <= 0) return;
    const int em = std::max(0, p->powers().get(PowerId::ElementalMastery));
    const float prim = p->powers().has(PowerId::LuminePrimordialPower) ? 1.5f : 1.0f;
    for (int i = 0; i < count; ++i) {
        p->dendroCores += 1;
        if (p->hasRelic("serenitea_charm")) {
            const int healed = p->heal(1);
            if (healed > 0) bus_.publish(HealedEvent{true, MonsterInstanceId::invalid(), healed, p->uid});
            bus_.publish(RelicTriggeredEvent{"serenitea_charm", p->uid});
        }
        if (p->powers().has(PowerId::LuminePureLotus)) {
            const int bonus = p->powers().get(PowerId::LuminePureLotus);
            actions_.emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), bonus, p->uid);
            if (Monster* rm = pickRandomLivingMonster()) {
                actions_.emplaceBottom<DamageAction>(rm->uid, std::max(3, bonus), DamageType::Thorns, true, false, MonsterInstanceId::invalid(), p->uid);
            }
        }
        if (p->dendroCores > p->maxDendroCores) {
            p->dendroCores -= 1;
            const int bloomDmg = std::max(1, static_cast<int>(std::round(static_cast<float>(6 + em) * prim)));
            actions_.emplaceBottom<DamageAllEnemiesAction>(bloomDmg, false, true, DamageType::Thorns, p->uid);
            bus_.publish(DendroCoresChangedEvent{p->uid, p->dendroCores, p->maxDendroCores, true});
        } else {
            bus_.publish(DendroCoresChangedEvent{p->uid, p->dendroCores, p->maxDendroCores, false});
        }
    }
}

void CombatEngine::detonateDendroCores(int maxCount,
                                       ElementType catalyst,
                                       MonsterInstanceId preferredTarget,
                                       PlayerId actorId) {
    Player* p = findPlayer(actorId);
    if (!p || p->dendroCores <= 0 || maxCount <= 0) return;
    const int n = std::min(p->dendroCores, maxCount);
    p->dendroCores -= n;
    bus_.publish(DendroCoresChangedEvent{p->uid, p->dendroCores, p->maxDendroCores, true});

    const int em = std::max(0, p->powers().get(PowerId::ElementalMastery));
    const float prim = p->powers().has(PowerId::LuminePrimordialPower) ? 1.5f : 1.0f;
    auto scaleRx = [prim](int base) { return std::max(1, static_cast<int>(std::round(static_cast<float>(base) * prim))); };

    if (catalyst == ElementType::Electro) {
        const int dmg = scaleRx(10 + 2 * em);
        for (int i = 0; i < n; ++i) {
            Monster* tgt = findMonster(preferredTarget);
            if (!tgt || !tgt->isAlive()) tgt = pickRandomLivingMonster();
            if (tgt) {
                const MonsterInstanceId tgtUid = tgt->uid;
                const HitResolution hit = DamageCalculator::resolveIncomingHit(*tgt, dmg, DamageType::Thorns, false, false);
                recordPlayerDamageDealt(hit.hpLost);
                bus_.publish(DamageDealtEvent{false, tgtUid, MonsterInstanceId::invalid(), hit.hpLost, hit.blocked, DamageType::Thorns, !tgt->isAlive(), p->uid});
                if (hit.hpLost > 0) onMonsterTookUnblockedDamage(*tgt, hit.hpLost, DamageType::Thorns, p->uid);
                tgt = findMonster(tgtUid);
                if (tgt && !tgt->isAlive() && !tgt->splitTriggered) onMonsterDied(*tgt);
                if (Monster* ref = findMonster(tgtUid)) {
                    onElementalReaction(*p, *ref, ElementalReactionType::Hyperbloom, ElementType::Electro, ElementType::Dendro, dmg);
                }
            }
        }
        checkEndOfCombatConditions();
    } else if (catalyst == ElementType::Pyro) {
        const int dmg = scaleRx(10 + 2 * em);
        for (int i = 0; i < n; ++i) {
            std::vector<MonsterInstanceId> tgts;
            for (const auto& m : monsters_) if (m.isAlive()) tgts.push_back(m.uid);
            for (MonsterInstanceId uid : tgts) {
                Monster* m = findMonster(uid);
                if (!m || !m->isAlive()) continue;
                const HitResolution hit = DamageCalculator::resolveIncomingHit(*m, dmg, DamageType::Thorns, false, false);
                recordPlayerDamageDealt(hit.hpLost);
                bus_.publish(DamageDealtEvent{false, m->uid, MonsterInstanceId::invalid(), hit.hpLost, hit.blocked, DamageType::Thorns, !m->isAlive(), p->uid});
                if (hit.hpLost > 0) onMonsterTookUnblockedDamage(*m, hit.hpLost, DamageType::Thorns, p->uid);
                if (!m->isAlive() && !m->splitTriggered) onMonsterDied(*m);
            }
            // User decision 4.B: Burgeon deals 1 blockable Thorns self-damage to triggering player per core!
            const HitResolution selfHit = DamageCalculator::resolveIncomingHit(*p, 1, DamageType::Thorns, true, p->hasRelic("torii"));
            if (selfHit.hpLost > 0) onPlayerLostHp(selfHit.hpLost, p->uid);
            bus_.publish(DamageDealtEvent{true, MonsterInstanceId::invalid(), MonsterInstanceId::invalid(), selfHit.hpLost, selfHit.blocked, DamageType::Thorns, !p->isAlive(), p->uid});
            if (Monster* ref = findMonster(preferredTarget)) {
                onElementalReaction(*p, *ref, ElementalReactionType::Burgeon, ElementType::Pyro, ElementType::Dendro, dmg);
            } else if (Monster* rm = pickRandomLivingMonster()) {
                onElementalReaction(*p, *rm, ElementalReactionType::Burgeon, ElementType::Pyro, ElementType::Dendro, dmg);
            }
        }
        checkEndOfCombatConditions();
    } else {
        const int dmg = scaleRx(6 + em);
        for (int i = 0; i < n; ++i) {
            std::vector<MonsterInstanceId> tgts;
            for (const auto& m : monsters_) if (m.isAlive()) tgts.push_back(m.uid);
            for (MonsterInstanceId uid : tgts) {
                Monster* m = findMonster(uid);
                if (!m || !m->isAlive()) continue;
                const HitResolution hit = DamageCalculator::resolveIncomingHit(*m, dmg, DamageType::Thorns, false, false);
                recordPlayerDamageDealt(hit.hpLost);
                bus_.publish(DamageDealtEvent{false, m->uid, MonsterInstanceId::invalid(), hit.hpLost, hit.blocked, DamageType::Thorns, !m->isAlive(), p->uid});
                if (hit.hpLost > 0) onMonsterTookUnblockedDamage(*m, hit.hpLost, DamageType::Thorns, p->uid);
                if (!m->isAlive() && !m->splitTriggered) onMonsterDied(*m);
            }
        }
        checkEndOfCombatConditions();
    }
}

void CombatEngine::onElementalReaction(Player& p,
                                       Monster& m,
                                       ElementalReactionType reaction,
                                       ElementType triggerElem,
                                       ElementType auraElem,
                                       int bonusVal) {
    p.reactionsTriggeredThisTurn += 1;
    p.reactionsTriggeredThisCombat += 1;
    p.distinctReactionsMaskThisTurn |= (1u << static_cast<unsigned int>(reaction));
    bus_.publish(ElementalReactionEvent{p.uid, m.uid, reaction, triggerElem, auraElem, bonusVal});

    const bool isPyroRx = (reaction == ElementalReactionType::Vaporize || reaction == ElementalReactionType::Melt ||
                           reaction == ElementalReactionType::Overloaded || reaction == ElementalReactionType::Burning ||
                           reaction == ElementalReactionType::Burgeon);
    const bool isCryoRx = (reaction == ElementalReactionType::Melt || reaction == ElementalReactionType::Superconduct ||
                           reaction == ElementalReactionType::Frozen || reaction == ElementalReactionType::Shatter);
    const bool isLotusCat = (reaction == ElementalReactionType::Bloom || reaction == ElementalReactionType::Burning ||
                             reaction == ElementalReactionType::Quicken || reaction == ElementalReactionType::Aggravate ||
                             reaction == ElementalReactionType::Spread || reaction == ElementalReactionType::Hyperbloom ||
                             reaction == ElementalReactionType::Burgeon);

    if (reaction == ElementalReactionType::Swirl) {
        if (p.powers().has(PowerId::LumineSwirlVuln)) {
            const int sv = p.powers().get(PowerId::LumineSwirlVuln);
            for (const auto& tm : monsters_) {
                if (tm.isAlive()) actions_.emplaceBottom<ApplyPowerAction>(false, tm.uid, PowerId::Vulnerable, sv, false, p.uid);
            }
        }
        if (p.hasRelic("viridescent_chime")) {
            for (const auto& tm : monsters_) {
                if (tm.isAlive()) actions_.emplaceBottom<ApplyPowerAction>(false, tm.uid, PowerId::Vulnerable, 1, false, p.uid);
            }
            bus_.publish(RelicTriggeredEvent{"viridescent_chime", p.uid});
        }
    }
    if (isPyroRx && p.powers().has(PowerId::LuminePyroRefund)) {
        const int cap = p.powers().get(PowerId::LuminePyroRefund);
        if (p.pyroRefundUsedThisTurn < cap) {
            p.pyroRefundUsedThisTurn += 1;
            actions_.emplaceBottom<GainEnergyAction>(1, p.uid);
            actions_.emplaceBottom<DrawCardsAction>(1, p.uid);
        }
    }
    if (isCryoRx && p.powers().has(PowerId::LumineCryoMastery)) {
        const int cm = p.powers().get(PowerId::LumineCryoMastery);
        actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::ElementalMastery, cm, false, p.uid);
        actions_.emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), cm * 4, p.uid);
    }
    if (p.powers().has(PowerId::LumineReactionBlock)) {
        actions_.emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), p.powers().get(PowerId::LumineReactionBlock), p.uid);
    }
    if (p.powers().has(PowerId::LumineStarResonance)) {
        const int drawCap = 1 + p.powers().get(PowerId::LumineStarResonance);
        if (p.starResonanceDrawsThisTurn < drawCap) {
            p.starResonanceDrawsThisTurn += 1;
            actions_.emplaceBottom<DrawCardsAction>(1, p.uid);
        }
    }
    if (isLotusCat && p.powers().has(PowerId::LumineLotusLamp) && !p.lotusEnhancedThisTurn) {
        p.lotusEnhancedThisTurn = true;
        const int lotusDmg = (p.powers().get(PowerId::LumineLotusLamp) >= 3) ? 9 : 6;
        actions_.emplaceBottom<DamageAllEnemiesAction>(lotusDmg, false, true, DamageType::Thorns, p.uid);
    }

    // Relics
    if (!p.firstReactionThisTurn) {
        p.firstReactionThisTurn = true;
        if (p.hasRelic("astral_seven_prism")) {
            actions_.emplaceBottom<DrawCardsAction>(1, p.uid);
            bus_.publish(RelicTriggeredEvent{"astral_seven_prism", p.uid});
        }
    }
    if (!p.firstReactionThisCombat) {
        p.firstReactionThisCombat = true;
        if (p.hasRelic("adventurer_pocket_watch")) {
            const int healed = p.heal(4);
            if (healed > 0) bus_.publish(HealedEvent{true, MonsterInstanceId::invalid(), healed, p.uid});
            bus_.publish(RelicTriggeredEvent{"adventurer_pocket_watch", p.uid});
        }
    }
    if (!p.wandererEnergyUsedThisTurn && p.reactionsTriggeredThisTurn >= 3 && p.hasRelic("wanderer_troupe_tome")) {
        p.wandererEnergyUsedThisTurn = true;
        actions_.emplaceBottom<GainEnergyAction>(1, p.uid);
        bus_.publish(RelicTriggeredEvent{"wanderer_troupe_tome", p.uid});
    }
    if (!p.primPrismUsedThisTurn && countBits32(p.distinctReactionsMaskThisTurn) >= 3 && p.hasRelic("primordial_prism")) {
        p.primPrismUsedThisTurn = true;
        actions_.emplaceBottom<DamageAllEnemiesAction>(12, false, true, DamageType::Thorns, p.uid);
        actions_.emplaceBottom<DrawCardsAction>(2, p.uid);
        bus_.publish(RelicTriggeredEvent{"primordial_prism", p.uid});
    }
}

void CombatEngine::triggerMonsterElectroChargedTick(MonsterInstanceId target, PlayerId actorId) {
    Player* p = findPlayer(actorId);
    Monster* m = findMonster(target);
    if (!p || !m || !m->isAlive()) return;
    if (!m->powers().has(PowerId::ElemHydro) || !m->powers().has(PowerId::ElemElectro)) return;

    const int em = std::max(0, p->powers().get(PowerId::ElementalMastery));
    const float prim = p->powers().has(PowerId::LuminePrimordialPower) ? 1.5f : 1.0f;
    const int ecDmg = std::max(1, static_cast<int>(std::round(static_cast<float>(5 + em) * prim)));

    std::vector<MonsterInstanceId> chainTargets;
    for (const auto& tm : monsters_) {
        if (tm.isAlive() && (tm.uid == target || tm.powers().has(PowerId::ElemHydro) || tm.powers().has(PowerId::ElemElectro))) {
            chainTargets.push_back(tm.uid);
        }
    }
    for (MonsterInstanceId uid : chainTargets) {
        Monster* tm = findMonster(uid);
        if (!tm || !tm->isAlive()) continue;
        const HitResolution hit = DamageCalculator::resolveIncomingHit(*tm, ecDmg, DamageType::Thorns, false, false);
        recordPlayerDamageDealt(hit.hpLost);
        bus_.publish(DamageDealtEvent{false, tm->uid, MonsterInstanceId::invalid(), hit.hpLost, hit.blocked, DamageType::Thorns, !tm->isAlive(), p->uid});
        if (hit.hpLost > 0) onMonsterTookUnblockedDamage(*tm, hit.hpLost, DamageType::Thorns, p->uid);
        if (!tm->isAlive() && !tm->splitTriggered) onMonsterDied(*tm);
    }
    m = findMonster(target);
    if (m && m->isAlive()) {
        const int h = m->powers().get(PowerId::ElemHydro);
        const int e = m->powers().get(PowerId::ElemElectro);
        if (h > 0) {
            m->powers().apply(PowerId::ElemHydro, -1, false);
            bus_.publish(PowerChangedEvent{false, m->uid, PowerId::ElemHydro, m->powers().get(PowerId::ElemHydro), -1, p->uid});
        }
        if (e > 0) {
            m->powers().apply(PowerId::ElemElectro, -1, false);
            bus_.publish(PowerChangedEvent{false, m->uid, PowerId::ElemElectro, m->powers().get(PowerId::ElemElectro), -1, p->uid});
        }
        onElementalReaction(*p, *m, ElementalReactionType::ElectroCharged, ElementType::Electro, ElementType::Hydro, ecDmg);
    }
    checkEndOfCombatConditions();
}

void CombatEngine::executeElementalAttack(MonsterInstanceId target,
                                          int baseDamage,
                                          ElementType elem,
                                          int gauge,
                                          bool heavyHit,
                                          PlayerId actorId,
                                          int extraFlat,
                                          bool ignoreBlock,
                                          int shatterMult,
                                          bool* outReacted) {
    if (outReacted) *outReacted = false;
    if (isCombatOver()) return;
    Player* p = findPlayer(actorId);
    Monster* m = findMonster(target);
    if (!p || !m || !m->isAlive()) return;

    int elemFlat = 0;
    float elemMult = 1.0f;
    DamageCalculator::computeElementalDamageBonus(elem, *p, m, elemFlat, elemMult);

    DamageCalcContext ctx;
    ctx.attacker = p;
    ctx.defender = m;
    ctx.playerAttacker = p;
    ctx.flatCardBonus = extraFlat;
    ctx.elementalFlatBonus = elemFlat;
    ctx.elementalAmpMult = elemMult;
    const auto* akabeko = p->findRelic("akabeko");
    if (akabeko && !akabeko->usedThisCombat && p->attacksPlayedThisCombat == 0) ctx.flatCardBonus += 8;
    const auto* pen = p->findRelic("pen_nib");
    if (pen && pen->counter == 9) ctx.penNibActive = true;
    ctx.defenderHasPaperPhrog = p->hasRelic("paper_phrog");
    if (m->powers().has(PowerId::Flanking) && m->flankingSource != p->uid) ctx.attackerFlankingBonus = true;
    const int dmg = static_cast<int>(DamageCalculator::attackPipeline().evaluate(static_cast<float>(baseDamage), ctx));

    m->attacksReceivedByPlayerThisTurn[p->uid.value()] += 1;
    if (p->powers().has(PowerId::Vigor)) {
        p->powers().remove(PowerId::Vigor);
        bus_.publish(PowerChangedEvent{true, MonsterInstanceId::invalid(), PowerId::Vigor, 0, -1, p->uid});
    }

    const int savedBlock = ignoreBlock ? m->block() : 0;
    if (ignoreBlock) m->clearBlock();
    const HitResolution hit = DamageCalculator::resolveIncomingHit(*m, dmg, DamageType::Normal, false, false);
    if (ignoreBlock && m->isAlive()) m->setBlock(savedBlock);

    recordPlayerDamageDealt(hit.hpLost);
    bus_.publish(DamageDealtEvent{false, m->uid, MonsterInstanceId::invalid(), hit.hpLost, hit.blocked, DamageType::Normal, !m->isAlive(), p->uid});
    if (hit.hpLost > 0) onMonsterTookUnblockedDamage(*m, hit.hpLost, DamageType::Normal, p->uid);

    m = findMonster(target);
    if (m && m->isAlive()) {
        if (elem != ElementType::None || heavyHit) {
            applyElementToMonster(target, elem, gauge, actorId, heavyHit, false, 0, shatterMult, outReacted);
        }
        m = findMonster(target);
        if (m && m->isAlive() && m->powers().has(PowerId::Thorns)) {
            const int thorns = m->powers().get(PowerId::Thorns);
            actions_.emplaceTop<DamageAction>(MonsterInstanceId::invalid(), thorns, DamageType::Thorns, true, true, m->uid, p->uid);
        }
    } else if (m && !m->isAlive() && !m->splitTriggered) {
        onMonsterDied(*m);
    }
    checkEndOfCombatConditions();
}

void CombatEngine::applyElementToMonster(MonsterInstanceId target,
                                         ElementType elem,
                                         int gauge,
                                         PlayerId actorId,
                                         bool heavyHit,
                                         bool fromSwirl,
                                         int swirlDepth,
                                         int shatterMult,
                                         bool* outReacted) {
    if (outReacted) *outReacted = false;
    if (isCombatOver()) return;
    Player* p = findPlayer(actorId);
    Monster* m = findMonster(target);
    if (!p || !m || !m->isAlive()) return;

    const int em = std::max(0, p->powers().get(PowerId::ElementalMastery));
    const float prim = p->powers().has(PowerId::LuminePrimordialPower) ? 1.5f : 1.0f;
    auto scaleRx = [prim](int base) { return std::max(1, static_cast<int>(std::round(static_cast<float>(base) * prim))); };
    bool anyReacted = false;
    bool consumedTrigger = false;

    auto consumeAura = [&](PowerId aura, int cost) {
        Monster* cm = findMonster(target);
        if (!cm || cost <= 0) return;
        const int prev = cm->powers().get(aura);
        if (prev <= 0) return;
        const int next = std::max(0, prev - cost);
        cm->powers().set(aura, next);
        bus_.publish(PowerChangedEvent{false, cm->uid, aura, next, next - prev, p->uid});
    };
    auto dealAoeThorns = [&](int dmg) {
        std::vector<MonsterInstanceId> tgts;
        for (const auto& tm : monsters_) if (tm.isAlive()) tgts.push_back(tm.uid);
        for (MonsterInstanceId uid : tgts) {
            Monster* tm = findMonster(uid);
            if (!tm || !tm->isAlive()) continue;
            const HitResolution hit = DamageCalculator::resolveIncomingHit(*tm, dmg, DamageType::Thorns, false, false);
            recordPlayerDamageDealt(hit.hpLost);
            bus_.publish(DamageDealtEvent{false, tm->uid, MonsterInstanceId::invalid(), hit.hpLost, hit.blocked, DamageType::Thorns, !tm->isAlive(), p->uid});
            if (hit.hpLost > 0) onMonsterTookUnblockedDamage(*tm, hit.hpLost, DamageType::Thorns, p->uid);
            if (!tm->isAlive() && !tm->splitTriggered) onMonsterDied(*tm);
        }
    };
    auto tryApplyDebuff = [&](PowerId pid, int amt, bool justApp = false) -> bool {
        Monster* cm = findMonster(target);
        if (!cm || !cm->isAlive() || amt <= 0) return false;
        const int applied = cm->powers().apply(pid, amt, justApp);
        if (applied != 0) {
            bus_.publish(PowerChangedEvent{false, cm->uid, pid, cm->powers().get(pid), applied, p->uid});
            if (p->powers().has(PowerId::SadisticNature) && isDebuffPower(pid)) {
                const int sd = p->powers().get(PowerId::SadisticNature);
                actions_.emplaceTop<DamageAction>(cm->uid, sd, DamageType::Thorns, true, false, MonsterInstanceId::invalid(), p->uid);
            }
            return true;
        }
        return false;
    };

    // 1. Shatter (Geo or Heavy Hit on Frozen target)
    if (m->powers().has(PowerId::ElemFrozen) && (elem == ElementType::Geo || heavyHit)) {
        consumeAura(PowerId::ElemFrozen, m->powers().get(PowerId::ElemFrozen));
        const int shDmg = scaleRx(12 + 2 * em) * std::max(1, shatterMult);
        const HitResolution hit = DamageCalculator::resolveIncomingHit(*m, shDmg, DamageType::Thorns, false, false);
        recordPlayerDamageDealt(hit.hpLost);
        bus_.publish(DamageDealtEvent{false, target, MonsterInstanceId::invalid(), hit.hpLost, hit.blocked, DamageType::Thorns, !m->isAlive(), p->uid});
        if (hit.hpLost > 0) onMonsterTookUnblockedDamage(*m, hit.hpLost, DamageType::Thorns, p->uid);
        m = findMonster(target);
        if (m && !m->isAlive() && !m->splitTriggered) onMonsterDied(*m);
        if (Monster* ref = findMonster(target)) {
            onElementalReaction(*p, *ref, ElementalReactionType::Shatter, elem, ElementType::Cryo, shDmg);
        }
        anyReacted = true;
        if (elem == ElementType::None) {
            if (outReacted) *outReacted = anyReacted;
            checkEndOfCombatConditions();
            return;
        }
    }

    m = findMonster(target);
    if (!m || !m->isAlive() || elem == ElementType::None || gauge <= 0) {
        if (outReacted) *outReacted = anyReacted;
        checkEndOfCombatConditions();
        return;
    }

    // 2. Hyperbloom / Burgeon consume existing Dendro Cores when triggered by Electro / Pyro
    if (!fromSwirl && p->dendroCores > 0 && (elem == ElementType::Electro || elem == ElementType::Pyro)) {
        detonateDendroCores(2, elem, target, actorId);
        anyReacted = true;
        m = findMonster(target);
        if (!m || !m->isAlive()) {
            if (outReacted) *outReacted = anyReacted;
            return;
        }
    }

    // 3. Anemo -> Swirl (Priority: Pyro > Hydro > Electro > Cryo). NEVER lingers as an aura (Rule 1.B).
    if (elem == ElementType::Anemo) {
        ElementType swirlElem = ElementType::None;
        PowerId swirlAura = PowerId::Count;
        if (m->powers().has(PowerId::ElemPyro))         { swirlElem = ElementType::Pyro;    swirlAura = PowerId::ElemPyro; }
        else if (m->powers().has(PowerId::ElemHydro))   { swirlElem = ElementType::Hydro;   swirlAura = PowerId::ElemHydro; }
        else if (m->powers().has(PowerId::ElemElectro)) { swirlElem = ElementType::Electro; swirlAura = PowerId::ElemElectro; }
        else if (m->powers().has(PowerId::ElemCryo))    { swirlElem = ElementType::Cryo;    swirlAura = PowerId::ElemCryo; }
        if (swirlElem != ElementType::None) {
            consumeAura(swirlAura, gauge);
            int times = 1;
            if (p->powers().has(PowerId::LumineDoubleSwirl)) {
                p->powers().remove(PowerId::LumineDoubleSwirl);
                bus_.publish(PowerChangedEvent{true, MonsterInstanceId::invalid(), PowerId::LumineDoubleSwirl, 0, -1, p->uid});
                times = 2;
            }
            const int swDmg = scaleRx(5 + em);
            for (int t = 0; t < times; ++t) {
                dealAoeThorns(swDmg);
                if (swirlDepth == 0) {
                    std::vector<MonsterInstanceId> others;
                    for (const auto& om : monsters_) {
                        if (om.isAlive() && om.uid != target) others.push_back(om.uid);
                    }
                    for (MonsterInstanceId ouid : others) {
                        applyElementToMonster(ouid, swirlElem, 1, actorId, false, true, 1, 1, nullptr);
                    }
                }
                if (Monster* rm = findMonster(target)) {
                    onElementalReaction(*p, *rm, ElementalReactionType::Swirl, ElementType::Anemo, swirlElem, swDmg);
                }
            }
            anyReacted = true;
        }
        if (outReacted) *outReacted = anyReacted;
        checkEndOfCombatConditions();
        return;
    }

    // 4. Geo -> Crystallize. NEVER lingers as an aura (Rule 1.B).
    if (elem == ElementType::Geo) {
        ElementType crystElem = ElementType::None;
        PowerId crystAura = PowerId::Count;
        if (m->powers().has(PowerId::ElemPyro))         { crystElem = ElementType::Pyro;    crystAura = PowerId::ElemPyro; }
        else if (m->powers().has(PowerId::ElemHydro))   { crystElem = ElementType::Hydro;   crystAura = PowerId::ElemHydro; }
        else if (m->powers().has(PowerId::ElemElectro)) { crystElem = ElementType::Electro; crystAura = PowerId::ElemElectro; }
        else if (m->powers().has(PowerId::ElemCryo))    { crystElem = ElementType::Cryo;    crystAura = PowerId::ElemCryo; }
        if (crystElem != ElementType::None) {
            consumeAura(crystAura, gauge);
            int blkAmt = scaleRx(6 + em);
            if (p->hasRelic("serenitea_charm")) {
                blkAmt += 3;
                bus_.publish(RelicTriggeredEvent{"serenitea_charm", p->uid});
            }
            if (p->powers().has(PowerId::LumineGeoFortify)) {
                const int gf = p->powers().get(PowerId::LumineGeoFortify);
                blkAmt += gf;
                actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::NextTurnBlock, gf, false, p->uid);
            }
            if (p->powers().has(PowerId::LumineRockRetain)) {
                actions_.emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::PlatedArmor, 2, false, p->uid);
            }
            actions_.emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), blkAmt, p->uid);
            onElementalReaction(*p, *m, ElementalReactionType::Crystallize, ElementType::Geo, crystElem, blkAmt);
            anyReacted = true;
        }
        if (outReacted) *outReacted = anyReacted;
        checkEndOfCombatConditions();
        return;
    }

    // 5. Base 5-Element Reactions (Pyro / Hydro / Cryo / Electro / Dendro)
    const bool hasPyro    = m->powers().has(PowerId::ElemPyro);
    const bool hasHydro   = m->powers().has(PowerId::ElemHydro);
    const bool hasCryo    = m->powers().has(PowerId::ElemCryo);
    const bool hasElectro = m->powers().has(PowerId::ElemElectro);
    const bool hasDendro  = m->powers().has(PowerId::ElemDendro);
    const bool hasQuicken = m->powers().has(PowerId::ElemQuicken);

    // Pyro triggers
    if (elem == ElementType::Pyro) {
        if (hasHydro) {
            const int cur = m->powers().get(PowerId::ElemHydro);
            consumeAura(PowerId::ElemHydro, (cur >= 2 && gauge == 1) ? 1 : gauge);
            onElementalReaction(*p, *m, ElementalReactionType::Vaporize, ElementType::Pyro, ElementType::Hydro, 0);
            anyReacted = true; consumedTrigger = true;
        }
        if (hasCryo) {
            consumeAura(PowerId::ElemCryo, gauge * 2);
            onElementalReaction(*p, *m, ElementalReactionType::Melt, ElementType::Pyro, ElementType::Cryo, 0);
            anyReacted = true; consumedTrigger = true;
        }
        if (hasElectro) {
            consumeAura(PowerId::ElemElectro, gauge);
            if (m->block() > 0) m->setBlock(std::max(0, m->block() - 6));
            const int ovDmg = scaleRx(8 + 2 * em);
            dealAoeThorns(ovDmg);
            if (Monster* rm = findMonster(target)) onElementalReaction(*p, *rm, ElementalReactionType::Overloaded, ElementType::Pyro, ElementType::Electro, ovDmg);
            anyReacted = true; consumedTrigger = true;
        }
        if (hasDendro || hasQuicken) {
            if (hasDendro) consumeAura(PowerId::ElemDendro, gauge);
            if (hasQuicken) consumeAura(PowerId::ElemQuicken, gauge);
            const int burnStacks = scaleRx(4 + em);
            tryApplyDebuff(PowerId::ElemBurning, burnStacks, false);
            if (Monster* rm = findMonster(target); rm && rm->isAlive() && !rm->powers().has(PowerId::ElemPyro)) {
                tryApplyDebuff(PowerId::ElemPyro, 1, false);
            }
            if (Monster* rm = findMonster(target)) onElementalReaction(*p, *rm, ElementalReactionType::Burning, ElementType::Pyro, ElementType::Dendro, burnStacks);
            anyReacted = true; consumedTrigger = true;
        }
    }
    // Hydro triggers
    else if (elem == ElementType::Hydro) {
        if (hasPyro) {
            consumeAura(PowerId::ElemPyro, gauge * 2);
            onElementalReaction(*p, *m, ElementalReactionType::Vaporize, ElementType::Hydro, ElementType::Pyro, 0);
            anyReacted = true; consumedTrigger = true;
        }
        if (hasCryo) {
            consumeAura(PowerId::ElemCryo, gauge);
            if (!m->powers().has(PowerId::ElemFreezeImmune)) {
                if (tryApplyDebuff(PowerId::ElemFrozen, 1, false)) {
                    m->powers().set(PowerId::ElemFreezeImmune, 2); // ignores Artifact
                    bus_.publish(PowerChangedEvent{false, m->uid, PowerId::ElemFreezeImmune, 2, 2, p->uid});
                }
                if (Monster* rm = findMonster(target)) onElementalReaction(*p, *rm, ElementalReactionType::Frozen, ElementType::Hydro, ElementType::Cryo, 1);
            }
            anyReacted = true; consumedTrigger = true;
        }
        if (hasDendro || hasQuicken) {
            if (hasDendro) consumeAura(PowerId::ElemDendro, gauge);
            if (hasQuicken) consumeAura(PowerId::ElemQuicken, gauge);
            gainDendroCore(1, actorId);
            if (Monster* rm = findMonster(target)) onElementalReaction(*p, *rm, ElementalReactionType::Bloom, ElementType::Hydro, ElementType::Dendro, 1);
            anyReacted = true; consumedTrigger = true;
        }
        if (hasElectro) {
            // Electro-Charged allows coexistence!
            consumeAura(PowerId::ElemElectro, 1);
            if (gauge > 0) tryApplyDebuff(PowerId::ElemHydro, gauge, false);
            const int ecDmg = scaleRx(5 + em);
            std::vector<MonsterInstanceId> chainTargets;
            for (const auto& tm : monsters_) {
                if (tm.isAlive() && (tm.uid == target || tm.powers().has(PowerId::ElemHydro) || tm.powers().has(PowerId::ElemElectro))) {
                    chainTargets.push_back(tm.uid);
                }
            }
            for (MonsterInstanceId uid : chainTargets) {
                Monster* tm = findMonster(uid);
                if (!tm || !tm->isAlive()) continue;
                const HitResolution hit = DamageCalculator::resolveIncomingHit(*tm, ecDmg, DamageType::Thorns, false, false);
                recordPlayerDamageDealt(hit.hpLost);
                bus_.publish(DamageDealtEvent{false, tm->uid, MonsterInstanceId::invalid(), hit.hpLost, hit.blocked, DamageType::Thorns, !tm->isAlive(), p->uid});
                if (hit.hpLost > 0) onMonsterTookUnblockedDamage(*tm, hit.hpLost, DamageType::Thorns, p->uid);
                if (!tm->isAlive() && !tm->splitTriggered) onMonsterDied(*tm);
            }
            if (Monster* rm = findMonster(target)) onElementalReaction(*p, *rm, ElementalReactionType::ElectroCharged, ElementType::Hydro, ElementType::Electro, ecDmg);
            anyReacted = true; consumedTrigger = true;
        }
    }
    // Cryo triggers
    else if (elem == ElementType::Cryo) {
        if (hasPyro) {
            const int cur = m->powers().get(PowerId::ElemPyro);
            consumeAura(PowerId::ElemPyro, (cur >= 2 && gauge == 1) ? 1 : gauge);
            onElementalReaction(*p, *m, ElementalReactionType::Melt, ElementType::Cryo, ElementType::Pyro, 0);
            anyReacted = true; consumedTrigger = true;
        }
        if (hasHydro) {
            consumeAura(PowerId::ElemHydro, gauge);
            if (!m->powers().has(PowerId::ElemFreezeImmune)) {
                if (tryApplyDebuff(PowerId::ElemFrozen, 1, false)) {
                    m->powers().set(PowerId::ElemFreezeImmune, 2); // ignores Artifact
                    bus_.publish(PowerChangedEvent{false, m->uid, PowerId::ElemFreezeImmune, 2, 2, p->uid});
                }
                if (Monster* rm = findMonster(target)) onElementalReaction(*p, *rm, ElementalReactionType::Frozen, ElementType::Cryo, ElementType::Hydro, 1);
            }
            anyReacted = true; consumedTrigger = true;
        }
        if (hasElectro) {
            consumeAura(PowerId::ElemElectro, gauge);
            const int scDmg = scaleRx(4 + em);
            dealAoeThorns(scDmg);
            if (Monster* rm = findMonster(target); rm && rm->isAlive()) {
                actions_.emplaceBottom<ApplyPowerAction>(false, rm->uid, PowerId::Vulnerable, 2, false, p->uid);
                onElementalReaction(*p, *rm, ElementalReactionType::Superconduct, ElementType::Cryo, ElementType::Electro, scDmg);
            }
            anyReacted = true; consumedTrigger = true;
        }
    }
    // Electro triggers
    else if (elem == ElementType::Electro) {
        if (hasQuicken) {
            // Aggravate does NOT consume Quicken
            onElementalReaction(*p, *m, ElementalReactionType::Aggravate, ElementType::Electro, ElementType::Dendro, scaleRx(5 + em));
            anyReacted = true;
        } else if (hasDendro) {
            consumeAura(PowerId::ElemDendro, gauge);
            tryApplyDebuff(PowerId::ElemQuicken, 2, true);
            if (Monster* rm = findMonster(target)) onElementalReaction(*p, *rm, ElementalReactionType::Quicken, ElementType::Electro, ElementType::Dendro, 2);
            anyReacted = true; consumedTrigger = true;
        }
        if (hasPyro) {
            consumeAura(PowerId::ElemPyro, gauge);
            if (m->block() > 0) m->setBlock(std::max(0, m->block() - 6));
            const int ovDmg = scaleRx(8 + 2 * em);
            dealAoeThorns(ovDmg);
            if (Monster* rm = findMonster(target)) onElementalReaction(*p, *rm, ElementalReactionType::Overloaded, ElementType::Electro, ElementType::Pyro, ovDmg);
            anyReacted = true; consumedTrigger = true;
        }
        if (hasCryo) {
            consumeAura(PowerId::ElemCryo, gauge);
            const int scDmg = scaleRx(4 + em);
            dealAoeThorns(scDmg);
            if (Monster* rm = findMonster(target); rm && rm->isAlive()) {
                actions_.emplaceBottom<ApplyPowerAction>(false, rm->uid, PowerId::Vulnerable, 2, false, p->uid);
                onElementalReaction(*p, *rm, ElementalReactionType::Superconduct, ElementType::Electro, ElementType::Cryo, scDmg);
            }
            anyReacted = true; consumedTrigger = true;
        }
        if (hasHydro) {
            consumeAura(PowerId::ElemHydro, 1);
            if (gauge > 0) tryApplyDebuff(PowerId::ElemElectro, gauge, false);
            const int ecDmg = scaleRx(5 + em);
            std::vector<MonsterInstanceId> chainTargets;
            for (const auto& tm : monsters_) {
                if (tm.isAlive() && (tm.uid == target || tm.powers().has(PowerId::ElemHydro) || tm.powers().has(PowerId::ElemElectro))) {
                    chainTargets.push_back(tm.uid);
                }
            }
            for (MonsterInstanceId uid : chainTargets) {
                Monster* tm = findMonster(uid);
                if (!tm || !tm->isAlive()) continue;
                const HitResolution hit = DamageCalculator::resolveIncomingHit(*tm, ecDmg, DamageType::Thorns, false, false);
                recordPlayerDamageDealt(hit.hpLost);
                bus_.publish(DamageDealtEvent{false, tm->uid, MonsterInstanceId::invalid(), hit.hpLost, hit.blocked, DamageType::Thorns, !tm->isAlive(), p->uid});
                if (hit.hpLost > 0) onMonsterTookUnblockedDamage(*tm, hit.hpLost, DamageType::Thorns, p->uid);
                if (!tm->isAlive() && !tm->splitTriggered) onMonsterDied(*tm);
            }
            if (Monster* rm = findMonster(target)) onElementalReaction(*p, *rm, ElementalReactionType::ElectroCharged, ElementType::Electro, ElementType::Hydro, ecDmg);
            anyReacted = true; consumedTrigger = true;
        }
    }
    // Dendro triggers
    else if (elem == ElementType::Dendro) {
        if (hasQuicken) {
            // Spread does NOT consume Quicken
            onElementalReaction(*p, *m, ElementalReactionType::Spread, ElementType::Dendro, ElementType::Electro, scaleRx(7 + em));
            anyReacted = true;
        } else if (hasElectro) {
            consumeAura(PowerId::ElemElectro, gauge);
            tryApplyDebuff(PowerId::ElemQuicken, 2, true);
            if (Monster* rm = findMonster(target)) onElementalReaction(*p, *rm, ElementalReactionType::Quicken, ElementType::Dendro, ElementType::Electro, 2);
            anyReacted = true; consumedTrigger = true;
        }
        if (hasPyro) {
            consumeAura(PowerId::ElemPyro, gauge);
            const int burnStacks = scaleRx(4 + em);
            tryApplyDebuff(PowerId::ElemBurning, burnStacks, false);
            if (Monster* rm = findMonster(target); rm && rm->isAlive() && !rm->powers().has(PowerId::ElemPyro)) {
                tryApplyDebuff(PowerId::ElemPyro, 1, false);
            }
            if (Monster* rm = findMonster(target)) onElementalReaction(*p, *rm, ElementalReactionType::Burning, ElementType::Dendro, ElementType::Pyro, burnStacks);
            anyReacted = true; consumedTrigger = true;
        }
        if (hasHydro) {
            consumeAura(PowerId::ElemHydro, gauge);
            gainDendroCore(1, actorId);
            if (Monster* rm = findMonster(target)) onElementalReaction(*p, *rm, ElementalReactionType::Bloom, ElementType::Dendro, ElementType::Hydro, 1);
            anyReacted = true; consumedTrigger = true;
        }
    }

    // 6. Apply base aura if not consumed by reaction (only 5 base elements; Anemo/Geo already returned!)
    if (!consumedTrigger && isLingeringElement(elem)) {
        const PowerId auraId = elemToPowerId(elem);
        if (auraId != PowerId::Count) {
            tryApplyDebuff(auraId, gauge, false);
        }
    }

    if (outReacted) *outReacted = anyReacted;
    checkEndOfCombatConditions();
}

void CombatEngine::checkEndOfCombatConditions() {
    if (isCombatOver()) return;
    bool anyPlayerAlive = false;
    for (const auto& s : slots_) {
        if (s.player && s.player->isAlive()) {
            anyPlayerAlive = true;
            break;
        }
    }
    if (!anyPlayerAlive) {
        fsm_.transitionTo(CombatPhase::Defeat);
        return;
    }
    bool anyMonsterAlive = false;
    for (const auto& m : monsters_) {
        if (m.isAlive()) {
            anyMonsterAlive = true;
            break;
        }
    }
    if (!anyMonsterAlive) {
        fsm_.transitionTo(CombatPhase::Victory);
    }
}

void CombatEngine::publishPileCounts(const PlayerCombatSlot& slot) {
    bus_.publish(PilesChangedEvent{slot.drawPile.size(), slot.discardPile.size(), slot.exhaustPile.size(), slot.player->uid});
}

} // namespace spire
