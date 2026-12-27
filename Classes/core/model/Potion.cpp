#include "core/model/Potion.h"
#include "core/model/CombatActions.h"
#include "core/model/CombatEngine.h"
#include "core/model/ContentDatabase.h"
#include "core/model/DeveloperApi.h"
#include "core/model/RunState.h"
#include <algorithm>

namespace spire {

namespace {

PlayerId resolveAllyTarget(CombatEngine& engine, PlayerId actorId, PlayerId targetAlly) {
    if (targetAlly.isValid() && engine.findPlayer(targetAlly)) return targetAlly;
    return actorId.isValid() ? actorId : engine.player().uid;
}

class FirePotion final : public IPotionEffect {
public:
    bool executeInCombat(CombatEngine& engine, MonsterInstanceId target, int value, PlayerId actorId, PlayerId) const override {
        if (!engine.findMonster(target)) return false;
        engine.actions().emplaceBottom<DamageAction>(target, value, DamageType::Thorns, true, false, MonsterInstanceId::invalid(), actorId);
        return true;
    }
};

class BlockPotion final : public IPotionEffect {
public:
    bool supportsAllyThrow() const noexcept override { return true; }
    bool executeInCombat(CombatEngine& engine, MonsterInstanceId, int value, PlayerId actorId, PlayerId targetAlly) const override {
        const PlayerId dest = resolveAllyTarget(engine, actorId, targetAlly);
        engine.actions().emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), value, dest);
        return true;
    }
};

class StrengthPotion final : public IPotionEffect {
public:
    bool supportsAllyThrow() const noexcept override { return true; }
    bool executeInCombat(CombatEngine& engine, MonsterInstanceId, int value, PlayerId actorId, PlayerId targetAlly) const override {
        const PlayerId dest = resolveAllyTarget(engine, actorId, targetAlly);
        engine.actions().emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Strength, value, false, dest);
        return true;
    }
};

class DexterityPotion final : public IPotionEffect {
public:
    bool supportsAllyThrow() const noexcept override { return true; }
    bool executeInCombat(CombatEngine& engine, MonsterInstanceId, int value, PlayerId actorId, PlayerId targetAlly) const override {
        const PlayerId dest = resolveAllyTarget(engine, actorId, targetAlly);
        engine.actions().emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Dexterity, value, false, dest);
        return true;
    }
};

class WeakPotion final : public IPotionEffect {
public:
    bool executeInCombat(CombatEngine& engine, MonsterInstanceId target, int value, PlayerId actorId, PlayerId) const override {
        if (!engine.findMonster(target)) return false;
        engine.actions().emplaceBottom<ApplyPowerAction>(false, target, PowerId::Weak, value, false, actorId);
        return true;
    }
};

class FearPotion final : public IPotionEffect {
public:
    bool executeInCombat(CombatEngine& engine, MonsterInstanceId target, int value, PlayerId actorId, PlayerId) const override {
        if (!engine.findMonster(target)) return false;
        engine.actions().emplaceBottom<ApplyPowerAction>(false, target, PowerId::Vulnerable, value, false, actorId);
        return true;
    }
};

class EnergyPotion final : public IPotionEffect {
public:
    bool supportsAllyThrow() const noexcept override { return true; }
    bool executeInCombat(CombatEngine& engine, MonsterInstanceId, int value, PlayerId actorId, PlayerId targetAlly) const override {
        const PlayerId dest = resolveAllyTarget(engine, actorId, targetAlly);
        engine.actions().emplaceBottom<GainEnergyAction>(value, dest);
        return true;
    }
};

class SwiftPotion final : public IPotionEffect {
public:
    bool supportsAllyThrow() const noexcept override { return true; }
    bool executeInCombat(CombatEngine& engine, MonsterInstanceId, int value, PlayerId actorId, PlayerId targetAlly) const override {
        const PlayerId dest = resolveAllyTarget(engine, actorId, targetAlly);
        engine.actions().emplaceBottom<DrawCardsAction>(value, dest);
        return true;
    }
};

class BloodPotion final : public IPotionEffect {
public:
    bool canUseOutsideCombat() const noexcept override { return true; }
    bool supportsAllyThrow() const noexcept override { return true; }
    bool executeInCombat(CombatEngine& engine, MonsterInstanceId, int value, PlayerId actorId, PlayerId targetAlly) const override {
        const PlayerId dest = resolveAllyTarget(engine, actorId, targetAlly);
        const Player* tp = engine.findPlayer(dest);
        const int maxHp = tp ? tp->maxHp() : engine.player().maxHp();
        const int amount = std::max(1, (maxHp * value) / 100);
        engine.actions().emplaceBottom<HealAction>(true, MonsterInstanceId::invalid(), amount, dest);
        return true;
    }
};

