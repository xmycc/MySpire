#include "core/model/SaveManager.h"
#include "json/document.h"
#include "json/prettywriter.h"
#include "json/stringbuffer.h"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace spire {

namespace {

const char* runPhaseNameCn(RunPhase phase) noexcept {
    switch (phase) {
        case RunPhase::NeowBlessing:     return "涅奥的赐福";
        case RunPhase::MapScreen:        return "行进地图";
        case RunPhase::InCombat:         return "战斗中";
        case RunPhase::PostCombatReward: return "战利品界面";
        case RunPhase::RestSite:         return "篝火营地";
        case RunPhase::ShopScreen:       return "神秘商店";
        case RunPhase::TreasureRoom:     return "古代宝箱";
        case RunPhase::EventRoom:        return "未知事件";
        case RunPhase::Victory:          return "已胜利";
        case RunPhase::Defeat:           return "已阵亡";
        case RunPhase::MainMenu:         break;
    }
    return "冒险中";
}

void writeRngSnapshot(rapidjson::PrettyWriter<rapidjson::StringBuffer>& w, const ScopedRngSnapshot& snap) {
    w.Key("rngStreams");
    w.StartArray();
    for (std::size_t i = 0; i < snap.streams.size(); ++i) {
        w.StartObject();
        w.Key("s");
        w.StartArray();
        for (int k = 0; k < 4; ++k) {
            w.Uint64(snap.streams[i].state[k]);
        }
        w.EndArray();
        w.Key("c");
        w.Uint64(snap.streams[i].calls);
        w.EndObject();
    }
    w.EndArray();
}

bool readRngSnapshot(const rapidjson::Value& obj, std::uint64_t masterSeed, ScopedRngSnapshot& outSnap) {
    if (!obj.HasMember("rngStreams") || !obj["rngStreams"].IsArray()) return false;
    const auto arr = obj["rngStreams"].GetArray();
    if (arr.Size() != static_cast<rapidjson::SizeType>(RngChannel::Count)) return false;
    ScopedRngSnapshot snap;
    snap.masterSeed = masterSeed;
    for (rapidjson::SizeType i = 0; i < arr.Size(); ++i) {
        const auto& el = arr[i];
        if (!el.IsObject() || !el.HasMember("s") || !el["s"].IsArray()) return false;
        const auto st = el["s"].GetArray();
        if (st.Size() != 4) return false;
        for (rapidjson::SizeType k = 0; k < 4; ++k) {
            if (!st[k].IsUint64()) return false;
            snap.streams[i].state[k] = st[k].GetUint64();
        }
        snap.streams[i].calls = (el.HasMember("c") && el["c"].IsUint64()) ? el["c"].GetUint64() : 0ULL;
    }
    snap.valid = true;
    outSnap = snap;
    return true;
}

} // namespace

