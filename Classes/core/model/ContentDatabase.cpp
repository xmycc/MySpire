#include "core/model/ContentDatabase.h"
#include "json/document.h"
#include <algorithm>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#include <filesystem>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

namespace spire {

namespace {

bool parseIntentTypeStr(const std::string& s, IntentType& out) {
    if (s == "Attack")       { out = IntentType::Attack; return true; }
    if (s == "AttackDefend") { out = IntentType::AttackDefend; return true; }
    if (s == "AttackDebuff") { out = IntentType::AttackDebuff; return true; }
    if (s == "AttackBuff")   { out = IntentType::AttackBuff; return true; }
    if (s == "Defend")       { out = IntentType::Defend; return true; }
    if (s == "DefendBuff")   { out = IntentType::DefendBuff; return true; }
    if (s == "Buff")         { out = IntentType::Buff; return true; }
    if (s == "Debuff")       { out = IntentType::Debuff; return true; }
    if (s == "StrongDebuff") { out = IntentType::StrongDebuff; return true; }
    if (s == "Sleep")        { out = IntentType::Sleep; return true; }
    if (s == "Escape")       { out = IntentType::Escape; return true; }
    if (s == "Unknown")      { out = IntentType::Unknown; return true; }
    if (s == "Summon")       { out = IntentType::Summon; return true; }
    if (s == "Stun")         { out = IntentType::Stun; return true; }
    return false;
}

bool parseCardType(const std::string& s, CardType& out) {
    if (s == "Attack") { out = CardType::Attack; return true; }
    if (s == "Skill")  { out = CardType::Skill; return true; }
    if (s == "Power")  { out = CardType::Power; return true; }
    if (s == "Status") { out = CardType::Status; return true; }
    if (s == "Curse")  { out = CardType::Curse; return true; }
    if (s == "Quest")  { out = CardType::Quest; return true; }
    return false;
}

bool parseCardRarity(const std::string& s, CardRarity& out) {
    if (s == "Basic")    { out = CardRarity::Basic; return true; }
    if (s == "Common")   { out = CardRarity::Common; return true; }
    if (s == "Uncommon") { out = CardRarity::Uncommon; return true; }
    if (s == "Rare")     { out = CardRarity::Rare; return true; }
    if (s == "Special")  { out = CardRarity::Special; return true; }
    if (s == "Curse")    { out = CardRarity::Curse; return true; }
    if (s == "Event")    { out = CardRarity::Event; return true; }
    if (s == "Quest")    { out = CardRarity::Quest; return true; }
    if (s == "Token")    { out = CardRarity::Token; return true; }
    if (s == "Ancient")  { out = CardRarity::Ancient; return true; }
    if (s == "Status")   { out = CardRarity::Special; return true; }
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
    if (s == "Ancient")  { out = RelicTier::Ancient; return true; }
    if (s == "Event")    { out = RelicTier::Event; return true; }
    return false;
}

bool parsePotionRarity(const std::string& s, PotionRarity& out) {
    if (s == "Common")   { out = PotionRarity::Common; return true; }
    if (s == "Uncommon") { out = PotionRarity::Uncommon; return true; }
    if (s == "Rare")     { out = PotionRarity::Rare; return true; }
    if (s == "Special")  { out = PotionRarity::Special; return true; }
    return false;
}

std::string joinPath(const std::string& dir, const std::string& file) {
    if (dir.empty()) return file;
    const char back = dir.back();
    if (back == '/' || back == '\\') return dir + file;
    return dir + "/" + file;
}

std::string defaultModsDirFromDataDir(const std::string& dataDir) {
    if (dataDir.empty()) return "";
#ifdef _WIN32
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path p = fs::path(dataDir).lexically_normal();
    if (p.filename().empty()) p = p.parent_path();
    fs::path mods = p.parent_path() / "mods";
    if (fs::exists(mods, ec) && fs::is_directory(mods, ec)) {
        return mods.string();
    }
    return "";
#else
    std::string p = dataDir;
    while (p.size() > 1 && (p.back() == '/' || p.back() == '\\')) p.pop_back();
    const auto slash = p.find_last_of("/\\");
    const std::string parent = (slash == std::string::npos) ? "" : p.substr(0, slash);
    const std::string mods = parent.empty() ? "mods" : (parent + "/mods");
    struct stat st{};
    if (stat(mods.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
        return mods;
    }
    return "";
#endif
}

} // namespace

template <>
struct JsonTraits<std::array<int, 3>> {
    static bool read(const rapidjson::Value& v, std::array<int, 3>& out) {
        if (!v.IsArray() || v.Size() < 3) return false;
        for (rapidjson::SizeType i = 0; i < 3; ++i) {
            if (!v[i].IsInt()) return false;
            out[i] = std::clamp(v[i].GetInt(), 0, 255);
        }
        return true;
    }
};

template <>
struct JsonTraits<CardEffectOp> {
    static bool read(const rapidjson::Value& v, CardEffectOp& out) {
        if (!v.IsObject() || !v.HasMember("op") || !v["op"].IsString()) return false;
        out = CardEffectOp{};
        out.op = v["op"].GetString();
        if (v.HasMember("value") && v["value"].IsInt()) out.value = v["value"].GetInt();
        if (v.HasMember("upgradedValue") && v["upgradedValue"].IsInt()) {
            out.upgradedValue = v["upgradedValue"].GetInt();
        } else {
            out.upgradedValue = out.value;
        }
        if (v.HasMember("hits") && v["hits"].IsInt()) out.hits = std::max(1, v["hits"].GetInt());
        if (v.HasMember("upgradedHits") && v["upgradedHits"].IsInt()) {
            out.upgradedHits = std::max(1, v["upgradedHits"].GetInt());
        } else {
            out.upgradedHits = out.hits;
        }
        if (v.HasMember("param") && v["param"].IsString()) out.param = v["param"].GetString();
        if (v.HasMember("dest") && v["dest"].IsString()) out.dest = v["dest"].GetString();
        if (v.HasMember("useCardStat") && v["useCardStat"].IsBool()) out.useCardStat = v["useCardStat"].GetBool();
        return true;
    }
};

template <>
struct JsonTraits<MonsterStartPowerSpec> {
    static bool read(const rapidjson::Value& v, MonsterStartPowerSpec& out) {
        if (!v.IsObject() || !v.HasMember("power") || !v["power"].IsString()) return false;
        out = MonsterStartPowerSpec{};
        out.power = v["power"].GetString();
        if (v.HasMember("amount") && v["amount"].IsInt()) out.amount = v["amount"].GetInt();
        return true;
    }
};

template <>
struct JsonTraits<MonsterMoveSpec> {
    static bool read(const rapidjson::Value& v, MonsterMoveSpec& out) {
        if (!v.IsObject()) return false;
        out = MonsterMoveSpec{};
        if (v.HasMember("moveId") && v["moveId"].IsInt()) out.moveId = v["moveId"].GetInt();
        if (v.HasMember("name") && v["name"].IsString()) out.name = v["name"].GetString();
        if (v.HasMember("intent") && v["intent"].IsString()) {
            IntentType it{};
            if (!parseIntentTypeStr(v["intent"].GetString(), it)) return false;
            out.intent = it;
        }
        if (v.HasMember("damage") && v["damage"].IsInt()) out.damage = v["damage"].GetInt();
        if (v.HasMember("hits") && v["hits"].IsInt()) out.hits = std::max(0, v["hits"].GetInt());
        if (v.HasMember("block") && v["block"].IsInt()) out.block = v["block"].GetInt();
        if (v.HasMember("debuffPower") && v["debuffPower"].IsString()) out.debuffPower = v["debuffPower"].GetString();
        if (v.HasMember("debuffAmount") && v["debuffAmount"].IsInt()) out.debuffAmount = v["debuffAmount"].GetInt();
        if (v.HasMember("buffPower") && v["buffPower"].IsString()) out.buffPower = v["buffPower"].GetString();
        if (v.HasMember("buffAmount") && v["buffAmount"].IsInt()) out.buffAmount = v["buffAmount"].GetInt();
        if (v.HasMember("statusCardId") && v["statusCardId"].IsString()) out.statusCardId = v["statusCardId"].GetString();
        if (v.HasMember("statusCount") && v["statusCount"].IsInt()) out.statusCount = v["statusCount"].GetInt();
        if (v.HasMember("weight") && v["weight"].IsInt()) out.weight = std::max(1, v["weight"].GetInt());
        if (v.HasMember("maxConsecutive") && v["maxConsecutive"].IsInt()) out.maxConsecutive = std::max(1, v["maxConsecutive"].GetInt());
        if (v.HasMember("buffAllMonsters") && v["buffAllMonsters"].IsBool()) out.buffAllMonsters = v["buffAllMonsters"].GetBool();
        if (v.HasMember("blockAllMonsters") && v["blockAllMonsters"].IsBool()) out.blockAllMonsters = v["blockAllMonsters"].GetBool();
        if (v.HasMember("healAllies") && v["healAllies"].IsInt()) out.healAllies = v["healAllies"].GetInt();
        if (v.HasMember("summonId") && v["summonId"].IsString()) out.summonId = v["summonId"].GetString();
        if (v.HasMember("summonCount") && v["summonCount"].IsInt()) out.summonCount = v["summonCount"].GetInt();
        return true;
    }
};

template <>
struct JsonTraits<PotionEffectSpec> {
    static bool read(const rapidjson::Value& v, PotionEffectSpec& out) {
        if (!v.IsObject() || !v.HasMember("op") || !v["op"].IsString()) return false;
        out = PotionEffectSpec{};
        out.op = v["op"].GetString();
        if (v.HasMember("value") && v["value"].IsInt()) out.value = v["value"].GetInt();
        if (v.HasMember("param") && v["param"].IsString()) out.param = v["param"].GetString();
        return true;
    }
};

template <>
struct JsonTraits<RelicTriggerSpec> {
    static bool read(const rapidjson::Value& v, RelicTriggerSpec& out) {
        if (!v.IsObject() || !v.HasMember("hook") || !v["hook"].IsString() ||
            !v.HasMember("op") || !v["op"].IsString()) {
            return false;
        }
        out = RelicTriggerSpec{};
        out.hook = v["hook"].GetString();
        out.op = v["op"].GetString();
        if (v.HasMember("value") && v["value"].IsInt()) out.value = v["value"].GetInt();
        if (v.HasMember("param") && v["param"].IsString()) out.param = v["param"].GetString();
        if (v.HasMember("triggerTurn") && v["triggerTurn"].IsInt()) out.triggerTurn = v["triggerTurn"].GetInt();
        return true;
    }
};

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
              makeField("upgradedEthereal", &CardDef::upgradedEthereal, false),
              makeField("innate", &CardDef::innate, false),
              makeField("upgradedInnate", &CardDef::upgradedInnate, false),
              makeField("retain", &CardDef::retain, false),
              makeField("upgradedRetain", &CardDef::upgradedRetain, false),
              makeField("xCost", &CardDef::xCost, false),
              makeField("xStarCost", &CardDef::xStarCost, false),
              makeField("sly", &CardDef::sly, false),
              makeField("eternal", &CardDef::eternal, false),
              makeField("shoot", &CardDef::shoot, false),
              makeField("dislodge", &CardDef::dislodge, false),
              makeField("replay", &CardDef::replay, false),
              makeField("upgradedReplay", &CardDef::upgradedReplay, false),
              makeField("noUpgrade", &CardDef::noUpgrade, false),
              makeField("multiplayerOnly", &CardDef::multiplayerOnly, false),
              makeField("hasBeta", &CardDef::hasBeta, false),
              makeEnumField("element", &CardDef::element, parseElementType, false),
              makeField("elementGauge", &CardDef::elementGauge, false),
              makeField("heavyHit", &CardDef::heavyHit, false),
              makeField("enchantmentDefault", &CardDef::enchantmentDefault, false),
              makeField("art", &CardDef::art, false),
              makeField("desc", &CardDef::desc, true),
              makeField("upgradedDesc", &CardDef::upgradedDesc, false),
              makeField("effects", &CardDef::customEffects, false)
          }),
      monsters_(
          [](const MonsterDef& m) { return m.id; },
          {
              makeField("id", &MonsterDef::id, true),
              makeField("name", &MonsterDef::name, true),
              makeEnumField("tier", &MonsterDef::tier, parseMonsterTier, true),
              makeField("minHp", &MonsterDef::minHp, true),
              makeField("maxHp", &MonsterDef::maxHp, true),
              makeField("ascMinHp", &MonsterDef::ascMinHp, false),
              makeField("ascMaxHp", &MonsterDef::ascMaxHp, false),
              makeField("sprite", &MonsterDef::sprite, true),
              makeField("scale", &MonsterDef::scale, false),
              makeField("act", &MonsterDef::act, false),
              makeField("actIds", &MonsterDef::actIds, false),
              makeField("summonId", &MonsterDef::summonId, false),
              makeField("isMinion", &MonsterDef::isMinion, false),
              makeField("isEventOnly", &MonsterDef::isEventOnly, false),
              makeField("tint", &MonsterDef::tint, false),
              makeField("aiMode", &MonsterDef::aiMode, false),
              makeField("startPowers", &MonsterDef::startPowers, false),
              makeField("moves", &MonsterDef::moves, false)
          }),
      relics_(
          [](const RelicDef& r) { return r.id; },
          {
              makeField("id", &RelicDef::id, true),
              makeField("name", &RelicDef::name, true),
              makeEnumField("tier", &RelicDef::tier, parseRelicTier, true),
              makeField("relicClass", &RelicDef::relicClass, false),
              makeField("ancientUpgrade", &RelicDef::ancientUpgrade, false),
              makeField("upgradedFrom", &RelicDef::upgradedFrom, false),
              makeField("multiplayerOnly", &RelicDef::multiplayerOnly, false),
              makeField("singlePlayerOnly", &RelicDef::singlePlayerOnly, false),
              makeField("icon", &RelicDef::icon, true),
              makeField("desc", &RelicDef::desc, true),
              makeField("triggers", &RelicDef::triggers, false)
          }),
      potions_(
          [](const PotionDef& p) { return p.id; },
          {
              makeField("id", &PotionDef::id, true),
              makeField("name", &PotionDef::name, true),
              makeEnumField("rarity", &PotionDef::rarity, parsePotionRarity, true),
              makeField("potionClass", &PotionDef::potionClass, false),
              makeEnumField("target", &PotionDef::target, parseTargetType, true),
              makeField("icon", &PotionDef::icon, true),
              makeField("value", &PotionDef::value, false),
              makeField("desc", &PotionDef::desc, true),
              makeField("effects", &PotionDef::effects, false)
          }),
      powers_(
          [](const PowerDef& p) { return p.id; },
          {
              makeField("id", &PowerDef::id, true),
              makeField("enName", &PowerDef::enName, false),
              makeField("name", &PowerDef::name, true),
              makeField("category", &PowerDef::category, false),
              makeField("isDebuff", &PowerDef::isDebuff, false),
              makeField("stackType", &PowerDef::stackType, false),
              makeField("hook", &PowerDef::hook, false),
              makeField("icon", &PowerDef::icon, false),
              makeField("desc", &PowerDef::desc, false)
          }) {}

