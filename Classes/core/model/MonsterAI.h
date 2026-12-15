#pragma once

#include "core/generic/Random.h"
#include "core/generic/Registry.h"
#include "core/model/Combatant.h"
#include <string>

namespace spire {

class CombatEngine;

class IMonsterAI {
public:
    virtual ~IMonsterAI() = default;
    virtual void onCombatStart(Monster& self, CombatEngine& engine, RngStream& rng) const {}
    virtual MonsterIntent rollNextMove(Monster& self, const Player& player, RngStream& rng) const = 0;
};

/**
 * @brief Registry-driven AI system for all Act 1 Normal, Elite, and Boss enemies.
 */
class MonsterAIRegistry {
public:
    static const GenericRegistry<std::string, IMonsterAI>& registry();
    static void initMonster(Monster& monster, CombatEngine& engine, RngStream& rng);
    static void rollIntent(Monster& monster, const Player& player, RngStream& rng);
};

} // namespace spire
