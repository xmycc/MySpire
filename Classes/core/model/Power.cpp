#include "core/model/Power.h"
#include <algorithm>

namespace spire {

int PowerCollection::get(PowerId id) const {
    auto it = map_.find(id);
    return it == map_.end() ? 0 : it->second.amount;
}

bool PowerCollection::has(PowerId id) const {
    auto it = map_.find(id);
    return it != map_.end() && it->second.amount != 0;
}

int PowerCollection::apply(PowerId id, int delta, bool markJustApplied) {
    if (delta == 0) return 0;

    // Artifact negates incoming debuffs (including Poison, LoseStrengthEot, LockOn, or negative Strength/Dexterity/Focus).
    const bool isNegativeStat = (id == PowerId::Strength || id == PowerId::Dexterity || id == PowerId::Focus) && delta < 0;
    const bool isDebuff = (id == PowerId::Vulnerable || id == PowerId::Weak || id == PowerId::Frail ||
                           id == PowerId::NoDraw || id == PowerId::Poison || id == PowerId::LoseStrengthEot ||
                           id == PowerId::Doom || id == PowerId::Ringing || id == PowerId::Hex ||
                           id == PowerId::LockOn ||
                           id == PowerId::ElemPyro || id == PowerId::ElemHydro || id == PowerId::ElemCryo ||
                           id == PowerId::ElemElectro || id == PowerId::ElemDendro || id == PowerId::ElemQuicken ||
                           id == PowerId::ElemFrozen || id == PowerId::ElemBurning ||
                           isNegativeStat);
    if (isDebuff) {
        auto artIt = map_.find(PowerId::Artifact);
        if (artIt != map_.end() && artIt->second.amount > 0) {
            artIt->second.amount -= 1;
            if (artIt->second.amount <= 0) {
                map_.erase(artIt);
            }
            return 0;
        }
    }

    auto& entry = map_[id];
    entry.id = id;
    entry.amount += delta;
    if (markJustApplied && delta > 0 &&
        (id == PowerId::Vulnerable || id == PowerId::Weak || id == PowerId::Frail || id == PowerId::ElemQuicken)) {
        entry.justApplied = true;
    }

    // Strength, Dexterity, and Focus can go negative; turn-based statuses cannot drop below 0.
    if (id != PowerId::Strength && id != PowerId::Dexterity && id != PowerId::Focus) {
        if (entry.amount <= 0) {
            map_.erase(id);
            return delta;
        }
    } else if (entry.amount == 0) {
        map_.erase(id);
    }
    return delta;
}

void PowerCollection::set(PowerId id, int amount) {
    setWithFlag(id, amount, false);
}

void PowerCollection::setWithFlag(PowerId id, int amount, bool justApplied) {
    if (amount == 0) {
        map_.erase(id);
        return;
    }
    auto& entry = map_[id];
    entry.id = id;
    entry.amount = amount;
    entry.justApplied = justApplied;
}

void PowerCollection::remove(PowerId id) {
    map_.erase(id);
}

int PowerCollection::getCustom(const std::string& powerKey) const {
    auto it = customMap_.find(powerKey);
    return it == customMap_.end() ? 0 : it->second;
}

bool PowerCollection::hasCustom(const std::string& powerKey) const {
    auto it = customMap_.find(powerKey);
    return it != customMap_.end() && it->second != 0;
}

int PowerCollection::applyCustom(const std::string& powerKey, int delta, bool isDebuff) {
    if (powerKey.empty() || delta == 0) return 0;
    if (isDebuff) {
        auto artIt = map_.find(PowerId::Artifact);
        if (artIt != map_.end() && artIt->second.amount > 0) {
            artIt->second.amount -= 1;
            if (artIt->second.amount <= 0) map_.erase(artIt);
            return 0;
        }
    }
    const int next = customMap_[powerKey] + delta;
    if (next <= 0) {
        customMap_.erase(powerKey);
    } else {
        customMap_[powerKey] = next;
    }
    return delta;
}

void PowerCollection::setCustom(const std::string& powerKey, int amount) {
    if (powerKey.empty()) return;
    if (amount == 0) customMap_.erase(powerKey);
    else customMap_[powerKey] = amount;
}

void PowerCollection::removeCustom(const std::string& powerKey) {
    customMap_.erase(powerKey);
}

void PowerCollection::clear() {
    map_.clear();
    customMap_.clear();
}

std::vector<PowerId> PowerCollection::tickEndOfRound() {
    std::vector<PowerId> changed;
    const PowerId turnDebuffs[] = {PowerId::Vulnerable, PowerId::Weak, PowerId::Frail, PowerId::LockOn, PowerId::ElemQuicken};
    for (PowerId pid : turnDebuffs) {
        auto it = map_.find(pid);
        if (it == map_.end()) continue;
        if (it->second.justApplied) {
            it->second.justApplied = false;
            continue;
        }
        it->second.amount -= 1;
        changed.push_back(pid);
        if (it->second.amount <= 0) {
            map_.erase(it);
        }
    }
    if (map_.erase(PowerId::NoDraw) > 0) {
        changed.push_back(PowerId::NoDraw);
    }
    auto intIt = map_.find(PowerId::Intangible);
    if (intIt != map_.end()) {
        intIt->second.amount -= 1;
        changed.push_back(PowerId::Intangible);
        if (intIt->second.amount <= 0) {
            map_.erase(intIt);
        }
    }
    if (map_.erase(PowerId::ElemFrozen) > 0) {
        changed.push_back(PowerId::ElemFrozen);
    }
    // ElemFreezeImmune decrements every enemy round unconditionally (no justApplied skip):
    // Turn T freeze -> set 2 -> end of Turn T becomes 1 -> Turn T+1 immune -> end of Turn T+1 becomes 0 -> Turn T+2 freezeable.
    auto fiIt = map_.find(PowerId::ElemFreezeImmune);
    if (fiIt != map_.end()) {
        fiIt->second.amount -= 1;
        changed.push_back(PowerId::ElemFreezeImmune);
        if (fiIt->second.amount <= 0) {
            map_.erase(fiIt);
        }
    }
    return changed;
}

} // namespace spire
