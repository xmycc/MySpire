#pragma once

#include "core/model/ContentDatabase.h"
#include "core/model/Types.h"
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace spire {

class RunState;

/**
 * @brief Tracks persistent official Slay the Spire 2 achievements, bestiary, and discovery sets.
 */
class AchievementManager {
public:
    static AchievementManager& instance();

    bool unlock(const std::string& achievementId, RunState* notifyRun = nullptr);
    bool isUnlocked(const std::string& achievementId) const;
    void incrementProgress(const std::string& triggerKey, int delta = 1, RunState* notifyRun = nullptr);
    void setProgress(const std::string& triggerKey, int value, RunState* notifyRun = nullptr);
    int getProgress(const std::string& triggerKey) const;

    void recordCardDiscovered(const std::string& cardId);
    void recordRelicDiscovered(const std::string& relicId);
    void recordEventSeen(const std::string& eventId);
    void recordMonsterDefeated(const std::string& monsterId, ActId actId);

    void onRunVictory(CharacterClass hero, int ascensionLevel, int relicsObtained, bool allUpgraded, RunState* notifyRun = nullptr);
    void onBossDefeated(RunState* notifyRun = nullptr);
    void onCombatStats(int maxSingleHit, int poisonOnEnemy, int doomOnEnemy, int exhaustedInCombat,
                       int maxStars, int ostyStr, int slyInTurn, RunState* notifyRun = nullptr);

    const std::unordered_set<std::string>& unlockedIds() const noexcept { return unlocked_; }
    const std::unordered_set<std::string>& discoveredCards() const noexcept { return discoveredCards_; }
    const std::unordered_set<std::string>& discoveredRelics() const noexcept { return discoveredRelics_; }
    const std::unordered_set<std::string>& seenEvents() const noexcept { return seenEvents_; }
    const std::unordered_set<std::string>& defeatedMonsters() const noexcept { return defeatedMonsters_; }

    int unlockedCount() const noexcept { return static_cast<int>(unlocked_.size()); }
    int totalCount() const noexcept;

    std::string serializeToJson() const;
    bool deserializeFromJson(const std::string& jsonText);
    bool saveToFile(const std::string& filePath = "achievements_state.json") const;
    bool loadFromFile(const std::string& filePath = "achievements_state.json");
    void resetAll();

private:
    AchievementManager() = default;
    void checkTriggerUnlocks(const std::string& triggerKey, int value, RunState* notifyRun);

    std::unordered_set<std::string> unlocked_;
    std::unordered_map<std::string, int> progress_;
    std::unordered_set<std::string> discoveredCards_;
    std::unordered_set<std::string> discoveredRelics_;
    std::unordered_set<std::string> seenEvents_;
    std::unordered_set<std::string> defeatedMonsters_;
};

} // namespace spire