std::string SaveManager::serializeToJson(const RunState& run) {
    rapidjson::StringBuffer sb;
    rapidjson::PrettyWriter<rapidjson::StringBuffer> w(sb);
    w.StartObject();

    w.Key("seed"); w.Uint64(run.rng().masterSeed());
    writeRngSnapshot(w, run.rng().captureSnapshot());
    w.Key("act"); w.Int(run.currentAct());
    w.Key("actId"); w.String(actIdKey(run.currentActId()));
    w.Key("useFixedAct1Branch"); w.Bool(run.useFixedAct1Branch());
    w.Key("act1BranchPref"); w.String(actIdKey(run.act1BranchPref()));
    w.Key("ascensionLevel"); w.Int(run.ascensionLevel());
    w.Key("activeAncientId"); w.String(run.activeAncientId().c_str());
    w.Key("pendingActTransition"); w.Bool(run.isPendingActTransition());
    w.Key("phase"); w.Int(static_cast<int>(run.phase()));
    w.Key("floor"); w.Int(run.currentFloor());
    w.Key("currentNodeId"); w.Uint(run.currentNodeId().value());
    w.Key("roomType"); w.Int(static_cast<int>(run.currentRoomType()));
    w.Key("shopRemovalsUsed"); w.Int(run.shopRemovalsUsed());
    w.Key("cardRarityPity"); w.Int(run.cardRarityPityOffset());
    w.Key("potionDropChance"); w.Int(run.potionDropChance());
    w.Key("normalFightCount"); w.Int(run.normalFightCount());
    w.Key("eliteFightCount"); w.Int(run.eliteFightCount());
    w.Key("usedNormalEncounters");
    w.StartArray();
    for (int id : run.usedNormalEncounters()) w.Int(id);
    w.EndArray();
    w.Key("usedEliteEncounters");
    w.StartArray();
    for (int id : run.usedEliteEncounters()) w.Int(id);
    w.EndArray();
    w.Key("restActionTaken"); w.Bool(run.isRestActionTaken());
    w.Key("treasureOpened"); w.Bool(run.isTreasureOpened());
    w.Key("eventResolved"); w.Bool(run.isEventResolved());
    w.Key("eventSummary"); w.String(run.eventSummary().c_str());
    w.Key("activeEventId"); w.String(run.activeEventId().c_str());

    auto writePlayerSts2 = [&](const Player& pl) {
        w.Key("stars"); w.Int(pl.stars);
        w.Key("forgeBonus"); w.Int(pl.forgeBonus);
        w.Key("ostyHp"); w.Int(pl.ostyHp);
        w.Key("ostyMaxHp"); w.Int(pl.ostyMaxHp);
        w.Key("maxOrbSlots"); w.Int(pl.maxOrbSlots);
        w.Key("orbs");
        w.StartArray();
        for (const auto& orb : pl.orbs) {
            w.StartObject();
            w.Key("type"); w.Int(static_cast<int>(orb.type));
            w.Key("value"); w.Int(orb.value);
            w.EndObject();
        }
        w.EndArray();
        w.Key("arrows"); w.Int(pl.arrows);
        w.Key("maxArrows"); w.Int(pl.maxArrows);
        w.Key("aimBonus"); w.Int(pl.powers().get(PowerId::Aim));
        w.Key("cardsExhaustedThisCombat"); w.Int(pl.cardsExhaustedThisCombat);
        w.Key("slyPlayedThisTurn"); w.Int(pl.slyPlayedThisTurn);
        if (!pl.powers().entries().empty()) {
            w.Key("powers");
            w.StartObject();
            for (const auto& kv : pl.powers().entries()) {
                if (kv.second.amount != 0) {
                    w.Key(std::to_string(static_cast<int>(kv.first)).c_str());
                    w.Int(kv.second.amount);
                }
            }
            w.EndObject();
        }
        if (!pl.powers().customEntries().empty()) {
            w.Key("customPowers");
            w.StartObject();
            for (const auto& kv : pl.powers().customEntries()) {
                if (kv.second != 0) {
                    w.Key(kv.first.c_str());
                    w.Int(kv.second);
                }
            }
            w.EndObject();
        }
    };

    auto writeCardFields = [&](const CardInstance& c) {
        w.Key("uid"); w.Uint(c.uid.value());
        w.Key("id"); w.String(c.defId.c_str());
        w.Key("upgraded"); w.Bool(c.upgraded);
        if (!c.enchantmentId.empty()) { w.Key("enchantmentId"); w.String(c.enchantmentId.c_str()); }
        if (c.replayCount != 0) { w.Key("replayCount"); w.Int(c.replayCount); }
        if (c.isSly()) { w.Key("isSly"); w.Bool(true); }
        if (c.isEternal()) { w.Key("isEternal"); w.Bool(true); }
        if (c.isShoot()) { w.Key("isShot"); w.Bool(true); }
    };

    w.Key("player");
    w.StartObject();
    w.Key("characterClass"); w.Int(static_cast<int>(run.player().characterClass));
    w.Key("hp"); w.Int(run.player().hp());
    w.Key("maxHp"); w.Int(run.player().maxHp());
    w.Key("gold"); w.Int(run.player().gold);
    w.Key("maxEnergy"); w.Int(run.player().maxEnergy);
    w.Key("maxPotionSlots"); w.Int(run.player().maxPotionSlots);
    writePlayerSts2(run.player());

    w.Key("relics");
    w.StartArray();
    for (const auto& r : run.player().relics) {
        w.StartObject();
        w.Key("id"); w.String(r.defId.c_str());
        w.Key("counter"); w.Int(r.counter);
        w.EndObject();
    }
    w.EndArray();

    w.Key("potions");
    w.StartArray();
    for (const auto& p : run.player().potions) {
        w.String(p.defId.c_str());
    }
    w.EndArray();
    w.EndObject();

    w.Key("deck");
    w.StartArray();
    for (const auto& c : run.masterDeck()) {
        w.StartObject();
        writeCardFields(c);
        w.EndObject();
    }
    w.EndArray();

    w.Key("map");
    w.StartObject();
    w.Key("act"); w.Int(run.map().actNumber);
    w.Key("actId"); w.String(actIdKey(run.map().actId));
    w.Key("normalFloors"); w.Int(run.map().normalFloors);
    w.Key("boss"); w.String(run.map().actBossId.c_str());
    w.Key("nodes");
    w.StartArray();
    for (const auto& n : run.map().nodes) {
        w.StartObject();
        w.Key("id"); w.Uint(n.id.value());
        w.Key("floor"); w.Int(n.floor);
        w.Key("col"); w.Int(n.col);
        w.Key("jx"); w.Double(n.jitterX);
        w.Key("jy"); w.Double(n.jitterY);
        w.Key("type"); w.Int(static_cast<int>(n.type));
        w.Key("visited"); w.Bool(n.visited);
        w.Key("encId"); w.Int(n.encounterId);
        w.Key("next");
        w.StartArray();
        for (const auto& nxt : n.nextNodes) {
            w.Uint(nxt.value());
        }
        w.EndArray();
        w.EndObject();
    }
    w.EndArray();
    w.EndObject();

    // Pre-combat entry snapshot for authentic Turn-1 combat resume
    const auto& cs = run.combatSnapshot();
    w.Key("combatSnapshot");
    w.StartObject();
    w.Key("valid"); w.Bool(cs.valid);
    w.Key("hp"); w.Int(cs.hp);
    w.Key("maxHp"); w.Int(cs.maxHp);
    w.Key("gold"); w.Int(cs.gold);
    w.Key("isElite"); w.Bool(cs.isElite);
    w.Key("isBoss"); w.Bool(cs.isBoss);
    w.Key("relics");
    w.StartArray();
    for (const auto& r : cs.relics) {
        w.StartObject();
        w.Key("id"); w.String(r.defId.c_str());
        w.Key("counter"); w.Int(r.counter);
        w.EndObject();
    }
    w.EndArray();
    w.Key("potions");
    w.StartArray();
    for (const auto& p : cs.potions) {
        w.String(p.defId.c_str());
    }
    w.EndArray();
    w.Key("monsters");
    w.StartArray();
    for (const auto& m : cs.monsters) {
        w.StartObject();
        w.Key("id"); w.String(m.defId.c_str());
        w.Key("maxHp"); w.Int(m.maxHp);
        w.EndObject();
    }
    w.EndArray();
    if (cs.rngSnapshot.valid) {
        writeRngSnapshot(w, cs.rngSnapshot);
    }
    w.EndObject();

    // Active Shop inventory
    const auto& shop = run.activeShop();
    w.Key("activeShop");
    w.StartObject();
    w.Key("removalUsed"); w.Bool(shop.removalUsedThisShop);
    w.Key("cards");
    w.StartArray();
    for (const auto& sc : shop.cards) {
        w.StartObject();
        writeCardFields(sc.card);
        w.Key("price"); w.Int(sc.price);
        w.Key("onSale"); w.Bool(sc.onSale);
        w.Key("sold"); w.Bool(sc.sold);
        w.EndObject();
    }
    w.EndArray();
    w.Key("relics");
    w.StartArray();
    for (const auto& sr : shop.relics) {
        w.StartObject();
        w.Key("id"); w.String(sr.relicId.c_str());
        w.Key("price"); w.Int(sr.price);
        w.Key("sold"); w.Bool(sr.sold);
        w.EndObject();
    }
    w.EndArray();
    w.Key("potions");
    w.StartArray();
    for (const auto& sp : shop.potions) {
        w.StartObject();
        w.Key("id"); w.String(sp.potionId.c_str());
        w.Key("price"); w.Int(sp.price);
        w.Key("sold"); w.Bool(sp.sold);
        w.EndObject();
    }
    w.EndArray();
    w.EndObject();

    // Pending Rewards (post-combat / treasure)
    const auto& rw = run.pendingRewards();
    w.Key("pendingRewards");
    w.StartObject();
    w.Key("gold"); w.Int(rw.gold);
    w.Key("potionId"); w.String(rw.potionId.c_str());
    w.Key("relicId"); w.String(rw.relicId.c_str());
    w.Key("extraRelicId"); w.String(rw.extraRelicId.c_str());
    w.Key("goldClaimed"); w.Bool(rw.goldClaimed);
    w.Key("potionClaimed"); w.Bool(rw.potionClaimed);
    w.Key("relicClaimed"); w.Bool(rw.relicClaimed);
    w.Key("extraRelicClaimed"); w.Bool(rw.extraRelicClaimed);
    w.Key("cardClaimed"); w.Bool(rw.cardClaimed);
    w.Key("cardChoices");
    w.StartArray();
    for (const auto& c : rw.cardChoices) {
        w.StartObject();
        writeCardFields(c);
        w.EndObject();
    }
    w.EndArray();
    w.EndObject();

    w.Key("stats");
    w.StartObject();
    w.Key("monstersSlain"); w.Int(run.stats().monstersSlain);
    w.Key("elitesSlain"); w.Int(run.stats().elitesSlain);
    w.Key("totalDamageDealt"); w.Int(run.stats().totalDamageDealt);
    w.EndObject();

    w.Key("sessionMode"); w.Int(static_cast<int>(run.sessionMode()));
    if (!run.allies().empty()) {
        w.Key("allies");
        w.StartArray();
        const auto& allies = run.allies();
        const auto& allyDecks = run.allyDecks();
        for (std::size_t i = 0; i < allies.size(); ++i) {
            const auto& a = allies[i];
            w.StartObject();
            w.Key("uid"); w.Uint(a.uid.value());
            w.Key("name"); w.String(a.name().c_str());
            w.Key("characterClass"); w.Int(static_cast<int>(a.characterClass));
            w.Key("hp"); w.Int(a.hp());
            w.Key("maxHp"); w.Int(a.maxHp());
            w.Key("gold"); w.Int(a.gold);
            w.Key("maxEnergy"); w.Int(a.maxEnergy);
            w.Key("maxPotionSlots"); w.Int(a.maxPotionSlots);
            writePlayerSts2(a);
            w.Key("relics");
            w.StartArray();
            for (const auto& r : a.relics) {
                w.StartObject();
                w.Key("id"); w.String(r.defId.c_str());
                w.Key("counter"); w.Int(r.counter);
                w.EndObject();
            }
            w.EndArray();
            w.Key("potions");
            w.StartArray();
            for (const auto& pt : a.potions) w.String(pt.defId.c_str());
            w.EndArray();
            w.Key("deck");
            w.StartArray();
            if (i < allyDecks.size()) {
                for (const auto& c : allyDecks[i]) {
                    w.StartObject();
                    writeCardFields(c);
                    w.EndObject();
                }
            }
            w.EndArray();
            w.EndObject();
        }
        w.EndArray();
    }

    w.EndObject();
    return sb.GetString();
}