class FairyPotion final : public IPotionEffect {
public:
    // Passive potion triggered automatically on fatal damage.
    bool executeInCombat(CombatEngine&, MonsterInstanceId, int, PlayerId, PlayerId) const override {
        return false;
    }
};

GenericRegistry<std::string, IPotionEffect> buildPotionRegistry() {
    GenericRegistry<std::string, IPotionEffect> reg;
    reg.registerType<FirePotion>("fire_potion");
    reg.registerType<BlockPotion>("block_potion");
    reg.registerType<StrengthPotion>("strength_potion");
    reg.registerType<DexterityPotion>("dexterity_potion");
    reg.registerType<WeakPotion>("weak_potion");
    reg.registerType<FearPotion>("fear_potion");
    reg.registerType<EnergyPotion>("energy_potion");
    reg.registerType<SwiftPotion>("swift_potion");
    reg.registerType<BloodPotion>("blood_potion");
    reg.registerType<FairyPotion>("fairy_potion");
    return reg;
}

} // namespace

const GenericRegistry<std::string, IPotionEffect>& PotionExecutor::registry() {
    static const GenericRegistry<std::string, IPotionEffect> reg = buildPotionRegistry();
    return reg;
}

bool PotionExecutor::canUseOutsideCombat(const std::string& potionId) {
    if (potionId == "fruit_juice" || potionId == "entropic_brew") return true;
    auto effect = registry().create(potionId);
    return effect && effect->canUseOutsideCombat();
}

bool PotionExecutor::supportsAllyThrow(const std::string& potionId) {
    auto effect = registry().create(potionId);
    return effect && effect->supportsAllyThrow();
}