bool ContentDatabase::loadFromDirectory(const std::string& dataDir, std::string* outError) {
    dataDir_ = dataDir;
    reader_ = nullptr;
    externalModsDir_.clear();
    loadedMods_.clear();
    if (!cards_.loadFromFile(joinPath(dataDir, "cards.json"), outError)) return false;
    if (!monsters_.loadFromFile(joinPath(dataDir, "monsters.json"), outError)) return false;
    if (!relics_.loadFromFile(joinPath(dataDir, "relics.json"), outError)) return false;
    if (!potions_.loadFromFile(joinPath(dataDir, "potions.json"), outError)) return false;
    if (!loadEventsFile(joinPath(dataDir, "events.json"), outError, false)) return false;

    // Optional STS2 expansion tables (gracefully ignored if absent in minimal test dirs)
    auto readOptFile = [&](const std::string& fileName) -> std::string {
        std::ifstream ifs(joinPath(dataDir, fileName), std::ios::binary);
        if (!ifs) return {};
        std::ostringstream ss;
        ss << ifs.rdbuf();
        return ss.str();
    };
    if (std::string t = readOptFile("powers.json"); !t.empty()) {
        std::string ignored;
        powers_.loadFromJsonString(t, &ignored);
    }
    ancients_.clear();
    if (std::string t = readOptFile("ancients.json"); !t.empty()) {
        std::string ignored;
        loadAncientsJsonString(t, &ignored);
    }
    encounters_.clear();
    if (std::string t = readOptFile("encounters.json"); !t.empty()) {
        std::string ignored;
        loadEncountersJsonString(t, &ignored);
    }
    achievements_.clear();
    if (std::string t = readOptFile("achievements.json"); !t.empty()) {
        std::string ignored;
        loadAchievementsJsonString(t, &ignored);
    }

    const std::string modsDir = defaultModsDirFromDataDir(dataDir);
    if (!modsDir.empty()) {
        std::string modErr;
        loadModsFromDirectory(modsDir, &loadedMods_, &modErr);
    }
    loaded_ = true;
    return true;
}

