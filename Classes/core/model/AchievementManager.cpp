#include "core/model/AchievementManager.h"
#include "core/model/GameEvents.h"
#include "core/model/RunState.h"
#include "json/document.h"
#include "json/prettywriter.h"
#include "json/stringbuffer.h"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace spire {

AchievementManager& AchievementManager::instance() {
    static AchievementManager mgr;
    return mgr;
}

int AchievementManager::totalCount() const noexcept {
    return static_cast<int>(ContentDatabase::instance().allAchievements().size());
}

bool AchievementManager::isUnlocked(const std::string& achievementId) const {
    return unlocked_.find(achievementId) != unlocked_.end();
}

bool AchievementManager::unlock(const std::string& achievementId, RunState* notifyRun) {
    if (achievementId.empty() || isUnlocked(achievementId)) return false;
    unlocked_.insert(achievementId);
    if (notifyRun) {
        const auto* def = ContentDatabase::instance().findAchievement(achievementId);
        notifyRun->bus().publish(AchievementUnlockedEvent{
            achievementId,
            def ? def->title : achievementId,
            def ? def->desc : ""
        });
    }
    return true;
}

void AchievementManager::checkTriggerUnlocks(const std::string& triggerKey, int value, RunState* notifyRun) {
    for (const auto& def : ContentDatabase::instance().allAchievements()) {
        if (def.triggerKey == triggerKey && value >= def.targetValue) {
            unlock(def.id, notifyRun);
        }
    }
}

void AchievementManager::incrementProgress(const std::string& triggerKey, int delta, RunState* notifyRun) {
    if (triggerKey.empty() || delta <= 0) return;
    const int next = progress_[triggerKey] + delta;
    progress_[triggerKey] = next;
    checkTriggerUnlocks(triggerKey, next, notifyRun);
}

void AchievementManager::setProgress(const std::string& triggerKey, int value, RunState* notifyRun) {
    if (triggerKey.empty()) return;
    if (value > progress_[triggerKey]) {
        progress_[triggerKey] = value;
        checkTriggerUnlocks(triggerKey, value, notifyRun);
    }
}

int AchievementManager::getProgress(const std::string& triggerKey) const {
    auto it = progress_.find(triggerKey);
    return it == progress_.end() ? 0 : it->second;
}

void AchievementManager::recordCardDiscovered(const std::string& cardId) {
    if (!cardId.empty()) discoveredCards_.insert(cardId);
}

void AchievementManager::recordRelicDiscovered(const std::string& relicId) {
    if (!relicId.empty()) discoveredRelics_.insert(relicId);
}

void AchievementManager::recordEventSeen(const std::string& eventId) {
    if (!eventId.empty()) seenEvents_.insert(eventId);
}

void AchievementManager::recordMonsterDefeated(const std::string& monsterId, ActId) {
    if (!monsterId.empty()) defeatedMonsters_.insert(monsterId);
}

void AchievementManager::onBossDefeated(RunState* notifyRun) {
    incrementProgress("boss_defeated", 1, notifyRun);
    unlock("first_of_many", notifyRun);
}

