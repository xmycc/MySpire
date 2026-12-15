#pragma once

#include "core/generic/DataTable.h"
#include "core/model/Types.h"
#include <string>
#include <vector>

namespace spire {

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
    bool innate = false;
    bool retain = false;
    bool xCost = false;
    bool multiplayerOnly = false;
    std::string art;
    std::string desc;
    std::string upgradedDesc;
};

struct MonsterDef {
    std::string id;
    std::string name;
    MonsterTier tier = MonsterTier::Normal;
    int minHp = 20;
    int maxHp = 20;
    std::string sprite;
    float scale = 1.0f;
};

struct RelicDef {
    std::string id;
    std::string name;
    RelicTier tier = RelicTier::Common;
    std::string relicClass = "All";
    bool multiplayerOnly = false;
    std::string icon;
    std::string desc;
};

struct PotionDef {
    std::string id;
    std::string name;
    PotionRarity rarity = PotionRarity::Common;
    TargetType target = TargetType::Self;
    std::string icon;
    int value = 0;
    std::string desc;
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
    std::vector<EventChoiceDef> choices;
};

/**
 * @brief Central read-only database loading all JSON definitions via GenericTable<K, R>.
 */
class ContentDatabase {
public:
    static ContentDatabase& instance();

    bool loadFromDirectory(const std::string& dataDir, std::string* outError = nullptr);
    bool isLoaded() const noexcept { return loaded_; }

    const CardDef* findCard(const std::string& id) const;
    const MonsterDef* findMonster(const std::string& id) const;
    const RelicDef* findRelic(const std::string& id) const;
    const PotionDef* findPotion(const std::string& id) const;
    const EventDef* findEvent(const std::string& id) const;

    const std::vector<CardDef>& allCards() const noexcept { return cards_.all(); }
    const std::vector<MonsterDef>& allMonsters() const noexcept { return monsters_.all(); }
    const std::vector<RelicDef>& allRelics() const noexcept { return relics_.all(); }
    const std::vector<PotionDef>& allPotions() const noexcept { return potions_.all(); }
    const std::vector<EventDef>& allEvents() const noexcept { return events_; }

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

    bool loadEventsFile(const std::string& path, std::string* outError);

    GenericTable<std::string, CardDef> cards_;
    GenericTable<std::string, MonsterDef> monsters_;
    GenericTable<std::string, RelicDef> relics_;
    GenericTable<std::string, PotionDef> potions_;
    std::vector<EventDef> events_;
    bool loaded_ = false;
};

} // namespace spire