bool SaveManager::deserializeFromJson(const std::string& jsonText, RunState& outRun, std::string* outError) {
    rapidjson::Document doc;
    doc.Parse(jsonText.c_str());
    if (doc.HasParseError() || !doc.IsObject()) {
        if (outError) *outError = "Invalid save JSON";
        return false;
    }

    const std::uint64_t seed = doc.HasMember("seed") && doc["seed"].IsUint64() ? doc["seed"].GetUint64() : 20261208ULL;
    CharacterClass heroClass = CharacterClass::Ironclad;
    if (doc.HasMember("player") && doc["player"].IsObject()) {
        const auto& pl = doc["player"];
        if (pl.HasMember("characterClass") && pl["characterClass"].IsInt()) {
            const int rawCls = pl["characterClass"].GetInt();
            if (rawCls >= 0 && rawCls <= static_cast<int>(CharacterClass::Lumine)) {
                heroClass = static_cast<CharacterClass>(rawCls);
            }
        }
    }
    // Apply ascensionLevel & Act1 branch prefs before startNewRun so starter HP/potion slots/bane match
    if (doc.HasMember("ascensionLevel") && doc["ascensionLevel"].IsInt()) {
        outRun.setAscensionLevel(doc["ascensionLevel"].GetInt());
    } else {
        outRun.setAscensionLevel(0);
    }
    if (doc.HasMember("useFixedAct1Branch") && doc["useFixedAct1Branch"].IsBool()) {
        ActId pref = ActId::Overgrowth;
        if (doc.HasMember("act1BranchPref") && doc["act1BranchPref"].IsString()) {
            parseActId(doc["act1BranchPref"].GetString(), pref);
        }
        outRun.setAct1BranchPreference(doc["useFixedAct1Branch"].GetBool(), pref);
    }
    outRun.startNewRun(seed, heroClass);
    if (doc.HasMember("act") && doc["act"].IsInt()) {
        outRun.setCurrentAct(doc["act"].GetInt());
    }
    if (doc.HasMember("actId") && doc["actId"].IsString()) {
        ActId aid = ActId::Overgrowth;
        if (parseActId(doc["actId"].GetString(), aid)) {
            outRun.setCurrentActId(aid);
        }
    }
    if (doc.HasMember("activeAncientId") && doc["activeAncientId"].IsString()) {
        outRun.setActiveAncientId(doc["activeAncientId"].GetString());
    }
    if (doc.HasMember("pendingActTransition") && doc["pendingActTransition"].IsBool()) {
        outRun.setPendingActTransition(doc["pendingActTransition"].GetBool());
    }
    outRun.setCurrentFloor(doc.HasMember("floor") && doc["floor"].IsInt() ? doc["floor"].GetInt() : 0);
    outRun.setCurrentNodeId(MapNodeId(doc.HasMember("currentNodeId") && doc["currentNodeId"].IsUint() ? doc["currentNodeId"].GetUint() : 0));
    outRun.setCurrentRoomType(doc.HasMember("roomType") && doc["roomType"].IsInt()
                                  ? static_cast<RoomType>(doc["roomType"].GetInt())
                                  : RoomType::Monster);
    outRun.setShopRemovalsUsed(doc.HasMember("shopRemovalsUsed") && doc["shopRemovalsUsed"].IsInt() ? doc["shopRemovalsUsed"].GetInt() : 0);
    outRun.setCardRarityPity(doc.HasMember("cardRarityPity") && doc["cardRarityPity"].IsInt() ? doc["cardRarityPity"].GetInt() : -5);
    outRun.setPotionDropChance(doc.HasMember("potionDropChance") && doc["potionDropChance"].IsInt() ? doc["potionDropChance"].GetInt() : 40);
    outRun.setNormalFightCount(doc.HasMember("normalFightCount") && doc["normalFightCount"].IsInt() ? doc["normalFightCount"].GetInt() : 0);
    outRun.setEliteFightCount(doc.HasMember("eliteFightCount") && doc["eliteFightCount"].IsInt() ? doc["eliteFightCount"].GetInt() : 0);
    if (doc.HasMember("usedNormalEncounters") && doc["usedNormalEncounters"].IsArray()) {
        std::vector<int> v;
        for (const auto& x : doc["usedNormalEncounters"].GetArray()) {
            if (x.IsInt()) v.push_back(x.GetInt());
        }
        outRun.setUsedNormalEncounters(std::move(v));
    }
    if (doc.HasMember("usedEliteEncounters") && doc["usedEliteEncounters"].IsArray()) {
        std::vector<int> v;
        for (const auto& x : doc["usedEliteEncounters"].GetArray()) {
            if (x.IsInt()) v.push_back(x.GetInt());
        }
        outRun.setUsedEliteEncounters(std::move(v));
    }
    outRun.setRestActionTaken(doc.HasMember("restActionTaken") && doc["restActionTaken"].IsBool() ? doc["restActionTaken"].GetBool() : false);
    outRun.setTreasureOpened(doc.HasMember("treasureOpened") && doc["treasureOpened"].IsBool() ? doc["treasureOpened"].GetBool() : false);
    const bool evResolved = doc.HasMember("eventResolved") && doc["eventResolved"].IsBool() ? doc["eventResolved"].GetBool() : false;
    const std::string evSummary = doc.HasMember("eventSummary") && doc["eventSummary"].IsString() ? doc["eventSummary"].GetString() : "";
    outRun.setEventResolved(evResolved, evSummary);
    if (doc.HasMember("activeEventId") && doc["activeEventId"].IsString()) {
        outRun.setActiveEventId(doc["activeEventId"].GetString());
    } else {
        outRun.setActiveEventId("");
    }

    auto readPlayerSts2 = [](const rapidjson::Value& pl, Player& target) {
        if (pl.HasMember("stars") && pl["stars"].IsInt()) target.stars = pl["stars"].GetInt();
        if (pl.HasMember("forgeBonus") && pl["forgeBonus"].IsInt()) target.forgeBonus = pl["forgeBonus"].GetInt();
        if (pl.HasMember("ostyHp") && pl["ostyHp"].IsInt()) target.ostyHp = pl["ostyHp"].GetInt();
        if (pl.HasMember("ostyMaxHp") && pl["ostyMaxHp"].IsInt()) target.ostyMaxHp = pl["ostyMaxHp"].GetInt();
        if (pl.HasMember("maxOrbSlots") && pl["maxOrbSlots"].IsInt()) target.maxOrbSlots = std::clamp(pl["maxOrbSlots"].GetInt(), 0, 10);
        target.orbs.clear();
        if (pl.HasMember("orbs") && pl["orbs"].IsArray()) {
            for (const auto& ov : pl["orbs"].GetArray()) {
                if (!ov.IsObject()) continue;
                OrbInstance orb;
                if (ov.HasMember("type") && ov["type"].IsInt()) {
                    const int rt = ov["type"].GetInt();
                    if (rt >= 0 && rt <= static_cast<int>(OrbType::Glass)) orb.type = static_cast<OrbType>(rt);
                } else if (ov.HasMember("type") && ov["type"].IsString()) {
                    parseOrbType(ov["type"].GetString(), orb.type);
                }
                if (ov.HasMember("value") && ov["value"].IsInt()) orb.value = ov["value"].GetInt();
                target.orbs.push_back(orb);
            }
        }
        if (pl.HasMember("arrows") && pl["arrows"].IsInt()) target.arrows = std::max(0, pl["arrows"].GetInt());
        if (pl.HasMember("maxArrows") && pl["maxArrows"].IsInt()) target.maxArrows = std::max(0, pl["maxArrows"].GetInt());
        if (pl.HasMember("cardsExhaustedThisCombat") && pl["cardsExhaustedThisCombat"].IsInt()) {
            target.cardsExhaustedThisCombat = std::max(0, pl["cardsExhaustedThisCombat"].GetInt());
        }
        if (pl.HasMember("slyPlayedThisTurn") && pl["slyPlayedThisTurn"].IsInt()) {
            target.slyPlayedThisTurn = std::max(0, pl["slyPlayedThisTurn"].GetInt());
        }
        target.powers().clear();
        if (pl.HasMember("powers") && pl["powers"].IsObject()) {
            for (auto it = pl["powers"].MemberBegin(); it != pl["powers"].MemberEnd(); ++it) {
                if (!it->value.IsInt()) continue;
                try {
                    const int rawId = std::stoi(it->name.GetString());
                    if (rawId >= 0 && rawId < static_cast<int>(PowerId::Count)) {
                        target.powers().set(static_cast<PowerId>(rawId), it->value.GetInt());
                    }
                } catch (...) {}
            }
        }
        if (pl.HasMember("aimBonus") && pl["aimBonus"].IsInt()) {
            const int aim = pl["aimBonus"].GetInt();
            if (aim > 0) target.powers().set(PowerId::Aim, aim);
        }
        if (pl.HasMember("customPowers") && pl["customPowers"].IsObject()) {
            for (auto it = pl["customPowers"].MemberBegin(); it != pl["customPowers"].MemberEnd(); ++it) {
                if (it->value.IsInt()) {
                    target.powers().setCustom(it->name.GetString(), it->value.GetInt());
                }
            }
        }
    };

    auto readCardFields = [](const rapidjson::Value& c, CardInstance& ci) {
        if (c.HasMember("uid") && c["uid"].IsUint()) ci.uid = CardInstanceId(c["uid"].GetUint());
        if (c.HasMember("id") && c["id"].IsString()) ci.defId = c["id"].GetString();
        if (c.HasMember("upgraded") && c["upgraded"].IsBool()) ci.upgraded = c["upgraded"].GetBool();
        if (c.HasMember("enchantmentId") && c["enchantmentId"].IsString()) ci.enchantmentId = c["enchantmentId"].GetString();
        if (c.HasMember("replayCount") && c["replayCount"].IsInt()) ci.replayCount = c["replayCount"].GetInt();
    };

    if (doc.HasMember("player") && doc["player"].IsObject()) {
        const auto& pl = doc["player"];
        const int hp = pl.HasMember("hp") && pl["hp"].IsInt() ? pl["hp"].GetInt() : 80;
        const int maxHp = pl.HasMember("maxHp") && pl["maxHp"].IsInt() ? pl["maxHp"].GetInt() : 80;
        outRun.player().initHp(hp, maxHp);
        outRun.player().gold = pl.HasMember("gold") && pl["gold"].IsInt() ? pl["gold"].GetInt() : 99;
        outRun.player().maxEnergy = pl.HasMember("maxEnergy") && pl["maxEnergy"].IsInt() ? pl["maxEnergy"].GetInt() : 3;
        outRun.player().maxPotionSlots = pl.HasMember("maxPotionSlots") && pl["maxPotionSlots"].IsInt() ? pl["maxPotionSlots"].GetInt() : 3;
        readPlayerSts2(pl, outRun.player());

        outRun.player().relics.clear();
        if (pl.HasMember("relics") && pl["relics"].IsArray()) {
            for (const auto& r : pl["relics"].GetArray()) {
                RelicInstance ri;
                if (r.HasMember("id") && r["id"].IsString()) ri.defId = r["id"].GetString();
                if (r.HasMember("counter") && r["counter"].IsInt()) ri.counter = r["counter"].GetInt();
                outRun.player().relics.push_back(std::move(ri));
            }
        }

        outRun.player().potions.clear();
        if (pl.HasMember("potions") && pl["potions"].IsArray()) {
            for (const auto& p : pl["potions"].GetArray()) {
                if (p.IsString()) outRun.player().potions.push_back(PotionInstance{p.GetString()});
            }
        }
    }

    if (doc.HasMember("deck") && doc["deck"].IsArray()) {
        outRun.masterDeck().clear();
        std::uint32_t maxUid = 1;
        for (const auto& c : doc["deck"].GetArray()) {
            CardInstance ci;
            readCardFields(c, ci);
            if (ci.uid.value() >= maxUid) maxUid = ci.uid.value() + 1;
            outRun.masterDeck().push_back(std::move(ci));
        }
        outRun.deckIdGen().reset(maxUid);
    }

    if (doc.HasMember("map") && doc["map"].IsObject()) {
        const auto& m = doc["map"];
        if (m.HasMember("act") && m["act"].IsInt()) outRun.map().actNumber = m["act"].GetInt();
        else outRun.map().actNumber = outRun.currentAct();
        if (m.HasMember("actId") && m["actId"].IsString()) {
            ActId aid = outRun.currentActId();
            if (parseActId(m["actId"].GetString(), aid)) outRun.map().actId = aid;
        } else {
            outRun.map().actId = outRun.currentActId();
        }
        if (m.HasMember("normalFloors") && m["normalFloors"].IsInt()) {
            outRun.map().normalFloors = m["normalFloors"].GetInt();
        } else {
            outRun.map().normalFloors = actNormalFloors(outRun.map().actId);
        }
        if (m.HasMember("boss") && m["boss"].IsString()) outRun.map().actBossId = m["boss"].GetString();
        if (m.HasMember("nodes") && m["nodes"].IsArray()) {
            outRun.map().nodes.clear();
            for (const auto& n : m["nodes"].GetArray()) {
                MapNode mn;
                if (n.HasMember("id") && n["id"].IsUint()) mn.id = MapNodeId(n["id"].GetUint());
                if (n.HasMember("floor") && n["floor"].IsInt()) mn.floor = n["floor"].GetInt();
                if (n.HasMember("col") && n["col"].IsInt()) mn.col = n["col"].GetInt();
                if (n.HasMember("jx") && n["jx"].IsNumber()) mn.jitterX = static_cast<float>(n["jx"].GetDouble());
                if (n.HasMember("jy") && n["jy"].IsNumber()) mn.jitterY = static_cast<float>(n["jy"].GetDouble());
                if (n.HasMember("type") && n["type"].IsInt()) mn.type = static_cast<RoomType>(n["type"].GetInt());
                if (n.HasMember("visited") && n["visited"].IsBool()) mn.visited = n["visited"].GetBool();
                if (n.HasMember("encId") && n["encId"].IsInt()) mn.encounterId = n["encId"].GetInt();
                if (n.HasMember("next") && n["next"].IsArray()) {
                    for (const auto& nx : n["next"].GetArray()) {
                        if (nx.IsUint()) mn.nextNodes.push_back(MapNodeId(nx.GetUint()));
                    }
                }
                outRun.map().nodes.push_back(std::move(mn));
            }
        }
    }

    if (doc.HasMember("combatSnapshot") && doc["combatSnapshot"].IsObject()) {
        const auto& csObj = doc["combatSnapshot"];
        auto& cs = outRun.combatSnapshot();
        cs = CombatEntrySnapshot{};
        cs.valid = csObj.HasMember("valid") && csObj["valid"].IsBool() ? csObj["valid"].GetBool() : false;
        cs.hp = csObj.HasMember("hp") && csObj["hp"].IsInt() ? csObj["hp"].GetInt() : outRun.player().hp();
        cs.maxHp = csObj.HasMember("maxHp") && csObj["maxHp"].IsInt() ? csObj["maxHp"].GetInt() : outRun.player().maxHp();
        cs.gold = csObj.HasMember("gold") && csObj["gold"].IsInt() ? csObj["gold"].GetInt() : outRun.player().gold;
        cs.isElite = csObj.HasMember("isElite") && csObj["isElite"].IsBool() ? csObj["isElite"].GetBool() : false;
        cs.isBoss = csObj.HasMember("isBoss") && csObj["isBoss"].IsBool() ? csObj["isBoss"].GetBool() : false;
        if (csObj.HasMember("relics") && csObj["relics"].IsArray()) {
            for (const auto& r : csObj["relics"].GetArray()) {
                RelicInstance ri;
                if (r.HasMember("id") && r["id"].IsString()) ri.defId = r["id"].GetString();
                if (r.HasMember("counter") && r["counter"].IsInt()) ri.counter = r["counter"].GetInt();
                cs.relics.push_back(std::move(ri));
            }
        }
        if (csObj.HasMember("potions") && csObj["potions"].IsArray()) {
            for (const auto& p : csObj["potions"].GetArray()) {
                if (p.IsString()) cs.potions.push_back(PotionInstance{p.GetString()});
            }
        }
        if (csObj.HasMember("monsters") && csObj["monsters"].IsArray()) {
            for (const auto& m : csObj["monsters"].GetArray()) {
                SavedMonsterSpec spec;
                if (m.HasMember("id") && m["id"].IsString()) spec.defId = m["id"].GetString();
                if (m.HasMember("maxHp") && m["maxHp"].IsInt()) spec.maxHp = m["maxHp"].GetInt();
                cs.monsters.push_back(std::move(spec));
            }
        }
        readRngSnapshot(csObj, seed, cs.rngSnapshot);
    }

    if (doc.HasMember("activeShop") && doc["activeShop"].IsObject()) {
        const auto& sObj = doc["activeShop"];
        auto& shop = outRun.activeShop();
        shop = ShopInventory{};
        shop.removalUsedThisShop = sObj.HasMember("removalUsed") && sObj["removalUsed"].IsBool()
                                       ? sObj["removalUsed"].GetBool()
                                       : false;
        if (sObj.HasMember("cards") && sObj["cards"].IsArray()) {
            for (const auto& scObj : sObj["cards"].GetArray()) {
                ShopCardEntry sc;
                readCardFields(scObj, sc.card);
                if (scObj.HasMember("price") && scObj["price"].IsInt()) sc.price = scObj["price"].GetInt();
                if (scObj.HasMember("onSale") && scObj["onSale"].IsBool()) sc.onSale = scObj["onSale"].GetBool();
                if (scObj.HasMember("sold") && scObj["sold"].IsBool()) sc.sold = scObj["sold"].GetBool();
                shop.cards.push_back(std::move(sc));
            }
        }
        if (sObj.HasMember("relics") && sObj["relics"].IsArray()) {
            for (const auto& srObj : sObj["relics"].GetArray()) {
                ShopRelicEntry sr;
                if (srObj.HasMember("id") && srObj["id"].IsString()) sr.relicId = srObj["id"].GetString();
                if (srObj.HasMember("price") && srObj["price"].IsInt()) sr.price = srObj["price"].GetInt();
                if (srObj.HasMember("sold") && srObj["sold"].IsBool()) sr.sold = srObj["sold"].GetBool();
                shop.relics.push_back(std::move(sr));
            }
        }
        if (sObj.HasMember("potions") && sObj["potions"].IsArray()) {
            for (const auto& spObj : sObj["potions"].GetArray()) {
                ShopPotionEntry sp;
                if (spObj.HasMember("id") && spObj["id"].IsString()) sp.potionId = spObj["id"].GetString();
                if (spObj.HasMember("price") && spObj["price"].IsInt()) sp.price = spObj["price"].GetInt();
                if (spObj.HasMember("sold") && spObj["sold"].IsBool()) sp.sold = spObj["sold"].GetBool();
                shop.potions.push_back(std::move(sp));
            }
        }
    }

    if (doc.HasMember("pendingRewards") && doc["pendingRewards"].IsObject()) {
        const auto& rObj = doc["pendingRewards"];
        auto& rw = outRun.pendingRewards();
        rw = CombatRewards{};
        rw.gold = rObj.HasMember("gold") && rObj["gold"].IsInt() ? rObj["gold"].GetInt() : 0;
        if (rObj.HasMember("potionId") && rObj["potionId"].IsString()) rw.potionId = rObj["potionId"].GetString();
        if (rObj.HasMember("relicId") && rObj["relicId"].IsString()) rw.relicId = rObj["relicId"].GetString();
        if (rObj.HasMember("extraRelicId") && rObj["extraRelicId"].IsString()) rw.extraRelicId = rObj["extraRelicId"].GetString();
        rw.goldClaimed = rObj.HasMember("goldClaimed") && rObj["goldClaimed"].IsBool() ? rObj["goldClaimed"].GetBool() : false;
        rw.potionClaimed = rObj.HasMember("potionClaimed") && rObj["potionClaimed"].IsBool() ? rObj["potionClaimed"].GetBool() : false;
        rw.relicClaimed = rObj.HasMember("relicClaimed") && rObj["relicClaimed"].IsBool() ? rObj["relicClaimed"].GetBool() : false;
        rw.extraRelicClaimed = rObj.HasMember("extraRelicClaimed") && rObj["extraRelicClaimed"].IsBool() ? rObj["extraRelicClaimed"].GetBool() : rw.extraRelicId.empty();
        rw.cardClaimed = rObj.HasMember("cardClaimed") && rObj["cardClaimed"].IsBool() ? rObj["cardClaimed"].GetBool() : false;
        if (rObj.HasMember("cardChoices") && rObj["cardChoices"].IsArray()) {
            for (const auto& cObj : rObj["cardChoices"].GetArray()) {
                CardInstance ci;
                readCardFields(cObj, ci);
                rw.cardChoices.push_back(std::move(ci));
            }
        }
    }

    if (doc.HasMember("stats") && doc["stats"].IsObject()) {
        const auto& st = doc["stats"];
        if (st.HasMember("monstersSlain") && st["monstersSlain"].IsInt()) outRun.stats().monstersSlain = st["monstersSlain"].GetInt();
        if (st.HasMember("elitesSlain") && st["elitesSlain"].IsInt()) outRun.stats().elitesSlain = st["elitesSlain"].GetInt();
        if (st.HasMember("totalDamageDealt") && st["totalDamageDealt"].IsInt()) outRun.stats().totalDamageDealt = st["totalDamageDealt"].GetInt();
    }

    if (doc.HasMember("sessionMode") && doc["sessionMode"].IsInt()) {
        outRun.setSessionMode(static_cast<SessionMode>(doc["sessionMode"].GetInt()));
    }
    if (doc.HasMember("allies") && doc["allies"].IsArray()) {
        outRun.allies().clear();
        outRun.allyDecks().clear();
        std::uint32_t maxCardUid = 1;
        for (const auto& mc : outRun.masterDeck()) {
            if (mc.uid.value() >= maxCardUid) maxCardUid = mc.uid.value() + 1;
        }
        for (const auto& aObj : doc["allies"].GetArray()) {
            if (!aObj.IsObject()) continue;
            Player ally;
            if (aObj.HasMember("uid") && aObj["uid"].IsUint()) ally.uid = PlayerId(aObj["uid"].GetUint());
            if (aObj.HasMember("name") && aObj["name"].IsString()) ally.setName(aObj["name"].GetString());
            if (aObj.HasMember("characterClass") && aObj["characterClass"].IsInt()) {
                const int rawCls = aObj["characterClass"].GetInt();
                if (rawCls >= 0 && rawCls <= static_cast<int>(CharacterClass::Lumine)) {
                    ally.characterClass = static_cast<CharacterClass>(rawCls);
                }
            }
            const int hp = aObj.HasMember("hp") && aObj["hp"].IsInt() ? aObj["hp"].GetInt() : characterMaxHp(ally.characterClass);
            const int mhp = aObj.HasMember("maxHp") && aObj["maxHp"].IsInt() ? aObj["maxHp"].GetInt() : characterMaxHp(ally.characterClass);
            ally.initHp(hp, mhp);
            if (aObj.HasMember("gold") && aObj["gold"].IsInt()) ally.gold = aObj["gold"].GetInt();
            if (aObj.HasMember("maxEnergy") && aObj["maxEnergy"].IsInt()) ally.maxEnergy = aObj["maxEnergy"].GetInt();
            if (aObj.HasMember("maxPotionSlots") && aObj["maxPotionSlots"].IsInt()) ally.maxPotionSlots = aObj["maxPotionSlots"].GetInt();
            readPlayerSts2(aObj, ally);
            if (aObj.HasMember("relics") && aObj["relics"].IsArray()) {
                for (const auto& r : aObj["relics"].GetArray()) {
                    RelicInstance ri;
                    if (r.HasMember("id") && r["id"].IsString()) ri.defId = r["id"].GetString();
                    if (r.HasMember("counter") && r["counter"].IsInt()) ri.counter = r["counter"].GetInt();
                    ally.relics.push_back(std::move(ri));
                }
            }
            if (aObj.HasMember("potions") && aObj["potions"].IsArray()) {
                for (const auto& pt : aObj["potions"].GetArray()) {
                    if (pt.IsString()) ally.potions.push_back(PotionInstance{pt.GetString()});
                }
            }
            std::vector<CardInstance> deck;
            if (aObj.HasMember("deck") && aObj["deck"].IsArray()) {
                for (const auto& c : aObj["deck"].GetArray()) {
                    CardInstance ci;
                    readCardFields(c, ci);
                    if (ci.uid.value() >= maxCardUid) maxCardUid = ci.uid.value() + 1;
                    deck.push_back(std::move(ci));
                }
            }
            outRun.allies().push_back(std::move(ally));
            outRun.allyDecks().push_back(std::move(deck));
        }
        outRun.deckIdGen().reset(maxCardUid);
    }

    ScopedRngSnapshot savedRng;
    if (readRngSnapshot(doc, seed, savedRng)) {
        outRun.rng().restoreSnapshot(savedRng);
    }

    const RunPhase savedPhase = (doc.HasMember("phase") && doc["phase"].IsInt())
                                    ? static_cast<RunPhase>(doc["phase"].GetInt())
                                    : (outRun.currentFloor() == 0 ? RunPhase::NeowBlessing : RunPhase::MapScreen);
    outRun.setPhase(savedPhase);
    return true;
}

