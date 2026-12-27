#include "core/model/EventModel.h"
#include "core/model/RunState.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>
#include <vector>

namespace spire {

namespace {

std::string trimCopy(const std::string& s) {
    std::size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    std::size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::vector<std::string> splitBy(const std::string& s, char delim) {
    std::vector<std::string> parts;
    std::istringstream ss(s);
    std::string tok;
    while (std::getline(ss, tok, delim)) {
        parts.push_back(trimCopy(tok));
    }
    return parts;
}

int parseIntOr(const std::string& s, int fallback = 0) {
    if (s.empty()) return fallback;
    char* end = nullptr;
    const long v = std::strtol(s.c_str(), &end, 10);
    if (end == s.c_str() || (end && *end != '\0')) return fallback;
    return static_cast<int>(v);
}

RelicTier parseRelicTier(const std::string& name, RngStream& rng) {
    if (name == "Rare") return RelicTier::Rare;
    if (name == "Uncommon") return RelicTier::Uncommon;
    if (name == "Common") return RelicTier::Common;
    if (name == "Boss") return RelicTier::Boss;
    if (name == "Shop") return RelicTier::Shop;
    if (name == "Ancient") return RelicTier::Ancient;
    if (name == "Event") return RelicTier::Event;
    if (name == "Random") {
        const int r = rng.nextInt(0, 99);
        if (r < 50) return RelicTier::Common;
        if (r < 85) return RelicTier::Uncommon;
        return RelicTier::Rare;
    }
    return RelicTier::Common;
}

PotionRarity parsePotionRarity(const std::string& name) {
    if (name == "Rare") return PotionRarity::Rare;
    if (name == "Uncommon") return PotionRarity::Uncommon;
    return PotionRarity::Common;
}

CardRarity parseCardRarity(const std::string& name) {
    if (name == "Rare") return CardRarity::Rare;
    if (name == "Uncommon") return CardRarity::Uncommon;
    if (name == "Basic") return CardRarity::Basic;
    if (name == "Curse") return CardRarity::Curse;
    return CardRarity::Common;
}

CardType parseCardType(const std::string& name) {
    if (name == "Attack") return CardType::Attack;
    if (name == "Skill") return CardType::Skill;
    if (name == "Power") return CardType::Power;
    if (name == "Status") return CardType::Status;
    if (name == "Curse") return CardType::Curse;
    return CardType::Attack;
}

CharacterClass parseHeroClass(const std::string& name, CharacterClass fallback) {
    if (name == "Ironclad") return CharacterClass::Ironclad;
    if (name == "Silent") return CharacterClass::Silent;
    if (name == "Necrobinder") return CharacterClass::Necrobinder;
    if (name == "Regent") return CharacterClass::Regent;
    if (name == "Defect") return CharacterClass::Defect;
    if (name == "Fool") return CharacterClass::Fool;
    if (name == "Lumine") return CharacterClass::Lumine;
    return fallback;
}

std::string relicDisplayName(const std::string& rid) {
    const auto* rdef = ContentDatabase::instance().findRelic(rid);
    return rdef ? rdef->name : rid;
}

std::string cardDisplayName(const std::string& cid) {
    const auto* cdef = ContentDatabase::instance().findCard(cid);
    return cdef ? cdef->name : cid;
}

std::string potionDisplayName(const std::string& pid) {
    const auto* pdef = ContentDatabase::instance().findPotion(pid);
    return pdef ? pdef->name : pid;
}

std::string grantRandomPotionByRarity(RunState& run, PlayerId actorId, const std::string& rarityName) {
    const auto& allPots = ContentDatabase::instance().allPotions();
    if (allPots.empty()) return "";
    std::vector<const PotionDef*> pool;
    if (!rarityName.empty() && rarityName != "Random") {
        const PotionRarity want = parsePotionRarity(rarityName);
        for (const auto& pd : allPots) {
            if (pd.rarity == want) pool.push_back(&pd);
        }
    }
    if (pool.empty()) {
        for (const auto& pd : allPots) pool.push_back(&pd);
    }
    const auto* picked = pool[static_cast<std::size_t>(
        run.rng().stream(RngChannel::Potion).nextInt(0, static_cast<int>(pool.size()) - 1))];
    if (run.grantPotionForPlayer(actorId, picked->id)) {
        return picked->name;
    }
    return "";
}

std::string grantRandomCurse(RunState& run, PlayerId actorId) {
    const auto& all = ContentDatabase::instance().allCards();
    std::vector<const CardDef*> curses;
    for (const auto& c : all) {
        if (c.type == CardType::Curse && c.id != "ascenders_bane") {
            curses.push_back(&c);
        }
    }
    if (curses.empty()) {
        run.addCardToPlayerDeck(actorId, "injury", false);
        return cardDisplayName("injury");
    }
    const auto* picked = curses[static_cast<std::size_t>(
        run.rng().stream(RngChannel::Card).nextInt(0, static_cast<int>(curses.size()) - 1))];
    run.addCardToPlayerDeck(actorId, picked->id, false);
    return picked->name;
}

int enchantMatchingCards(RunState& run, PlayerId actorId, const std::string& typeFilter,
                         const std::string& enchantId, int maxCount) {
    auto& deck = run.deckForPlayer(actorId);
    std::vector<CardInstance*> candidates;
    const bool anyType = typeFilter.empty() || typeFilter == "Any" || typeFilter == "All";
    const CardType wantType = parseCardType(typeFilter);
    for (auto& c : deck) {
        const auto* d = c.def();
        if (!d) continue;
        if (!anyType && d->type != wantType) continue;
        if (d->type == CardType::Curse || d->type == CardType::Status) continue;
        candidates.push_back(&c);
    }
    if (candidates.empty()) return 0;
    run.rng().stream(RngChannel::Card).shuffle(candidates);
    const int n = std::min(std::max(1, maxCount), static_cast<int>(candidates.size()));
    for (int i = 0; i < n; ++i) {
        candidates[static_cast<std::size_t>(i)]->enchantmentId = enchantId;
    }
    return n;
}

void recordUpgradedChanges(RunState& run, PlayerId actorId,
                           const std::vector<CardInstance>& deckSnapshot,
                           const std::vector<CardInstanceId>& upgIds,
                           EventExecutionResult& res) {
    for (const CardInstanceId uid : upgIds) {
        const CardInstance* after = run.findPlayerDeckCard(actorId, uid);
        if (!after) continue;
        for (const auto& prev : deckSnapshot) {
            if (prev.uid == uid) {
                res.cardChanges.push_back(EventCardChange{prev, *after, false});
                break;
            }
        }
    }
}

void upgradeStarterRelicForPlayer(RunState& run, PlayerId actorId, const std::string& targetRelicId,
                                  std::string& outSummary) {
    Player* actor = run.findPlayerById(actorId);
    if (!actor) actor = &run.player();
    const std::string starterId = characterStarterRelic(actor->characterClass);
    const auto* rdef = ContentDatabase::instance().findRelic(targetRelicId);
    const std::string oldId = (rdef && !rdef->upgradedFrom.empty()) ? rdef->upgradedFrom : starterId;
    auto& relics = actor->relics;
    for (auto& r : relics) {
        if (r.defId == oldId) {
            r.defId = targetRelicId;
            r.counter = -1;
            outSummary = "初始遗物升级为：【" + relicDisplayName(targetRelicId) + "】！";
            return;
        }
    }
    run.grantRelicForPlayer(actorId, targetRelicId);
    outSummary = "获得了遗物：【" + relicDisplayName(targetRelicId) + "】！";
}

std::string grantCardFromPool(RunState& run, Player* actor, PlayerId actorId,
                              const std::vector<const CardDef*>& pool, bool upgraded = false) {
    if (pool.empty()) return "";
    const CardDef* picked = pool[static_cast<std::size_t>(
        run.rng().stream(RngChannel::Card).nextInt(0, static_cast<int>(pool.size()) - 1))];
    run.addCardToPlayerDeck(actorId, picked->id, upgraded);
    (void)actor;
    return upgraded ? (picked->name + "+") : picked->name;
}

std::string executeSingleSegment(RunState& run, Player* actor, PlayerId actorId,
                                 const std::string& segment, EventExecutionResult& res) {
    const auto parts = splitBy(segment, ':');
    if (parts.empty() || parts[0].empty()) return "";
    const std::string& op = parts[0];

    if (op == "leave") {
        return "你转身离开了此地。";
    }
    if (op == "gain_max_hp" && parts.size() >= 2) {
        const int amt = parseIntOr(parts[1]);
        actor->increaseMaxHp(amt);
        return "最大生命值提高了 " + std::to_string(amt) + " 点。";
    }
    if ((op == "lose_max_hp" || op == "maxhp_loss") && parts.size() >= 2) {
        const int amt = parseIntOr(parts[1]);
        actor->decreaseMaxHp(amt);
        return "最大生命值减少了 " + std::to_string(amt) + " 点。";
    }
    if (op == "gain_gold" && parts.size() >= 2) {
        const int amt = parseIntOr(parts[1]);
        actor->gold += amt;
        return "获得了 " + std::to_string(amt) + " 金币。";
    }
    if (op == "lose_gold" && parts.size() >= 2) {
        const int amt = std::min(actor->gold, parseIntOr(parts[1]));
        actor->gold -= amt;
        return "失去了 " + std::to_string(amt) + " 金币。";
    }
    if (op == "gain_gold_range" && parts.size() >= 3) {
        const int lo = parseIntOr(parts[1]);
        const int hi = std::max(lo, parseIntOr(parts[2]));
        const int g = run.rng().stream(RngChannel::Event).nextInt(lo, hi);
        actor->gold += g;
        return "获得了 " + std::to_string(g) + " 金币。";
    }
    if (op == "lose_hp" && parts.size() >= 2) {
        const int dmg = parseIntOr(parts[1]);
        actor->takeUnblockedHpLoss(dmg);
        return "失去了 " + std::to_string(dmg) + " 点生命。";
    }
    if (op == "gain_relic" || op == "grant_relic") {
        if (parts.size() >= 2 && !parts[1].empty()) {
            const std::string& arg = parts[1];
            if (arg == "Common" || arg == "Uncommon" || arg == "Rare" || arg == "Boss" ||
                arg == "Shop" || arg == "Ancient" || arg == "Event" || arg == "Random") {
                const RelicTier tier = parseRelicTier(arg, run.rng().stream(RngChannel::Relic));
                const std::string rid = run.grantRandomRelicForPlayer(actorId, tier);
                return "获得了遗物：【" + relicDisplayName(rid) + "】";
            }
            run.grantRelicForPlayer(actorId, arg);
            return "获得了遗物：【" + relicDisplayName(arg) + "】";
        }
        const std::string rid = run.grantRandomRelicForPlayer(actorId, RelicTier::Common);
        return "获得了遗物：【" + relicDisplayName(rid) + "】";
    }
    if (op == "grant_specific_relic" && parts.size() >= 2) {
        const std::string& rid = parts[1];
        run.grantRelicForPlayer(actorId, rid);
        return "获得了遗物：【" + relicDisplayName(rid) + "】！";
    }
    if (op == "upgrade_starter_relic" && parts.size() >= 2) {
        std::string s;
        upgradeStarterRelicForPlayer(run, actorId, parts[1], s);
        return s;
    }
    if (op == "upgrade_card") {
        res.completed = false;
        res.needsCardSelectionForUpgrade = true;
        return "请选择一张牌进行升级。";
    }
    if (op == "remove_card") {
        res.completed = false;
        res.needsCardSelectionForRemove = true;
        return "请选择一张牌从牌组中移除。";
    }
    if (op == "transform_card") {
        res.completed = false;
        res.needsCardSelectionForTransform = true;
        return "请选择一张牌进行随机蜕变。";
    }
    if ((op == "upgrade_random" || op == "upgrade_random_card")) {
        const int count = (parts.size() >= 2) ? std::max(1, parseIntOr(parts[1], 1)) : 1;
        const auto snap = run.deckForPlayer(actorId);
        std::vector<CardInstanceId> upgIds;
        const int done = run.upgradeRandomCardsForPlayer(actorId, count, &upgIds);
        recordUpgradedChanges(run, actorId, snap, upgIds, res);
        return "随机升级了 " + std::to_string(done) + " 张牌。";
    }
    if (op == "enchant_random" && parts.size() >= 2) {
        const std::string& enchId = parts[1];
        const int count = (parts.size() >= 3) ? parseIntOr(parts[2], 1) : 1;
        const int n = enchantMatchingCards(run, actorId, "Any", enchId, count);
        return "为 " + std::to_string(n) + " 张牌附魔【" + enchId + "】。";
    }
    if (op == "enchant_card_type" && parts.size() >= 3) {
        const int count = (parts.size() >= 4) ? parseIntOr(parts[3], 1) : 1;
        const int n = enchantMatchingCards(run, actorId, parts[1], parts[2], count);
        return "为 " + std::to_string(n) + " 张 " + parts[1] + " 牌附魔【" + parts[2] + "】。";
    }
    if ((op == "heal_percent" || op == "heal_pct") && parts.size() >= 2) {
        const int pct = parseIntOr(parts[1]);
        const int amt = std::max(1, (actor->maxHp() * pct) / 100);
        const int healed = actor->heal(amt);
        return "回复了 " + std::to_string(healed) + " 点生命。";
    }
    if (op == "heal_flat" && parts.size() >= 2) {
        const int h = parseIntOr(parts[1]);
        const int healed = actor->heal(h);
        return "回复了 " + std::to_string(healed) + " 点生命。";
    }
    if ((op == "add_card" || op == "gain_card") && parts.size() >= 2) {
        const bool upg = (parts.size() >= 3 && (parts[2] == "1" || parts[2] == "true" || parts[2] == "upgraded"));
        run.addCardToPlayerDeck(actorId, parts[1], upg);
        return "将【" + cardDisplayName(parts[1]) + (upg ? "+" : "") + "】加入了牌组。";
    }
    if (op == "gain_curse") {
        if (parts.size() >= 2 && !parts[1].empty() && parts[1] != "Random") {
            run.addCardToPlayerDeck(actorId, parts[1], false);
            return "牌组加入了诅咒【" + cardDisplayName(parts[1]) + "】。";
        }
        return "牌组加入了诅咒【" + grantRandomCurse(run, actorId) + "】。";
    }
    if (op == "gain_potion") {
        if (parts.size() >= 2 && !parts[1].empty()) {
            if (ContentDatabase::instance().findPotion(parts[1])) {
                const bool ok = run.grantPotionForPlayer(actorId, parts[1]);
                return ok ? ("获得了药水：【" + potionDisplayName(parts[1]) + "】。") : "药水栏已满。";
            }
            const std::string pn = grantRandomPotionByRarity(run, actorId, parts[1]);
            return pn.empty() ? "药水栏已满。" : ("获得了药水：【" + pn + "】。");
        }
        const std::string pn = grantRandomPotionByRarity(run, actorId, "Random");
        return pn.empty() ? "药水栏已满。" : ("获得了药水：【" + pn + "】。");
    }
    if (op == "gain_specific_potion" && parts.size() >= 2) {
        const int cnt = (parts.size() >= 3) ? std::max(1, parseIntOr(parts[2], 1)) : 1;
        int got = 0;
        for (int i = 0; i < cnt; ++i) {
            if (run.grantPotionForPlayer(actorId, parts[1])) ++got;
        }
        return "获得了 " + std::to_string(got) + " 瓶【" + potionDisplayName(parts[1]) + "】。";
    }
    if (op == "gain_random_potion") {
        const std::string rar = (parts.size() >= 2) ? parts[1] : "Random";
        const int cnt = (parts.size() >= 3) ? std::max(1, parseIntOr(parts[2], 1)) : 1;
        int got = 0;
        for (int i = 0; i < cnt; ++i) {
            if (!grantRandomPotionByRarity(run, actorId, rar).empty()) ++got;
        }
        return (got > 0) ? ("获得了 " + std::to_string(got) + " 瓶随机药水。") : "药水栏已满。";
    }
    if (op == "relic_and_curse" && parts.size() >= 2) {
        const std::string rid = run.grantRandomRelicForPlayer(actorId, RelicTier::Common);
        run.addCardToPlayerDeck(actorId, parts[1], false);
        return "获得遗物：【" + relicDisplayName(rid) + "】，但牌组加入了诅咒【" + cardDisplayName(parts[1]) + "】。";
    }
    if (op == "relic_and_curse_specific" && parts.size() >= 3) {
        run.grantRelicForPlayer(actorId, parts[1]);
        run.addCardToPlayerDeck(actorId, parts[2], false);
        return "获得遗物：【" + relicDisplayName(parts[1]) + "】，并加入诅咒【" + cardDisplayName(parts[2]) + "】。";
    }
    if (op == "pay_gold_heal" && parts.size() >= 3) {
        const int cost = parseIntOr(parts[1]);
        const int pct = parseIntOr(parts[2]);
        actor->gold = std::max(0, actor->gold - cost);
        const int healed = actor->heal(std::max(1, (actor->maxHp() * pct) / 100));
        return "花费 " + std::to_string(cost) + " 金币，回复了 " + std::to_string(healed) + " 点生命。";
    }
    if (op == "pay_gold_remove" && parts.size() >= 2) {
        const int cost = parseIntOr(parts[1]);
        actor->gold = std::max(0, actor->gold - cost);
        res.completed = false;
        res.needsCardSelectionForRemove = true;
        return "花费 " + std::to_string(cost) + " 金币，请选择要移除的牌。";
    }
    if (op == "pay_gold_add_card" && parts.size() >= 3) {
        const int cost = parseIntOr(parts[1]);
        actor->gold = std::max(0, actor->gold - cost);
        run.addCardToPlayerDeck(actorId, parts[2], false);
        return "花费 " + std::to_string(cost) + " 金币，获得【" + cardDisplayName(parts[2]) + "】。";
    }
    if (op == "pay_gold_enchant" && parts.size() >= 3) {
        const int cost = parseIntOr(parts[1]);
        const int cnt = (parts.size() >= 4) ? parseIntOr(parts[3], 1) : 1;
        actor->gold = std::max(0, actor->gold - cost);
        const int n = enchantMatchingCards(run, actorId, "Any", parts[2], cnt);
        return "花费 " + std::to_string(cost) + " 金币，为 " + std::to_string(n) + " 张牌附魔【" + parts[2] + "】。";
    }
    if (op == "pay_gold_potions" && parts.size() >= 3) {
        const int cost = parseIntOr(parts[1]);
        const int cnt = std::max(1, parseIntOr(parts[2], 1));
        actor->gold = std::max(0, actor->gold - cost);
        int got = 0;
        for (int i = 0; i < cnt; ++i) {
            if (!grantRandomPotionByRarity(run, actorId, "Random").empty()) ++got;
        }
        return "花费 " + std::to_string(cost) + " 金币，获得了 " + std::to_string(got) + " 瓶药水。";
    }
    if (op == "pay_gold_random_rare" && parts.size() >= 2) {
        const int cost = parseIntOr(parts[1]);
        actor->gold = std::max(0, actor->gold - cost);
        auto pool = ContentDatabase::instance().cardsByRarity(CardRarity::Rare, actor->characterClass, true, run.isMultiplayer());
        const std::string cname = grantCardFromPool(run, actor, actorId, pool, false);
        return "花费 " + std::to_string(cost) + " 金币，获得稀有牌【" + cname + "】。";
    }
    if (op == "pay_gold_relic" && parts.size() >= 2) {
        const int cost = parseIntOr(parts[1]);
        const RelicTier tier = (parts.size() >= 3)
                                   ? parseRelicTier(parts[2], run.rng().stream(RngChannel::Relic))
                                   : RelicTier::Common;
        actor->gold = std::max(0, actor->gold - cost);
        const std::string rid = run.grantRandomRelicForPlayer(actorId, tier);
        return "花费 " + std::to_string(cost) + " 金币，获得了遗物：【" + relicDisplayName(rid) + "】！";
    }
    if (op == "pay_gold_relic_specific" && parts.size() >= 3) {
        const int cost = parseIntOr(parts[1]);
        actor->gold = std::max(0, actor->gold - cost);
        run.grantRelicForPlayer(actorId, parts[2]);
        return "花费 " + std::to_string(cost) + " 金币，获得了遗物：【" + relicDisplayName(parts[2]) + "】！";
    }
    if (op == "pay_gold_heal_upgrade" && parts.size() >= 3) {
        const int cost = parseIntOr(parts[1]);
        const int healAmt = parseIntOr(parts[2]);
        actor->gold = std::max(0, actor->gold - cost);
        const int healed = actor->heal(healAmt);
        const auto snap = run.deckForPlayer(actorId);
        std::vector<CardInstanceId> upgIds;
        const int upg = run.upgradeRandomCardsForPlayer(actorId, 1, &upgIds);
        recordUpgradedChanges(run, actorId, snap, upgIds, res);
        return "花费 " + std::to_string(cost) + " 金币，回复了 " + std::to_string(healed) +
               " 点生命，并升级了 " + std::to_string(upg) + " 张牌。";
    }
    if (op == "pay_gold_divine" && parts.size() >= 3) {
        const int cost = parseIntOr(parts[1]);
        const int times = std::max(1, parseIntOr(parts[2], 3));
        actor->gold = std::max(0, actor->gold - cost);
        const int bonusGold = times * 15;
        actor->gold += bonusGold;
        const std::string pn = grantRandomPotionByRarity(run, actorId, "Uncommon");
        return "花费 " + std::to_string(cost) + " 金币占卜 " + std::to_string(times) + " 次，获得 " +
               std::to_string(bonusGold) + " 金币" + (pn.empty() ? "。" : ("与【" + pn + "】。"));
    }
    if (op == "curse_and_divine" && parts.size() >= 3) {
        run.addCardToPlayerDeck(actorId, parts[1], false);
        const std::string rid = run.grantRandomRelicForPlayer(actorId, RelicTier::Uncommon);
        return "加入诅咒【" + cardDisplayName(parts[1]) + "】，占卜获得了遗物【" + relicDisplayName(rid) + "】！";
    }
    if (op == "pay_gold_conveyor_dish" && parts.size() >= 2) {
        const int cost = parseIntOr(parts[1]);
        actor->gold = std::max(0, actor->gold - cost);
        const int healed = actor->heal(12);
        actor->increaseMaxHp(2);
        return "花费 " + std::to_string(cost) + " 金币品尝料理，回复 " + std::to_string(healed) + " 生命并提高 2 点最大生命。";
    }
    if (op == "fake_merchant_buy" && parts.size() >= 2) {
        const int cost = parseIntOr(parts[1]);
        actor->gold = std::max(0, actor->gold - cost);
        const std::string rid = run.grantRandomRelicForPlayer(actorId, RelicTier::Common);
        return "花费 " + std::to_string(cost) + " 金币购入仿冒遗物：【" + relicDisplayName(rid) + "】。";
    }
    if (op == "fake_merchant_fight") {
        actor->takeUnblockedHpLoss(10);
        actor->gold += 180;
        const std::string rid = run.grantRandomRelicForPlayer(actorId, RelicTier::Rare);
        return "击败冒牌商人（受 10 点伤害），夺得 180 金币与【" + relicDisplayName(rid) + "】！";
    }
    if (op == "lose_all_gold_relic_specific" && parts.size() >= 2) {
        const int lost = actor->gold;
        actor->gold = 0;
        run.grantRelicForPlayer(actorId, parts[1]);
        return "失去全部 " + std::to_string(lost) + " 金币，获得遗物：【" + relicDisplayName(parts[1]) + "】！";
    }
    if (op == "lose_all_gold_transform" && parts.size() >= 2) {
        const int lost = actor->gold;
        actor->gold = 0;
        const int cnt = std::max(1, parseIntOr(parts[1], 1));
        auto& deck = run.deckForPlayer(actorId);
        int done = 0;
        for (auto& c : deck) {
            if (done >= cnt) break;
            if (!c.isEternal() && run.transformCardInPlayerDeck(actorId, c.uid)) ++done;
        }
        return "失去全部 " + std::to_string(lost) + " 金币，蜕变了 " + std::to_string(done) + " 张牌。";
    }
    if (op == "golden_idol_damage" && parts.size() >= 2) {
        const int pct = parseIntOr(parts[1]);
        const int dmg = std::max(1, (actor->maxHp() * pct) / 100);
        run.grantRelicForPlayer(actorId, "golden_idol");
        actor->takeUnblockedHpLoss(dmg);
        return "获得金神像！同时受到 " + std::to_string(dmg) + " 点陷阱伤害。";
    }
    if (op == "golden_idol_maxhp" && parts.size() >= 2) {
        const int pct = parseIntOr(parts[1]);
        const int loss = std::max(1, (actor->maxHp() * pct) / 100);
        run.grantRelicForPlayer(actorId, "golden_idol");
        actor->decreaseMaxHp(loss);
        return "获得金神像！同时永久减少了 " + std::to_string(loss) + " 点最大生命。";
    }
    if (op == "shining_light" && parts.size() >= 3) {
        const int pct = parseIntOr(parts[1]);
        const int count = parseIntOr(parts[2]);
        const int dmg = std::max(1, (actor->maxHp() * pct) / 100);
        actor->takeUnblockedHpLoss(dmg);
        const auto snap = run.deckForPlayer(actorId);
        std::vector<CardInstanceId> upgIds;
        const int upgraded = run.upgradeRandomCardsForPlayer(actorId, count, &upgIds);
        recordUpgradedChanges(run, actorId, snap, upgIds, res);
        return "失去 " + std::to_string(dmg) + " 点生命，随机升级了 " + std::to_string(upgraded) + " 张牌。";
    }
    if (op == "scrap_ooze" && parts.size() >= 3) {
        const int dmg = parseIntOr(parts[1]);
        const int prob = parseIntOr(parts[2]);
        actor->takeUnblockedHpLoss(dmg);
        if (run.rng().stream(RngChannel::Event).nextInt(0, 99) < prob) {
            const std::string rid = run.grantRandomRelicForPlayer(actorId, RelicTier::Common);
            return "忍受腐蚀，摸到了遗物：【" + relicDisplayName(rid) + "】！";
        }
        return "受到 " + std::to_string(dmg) + " 点伤害，但什么也没有摸到。";
    }
    if (op == "gain_colorless_card") {
        const CardRarity rar = (parts.size() >= 2 && parts[1] == "Rare") ? CardRarity::Rare : CardRarity::Uncommon;
        auto pool = ContentDatabase::instance().colorlessCardsByRarity(rar, run.isMultiplayer());
        if (pool.empty()) pool = ContentDatabase::instance().colorlessCardsByRarity(CardRarity::Uncommon, run.isMultiplayer());
        const std::string cname = grantCardFromPool(run, actor, actorId, pool, false);
        return cname.empty() ? "没有可用的无色牌。" : ("将无色秘典【" + cname + "】加入了牌组。");
    }
    if (op == "gain_random_card") {
        const CardRarity rar = (parts.size() >= 2) ? parseCardRarity(parts[1]) : CardRarity::Common;
        auto pool = ContentDatabase::instance().cardsByRarity(rar, actor->characterClass, true, run.isMultiplayer());
        const std::string cname = grantCardFromPool(run, actor, actorId, pool, false);
        return cname.empty() ? "没有可用卡牌。" : ("将【" + cname + "】加入了牌组。");
    }
    if (op == "gain_random_card_type" && parts.size() >= 2) {
        const CardType want = parseCardType(parts[1]);
        std::vector<const CardDef*> pool;
        for (CardRarity r : {CardRarity::Common, CardRarity::Uncommon, CardRarity::Rare}) {
            for (const auto* d : ContentDatabase::instance().cardsByRarity(r, actor->characterClass, true, run.isMultiplayer())) {
                if (d && d->type == want) pool.push_back(d);
            }
        }
        const std::string cname = grantCardFromPool(run, actor, actorId, pool, false);
        return cname.empty() ? "没有可用卡牌。" : ("将【" + cname + "】加入了牌组。");
    }
    if (op == "gain_random_zero_cost_card") {
        std::vector<const CardDef*> pool;
        for (CardRarity r : {CardRarity::Common, CardRarity::Uncommon, CardRarity::Rare}) {
            for (const auto* d : ContentDatabase::instance().cardsByRarity(r, actor->characterClass, true, run.isMultiplayer())) {
                if (d && !d->xCost && d->cost == 0) pool.push_back(d);
            }
        }
        const std::string cname = grantCardFromPool(run, actor, actorId, pool, false);
        return cname.empty() ? "没有可用的 0 费牌。" : ("获得 0 费牌【" + cname + "】。");
    }
    if (op == "choose_card_from_n" || op == "choose_card_rarity_from_n") {
        const CardRarity rar = (op == "choose_card_rarity_from_n" && parts.size() >= 2)
                                   ? parseCardRarity(parts[1])
                                   : CardRarity::Uncommon;
        auto pool = ContentDatabase::instance().cardsByRarity(rar, actor->characterClass, true, run.isMultiplayer());
        if (pool.empty()) pool = ContentDatabase::instance().cardsByRarity(CardRarity::Common, actor->characterClass, true, run.isMultiplayer());
        const int take = (op == "choose_card_rarity_from_n" && parts.size() >= 4) ? std::max(1, parseIntOr(parts[3], 1))
                         : (op == "choose_card_from_n" && parts.size() >= 3) ? std::max(1, parseIntOr(parts[2], 1))
                         : 1;
        std::string names;
        for (int i = 0; i < take; ++i) {
            const std::string n = grantCardFromPool(run, actor, actorId, pool, false);
            if (!n.empty()) names += (names.empty() ? "" : "、") + ("【" + n + "】");
        }
        return "领悟获得了 " + names + "。";
    }
    if (op == "other_class_card_rewards" && parts.size() >= 2) {
        const CharacterClass cls = parseHeroClass(parts[1], actor->characterClass);
        const int cnt = (parts.size() >= 3) ? std::min(3, std::max(1, parseIntOr(parts[2], 1))) : 1;
        auto pool = ContentDatabase::instance().cardsByRarity(CardRarity::Uncommon, cls, true, run.isMultiplayer());
        if (pool.empty()) pool = ContentDatabase::instance().cardsByRarity(CardRarity::Common, cls, true, run.isMultiplayer());
        const std::string cname = grantCardFromPool(run, actor, actorId, pool, false);
        return "获得跨职业秘卷 " + std::to_string(cnt) + " 份中的【" + cname + "】。";
    }
    if (op == "craft_mad_science") {
        const std::string want = (parts.size() >= 2) ? parts[1] : "Attack";
        const std::string cid = (want == "Skill") ? "finesse" : (want == "Power" ? "magnetism" : "mad_science");
        if (ContentDatabase::instance().findCard(cid)) {
            run.addCardToPlayerDeck(actorId, cid, false);
            return "打造并获得【" + cardDisplayName(cid) + "】。";
        }
        auto pool = ContentDatabase::instance().colorlessCardsByRarity(CardRarity::Uncommon, run.isMultiplayer());
        return "打造并获得【" + grantCardFromPool(run, actor, actorId, pool, false) + "】。";
    }
    if (op == "hp_loss_random_rare" && parts.size() >= 2) {
        const int dmg = parseIntOr(parts[1]);
        actor->takeUnblockedHpLoss(dmg);
        auto pool = ContentDatabase::instance().cardsByRarity(CardRarity::Rare, actor->characterClass, true, run.isMultiplayer());
        if (pool.empty()) pool = ContentDatabase::instance().cardsByRarity(CardRarity::Uncommon, actor->characterClass, true, run.isMultiplayer());
        const std::string cardTitle = grantCardFromPool(run, actor, actorId, pool, true);
        return "失去 " + std::to_string(dmg) + " 点生命，获得已升级的【" + cardTitle + "】！";
    }
    if (op == "hp_loss_colorless_reward" && parts.size() >= 2) {
        const int dmg = parseIntOr(parts[1]);
        actor->takeUnblockedHpLoss(dmg);
        auto pool = ContentDatabase::instance().colorlessCardsByRarity(CardRarity::Uncommon, run.isMultiplayer());
        if (pool.empty()) pool = ContentDatabase::instance().colorlessCardsByRarity(CardRarity::Rare, run.isMultiplayer());
        return "失去 " + std::to_string(dmg) + " 点生命，获得无色牌【" + grantCardFromPool(run, actor, actorId, pool, false) + "】。";
    }
    if (op == "hp_loss_gold_range" && parts.size() >= 4) {
        const int dmg = parseIntOr(parts[1]);
        const int lo = parseIntOr(parts[2]);
        const int hi = std::max(lo, parseIntOr(parts[3]));
        actor->takeUnblockedHpLoss(dmg);
        const int g = run.rng().stream(RngChannel::Event).nextInt(lo, hi);
        actor->gold += g;
        return "失去 " + std::to_string(dmg) + " 点生命，搜刮了 " + std::to_string(g) + " 金币。";
    }
    if (op == "hp_loss_random_potion" && parts.size() >= 2) {
        const int dmg = parseIntOr(parts[1]);
        const int cnt = (parts.size() >= 3) ? std::max(1, parseIntOr(parts[2], 1)) : 1;
        actor->takeUnblockedHpLoss(dmg);
        int got = 0;
        for (int i = 0; i < cnt; ++i) {
            if (!grantRandomPotionByRarity(run, actorId, "Random").empty()) ++got;
        }
        return "失去 " + std::to_string(dmg) + " 点生命，获得 " + std::to_string(got) + " 瓶药水。";
    }
    if (op == "hp_loss_enchant" && parts.size() >= 4) {
        const int dmg = parseIntOr(parts[1]);
        actor->takeUnblockedHpLoss(dmg);
        const int n = enchantMatchingCards(run, actorId, parts[2], parts[3], 1);
        return "失去 " + std::to_string(dmg) + " 点生命，为 " + std::to_string(n) + " 张牌附魔【" + parts[3] + "】。";
    }
    if (op == "hp_loss_transform" && parts.size() >= 2) {
        const int dmg = parseIntOr(parts[1]);
        actor->takeUnblockedHpLoss(dmg);
        res.completed = false;
        res.needsCardSelectionForTransform = true;
        return "失去 " + std::to_string(dmg) + " 点生命，请选择一张牌蜕变。";
    }
    if (op == "hp_loss_upgrade" && parts.size() >= 2) {
        const int dmg = parseIntOr(parts[1]);
        actor->takeUnblockedHpLoss(dmg);
        res.completed = false;
        res.needsCardSelectionForUpgrade = true;
        return "失去 " + std::to_string(dmg) + " 点生命，请选择一张牌升级。";
    }
    if (op == "hp_loss_reroll_remove" && parts.size() >= 2) {
        const int dmg = parseIntOr(parts[1]);
        actor->takeUnblockedHpLoss(dmg);
        res.completed = false;
        res.needsCardSelectionForRemove = true;
        return "失去 " + std::to_string(dmg) + " 点生命，请选择一张牌移除。";
    }
    if (op == "hp_loss_choose_relic" && parts.size() >= 4) {
        const int dmg = parseIntOr(parts[1]);
        actor->takeUnblockedHpLoss(dmg);
        const auto list = splitBy(parts[3], ',');
        if (!list.empty()) {
            const std::string& rid = list[static_cast<std::size_t>(
                run.rng().stream(RngChannel::Relic).nextInt(0, static_cast<int>(list.size()) - 1))];
            run.grantRelicForPlayer(actorId, rid);
            return "失去 " + std::to_string(dmg) + " 点生命，获得了遗物：【" + relicDisplayName(rid) + "】！";
        }
        return "失去 " + std::to_string(dmg) + " 点生命。";
    }
    if (op == "hp_loss_curses_ancient_relic" && parts.size() >= 4) {
        const int dmg = parseIntOr(parts[1]);
        const int curseCnt = std::max(1, parseIntOr(parts[3], 1));
        actor->takeUnblockedHpLoss(dmg);
        for (int i = 0; i < curseCnt; ++i) run.addCardToPlayerDeck(actorId, parts[2], false);
        const std::string rid = run.grantRandomRelicForPlayer(actorId, RelicTier::Ancient);
        return "失去 " + std::to_string(dmg) + " 点生命并加入 " + std::to_string(curseCnt) +
               " 张诅咒，获得了古神遗物【" + relicDisplayName(rid) + "】！";
    }
    if (op == "hp_loss_leave" && parts.size() >= 2) {
        const int dmg = parseIntOr(parts[1]);
        actor->takeUnblockedHpLoss(dmg);
        return "匆忙拒绝离开时受创，失去了 " + std::to_string(dmg) + " 点生命。";
    }
    if (op == "hp_loss_specific_relic" && parts.size() >= 3) {
        const int dmg = parseIntOr(parts[1]);
        actor->takeUnblockedHpLoss(dmg);
        run.grantRelicForPlayer(actorId, parts[2]);
        return "承受了 " + std::to_string(dmg) + " 点伤害，获得了遗物：【" + relicDisplayName(parts[2]) + "】！";
    }
    if (op == "hp_loss_relic_tier" && parts.size() >= 3) {
        const int dmg = parseIntOr(parts[1]);
        const RelicTier tier = parseRelicTier(parts[2], run.rng().stream(RngChannel::Relic));
        actor->takeUnblockedHpLoss(dmg);
        const std::string rid = run.grantRandomRelicForPlayer(actorId, tier);
        return "失去 " + std::to_string(dmg) + " 点生命，获得了遗物：【" + relicDisplayName(rid) + "】！";
    }
    if (op == "gain_max_hp_and_damage" && parts.size() >= 3) {
        const int inc = parseIntOr(parts[1]);
        const int dmg = parseIntOr(parts[2]);
        actor->increaseMaxHp(inc);
        actor->takeUnblockedHpLoss(dmg);
        return "最大生命 +" + std::to_string(inc) + "，但受到 " + std::to_string(dmg) + " 点伤害。";
    }
    if (op == "maxhp_loss_relic" && parts.size() >= 2) {
        const int loss = parseIntOr(parts[1]);
        actor->decreaseMaxHp(loss);
        const std::string rid = run.grantRandomRelicForPlayer(actorId, RelicTier::Rare);
        return "最大生命 -" + std::to_string(loss) + "，获得了遗物：【" + relicDisplayName(rid) + "】！";
    }
    if (op == "maxhp_loss_specific_relic" && parts.size() >= 3) {
        const int loss = parseIntOr(parts[1]);
        actor->decreaseMaxHp(loss);
        run.grantRelicForPlayer(actorId, parts[2]);
        return "最大生命 -" + std::to_string(loss) + "，获得了遗物：【" + relicDisplayName(parts[2]) + "】！";
    }
    if (op == "maxhp_loss_heal_percent" && parts.size() >= 3) {
        const int loss = parseIntOr(parts[1]);
        const int pct = parseIntOr(parts[2]);
        actor->decreaseMaxHp(loss);
        const int healed = actor->heal(std::max(1, (actor->maxHp() * pct) / 100));
        return "最大生命减少了 " + std::to_string(loss) + " 点，回复了 " + std::to_string(healed) + " 点生命。";
    }
    if (op == "maxhp_loss_upgrade_random" && parts.size() >= 3) {
        const int loss = parseIntOr(parts[1]);
        const int count = parseIntOr(parts[2]);
        actor->decreaseMaxHp(loss);
        const auto snap = run.deckForPlayer(actorId);
        std::vector<CardInstanceId> upgIds;
        const int done = run.upgradeRandomCardsForPlayer(actorId, count, &upgIds);
        recordUpgradedChanges(run, actorId, snap, upgIds, res);
        return "最大生命减少 " + std::to_string(loss) + " 点，升级了 " + std::to_string(done) + " 张牌！";
    }
    if (op == "heal_and_card" && parts.size() >= 2) {
        const int healed = actor->heal(parseIntOr(parts[1]));
        auto pool = ContentDatabase::instance().cardsByRarity(CardRarity::Common, actor->characterClass, true, run.isMultiplayer());
        return "回复了 " + std::to_string(healed) + " 点生命，并获得【" + grantCardFromPool(run, actor, actorId, pool, false) + "】！";
    }
    if (op == "heal_and_add_card" && parts.size() >= 3) {
        const int healed = actor->heal(parseIntOr(parts[1]));
        run.addCardToPlayerDeck(actorId, parts[2], false);
        return "回复了 " + std::to_string(healed) + " 点生命，并加入【" + cardDisplayName(parts[2]) + "】。";
    }
    if (op == "heal_and_upgrade" && parts.size() >= 3) {
        const int healed = actor->heal(parseIntOr(parts[1]));
        const auto snap = run.deckForPlayer(actorId);
        std::vector<CardInstanceId> upgIds;
        const int done = run.upgradeRandomCardsForPlayer(actorId, parseIntOr(parts[2], 1), &upgIds);
        recordUpgradedChanges(run, actorId, snap, upgIds, res);
        return "回复了 " + std::to_string(healed) + " 点生命，随机升级了 " + std::to_string(done) + " 张牌。";
    }
    if (op == "heal_full_and_curse" && parts.size() >= 2) {
        const int healed = actor->heal(actor->maxHp());
        run.addCardToPlayerDeck(actorId, parts[1], false);
        return "回复了全部生命（+" + std::to_string(healed) + "），但加入诅咒【" + cardDisplayName(parts[1]) + "】。";
    }
    if (op == "heal_full_and_relic" && parts.size() >= 2) {
        const int healed = actor->heal(actor->maxHp());
        run.grantRelicForPlayer(actorId, parts[1]);
        return "回复了全部生命（+" + std::to_string(healed) + "），并获得遗物【" + relicDisplayName(parts[1]) + "】。";
    }
    if (op == "gold_and_heal" && parts.size() >= 3) {
        const int g = parseIntOr(parts[1]);
        actor->gold += g;
        const int healed = actor->heal(parseIntOr(parts[2]));
        return "获得了 " + std::to_string(g) + " 金币，并回复了 " + std::to_string(healed) + " 点生命。";
    }
    if (op == "gold_range_and_curse" && parts.size() >= 4) {
        const int lo = parseIntOr(parts[1]);
        const int hi = std::max(lo, parseIntOr(parts[2]));
        const int g = run.rng().stream(RngChannel::Event).nextInt(lo, hi);
        actor->gold += g;
        run.addCardToPlayerDeck(actorId, parts[3], false);
        return "获得 " + std::to_string(g) + " 金币，但加入诅咒【" + cardDisplayName(parts[3]) + "】。";
    }
    if (op == "gain_gold_and_random_card" && parts.size() >= 2) {
        const int g = parseIntOr(parts[1]);
        actor->gold += g;
        auto pool = ContentDatabase::instance().cardsByRarity(CardRarity::Uncommon, actor->characterClass, true, run.isMultiplayer());
        return "获得 " + std::to_string(g) + " 金币与【" + grantCardFromPool(run, actor, actorId, pool, false) + "】。";
    }
    if (op == "grant_random_from_list" && parts.size() >= 2) {
        const auto list = splitBy(parts[1], ',');
        if (!list.empty()) {
            const std::string& rid = list[static_cast<std::size_t>(
                run.rng().stream(RngChannel::Relic).nextInt(0, static_cast<int>(list.size()) - 1))];
            run.grantRelicForPlayer(actorId, rid);
            return "获得了遗物：【" + relicDisplayName(rid) + "】！";
        }
        return "";
    }
    if (op == "grant_random_relic_and_random_curse") {
        const std::string rid = run.grantRandomRelicForPlayer(actorId, RelicTier::Rare);
        const std::string cname = grantRandomCurse(run, actorId);
        return "获得遗物【" + relicDisplayName(rid) + "】，并加入诅咒【" + cname + "】。";
    }
    if (op == "curse_and_enchant_exhaust" && parts.size() >= 3) {
        run.addCardToPlayerDeck(actorId, parts[1], false);
        const int n = enchantMatchingCards(run, actorId, "Any", parts[2], 2);
        return "加入诅咒【" + cardDisplayName(parts[1]) + "】，为 " + std::to_string(n) + " 张牌附魔【" + parts[2] + "】。";
    }
    if ((op == "curse_and_pet" || op == "hp_percent_and_pet") && parts.size() >= 3) {
        if (op == "curse_and_pet") {
            run.addCardToPlayerDeck(actorId, parts[1], false);
        } else {
            const int pct = parseIntOr(parts[1], 5);
            actor->takeUnblockedHpLoss(std::max(1, (actor->maxHp() * pct) / 100));
        }
        if (parts.size() >= 4) actor->gold += parseIntOr(parts[3]);
        return "与神秘伙伴【" + parts[2] + "】结成契约！";
    }
    if (op == "duplicate_deck_and_curse" && parts.size() >= 2) {
        run.addCardToPlayerDeck(actorId, parts[1], false);
        auto& deck = run.deckForPlayer(actorId);
        if (!deck.empty()) {
            const std::string copyId = deck.front().defId;
            run.addCardToPlayerDeck(actorId, copyId, deck.front().upgraded);
        }
        return "复制了牌组秘卷，并加入诅咒【" + cardDisplayName(parts[1]) + "】。";
    }
    if (op == "remove_cards_and_curse" && parts.size() >= 3) {
        const int rem = std::max(1, parseIntOr(parts[1], 1));
        auto& deck = run.deckForPlayer(actorId);
        int done = 0;
        for (int i = 0; i < rem; ++i) {
            auto it = std::find_if(deck.begin(), deck.end(), [](const CardInstance& c) { return !c.isEternal(); });
            if (it == deck.end()) break;
            deck.erase(it);
            ++done;
        }
        run.addCardToPlayerDeck(actorId, parts[2], false);
        return "移除了 " + std::to_string(done) + " 张牌，并加入诅咒【" + cardDisplayName(parts[2]) + "】。";
    }
    if (op == "remove_specific_random_card") {
        auto& deck = run.deckForPlayer(actorId);
        std::vector<std::size_t> candidates;
        for (std::size_t i = 0; i < deck.size(); ++i) {
            if (!deck[i].isEternal()) candidates.push_back(i);
        }
        if (!candidates.empty()) {
            const std::size_t pick = candidates[static_cast<std::size_t>(
                run.rng().stream(RngChannel::Card).nextInt(0, static_cast<int>(candidates.size()) - 1))];
            const std::string name = deck[pick].displayName();
            deck.erase(deck.begin() + static_cast<std::ptrdiff_t>(pick));
            return "移除了【" + name + "】。";
        }
        return "没有可移除的牌。";
    }
    if (op == "downgrade_random_card" || op == "downgrade_and_upgrade") {
        auto& deck = run.deckForPlayer(actorId);
        const int downCnt = (parts.size() >= 2) ? parseIntOr(parts[1], 1) : 1;
        std::vector<CardInstance*> upgPool;
        for (auto& c : deck) {
            if (c.upgraded) upgPool.push_back(&c);
        }
        run.rng().stream(RngChannel::Card).shuffle(upgPool);
        int down = 0;
        for (std::size_t i = 0; i < upgPool.size() && down < downCnt; ++i) {
            upgPool[i]->upgraded = false;
            ++down;
        }
        if (op == "downgrade_and_upgrade") {
            const int upCnt = (parts.size() >= 3) ? parseIntOr(parts[2], 1) : 1;
            const auto snap = deck;
            std::vector<CardInstanceId> upgIds;
            const int up = run.upgradeRandomCardsForPlayer(actorId, upCnt, &upgIds);
            recordUpgradedChanges(run, actorId, snap, upgIds, res);
            return "降级 " + std::to_string(down) + " 张牌，随机升级 " + std::to_string(up) + " 张牌。";
        }
        return "降级了 " + std::to_string(down) + " 张牌。";
    }
    if (op == "merge_basics" && parts.size() >= 4) {
        const std::string& needle = parts[1];
        const int count = std::max(1, parseIntOr(parts[2], 2));
        auto& deck = run.deckForPlayer(actorId);
        int removed = 0;
        for (auto it = deck.begin(); it != deck.end() && removed < count;) {
            if (it->defId.find(needle) != std::string::npos && !it->isEternal()) {
                it = deck.erase(it);
                ++removed;
            } else {
                ++it;
            }
        }
        run.addCardToPlayerDeck(actorId, parts[3], false);
        return "融汇了 " + std::to_string(removed) + " 张基础牌为【" + cardDisplayName(parts[3]) + "】。";
    }
    if (op == "transform_starter_into" && parts.size() >= 2) {
        auto& deck = run.deckForPlayer(actorId);
        for (auto& c : deck) {
            const auto* d = c.def();
            if (d && d->rarity == CardRarity::Basic && !c.isEternal()) {
                c.defId = parts[1];
                c.upgraded = false;
                return "将一张基础牌蜕变为【" + cardDisplayName(parts[1]) + "】。";
            }
        }
        run.addCardToPlayerDeck(actorId, parts[1], false);
        return "获得了【" + cardDisplayName(parts[1]) + "】。";
    }
    if (op == "lose_random_potion_max_hp" && parts.size() >= 2) {
        if (!actor->potions.empty()) {
            const int slot = run.rng().stream(RngChannel::Potion).nextInt(0, static_cast<int>(actor->potions.size()) - 1);
            run.discardPotionForPlayer(actorId, slot);
        }
        const int inc = parseIntOr(parts[1]);
        actor->increaseMaxHp(inc);
        return "献出 1 瓶药水，最大生命提高了 " + std::to_string(inc) + " 点。";
    }
    if (op == "lose_card_grant_relic" && parts.size() >= 3) {
        auto& deck = run.deckForPlayer(actorId);
        auto it = std::find_if(deck.begin(), deck.end(), [&](const CardInstance& c) { return c.defId == parts[1]; });
        if (it != deck.end()) deck.erase(it);
        run.grantRelicForPlayer(actorId, parts[2]);
        return "交出【" + cardDisplayName(parts[1]) + "】，获得遗物【" + relicDisplayName(parts[2]) + "】。";
    }
    if (op == "lose_card_potions_relics" && parts.size() >= 4) {
        auto& deck = run.deckForPlayer(actorId);
        auto it = std::find_if(deck.begin(), deck.end(), [&](const CardInstance& c) { return c.defId == parts[1]; });
        if (it != deck.end()) deck.erase(it);
        const int pCnt = std::max(0, parseIntOr(parts[2]));
        const int rCnt = std::max(0, parseIntOr(parts[3]));
        for (int i = 0; i < pCnt; ++i) grantRandomPotionByRarity(run, actorId, "Random");
        for (int i = 0; i < rCnt; ++i) run.grantRandomRelicForPlayer(actorId, RelicTier::Uncommon);
        return "交出【" + cardDisplayName(parts[1]) + "】，获得了 " + std::to_string(pCnt) + " 瓶药水与 " + std::to_string(rCnt) + " 件遗物！";
    }
    if (op == "trade_potion_for_relic") {
        if (!actor->potions.empty()) run.discardPotionForPlayer(actorId, 0);
        const std::string rid = run.grantRandomRelicForPlayer(actorId, RelicTier::Common);
        return "以药水换取了遗物：【" + relicDisplayName(rid) + "】！";
    }
    if (op == "trade_potion_for_upgraded_card") {
        if (!actor->potions.empty()) run.discardPotionForPlayer(actorId, 0);
        const CardRarity rar = (parts.size() >= 2) ? parseCardRarity(parts[1]) : CardRarity::Uncommon;
        auto pool = ContentDatabase::instance().cardsByRarity(rar, actor->characterClass, true, run.isMultiplayer());
        return "以药水换取了已升级卡牌【" + grantCardFromPool(run, actor, actorId, pool, true) + "】。";
    }
    if (op == "trade_relic_for_relics") {
        if (!actor->relics.empty()) {
            const int idx = run.rng().stream(RngChannel::Relic).nextInt(0, static_cast<int>(actor->relics.size()) - 1);
            actor->relics.erase(actor->relics.begin() + idx);
        }
        const int gain = (parts.size() >= 3) ? std::max(1, parseIntOr(parts[2], 2)) : 2;
        std::string got;
        for (int i = 0; i < gain; ++i) {
            const std::string rid = run.grantRandomRelicForPlayer(actorId, RelicTier::Common);
            if (!rid.empty()) got += (got.empty() ? "" : "、") + ("【" + relicDisplayName(rid) + "】");
        }
        return "献出 1 件遗物，换得了 " + got + "！";
    }
    if (op == "colossal_flower_delve" && parts.size() >= 5) {
        const int dmg = parseIntOr(parts[1]);
        actor->takeUnblockedHpLoss(dmg);
        run.grantRelicForPlayer(actorId, parts[4]);
        return "深入巨花承受 " + std::to_string(dmg) + " 点伤害，采得【" + relicDisplayName(parts[4]) + "】！";
    }
    if (op == "dummy_challenge" && parts.size() >= 4) {
        const std::string& kind = parts[3];
        if (kind == "potion") {
            const std::string pn = grantRandomPotionByRarity(run, actorId, "Uncommon");
            return pn.empty() ? "完成试炼！" : ("完成试炼，获得药水【" + pn + "】！");
        }
        if (kind == "relic") {
            const std::string rid = run.grantRandomRelicForPlayer(actorId, RelicTier::Common);
            return "完成试炼，获得遗物【" + relicDisplayName(rid) + "】！";
        }
        actor->gold += 50;
        return "完成试炼，获得 50 金币！";
    }
    if (op == "event_combat_grant_card" && parts.size() >= 3) {
        actor->takeUnblockedHpLoss(8);
        run.addCardToPlayerDeck(actorId, parts[2], false);
        return "历经遭遇战（受 8 点伤害），获得【" + cardDisplayName(parts[2]) + "】！";
    }
    if (op == "event_combat_relic_potion") {
        actor->takeUnblockedHpLoss(10);
        const std::string rid = run.grantRandomRelicForPlayer(actorId, RelicTier::Uncommon);
        const std::string pn = grantRandomPotionByRarity(run, actorId, "Common");
        return "历经遭遇战（受 10 点伤害），获得遗物【" + relicDisplayName(rid) + "】" +
               (pn.empty() ? "。" : ("与药水【" + pn + "】。"));
    }
    if (op == "rest_heal_and_fight") {
        const int healed = actor->heal(18);
        actor->takeUnblockedHpLoss(6);
        return "短暂歇息回复 " + std::to_string(healed) + " 点生命，击退偷袭（受 6 点伤害）。";
    }
    if (op == "trial_verdict") {
        const std::string verdict = (parts.size() >= 2) ? parts[1] : "innocent";
        if (verdict == "guilty") {
            actor->gold += 120;
            run.addCardToPlayerDeck(actorId, "guilty", false);
            return "宣判有罪：获得 120 金币并加入【有罪】。";
        }
        const std::string rid = run.grantRandomRelicForPlayer(actorId, RelicTier::Uncommon);
        return "宣判无罪：获得遗物【" + relicDisplayName(rid) + "】。";
    }
    if (op == "instant_defeat_singleplayer") {
        if (!run.isMultiplayer()) {
            actor->takeUnblockedHpLoss(actor->hp() + 1);
            return "你在绝望的凝视中倒下了……";
        }
        actor->takeUnblockedHpLoss(15);
        return "队友的呼唤拉回了你的神智（失去 15 点生命）。";
    }

    return "";
}

} // namespace

bool EventModel::isChoiceAvailable(const RunState& run, const EventChoiceDef& choice) {
    return isChoiceAvailableForPlayer(run, run.localPlayerId(), choice);
}

bool EventModel::isChoiceAvailableForPlayer(const RunState& run, PlayerId pid, const EventChoiceDef& choice) {
    const Player* p = run.findPlayerById(pid);
    if (!p) p = &run.player();
    return p->gold >= choice.minGold;
}

EventExecutionResult EventModel::applyChoice(RunState& run, const EventChoiceDef& choice) {
    return applyChoiceForPlayer(run, run.localPlayerId(), choice);
}

EventExecutionResult EventModel::applyChoiceForPlayer(RunState& run, PlayerId pid, const EventChoiceDef& choice) {
    EventExecutionResult res;
    Player* actor = run.findPlayerById(pid);
    if (!actor) actor = &run.player();
    const PlayerId actorId = actor->uid;

    if (!isChoiceAvailableForPlayer(run, actorId, choice)) {
        res.completed = false;
        res.summaryText = "金币不足，无法选择该项。";
        return res;
    }

    const auto segments = splitBy(choice.effect, ';');
    if (segments.empty()) return res;

    std::string combined;
    for (const auto& seg : segments) {
        if (seg.empty()) continue;
        const std::string partMsg = executeSingleSegment(run, actor, actorId, seg, res);
        if (!partMsg.empty()) {
            if (!combined.empty()) combined += "；";
            combined += partMsg;
        }
    }
    res.summaryText = combined;
    return res;
}

} // namespace spire
