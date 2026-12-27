#include "core/model/Relic.h"
#include "core/model/CombatActions.h"
#include "core/model/CombatEngine.h"
#include "core/model/ContentDatabase.h"
#include "core/model/DeveloperApi.h"
#include "core/model/RunState.h"

namespace spire {

void RelicHooks::onRelicObtainedForPlayer(Player& player, const std::string& relicId) {
    if (const auto* custom = RelicHookRegistry::findHooks(relicId); custom && custom->onObtain) {
        custom->onObtain(player);
        return;
    }
    if (const auto* def = ContentDatabase::instance().findRelic(relicId); def && !def->triggers.empty()) {
        DeveloperApi::executeDeclarativeRelicTriggers(*def, "onObtain", nullptr, player);
    }
    if (relicId == "strawberry") {
        player.increaseMaxHp(7);
    } else if (relicId == "chosen_cheese") {
        player.increaseMaxHp(10);
    } else if (relicId == "big_mushroom") {
        player.increaseMaxHp(20);
    } else if (relicId == "philosophers_stone") {
        player.maxEnergy += 1;
    } else if (relicId == "velvet_choker") {
        player.maxEnergy += 1;
    } else if (relicId == "tiny_house") {
        player.increaseMaxHp(5);
        player.gold += 50;
    }
}

void RelicHooks::onRelicObtainedForPlayerInRun(RunState& run, PlayerId pid, const std::string& relicId) {
    Player* player = run.findPlayerById(pid);
    if (!player) return;

    onRelicObtainedForPlayer(*player, relicId);

    // Guard recursive onObtain grants (e.g., calling_bell / large_capsule granting random relics)
    static thread_local int sRelicObtainDepth = 0;
    struct DepthGuard {
        int& d;
        explicit DepthGuard(int& ref) : d(ref) { ++d; }
        ~DepthGuard() { --d; }
    };

    if (relicId == "tiny_house") {
        run.upgradeRandomCardsForPlayer(pid, 1);
    } else if (relicId == "war_paint" || relicId == "whetstone") {
        const CardType wantType = (relicId == "war_paint") ? CardType::Skill : CardType::Attack;
        auto& deck = run.deckForPlayer(pid);
        std::vector<CardInstance*> candidates;
        for (auto& c : deck) {
            const auto* def = c.def();
            if (def && def->type == wantType && c.canUpgrade()) {
                candidates.push_back(&c);
            }
        }
        run.rng().stream(RngChannel::Card).shuffle(candidates);
        for (std::size_t i = 0; i < candidates.size() && i < 2; ++i) {
            candidates[i]->upgrade();
        }
    } else if (relicId == "cauldron") {
        const auto& pots = ContentDatabase::instance().allPotions();
        if (!pots.empty()) {
            auto& prng = run.rng().stream(RngChannel::Potion);
            for (int i = 0; i < 5; ++i) {
                const auto& pd = pots[static_cast<std::size_t>(prng.nextInt(0, static_cast<int>(pots.size()) - 1))];
                if (static_cast<int>(player->potions.size()) < player->maxPotionSlots) {
                    run.grantPotionForPlayer(pid, pd.id);
                }
            }
        }
    } else if (relicId == "calling_bell" && sRelicObtainDepth == 0) {
        DepthGuard guard(sRelicObtainDepth);
        const std::string curseId = ContentDatabase::instance().findCard("curse_of_the_bell") ? "curse_of_the_bell" : "injury";
        if (ContentDatabase::instance().findCard(curseId)) {
            run.addCardToPlayerDeck(pid, curseId, false);
        }
        run.grantRandomRelicForPlayer(pid, RelicTier::Common);
        run.grantRandomRelicForPlayer(pid, RelicTier::Uncommon);
        run.grantRandomRelicForPlayer(pid, RelicTier::Rare);
    } else if (relicId == "astrolabe") {
        auto& deck = run.deckForPlayer(pid);
        std::vector<CardInstanceId> uids;
        for (const auto& c : deck) {
            if (!c.isEternal()) uids.push_back(c.uid);
        }
        run.rng().stream(RngChannel::Card).shuffle(uids);
        for (std::size_t i = 0; i < uids.size() && i < 3; ++i) {
            if (run.transformCardInPlayerDeck(pid, uids[i])) {
                run.upgradeCardInPlayerDeck(pid, uids[i]);
            }
        }
    } else if (relicId == "pandoras_box") {
        auto& deck = run.deckForPlayer(pid);
        std::vector<CardInstanceId> basicUids;
        for (const auto& c : deck) {
            const auto* def = c.def();
            if (!def || c.isEternal()) continue;
            if (def->rarity == CardRarity::Basic &&
                (c.defId.rfind("strike", 0) == 0 || c.defId.rfind("defend", 0) == 0)) {
                basicUids.push_back(c.uid);
            }
        }
        for (CardInstanceId uid : basicUids) {
            run.transformCardInPlayerDeck(pid, uid);
        }
    } else if (relicId == "arcane_scroll") {
        auto pool = ContentDatabase::instance().cardsByRarity(CardRarity::Rare, player->characterClass, true, run.isMultiplayer());
        if (!pool.empty()) {
            const CardDef* picked = pool[static_cast<std::size_t>(
                run.rng().stream(RngChannel::Card).nextInt(0, static_cast<int>(pool.size()) - 1))];
            run.addCardToPlayerDeck(pid, picked->id, false);
        }
    } else if (relicId == "large_capsule" && sRelicObtainDepth == 0) {
        DepthGuard guard(sRelicObtainDepth);
        run.grantRandomRelicForPlayer(pid, RelicTier::Common);
        run.grantRandomRelicForPlayer(pid, RelicTier::Uncommon);
        const char* strikeId = "strike_r";
        const char* defendId = "defend_r";
        switch (player->characterClass) {
            case CharacterClass::Silent:      strikeId = "strike_g"; defendId = "defend_g"; break;
            case CharacterClass::Necrobinder: strikeId = "strike_n"; defendId = "defend_n"; break;
            case CharacterClass::Regent:      strikeId = "strike_reg"; defendId = "defend_reg"; break;
            case CharacterClass::Defect:      strikeId = "strike_b"; defendId = "defend_b"; break;
            case CharacterClass::Fool:        strikeId = "strike_f"; defendId = "defend_f"; break;
            case CharacterClass::Lumine:      strikeId = "strike_lumine"; defendId = "defend_lumine"; break;
            case CharacterClass::Ironclad:
            default:                          strikeId = "strike_r"; defendId = "defend_r"; break;
        }
        if (ContentDatabase::instance().findCard(strikeId)) run.addCardToPlayerDeck(pid, strikeId, false);
        if (ContentDatabase::instance().findCard(defendId)) run.addCardToPlayerDeck(pid, defendId, false);
    }
}

void RelicHooks::onRelicObtained(RunState& run, const std::string& relicId) {
    onRelicObtainedForPlayerInRun(run, run.player().uid, relicId);
}

void RelicHooks::onSingleRelicCombatStart(CombatEngine& engine, Player& player, RelicInstance& relic) {
    Player* p = &player;
    relic.usedThisCombat = false;
    if (const auto* custom = RelicHookRegistry::findHooks(relic.defId); custom && custom->onCombatStart) {
        custom->onCombatStart(engine, *p);
        return;
    }
    if (const auto* def = ContentDatabase::instance().findRelic(relic.defId); def && !def->triggers.empty()) {
        DeveloperApi::executeDeclarativeRelicTriggers(*def, "onCombatStart", &engine, *p);
    }
    if (relic.defId == "anchor") {
        engine.actions().emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), 10, p->uid);
        engine.bus().publish(RelicTriggeredEvent{"anchor", p->uid});
    } else if (relic.defId == "bag_of_marbles") {
        for (const auto& m : engine.monsters()) {
            if (m.isAlive()) {
                engine.actions().emplaceBottom<ApplyPowerAction>(false, m.uid, PowerId::Vulnerable, 1, false, p->uid);
            }
        }
        engine.bus().publish(RelicTriggeredEvent{"bag_of_marbles", p->uid});
    } else if (relic.defId == "vajra") {
        engine.actions().emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Strength, 1, false, p->uid);
        engine.bus().publish(RelicTriggeredEvent{"vajra", p->uid});
    } else if (relic.defId == "oddly_smooth_stone") {
        engine.actions().emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Dexterity, 1, false, p->uid);
        engine.bus().publish(RelicTriggeredEvent{"oddly_smooth_stone", p->uid});
    } else if (relic.defId == "lantern") {
        engine.actions().emplaceBottom<GainEnergyAction>(1, p->uid);
        engine.bus().publish(RelicTriggeredEvent{"lantern", p->uid});
    } else if (relic.defId == "ring_of_the_snake" || relic.defId == "bag_of_preparation") {
        engine.actions().emplaceBottom<DrawCardsAction>(2, p->uid);
        engine.bus().publish(RelicTriggeredEvent{relic.defId, p->uid});
    } else if (relic.defId == "blood_vial") {
        engine.actions().emplaceBottom<HealAction>(true, MonsterInstanceId::invalid(), 2, p->uid);
        engine.bus().publish(RelicTriggeredEvent{"blood_vial", p->uid});
    } else if (relic.defId == "bronze_scales") {
        engine.actions().emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Thorns, 3, false, p->uid);
        engine.bus().publish(RelicTriggeredEvent{"bronze_scales", p->uid});
    } else if (relic.defId == "crown_of_stars" || relic.defId == "divine_right") {
        engine.actions().emplaceBottom<GainStarsAction>(3, p->uid);
        engine.bus().publish(RelicTriggeredEvent{relic.defId, p->uid});
    } else if (relic.defId == "divine_destiny") {
        engine.actions().emplaceBottom<GainStarsAction>(7, p->uid);
        engine.bus().publish(RelicTriggeredEvent{relic.defId, p->uid});
    } else if (relic.defId == "phylactery_unbound") {
        engine.actions().emplaceBottom<SummonOstyAction>(5, p->uid);
        engine.bus().publish(RelicTriggeredEvent{relic.defId, p->uid});
    } else if (relic.defId == "cracked_core") {
        engine.actions().emplaceBottom<ChannelOrbAction>(OrbType::Lightning, p->uid);
        engine.bus().publish(RelicTriggeredEvent{relic.defId, p->uid});
    } else if (relic.defId == "infused_core") {
        for (int i = 0; i < 3; ++i) {
            engine.actions().emplaceBottom<ChannelOrbAction>(OrbType::Lightning, p->uid);
        }
        engine.bus().publish(RelicTriggeredEvent{relic.defId, p->uid});
    } else if (relic.defId == "song_bow") {
        engine.actions().emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Aim, 6, false, p->uid);
        engine.bus().publish(RelicTriggeredEvent{relic.defId, p->uid});
    } else if (relic.defId == "storyteller") {
        engine.actions().emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Aim, 12, false, p->uid);
        engine.bus().publish(RelicTriggeredEvent{relic.defId, p->uid});
    } else if (relic.defId == "statue_resonance") {
        engine.actions().emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::ElementalMastery, 2, false, p->uid);
        static const ElementType kRandElems[4] = {ElementType::Pyro, ElementType::Hydro, ElementType::Cryo, ElementType::Electro};
        for (const auto& m : engine.monsters()) {
            if (m.isAlive()) {
                const ElementType el = kRandElems[engine.rng().stream(RngChannel::CombatAI).nextInt(0, 3)];
                engine.actions().emplaceBottom<ApplyElementAction>(m.uid, el, 1, p->uid);
            }
        }
        engine.bus().publish(RelicTriggeredEvent{relic.defId, p->uid});
    } else if (relic.defId == "astral_seven_prism") {
        engine.actions().emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::ElementalMastery, 5, false, p->uid);
        static const ElementType kRandElems[4] = {ElementType::Pyro, ElementType::Hydro, ElementType::Cryo, ElementType::Electro};
        for (const auto& m : engine.monsters()) {
            if (m.isAlive()) {
                const ElementType el = kRandElems[engine.rng().stream(RngChannel::CombatAI).nextInt(0, 3)];
                engine.actions().emplaceBottom<ApplyElementAction>(m.uid, el, 2, p->uid);
            }
        }
        engine.bus().publish(RelicTriggeredEvent{relic.defId, p->uid});
    } else if (relic.defId == "wanderer_troupe_tome") {
        engine.actions().emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::ElementalMastery, 3, false, p->uid);
        engine.bus().publish(RelicTriggeredEvent{relic.defId, p->uid});
    } else if (relic.defId == "fencing_manual") {
        engine.actions().emplaceBottom<ForgeAction>(6, p->uid);
        engine.bus().publish(RelicTriggeredEvent{"fencing_manual", p->uid});
    } else if (relic.defId == "philosophers_stone") {
        for (const auto& m : engine.monsters()) {
            if (m.isAlive()) {
                engine.actions().emplaceBottom<ApplyPowerAction>(false, m.uid, PowerId::Strength, 1, false, p->uid);
            }
        }
        engine.bus().publish(RelicTriggeredEvent{"philosophers_stone", p->uid});
    } else if (relic.defId == "slavers_collar" && (engine.isElite() || engine.isBoss())) {
        engine.bus().publish(RelicTriggeredEvent{"slavers_collar", p->uid});
    } else if (relic.defId == "pen_nib") {
        if (relic.counter < 0) relic.counter = 0;
    } else if (relic.defId == "vexing_puzzlebox") {
        engine.addRandomCardToHand(CardType::Attack, true, false, true, false, p->uid);
        engine.bus().publish(RelicTriggeredEvent{"vexing_puzzlebox", p->uid});
    } else if (relic.defId == "orange_dough") {
        engine.addRandomCardToHand(CardType::Attack, true, true, false, false, p->uid);
        engine.addRandomCardToHand(CardType::Attack, true, true, false, false, p->uid);
        engine.bus().publish(RelicTriggeredEvent{"orange_dough", p->uid});
    } else if (relic.defId == "toolbox") {
        engine.addRandomCardToHand(CardType::Attack, true, true, false, false, p->uid);
        engine.bus().publish(RelicTriggeredEvent{"toolbox", p->uid});
    }
}

