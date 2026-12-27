#pragma once

#include "core/generic/DataTable.h"
#include "core/model/Types.h"
#include <array>
#include <functional>
#include <string>
#include <vector>

namespace spire {

struct CardEffectOp {
    std::string op;
    int value = 0;
    int upgradedValue = 0;
    int hits = 1;
    int upgradedHits = 1;
    std::string param;
    std::string dest = "Discard";
    bool useCardStat = false;
};

struct MonsterStartPowerSpec {
    std::string power;
    int amount = 1;
};

struct MonsterMoveSpec {
    int moveId = 1;
    std::string name = "攻击";
    IntentType intent = IntentType::Attack;
    int damage = 0;
    int hits = 1;
    int block = 0;
    std::string debuffPower;
    int debuffAmount = 0;
    std::string buffPower;
    int buffAmount = 0;
    std::string statusCardId;
    int statusCount = 0;
    int weight = 100;
    int maxConsecutive = 2;
    bool buffAllMonsters = false;
    bool blockAllMonsters = false;
    int healAllies = 0;
    std::string summonId;
    int summonCount = 0;
};

struct PotionEffectSpec {
    std::string op;
    int value = 0;
    std::string param;
};

struct PowerDef {
    std::string id;
    std::string enName;
    std::string name;
    std::string category = "Common";
    bool isDebuff = false;
    std::string stackType = "amount"; // amount | duration | flag
    std::string hook = "passive";
    std::string icon = "power_strength";
    std::string desc;
};

struct AncientBoonDef {
    std::string id;
    std::string relicId;
    std::string label;
    std::string effect;
    std::string cost;
    bool multiplayerOnly = false;
    bool singlePlayerOnly = false;
};

struct AncientDef {
    std::string id;
    std::string enName;
    std::string name;
    std::string subtitle;
    std::string quote;
    std::vector<std::string> acts;
    std::string fallbackImage = "event_neow";
    std::vector<AncientBoonDef> boons;
};

struct EncounterDef {
    std::string id;
    std::string actId = "overgrowth";
    std::string pool = "easy"; // easy | hard | elite | boss | event
    std::vector<std::string> monsters;
    int weight = 100;
};

struct AchievementDef {
    std::string id;
    std::string enName;
    std::string title;
    std::string desc;
    std::string category = "Combat";
    std::string triggerKey;
    int targetValue = 1;
    bool secret = false;
};

struct RelicTriggerSpec {
    std::string hook; // onObtain | onCombatStart | onTurnStart | onTurnEnd | onVictory
    std::string op;
    int value = 0;
    std::string param;
    int triggerTurn = 0;
};

struct CardDef {
    std::string id;
    std::string cardClass = "Ironclad";
    std::string name;
    CardType type = CardType::Attack;
    CardRarity rarity = CardRarity::Common;
    TargetType target = TargetType::SingleEnemy;
    int cost = 1;
    int upgradedCost = 1;
    int starCost = 0;
    int upgradedStarCost = 0;
    int damage = 0;
    int upgradedDamage = 0;
    int block = 0;
    int upgradedBlock = 0;
    int magic = 0;
    int upgradedMagic = 0;
    bool exhaust = false;
    bool upgradedExhaust = false;
    bool ethereal = false;
    bool upgradedEthereal = false;
    bool innate = false;
    bool upgradedInnate = false;
    bool retain = false;
    bool upgradedRetain = false;
    bool xCost = false;
    bool xStarCost = false;
    bool sly = false;
    bool eternal = false;
    bool shoot = false;
    bool dislodge = false;
    int replay = 0;
    int upgradedReplay = 0;
    bool noUpgrade = false;
    bool multiplayerOnly = false;
    bool hasBeta = false;
    ElementType element = ElementType::None;
    int elementGauge = 0;
    bool heavyHit = false;
    std::string enchantmentDefault;
    std::string art;
    std::string desc;
    std::string upgradedDesc;
    std::vector<CardEffectOp> customEffects;
};

struct MonsterDef {
    std::string id;
    std::string name;
    MonsterTier tier = MonsterTier::Normal;
    int minHp = 20;
    int maxHp = 20;
    int ascMinHp = 0;
    int ascMaxHp = 0;
    std::string sprite;
    float scale = 1.0f;
    int act = 1;
    std::vector<std::string> actIds;
    std::string summonId;
    bool isMinion = false;
    bool isEventOnly = false;
    std::array<int, 3> tint{255, 255, 255};
    std::string aiMode = "builtin";
    std::vector<MonsterStartPowerSpec> startPowers;
    std::vector<MonsterMoveSpec> moves;
};

struct RelicDef {
    std::string id;
    std::string name;
    RelicTier tier = RelicTier::Common;
    std::string relicClass = "All";
    bool ancientUpgrade = false;
    std::string upgradedFrom;
    bool multiplayerOnly = false;
    bool singlePlayerOnly = false;
    std::string icon;
    std::string desc;
    std::vector<RelicTriggerSpec> triggers;
};

struct PotionDef {
    std::string id;
    std::string name;
    PotionRarity rarity = PotionRarity::Common;
    std::string potionClass = "All";
    TargetType target = TargetType::Self;
    std::string icon;
    int value = 0;
    std::string desc;
    std::vector<PotionEffectSpec> effects;
};

struct EventChoiceDef {
    std::string id;
    std::string label;
    std::string effect;
    int minGold = 0;
};

struct EventDef {
    std::string id;
    std::string title;
    std::string body;
    std::string image;
    int act = 0; // 0 = any act
    std::vector<std::string> actIds;
    std::vector<EventChoiceDef> choices;
};

/**
 * @brief Central read-only database loading all JSON definitions and mod overlays via GenericTable<K, R>.
 */
class ContentDatabase {
public:
    using TextReaderFn = std::function<bool(const std::string& relativePath, std::string& outText)>;