bool ContentDatabase::loadFromReader(TextReaderFn reader,
                                     const std::string& externalModsDir,
                                     std::string* outError) {
    if (!reader) {
        if (outError) *outError = "ContentDatabase reader callback is null";
        return false;
    }
    reader_ = reader;
    externalModsDir_ = externalModsDir;
    loadedMods_.clear();

    auto loadTable = [&](const std::string& fileName, auto& table) -> bool {
        std::string text;
        if (!reader(fileName, text) || text.empty()) {
            if (outError) *outError = "Cannot read asset: " + fileName;
            return false;
        }
        return table.loadFromJsonString(text, outError);
    };

    if (!loadTable("cards.json", cards_)) return false;
    if (!loadTable("monsters.json", monsters_)) return false;
    if (!loadTable("relics.json", relics_)) return false;
    if (!loadTable("potions.json", potions_)) return false;

    std::string eventsText;
    if (!reader("events.json", eventsText) || eventsText.empty()) {
        if (outError) *outError = "Cannot read asset: events.json";
        return false;
    }
    if (!loadEventsJsonString(eventsText, outError, false)) return false;

    std::string optText;
    if (reader("powers.json", optText) && !optText.empty()) {
        std::string ignored;
        powers_.loadFromJsonString(optText, &ignored);
    }
    ancients_.clear();
    optText.clear();
    if (reader("ancients.json", optText) && !optText.empty()) {
        std::string ignored;
        loadAncientsJsonString(optText, &ignored);
    }
    encounters_.clear();
    optText.clear();
    if (reader("encounters.json", optText) && !optText.empty()) {
        std::string ignored;
        loadEncountersJsonString(optText, &ignored);
    }
    achievements_.clear();
    optText.clear();
    if (reader("achievements.json", optText) && !optText.empty()) {
        std::string ignored;
        loadAchievementsJsonString(optText, &ignored);
    }

    if (!externalModsDir.empty()) {
        std::string modErr;
        loadModsFromDirectory(externalModsDir, &loadedMods_, &modErr);
    }
    loaded_ = true;
    return true;
}