void RelicHooks::onCombatStart(CombatEngine& engine) {
    for (Player* p : engine.party()) {
        if (!p || !p->isAlive()) continue;
        for (auto& relic : p->relics) {
            onSingleRelicCombatStart(engine, *p, relic);
        }
    }
}

void RelicHooks::onPlayerTurnStart(CombatEngine& engine, int turnNumber) {
    for (Player* p : engine.livingPlayers()) {
        for (const auto& relic : p->relics) {
            if (const auto* custom = RelicHookRegistry::findHooks(relic.defId); custom && custom->onTurnStart) {
                custom->onTurnStart(engine, *p, turnNumber);
                continue;
            }
            if (const auto* def = ContentDatabase::instance().findRelic(relic.defId); def && !def->triggers.empty()) {
                DeveloperApi::executeDeclarativeRelicTriggers(*def, "onTurnStart", &engine, *p, turnNumber);
            }
        }
        if (p->hasRelic("bound_phylactery")) {
            engine.actions().emplaceBottom<SummonOstyAction>(1, p->uid);
            engine.bus().publish(RelicTriggeredEvent{"bound_phylactery", p->uid});
        }
        if (p->hasRelic("phylactery_unbound")) {
            engine.actions().emplaceBottom<SummonOstyAction>(2, p->uid);
            engine.bus().publish(RelicTriggeredEvent{"phylactery_unbound", p->uid});
        }
        if (turnNumber >= 2 && turnNumber <= 3 && p->hasRelic("ring_of_the_drake")) {
            engine.actions().emplaceBottom<DrawCardsAction>(2, p->uid);
            engine.bus().publish(RelicTriggeredEvent{"ring_of_the_drake", p->uid});
        }
        if (turnNumber == 2 && p->hasRelic("horn_cleat")) {
            engine.actions().emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), 14, p->uid);
            engine.bus().publish(RelicTriggeredEvent{"horn_cleat", p->uid});
        }
        if (p->hasRelic("slavers_collar") && (engine.isElite() || engine.isBoss())) {
            engine.actions().emplaceBottom<GainEnergyAction>(1, p->uid);
        }
        if (p->hasRelic("skyward_blade_relic")) {
            engine.actions().emplaceBottom<GainEnergyAction>(1, p->uid);
        }
    }
}