    static ContentDatabase& instance();

    bool loadFromDirectory(const std::string& dataDir, std::string* outError = nullptr);
    bool loadFromReader(TextReaderFn reader, const std::string& externalModsDir = "", std::string* outError = nullptr);
    bool reload(std::string* outError = nullptr);
    bool loadModFile(const std::string& modJsonPath, std::string* outError = nullptr);
    int loadModsFromDirectory(const std::string& modsDir,
                              std::vector<std::string>* outLoadedMods = nullptr,
                              std::string* outError = nullptr);

    void upsertCard(CardDef def);
    void upsertMonster(MonsterDef def);
    void upsertRelic(RelicDef def);
    void upsertEvent(EventDef def);

    const std::string& dataDir() const noexcept { return dataDir_; }
    const std::vector<std::string>& loadedModNames() const noexcept { return loadedMods_; }
    bool isLoaded() const noexcept { return loaded_; }
    std::string contentFingerprint() const;

    const CardDef* findCard(const std::string& id) const;
    const MonsterDef* findMonster(const std::string& id) const;
    const RelicDef* findRelic(const std::string& id) const;
    const PotionDef* findPotion(const std::string& id) const;
    const EventDef* findEvent(const std::string& id) const;
    const PowerDef* findPower(const std::string& id) const;
    const AncientDef* findAncient(const std::string& id) const;
    const EncounterDef* findEncounter(const std::string& id) const;
    const AchievementDef* findAchievement(const std::string& id) const;

    const std::vector<CardDef>& allCards() const noexcept { return cards_.all(); }
    const std::vector<MonsterDef>& allMonsters() const noexcept { return monsters_.all(); }
    const std::vector<RelicDef>& allRelics() const noexcept { return relics_.all(); }
    const std::vector<PotionDef>& allPotions() const noexcept { return potions_.all(); }
    const std::vector<EventDef>& allEvents() const noexcept { return events_; }
    const std::vector<PowerDef>& allPowers() const noexcept { return powers_.all(); }
    const std::vector<AncientDef>& allAncients() const noexcept { return ancients_; }
    const std::vector<EncounterDef>& allEncounters() const noexcept { return encounters_; }
    const std::vector<AchievementDef>& allAchievements() const noexcept { return achievements_; }

    std::vector<const EncounterDef*> encountersByActAndPool(ActId actId, const std::string& pool) const;
    std::vector<const AncientDef*> ancientsForAct(ActId actId) const;
    std::vector<const EventDef*> eventsForAct(ActId actId) const;

    std::vector<const CardDef*> cardsByRarity(CardRarity rarity,
                                              CharacterClass heroClass = CharacterClass::Ironclad,
                                              bool poolOnly = true,
                                              bool includeMultiplayer = false) const;
    std::vector<const CardDef*> colorlessCardsByRarity(CardRarity rarity,
                                                       bool includeMultiplayer = false) const;
    std::vector<const RelicDef*> relicsByTier(RelicTier tier,
                                                CharacterClass heroClass = CharacterClass::Ironclad,
                                                bool includeMultiplayer = false) const;

private:
    ContentDatabase();

    bool loadEventsFile(const std::string& path, std::string* outError, bool upsertMode = false);
    bool loadEventsJsonString(const std::string& jsonText, std::string* outError, bool upsertMode = false);
    bool loadAncientsJsonString(const std::string& jsonText, std::string* outError);
    bool loadEncountersJsonString(const std::string& jsonText, std::string* outError);
    bool loadAchievementsJsonString(const std::string& jsonText, std::string* outError);

    GenericTable<std::string, CardDef> cards_;
    GenericTable<std::string, MonsterDef> monsters_;
    GenericTable<std::string, RelicDef> relics_;
    GenericTable<std::string, PotionDef> potions_;
    GenericTable<std::string, PowerDef> powers_;
    std::vector<EventDef> events_;
    std::vector<AncientDef> ancients_;
    std::vector<EncounterDef> encounters_;
    std::vector<AchievementDef> achievements_;
    std::string dataDir_;
    std::string externalModsDir_;
    TextReaderFn reader_;
    std::vector<std::string> loadedMods_;
    bool loaded_ = false;
};

} // namespace spire