bool ContentDatabase::reload(std::string* outError) {
    if (reader_) {
        auto r = reader_;
        const std::string modsCopy = externalModsDir_;
        return loadFromReader(std::move(r), modsCopy, outError);
    }
    if (dataDir_.empty()) {
        if (outError) *outError = "ContentDatabase dataDir not initialized";
        return false;
    }
    const std::string dirCopy = dataDir_;
    return loadFromDirectory(dirCopy, outError);
}

bool ContentDatabase::loadModFile(const std::string& modJsonPath, std::string* outError) {
    std::ifstream ifs(modJsonPath, std::ios::binary);
    if (!ifs) {
        if (outError) *outError = "Cannot open mod file: " + modJsonPath;
        return false;
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    rapidjson::Document doc;
    doc.Parse(ss.str().c_str());
    if (doc.HasParseError() || !doc.IsObject()) {
        if (outError) *outError = "Invalid mod JSON root object: " + modJsonPath;
        return false;
    }

    if (doc.HasMember("cards")) {
        if (!cards_.loadFromJsonValue(doc["cards"], true, outError)) return false;
    }
    if (doc.HasMember("monsters")) {
        if (!monsters_.loadFromJsonValue(doc["monsters"], true, outError)) return false;
    }
    if (doc.HasMember("relics")) {
        if (!relics_.loadFromJsonValue(doc["relics"], true, outError)) return false;
    }
    if (doc.HasMember("potions")) {
        if (!potions_.loadFromJsonValue(doc["potions"], true, outError)) return false;
    }
    if (doc.HasMember("events") && doc["events"].IsArray()) {
        for (const auto& item : doc["events"].GetArray()) {
            if (!item.IsObject()) continue;
            EventDef ev;
            if (item.HasMember("id") && item["id"].IsString()) ev.id = item["id"].GetString();
            if (item.HasMember("title") && item["title"].IsString()) ev.title = item["title"].GetString();
            if (item.HasMember("body") && item["body"].IsString()) ev.body = item["body"].GetString();
            if (item.HasMember("image") && item["image"].IsString()) ev.image = item["image"].GetString();
            if (item.HasMember("act") && item["act"].IsInt()) ev.act = item["act"].GetInt();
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
            if (!ev.id.empty()) upsertEvent(std::move(ev));
        }
    }
    return true;
}

int ContentDatabase::loadModsFromDirectory(const std::string& modsDir,
                                           std::vector<std::string>* outLoadedMods,
                                           std::string* outError) {
    if (outLoadedMods) outLoadedMods->clear();
    if (modsDir.empty()) return 0;

    std::vector<std::pair<std::string, std::string>> files; // (filename, fullpath)
#ifdef _WIN32
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::exists(modsDir, ec) || !fs::is_directory(modsDir, ec)) {
        return 0;
    }
    for (const auto& entry : fs::directory_iterator(modsDir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        if (entry.path().extension().string() == ".json") {
            files.emplace_back(entry.path().filename().string(), entry.path().string());
        }
    }
#else
    struct stat dirSt{};
    if (stat(modsDir.c_str(), &dirSt) != 0 || !S_ISDIR(dirSt.st_mode)) {
        return 0;
    }
    DIR* dir = opendir(modsDir.c_str());
    if (!dir) return 0;
    while (dirent* ent = readdir(dir)) {
        std::string name(ent->d_name);
        if (name.size() <= 5 || name.compare(name.size() - 5, 5, ".json") != 0) continue;
        const std::string full = joinPath(modsDir, name);
        struct stat st{};
        if (stat(full.c_str(), &st) == 0 && S_ISREG(st.st_mode)) {
            files.emplace_back(std::move(name), full);
        }
    }
    closedir(dir);
#endif
    std::sort(files.begin(), files.end());
    int count = 0;
    for (const auto& item : files) {
        std::string err;
        if (loadModFile(item.second, &err)) {
            ++count;
            if (outLoadedMods) outLoadedMods->push_back(item.first);
        } else if (outError) {
            *outError += err + "\n";
        }
    }
    return count;
}

void ContentDatabase::upsertCard(CardDef def) { cards_.upsert(std::move(def)); }
void ContentDatabase::upsertMonster(MonsterDef def) { monsters_.upsert(std::move(def)); }
void ContentDatabase::upsertRelic(RelicDef def) { relics_.upsert(std::move(def)); }

void ContentDatabase::upsertEvent(EventDef def) {
    for (auto& e : events_) {
        if (e.id == def.id) {
            e = std::move(def);
            return;
        }
    }
    events_.push_back(std::move(def));
}

bool ContentDatabase::loadEventsJsonString(const std::string& jsonText, std::string* outError, bool upsertMode) {
    rapidjson::Document doc;
    doc.Parse(jsonText.c_str());
    if (doc.HasParseError() || !doc.IsArray()) {
        if (outError) *outError = "Invalid events.json array";
        return false;
    }
    if (!upsertMode) {
        events_.clear();
    }
    for (const auto& item : doc.GetArray()) {
        if (!item.IsObject()) continue;
        EventDef ev;
        if (item.HasMember("id") && item["id"].IsString()) ev.id = item["id"].GetString();
        if (item.HasMember("title") && item["title"].IsString()) ev.title = item["title"].GetString();
        if (item.HasMember("body") && item["body"].IsString()) ev.body = item["body"].GetString();
        if (item.HasMember("image") && item["image"].IsString()) ev.image = item["image"].GetString();
        if (item.HasMember("act") && item["act"].IsInt()) ev.act = item["act"].GetInt();
        if (item.HasMember("actIds") && item["actIds"].IsArray()) {
            for (const auto& aid : item["actIds"].GetArray()) {
                if (aid.IsString()) ev.actIds.emplace_back(aid.GetString());
            }
        }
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
        if (upsertMode) {
            upsertEvent(std::move(ev));
        } else {
            events_.push_back(std::move(ev));
        }
    }
    return true;
}

bool ContentDatabase::loadEventsFile(const std::string& path, std::string* outError, bool upsertMode) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        if (outError) *outError = "Cannot open events file: " + path;
        return false;
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return loadEventsJsonString(ss.str(), outError, upsertMode);
}