void RelicHooks::onPlayerTurnEnd(CombatEngine& engine) {
    for (Player* p : engine.livingPlayers()) {
        for (const auto& relic : p->relics) {
            if (const auto* custom = RelicHookRegistry::findHooks(relic.defId); custom && custom->onTurnEnd) {
                custom->onTurnEnd(engine, *p);
                continue;
            }
            if (const auto* def = ContentDatabase::instance().findRelic(relic.defId); def && !def->triggers.empty()) {
                DeveloperApi::executeDeclarativeRelicTriggers(*def, "onTurnEnd", &engine, *p);
            }
        }
        if (p->hasRelic("orichalcum") && p->block() == 0) {
            engine.actions().emplaceTop<GainBlockAction>(true, MonsterInstanceId::invalid(), 6, p->uid);
            engine.bus().publish(RelicTriggeredEvent{"orichalcum", p->uid});
        }
        if (p->hasRelic("storyteller")) {
            engine.actions().emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::Aim, 3, false, p->uid);
            engine.bus().publish(RelicTriggeredEvent{"storyteller", p->uid});
        }
        if (p->hasRelic("lunar_pastry")) {
            engine.actions().emplaceBottom<GainStarsAction>(1, p->uid);
            engine.bus().publish(RelicTriggeredEvent{"lunar_pastry", p->uid});
        }
        if (p->hasRelic("art_of_war") && p->attacksPlayedThisTurn == 0) {
            engine.actions().emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), PowerId::NextTurnEnergy, 1, false, p->uid);
            engine.bus().publish(RelicTriggeredEvent{"art_of_war", p->uid});
        }
        if (p->hasRelic("bookmark")) {
            if (PlayerCombatSlot* slot = engine.slotFor(p->uid)) {
                std::vector<CardInstance*> retainCandidates;
                for (auto& c : slot->hand) {
                    if (c.isRetain() && !c.isXCost() && engine.effectiveCardCostFor(*p, c) > 0) {
                        retainCandidates.push_back(&c);
                    }
                }
                if (!retainCandidates.empty()) {
                    const std::size_t idx = static_cast<std::size_t>(
                        engine.rng().stream(RngChannel::Card).nextInt(0, static_cast<int>(retainCandidates.size()) - 1));
                    retainCandidates[idx]->combatCostDelta -= 1;
                    engine.bus().publish(RelicTriggeredEvent{"bookmark", p->uid});
                }
            }
        }
    }
}