void AchievementManager::onRunVictory(CharacterClass hero, int ascensionLevel, int relicsObtained, bool allUpgraded, RunState* notifyRun) {
    const std::string key = std::string("win_") + characterClassKey(hero);
    std::string lowKey = key;
    std::transform(lowKey.begin(), lowKey.end(), lowKey.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    unlock(std::string("the_") + lowKey.substr(4), notifyRun);
    incrementProgress(lowKey, 1, notifyRun);

    if (ascensionLevel >= 10) {
        incrementProgress("asc10_" + lowKey.substr(4), 1, notifyRun);
        if (hero == CharacterClass::Ironclad) unlock("demon", notifyRun);
        else if (hero == CharacterClass::Silent) unlock("wraith", notifyRun);
        else if (hero == CharacterClass::Regent) unlock("monarch", notifyRun);
        else if (hero == CharacterClass::Necrobinder) unlock("lich", notifyRun);
        else if (hero == CharacterClass::Defect) unlock("echo", notifyRun);
    }
    if (allUpgraded) unlock("the_perfect_deck", notifyRun);
    if (relicsObtained <= 1) unlock("unnecessary_clutter", notifyRun);
}

void AchievementManager::onCombatStats(int maxSingleHit, int poisonOnEnemy, int doomOnEnemy, int exhaustedInCombat,
                                       int maxStars, int ostyStr, int slyInTurn, RunState* notifyRun) {
    if (maxSingleHit >= 999) unlock("heaviest_blade", notifyRun);
    if (poisonOnEnemy >= 99) unlock("a_few_drops", notifyRun);
    if (doomOnEnemy >= 999) unlock("already_dead", notifyRun);
    if (exhaustedInCombat >= 20) unlock("pact_fulfilled", notifyRun);
    if (maxStars >= 20) unlock("suns_in_the_sky", notifyRun);
    if (ostyStr >= 50) unlock("milk", notifyRun);
    if (slyInTurn >= 5) unlock("sneaky_sly", notifyRun);
}

std::string AchievementManager::serializeToJson() const {
    rapidjson::StringBuffer sb;
    rapidjson::PrettyWriter<rapidjson::StringBuffer> w(sb);
    w.StartObject();

    auto writeSet = [&](const char* key, const std::unordered_set<std::string>& s) {
        w.Key(key);
        w.StartArray();
        std::vector<std::string> sorted(s.begin(), s.end());
        std::sort(sorted.begin(), sorted.end());
        for (const auto& item : sorted) w.String(item.c_str());
        w.EndArray();
    };

    writeSet("unlocked", unlocked_);
    w.Key("progress");
    w.StartObject();
    for (const auto& kv : progress_) {
        w.Key(kv.first.c_str());
        w.Int(kv.second);
    }
    w.EndObject();
    writeSet("discoveredCards", discoveredCards_);
    writeSet("discoveredRelics", discoveredRelics_);
    writeSet("seenEvents", seenEvents_);
    writeSet("defeatedMonsters", defeatedMonsters_);
    w.EndObject();
    return sb.GetString();
}

bool AchievementManager::deserializeFromJson(const std::string& jsonText) {
    rapidjson::Document doc;
    doc.Parse(jsonText.c_str());
    if (doc.HasParseError() || !doc.IsObject()) return false;
    resetAll();

    auto readSet = [&](const char* key, std::unordered_set<std::string>& out) {
        if (!doc.HasMember(key) || !doc[key].IsArray()) return;
        for (const auto& v : doc[key].GetArray()) {
            if (v.IsString()) out.insert(v.GetString());
        }
    };
    readSet("unlocked", unlocked_);
    if (doc.HasMember("progress") && doc["progress"].IsObject()) {
        for (auto it = doc["progress"].MemberBegin(); it != doc["progress"].MemberEnd(); ++it) {
            if (it->value.IsInt()) progress_[it->name.GetString()] = it->value.GetInt();
        }
    }
    readSet("discoveredCards", discoveredCards_);
    readSet("discoveredRelics", discoveredRelics_);
    readSet("seenEvents", seenEvents_);
    readSet("defeatedMonsters", defeatedMonsters_);
    return true;
}

bool AchievementManager::saveToFile(const std::string& filePath) const {
    std::ofstream ofs(filePath, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;
    ofs << serializeToJson();
    return ofs.good();
}

bool AchievementManager::loadFromFile(const std::string& filePath) {
    std::ifstream ifs(filePath, std::ios::binary);
    if (!ifs) return false;
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return deserializeFromJson(ss.str());
}

void AchievementManager::resetAll() {
    unlocked_.clear();
    progress_.clear();
    discoveredCards_.clear();
    discoveredRelics_.clear();
    seenEvents_.clear();
    defeatedMonsters_.clear();
}

} // namespace spire