bool SaveManager::saveToFile(const RunState& run, const std::string& filePath) {
    std::ofstream ofs(filePath, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;
    ofs << serializeToJson(run);
    return ofs.good();
}

bool SaveManager::loadFromFile(RunState& outRun, const std::string& filePath, std::string* outError) {
    std::ifstream ifs(filePath, std::ios::binary);
    if (!ifs) {
        if (outError) *outError = "Save file not found";
        return false;
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return deserializeFromJson(ss.str(), outRun, outError);
}

bool SaveManager::hasSaveFile(const std::string& filePath) {
    std::ifstream ifs(filePath, std::ios::binary);
    return ifs.good();
}

void SaveManager::deleteSaveFile(const std::string& filePath) {
    std::remove(filePath.c_str());
}

std::string SaveManager::peekSavedRunSummary(const std::string& filePath) {
    std::ifstream ifs(filePath, std::ios::binary);
    if (!ifs) return "";
    std::ostringstream ss;
    ss << ifs.rdbuf();
    rapidjson::Document doc;
    doc.Parse(ss.str().c_str());
    if (doc.HasParseError() || !doc.IsObject()) return "";

    CharacterClass cls = CharacterClass::Ironclad;
    if (doc.HasMember("player") && doc["player"].IsObject() &&
        doc["player"].HasMember("characterClass") && doc["player"]["characterClass"].IsInt()) {
        const int rawCls = doc["player"]["characterClass"].GetInt();
        if (rawCls >= 0 && rawCls <= static_cast<int>(CharacterClass::Lumine)) {
            cls = static_cast<CharacterClass>(rawCls);
        }
    }
    const int act = doc.HasMember("act") && doc["act"].IsInt() ? doc["act"].GetInt() : 1;
    const int asc = doc.HasMember("ascensionLevel") && doc["ascensionLevel"].IsInt() ? doc["ascensionLevel"].GetInt() : 0;
    const int floor = doc.HasMember("floor") && doc["floor"].IsInt() ? doc["floor"].GetInt() : 0;
    const RunPhase phase = (doc.HasMember("phase") && doc["phase"].IsInt())
                               ? static_cast<RunPhase>(doc["phase"].GetInt())
                               : (floor == 0 ? RunPhase::NeowBlessing : RunPhase::MapScreen);

    std::string actLabel = actNameCn(act);
    if (doc.HasMember("actId") && doc["actId"].IsString()) {
        ActId aid = ActId::Overgrowth;
        if (parseActId(doc["actId"].GetString(), aid)) actLabel = actIdNameCn(aid);
    }
    std::string out = std::string(characterNameCn(cls)) + " · " + actLabel;
    if (asc > 0) out += " · A" + std::to_string(asc);
    out += " · 第 " + std::to_string(floor) + " 层 · " + runPhaseNameCn(phase);
    return out;
}

} // namespace spire
