#pragma once

#include "core/model/Types.h"
#include <string>
#include <map>
#include <vector>

namespace spire {

struct PowerInstance {
    PowerId id = PowerId::Strength;
    int amount = 0;
    bool justApplied = false; // Prevents decrement on the exact turn a debuff was applied to an acting combatant
};

class PowerCollection {
public:
    int get(PowerId id) const;
    bool has(PowerId id) const;

    // Returns actual applied delta (0 if blocked by Artifact).
    int apply(PowerId id, int delta, bool markJustApplied = false);
    void set(PowerId id, int amount);
    void setWithFlag(PowerId id, int amount, bool justApplied);
    void remove(PowerId id);

    // Dynamic string-keyed STS2 powers (303 official buffs/debuffs)
    int getCustom(const std::string& powerKey) const;
    bool hasCustom(const std::string& powerKey) const;
    int applyCustom(const std::string& powerKey, int delta, bool isDebuff = false);
    void setCustom(const std::string& powerKey, int amount);
    void removeCustom(const std::string& powerKey);
    const std::map<std::string, int>& customEntries() const noexcept { return customMap_; }

    void clear();

    // Decrements turn-based debuffs (Vulnerable, Weak, Frail) at end of combatant's round.
    std::vector<PowerId> tickEndOfRound();

    const std::map<PowerId, PowerInstance>& entries() const noexcept { return map_; }

private:
    std::map<PowerId, PowerInstance> map_;
    std::map<std::string, int> customMap_;
};

} // namespace spire