bool PotionExecutor::useInCombat(CombatEngine& engine,
                                 const std::string& potionId,
                                 MonsterInstanceId target,
                                 PlayerId actorId,
                                 PlayerId targetAlly) {
    const auto* def = ContentDatabase::instance().findPotion(potionId);
    if (!def) return false;
    auto effect = registry().create(potionId);
    if (effect) {
        return effect->executeInCombat(engine, target, def->value, actorId, targetAlly);
    }
    // Data-driven STS2 potion dispatcher for all 64 official potions
    if (def->effects.empty()) return false;
    const PlayerId dest = resolveAllyTarget(engine, actorId, targetAlly);
    Player* destPlayer = engine.findPlayer(dest);
    bool any = false;
    for (const auto& ef : def->effects) {
        const int v = ef.value != 0 ? ef.value : def->value;
        if (ef.op == "damage" || ef.op == "deal_damage") {
            if (ef.param == "AllEnemies") {
                engine.actions().emplaceBottom<DamageAllEnemiesAction>(v, false, true, DamageType::Thorns, actorId);
                any = true;
            } else if (ef.param == "Everyone") {
                engine.actions().emplaceBottom<DamageAllEnemiesAction>(v, false, true, DamageType::Thorns, actorId);
                engine.actions().emplaceBottom<DamageAction>(MonsterInstanceId::invalid(), v, DamageType::Thorns, true, true, MonsterInstanceId::invalid(), dest);
                any = true;
            } else if (engine.findMonster(target)) {
                engine.actions().emplaceBottom<DamageAction>(target, v, DamageType::Thorns, true, false, MonsterInstanceId::invalid(), actorId);
                any = true;
            }
        } else if (ef.op == "damage_all") {
            engine.actions().emplaceBottom<DamageAllEnemiesAction>(v, false, true, DamageType::Thorns, actorId);
            any = true;
        } else if (ef.op == "block" || ef.op == "gain_block") {
            engine.actions().emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), v, dest);
            any = true;
        } else if (ef.op == "multiply_block") {
            const int cur = destPlayer ? destPlayer->block() : 0;
            const int extra = cur * std::max(1, v - 1);
            if (extra > 0) {
                engine.actions().emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), extra, dest);
            }
            any = true;
        } else if (ef.op == "draw") {
            engine.actions().emplaceBottom<DrawCardsAction>(v, dest);
            any = true;
        } else if (ef.op == "gain_energy") {
            engine.actions().emplaceBottom<GainEnergyAction>(v, dest);
            any = true;
        } else if (ef.op == "gain_stars") {
            engine.actions().emplaceBottom<GainStarsAction>(v, dest);
            any = true;
        } else if (ef.op == "forge") {
            engine.actions().emplaceBottom<ForgeAction>(v, dest);
            any = true;
        } else if (ef.op == "summon_osty" || ef.op == "summon") {
            engine.actions().emplaceBottom<SummonOstyAction>(v, dest);
            any = true;
        } else if (ef.op == "heal") {
            engine.actions().emplaceBottom<HealAction>(true, MonsterInstanceId::invalid(), v, dest);
            any = true;
        } else if (ef.op == "heal_pct" || ef.op == "heal_percent") {
            const int amt = std::max(1, ((destPlayer ? destPlayer->maxHp() : 70) * v) / 100);
            engine.actions().emplaceBottom<HealAction>(true, MonsterInstanceId::invalid(), amt, dest);
            any = true;
        } else if (ef.op == "gain_max_hp") {
            if (destPlayer) {
                destPlayer->increaseMaxHp(v);
                engine.bus().publish(HealedEvent{true, MonsterInstanceId::invalid(), v, dest});
            }
            any = true;
        } else if (ef.op == "channel_orb") {
            OrbType ot = OrbType::Lightning;
            parseOrbType(ef.param, ot);
            engine.actions().emplaceBottom<ChannelOrbAction>(ot, dest);
            any = true;
        } else if (ef.op == "channel_per_slot") {
            OrbType ot = OrbType::Dark;
            parseOrbType(ef.param, ot);
            const int slots = destPlayer ? std::max(1, destPlayer->maxOrbSlots) : 3;
            for (int i = 0; i < slots; ++i) {
                engine.actions().emplaceBottom<ChannelOrbAction>(ot, dest);
            }
            any = true;
        } else if (ef.op == "evoke_orb") {
            engine.actions().emplaceBottom<EvokeOrbAction>(std::max(1, v), dest);
            any = true;
        } else if (ef.op == "add_orb_slot" || ef.op == "gain_orb_slots") {
            engine.actions().emplaceBottom<AddOrbSlotAction>(std::max(1, v), dest);
            any = true;
        } else if (ef.op == "gain_arrow") {
            engine.actions().emplaceBottom<GainArrowAction>(std::max(1, v), dest);
            any = true;
        } else if (ef.op == "gain_power" || ef.op == "apply_power_self" || ef.op == "apply_self_power") {
            if (ef.param == "LoseStrength") {
                engine.actions().emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::LoseStrengthEot, v, false, dest);
            } else if (ef.param == "TemporaryStrengthLoss") {
                if (engine.findMonster(target)) {
                    engine.actions().emplaceBottom<TempStrengthDownAction>(target, v, actorId);
                }
            } else {
                PowerId pid{};
                if (DeveloperApi::parsePowerIdFlexible(ef.param, pid)) {
                    engine.actions().emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), pid, v, false, dest);
                } else if (!ef.param.empty()) {
                    engine.actions().emplaceBottom<ApplyCustomPowerAction>(true, MonsterInstanceId::invalid(), ef.param, v, false, dest);
                }
            }
            any = true;
        } else if (ef.op == "apply_power_target" || ef.op == "apply_power") {
            auto applyToOne = [&](MonsterInstanceId mid) {
                if (ef.param == "TemporaryStrengthLoss") {
                    engine.actions().emplaceBottom<TempStrengthDownAction>(mid, v, actorId);
                    return;
                }
                PowerId pid{};
                if (DeveloperApi::parsePowerIdFlexible(ef.param, pid)) {
                    if (pid == PowerId::Poison) {
                        engine.actions().emplaceBottom<ApplyPoisonAction>(mid, v, false, actorId);
                    } else {
                        engine.actions().emplaceBottom<ApplyPowerAction>(false, mid, pid, v, false, actorId);
                    }
                } else if (!ef.param.empty()) {
                    engine.actions().emplaceBottom<ApplyCustomPowerAction>(false, mid, ef.param, v, true, actorId);
                }
            };
            if (def->target == TargetType::AllEnemies) {
                for (const auto& m : engine.monsters()) {
                    if (m.isAlive()) applyToOne(m.uid);
                }
                any = true;
            } else if (engine.findMonster(target)) {
                applyToOne(target);
                any = true;
            }
        } else if (ef.op == "apply_power_all") {
            PowerId pid{};
            const bool isKnown = DeveloperApi::parsePowerIdFlexible(ef.param, pid);
            for (const auto& m : engine.monsters()) {
                if (!m.isAlive()) continue;
                if (isKnown) {
                    if (pid == PowerId::Poison) {
                        engine.actions().emplaceBottom<ApplyPoisonAction>(m.uid, v, false, actorId);
                    } else {
                        engine.actions().emplaceBottom<ApplyPowerAction>(false, m.uid, pid, v, false, actorId);
                    }
                } else if (!ef.param.empty()) {
                    engine.actions().emplaceBottom<ApplyCustomPowerAction>(false, m.uid, ef.param, v, true, actorId);
                }
            }
            any = true;
        } else if (ef.op == "upgrade_hand") {
            engine.actions().emplaceBottom<UpgradeHandAction>(true, dest);
            any = true;
        } else if (ef.op == "gain_gold") {
            engine.actions().emplaceBottom<GainGoldAction>(v, dest);
            any = true;
        } else if (ef.op == "discover_card") {
            if (ef.param == "Colorless") {
                engine.addRandomCardToHand(CardType::Attack, true, true, true, false, dest);
            } else if (ef.param == "Attack") {
                engine.addRandomCardToHand(CardType::Attack, false, false, true, false, dest);
            } else if (ef.param == "Skill") {
                engine.addRandomCardToHand(CardType::Skill, false, false, true, false, dest);
            } else if (ef.param == "Power") {
                engine.addRandomCardToHand(CardType::Power, false, false, true, false, dest);
            } else {
                engine.addRandomCardToHand(CardType::Attack, true, false, true, false, dest);
            }
            any = true;
        } else if (ef.op == "add_random_by_type") {
            engine.addRandomCardToHand(CardType::Attack, false, false, true, false, dest);
            engine.addRandomCardToHand(CardType::Skill, false, false, true, false, dest);
            engine.addRandomCardToHand(CardType::Power, false, false, true, false, dest);
            any = true;
        } else if (ef.op == "add_random_colorless") {
            const int cnt = std::max(1, v);
            const bool upg = (potionId == "cosmic_concoction");
            for (int i = 0; i < cnt; ++i) {
                engine.addRandomCardToHand(CardType::Attack, true, true, false, upg, dest);
            }
            any = true;
        } else if (ef.op == "fill_empty_potion_slots") {
            if (Player* actor = engine.findPlayer(actorId)) {
                std::vector<std::string> pool;
                for (const auto& pd : ContentDatabase::instance().allPotions()) {
                    if (pd.id != "entropic_brew" && pd.id != "fairy_potion") {
                        pool.push_back(pd.id);
                    }
                }
                // Account for the entropic_brew slot that usePotionAs erases right after useInCombat returns true
                const int afterErase = std::max(0, static_cast<int>(actor->potions.size()) - 1);
                const int toFill = std::max(0, actor->maxPotionSlots - afterErase);
                if (!pool.empty()) {
                    auto& prng = engine.rng().stream(RngChannel::Potion);
                    for (int i = 0; i < toFill; ++i) {
                        const int idx = prng.nextInt(0, static_cast<int>(pool.size()) - 1);
                        actor->potions.push_back(PotionInstance{pool[static_cast<std::size_t>(idx)]});
                    }
                }
            }
            any = true;
        } else if (ef.op == "randomize_hand_cost") {
            engine.actions().emplaceBottom<RandomizeHandCostAction>(dest);
            any = true;
        } else if (ef.op == "play_top_draw_pile") {
            engine.playTopDrawPileCards(std::max(1, v), dest);
            any = true;
        } else if (ef.op == "discard_and_draw") {
            engine.discardAllAndDraw(dest);
            any = true;
        } else if (ef.op == "shuffle_all_to_draw") {
            engine.shuffleAllToDrawPile(dest);
            any = true;
        } else if (ef.op == "make_card_free_in_hand") {
            engine.makeRandomHandCardFree(dest);
            any = true;
        } else if (ef.op == "exhaust_hand") {
            if (ef.param == "all") {
                engine.exhaustEntireHand(dest);
            } else {
                engine.actions().emplaceBottom<RequestCardChoiceAction>(
                    CardChoicePurpose::ExhaustFromHand, 1, "选择要消耗的手牌", dest);
            }
            any = true;
        } else if (ef.op == "seek_from_draw") {
            engine.seekFromDrawToHand(std::max(1, v), dest);
            any = true;
        } else if (ef.op == "retrieve_from_discard") {
            engine.retrieveFromDiscardToHand(std::max(1, v), true, dest);
            any = true;
        } else if (ef.op == "add_temp_card" && !ef.param.empty()) {
            engine.actions().emplaceBottom<AddTempCardAction>(ef.param, PileDestination::Hand, false, std::max(1, v), dest);
            any = true;
        } else if (ef.op == "grant_keyword_to_matching") {
            if (PlayerCombatSlot* s = engine.slotFor(dest)) {
                bool changed = false;
                for (auto& c : s->hand) {
                    const auto* cd = c.def();
                    if (cd && cd->type == CardType::Attack) {
                        c.replayCount += std::max(1, v);
                        changed = true;
                    }
                }
                if (changed) engine.refreshHandDisplay(dest);
            }
            any = true;
        } else if (ef.op == "extra_turn_if_combat") {
            any = true;
        } else if (ef.op == "lumine_prism_swirl") {
            static const ElementType kBase[5] = {
                ElementType::Pyro, ElementType::Hydro, ElementType::Cryo, ElementType::Electro, ElementType::Dendro
            };
            for (const auto& m : engine.monsters()) {
                if (!m.isAlive()) continue;
                const int i1 = engine.rng().stream(RngChannel::Card).nextInt(0, 4);
                int i2 = engine.rng().stream(RngChannel::Card).nextInt(0, 3);
                if (i2 >= i1) ++i2;
                engine.actions().emplaceBottom<ApplyElementAction>(m.uid, kBase[i1], 2, dest);
                engine.actions().emplaceBottom<ApplyElementAction>(m.uid, kBase[i2], 2, dest);
                engine.actions().emplaceBottom<ApplyElementAction>(m.uid, ElementType::Anemo, 1, dest);
            }
            any = true;
        } else if (ef.op == "gain_dendro_cores") {
            engine.actions().emplaceBottom<GainDendroCoresAction>(std::max(1, v), dest);
            any = true;
        }
    }
    return any;
}

