#include "core/model/RewardGenerator.h"
#include "core/model/ContentDatabase.h"
#include "core/model/RunState.h"
#include <algorithm>
#include <cmath>
#include <set>

namespace spire {

std::vector<CardInstance> RewardGenerator::rollCardRewardChoices(RunState& run, int count, bool guaranteeRare) {
    const auto& db = ContentDatabase::instance();
    auto& rng = run.rng().stream(RngChannel::Card);

    const CharacterClass heroClass = run.player().characterClass;
    auto commons = db.cardsByRarity(CardRarity::Common, heroClass);
    auto uncommons = db.cardsByRarity(CardRarity::Uncommon, heroClass);
    auto rares = db.cardsByRarity(CardRarity::Rare, heroClass);

    std::vector<CardInstance> out;
    std::set<std::string> picked;

    for (int i = 0; i < count; ++i) {
        CardRarity tier = CardRarity::Common;
        if (guaranteeRare) {
            tier = CardRarity::Rare;
        } else {
            // Slay the Spire rarity pity offset
            const int rareChance = std::clamp(3 + run.cardRarityPityOffset(), 0, 40);
            const int uncommonChance = 37;
            const int roll = rng.nextInt(0, 99);
            if (roll < rareChance) {
                tier = CardRarity::Rare;
                run.resetCardRarityPity();
            } else if (roll < rareChance + uncommonChance) {
                tier = CardRarity::Uncommon;
            } else {
                tier = CardRarity::Common;
                run.bumpCardRarityPity(1);
            }
        }

        const auto& pool = (tier == CardRarity::Rare) ? rares
                         : (tier == CardRarity::Uncommon) ? uncommons
                         : commons;
        if (pool.empty()) continue;

        const CardDef* chosen = nullptr;
        for (int attempt = 0; attempt < 24; ++attempt) {
            const CardDef* candidate = pool[static_cast<std::size_t>(rng.nextInt(0, static_cast<int>(pool.size()) - 1))];
            if (picked.insert(candidate->id).second) {
                chosen = candidate;
                break;
            }
        }
        if (!chosen) chosen = pool[0];

        CardInstance ci;
        ci.defId = chosen->id;
        if (!guaranteeRare && tier != CardRarity::Rare && run.currentAct() >= 2 && chosen->type != CardType::Curse) {
            const int upgPct = (run.currentAct() >= 3) ? 50 : 25;
            if (rng.nextInt(0, 99) < upgPct) {
                ci.upgraded = true;
            }
        }
        out.push_back(std::move(ci));
    }
    return out;
}

CombatRewards RewardGenerator::generateCombatRewards(RunState& run, bool isElite, bool isBoss) {
    CombatRewards rw;
    auto& rng = run.rng().stream(RngChannel::Relic);

    const int actGoldBonus = (run.currentAct() - 1) * 8;
    int baseGold = isBoss ? (100 + (run.currentAct() - 1) * 25)
                          : (isElite ? rng.nextInt(25 + actGoldBonus, 35 + actGoldBonus)
                                     : rng.nextInt(10 + actGoldBonus, 20 + actGoldBonus));
    if (run.player().hasRelic("amethyst_aubergine")) {
        baseGold += 15;
    }
    if (run.player().hasRelic("golden_idol")) {
        baseGold = static_cast<int>(std::round(baseGold * 1.25f));
    }
    rw.gold = baseGold;

    if (isBoss && run.currentAct() < RunState::kMaxActs) {
        rw.relicId = run.pickUnownedRelicId(RelicTier::Boss);
        if (rw.relicId.empty()) rw.relicId = run.pickUnownedRelicId(RelicTier::Rare);
    } else if (isElite) {
        rw.relicId = run.pickUnownedRelicId(RelicTier::Common);
        if (run.player().hasRelic("black_star")) {
            const std::string second = run.pickUnownedRelicId(RelicTier::Uncommon);
            if (!second.empty() && second != rw.relicId) {
                rw.extraRelicId = second;
                rw.extraRelicClaimed = false;
            }
        }
    }

    // Potion drop chance with Slay the Spire +/-10% pity counter starting at 40%
    if (!isBoss) {
        auto& potRng = run.rng().stream(RngChannel::Potion);
        const int chance = std::clamp(run.potionDropChance(), 10, 90);
        if (potRng.nextInt(0, 99) < chance) {
            const auto& pots = ContentDatabase::instance().allPotions();
            if (!pots.empty()) {
                rw.potionId = pots[static_cast<std::size_t>(potRng.nextInt(0, static_cast<int>(pots.size()) - 1))].id;
            }
            run.adjustPotionDropChance(-10);
        } else {
            run.adjustPotionDropChance(+10);
        }
    }

    rw.cardChoices = rollCardRewardChoices(run, 3, isBoss);
    return rw;
}

CombatRewards RewardGenerator::generateTreasureRewards(RunState& run) {
    CombatRewards rw;
    rw.gold = run.rng().stream(RngChannel::Relic).nextInt(24, 55);
    rw.relicId = run.pickUnownedRelicId(RelicTier::Uncommon);
    rw.goldClaimed = false;
    rw.potionClaimed = true;
    rw.cardClaimed = true;
    return rw;
}

} // namespace spire
