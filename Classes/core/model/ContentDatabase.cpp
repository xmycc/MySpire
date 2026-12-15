#include "core/model/ContentDatabase.h"
#include "json/document.h"
#include <fstream>
#include <sstream>

namespace spire {

namespace {

bool parseCardType(const std::string& s, CardType& out) {
    if (s == "Attack") { out = CardType::Attack; return true; }
    if (s == "Skill")  { out = CardType::Skill; return true; }
    if (s == "Power")  { out = CardType::Power; return true; }
    if (s == "Status") { out = CardType::Status; return true; }
    if (s == "Curse")  { out = CardType::Curse; return true; }
    return false;
}

bool parseCardRarity(const std::string& s, CardRarity& out) {
    if (s == "Basic")    { out = CardRarity::Basic; return true; }
    if (s == "Common")   { out = CardRarity::Common; return true; }
    if (s == "Uncommon") { out = CardRarity::Uncommon; return true; }
    if (s == "Rare")     { out = CardRarity::Rare; return true; }
    if (s == "Special")  { out = CardRarity::Special; return true; }
    if (s == "Curse")    { out = CardRarity::Curse; return true; }
    return false;
}

bool parseTargetType(const std::string& s, TargetType& out) {
    if (s == "None")        { out = TargetType::None; return true; }
    if (s == "SingleEnemy") { out = TargetType::SingleEnemy; return true; }
    if (s == "AllEnemies")  { out = TargetType::AllEnemies; return true; }
    if (s == "Self")        { out = TargetType::Self; return true; }
    if (s == "SingleAlly")  { out = TargetType::SingleAlly; return true; }
    if (s == "AllAllies")   { out = TargetType::AllAllies; return true; }
    if (s == "Passive")     { out = TargetType::None; return true; }
    return false;
}

bool parseMonsterTier(const std::string& s, MonsterTier& out) {
    if (s == "Normal") { out = MonsterTier::Normal; return true; }
    if (s == "Elite")  { out = MonsterTier::Elite; return true; }
    if (s == "Boss")   { out = MonsterTier::Boss; return true; }
    return false;
}

bool parseRelicTier(const std::string& s, RelicTier& out) {
    if (s == "Starter")  { out = RelicTier::Starter; return true; }
    if (s == "Common")   { out = RelicTier::Common; return true; }
    if (s == "Uncommon") { out = RelicTier::Uncommon; return true; }
    if (s == "Rare")     { out = RelicTier::Rare; return true; }
    if (s == "Shop")     { out = RelicTier::Shop; return true; }
    if (s == "Boss")     { out = RelicTier::Boss; return true; }
    if (s == "Special")  { out = RelicTier::Special; return true; }
    return false;
}

bool parsePotionRarity(const std::string& s, PotionRarity& out) {
    if (s == "Common")   { out = PotionRarity::Common; return true; }
    if (s == "Uncommon") { out = PotionRarity::Uncommon; return true; }
    if (s == "Rare")     { out = PotionRarity::Rare; return true; }
    return false;
}

std::string joinPath(const std::string& dir, const std::string& file) {
    if (dir.empty()) return file;
    const char back = dir.back();
    if (back == '/' || back == '\\') return dir + file;
    return dir + "/" + file;
}

} // namespace

ContentDatabase& ContentDatabase::instance() {
    static ContentDatabase db;
    return db;
}

ContentDatabase::ContentDatabase()
    : cards_(
          [](const CardDef& c) { return c.id; },
          {
              makeField("id", &CardDef::id, true),
              makeField("cardClass", &CardDef::cardClass, false),
              makeField("name", &CardDef::name, true),
              makeEnumField("type", &CardDef::type, parseCardType, true),
              makeEnumField("rarity", &CardDef::rarity, parseCardRarity, true),
              makeEnumField("target", &CardDef::target, parseTargetType, true),
              makeField("cost", &CardDef::cost, true),
              makeField("upgradedCost", &CardDef::upgradedCost, false),
              makeField("starCost", &CardDef::starCost, false),
              makeField("upgradedStarCost", &CardDef::upgradedStarCost, false),
              makeField("damage", &CardDef::damage, false),
              makeField("upgradedDamage", &CardDef::upgradedDamage, false),
              makeField("block", &CardDef::block, false),
              makeField("upgradedBlock", &CardDef::upgradedBlock, false),
              makeField("magic", &CardDef::magic, false),
              makeField("upgradedMagic", &CardDef::upgradedMagic, false),
              makeField("exhaust", &CardDef::exhaust, false),
              makeField("upgradedExhaust", &CardDef::upgradedExhaust, false),
              makeField("ethereal", &CardDef::ethereal, false),
              makeField("innate", &CardDef::innate, false),
              makeField("retain", &CardDef::retain, false),
              makeField("xCost", &CardDef::xCost, false),
              makeField("multiplayerOnly", &CardDef::multiplayerOnly, false),
              makeField("art", &CardDef::art, false),
              makeField("desc", &CardDef::desc, true),
              makeField("upgradedDesc", &CardDef::upgradedDesc, false)
          }),
      monsters_(
          [](const MonsterDef& m) { return m.id; },
          {
              makeField("id", &MonsterDef::id, true),
              makeField("name", &MonsterDef::name, true),
              makeEnumField("tier", &MonsterDef::tier, parseMonsterTier, true),
              makeField("minHp", &MonsterDef::minHp, true),
              makeField("maxHp", &MonsterDef::maxHp, true),
              makeField("sprite", &MonsterDef::sprite, true),
              makeField("scale", &MonsterDef::scale, false)
          }),
      relics_(
          [](const RelicDef& r) { return r.id; },
          {
              makeField("id", &RelicDef::id, true),
              makeField("name", &RelicDef::name, true),
              makeEnumField("tier", &RelicDef::tier, parseRelicTier, true),
              makeField("relicClass", &RelicDef::relicClass, false),
              makeField("multiplayerOnly", &RelicDef::multiplayerOnly, false),
              makeField("icon", &RelicDef::icon, true),
              makeField("desc", &RelicDef::desc, true)
          }),
      potions_(
          [](const PotionDef& p) { return p.id; },
          {
              makeField("id", &PotionDef::id, true),
              makeField("name", &PotionDef::name, true),
              makeEnumField("rarity", &PotionDef::rarity, parsePotionRarity, true),
              makeEnumField("target", &PotionDef::target, parseTargetType, true),
              makeField("icon", &PotionDef::icon, true),
              makeField("value", &PotionDef::value, false),
              makeField("desc", &PotionDef::desc, true)
          }) {}

bool ContentDatabase::loadFromDirectory(const std::string& dataDir, std::string* outError) {
    if (!cards_.loadFromFile(joinPath(dataDir, "cards.json"), outError)) return false;
    if (!monsters_.loadFromFile(joinPath(dataDir, "monsters.json"), outError)) return false;
    if (!relics_.loadFromFile(joinPath(dataDir, "relics.json"), outError)) return false;
    if (!potions_.loadFromFile(joinPath(dataDir, "potions.json"), outError)) return false;
    if (!loadEventsFile(joinPath(dataDir, "events.json"), outError)) return false;
    loaded_ = true;
    return true;
}

bool ContentDatabase::loadEventsFile(const std::string& path, std::string* outError) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        if (outError) *outError = "Cannot open events file: " + path;
        return false;
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    rapidjson::Document doc;
    doc.Parse(ss.str().c_str());
    if (doc.HasParseError() || !doc.IsArray()) {
        if (outError) *outError = "Invalid events.json array";
        return false;
    }
    events_.clear();
    for (const auto& item : doc.GetArray()) {
        if (!item.IsObject()) continue;
        EventDef ev;
        if (item.HasMember("id") && item["id"].IsString()) ev.id = item["id"].GetString();
        if (item.HasMember("title") && item["title"].IsString()) ev.title = item["title"].GetString();
        if (item.HasMember("body") && item["body"].IsString()) ev.body = item["body"].GetString();
        if (item.HasMember("image") && item["image"].IsString()) ev.image = item["image"].GetString();
        if (item.HasMember("choices") && item["choices"].IsArray()) {
            for (const auto& ch : item["choices"].GetArray()) {
                EventChoiceDef c;
                if (ch.HasMember("id") && ch["id"].IsString()) c.id = ch["id"].GetString();
                if (ch.HasMember("label") && ch["label"].IsString()) c.label = ch["label"].GetString();
                if (ch.HasMember("effect") && ch["effect"].IsString()) c.effect = ch["effect"].GetString();
                if (ch.HasMember("minGold") && ch["minGold"].IsInt()) c.minGold = ch["minGold"].GetInt();
                ev.choices.push_back(std::move(c));
            }
        }
        events_.push_back(std::move(ev));
    }
    return true;
}