bool PotionExecutor::useOutsideCombat(RunState& run, int slotIndex, PlayerId targetAlly) {
    return useOutsideCombatForPlayer(run, run.localPlayerId(), slotIndex, targetAlly);
}

bool PotionExecutor::useOutsideCombatForPlayer(RunState& run, PlayerId actorId, int slotIndex, PlayerId targetAlly) {
    if (run.phase() == RunPhase::InCombat) return false;
    Player* actor = run.findPlayerById(actorId);
    if (!actor) return false;
    if (slotIndex < 0 || slotIndex >= static_cast<int>(actor->potions.size())) return false;
    const std::string pid = actor->potions[static_cast<std::size_t>(slotIndex)].defId;
    if (!canUseOutsideCombat(pid)) return false;

    const auto* def = ContentDatabase::instance().findPotion(pid);
    if (!def) return false;

    Player* dest = (targetAlly.isValid() && run.findPlayerById(targetAlly)) ? run.findPlayerById(targetAlly) : actor;
    actor->potions.erase(actor->potions.begin() + slotIndex);
    if (pid == "blood_potion") {
        const int amount = std::max(1, (dest->maxHp() * def->value) / 100);
        dest->heal(amount);
    } else if (pid == "fruit_juice") {
        dest->increaseMaxHp(def->value > 0 ? def->value : 5);
    } else if (pid == "entropic_brew") {
        std::vector<std::string> pool;
        for (const auto& pd : ContentDatabase::instance().allPotions()) {
            if (pd.id != "entropic_brew") {
                pool.push_back(pd.id);
            }
        }
        if (!pool.empty()) {
            auto& prng = run.rng().stream(RngChannel::Potion);
            while (static_cast<int>(actor->potions.size()) < actor->maxPotionSlots) {
                const int idx = prng.nextInt(0, static_cast<int>(pool.size()) - 1);
                actor->potions.push_back(PotionInstance{pool[static_cast<std::size_t>(idx)]});
            }
        }
    }
    run.bus().publish(PotionUsedEvent{slotIndex, pid, actor->uid});
    return true;
}

} // namespace spire