bool ContentDatabase::loadAncientsJsonString(const std::string& jsonText, std::string* outError) {
    rapidjson::Document doc;
    doc.Parse(jsonText.c_str());
    if (doc.HasParseError() || !doc.IsArray()) {
        if (outError) *outError = "Invalid ancients.json array";
        return false;
    }
    ancients_.clear();
    for (const auto& item : doc.GetArray()) {
        if (!item.IsObject()) continue;
        AncientDef a;
        if (item.HasMember("id") && item["id"].IsString()) a.id = item["id"].GetString();
        if (item.HasMember("enName") && item["enName"].IsString()) a.enName = item["enName"].GetString();
        if (item.HasMember("name") && item["name"].IsString()) a.name = item["name"].GetString();
        if (item.HasMember("subtitle") && item["subtitle"].IsString()) a.subtitle = item["subtitle"].GetString();
        if (item.HasMember("quote") && item["quote"].IsString()) a.quote = item["quote"].GetString();
        if (item.HasMember("fallbackImage") && item["fallbackImage"].IsString()) a.fallbackImage = item["fallbackImage"].GetString();
        if (item.HasMember("acts") && item["acts"].IsArray()) {
            for (const auto& actV : item["acts"].GetArray()) {
                if (actV.IsString()) a.acts.emplace_back(actV.GetString());
            }
        }
        if (item.HasMember("boons") && item["boons"].IsArray()) {
            for (const auto& bV : item["boons"].GetArray()) {
                if (!bV.IsObject()) continue;
                AncientBoonDef b;
                if (bV.HasMember("id") && bV["id"].IsString()) b.id = bV["id"].GetString();
                if (bV.HasMember("relicId") && bV["relicId"].IsString()) b.relicId = bV["relicId"].GetString();
                if (bV.HasMember("label") && bV["label"].IsString()) b.label = bV["label"].GetString();
                if (bV.HasMember("effect") && bV["effect"].IsString()) b.effect = bV["effect"].GetString();
                if (bV.HasMember("cost") && bV["cost"].IsString()) b.cost = bV["cost"].GetString();
                if (bV.HasMember("multiplayerOnly") && bV["multiplayerOnly"].IsBool()) b.multiplayerOnly = bV["multiplayerOnly"].GetBool();
                if (bV.HasMember("singlePlayerOnly") && bV["singlePlayerOnly"].IsBool()) b.singlePlayerOnly = bV["singlePlayerOnly"].GetBool();
                a.boons.push_back(std::move(b));
            }
        }
        if (!a.id.empty()) ancients_.push_back(std::move(a));
    }
    return true;
}