void RelicHooks::onVictory(CombatEngine& engine) {
    for (Player* p : engine.party()) {
        if (!p || !p->isAlive()) continue;
        for (const auto& relic : p->relics) {
            if (const auto* custom = RelicHookRegistry::findHooks(relic.defId); custom && custom->onVictory) {
                custom->onVictory(engine, *p);
                continue;
            }
            if (const auto* def = ContentDatabase::instance().findRelic(relic.defId); def && !def->triggers.empty()) {
                DeveloperApi::executeDeclarativeRelicTriggers(*def, "onVictory", &engine, *p);
            }
        }
        if (p->hasRelic("burning_blood")) {
            const int healed = p->heal(6);
            if (healed > 0) {
                engine.bus().publish(HealedEvent{true, MonsterInstanceId::invalid(), healed, p->uid});
            }
            engine.bus().publish(RelicTriggeredEvent{"burning_blood", p->uid});
        }
        if (p->hasRelic("black_blood")) {
            const int healed = p->heal(12);
            if (healed > 0) {
                engine.bus().publish(HealedEvent{true, MonsterInstanceId::invalid(), healed, p->uid});
            }
            engine.bus().publish(RelicTriggeredEvent{"black_blood", p->uid});
        }
        if (p->hasRelic("meat_on_the_bone") && p->hp() * 2 <= p->maxHp()) {
            const int healed = p->heal(12);
            if (healed > 0) {
                engine.bus().publish(HealedEvent{true, MonsterInstanceId::invalid(), healed, p->uid});
            }
            engine.bus().publish(RelicTriggeredEvent{"meat_on_the_bone", p->uid});
        }
    }
}

} // namespace spire
