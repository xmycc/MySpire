#pragma once

#include "core/model/Combatant.h"
#include <string>

namespace spire {

class CombatEngine;
class RunState;

/**
 * @brief Central Relic hook dispatcher for all 16 Act 1 relics.
 */
class RelicHooks {
public:
    static void onRelicObtainedForPlayer(Player& player, const std::string& relicId);
    static void onRelicObtainedForPlayerInRun(RunState& run, PlayerId pid, const std::string& relicId);
    static void onRelicObtained(RunState& run, const std::string& relicId);
    static void onSingleRelicCombatStart(CombatEngine& engine, Player& player, RelicInstance& relic);
    static void onCombatStart(CombatEngine& engine);
    static void onPlayerTurnStart(CombatEngine& engine, int turnNumber);
    static void onPlayerTurnEnd(CombatEngine& engine);
    static void onVictory(CombatEngine& engine);
};

} // namespace spire
