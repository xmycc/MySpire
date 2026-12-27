#include "core/model/DeveloperApi.h"
#include "core/model/CombatActions.h"
#include "core/model/CombatEngine.h"
#include <algorithm>
#include <cctype>
#include <sstream>
#include <unordered_map>

namespace spire {

namespace {

std::unordered_map<std::string, CustomCardEffectFn>& cardEffectMap() {
    static std::unordered_map<std::string, CustomCardEffectFn> m;
    return m;
}

std::unordered_map<std::string, CustomRelicHooks>& relicHookMap() {
    static std::unordered_map<std::string, CustomRelicHooks> m;
    return m;
}

struct PowerMapEntry {
    const char* name;
    PowerId id;
};

constexpr PowerMapEntry kPowerTable[] = {
    {"Strength", PowerId::Strength},
    {"Dexterity", PowerId::Dexterity},
    {"Vulnerable", PowerId::Vulnerable},
    {"Weak", PowerId::Weak},
    {"Frail", PowerId::Frail},
    {"Ritual", PowerId::Ritual},
    {"Enrage", PowerId::Enrage},
    {"Metallicize", PowerId::Metallicize},
    {"Barricade", PowerId::Barricade},
    {"DemonForm", PowerId::DemonForm},
    {"SharpHide", PowerId::SharpHide},
    {"CurlUp", PowerId::CurlUp},
    {"Artifact", PowerId::Artifact},
    {"FlameBarrier", PowerId::FlameBarrier},
    {"FeelNoPain", PowerId::FeelNoPain},
    {"Combust", PowerId::Combust},
    {"DarkEmbrace", PowerId::DarkEmbrace},
    {"LoseStrengthEot", PowerId::LoseStrengthEot},
    {"NoDraw", PowerId::NoDraw},
    {"SporeCloud", PowerId::SporeCloud},
    {"ModeShift", PowerId::ModeShift},
    {"Sleeping", PowerId::Sleeping},
    {"Poison", PowerId::Poison},
    {"Accuracy", PowerId::Accuracy},
    {"NoxiousFumes", PowerId::NoxiousFumes},
    {"InfiniteBlades", PowerId::InfiniteBlades},
    {"Blur", PowerId::Blur},
    {"NextTurnBlock", PowerId::NextTurnBlock},
    {"NextTurnEnergy", PowerId::NextTurnEnergy},
    {"NextTurnDraw", PowerId::NextTurnDraw},
    {"AfterImage", PowerId::AfterImage},
    {"ThousandCuts", PowerId::ThousandCuts},
    {"Envenom", PowerId::Envenom},
    {"GainStrengthEot", PowerId::GainStrengthEot},
    {"Doom", PowerId::Doom},
    {"Thorns", PowerId::Thorns},
    {"Plow", PowerId::Plow},
    {"Ringing", PowerId::Ringing},
    {"SteamEruption", PowerId::SteamEruption},
    {"Reanimate", PowerId::Reanimate},
    {"ChildOfStars", PowerId::ChildOfStars},
    {"SeekingEdge", PowerId::SeekingEdge},
    {"Haunt", PowerId::Haunt},
    {"LichForm", PowerId::LichForm},
    {"Furnace", PowerId::Furnace},
    {"Genesis", PowerId::Genesis},
    {"NextTurnStars", PowerId::NextTurnStars},
    {"SadisticNature", PowerId::SadisticNature},
    {"StarEmperor", PowerId::StarEmperor},
    {"Tank", PowerId::Tank},
    {"BeaconOfHope", PowerId::BeaconOfHope},
    {"Flanking", PowerId::Flanking},
    {"PlatedArmor", PowerId::PlatedArmor},
    {"Curiosity", PowerId::Curiosity},
    {"TimeWarp", PowerId::TimeWarp},
    {"Unawakened", PowerId::Unawakened},
    {"Fading", PowerId::Fading},
    {"Explosive", PowerId::Explosive},
    {"Hex", PowerId::Hex},
    {"Intangible", PowerId::Intangible},
    {"Focus", PowerId::Focus},
    {"Aim", PowerId::Aim},
    {"Impaled", PowerId::Impaled},
    {"Vigor", PowerId::Vigor},
    {"Buffer", PowerId::Buffer},
    {"EchoForm", PowerId::EchoForm},
    {"CreativeAI", PowerId::CreativeAI},
    {"Electrodynamics", PowerId::Electrodynamics},
    {"StaticDischarge", PowerId::StaticDischarge},
    {"Loop", PowerId::Loop},
    {"Storm", PowerId::Storm},
    {"Heatsinks", PowerId::Heatsinks},
    {"HelloWorld", PowerId::HelloWorld},
    {"MachineLearning", PowerId::MachineLearning},
    {"BiasedCognition", PowerId::BiasedCognition},
    {"LockOn", PowerId::LockOn},
    {"Plating", PowerId::Plating},
    {"ElemPyro", PowerId::ElemPyro},
    {"ElemHydro", PowerId::ElemHydro},
    {"ElemCryo", PowerId::ElemCryo},
    {"ElemElectro", PowerId::ElemElectro},
    {"ElemDendro", PowerId::ElemDendro},
    {"ElemQuicken", PowerId::ElemQuicken},
    {"ElemFrozen", PowerId::ElemFrozen},
    {"ElemBurning", PowerId::ElemBurning},
    {"ElemFreezeImmune", PowerId::ElemFreezeImmune},
    {"ElementalMastery", PowerId::ElementalMastery},
    {"LumineSwirlVuln", PowerId::LumineSwirlVuln},
    {"LumineDoubleSwirl", PowerId::LumineDoubleSwirl},
    {"LumineGeoFortify", PowerId::LumineGeoFortify},
    {"LumineElectroBurst", PowerId::LumineElectroBurst},
    {"LumineResoundingThunder", PowerId::LumineResoundingThunder},
    {"LumineDendroMastery", PowerId::LumineDendroMastery},
    {"LuminePyroThreshold", PowerId::LuminePyroThreshold},
    {"LuminePyroRefund", PowerId::LuminePyroRefund},
    {"LumineCryoMastery", PowerId::LumineCryoMastery},
    {"LumineReactionBlock", PowerId::LumineReactionBlock},
    {"LumineLotusLamp", PowerId::LumineLotusLamp},
    {"LuminePyroInfusion", PowerId::LuminePyroInfusion},
    {"LumineRockRetain", PowerId::LumineRockRetain},
    {"LuminePureLotus", PowerId::LuminePureLotus},
    {"LuminePrimordialPower", PowerId::LuminePrimordialPower},
    {"LumineStarResonance", PowerId::LumineStarResonance},
    {"LumineDoubleElem", PowerId::LumineDoubleElem}
};

PileDestination parseDest(const std::string& s) {
    if (s == "Hand") return PileDestination::Hand;
    if (s == "DrawTop") return PileDestination::DrawTop;
    if (s == "DrawRandom") return PileDestination::DrawRandom;
    return PileDestination::Discard;
}

} // namespace

void CardEffectRegistry::registerEffect(const std::string& cardId, CustomCardEffectFn fn) {
    cardEffectMap()[cardId] = std::move(fn);
}

void CardEffectRegistry::unregisterEffect(const std::string& cardId) {
    cardEffectMap().erase(cardId);
}

CustomCardEffectFn CardEffectRegistry::findEffect(const std::string& cardId) {
    auto& m = cardEffectMap();
    auto it = m.find(cardId);
    return (it == m.end()) ? CustomCardEffectFn{} : it->second;
}

void CardEffectRegistry::clear() {
    cardEffectMap().clear();
}

void RelicHookRegistry::registerHooks(const std::string& relicId, CustomRelicHooks hooks) {
    relicHookMap()[relicId] = std::move(hooks);
}

void RelicHookRegistry::unregisterHooks(const std::string& relicId) {
    relicHookMap().erase(relicId);
}

const CustomRelicHooks* RelicHookRegistry::findHooks(const std::string& relicId) {
    auto& m = relicHookMap();
    auto it = m.find(relicId);
    return (it == m.end()) ? nullptr : &it->second;
}

void RelicHookRegistry::clear() {
    relicHookMap().clear();
}

bool DeveloperApi::parsePowerId(const std::string& name, PowerId& out) {
    for (const auto& entry : kPowerTable) {
        if (name == entry.name) {
            out = entry.id;
            return true;
        }
    }
    return false;
}

bool DeveloperApi::parsePowerIdFlexible(const std::string& raw, PowerId& out) {
    if (parsePowerId(raw, out)) return true;
    auto norm = [](const std::string& s) {
        std::string r;
        r.reserve(s.size());
        for (char ch : s) {
            if (ch == '_' || ch == '-' || ch == ' ') continue;
            r.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
        }
        return r;
    };
    const std::string key = norm(raw);
    if (key.empty()) return false;
    for (const auto& entry : kPowerTable) {
        if (key == norm(entry.name)) {
            out = entry.id;
            return true;
        }
    }
    struct AliasEntry { const char* alias; PowerId id; };
    static constexpr AliasEntry kAliases[] = {
        {"str", PowerId::Strength},
        {"dex", PowerId::Dexterity},
        {"vuln", PowerId::Vulnerable},
        {"vul", PowerId::Vulnerable},
        {"wk", PowerId::Weak},
        {"frl", PowerId::Frail},
        {"psn", PowerId::Poison},
        {"art", PowerId::Artifact},
        {"thn", PowerId::Thorns},
        {"int", PowerId::Intangible},
        {"rit", PowerId::Ritual},
        {"bar", PowerId::Barricade},
        {"met", PowerId::Metallicize},
        {"foc", PowerId::Focus},
        {"buf", PowerId::Buffer},
        {"dm", PowerId::Doom},
        {"pl", PowerId::Plating},
        {"pa", PowerId::PlatedArmor},
        {"enr", PowerId::Enrage},
        {"cur", PowerId::Curiosity},
        {"slp", PowerId::Sleeping},
        {"tw", PowerId::TimeWarp},
        {"losestr", PowerId::LoseStrengthEot},
        {"losestrength", PowerId::LoseStrengthEot},
        {"gainstr", PowerId::GainStrengthEot},
        {"gainstrength", PowerId::GainStrengthEot},
        {"ntb", PowerId::NextTurnBlock},
        {"nte", PowerId::NextTurnEnergy},
        {"ntd", PowerId::NextTurnDraw},
        {"nts", PowerId::NextTurnStars},
    };
    for (const auto& al : kAliases) {
        if (key == al.alias) {
            out = al.id;
            return true;
        }
    }
    return false;
}

std::string DeveloperApi::powerIdKey(PowerId id) {
    for (const auto& entry : kPowerTable) {
        if (entry.id == id) return entry.name;
    }
    return "Strength";
}

bool DeveloperApi::parseIntentType(const std::string& name, IntentType& out) {
    if (name == "Attack")       { out = IntentType::Attack; return true; }
    if (name == "AttackDefend") { out = IntentType::AttackDefend; return true; }
    if (name == "AttackDebuff") { out = IntentType::AttackDebuff; return true; }
    if (name == "AttackBuff")   { out = IntentType::AttackBuff; return true; }
    if (name == "Defend")       { out = IntentType::Defend; return true; }
    if (name == "DefendBuff")   { out = IntentType::DefendBuff; return true; }
    if (name == "Buff")         { out = IntentType::Buff; return true; }
    if (name == "Debuff")       { out = IntentType::Debuff; return true; }
    if (name == "StrongDebuff") { out = IntentType::StrongDebuff; return true; }
    if (name == "Sleep")        { out = IntentType::Sleep; return true; }
    if (name == "Escape")       { out = IntentType::Escape; return true; }
    if (name == "Unknown")      { out = IntentType::Unknown; return true; }
    if (name == "Summon")       { out = IntentType::Summon; return true; }
    if (name == "Stun")         { out = IntentType::Stun; return true; }
    return false;
}

bool DeveloperApi::reloadContentAndMods(std::string* outSummary) {
    auto& db = ContentDatabase::instance();
    std::string err;
    if (!db.reload(&err)) {
        if (outSummary) *outSummary = "重载失败: " + err;
        return false;
    }
    if (outSummary) {
        std::ostringstream ss;
        ss << "重载完成：卡牌 " << db.allCards().size()
           << " · 怪物 " << db.allMonsters().size()
           << " · 遗物 " << db.allRelics().size()
           << " · Mod " << db.loadedModNames().size() << " 个";
        *outSummary = ss.str();
    }
    return true;
}

void DeveloperApi::registerCustomCard(CardDef def, CustomCardEffectFn effectFn) {
    const std::string id = def.id;
    ContentDatabase::instance().upsertCard(std::move(def));
    if (effectFn) {
        CardEffectRegistry::registerEffect(id, std::move(effectFn));
    }
}

void DeveloperApi::registerCustomMonster(MonsterDef def,
                                         std::function<std::unique_ptr<IMonsterAI>()> aiFactory) {
    const std::string id = def.id;
    ContentDatabase::instance().upsertMonster(std::move(def));
    if (aiFactory) {
        MonsterAIRegistry::registerCustomAI(id, std::move(aiFactory));
    }
}

void DeveloperApi::registerCustomRelic(RelicDef def, CustomRelicHooks hooks) {
    const std::string id = def.id;
    ContentDatabase::instance().upsertRelic(std::move(def));
    RelicHookRegistry::registerHooks(id, std::move(hooks));
}

bool DeveloperApi::executeDeclarativeCardEffects(CombatEngine& engine,
                                                 const CardInstance& card,
                                                 PlayerId actorId,
                                                 MonsterInstanceId target,
                                                 PlayerId targetAlly,
                                                 int xValue) {
    const auto* def = card.def();
    if (!def || def->customEffects.empty()) return false;

    const Player* actor = engine.findPlayer(actorId);
    const PlayerId resolvedAlly = targetAlly.isValid() ? targetAlly : actorId;

    for (const auto& ef : def->customEffects) {
        int val = card.upgraded ? ef.upgradedValue : ef.value;
        int hits = card.upgraded ? ef.upgradedHits : ef.hits;
        if (ef.useCardStat) {
            if (ef.op == "damage" || ef.op == "damage_all" || ef.op == "damage_random") {
                val = card.baseDamage();
            } else if (ef.op == "block") {
                val = card.baseBlock();
            } else {
                val = card.magic();
            }
        }
        if (card.isXCost() && ef.op != "apply_power_target" && ef.op != "apply_power_self") {
            hits = std::max(0, xValue) * std::max(1, hits);
        }

        if (ef.op == "damage") {
            const int dmg = engine.previewDamageFor(actorId, card, engine.findMonster(target));
            for (int h = 0; h < std::max(1, hits); ++h) {
                engine.actions().emplaceBottom<DamageAction>(
                    target, ef.useCardStat ? dmg : val, DamageType::Normal,
                    ef.useCardStat, false, MonsterInstanceId::invalid(), actorId);
            }
        } else if (ef.op == "damage_all") {
            for (int h = 0; h < std::max(1, hits); ++h) {
                engine.actions().emplaceBottom<DamageAllEnemiesAction>(
                    val, false, false, DamageType::Normal, actorId);
            }
        } else if (ef.op == "damage_random") {
            for (int h = 0; h < std::max(1, hits); ++h) {
                engine.actions().emplaceBottom<RandomEnemyDamageAction>(val, actorId);
            }
        } else if (ef.op == "block") {
            if (!(ef.useCardStat && card.baseBlock() > 0 && resolvedAlly == actorId)) {
                const int blk = ef.useCardStat ? engine.previewBlockFor(actorId, card) : val;
                if (blk > 0) {
                    engine.actions().emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), blk, resolvedAlly);
                }
            }
        } else if (ef.op == "draw") {
            engine.actions().emplaceBottom<DrawCardsAction>(val, actorId);
        } else if (ef.op == "gain_energy") {
            engine.actions().emplaceBottom<GainEnergyAction>(val, actorId);
        } else if (ef.op == "gain_stars") {
            engine.actions().emplaceBottom<GainStarsAction>(val, actorId);
        } else if (ef.op == "heal") {
            engine.actions().emplaceBottom<HealAction>(true, MonsterInstanceId::invalid(), val, resolvedAlly);
        } else if (ef.op == "summon_osty") {
            engine.actions().emplaceBottom<SummonOstyAction>(val, resolvedAlly);
        } else if (ef.op == "forge") {
            engine.actions().emplaceBottom<ForgeAction>(val, actorId);
        } else if (ef.op == "add_temp_card" || ef.op == "add_card") {
            if (!ef.param.empty()) {
                const int cnt = std::max(1, val > 0 ? val : hits);
                engine.actions().emplaceBottom<AddTempCardAction>(
                    ef.param, parseDest(ef.dest), false, cnt, actorId);
            }
        } else if (ef.op == "lose_hp") {
            engine.actions().emplaceBottom<DamageAction>(
                MonsterInstanceId::invalid(), val, DamageType::HpLoss, true, true, MonsterInstanceId::invalid(), actorId);
        } else if (ef.op == "discard_random" || ef.op == "discard_hand") {
            engine.actions().emplaceBottom<DiscardRandomHandAction>(std::max(1, val), actorId);
        } else if (ef.op == "exhaust_random" || ef.op == "exhaust_hand") {
            engine.actions().emplaceBottom<ExhaustRandomHandAction>(std::max(1, val), actorId);
        } else if (ef.op == "upgrade_hand") {
            engine.actions().emplaceBottom<UpgradeHandAction>(val != 0 || card.upgraded, actorId);
        } else if (ef.op == "channel_orb") {
            OrbType ot = OrbType::Lightning;
            parseOrbType(ef.param, ot);
            const int cnt = std::max(1, val > 0 ? val : 1);
            for (int i = 0; i < cnt; ++i) {
                engine.actions().emplaceBottom<ChannelOrbAction>(ot, actorId);
            }
        } else if (ef.op == "evoke_orb") {
            engine.actions().emplaceBottom<EvokeOrbAction>(std::max(1, val > 0 ? val : 1), actorId);
        } else if (ef.op == "add_orb_slot") {
            engine.actions().emplaceBottom<AddOrbSlotAction>(val > 0 ? val : 1, actorId);
        } else if (ef.op == "shoot_arrow") {
            const int dmg = ef.useCardStat ? card.baseDamage() : val;
            engine.actions().emplaceBottom<ShootArrowAction>(target, std::max(0, dmg), actorId);
        } else if (ef.op == "dislodge_arrow") {
            engine.actions().emplaceBottom<DislodgeArrowsAction>(target, actorId);
        } else if (ef.op == "gain_arrow") {
            engine.actions().emplaceBottom<GainArrowAction>(val > 0 ? val : 1, actorId);
        } else if (ef.op == "gain_gold") {
            engine.actions().emplaceBottom<GainGoldAction>(val, actorId);
        } else if (ef.op == "osty_attack") {
            const int ostyBonus = actor ? actor->ostyHp : 0;
            engine.actions().emplaceBottom<DamageAction>(
                target, std::max(0, val + ostyBonus), DamageType::Normal, false, false, MonsterInstanceId::invalid(), actorId);
        } else if (ef.op == "scry_top" || ef.op == "enchant_card") {
            // Safe placeholder dispatch until dedicated overlay selection
            if (ef.op == "scry_top" && val > 0) {
                engine.actions().emplaceBottom<DrawCardsAction>(std::min(1, val), actorId);
            }
        } else if (ef.op == "apply_power_self" || ef.op == "apply_self_power") {
            PowerId pid{};
            if (parsePowerId(ef.param, pid)) {
                engine.actions().emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), pid, val, false, resolvedAlly);
            } else if (!ef.param.empty()) {
                engine.actions().emplaceBottom<ApplyCustomPowerAction>(true, MonsterInstanceId::invalid(), ef.param, val, false, resolvedAlly);
            }
        } else if (ef.op == "apply_power_target" || ef.op == "apply_power") {
            PowerId pid{};
            if (parsePowerId(ef.param, pid)) {
                if (pid == PowerId::Poison) {
                    engine.actions().emplaceBottom<ApplyPoisonAction>(target, val, false, actorId);
                } else {
                    engine.actions().emplaceBottom<ApplyPowerAction>(false, target, pid, val, false, actorId);
                }
            } else if (!ef.param.empty()) {
                engine.actions().emplaceBottom<ApplyCustomPowerAction>(false, target, ef.param, val, true, actorId);
            }
        } else if (ef.op == "apply_power_all") {
            PowerId pid{};
            if (parsePowerId(ef.param, pid)) {
                for (const auto& m : engine.monsters()) {
                    if (!m.isAlive()) continue;
                    if (pid == PowerId::Poison) {
                        engine.actions().emplaceBottom<ApplyPoisonAction>(m.uid, val, false, actorId);
                    } else {
                        engine.actions().emplaceBottom<ApplyPowerAction>(false, m.uid, pid, val, false, actorId);
                    }
                }
            } else if (!ef.param.empty()) {
                for (const auto& m : engine.monsters()) {
                    if (!m.isAlive()) continue;
                    engine.actions().emplaceBottom<ApplyCustomPowerAction>(false, m.uid, ef.param, val, true, actorId);
                }
            }
        }
    }
    (void)actor;
    return true;
}