const CardDef* ContentDatabase::findCard(const std::string& id) const { return cards_.find(id); }
const MonsterDef* ContentDatabase::findMonster(const std::string& id) const { return monsters_.find(id); }
const RelicDef* ContentDatabase::findRelic(const std::string& id) const { return relics_.find(id); }
const PotionDef* ContentDatabase::findPotion(const std::string& id) const { return potions_.find(id); }

const EventDef* ContentDatabase::findEvent(const std::string& id) const {
    for (const auto& ev : events_) {
        if (ev.id == id) return &ev;
    }
    return nullptr;
}

std::vector<const CardDef*> ContentDatabase::cardsByRarity(CardRarity rarity,
                                                           CharacterClass heroClass,
                                                           bool poolOnly,
                                                           bool includeMultiplayer) const {
    const char* clsKey = characterClassKey(heroClass);
    std::vector<const CardDef*> out;
    for (const auto& c : cards_.all()) {
        if (c.rarity != rarity) continue;
        if (!includeMultiplayer && c.multiplayerOnly) continue;
        if (poolOnly && (c.type == CardType::Status || c.type == CardType::Curse || c.rarity == CardRarity::Special)) {
            continue;
        }
        if (c.cardClass != clsKey) continue;
        out.push_back(&c);
    }
    return out;
}

std::vector<const CardDef*> ContentDatabase::colorlessCardsByRarity(CardRarity rarity, bool includeMultiplayer) const {
    std::vector<const CardDef*> out;
    for (const auto& c : cards_.all()) {
        if (!includeMultiplayer && c.multiplayerOnly) continue;
        if (c.cardClass == "Colorless" && c.rarity == rarity) {
            out.push_back(&c);
        }
    }
    return out;
}

std::vector<const RelicDef*> ContentDatabase::relicsByTier(RelicTier tier,
                                                             CharacterClass heroClass,
                                                             bool includeMultiplayer) const {
    const char* clsKey = characterClassKey(heroClass);
    std::vector<const RelicDef*> out;
    for (const auto& r : relics_.all()) {
        if (r.tier != tier) continue;
        if (!includeMultiplayer && r.multiplayerOnly) continue;
        if (r.relicClass != "All" && r.relicClass != clsKey) continue;
        out.push_back(&r);
    }
    return out;
}

} // namespace spire
