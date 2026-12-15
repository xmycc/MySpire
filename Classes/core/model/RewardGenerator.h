#pragma once

#include "core/generic/Random.h"
#include "core/model/Card.h"
#include <string>
#include <vector>

namespace spire {

class RunState;

struct CombatRewards {
    int gold = 0;
    std::string potionId; // Empty if no potion dropped
    std::string relicId;  // Empty unless Elite or Treasure
    std::vector<CardInstance> cardChoices; // 3-choose-1
    bool goldClaimed = false;
    bool potionClaimed = false;
    bool relicClaimed = false;
    bool cardClaimed = false;
};

class RewardGenerator {
public:
    static CombatRewards generateCombatRewards(RunState& run, bool isElite, bool isBoss);
    static CombatRewards generateTreasureRewards(RunState& run);
    static std::vector<CardInstance> rollCardRewardChoices(RunState& run, int count = 3, bool guaranteeRare = false);
};

} // namespace spire