bool ContentDatabase::loadEncountersJsonString(const std::string& jsonText, std::string* outError) {
    rapidjson::Document doc;
    doc.Parse(jsonText.c_str());
    if (doc.HasParseError() || !doc.IsArray()) {
        if (outError) *outError = "Invalid encounters.json array";
        return false;
    }
    encounters_.clear();
    for (const auto& item : doc.GetArray()) {
        if (!item.IsObject()) continue;
        EncounterDef e;
        if (item.HasMember("id") && item["id"].IsString()) e.id = item["id"].GetString();
        if (item.HasMember("actId") && item["actId"].IsString()) e.actId = item["actId"].GetString();
        if (item.HasMember("pool") && item["pool"].IsString()) e.pool = item["pool"].GetString();
        if (item.HasMember("weight") && item["weight"].IsInt()) e.weight = std::max(1, item["weight"].GetInt());
        if (item.HasMember("monsters") && item["monsters"].IsArray()) {
            for (const auto& mV : item["monsters"].GetArray()) {
                if (mV.IsString()) e.monsters.emplace_back(mV.GetString());
            }
        }
        if (!e.id.empty() && !e.monsters.empty()) encounters_.push_back(std::move(e));
    }
    return true;
}

bool ContentDatabase::loadAchievementsJsonString(const std::string& jsonText, std::string* outError) {
    rapidjson::Document doc;
    doc.Parse(jsonText.c_str());
    if (doc.HasParseError() || !doc.IsArray()) {
        if (outError) *outError = "Invalid achievements.json array";
        return false;
    }
    achievements_.clear();
    for (const auto& item : doc.GetArray()) {
        if (!item.IsObject()) continue;
        AchievementDef ac;
        if (item.HasMember("id") && item["id"].IsString()) ac.id = item["id"].GetString();
        if (item.HasMember("enName") && item["enName"].IsString()) ac.enName = item["enName"].GetString();
        if (item.HasMember("title") && item["title"].IsString()) ac.title = item["title"].GetString();
        if (item.HasMember("desc") && item["desc"].IsString()) ac.desc = item["desc"].GetString();
        if (item.HasMember("category") && item["category"].IsString()) ac.category = item["category"].GetString();
        if (item.HasMember("triggerKey") && item["triggerKey"].IsString()) ac.triggerKey = item["triggerKey"].GetString();
        if (item.HasMember("targetValue") && item["targetValue"].IsInt()) ac.targetValue = std::max(1, item["targetValue"].GetInt());
        if (item.HasMember("secret") && item["secret"].IsBool()) ac.secret = item["secret"].GetBool();
        if (!ac.id.empty()) achievements_.push_back(std::move(ac));
    }
    return true;
}