void DeveloperApi::executeDeclarativeRelicTriggers(const RelicDef& def,
                                                 const std::string& hookName,
                                                 CombatEngine* engine,
                                                 Player& player,
                                                 int turnNumber) {
    for (const auto& tr : def.triggers) {
        if (tr.hook != hookName) continue;
        if (tr.hook == "onTurnStart" && tr.triggerTurn > 0 && tr.triggerTurn != turnNumber) continue;

        if (hookName == "onObtain") {
            if (tr.op == "increase_max_hp" && tr.value > 0) {
                player.increaseMaxHp(tr.value);
            } else if (tr.op == "gain_gold" && tr.value != 0) {
                player.gold = std::max(0, player.gold + tr.value);
            } else if (tr.op == "heal" && tr.value > 0) {
                player.heal(tr.value);
            }
            continue;
        }

        if (!engine) continue;
        if (hookName == "onVictory") {
            if (tr.op == "heal" && tr.value > 0) {
                const int h = player.heal(tr.value);
                if (h > 0) engine->bus().publish(HealedEvent{true, MonsterInstanceId::invalid(), h, player.uid});
            }
            engine->bus().publish(RelicTriggeredEvent{def.id, player.uid});
            continue;
        }

        if (tr.op == "block" && tr.value > 0) {
            engine->actions().emplaceBottom<GainBlockAction>(true, MonsterInstanceId::invalid(), tr.value, player.uid);
        } else if (tr.op == "draw" && tr.value > 0) {
            engine->actions().emplaceBottom<DrawCardsAction>(tr.value, player.uid);
        } else if (tr.op == "gain_energy" && tr.value != 0) {
            engine->actions().emplaceBottom<GainEnergyAction>(tr.value, player.uid);
        } else if (tr.op == "gain_stars" && tr.value != 0) {
            engine->actions().emplaceBottom<GainStarsAction>(tr.value, player.uid);
        } else if (tr.op == "heal" && tr.value > 0) {
            engine->actions().emplaceBottom<HealAction>(true, MonsterInstanceId::invalid(), tr.value, player.uid);
        } else if (tr.op == "summon_osty" && tr.value > 0) {
            engine->actions().emplaceBottom<SummonOstyAction>(tr.value, player.uid);
        } else if (tr.op == "forge" && tr.value > 0) {
            engine->actions().emplaceBottom<ForgeAction>(tr.value, player.uid);
        } else if (tr.op == "apply_power_self") {
            PowerId pid{};
            if (parsePowerId(tr.param, pid)) {
                engine->actions().emplaceBottom<ApplyPowerAction>(true, MonsterInstanceId::invalid(), pid, tr.value, false, player.uid);
            } else if (!tr.param.empty()) {
                engine->actions().emplaceBottom<ApplyCustomPowerAction>(true, MonsterInstanceId::invalid(), tr.param, tr.value, false, player.uid);
            }
        } else if (tr.op == "channel_orb") {
            OrbType ot = OrbType::Lightning;
            parseOrbType(tr.param, ot);
            const int cnt = std::max(1, tr.value > 0 ? tr.value : 1);
            for (int i = 0; i < cnt; ++i) {
                engine->actions().emplaceBottom<ChannelOrbAction>(ot, player.uid);
            }
        } else if (tr.op == "evoke_orb") {
            engine->actions().emplaceBottom<EvokeOrbAction>(std::max(1, tr.value > 0 ? tr.value : 1), player.uid);
        } else if (tr.op == "add_orb_slot") {
            engine->actions().emplaceBottom<AddOrbSlotAction>(tr.value > 0 ? tr.value : 1, player.uid);
        } else if (tr.op == "gain_arrow") {
            engine->actions().emplaceBottom<GainArrowAction>(tr.value > 0 ? tr.value : 1, player.uid);
        } else if (tr.op == "gain_gold") {
            engine->actions().emplaceBottom<GainGoldAction>(tr.value, player.uid);
        } else if (tr.op == "apply_power_all") {
            PowerId pid{};
            if (parsePowerId(tr.param, pid)) {
                for (const auto& m : engine->monsters()) {
                    if (!m.isAlive()) continue;
                    if (pid == PowerId::Poison) {
                        engine->actions().emplaceBottom<ApplyPoisonAction>(m.uid, tr.value, false, player.uid);
                    } else {
                        engine->actions().emplaceBottom<ApplyPowerAction>(false, m.uid, pid, tr.value, false, player.uid);
                    }
                }
            }
        } else if (tr.op == "damage_all" && tr.value > 0) {
            engine->actions().emplaceBottom<DamageAllEnemiesAction>(tr.value, false, true, DamageType::Thorns, player.uid);
        } else if (tr.op == "add_temp_card" && !tr.param.empty()) {
            engine->actions().emplaceBottom<AddTempCardAction>(tr.param, PileDestination::Hand, false, std::max(1, tr.value), player.uid);
        }
        engine->bus().publish(RelicTriggeredEvent{def.id, player.uid});
    }
}

} // namespace spire