const CardDef* ContentDatabase::findCard(const std::string& id) const { return cards_.find(id); }
const MonsterDef* ContentDatabase::findMonster(const std::string& id) const { return monsters_.find(id); }
const RelicDef* ContentDatabase::findRelic(const std::string& id) const { return relics_.find(id); }
const PotionDef* ContentDatabase::findPotion(const std::string& id) const { return potions_.find(id); }
const PowerDef* ContentDatabase::findPower(const std::string& id) const { return powers_.find(id); }

const EventDef* ContentDatabase::findEvent(const std::string& id) const {
    for (const auto& ev : events_) {
        if (ev.id == id) return &ev;
    }
    return nullptr;
}

const AncientDef* ContentDatabase::findAncient(const std::string& id) const {
    for (const auto& a : ancients_) {
        if (a.id == id) return &a;
    }
    return nullptr;
}

const EncounterDef* ContentDatabase::findEncounter(const std::string& id) const {
    for (const auto& e : encounters_) {
        if (e.id == id) return &e;
    }
    return nullptr;
}

const AchievementDef* ContentDatabase::findAchievement(const std::string& id) const {
    for (const auto& a : achievements_) {
        if (a.id == id) return &a;
    }
    return nullptr;
}

std::vector<const EncounterDef*> ContentDatabase::encountersByActAndPool(ActId actId, const std::string& pool) const {
    const std::string key = actIdKey(actId);
    std::vector<const EncounterDef*> out;
    for (const auto& e : encounters_) {
        if (e.actId == key && e.pool == pool) out.push_back(&e);
    }
    return out;
}

std::vector<const AncientDef*> ContentDatabase::ancientsForAct(ActId actId) const {
    const std::string key = actIdKey(actId);
    std::vector<const AncientDef*> out;
    for (const auto& a : ancients_) {
        if (std::find(a.acts.begin(), a.acts.end(), key) != a.acts.end()) {
            out.push_back(&a);
        }
    }
    return out;
}

std::vector<const EventDef*> ContentDatabase::eventsForAct(ActId actId) const {
    const std::string key = actIdKey(actId);
    const int actNum = actNumberForActId(actId);
    std::vector<const EventDef*> out;
    for (const auto& ev : events_) {
        if (!ev.actIds.empty()) {
            if (std::find(ev.actIds.begin(), ev.actIds.end(), key) != ev.actIds.end()) {
                out.push_back(&ev);
            }
        } else if (ev.act == 0 || ev.act == actNum) {
            out.push_back(&ev);
        }
    }
    return out;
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

std::string ContentDatabase::contentFingerprint() const {
    auto hashU64 = [](std::uint64_t h, std::uint64_t v) noexcept {
        for (int i = 0; i < 8; ++i) {
            h ^= ((v >> (i * 8)) & 0xFFULL);
            h *= 1099511628211ULL;
        }
        return h;
    };
    auto hashStr = [](std::uint64_t h, const std::string& s) noexcept {
        for (unsigned char c : s) {
            h ^= static_cast<std::uint64_t>(c);
            h *= 1099511628211ULL;
        }
        h ^= 0xFFULL;
        h *= 1099511628211ULL;
        return h;
    };

    std::uint64_t h = 14695981039346656037ULL;

    std::vector<const CardDef*> sortedCards;
    sortedCards.reserve(cards_.all().size());
    for (const auto& c : cards_.all()) sortedCards.push_back(&c);
    std::sort(sortedCards.begin(), sortedCards.end(), [](const CardDef* a, const CardDef* b) { return a->id < b->id; });
    h = hashU64(h, sortedCards.size());
    for (const CardDef* c : sortedCards) {
        h = hashStr(h, c->id);
        h = hashStr(h, c->cardClass);
        h = hashU64(h, static_cast<std::uint64_t>(c->type));
        h = hashU64(h, static_cast<std::uint64_t>(c->rarity));
        h = hashU64(h, static_cast<std::uint64_t>(c->target));
        h = hashU64(h, static_cast<std::uint64_t>(c->cost));
        h = hashU64(h, static_cast<std::uint64_t>(c->upgradedCost));
        h = hashU64(h, static_cast<std::uint64_t>(c->damage));
        h = hashU64(h, static_cast<std::uint64_t>(c->upgradedDamage));
        h = hashU64(h, static_cast<std::uint64_t>(c->block));
        h = hashU64(h, static_cast<std::uint64_t>(c->upgradedBlock));
        h = hashU64(h, static_cast<std::uint64_t>(c->magic));
        h = hashU64(h, static_cast<std::uint64_t>(c->upgradedMagic));
        h = hashU64(h, (c->xCost ? 1ULL : 0ULL) | (c->multiplayerOnly ? 2ULL : 0ULL) | (c->exhaust ? 4ULL : 0ULL) |
                       (c->sly ? 8ULL : 0ULL) | (c->eternal ? 16ULL : 0ULL) | (c->shoot ? 32ULL : 0ULL) |
                       (c->dislodge ? 64ULL : 0ULL));
    }

    std::vector<const MonsterDef*> sortedMonsters;
    sortedMonsters.reserve(monsters_.all().size());
    for (const auto& m : monsters_.all()) sortedMonsters.push_back(&m);
    std::sort(sortedMonsters.begin(), sortedMonsters.end(), [](const MonsterDef* a, const MonsterDef* b) { return a->id < b->id; });
    h = hashU64(h, sortedMonsters.size());
    for (const MonsterDef* m : sortedMonsters) {
        h = hashStr(h, m->id);
        h = hashU64(h, static_cast<std::uint64_t>(m->tier));
        h = hashU64(h, static_cast<std::uint64_t>(m->minHp));
        h = hashU64(h, static_cast<std::uint64_t>(m->maxHp));
        h = hashU64(h, static_cast<std::uint64_t>(m->act));
    }

    std::vector<const RelicDef*> sortedRelics;
    sortedRelics.reserve(relics_.all().size());
    for (const auto& r : relics_.all()) sortedRelics.push_back(&r);
    std::sort(sortedRelics.begin(), sortedRelics.end(), [](const RelicDef* a, const RelicDef* b) { return a->id < b->id; });
    h = hashU64(h, sortedRelics.size());
    for (const RelicDef* r : sortedRelics) {
        h = hashStr(h, r->id);
        h = hashStr(h, r->relicClass);
        h = hashU64(h, static_cast<std::uint64_t>(r->tier));
        h = hashU64(h, r->multiplayerOnly ? 1ULL : 0ULL);
    }

    std::vector<const PotionDef*> sortedPotions;
    sortedPotions.reserve(potions_.all().size());
    for (const auto& p : potions_.all()) sortedPotions.push_back(&p);
    std::sort(sortedPotions.begin(), sortedPotions.end(), [](const PotionDef* a, const PotionDef* b) { return a->id < b->id; });
    h = hashU64(h, sortedPotions.size());
    for (const PotionDef* p : sortedPotions) {
        h = hashStr(h, p->id);
        h = hashU64(h, static_cast<std::uint64_t>(p->rarity));
        h = hashU64(h, static_cast<std::uint64_t>(p->target));
        h = hashU64(h, static_cast<std::uint64_t>(p->value));
    }

    std::vector<const EventDef*> sortedEvents;
    sortedEvents.reserve(events_.size());
    for (const auto& e : events_) sortedEvents.push_back(&e);
    std::sort(sortedEvents.begin(), sortedEvents.end(), [](const EventDef* a, const EventDef* b) { return a->id < b->id; });
    h = hashU64(h, sortedEvents.size());
    for (const EventDef* e : sortedEvents) {
        h = hashStr(h, e->id);
        h = hashU64(h, static_cast<std::uint64_t>(e->act));
        h = hashU64(h, e->choices.size());
        for (const auto& ch : e->choices) {
            h = hashStr(h, ch.id);
            h = hashStr(h, ch.effect);
            h = hashU64(h, static_cast<std::uint64_t>(ch.minGold));
        }
    }

    h = hashU64(h, powers_.all().size());
    h = hashU64(h, ancients_.size());
    h = hashU64(h, encounters_.size());
    h = hashU64(h, achievements_.size());

    static const char kHex[] = "0123456789abcdef";
    std::string out(16, '0');
    for (int i = 15; i >= 0; --i) {
        out[static_cast<std::size_t>(i)] = kHex[h & 0xFULL];
        h >>= 4;
    }
    return out;
}

} // namespace spire
