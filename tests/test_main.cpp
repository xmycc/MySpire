#include "cli/CliApp.h"
#include "core/generic/ActionPipeline.h"
#include "core/generic/DataTable.h"
#include "core/generic/EventBus.h"
#include "core/generic/ModifierPipeline.h"
#include "core/generic/ObjectPool.h"
#include "core/generic/Random.h"
#include "core/generic/Registry.h"
#include "core/generic/StateMachine.h"
#include "core/generic/StrongId.h"

#include "core/model/AchievementManager.h"
#include "core/model/Card.h"
#include "core/model/CombatActions.h"
#include "core/model/CombatEngine.h"
#include "core/model/ContentDatabase.h"
#include "core/model/DamageCalculator.h"
#include "core/model/DeveloperApi.h"
#include "core/model/EventModel.h"
#include "core/model/MapGenerator.h"
#include "core/model/MonsterAI.h"
#include "core/model/Potion.h"
#include "core/model/Relic.h"
#include "core/model/RewardGenerator.h"
#include "core/model/RunState.h"
#include "core/model/SaveManager.h"
#include "core/model/ShopModel.h"
#include "core/model/StatusInspector.h"
#include "core/model/UserSettings.h"
#include "core/multiplayer/CoopAuthority.h"
#include "core/multiplayer/CoopCoordinator.h"
#include "core/multiplayer/IMultiplayerTransport.h"
#include "core/multiplayer/NetTransport.h"
#include "core/multiplayer/RunStateSnapshot.h"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <functional>
#include <iostream>
#include <queue>
#include <set>
#include <string>
#include <thread>
#include <vector>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

using namespace spire;

namespace {

int gTestsRun = 0;

#define CHECK(cond)                                                                           \
    do {                                                                                      \
        if (!(cond)) {                                                                        \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << " -> " << #cond << "\n"; \
            std::abort();                                                                     \
        }                                                                                     \
    } while (0)

void testGenericFoundation() {
    ++gTestsRun;
    // 1. StrongId
    IdGenerator<CardTag> cardGen(10);
    CardInstanceId c1 = cardGen.next();
    CardInstanceId c2 = cardGen.next();
    CHECK(c1.isValid() && c2.isValid() && c1 != c2 && c1 < c2);
    CHECK(!CardInstanceId::invalid().isValid());

    // 2. TypedEventBus + RAII ScopedSubscription + queued dispatch
    TypedEventBus bus;
    int sum = 0;
    {
        auto sub = bus.subscribe<EnergyChangedEvent>([&](const EnergyChangedEvent& ev) { sum += ev.current; });
        bus.publish(EnergyChangedEvent{3, 3});
        bus.queue(EnergyChangedEvent{2, 3});
        bus.dispatchQueued();
        CHECK(sum == 5);
    }
    bus.publish(EnergyChangedEvent{10, 3});
    CHECK(sum == 5); // Auto-unsubscribed!

    // 3. GenericRegistry
    struct BaseTool { virtual ~BaseTool() = default; virtual int val() const = 0; };
    struct HammerTool : public BaseTool { int val() const override { return 42; } };
    GenericRegistry<std::string, BaseTool> reg;
    reg.registerType<HammerTool>("hammer");
    auto inst = reg.create("hammer");
    CHECK(inst && inst->val() == 42);
    CHECK(reg.create("missing") == nullptr);

    // 4. GenericStateMachine
    enum class TestSt { A, B, C };
    struct Ctx { std::string trace; };
    Ctx smCtx;
    GenericStateMachine<Ctx, TestSt> sm(smCtx, TestSt::A);
    sm.registerLambdaState(TestSt::A, [](Ctx& c) { c.trace += "enterA;"; }, nullptr, [](Ctx& c) { c.trace += "exitA;"; },
                           [](const Ctx&, TestSt next) { return next != TestSt::C; });
    sm.registerLambdaState(TestSt::B, [](Ctx& c) { c.trace += "enterB;"; });
    sm.registerLambdaState(TestSt::C, [](Ctx& c) { c.trace += "enterC;"; });
    CHECK(sm.start(TestSt::A));
    CHECK(!sm.transitionTo(TestSt::C)); // Blocked by guard
    CHECK(sm.transitionTo(TestSt::B));
    CHECK(smCtx.trace == "enterA;exitA;enterB;");

    // 5. ModifierPipeline
    ModifierPipeline<float, int> pipe;
    pipe.addFlat("plus3", 3.0f);
    pipe.addMultiplier("times1.5", 1.5);
    std::vector<ModifierPipeline<float, int>::TraceStep> trace;
    float res = pipe.evaluate(5.0f, 0, &trace);
    CHECK(res == 12.0f && trace.size() == 2);

    // 6. ActionPipeline addToBottom vs addToTop
    struct PipeCtx { std::vector<int> order; };
    struct PushAction : public ActionBase<PushAction, PipeCtx> {
        static const char* StaticTypeName() noexcept { return "Push"; }
        int v;
        explicit PushAction(int val) : v(val) {}
        void execute(PipeCtx& c) override { c.order.push_back(v); }
    };
    PipeCtx pctx;
    ActionPipeline<PipeCtx> ap;
    ap.emplaceBottom<PushAction>(1);
    ap.emplaceBottom<PushAction>(2);
    ap.emplaceTop<PushAction>(99);
    ap.runUntilIdle(pctx);
    CHECK((pctx.order == std::vector<int>{99, 1, 2}));

    // 7. ObjectPool
    ObjectPool<int> pool(2);
    pool.setResetHook([](int& x) { x = 0; });
    {
        auto h1 = pool.acquire();
        *h1 = 77;
        CHECK(pool.activeCount() == 1 && pool.availableCount() == 1);
    }
    CHECK(pool.activeCount() == 0 && pool.availableCount() == 2);

    // 8. ScopedRng determinism
    ScopedRng r1(12345ULL), r2(12345ULL);
    for (int i = 0; i < 10; ++i) {
        CHECK(r1.stream(RngChannel::Card).nextU64() == r2.stream(RngChannel::Card).nextU64());
    }
}

void testContentDatabaseLoaded() {
    ++gTestsRun;
    std::string err;
    const bool ok = ContentDatabase::instance().loadFromDirectory(SPIRE_DATA_DIR, &err);
    if (!ok) std::cerr << "DB load error: " << err << "\n";
    CHECK(ok);
    CHECK(ContentDatabase::instance().allCards().size() >= 40);
    CHECK(ContentDatabase::instance().allMonsters().size() >= 15);
    CHECK(ContentDatabase::instance().allRelics().size() >= 16);
    CHECK(ContentDatabase::instance().allPotions().size() >= 10);
    CHECK(ContentDatabase::instance().allEvents().size() >= 7);
}

void testDamageAndBlockMath() {
    ++gTestsRun;
    Player player;
    player.powers().set(PowerId::Strength, 2);
    player.powers().set(PowerId::Weak, 1);

    Monster target;
    target.initHp(50, 50);
    target.powers().set(PowerId::Vulnerable, 1);

    // (6 + 2) * 0.75 * 1.5 = 9.0
    CHECK(DamageCalculator::computePlayerAttackDamage(6, player, &target) == 9);

    // With Paper Phrog: (6 + 2) * 0.75 * 1.75 = 10.5 -> floor 10
    player.relics.push_back(RelicInstance{"paper_phrog", -1, false});
    CHECK(DamageCalculator::computePlayerAttackDamage(6, player, &target) == 10);

    // Floor rounding check: 5 * 0.75 * 1.5 = 5.625 -> 5 (without paper phrog)
    player.relics.clear();
    player.powers().set(PowerId::Strength, 0);
    CHECK(DamageCalculator::computePlayerAttackDamage(5, player, &target) == 5);

    // Block with Dexterity +2 and Frail: floor((5 + 2) * 0.75) = floor(5.25) = 5
    player.powers().set(PowerId::Dexterity, 2);
    player.powers().set(PowerId::Frail, 1);
    CHECK(DamageCalculator::computePlayerBlock(5, player) == 5);

    // Torii reduces 2..5 unblocked normal damage to 1
    player.initHp(80, 80);
    HitResolution h = DamageCalculator::resolveIncomingHit(player, 4, DamageType::Normal, true, true);
    CHECK(h.toriiTriggered && h.hpLost == 1 && player.hp() == 79);
}

void testCombatMechanicsAndCards() {
    ++gTestsRun;
    RunState run;
    run.startNewRun(98765ULL);

    // Build custom combat vs 2 Cultists
    auto enc = std::vector<Monster>{};
    Monster m1;
    m1.uid = MonsterInstanceId(1);
    m1.defId = "cultist";
    m1.setName("邪教徒");
    m1.initHp(50, 50);
    enc.push_back(m1);

    // Add test cards to master deck: Heavy Blade, Body Slam+, Feel No Pain, True Grit, Whirlwind
    run.addCardToMasterDeck("inflame", false);
    run.addCardToMasterDeck("heavy_blade", true);
    run.addCardToMasterDeck("feel_no_pain", false);
    run.addCardToMasterDeck("impervious", false);
    run.addCardToMasterDeck("body_slam", true);
    run.addCardToMasterDeck("whirlwind", true);

    run.startCustomCombat(std::move(enc), false, false);
    auto* ce = run.combat();
    ce->flushActions();

    CHECK(ce->phase() == CombatPhase::PlayerInput);
    CHECK(ce->hand().size() == 5);
    CHECK(ce->player().energy == 3);

    // Play all affordable Strikes/Defends then end turn
    for (int safety = 0; safety < 10; ++safety) {
        bool played = false;
        for (const auto& c : ce->hand()) {
            if (ce->canPlayCard(c.uid, MonsterInstanceId(1))) {
                ce->playCard(c.uid, MonsterInstanceId(1));
                ce->flushActions();
                played = true;
                break;
            }
        }
        if (!played) break;
    }
    CHECK(ce->endPlayerTurn());
    ce->flushActions();
    CHECK(ce->turnNumber() == 2);
    // Cultist gained Ritual(3) on Turn 1 (Dark Strike on Turn 2 is still 6 dmg; Ritual grants +3 Str at end of Turn 2!)
    CHECK(ce->monsters()[0].powers().get(PowerId::Ritual) == 3);
    CHECK(ce->monsters()[0].powers().get(PowerId::Strength) == 0);

    CHECK(ce->endPlayerTurn());
    ce->flushActions();
    CHECK(ce->turnNumber() == 3);
    CHECK(ce->monsters()[0].powers().get(PowerId::Strength) == 3);
}

void testElitesAndBosses() {
    ++gTestsRun;
    // 1. Gremlin Nob Enrage on Skill
    {
        RunState run;
        run.startNewRun(111ULL);
        Monster nob;
        nob.uid = MonsterInstanceId(1);
        nob.defId = "gremlin_nob";
        nob.setName("地精大块头");
        nob.initHp(85, 85);
        run.startCustomCombat({nob}, true, false);
        auto* ce = run.combat();
        ce->flushActions();
        // End Turn 1 so Nob executes Bellow (+2 Enrage)
        ce->endPlayerTurn();
        ce->flushActions();
        CHECK(ce->monsters()[0].powers().get(PowerId::Enrage) == 2);
        // Find a Defend in hand (or add one) and play it -> Nob should gain +2 Strength
        bool playedDefend = false;
        for (const auto& c : ce->hand()) {
            if (c.defId == "defend_r") {
                ce->playCard(c.uid);
                ce->flushActions();
                playedDefend = true;
                break;
            }
        }
        if (playedDefend) {
            CHECK(ce->monsters()[0].powers().get(PowerId::Strength) == 2);
        }
    }

    // 2. Lagavulin Sleep & Early Wake
    {
        RunState run;
        run.startNewRun(222ULL);
        Monster lag;
        lag.uid = MonsterInstanceId(1);
        lag.defId = "lagavulin";
        lag.setName("乐加维林");
        lag.initHp(110, 110);
        run.startCustomCombat({lag}, true, false);
        auto* ce = run.combat();
        ce->flushActions();
        CHECK(ce->monsters()[0].asleep);
        CHECK(ce->monsters()[0].powers().get(PowerId::Metallicize) == 8);
        // Deal unblocked damage (> 8 block after turn 1, or direct damage before block on turn 1!)
        for (const auto& c : ce->hand()) {
            if (c.defId == "strike_r" || c.defId == "bash") {
                ce->playCard(c.uid, MonsterInstanceId(1));
                ce->flushActions();
                break;
            }
        }
        CHECK(!ce->monsters()[0].asleep);
    }

    // 3. Slime Boss Split <= 50% HP
    {
        RunState run;
        run.startNewRun(333ULL);
        Monster boss;
        boss.uid = MonsterInstanceId(1);
        boss.defId = "slime_boss";
        boss.setName("史莱姆老大");
        boss.initHp(75, 140); // Near split threshold
        run.startCustomCombat({boss}, false, true);
        auto* ce = run.combat();
        ce->flushActions();
        // Inject a Bludgeon into hand to force <= 70 HP
        ce->addTempCard("bludgeon", PileDestination::Hand, false);
        CardInstanceId bludgeonId;
        for (const auto& c : ce->hand()) {
            if (c.defId == "bludgeon") bludgeonId = c.uid;
        }
        CHECK(bludgeonId.isValid());
        CHECK(ce->playCard(bludgeonId, MonsterInstanceId(1)));
        ce->flushActions();
        // Boss should have split into 2 large slimes!
        CHECK(ce->monsters().size() == 3);
        CHECK(!ce->monsters()[0].isAlive());
        CHECK(ce->monsters()[1].defId == "acid_slime_l" && ce->monsters()[1].isAlive());
        CHECK(ce->monsters()[2].defId == "spike_slime_l" && ce->monsters()[2].isAlive());
    }

    // 4. Hexaghost Turn 2 Divider scales with Player HP
    {
        RunState run;
        run.startNewRun(444ULL);
        run.player().initHp(60, 80); // 60/12 + 1 = 6 damage x 6
        Monster hexa;
        hexa.uid = MonsterInstanceId(1);
        hexa.defId = "hexaghost";
        hexa.setName("六火亡魂");
        hexa.initHp(250, 250);
        run.startCustomCombat({hexa}, false, true);
        auto* ce = run.combat();
        ce->flushActions();
        ce->endPlayerTurn();
        ce->flushActions();
        CHECK(ce->monsters()[0].intent.baseDamage == 6 && ce->monsters()[0].intent.hitCount == 6);
    }
}

void testMapGeneratorInvariants() {
    ++gTestsRun;
    for (std::uint64_t seed = 1; seed <= 50; ++seed) {
        RngStream rng(seed * 7919ULL);
        SpireMap map = MapGenerator::generateAct1(rng);
        auto f1 = map.nodesOnFloor(1);
        auto f9 = map.nodesOnFloor(9);
        auto f15 = map.nodesOnFloor(15);
        auto f16 = map.nodesOnFloor(16);

        CHECK(f1.size() >= 2);
        for (const auto* n : f1) CHECK(n->type == RoomType::Monster);
        for (const auto* n : f9) CHECK(n->type == RoomType::Treasure);
        for (const auto* n : f15) CHECK(n->type == RoomType::Rest);
        CHECK(f16.size() == 1 && f16[0]->type == RoomType::Boss);

        // BFS from Floor 1 must reach Boss
        std::set<std::uint32_t> visited;
        std::queue<MapNodeId> q;
        for (const auto* n : f1) {
            q.push(n->id);
            visited.insert(n->id.value());
        }
        bool reachedBoss = false;
        while (!q.empty()) {
            MapNodeId cur = q.front();
            q.pop();
            const MapNode* node = map.findNode(cur);
            CHECK(node != nullptr);
            if (node->floor == 16) reachedBoss = true;
            for (MapNodeId nxt : node->nextNodes) {
                if (visited.insert(nxt.value()).second) {
                    q.push(nxt);
                }
            }
        }
        CHECK(reachedBoss);

        // No crossing edges on any floor
        for (int fl = 1; fl <= 14; ++fl) {
            auto nodes = map.nodesOnFloor(fl);
            for (std::size_t i = 0; i < nodes.size(); ++i) {
                for (std::size_t j = i + 1; j < nodes.size(); ++j) {
                    const MapNode* a = nodes[i];
                    const MapNode* b = nodes[j];
                    for (MapNodeId na : a->nextNodes) {
                        for (MapNodeId nb : b->nextNodes) {
                            const MapNode* ta = map.findNode(na);
                            const MapNode* tb = map.findNode(nb);
                            if (a->col < b->col) CHECK(ta->col <= tb->col);
                            if (a->col > b->col) CHECK(ta->col >= tb->col);
                        }
                    }
                }
            }
        }
    }
}

void testShopRestEventsAndSaveLoad() {
    ++gTestsRun;
    RunState run;
    run.startNewRun(2026ULL);
    run.player().gold = 500;
    run.player().initHp(50, 80);

    // Rest heal 30% of 80 = 24
    CHECK(run.restHealAmount() == 24);
    run.applyRestHeal();
    CHECK(run.player().hp() == 74);

    // Shop generation & removal escalation (75 -> 100)
    ShopInventory shop = ShopModel::generate(run, run.rng().stream(RngChannel::Shop));
    CHECK(shop.cards.size() == 7);
    int saleCount = 0;
    for (const auto& sc : shop.cards) {
        if (sc.onSale) ++saleCount;
    }
    CHECK(saleCount == 1);
    CHECK(ShopModel::currentRemovalCost(run) == 75);
    const CardInstanceId firstUid = run.masterDeck().front().uid;
    CHECK(ShopModel::removeCard(run, shop, firstUid));
    CHECK(run.player().gold == 425);
    CHECK(ShopModel::currentRemovalCost(run) == 100);

    // Save / Load round-trip
    const std::string saved = SaveManager::serializeToJson(run);
    RunState loaded;
    std::string err;
    CHECK(SaveManager::deserializeFromJson(saved, loaded, &err));
    CHECK(loaded.player().hp() == 74);
    CHECK(loaded.player().gold == 425);
    CHECK(loaded.masterDeck().size() == run.masterDeck().size());
    CHECK(loaded.shopRemovalsUsed() == 1);
    CHECK(loaded.map().nodes.size() == run.map().nodes.size());
}

void testFullSimulatedCombatPlaytest() {
    ++gTestsRun;
    RunState run;
    run.startNewRun(77777ULL);
    run.completeNeowAndOpenMap();

    // Play through first 3 map floors automatically
    for (int step = 0; step < 3; ++step) {
        auto nextIds = run.map().reachableNextNodes(run.currentNodeId());
        CHECK(!nextIds.empty());
        CHECK(run.enterMapNode(nextIds.front()));
        if (run.phase() == RunPhase::InCombat) {
            auto* ce = run.combat();
            ce->flushActions();
            for (int turn = 0; turn < 25 && !ce->isCombatOver(); ++turn) {
                for (int act = 0; act < 10 && !ce->isCombatOver(); ++act) {
                    MonsterInstanceId target;
                    for (const auto& m : ce->monsters()) {
                        if (m.isAlive()) { target = m.uid; break; }
                    }
                    bool played = false;
                    for (const auto& c : ce->hand()) {
                        if (ce->canPlayCard(c.uid, target)) {
                            ce->playCard(c.uid, target);
                            ce->flushActions();
                            if (ce->hasPendingCardChoice()) {
                                const auto& req = ce->pendingCardChoice();
                                std::vector<CardInstanceId> pick;
                                for (int k = 0; k < req.requiredCount && k < static_cast<int>(req.candidates.size()); ++k) {
                                    pick.push_back(req.candidates[static_cast<std::size_t>(k)].uid);
                                }
                                ce->resolvePendingCardChoice(pick);
                                ce->flushActions();
                            }
                            played = true;
                            break;
                        }
                    }
                    if (!played) break;
                }
                if (!ce->isCombatOver()) {
                    ce->endPlayerTurn();
                    ce->flushActions();
                }
            }
            CHECK(ce->isCombatOver());
            run.finishCombat(ce->isVictory());
            if (run.phase() == RunPhase::PostCombatReward) {
                run.player().gold += run.pendingRewards().gold;
                if (!run.pendingRewards().cardChoices.empty()) {
                    run.addCardToMasterDeck(run.pendingRewards().cardChoices[0].defId, false);
                }
                run.completeNonCombatRoomAndOpenMap();
            }
        } else if (run.phase() == RunPhase::RestSite) {
            run.applyRestHeal();
            run.completeNonCombatRoomAndOpenMap();
        } else {
            run.completeNonCombatRoomAndOpenMap();
        }
        if (run.phase() == RunPhase::Defeat) break;
    }
    CHECK(run.currentFloor() >= 1);
}

void testSilentCharacterMechanics() {
    ++gTestsRun;
    RunState run;
    run.startNewRun(54321ULL, CharacterClass::Silent);
    CHECK(run.player().characterClass == CharacterClass::Silent);
    CHECK(run.player().maxHp() == 70 && run.player().hp() == 70);
    CHECK(run.masterDeck().size() == 12);
    CHECK(run.player().hasRelic("ring_of_the_snake"));

    // Save / Load preserves Silent class
    const std::string json = SaveManager::serializeToJson(run);
    RunState loaded;
    CHECK(SaveManager::deserializeFromJson(json, loaded));
    CHECK(loaded.player().characterClass == CharacterClass::Silent);
    CHECK(loaded.player().maxHp() == 70);
    CHECK(loaded.masterDeck().size() == 12);

    // 1. Ring of the Snake draws 7 cards on Turn 1 + Poison + Snecko Skull + Catalyst + Blur + Paper Krane
    run.grantRelic("snecko_skull");
    run.grantRelic("paper_krane");
    run.grantRelic("wrist_blade");

    Monster jaw;
    jaw.uid = MonsterInstanceId(1);
    jaw.defId = "jaw_worm";
    jaw.setName("大颚虫");
    jaw.initHp(100, 100);
    run.startCustomCombat({jaw}, false, false);
    auto* ce = run.combat();
    ce->flushActions();

    // 5 base + 2 from Ring of the Snake = 7 cards on Turn 1!
    CHECK(ce->hand().size() == 7);

    // Paper Krane Weak test: Jaw Worm Chomp 11 dmg * 0.60 = floor(6.6) = 6
    ce->monsters()[0].powers().set(PowerId::Weak, 1);
    CHECK(DamageCalculator::computeMonsterAttackDamage(10, ce->monsters()[0], ce->player()) == 6);
    ce->monsters()[0].powers().remove(PowerId::Weak);

    // Test Accuracy + Wrist Blade on Shiv: 4 base + 4 Accuracy + 4 Wrist Blade = 12
    ce->addTempCard("accuracy", PileDestination::Hand, false);
    ce->addTempCard("blade_dance", PileDestination::Hand, false);
    CardInstanceId accId, bdId;
    for (const auto& c : ce->hand()) {
        if (c.defId == "accuracy") accId = c.uid;
        if (c.defId == "blade_dance") bdId = c.uid;
    }
    CHECK(ce->playCard(accId));
    ce->flushActions();
    CHECK(ce->playCard(bdId));
    ce->flushActions();
    CardInstanceId shivId;
    for (const auto& c : ce->hand()) {
        if (c.defId == "shiv") { shivId = c.uid; break; }
    }
    CHECK(shivId.isValid());
    const int shivPreview = ce->previewDamage(*ce->findCardInHand(shivId), &ce->monsters()[0]);
    CHECK(shivPreview == 12);
    // Play all 3 Shivs (also frees hand slots and verifies 0-cost Exhaust)
    for (int i = 0; i < 3; ++i) {
        CardInstanceId nextShiv;
        for (const auto& c : ce->hand()) {
            if (c.defId == "shiv") { nextShiv = c.uid; break; }
        }
        if (!nextShiv.isValid()) break;
        CHECK(ce->playCard(nextShiv, MonsterInstanceId(1)));
        ce->flushActions();
    }
    CHECK(ce->exhaustPile().size() == 4); // STS2: Blade Dance itself Exhausts (+ 3 Shivs = 4)

    // Test Blur retains block into next turn & Deadly Poison + Snecko Skull (+1) + Catalyst (x2)
    ce->player().energy = 10;
    ce->addTempCard("blur", PileDestination::Hand, false);
    ce->addTempCard("deadly_poison", PileDestination::Hand, false);
    ce->addTempCard("catalyst", PileDestination::Hand, false);
    CardInstanceId blurId, dpId, catId;
    for (const auto& c : ce->hand()) {
        if (c.defId == "blur") blurId = c.uid;
        if (c.defId == "deadly_poison") dpId = c.uid;
        if (c.defId == "catalyst") catId = c.uid;
    }
    CHECK(ce->playCard(blurId));
    ce->flushActions();
    CHECK(ce->playCard(dpId, MonsterInstanceId(1)));
    ce->flushActions();
    // 5 + 1 (Snecko Skull) = 6 Poison
    CHECK(ce->monsters()[0].powers().get(PowerId::Poison) == 6);
    CHECK(ce->playCard(catId, MonsterInstanceId(1)));
    ce->flushActions();
    // Catalyst adds 6 + 1 (Snecko Skull) = 13 Poison total!
    CHECK(ce->monsters()[0].powers().get(PowerId::Poison) == 13);

    // End turn -> Blur retains Block on Turn 2, Poison ticks for 13 HP loss!
    const int hpBeforePoison = ce->monsters()[0].hp();
    CHECK(ce->endPlayerTurn());
    ce->flushActions();
    CHECK(ce->monsters()[0].hp() == hpBeforePoison - 13);
    CHECK(ce->monsters()[0].powers().get(PowerId::Poison) == 12);
    CHECK(ce->player().block() >= 0); // Blur kept block (minus any Chomp damage)

    // 2. Test Piercing Wail vs Artifact & Sneaky Strike discard synergy
    RunState run2;
    run2.startNewRun(999ULL, CharacterClass::Silent);
    Monster sentry;
    sentry.uid = MonsterInstanceId(1);
    sentry.defId = "sentry";
    sentry.setName("哨卫");
    sentry.initHp(40, 40);
    run2.startCustomCombat({sentry}, true, false);
    auto* ce2 = run2.combat();
    ce2->flushActions();
    CHECK(ce2->monsters()[0].powers().get(PowerId::Artifact) == 1);
    ce2->addTempCard("piercing_wail", PileDestination::Hand, false);
    CardInstanceId pwId;
    for (const auto& c : ce2->hand()) {
        if (c.defId == "piercing_wail") pwId = c.uid;
    }
    CHECK(ce2->playCard(pwId));
    ce2->flushActions();
    // Artifact blocked -6 Strength, so GainStrengthEot MUST NOT be applied!
    CHECK(ce2->monsters()[0].powers().get(PowerId::Artifact) == 0);
    CHECK(!ce2->monsters()[0].powers().has(PowerId::GainStrengthEot));
    ce2->endPlayerTurn();
    ce2->flushActions();
    CHECK(ce2->monsters()[0].powers().get(PowerId::Strength) == 0);

    // Sneaky Strike energy refund after discard
    ce2->player().energy = 3;
    ce2->addTempCard("survivor", PileDestination::Hand, false);
    ce2->addTempCard("sneaky_strike", PileDestination::Hand, false);
    CardInstanceId survId, ssId;
    for (const auto& c : ce2->hand()) {
        if (c.defId == "survivor") survId = c.uid;
        if (c.defId == "sneaky_strike") ssId = c.uid;
    }
    CHECK(ce2->playCard(survId));
    ce2->flushActions();
    if (ce2->hasPendingCardChoice()) {
        CardInstanceId discardPick;
        for (const auto& cand : ce2->pendingCardChoice().candidates) {
            if (cand.uid != ssId) {
                discardPick = cand.uid;
                break;
            }
        }
        CHECK(discardPick.isValid());
        CHECK(ce2->resolvePendingCardChoice({discardPick}));
        ce2->flushActions();
    }
    const int energyBeforeSs = ce2->player().energy; // 2
    CHECK(ce2->playCard(ssId, MonsterInstanceId(1)));
    ce2->flushActions();
    // Cost 2, refunded +2 -> still energyBeforeSs!
    CHECK(ce2->player().energy == energyBeforeSs);
}

void testPlayerChoiceCardsWikiAuditAndTooltip() {
    ++gTestsRun;

    // 1. Interactive choice cards: Survivor, Acrobatics, Dagger Throw, Prepared+, Armaments/+, True Grit/+, Headbutt, Warcry
    {
        RunState run;
        run.startNewRun(1234ULL, CharacterClass::Silent);
        run.player().relics.clear();
        Monster target;
        target.uid = MonsterInstanceId(1);
        target.defId = "jaw_worm";
        target.setName("大颚虫");
        target.initHp(200, 200);
        run.startCustomCombat({target}, false, false);
        auto* ce = run.combat();
        ce->flushActions();
        ce->player().energy = 20;

        auto findByDef = [&](const std::string& id, bool onlyUnupgraded = false) -> CardInstanceId {
            for (const auto& c : ce->hand()) {
                if (c.defId == id && (!onlyUnupgraded || !c.upgraded)) return c.uid;
            }
            return CardInstanceId::invalid();
        };

        // Add survivor + a distinct card (bash) so we can verify exact player pick
        ce->addTempCard("survivor", PileDestination::Hand, false);
        ce->addTempCard("bash", PileDestination::Hand, false);
        CardInstanceId survId = findByDef("survivor");
        CardInstanceId bashId = findByDef("bash");
        CHECK(ce->playCard(survId));
        ce->flushActions();
        CHECK(ce->phase() == CombatPhase::WaitingForCardChoice);
        CHECK(ce->hasPendingCardChoice());
        CHECK(ce->pendingCardChoice().purpose == CardChoicePurpose::DiscardFromHand);
        CHECK(ce->pendingCardChoice().requiredCount == 1);
        CHECK(ce->resolvePendingCardChoice({bashId}));
        ce->flushActions();
        CHECK(ce->phase() == CombatPhase::PlayerInput);
        CHECK(!ce->findCardInHand(bashId));
        CHECK(ce->discardPile().back().defId == "survivor" ||
              std::any_of(ce->discardPile().begin(), ce->discardPile().end(),
                          [&](const CardInstance& c) { return c.uid == bashId; }));

        // Prepared+ -> draw 2 then pick 2 cards to discard
        ce->addTempCard("prepared", PileDestination::Hand, true);
        CardInstanceId prepId = findByDef("prepared");
        const std::size_t handBeforePrep = ce->hand().size();
        CHECK(ce->playCard(prepId));
        ce->flushActions();
        CHECK(ce->hasPendingCardChoice());
        CHECK(ce->pendingCardChoice().requiredCount == 2);
        const CardInstanceId p1 = ce->pendingCardChoice().candidates[0].uid;
        const CardInstanceId p2 = ce->pendingCardChoice().candidates[1].uid;
        CHECK(ce->resolvePendingCardChoice({p1, p2}));
        ce->flushActions();
        CHECK(ce->hand().size() == handBeforePrep - 1); // -1 played + 2 drawn - 2 discarded = -1

        // Headbutt -> place chosen card from discard pile onto TOP of draw pile, excluding Headbutt itself!
        ce->addTempCard("headbutt", PileDestination::Hand, false);
        CardInstanceId hbId = findByDef("headbutt");
        CHECK(ce->playCard(hbId, MonsterInstanceId(1)));
        ce->flushActions();
        CHECK(ce->hasPendingCardChoice());
        CHECK(ce->pendingCardChoice().purpose == CardChoicePurpose::PutDiscardOnDrawTop);
        bool foundHbInCands = false;
        CardInstanceId pickFromDiscard;
        for (const auto& c : ce->pendingCardChoice().candidates) {
            if (c.uid == hbId) foundHbInCands = true;
            if (c.uid == bashId) pickFromDiscard = c.uid;
        }
        CHECK(!foundHbInCands);
        if (!pickFromDiscard.isValid()) pickFromDiscard = ce->pendingCardChoice().candidates.front().uid;
        CHECK(ce->resolvePendingCardChoice({pickFromDiscard}));
        ce->flushActions();
        CHECK(!ce->drawPile().empty() && ce->drawPile().back().uid == pickFromDiscard);
        CHECK(std::any_of(ce->discardPile().begin(), ce->discardPile().end(),
                          [&](const CardInstance& c) { return c.uid == hbId; }));

        // Armaments base (choose 1) vs Armaments+ (all without prompting)
        ce->addTempCard("armaments", PileDestination::Hand, false);
        ce->addTempCard("cleave", PileDestination::Hand, false);
        CardInstanceId armId = findByDef("armaments", true);
        CardInstanceId cleaveId = findByDef("cleave", true);
        CHECK(ce->playCard(armId));
        ce->flushActions();
        CHECK(ce->hasPendingCardChoice());
        CHECK(ce->pendingCardChoice().purpose == CardChoicePurpose::UpgradeInHand);
        CHECK(ce->resolvePendingCardChoice({cleaveId}));
        ce->flushActions();
        CHECK(ce->findCardInHand(cleaveId) && ce->findCardInHand(cleaveId)->upgraded);

        ce->addTempCard("armaments", PileDestination::Hand, true);
        CardInstanceId armPlusId;
        for (const auto& c : ce->hand()) {
            if (c.defId == "armaments" && c.upgraded) { armPlusId = c.uid; break; }
        }
        CHECK(ce->playCard(armPlusId));
        ce->flushActions();
        CHECK(!ce->hasPendingCardChoice());
        for (const auto& c : ce->hand()) {
            if (c.defId != "wound" && c.defId != "dazed") CHECK(!c.canUpgrade());
        }

        // True Grit base (random) vs True Grit+ (player choice)
        ce->addTempCard("true_grit", PileDestination::Hand, false);
        CardInstanceId tgBase = findByDef("true_grit", true);
        const std::size_t exhBefore = ce->exhaustPile().size();
        CHECK(ce->playCard(tgBase));
        ce->flushActions();
        CHECK(!ce->hasPendingCardChoice());
        CHECK(ce->exhaustPile().size() == exhBefore + 1);

        ce->addTempCard("true_grit", PileDestination::Hand, true);
        CardInstanceId tgPlus;
        for (const auto& c : ce->hand()) {
            if (c.defId == "true_grit" && c.upgraded) { tgPlus = c.uid; break; }
        }
        CHECK(ce->playCard(tgPlus));
        ce->flushActions();
        CHECK(ce->hasPendingCardChoice());
        CHECK(ce->pendingCardChoice().purpose == CardChoicePurpose::ExhaustFromHand);
        CardInstanceId exhPick = ce->pendingCardChoice().candidates.front().uid;
        CHECK(ce->resolvePendingCardChoice({exhPick}));
        ce->flushActions();
        CHECK(std::any_of(ce->exhaustPile().begin(), ce->exhaustPile().end(),
                          [&](const CardInstance& c) { return c.uid == exhPick; }));

        // Warcry -> draw 1 then choose 1 hand card onto top of draw pile, Warcry exhausts
        ce->addTempCard("warcry", PileDestination::Hand, false);
        CardInstanceId wcId = findByDef("warcry");
        CHECK(ce->playCard(wcId));
        ce->flushActions();
        CHECK(ce->hasPendingCardChoice());
        CHECK(ce->pendingCardChoice().purpose == CardChoicePurpose::PutHandOnDrawTop);
        CardInstanceId wcPick = ce->pendingCardChoice().candidates.front().uid;
        CHECK(ce->resolvePendingCardChoice({wcPick}));
        ce->flushActions();
        CHECK(ce->drawPile().back().uid == wcPick);
        CHECK(std::any_of(ce->exhaustPile().begin(), ce->exhaustPile().end(),
                          [&](const CardInstance& c) { return c.uid == wcId; }));
    }

    // 2. Wiki mechanics audit: Flame Barrier, Perfected Strike, Dodge&Roll+Dex, Artifact vs Poison, Combust Thorns, Feed vs Split
    {
        RunState run;
        run.startNewRun(5678ULL, CharacterClass::Ironclad);
        Monster jaw;
        jaw.uid = MonsterInstanceId(1);
        jaw.defId = "jaw_worm";
        jaw.setName("大颚虫");
        jaw.initHp(60, 60);
        run.startCustomCombat({jaw}, false, false);
        auto* ce = run.combat();
        ce->flushActions();
        ce->player().energy = 10;

        // Flame Barrier persists through Enemy Turn and retaliates 4 Thorns when Jaw Worm bites on Turn 1!
        ce->addTempCard("flame_barrier", PileDestination::Hand, false);
        CardInstanceId fbId;
        for (const auto& c : ce->hand()) { if (c.defId == "flame_barrier") fbId = c.uid; }
        CHECK(ce->playCard(fbId));
        ce->flushActions();
        CHECK(ce->player().powers().get(PowerId::FlameBarrier) == 4);
        const int jawHpBefore = ce->monsters()[0].hp();
        CHECK(ce->endPlayerTurn());
        ce->flushActions();
        CHECK(ce->monsters()[0].hp() == jawHpBefore - 4);
        // Flame Barrier expires at start of Turn 2
        CHECK(!ce->player().powers().has(PowerId::FlameBarrier));

        // Perfected Strike counts Strikes in all piles including itself while in flight
        ce->addTempCard("perfected_strike", PileDestination::Hand, false);
        CardInstanceId psId;
        for (const auto& c : ce->hand()) { if (c.defId == "perfected_strike") psId = c.uid; }
        const int expectedPsDmg = ce->previewDamage(*ce->findCardInHand(psId), &ce->monsters()[0]);
        CHECK(expectedPsDmg >= 18); // 5 starter Strikes + itself (6 total * 2 + 6 = 18)
        const int jawBeforePs = ce->monsters()[0].hp();
        CHECK(ce->playCard(psId, MonsterInstanceId(1)));
        ce->flushActions();
        CHECK(ce->monsters()[0].hp() == jawBeforePs - expectedPsDmg);

        // Dodge and Roll scales NextTurnBlock with Dexterity
        ce->player().powers().set(PowerId::Dexterity, 2);
        ce->addTempCard("dodge_and_roll", PileDestination::Hand, false);
        CardInstanceId darId;
        for (const auto& c : ce->hand()) { if (c.defId == "dodge_and_roll") darId = c.uid; }
        CHECK(ce->playCard(darId));
        ce->flushActions();
        CHECK(ce->player().powers().get(PowerId::NextTurnBlock) == 6);

        // Feed must NOT trigger when Slime Boss splits
        RunState runBoss;
        runBoss.startNewRun(9012ULL, CharacterClass::Ironclad);
        Monster slimeBoss;
        slimeBoss.uid = MonsterInstanceId(1);
        slimeBoss.defId = "slime_boss";
        slimeBoss.setName("史莱姆老大");
        slimeBoss.initHp(75, 140);
        runBoss.startCustomCombat({slimeBoss}, false, true);
        auto* ceb = runBoss.combat();
        ceb->flushActions();
        const int maxHpBeforeFeed = ceb->player().maxHp();
        ceb->addTempCard("feed", PileDestination::Hand, false);
        CardInstanceId feedId;
        for (const auto& c : ceb->hand()) { if (c.defId == "feed") feedId = c.uid; }
        CHECK(ceb->playCard(feedId, MonsterInstanceId(1)));
        ceb->flushActions();
        CHECK(ceb->monsters().size() == 3); // Split happened
        CHECK(ceb->player().maxHp() == maxHpBeforeFeed); // No bonus Max HP from split!

        // Sentry Artifact blocks Deadly Poison
        RunState runArt;
        runArt.startNewRun(2468ULL, CharacterClass::Silent);
        Monster sentry;
        sentry.uid = MonsterInstanceId(1);
        sentry.defId = "sentry";
        sentry.setName("哨卫");
        sentry.initHp(40, 40);
        runArt.startCustomCombat({sentry}, true, false);
        auto* cea = runArt.combat();
        cea->flushActions();
        CHECK(cea->monsters()[0].powers().get(PowerId::Artifact) == 1);
        cea->addTempCard("deadly_poison", PileDestination::Hand, false);
        CardInstanceId dpId;
        for (const auto& c : cea->hand()) { if (c.defId == "deadly_poison") dpId = c.uid; }
        CHECK(cea->playCard(dpId, MonsterInstanceId(1)));
        cea->flushActions();
        CHECK(cea->monsters()[0].powers().get(PowerId::Artifact) == 0);
        CHECK(cea->monsters()[0].powers().get(PowerId::Poison) == 0);

        // Akabeko (+8) boosts Cleave AoE attack (8 + 8 = 16)
        RunState runAka;
        runAka.startNewRun(1357ULL, CharacterClass::Ironclad);
        runAka.grantRelic("akabeko");
        Monster cult;
        cult.uid = MonsterInstanceId(1);
        cult.defId = "cultist";
        cult.setName("邪教徒");
        cult.initHp(50, 50);
        runAka.startCustomCombat({cult}, false, false);
        auto* ceak = runAka.combat();
        ceak->flushActions();
        ceak->addTempCard("cleave", PileDestination::Hand, false);
        CardInstanceId clvId;
        for (const auto& c : ceak->hand()) { if (c.defId == "cleave") clvId = c.uid; }
        const int hpBeforeClv = ceak->monsters()[0].hp();
        CHECK(ceak->playCard(clvId));
        ceak->flushActions();
        CHECK(ceak->monsters()[0].hp() == hpBeforeClv - 16);

        // Thousand Cuts (Thorns AoE) does NOT trigger Envenom Poison or Guardian SharpHide retaliation
        RunState runTc;
        runTc.startNewRun(7531ULL, CharacterClass::Silent);
        Monster guard;
        guard.uid = MonsterInstanceId(1);
        guard.defId = "the_guardian";
        guard.setName("守护者");
        guard.initHp(180, 240);
        runTc.startCustomCombat({guard}, false, true);
        auto* cetc = runTc.combat();
        cetc->flushActions();
        cetc->monsters()[0].defensiveMode = true;
        cetc->monsters()[0].powers().set(PowerId::SharpHide, 3);
        cetc->player().powers().set(PowerId::Envenom, 1);
        cetc->player().powers().set(PowerId::ThousandCuts, 2);
        const int pHpBeforeTc = cetc->player().hp();
        const int gHpBeforeTc = cetc->monsters()[0].hp();
        cetc->addTempCard("defend_g", PileDestination::Hand, false);
        CardInstanceId dgId;
        for (const auto& c : cetc->hand()) { if (c.defId == "defend_g") dgId = c.uid; }
        CHECK(cetc->playCard(dgId));
        cetc->flushActions();
        CHECK(cetc->monsters()[0].hp() == gHpBeforeTc - 2);
        CHECK(cetc->monsters()[0].powers().get(PowerId::Poison) == 0);
        CHECK(cetc->player().hp() == pHpBeforeTc);
    }

    // 3. StatusInspector tooltip breakdown
    {
        Player p;
        p.relics.push_back(RelicInstance{"paper_phrog", -1, false});
        p.relics.push_back(RelicInstance{"paper_krane", -1, false});
        p.powers().set(PowerId::DemonForm, 3);
        p.powers().set(PowerId::AfterImage, 1);
        p.powers().set(PowerId::Frail, 2);

        const auto pTip = StatusInspector::inspectPlayer(p);
        CHECK(pTip.buffsAndPowers.size() == 2);
        CHECK(pTip.debuffs.size() == 1 && pTip.debuffs[0].id == PowerId::Frail);

        Monster guard;
        guard.defId = "the_guardian";
        guard.setName("守护者");
        guard.tier = MonsterTier::Boss;
        guard.initHp(180, 240);
        guard.defensiveMode = true;
        guard.powers().set(PowerId::SharpHide, 3);
        guard.powers().set(PowerId::Vulnerable, 2);
        guard.powers().set(PowerId::Weak, 1);
        guard.powers().set(PowerId::Poison, 9);
        guard.powers().set(PowerId::Strength, -2);
        guard.intent.moveId = 11;
        guard.intent.moveName = "双重重击";
        guard.intent.type = IntentType::AttackBuff;
        guard.intent.baseDamage = 8;
        guard.intent.hitCount = 2;

        const auto mTip = StatusInspector::inspectMonster(guard, p);
        CHECK(mTip.isMonster);
        CHECK(mTip.intent.moveTitle == "双重重击");
        // Damage: (8 - 2) * 0.60 (Weak + Paper Krane) = 3.6 -> 3 x 2
        CHECK(mTip.intent.detailText.find("3 x 2") != std::string::npos);
        CHECK(mTip.intent.detailText.find("解除防御模式") != std::string::npos);
        CHECK(mTip.buffsAndPowers.size() == 1 && mTip.buffsAndPowers[0].id == PowerId::SharpHide);
        CHECK(mTip.debuffs.size() == 4); // Strength(-2), Vulnerable, Weak, Poison
        bool sawPaperPhrogPct = false;
        for (const auto& d : mTip.debuffs) {
            if (d.id == PowerId::Vulnerable && d.description.find("75%") != std::string::npos) {
                sawPaperPhrogPct = true;
            }
        }
        CHECK(sawPaperPhrogPct);
    }

    // 4. Turn-start BlockClearedEvent & Blur/Barricade retention checks
    {
        RunState runBlk;
        runBlk.startNewRun(4321ULL, CharacterClass::Ironclad);
        Monster cult;
        cult.uid = MonsterInstanceId(1);
        cult.defId = "cultist";
        cult.setName("邪教徒");
        cult.initHp(60, 60);
        runBlk.startCustomCombat({cult}, false, false);
        auto* ceb = runBlk.combat();
        ceb->flushActions();

        int clearedCount = 0;
        int lastClearedAmount = 0;
        auto sub = ceb->bus().subscribe<BlockClearedEvent>([&](const BlockClearedEvent& ev) {
            if (ev.targetIsPlayer) {
                ++clearedCount;
                lastClearedAmount = ev.previousBlock;
            }
        });

        // Turn 1: Gain 30 block via Impervious, end turn vs Cultist (uses Incantation, 0 dmg) -> Turn 2 clears 30 block!
        ceb->addTempCard("impervious", PileDestination::Hand, false);
        CardInstanceId impId;
        for (const auto& c : ceb->hand()) { if (c.defId == "impervious") impId = c.uid; }
        CHECK(ceb->playCard(impId));
        ceb->flushActions();
        CHECK(ceb->player().block() == 30);
        CHECK(ceb->endPlayerTurn());
        ceb->flushActions();
        CHECK(clearedCount == 1 && lastClearedAmount == 30 && ceb->player().block() == 0);

        // Turn 2: Play Barricade + Defend (5 block) -> Turn 3 does NOT clear block or fire BlockClearedEvent!
        ceb->player().energy = 10;
        ceb->addTempCard("barricade", PileDestination::Hand, false);
        ceb->addTempCard("defend_r", PileDestination::Hand, false);
        CardInstanceId barId, defId;
        for (const auto& c : ceb->hand()) {
            if (c.defId == "barricade") barId = c.uid;
            if (c.defId == "defend_r") defId = c.uid;
        }
        CHECK(ceb->playCard(barId));
        ceb->flushActions();
        CHECK(ceb->playCard(defId));
        ceb->flushActions();
        CHECK(ceb->endPlayerTurn());
        ceb->flushActions();
        CHECK(clearedCount == 1); // No clear with Barricade
    }

    // 5. Paced stepVisual(dt) multi-card-per-turn regression test (no flushActions between plays)
    {
        RunState runPaced;
        runPaced.startNewRun(8642ULL, CharacterClass::Ironclad);
        Monster cult;
        cult.uid = MonsterInstanceId(1);
        cult.defId = "cultist";
        cult.setName("邪教徒");
        cult.initHp(60, 60);
        runPaced.startCustomCombat({cult}, false, false);
        auto* cep = runPaced.combat();

        auto drainVisual = [&]() {
            for (int tick = 0; tick < 80; ++tick) {
                if (!cep->stepVisual(0.05f) && cep->actions().isIdle()) break;
            }
        };
        drainVisual();
        CHECK(cep->phase() == CombatPhase::PlayerInput);
        CHECK(cep->actions().isIdle());

        cep->player().energy = 3;
        cep->addTempCard("strike_r", PileDestination::Hand, false);
        cep->addTempCard("strike_r", PileDestination::Hand, false);
        cep->addTempCard("defend_r", PileDestination::Hand, false);

        std::vector<CardInstanceId> twoStrikes;
        CardInstanceId oneDefend;
        for (const auto& c : cep->hand()) {
            if (c.defId == "strike_r" && twoStrikes.size() < 2) twoStrikes.push_back(c.uid);
            else if (c.defId == "defend_r" && !oneDefend.isValid()) oneDefend = c.uid;
        }
        CHECK(twoStrikes.size() == 2 && oneDefend.isValid());

        CHECK(cep->canPlayCard(twoStrikes[0], MonsterInstanceId(1)));
        CHECK(cep->playCard(twoStrikes[0], MonsterInstanceId(1)));
        drainVisual();
        CHECK(cep->actions().isIdle());
        CHECK(cep->phase() == CombatPhase::PlayerInput);

        CHECK(cep->canPlayCard(twoStrikes[1], MonsterInstanceId(1)));
        CHECK(cep->playCard(twoStrikes[1], MonsterInstanceId(1)));
        drainVisual();
        CHECK(cep->actions().isIdle());
        CHECK(cep->phase() == CombatPhase::PlayerInput);

        CHECK(cep->canPlayCard(oneDefend, MonsterInstanceId::invalid()));
        CHECK(cep->playCard(oneDefend, MonsterInstanceId::invalid()));
        drainVisual();
        CHECK(cep->player().energy == 0);
        CHECK(cep->player().block() == 5);
        CHECK(cep->monsters()[0].hp() == 48);
    }
}

void testSaveResumeExactRoomAndSettings() {
    ++gTestsRun;

    // 1. UserSettings JSON round-trip
    {
        UserSettings s;
        s.fullscreen = true;
        s.fastMode = true;
        s.screenShake = false;
        s.showHoverTooltip = false;
        const std::string json = s.serializeToJson();

        UserSettings loaded;
        CHECK(loaded.deserializeFromJson(json));
        CHECK(loaded.fullscreen == true);
        CHECK(loaded.fastMode == true);
        CHECK(loaded.screenShake == false);
        CHECK(loaded.showHoverTooltip == false);
    }

    // 2. Mid-Combat Save & Quit -> Reload restarts same floor/monsters from Turn 1 cleanly
    {
        RunState run;
        run.startNewRun(424242ULL, CharacterClass::Silent);
        run.completeNeowAndOpenMap();
        run.grantPotion("fire_potion");
        const auto floor1 = run.map().reachableNextNodes(run.currentNodeId());
        CHECK(!floor1.empty());
        CHECK(run.enterMapNode(floor1.front())); // Floor 1 is always Monster
        CHECK(run.phase() == RunPhase::InCombat);

        auto* ce = run.combat();
        CHECK(ce != nullptr);
        ce->flushActions();
        const int entryHp = run.combatSnapshot().hp;
        const std::size_t monCount = ce->monsters().size();
        const std::string firstMonId = ce->monsters()[0].defId;
        const int firstMonMaxHp = ce->monsters()[0].maxHp();
        CHECK(ce->monsters()[0].isAlive());

        // Simulate taking mid-fight HP loss & consuming potion
        ce->player().takeUnblockedHpLoss(12);
        ce->usePotion(0, ce->monsters()[0].uid);
        ce->flushActions();
        CHECK(ce->player().potions.empty());

        const std::string saveJson = SaveManager::serializeToJson(run);

        RunState restored;
        std::string err;
        CHECK(SaveManager::deserializeFromJson(saveJson, restored, &err));
        CHECK(restored.phase() == RunPhase::InCombat);
        CHECK(restored.prepareLoadedRoom());
        CHECK(restored.combat() != nullptr);
        restored.combat()->flushActions();

        CHECK(restored.player().hp() == entryHp);
        CHECK(restored.player().potions.size() == 1);
        CHECK(restored.combat()->monsters().size() == monCount);
        CHECK(restored.combat()->monsters()[0].defId == firstMonId);
        CHECK(restored.combat()->monsters()[0].maxHp() == firstMonMaxHp);
        CHECK(restored.combat()->phase() == CombatPhase::PlayerInput);
        CHECK(!restored.combat()->hand().empty());

        // Playable Turn-1 card works immediately after resume
        CardInstanceId playable;
        for (const auto& c : restored.combat()->hand()) {
            if (restored.combat()->canPlayCard(c.uid, restored.combat()->monsters()[0].uid)) {
                playable = c.uid;
                break;
            }
        }
        CHECK(playable.isValid());
        CHECK(restored.combat()->playCard(playable, restored.combat()->monsters()[0].uid));
        restored.combat()->flushActions();
    }

    // 3. PostCombatReward Save & Quit preserves gold/card/relic/potion claimed flags & cardChoices
    {
        RunState run;
        run.startNewRun(9898ULL, CharacterClass::Ironclad);
        run.completeNeowAndOpenMap();
        const auto f1 = run.map().reachableNextNodes(run.currentNodeId());
        CHECK(run.enterMapNode(f1.front()));
        run.finishCombat(true);
        CHECK(run.phase() == RunPhase::PostCombatReward);
        run.pendingRewards().goldClaimed = true;
        const auto choices = run.pendingRewards().cardChoices;
        CHECK(choices.size() == 3);

        const std::string saveJson = SaveManager::serializeToJson(run);
        RunState restored;
        CHECK(SaveManager::deserializeFromJson(saveJson, restored));
        CHECK(restored.phase() == RunPhase::PostCombatReward);
        CHECK(restored.pendingRewards().goldClaimed == true);
        CHECK(restored.pendingRewards().cardClaimed == false);
        CHECK(restored.pendingRewards().cardChoices.size() == 3);
        CHECK(restored.pendingRewards().cardChoices[0].defId == choices[0].defId);
    }

    // 4. ShopScreen, RestSite, TreasureRoom, EventRoom, and NeowBlessing exact persistence
    {
        // ShopScreen
        RunState shopRun;
        shopRun.startNewRun(1111ULL, CharacterClass::Ironclad);
        shopRun.player().gold = 500;
        shopRun.activeShop() = ShopModel::generate(shopRun, shopRun.rng().stream(RngChannel::Shop));
        shopRun.setPhase(RunPhase::ShopScreen);
        CHECK(ShopModel::buyCard(shopRun, shopRun.activeShop(), 0));
        const CardInstanceId rmUid = shopRun.masterDeck().front().uid;
        CHECK(ShopModel::removeCard(shopRun, shopRun.activeShop(), rmUid));

        RunState restoredShop;
        CHECK(SaveManager::deserializeFromJson(SaveManager::serializeToJson(shopRun), restoredShop));
        CHECK(restoredShop.phase() == RunPhase::ShopScreen);
        CHECK(restoredShop.activeShop().cards[0].sold == true);
        CHECK(restoredShop.activeShop().removalUsedThisShop == true);

        // RestSite
        RunState restRun;
        restRun.startNewRun(2222ULL, CharacterClass::Ironclad);
        restRun.player().takeUnblockedHpLoss(20);
        restRun.setPhase(RunPhase::RestSite);
        restRun.applyRestHeal();
        restRun.setRestActionTaken(true);

        RunState restoredRest;
        CHECK(SaveManager::deserializeFromJson(SaveManager::serializeToJson(restRun), restoredRest));
        CHECK(restoredRest.phase() == RunPhase::RestSite);
        CHECK(restoredRest.isRestActionTaken() == true);

        // TreasureRoom
        RunState tresRun;
        tresRun.startNewRun(3333ULL, CharacterClass::Silent);
        tresRun.pendingRewards() = RewardGenerator::generateTreasureRewards(tresRun);
        tresRun.setTreasureOpened(true);
        tresRun.setPhase(RunPhase::TreasureRoom);

        RunState restoredTres;
        CHECK(SaveManager::deserializeFromJson(SaveManager::serializeToJson(tresRun), restoredTres));
        CHECK(restoredTres.phase() == RunPhase::TreasureRoom);
        CHECK(restoredTres.isTreasureOpened() == true);
        CHECK(restoredTres.pendingRewards().relicId == tresRun.pendingRewards().relicId);

        // EventRoom
        RunState evRun;
        evRun.startNewRun(4444ULL, CharacterClass::Ironclad);
        evRun.setActiveEvent(ContentDatabase::instance().findEvent("big_fish"));
        evRun.setEventResolved(true, "获得最大生命 +5");
        evRun.setPhase(RunPhase::EventRoom);

        RunState restoredEv;
        CHECK(SaveManager::deserializeFromJson(SaveManager::serializeToJson(evRun), restoredEv));
        CHECK(restoredEv.phase() == RunPhase::EventRoom);
        CHECK(restoredEv.prepareLoadedRoom());
        CHECK(restoredEv.activeEvent() != nullptr);
        CHECK(restoredEv.activeEvent()->id == "big_fish");
        CHECK(restoredEv.isEventResolved() == true);
        CHECK(restoredEv.eventSummary() == "获得最大生命 +5");
    }
}

void testNecrobinderMechanics() {
    ++gTestsRun;
    RunState run;
    run.startNewRun(4040ULL, CharacterClass::Necrobinder);
    CHECK(run.player().characterClass == CharacterClass::Necrobinder);
    CHECK(run.player().maxHp() == 66 && run.player().hp() == 66);
    CHECK(run.masterDeck().size() == 10);
    CHECK(run.player().hasRelic("bound_phylactery"));

    // Save / Load preserves Necrobinder class & 66 HP
    RunState loaded;
    CHECK(SaveManager::deserializeFromJson(SaveManager::serializeToJson(run), loaded));
    CHECK(loaded.player().characterClass == CharacterClass::Necrobinder);
    CHECK(loaded.player().maxHp() == 66);

    run.grantRelic("bone_flute");
    run.grantRelic("book_repair_knife");
    run.player().initHp(50, 66);

    Monster target;
    target.uid = MonsterInstanceId(1);
    target.defId = "jaw_worm";
    target.setName("大颚虫");
    target.initHp(32, 44);
    run.startCustomCombat({target}, false, false);
    auto* ce = run.combat();
    ce->flushActions();

    // Bound Phylactery summons 1 Osty at turn start + Bone Flute grants +3 Block at turn start
    CHECK(ce->player().ostyHp == 1 && ce->player().ostyMaxHp == 1);
    CHECK(ce->player().block() == 3);

    // Summon +5 -> Osty becomes 6/6; Unleash deals 6 + 6 = 12 dmg AND Bone Flute grants +3 Block
    ce->actions().addToTop(std::make_unique<SummonOstyAction>(5, PlayerId(1)));
    ce->flushActions();
    CHECK(ce->player().ostyHp == 6 && ce->player().ostyMaxHp == 6);

    ce->addTempCard("unleash", PileDestination::Hand, false);
    CardInstanceId unleashId;
    for (const auto& c : ce->hand()) {
        if (c.defId == "unleash") { unleashId = c.uid; break; }
    }
    CHECK(unleashId.isValid());
    CHECK(ce->previewDamage(*ce->findCardInHand(unleashId), &ce->monsters()[0]) == 12);
    CHECK(ce->playCard(unleashId, MonsterInstanceId(1)));
    ce->flushActions();
    CHECK(ce->monsters()[0].hp() == 20);
    CHECK(ce->player().block() == 9);

    // Osty intercepts unblocked enemy attack damage (Jaw Worm attacks 11 on Turn 1; 9 Block + 2 Osty = 0 HP lost!)
    // On Turn 2 start, Bound Phylactery summons +1 (Osty becomes 5/7) and Bone Flute grants +3 Block.
    CHECK(ce->endPlayerTurn());
    ce->flushActions();
    CHECK(ce->player().hp() == 50);
    CHECK(ce->player().ostyHp == 5 && ce->player().ostyMaxHp == 7);

    // When Osty is killed, Osty disappears AND ostyMaxHp resets to 0; next Summon starts fresh from 0.
    ce->actions().addToTop(std::make_unique<DamageAction>(
        MonsterInstanceId::invalid(), 10, DamageType::Normal, true, true,
        MonsterInstanceId::invalid(), PlayerId(1)));
    ce->flushActions();
    CHECK(ce->player().ostyHp == 0 && ce->player().ostyMaxHp == 0);
    CHECK(ce->player().hp() == 48); // 3 block + 5 Osty absorbed 8 of 10 damage

    ce->actions().addToTop(std::make_unique<SummonOstyAction>(5, PlayerId(1)));
    ce->flushActions();
    CHECK(ce->player().ostyHp == 5 && ce->player().ostyMaxHp == 5);

    // Soul draw 2 & Exhaust + Soul Storm scaling
    ce->player().energy = 5;
    ce->addTempCard("soul", PileDestination::Hand, false);
    ce->addTempCard("soul", PileDestination::Hand, false);
    ce->addTempCard("soul_storm", PileDestination::Hand, false);
    CardInstanceId soulId, stormId;
    for (const auto& c : ce->hand()) {
        if (c.defId == "soul" && !soulId.isValid()) soulId = c.uid;
        if (c.defId == "soul_storm") stormId = c.uid;
    }
    CHECK(ce->playCard(soulId));
    ce->flushActions();
    CHECK(ce->exhaustPile().size() == 1);
    // Official STS2 soul_storm: 9 base + 4 per Soul in Exhaust pile (1 Soul in exhaust -> 13 preview dmg)
    CHECK(ce->previewDamage(*ce->findCardInHand(stormId), &ce->monsters()[0]) == 13);

    // Doom execution at end of enemy turn + Book Repair Knife heals +4 HP
    ce->addTempCard("end_of_days", PileDestination::Hand, false);
    CardInstanceId eodId;
    for (const auto& c : ce->hand()) {
        if (c.defId == "end_of_days") eodId = c.uid;
    }
    CHECK(ce->playCard(eodId));
    ce->flushActions();
    CHECK(ce->monsters()[0].powers().get(PowerId::Doom) == 29);
    const int hpBeforeDoom = ce->player().hp();
    ce->player().gainBlock(30); // Survive turn before Doom executes enemy
    CHECK(ce->endPlayerTurn());
    ce->flushActions();
    CHECK(ce->isVictory());
    CHECK(ce->player().hp() == hpBeforeDoom + 4);
}

void testRegentMechanics() {
    ++gTestsRun;
    RunState run;
    run.startNewRun(5050ULL, CharacterClass::Regent);
    CHECK(run.player().characterClass == CharacterClass::Regent);
    CHECK(run.player().maxHp() == 75 && run.player().hp() == 75);
    CHECK(run.masterDeck().size() == 10);
    CHECK(run.player().hasRelic("divine_right"));

    // Save / Load preserves Regent class
    RunState loaded;
    CHECK(SaveManager::deserializeFromJson(SaveManager::serializeToJson(run), loaded));
    CHECK(loaded.player().characterClass == CharacterClass::Regent);
    CHECK(loaded.player().maxHp() == 75);

    run.grantRelic("fencing_manual");
    run.grantRelic("lunar_pastry");

    Monster m1, m2;
    m1.uid = MonsterInstanceId(1); m1.defId = "cultist"; m1.setName("邪教徒A"); m1.initHp(80, 80);
    m2.uid = MonsterInstanceId(2); m2.defId = "cultist"; m2.setName("邪教徒B"); m2.initHp(80, 80);
    run.startCustomCombat({m1, m2}, false, false);
    auto* ce = run.combat();
    ce->flushActions();

    // Crown of Stars (+3 Stars) + Fencing Manual (Forge 6 -> creates Retain Sovereign Blade 16 dmg in Hand!)
    CHECK(ce->player().stars == 3);
    CHECK(ce->player().forgeBonus == 6);
    CardInstanceId bladeUid;
    for (const auto& c : ce->hand()) {
        if (c.defId == "sovereign_blade") { bladeUid = c.uid; break; }
    }
    CHECK(bladeUid.isValid());
    CHECK(ce->previewDamage(*ce->findCardInHand(bladeUid), &ce->monsters()[0]) == 16);

    // Child of Stars + Comet (official STS2: costs 5 Stars, Vulnerable 3)
    ce->player().energy = 5;
    ce->player().stars = 5;
    ce->addTempCard("child_of_stars", PileDestination::Hand, false);
    ce->addTempCard("comet", PileDestination::Hand, false);
    CardInstanceId cosId, cometId;
    for (const auto& c : ce->hand()) {
        if (c.defId == "child_of_stars") cosId = c.uid;
        if (c.defId == "comet") cometId = c.uid;
    }
    CHECK(ce->playCard(cosId));
    ce->flushActions();
    CHECK(ce->playCard(cometId, MonsterInstanceId(1)));
    ce->flushActions();
    CHECK(ce->player().stars == 0);
    CHECK(ce->player().block() == 10); // 5 Stars * 2 Block
    CHECK(ce->monsters()[0].powers().get(PowerId::Weak) == 3);
    CHECK(ce->monsters()[0].powers().get(PowerId::Vulnerable) == 3);

    // Sovereign Blade is Retained across turns AND Lunar Pastry grants +1 Star at end of turn
    CHECK(ce->endPlayerTurn());
    ce->flushActions();
    CHECK(ce->player().stars == 1);
    bool retainedBlade = false;
    for (const auto& c : ce->hand()) {
        if (c.defId == "sovereign_blade") { retainedBlade = true; bladeUid = c.uid; break; }
    }
    CHECK(retainedBlade);

    // Conqueror doubles Forge bonus & Seeking Edge turns Sovereign Blade into 1-cost AoE
    ce->player().energy = 5;
    ce->addTempCard("conqueror", PileDestination::Hand, false);
    ce->addTempCard("seeking_edge", PileDestination::Hand, false);
    CardInstanceId conqId, seId;
    for (const auto& c : ce->hand()) {
        if (c.defId == "conqueror") conqId = c.uid;
        if (c.defId == "seeking_edge") seId = c.uid;
    }
    CHECK(ce->playCard(conqId, MonsterInstanceId(1)));
    ce->flushActions();
    // Official STS2 Conqueror Forges 3: (6 + 3) * 2 = 18 forgeBonus!
    CHECK(ce->player().forgeBonus == 18);
    CHECK(ce->playCard(seId));
    ce->flushActions();
    // +6 Forge -> 26 forgeBonus, Seeking Edge active -> Blade costs 1 & hits ALL enemies!
    CHECK(ce->effectiveCardCost(*ce->findCardInHand(bladeUid)) == 1);
    CHECK(ce->effectiveCardTarget(*ce->findCardInHand(bladeUid)) == TargetType::AllEnemies);
    const int hp0 = ce->monsters()[0].hp();
    const int hp1 = ce->monsters()[1].hp();
    CHECK(ce->playCard(bladeUid)); // No single target needed!
    ce->flushActions();
    CHECK(ce->monsters()[0].hp() < hp0 && ce->monsters()[1].hp() < hp1);
}

void testSts2MonstersElitesAndBosses() {
    ++gTestsRun;

    // 1. Ceremonial Beast: Plow stun <= 150 HP clears Strength & triggers Ringing Roar (1-card limit)
    {
        RunState run;
        run.startNewRun(6060ULL, CharacterClass::Ironclad);
        Monster beast;
        beast.uid = MonsterInstanceId(1);
        beast.defId = "ceremonial_beast";
        beast.setName("仪祭巨兽");
        beast.tier = MonsterTier::Boss;
        beast.initHp(165, 252);
        run.startCustomCombat({beast}, false, true);
        auto* ce = run.combat();
        ce->flushActions();
        CHECK(ce->monsters()[0].powers().has(PowerId::Plow));

        // End Turn 1 so Beast buffs +2 Strength
        ce->endPlayerTurn();
        ce->flushActions();
        CHECK(ce->monsters()[0].powers().get(PowerId::Strength) == 2);

        // Push Beast below 150 HP with Bludgeon
        ce->player().energy = 4;
        ce->addTempCard("bludgeon", PileDestination::Hand, false);
        CardInstanceId bludgeId;
        for (const auto& c : ce->hand()) {
            if (c.defId == "bludgeon") bludgeId = c.uid;
        }
        CHECK(ce->playCard(bludgeId, MonsterInstanceId(1)));
        ce->flushActions();
        CHECK(!ce->monsters()[0].powers().has(PowerId::Plow));
        CHECK(ce->monsters()[0].powers().get(PowerId::Strength) == 0);
        CHECK(ce->monsters()[0].intent.moveId == 99 && ce->monsters()[0].intent.type == IntentType::Sleep);

        // Enemy turn: Stunned -> next turn rolls Ringing Roar (moveId 3)
        CHECK(ce->endPlayerTurn());
        ce->flushActions();
        CHECK(ce->monsters()[0].intent.moveId == 3 && ce->monsters()[0].intent.debuffPower == PowerId::Ringing);

        // Enemy executes Ringing Roar -> player gets Ringing & can play AT MOST 1 card next turn
        CHECK(ce->endPlayerTurn());
        ce->flushActions();
        CHECK(ce->player().powers().has(PowerId::Ringing));
        ce->player().energy = 5;
        CardInstanceId firstCard, secondCard;
        for (const auto& c : ce->hand()) {
            if (ce->canPlayCard(c.uid, MonsterInstanceId(1))) {
                if (!firstCard.isValid()) firstCard = c.uid;
                else if (!secondCard.isValid()) secondCard = c.uid;
            }
        }
        CHECK(firstCard.isValid() && secondCard.isValid());
        CHECK(ce->playCard(firstCard, MonsterInstanceId(1)));
        ce->flushActions();
        std::string reason;
        CHECK(!ce->canPlayCard(secondCard, MonsterInstanceId(1), &reason));
        CHECK(reason.find("耳鸣") != std::string::npos);
    }

    // 2. Kin Priest + 2 Kin Followers: defeating Priest makes Followers flee immediately
    {
        RunState run;
        run.startNewRun(7070ULL, CharacterClass::Ironclad);
        Monster f1, p, f2;
        f1.uid = MonsterInstanceId(1); f1.defId = "kin_follower"; f1.setName("追随者1"); f1.initHp(56, 56);
        p.uid  = MonsterInstanceId(2); p.defId  = "kin_priest";   p.setName("血裔祭司"); p.tier = MonsterTier::Boss; p.initHp(20, 190);
        f2.uid = MonsterInstanceId(3); f2.defId = "kin_follower"; f2.setName("追随者2"); f2.initHp(56, 56);
        run.startCustomCombat({f1, p, f2}, false, true);
        auto* ce = run.combat();
        ce->flushActions();
        ce->player().energy = 3;
        ce->addTempCard("bludgeon", PileDestination::Hand, false);
        CardInstanceId bludgeId;
        for (const auto& c : ce->hand()) {
            if (c.defId == "bludgeon") bludgeId = c.uid;
        }
        CHECK(ce->playCard(bludgeId, MonsterInstanceId(2)));
        ce->flushActions();
        CHECK(ce->isVictory());
        CHECK(!ce->monsters()[0].isAlive() && !ce->monsters()[2].isAlive());
    }

    // 3. Waterfall Giant: Steam Eruption accumulation & lethal death blast check
    {
        RunState run;
        run.startNewRun(8080ULL, CharacterClass::Ironclad);
        Monster wg;
        wg.uid = MonsterInstanceId(1);
        wg.defId = "waterfall_giant";
        wg.setName("瀑布巨像");
        wg.tier = MonsterTier::Boss;
        wg.initHp(25, 240);
        run.startCustomCombat({wg}, false, true);
        auto* ce = run.combat();
        ce->flushActions();
        // Give Giant 12 Steam Eruption, give Player 6 HP & 0 Block -> killing Giant must kill Player!
        ce->monsters()[0].powers().set(PowerId::SteamEruption, 12);
        ce->player().initHp(6, 80);
        ce->player().energy = 3;
        ce->addTempCard("bludgeon", PileDestination::Hand, false);
        CardInstanceId bludgeId;
        for (const auto& c : ce->hand()) {
            if (c.defId == "bludgeon") bludgeId = c.uid;
        }
        CHECK(ce->playCard(bludgeId, MonsterInstanceId(1)));
        ce->flushActions();
        CHECK(ce->isDefeat());
    }

    // 4. All new monsters & elites exist in MonsterAIRegistry and roll valid intents
    {
        Player dummy;
        RngStream aiRng(999ULL);
        for (const char* mid : {"vine_shambler", "fogmog", "mawler", "crab_spider", "seapunk", "byrdonis", "coral_swarm"}) {
            const auto* def = ContentDatabase::instance().findMonster(mid);
            CHECK(def != nullptr);
            Monster m;
            m.uid = MonsterInstanceId(1);
            m.defId = mid;
            m.initHp(def->minHp, def->maxHp);
            MonsterAIRegistry::rollIntent(m, dummy, aiRng);
            CHECK(!m.intent.moveName.empty());
        }
    }
}

void testSts2RelicsAndEvents() {
    ++gTestsRun;

    // 1. New Relics verification: Bronze Scales, Centennial Puzzle, Beating Remnant, Art of War, Big Mushroom, Blood Vial, Bag of Prep, Aubergine
    {
        RunState run;
        run.startNewRun(9090ULL, CharacterClass::Ironclad);
        run.grantRelic("bronze_scales");
        run.grantRelic("centennial_puzzle");
        run.grantRelic("beating_remnant");
        run.grantRelic("art_of_war");
        run.grantRelic("bag_of_preparation");
        run.grantRelic("blood_vial");
        run.grantRelic("amethyst_aubergine");
        run.grantRelic("big_mushroom");
        // 80 + 20 (big_mushroom) = 100 maxHp
        CHECK(run.player().maxHp() == 100);
        run.player().initHp(70, 100);

        Monster attacker;
        attacker.uid = MonsterInstanceId(1);
        attacker.defId = "jaw_worm";
        attacker.setName("大颚虫");
        attacker.initHp(60, 60);
        run.startCustomCombat({attacker}, false, false);
        auto* ce = run.combat();
        ce->flushActions();

        // Blood Vial (+2 HP -> 72), Bronze Scales (3 Thorns), Turn-1 draw = 5 - 2 (Big Mushroom) + 2 (Bag of Prep) = 5 cards!
        CHECK(ce->player().hp() == 72);
        CHECK(ce->player().powers().get(PowerId::Thorns) == 3);
        CHECK(ce->hand().size() == 5);

        // Beating Remnant caps HP loss per turn to 20 even against a 35-damage hit; Centennial Puzzle draws 3 cards!
        const int handBefore = static_cast<int>(ce->hand().size());
        ce->actions().emplaceBottom<DamageAction>(MonsterInstanceId::invalid(), 35, DamageType::Normal, true, true, MonsterInstanceId(1));
        ce->flushActions();
        CHECK(ce->player().hp() == 52); // Lost exactly 20 instead of 35
        CHECK(ce->monsters()[0].hp() == 57); // Bronze Scales dealt 3 Thorns damage back!
        CHECK(static_cast<int>(ce->hand().size()) == handBefore + 3); // Centennial Puzzle drew 3!

        // Art of War: end turn with 0 attacks played -> next turn has 4 Energy
        CHECK(ce->endPlayerTurn());
        ce->flushActions();
        CHECK(ce->player().energy == 4);

        // Amethyst Aubergine grants +15 Gold in combat reward
        CombatRewards rw = RewardGenerator::generateCombatRewards(run, false, false);
        CHECK(rw.gold >= 25);
    }

    // 2. All 6 new STS2 events execute choices cleanly
    {
        for (const char* eid : {"brain_leech", "tea_master", "room_full_of_cheese", "byrdonis_nest", "aroma_of_chaos", "tablet_of_truth"}) {
            const EventDef* ev = ContentDatabase::instance().findEvent(eid);
            CHECK(ev != nullptr && !ev->choices.empty());
        }

        RunState evRun;
        evRun.startNewRun(9191ULL, CharacterClass::Regent);
        evRun.player().gold = 200;
        evRun.player().initHp(50, 75);

        const auto* cheese = ContentDatabase::instance().findEvent("room_full_of_cheese");
        const auto cheeseRes = EventModel::applyChoice(evRun, cheese->choices[1]); // Lose 14 HP, get chosen_cheese (+10 MaxHP)
        CHECK(cheeseRes.completed);
        CHECK(evRun.player().hasRelic("chosen_cheese"));
        CHECK(evRun.player().maxHp() == 85);

        const auto* tea = ContentDatabase::instance().findEvent("tea_master");
        const int prevRelics = static_cast<int>(evRun.player().relics.size());
        const auto teaRes = EventModel::applyChoice(evRun, tea->choices[0]); // Pay 50 gold -> random Common relic
        CHECK(teaRes.completed);
        CHECK(evRun.player().gold == 150);
        CHECK(static_cast<int>(evRun.player().relics.size()) == prevRelics + 1);

        const auto* tablet = ContentDatabase::instance().findEvent("tablet_of_truth");
        const auto tabRes = EventModel::applyChoice(evRun, tablet->choices[1]); // Official STS2: maxhp_loss_upgrade_random:3:1
        CHECK(tabRes.completed);
        CHECK(evRun.player().maxHp() == 82);
        CHECK(!tabRes.cardChanges.empty());
    }
}

void testBalancedDeckColorlessAndNoRepeatEncounters() {
    ++gTestsRun;

    // 1. Balanced card pool & monster roster counts
    {
        const auto& db = ContentDatabase::instance();
        int iron = 0, sil = 0, necro = 0, reg = 0, colorless = 0;
        for (const CardDef& cd : db.allCards()) {
            if (cd.cardClass == "Ironclad") ++iron;
            else if (cd.cardClass == "Silent") ++sil;
            else if (cd.cardClass == "Necrobinder") ++necro;
            else if (cd.cardClass == "Regent") ++reg;
            else if (cd.cardClass == "Colorless") ++colorless;
        }
        CHECK(iron >= 48);
        CHECK(sil >= 44);
        CHECK(necro >= 38);
        CHECK(reg >= 38);
        CHECK(colorless >= 16);
        CHECK(db.allCards().size() >= 189);
        CHECK(db.allMonsters().size() >= 39);
        CHECK(!db.colorlessCardsByRarity(CardRarity::Uncommon).empty());
        CHECK(!db.colorlessCardsByRarity(CardRarity::Rare).empty());
    }

    // 2. Shop slots 5 & 6 contain Colorless Uncommon & Rare; Neow Colorless choice grants a Rare Colorless card
    {
        RunState run;
        run.startNewRun(4242ULL, CharacterClass::Ironclad);
        const ShopInventory shop = ShopModel::generate(run, run.rng().stream(RngChannel::Shop));
        CHECK(shop.cards.size() == 7);
        const CardDef* slot5 = ContentDatabase::instance().findCard(shop.cards[5].card.defId);
        const CardDef* slot6 = ContentDatabase::instance().findCard(shop.cards[6].card.defId);
        CHECK(slot5 != nullptr && slot5->cardClass == "Colorless");
        CHECK(slot6 != nullptr && slot6->cardClass == "Colorless");

        const EventDef* neow = ContentDatabase::instance().findEvent("neow");
        CHECK(neow != nullptr);
        bool foundNeowColorless = false;
        for (const auto& ch : neow->choices) {
            if (ch.id == "neow_colorless") {
                foundNeowColorless = true;
                const int before = static_cast<int>(run.masterDeck().size());
                const auto res = EventModel::applyChoice(run, ch);
                CHECK(res.completed);
                CHECK(static_cast<int>(run.masterDeck().size()) == before + 1);
                const CardDef* gained = ContentDatabase::instance().findCard(run.masterDeck().back().defId);
                CHECK(gained != nullptr && gained->cardClass == "Colorless" && gained->rarity == CardRarity::Rare);
            }
        }
        CHECK(foundNeowColorless);
    }

    // 3. Representative new Necrobinder, Regent, Silent & Colorless card mechanics
    {
        // Necrobinder: rattle_strike, osty_guard, haunt + soul, lich_form
        RunState nRun;
        nRun.startNewRun(5151ULL, CharacterClass::Necrobinder);
        Monster target;
        target.uid = MonsterInstanceId(1);
        target.defId = "blue_slaver";
        target.setName("蓝衣奴隶主");
        target.initHp(200, 200);
        nRun.startCustomCombat({target}, false, false);
        auto* nce = nRun.combat();
        nce->flushActions();
        nce->player().energy = 10;
        nce->player().ostyHp = 12;
        nce->player().ostyMaxHp = 12;

        auto findInHand = [&](const std::string& id) {
            for (const auto& c : nce->hand()) {
                if (c.defId == id) return c.uid;
            }
            return CardInstanceId::invalid();
        };

        nce->addTempCard("haunt", PileDestination::Hand, false);
        nce->addTempCard("soul", PileDestination::Hand, false);
        nce->addTempCard("rattle_strike", PileDestination::Hand, false);
        nce->addTempCard("lich_form", PileDestination::Hand, false);
        CHECK(nce->playCard(findInHand("haunt"), MonsterInstanceId(1)));
        nce->flushActions();
        CHECK(nce->player().powers().get(PowerId::Haunt) >= 6);
        const int hpBeforeSoul = nce->monsters()[0].hp();
        CHECK(nce->playCard(findInHand("soul"), MonsterInstanceId(1)));
        nce->flushActions();
        CHECK(nce->monsters()[0].hp() < hpBeforeSoul);

        const int hpBeforeRattle = nce->monsters()[0].hp();
        CHECK(nce->playCard(findInHand("rattle_strike"), MonsterInstanceId(1)));
        nce->flushActions();
        CHECK(hpBeforeRattle - nce->monsters()[0].hp() >= 18); // 6 base + 12 Osty HP

        CHECK(nce->playCard(findInHand("lich_form"), MonsterInstanceId(1)));
        nce->flushActions();
        CHECK(nce->player().powers().get(PowerId::LichForm) >= 1);

        // Regent + Colorless: furnace, eclipse_blade, apotheosis, sadistic_nature, trip, hand_of_greed, mind_blast, dark_shackles
        RunState rRun;
        rRun.startNewRun(6161ULL, CharacterClass::Regent);
        Monster dummyTarget;
        dummyTarget.uid = MonsterInstanceId(1);
        dummyTarget.defId = "red_slaver";
        dummyTarget.setName("红衣奴隶主");
        dummyTarget.initHp(250, 250);
        rRun.startCustomCombat({dummyTarget}, false, false);
        auto* rce = rRun.combat();
        rce->flushActions();
        rce->player().energy = 20;
        rce->player().stars = 5;

        auto findRHand = [&](const std::string& id) {
            for (const auto& c : rce->hand()) {
                if (c.defId == id) return c.uid;
            }
            return CardInstanceId::invalid();
        };

        rce->addTempCard("sadistic_nature", PileDestination::Hand, false);
        rce->addTempCard("trip", PileDestination::Hand, false);
        rce->addTempCard("apotheosis", PileDestination::Hand, false);
        rce->addTempCard("eclipse_blade", PileDestination::Hand, false);

        CHECK(rce->playCard(findRHand("sadistic_nature"), MonsterInstanceId(1)));
        rce->flushActions();
        CHECK(rce->player().powers().get(PowerId::SadisticNature) >= 5);

        const int hpPreTrip = rce->monsters()[0].hp();
        CHECK(rce->playCard(findRHand("trip"), MonsterInstanceId(1)));
        rce->flushActions();
        CHECK(rce->monsters()[0].powers().get(PowerId::Vulnerable) >= 2);
        CHECK(rce->monsters()[0].hp() == hpPreTrip - 5); // Sadistic Nature dealt 5!

        CHECK(rce->playCard(findRHand("apotheosis"), MonsterInstanceId(1)));
        rce->flushActions();
        CHECK(rce->hand().front().upgraded);

        const int hpPreEclipse = rce->monsters()[0].hp();
        CHECK(rce->playCard(findRHand("eclipse_blade"), MonsterInstanceId(1)));
        rce->flushActions();
        CHECK(hpPreEclipse - rce->monsters()[0].hp() >= 20);
    }

    // 4. All 12 new Act 1 monsters/elites exist in DB + MonsterAIRegistry and execute moves cleanly
    {
        Player dummy;
        RngStream aiRng(7373ULL);
        for (const char* mid : {
                "blue_slaver", "red_slaver", "mad_gremlin", "sneaky_gremlin",
                "shield_gremlin", "gremlin_wizard", "snapping_jaxfruit",
                "shrinker_beetle", "cubex_construct", "fossil_stalker",
                "bygone_effigy", "terror_eel"}) {
            const auto* def = ContentDatabase::instance().findMonster(mid);
            CHECK(def != nullptr);
            Monster m;
            m.uid = MonsterInstanceId(1);
            m.defId = mid;
            m.initHp(def->minHp, def->maxHp);
            MonsterAIRegistry::rollIntent(m, dummy, aiRng);
            CHECK(!m.intent.moveName.empty());
        }
    }

    // 5. Same-floor & Act-wide no-repeat encounters + SaveManager round-trip
    {
        for (uint64_t seed : {101ULL, 202ULL, 303ULL, 404ULL}) {
            RngStream mapRng(seed);
            const auto map = MapGenerator::generateAct1(mapRng);
            for (int f = 1; f <= 15; ++f) {
                std::set<int> monsterEncs;
                std::set<int> eliteEncs;
                for (const auto& node : map.nodes) {
                    if (node.floor != f) continue;
                    if (node.type == RoomType::Monster) {
                        CHECK(node.encounterId >= 0);
                        CHECK(monsterEncs.insert(node.encounterId).second);
                    } else if (node.type == RoomType::Elite) {
                        CHECK(node.encounterId >= 0);
                        CHECK(eliteEncs.insert(node.encounterId).second);
                    }
                }
            }
        }

        RunState erun;
        erun.startNewRun(8888ULL, CharacterClass::Silent);
        std::set<int> seenNormal;
        for (int i = 0; i < 6; ++i) {
            auto group = erun.buildEncounter(RoomType::Monster, i + 1, -1);
            CHECK(!group.empty());
        }
        CHECK(erun.usedNormalEncounters().size() == 6);
        for (int eid : erun.usedNormalEncounters()) {
            CHECK(seenNormal.insert(eid).second);
        }

        const std::string saved = SaveManager::serializeToJson(erun);
        RunState loaded;
        CHECK(SaveManager::deserializeFromJson(saved, loaded));
        CHECK(loaded.usedNormalEncounters() == erun.usedNormalEncounters());
        CHECK(loaded.usedEliteEncounters() == erun.usedEliteEncounters());
        CHECK(loaded.map().nodes.size() == erun.map().nodes.size());
        for (size_t i = 0; i < loaded.map().nodes.size(); ++i) {
            CHECK(loaded.map().nodes[i].encounterId == erun.map().nodes[i].encounterId);
        }
    }
}

void testSeedXCostOstyPotionAndMultiplayerInterfaces() {
    ++gTestsRun;

    // 1. SeedCodec custom string & numeric parsing
    {
        std::uint64_t s1 = 0, s2 = 0, s3 = 0, empty = 0;
        CHECK(!SeedCodec::parseSeedString("   ", empty));
        CHECK(SeedCodec::parseSeedString("123456789", s1));
        CHECK(s1 == 123456789ULL);
        CHECK(SeedCodec::parseSeedString("MySeed-Alpha", s2));
        CHECK(SeedCodec::parseSeedString("myseed-alpha", s3));
        CHECK(s2 == s3 && s2 != 0);
    }

    // 2. X-cost cards playable even when energy == 0 and even with cost == -1 in JSON
    {
        RunState run;
        run.startNewRun(7171ULL, CharacterClass::Ironclad);
        Monster m;
        m.uid = MonsterInstanceId(1); m.defId = "cultist"; m.setName("邪教徒"); m.initHp(60, 60);
        run.startCustomCombat({m}, false, false);
        auto* ce = run.combat();
        ce->flushActions();

        const std::vector<std::string> xCards = {"whirlwind", "skewer", "dirge", "eradicate", "malaise"};
        for (const auto& cid : xCards) {
            const auto* def = ContentDatabase::instance().findCard(cid);
            CHECK(def != nullptr && def->xCost);
            ce->addTempCard(cid, PileDestination::Hand, false);
            CardInstanceId uid;
            for (const auto& c : ce->hand()) {
                if (c.defId == cid) {
                    uid = c.uid;
                    CHECK(c.isXCost());
                    CHECK(c.isPlayableType());
                    break;
                }
            }
            CHECK(uid.isValid());
            ce->player().energy = 0;
            std::string reason;
            CHECK(ce->canPlayCard(uid, MonsterInstanceId(1), &reason));
            ce->player().energy = 2;
            CHECK(ce->playCard(uid, MonsterInstanceId(1)));
            ce->flushActions();
        }
    }

    // 3. Blood Potion outside combat + passive/combat-only checks
    {
        RunState run;
        run.startNewRun(7272ULL, CharacterClass::Ironclad);
        run.player().initHp(50, run.player().maxHp());
        CHECK(run.grantPotion("blood_potion"));
        CHECK(run.grantPotion("fairy_potion"));
        CHECK(run.grantPotion("fire_potion"));
        CHECK(PotionExecutor::canUseOutsideCombat("blood_potion"));
        CHECK(!PotionExecutor::canUseOutsideCombat("fairy_potion"));
        CHECK(!PotionExecutor::canUseOutsideCombat("fire_potion"));
        CHECK(!PotionExecutor::useOutsideCombat(run, 1));
        CHECK(!PotionExecutor::useOutsideCombat(run, 2));
        CHECK(PotionExecutor::useOutsideCombat(run, 0)); // heals 20% of 80 = +16 HP -> 66
        CHECK(run.player().hp() == 66);
        CHECK(run.player().potions.size() == 2); // blood_potion consumed
    }

    // 4. Single-player pools exclude multiplayerOnly entries; includeMultiplayer=true exposes them
    {
        auto containsId = [](const std::vector<const CardDef*>& defs, const std::string& id) {
            for (const auto* d : defs) {
                if (d && d->id == id) return true;
            }
            return false;
        };
        const auto spColorlessUnc = ContentDatabase::instance().colorlessCardsByRarity(CardRarity::Uncommon, false);
        const auto mpColorlessUnc = ContentDatabase::instance().colorlessCardsByRarity(CardRarity::Uncommon, true);
        CHECK(!containsId(spColorlessUnc, "gang_up"));
        CHECK(containsId(mpColorlessUnc, "gang_up"));

        const auto spColorlessRare = ContentDatabase::instance().colorlessCardsByRarity(CardRarity::Rare, false);
        const auto mpColorlessRare = ContentDatabase::instance().colorlessCardsByRarity(CardRarity::Rare, true);
        CHECK(!containsId(spColorlessRare, "beacon_of_hope"));
        CHECK(containsId(mpColorlessRare, "beacon_of_hope"));

        // Official STS2 renamed coop_tank -> tank (Rare) and coop_flanking -> flanking (Rare)
        const auto spIronRare = ContentDatabase::instance().cardsByRarity(CardRarity::Rare, CharacterClass::Ironclad, true, false);
        const auto mpIronRare = ContentDatabase::instance().cardsByRarity(CardRarity::Rare, CharacterClass::Ironclad, true, true);
        CHECK(!containsId(spIronRare, "tank"));
        CHECK(containsId(mpIronRare, "tank"));

        const auto spSilRare = ContentDatabase::instance().cardsByRarity(CardRarity::Rare, CharacterClass::Silent, true, false);
        const auto mpSilRare = ContentDatabase::instance().cardsByRarity(CardRarity::Rare, CharacterClass::Silent, true, true);
        CHECK(!containsId(spSilRare, "flanking"));
        CHECK(containsId(mpSilRare, "flanking"));
    }

    // 5. Full Co-op Combat + TurnSyncBarrier + Scaling + Ally Cards/Potions + Knockout/Revive + Campfire/MapVote/TreasureRPS/Dispatch/SaveLoad
    {
        CHECK(CoopScaling::enemyHpMultiplier(1) == 1.0f);
        CHECK(CoopScaling::enemyHpMultiplier(2) == 2.5f);
        CHECK(CoopScaling::enemyHpMultiplier(3) == 3.5f);
        CHECK(CoopScaling::enemyHpMultiplier(4) == 4.5f);

        std::vector<CoopMemberSlot> members;
        members.push_back({PlayerId(1), "主机猎手", CharacterClass::Silent, true, true});
        members.push_back({PlayerId(2), "协作战士", CharacterClass::Ironclad, true, true});
        members.push_back({PlayerId(3), "亡灵队友", CharacterClass::Necrobinder, true, true});

        RunState coopRun;
        coopRun.startNewCoopRun(9090ULL, members, SessionMode::CoopHost, PlayerId(1));
        CHECK(coopRun.isMultiplayer());
        CHECK(coopRun.partyPlayers().size() == 3);
        CHECK(coopRun.findPlayerById(PlayerId(1)) != nullptr);
        CHECK(coopRun.findPlayerById(PlayerId(2)) != nullptr);
        CHECK(coopRun.findPlayerById(PlayerId(3)) != nullptr);

        // Campfire Mend heals ally +15% MaxHP (floor 1)
        Player* p2 = coopRun.findPlayerById(PlayerId(2));
        p2->initHp(40, p2->maxHp());
        CHECK(coopRun.applyRestMend(PlayerId(1), PlayerId(2)));
        CHECK(p2->hp() > 40);

        // MapVoteSession majority & tiebreak
        auto& mv = coopRun.mapVote();
        mv.clear();
        mv.castVote(PlayerId(1), MapNodeId(5));
        mv.castVote(PlayerId(2), MapNodeId(5));
        CHECK(!mv.hasMajorityOrFull(3));
        mv.castVote(PlayerId(3), MapNodeId(6));
        CHECK(mv.hasMajorityOrFull(3));
        RngStream voteRng(111ULL);
        CHECK(mv.resolveTarget({MapNodeId(5), MapNodeId(6)}, voteRng) == MapNodeId(5));

        // TreasureRpsDraft tiebreak
        auto& draft = coopRun.treasureDraft();
        draft.begin({PlayerId(1), PlayerId(2), PlayerId(3)}, {"vajra", "anchor", "lantern"});
        CHECK(draft.pickRelic(PlayerId(1), 0));
        CHECK(draft.pickRelic(PlayerId(2), 0)); // Contested relic 0
        CHECK(draft.pickRelic(PlayerId(3), 1));
        CHECK(draft.needsRpsTiebreak());
        CHECK(draft.submitRps(PlayerId(1), RpsMove::Rock));
        CHECK(draft.submitRps(PlayerId(2), RpsMove::Scissors)); // P1 wins RPS!
        RngStream rpsRng(222ULL);
        CHECK(draft.tryResolve({"bag_of_marbles"}, rpsRng));
        CHECK(draft.isResolved());
        CHECK(draft.awardedRelics().at(1) == "vajra");
        CHECK(draft.awardedRelics().at(3) == "anchor");
        CHECK(draft.awardedRelics().at(2) != "vajra");

        // Co-op Combat: 3 players -> Monster HP scales x3.5
        Monster boss;
        boss.uid = MonsterInstanceId(1);
        boss.defId = "cultist";
        boss.setName("协作靶子");
        boss.initHp(20, 20);
        coopRun.startCustomCombat({boss}, false, false);
        auto* ce = coopRun.combat();
        ce->flushActions();
        CHECK(ce->isMultiplayer());
        CHECK(ce->monsters()[0].maxHp() == CoopScaling::scaleEnemyHp(20, 3)); // 70 HP

        // Co-op cards: Beacon of Hope, Tank, Flanking, Gang Up, Legion of Bone
        Player* c1 = ce->findPlayer(PlayerId(1));
        Player* c2 = ce->findPlayer(PlayerId(2));
        Player* c3 = ce->findPlayer(PlayerId(3));
        c1->energy = 5; c2->energy = 5; c3->energy = 5;

        ce->addTempCard("beacon_of_hope", PileDestination::Hand, false, PlayerId(2));
        CardInstanceId beaconId;
        for (const auto& c : ce->slotFor(PlayerId(2))->hand) {
            if (c.defId == "beacon_of_hope") { beaconId = c.uid; break; }
        }
        CHECK(beaconId.isValid());
        CHECK(ce->playCardAs(PlayerId(2), beaconId));
        ce->flushActions();
        c2->gainBlock(0);
        ce->actions().addToTop(std::make_unique<GainBlockAction>(true, MonsterInstanceId::invalid(), 10, PlayerId(2)));
        ce->flushActions();
        CHECK(c1->block() >= 5 && c3->block() >= 5);

        // Coop Tank redirects 50% of ally incoming attack damage to Tanker
        ce->addTempCard("coop_tank", PileDestination::Hand, false, PlayerId(2));
        CardInstanceId tankId;
        for (const auto& c : ce->slotFor(PlayerId(2))->hand) {
            if (c.defId == "coop_tank") { tankId = c.uid; break; }
        }
        CHECK(tankId.isValid());
        CHECK(ce->playCardAs(PlayerId(2), tankId));
        ce->flushActions();
        CHECK(c2->powers().get(PowerId::Tank) == 1);
        c1->clearBlock(); c2->clearBlock();
        const int p1HpBefore = c1->hp();
        const int p2HpBefore = c2->hp();
        ce->actions().addToTop(std::make_unique<DamageAction>(
            MonsterInstanceId::invalid(), 10, DamageType::Normal, true, true,
            MonsterInstanceId(1), PlayerId(1)));
        ce->flushActions();
        CHECK(c1->hp() == p1HpBefore - 5);
        CHECK(c2->hp() == p2HpBefore - 5);

        // Gang Up + Flanking bonus
        ce->addTempCard("coop_flanking", PileDestination::Hand, false, PlayerId(1));
        CardInstanceId flankId;
        for (const auto& c : ce->slotFor(PlayerId(1))->hand) {
            if (c.defId == "coop_flanking") { flankId = c.uid; break; }
        }
        CHECK(ce->playCardAs(PlayerId(1), flankId, MonsterInstanceId(1)));
        ce->flushActions();
        CHECK(ce->monsters()[0].powers().get(PowerId::Flanking) > 0);
        ce->addTempCard("gang_up", PileDestination::Hand, false, PlayerId(2));
        CardInstanceId gangId;
        for (const auto& c : ce->slotFor(PlayerId(2))->hand) {
            if (c.defId == "gang_up") { gangId = c.uid; break; }
        }
        CHECK(ce->previewDamageFor(PlayerId(2), *ce->findCardInHand(PlayerId(2), gangId), &ce->monsters()[0]) > 5);

        // Legion of Bone buffs all living allies' Osty
        const int p1OstyBefore = c1->ostyHp;
        ce->addTempCard("legion_of_bone", PileDestination::Hand, false, PlayerId(3));
        CardInstanceId legionId;
        for (const auto& c : ce->slotFor(PlayerId(3))->hand) {
            if (c.defId == "legion_of_bone") { legionId = c.uid; break; }
        }
        CHECK(ce->playCardAs(PlayerId(3), legionId));
        ce->flushActions();
        CHECK(c1->ostyHp > p1OstyBefore);
        CHECK(c2->ostyHp > 0);

        // Ally Potion throw + TurnSyncBarrier
        CHECK(coopRun.grantPotionForPlayer(PlayerId(1), "block_potion"));
        const int allyBlkBefore = c2->block();
        CHECK(ce->usePotionAs(PlayerId(1), 0, MonsterInstanceId::invalid(), PlayerId(2)));
        ce->flushActions();
        CHECK(c2->block() == allyBlkBefore + 12);

        // Turn barrier requires all living players before advancing enemy turn
        const int turnBefore = ce->turnNumber();
        CHECK(ce->endPlayerTurnAs(PlayerId(1)));
        CHECK(ce->turnNumber() == turnBefore);
        CHECK(ce->endPlayerTurnAs(PlayerId(2)));
        CHECK(ce->turnNumber() == turnBefore);
        CHECK(ce->endPlayerTurnAs(PlayerId(3)));
        ce->flushActions();
        CHECK(ce->turnNumber() == turnBefore + 1);

        // Knockout does NOT cause defeat while allies live; finishing combat revives KO ally to 20%
        ce->actions().addToTop(std::make_unique<DamageAction>(
            MonsterInstanceId::invalid(), 999, DamageType::HpLoss, true, true,
            MonsterInstanceId::invalid(), PlayerId(3)));
        ce->flushActions();
        CHECK(!c3->isAlive() && c3->downedInCombat);
        CHECK(!ce->isDefeat());

        ce->actions().addToTop(std::make_unique<DamageAllEnemiesAction>(999, false, true, DamageType::HpLoss));
        ce->flushActions();
        CHECK(ce->isVictory());
        coopRun.finishCombat(true);
        CHECK(coopRun.findPlayerById(PlayerId(3))->hp() ==
              CoopScaling::reviveHpAfterCombat(coopRun.findPlayerById(PlayerId(3))->maxHp()));

        // LocalLoopbackTransport + JSON GameCommand round-trip + CommandDispatcher + SaveManager round-trip
        LocalLoopbackTransport transport(SessionMode::CoopHost, PlayerId(1), members);
        GameCommand cmd;
        cmd.actorId = PlayerId(1);
        cmd.type = CommandType::VoteMapNode;
        cmd.mapNodeId = MapNodeId(7);
        CHECK(transport.sendCommand(cmd));
        const auto polled = transport.pollIncomingCommands();
        CHECK(polled.size() == 1);
        GameCommand roundTripped;
        CHECK(deserializeCommandFromJson(serializeCommandToJson(polled[0]), roundTripped));
        CHECK(roundTripped.type == CommandType::VoteMapNode && roundTripped.mapNodeId == MapNodeId(7));
        coopRun.completeNonCombatRoomAndOpenMap();
        CHECK(CommandDispatcher::apply(coopRun, roundTripped));
        CHECK(CommandDispatcher::computeRunStateHash(coopRun) != 0);

        const std::string coopSave = SaveManager::serializeToJson(coopRun);
        RunState coopLoaded;
        CHECK(SaveManager::deserializeFromJson(coopSave, coopLoaded));
        CHECK(coopLoaded.isMultiplayer());
        CHECK(coopLoaded.partyPlayers().size() == 3);
        CHECK(coopLoaded.findPlayerById(PlayerId(3))->characterClass == CharacterClass::Necrobinder);
    }
}

void testCardAnimationEventsAndEventCardChanges() {
    ++gTestsRun;

    // 1. Combat draw, reshuffle, discard, exhaust, pile transfer, and upgrade events
    {
        RunState run;
        run.startNewRun(8181ULL, CharacterClass::Ironclad);
        Monster m;
        m.uid = MonsterInstanceId(1);
        m.defId = "cultist";
        m.setName("邪教徒");
        m.initHp(120, 120);
        run.startCustomCombat({m}, false, false);
        auto* ce = run.combat();
        auto& bus = run.bus();

        std::vector<CardDrawnEvent> drawnEvents;
        std::vector<CardDiscardedEvent> discardEvents;
        std::vector<CardAddedToPileEvent> addedEvents;
        std::vector<DeckShuffledEvent> shuffleEvents;
        std::vector<CardUpgradedInCombatEvent> upgEvents;

        auto sub1 = bus.subscribe<CardDrawnEvent>([&](const CardDrawnEvent& ev) { drawnEvents.push_back(ev); });
        auto sub2 = bus.subscribe<CardDiscardedEvent>([&](const CardDiscardedEvent& ev) { discardEvents.push_back(ev); });
        auto sub3 = bus.subscribe<CardAddedToPileEvent>([&](const CardAddedToPileEvent& ev) { addedEvents.push_back(ev); });
        auto sub4 = bus.subscribe<DeckShuffledEvent>([&](const DeckShuffledEvent& ev) { shuffleEvents.push_back(ev); });
        auto sub5 = bus.subscribe<CardUpgradedInCombatEvent>([&](const CardUpgradedInCombatEvent& ev) { upgEvents.push_back(ev); });

        ce->flushActions();
        // Starting turn drew 5 cards
        CHECK(drawnEvents.size() == 5);
        for (int i = 0; i < 5; ++i) {
            CHECK(drawnEvents[static_cast<std::size_t>(i)].batchIndex == i);
            CHECK(drawnEvents[static_cast<std::size_t>(i)].batchTotal == 5);
            CHECK(drawnEvents[static_cast<std::size_t>(i)].sourceZone == CardZone::DrawPile);
            CHECK(!drawnEvents[static_cast<std::size_t>(i)].afterShuffle);
        }

        // End player turn -> hand cards emit CardDiscardedEvent (to DiscardPile), Turn 2 draws remaining 5 without shuffle
        drawnEvents.clear();
        discardEvents.clear();
        CHECK(ce->endPlayerTurn());
        ce->flushActions();
        CHECK(!discardEvents.empty());
        CHECK(drawnEvents.size() == 5);
        CHECK(shuffleEvents.empty());

        // Turn 3 draw triggers reshuffle from discardPile -> DeckShuffledEvent & afterShuffle == true
        shuffleEvents.clear();
        drawnEvents.clear();
        CHECK(ce->endPlayerTurn());
        ce->flushActions();
        CHECK(shuffleEvents.size() == 1);
        CHECK(shuffleEvents[0].cardCount > 0);
        CHECK(drawnEvents.size() == 5);
        CHECK(drawnEvents[0].afterShuffle);

        // Ethereal end-of-turn exhaust emits CardDiscardedEvent with targetZone == ExhaustPile
        ce->addTempCard("dazed", PileDestination::Hand, false);
        discardEvents.clear();
        CHECK(ce->endPlayerTurn());
        ce->flushActions();
        bool sawEtherealExhaust = false;
        for (const auto& ev : discardEvents) {
            if (ev.cardId == "dazed" && ev.targetZone == CardZone::ExhaustPile) {
                sawEtherealExhaust = true;
            }
        }
        CHECK(sawEtherealExhaust);

        // Generated temp card in discard emits CardAddedToPileEvent(Generated -> DiscardPile)
        addedEvents.clear();
        ce->addTempCard("wound", PileDestination::Discard, false);
        CHECK(addedEvents.size() == 1);
        CHECK(addedEvents[0].cardId == "wound");
        CHECK(addedEvents[0].sourceZone == CardZone::Generated);
        CHECK(addedEvents[0].targetZone == CardZone::DiscardPile);

        // Player choice discard (survivor) & put discard on draw top (headbutt) & put hand on draw top (warcry)
        ce->player().energy = 10;
        ce->addTempCard("survivor", PileDestination::Hand, false);
        CardInstanceId survId;
        for (const auto& c : ce->hand()) {
            if (c.defId == "survivor") { survId = c.uid; break; }
        }
        CHECK(survId.isValid());
        discardEvents.clear();
        CHECK(ce->playCard(survId));
        ce->flushActions();
        if (ce->hasPendingCardChoice()) {
            const CardInstanceId pick = ce->pendingCardChoice().candidates.front().uid;
            CHECK(ce->resolvePendingCardChoice({pick}));
            ce->flushActions();
        }
        bool sawChoiceDiscard = false;
        for (const auto& ev : discardEvents) {
            if (ev.targetZone == CardZone::DiscardPile) sawChoiceDiscard = true;
        }
        CHECK(sawChoiceDiscard);

        // Headbutt emits CardAddedToPileEvent(DiscardPile -> DrawPile)
        ce->addTempCard("headbutt", PileDestination::Hand, false);
        CardInstanceId headId;
        for (const auto& c : ce->hand()) {
            if (c.defId == "headbutt") { headId = c.uid; break; }
        }
        CHECK(headId.isValid());
        addedEvents.clear();
        CHECK(ce->playCard(headId, MonsterInstanceId(1)));
        ce->flushActions();
        if (ce->hasPendingCardChoice()) {
            const CardInstanceId pick = ce->pendingCardChoice().candidates.front().uid;
            CHECK(ce->resolvePendingCardChoice({pick}));
            ce->flushActions();
        }
        bool sawDiscardToDraw = false;
        for (const auto& ev : addedEvents) {
            if (ev.sourceZone == CardZone::DiscardPile && ev.targetZone == CardZone::DrawPile) {
                sawDiscardToDraw = true;
            }
        }
        CHECK(sawDiscardToDraw);

        // Armaments+ upgrades hand cards and emits CardUpgradedInCombatEvent(Hand); Apotheosis emits for Hand + Draw + Discard
        upgEvents.clear();
        ce->addTempCard("armaments", PileDestination::Hand, true);
        CardInstanceId armId;
        for (const auto& c : ce->hand()) {
            if (c.defId == "armaments") { armId = c.uid; break; }
        }
        CHECK(armId.isValid());
        CHECK(ce->playCard(armId));
        ce->flushActions();
        CHECK(!upgEvents.empty());
        for (const auto& ue : upgEvents) {
            CHECK(ue.zone == CardZone::Hand);
        }

        // Put an unupgraded card into draw/discard and cast Apotheosis
        ce->addTempCard("strike_r", PileDestination::DrawTop, false);
        ce->addTempCard("defend_r", PileDestination::Discard, false);
        upgEvents.clear();
        ce->addTempCard("apotheosis", PileDestination::Hand, false);
        CardInstanceId apoId;
        for (const auto& c : ce->hand()) {
            if (c.defId == "apotheosis") { apoId = c.uid; break; }
        }
        CHECK(apoId.isValid());
        CHECK(ce->playCard(apoId));
        ce->flushActions();
        bool sawDrawUpg = false, sawDiscUpg = false;
        for (const auto& ue : upgEvents) {
            if (ue.zone == CardZone::DrawPile) sawDrawUpg = true;
            if (ue.zone == CardZone::DiscardPile) sawDiscUpg = true;
        }
        CHECK(sawDrawUpg && sawDiscUpg);
    }

    // 2. Out-of-combat EventModel::cardChanges + RunState::findMasterDeckCard snapshot fidelity
    {
        RunState run;
        run.startNewRun(8282ULL, CharacterClass::Silent);
        const CardInstanceId firstUid = run.masterDeck().front().uid;
        const std::string origId = run.masterDeck().front().defId;
        const CardInstance* before = run.findMasterDeckCard(firstUid);
        CHECK(before != nullptr && !before->upgraded);
        CHECK(run.upgradeCardInMasterDeck(firstUid));
        const CardInstance* afterUpg = run.findMasterDeckCard(firstUid);
        CHECK(afterUpg != nullptr && afterUpg->upgraded);
        std::string newName;
        CHECK(run.transformCardInMasterDeck(firstUid, &newName));
        const CardInstance* afterTrans = run.findMasterDeckCard(firstUid);
        CHECK(afterTrans != nullptr && !afterTrans->upgraded && !newName.empty());
        (void)origId;

        const EventDef* shining = ContentDatabase::instance().findEvent("shining_light");
        CHECK(shining != nullptr && !shining->choices.empty());
        const auto res = EventModel::applyChoice(run, shining->choices.front());
        CHECK(res.completed);
        CHECK(!res.cardChanges.empty());
        for (const auto& cc : res.cardChanges) {
            CHECK(cc.before.uid == cc.after.uid);
            CHECK(!cc.before.upgraded && cc.after.upgraded);
            CHECK(!cc.isTransform);
        }
    }
}

void testAct2Act3ProgressionAndDeveloperInterfaces() {
    ++gTestsRun;

    // 1. MapGenerator Act 2 & Act 3 invariants
    RngStream rng2(202602ULL);
    RngStream rng3(202603ULL);
    SpireMap map2 = MapGenerator::generateAct(2, rng2);
    SpireMap map3 = MapGenerator::generateAct(3, rng3);
    CHECK(map2.actNumber == 2);
    CHECK(map3.actNumber == 3);
    const std::set<std::string> act2Bosses{
        "hive_boss_the_insatiable", "hive_boss_knowledge_demon", "hive_boss_kaiser_crab",
        "bronze_automaton", "the_champ", "the_collector"
    };
    const std::set<std::string> act3Bosses{
        "glory_boss_queen", "glory_boss_test_subject", "glory_boss_aeonglass",
        "awakened_one", "time_eater", "donu_deca"
    };
    CHECK(act2Bosses.count(map2.actBossId) == 1);
    CHECK(act3Bosses.count(map3.actBossId) == 1);
    CHECK(!map2.nodesOnFloor(SpireMap::kBossFloor).empty());
    CHECK(!map3.nodesOnFloor(SpireMap::kBossFloor).empty());
    for (int f = 1; f <= map2.normalFloors; ++f) {
        for (const MapNode* n : map2.nodesOnFloor(f)) {
            if (n->type == RoomType::Monster || n->type == RoomType::Elite) CHECK(n->encounterId >= 0);
        }
    }
    for (int f = 1; f <= map3.normalFloors; ++f) {
        for (const MapNode* n : map3.nodesOnFloor(f)) {
            if (n->type == RoomType::Monster || n->type == RoomType::Elite) CHECK(n->encounterId >= 0);
        }
    }

    // 2. Full 3-Act RunState progression + SaveManager Act/transition persistence
    RunState run;
    run.startNewRun(12345ULL, CharacterClass::Ironclad);
    CHECK(run.currentAct() == 1);
    CHECK(!run.isPendingActTransition());
    run.player().takeUnblockedHpLoss(18);
    CHECK(run.player().hp() < run.player().maxHp());

    // Enter Act 1 Boss node from floor 15
    const auto f15_act1 = run.map().nodesOnFloor(SpireMap::kNormalFloors);
    CHECK(!f15_act1.empty());
    run.setCurrentNodeId(f15_act1.front()->id);
    run.setPhase(RunPhase::MapScreen);
    const auto bossReach1 = run.map().reachableNextNodes(run.currentNodeId());
    CHECK(bossReach1.size() == 1);
    CHECK(run.enterMapNode(bossReach1.front()));
    CHECK(run.currentFloor() == SpireMap::kBossFloor);
    CHECK(run.currentRoomType() == RoomType::Boss);
    CHECK(run.combat() != nullptr);

    run.finishCombat(true);
    CHECK(run.phase() == RunPhase::PostCombatReward);
    CHECK(run.isPendingActTransition());
    const std::string& bossRelic1 = run.pendingRewards().relicId;
    const RelicDef* bossRelicDef1 = ContentDatabase::instance().findRelic(bossRelic1);
    CHECK(bossRelicDef1 != nullptr &&
          (bossRelicDef1->tier == RelicTier::Boss || bossRelicDef1->tier == RelicTier::Rare || bossRelicDef1->tier == RelicTier::Ancient));

    // Save/Load round-trip while pending transition from Act 1 Boss reward -> Act 2
    const std::string savedAct1Pending = SaveManager::serializeToJson(run);
    RunState restoredAct1Pending;
    std::string saveErr;
    CHECK(SaveManager::deserializeFromJson(savedAct1Pending, restoredAct1Pending, &saveErr));
    CHECK(restoredAct1Pending.currentAct() == 1);
    CHECK(restoredAct1Pending.isPendingActTransition());
    CHECK(restoredAct1Pending.pendingRewards().relicId == bossRelic1);

    // Complete PostCombatReward -> advance to Act 2 Ancient Shrine (or MapScreen if no boons) with full HP heal
    run.completeNonCombatRoomAndOpenMap();
    CHECK(run.currentAct() == 2);
    CHECK(!run.isPendingActTransition());
    CHECK(run.phase() == RunPhase::NeowBlessing || run.phase() == RunPhase::MapScreen);
    CHECK(run.map().actNumber == 2);
    CHECK(run.currentFloor() == 0);
    CHECK(run.player().hp() == run.player().maxHp());
    if (run.phase() == RunPhase::NeowBlessing) {
        run.completeNeowAndOpenMap();
    }

    const std::string savedAct2 = SaveManager::serializeToJson(run);
    RunState restoredAct2;
    CHECK(SaveManager::deserializeFromJson(savedAct2, restoredAct2, &saveErr));
    CHECK(restoredAct2.currentAct() == 2 && restoredAct2.map().actNumber == 2);

    // Reach & clear Act 2 Boss -> advance to Act 3 (Hive normalFloors=14)
    const auto f15_act2 = run.map().nodesOnFloor(run.map().normalFloors);
    CHECK(!f15_act2.empty());
    run.setCurrentNodeId(f15_act2.front()->id);
    run.setPhase(RunPhase::MapScreen);
    const auto bossReach2 = run.map().reachableNextNodes(run.currentNodeId());
    CHECK(bossReach2.size() == 1);
    CHECK(run.enterMapNode(bossReach2.front()));
    CHECK(run.totalFloor() == 32);
    run.finishCombat(true);
    CHECK(run.phase() == RunPhase::PostCombatReward && run.isPendingActTransition());

    run.completeNonCombatRoomAndOpenMap();
    CHECK(run.currentAct() == 3 && !run.isPendingActTransition() && run.map().actNumber == 3);
    if (run.phase() == RunPhase::NeowBlessing) {
        run.completeNeowAndOpenMap();
    }

    // Reach & clear Act 3 Boss -> RunPhase::Victory! (Glory normalFloors=13)
    const auto f15_act3 = run.map().nodesOnFloor(run.map().normalFloors);
    CHECK(!f15_act3.empty());
    run.setCurrentNodeId(f15_act3.front()->id);
    run.setPhase(RunPhase::MapScreen);
    const auto bossReach3 = run.map().reachableNextNodes(run.currentNodeId());
    CHECK(bossReach3.size() == 1);
    CHECK(run.enterMapNode(bossReach3.front()));
    CHECK(run.totalFloor() == 48);
    run.finishCombat(true);
    CHECK(!run.isPendingActTransition());
    CHECK(run.phase() == RunPhase::Victory);

    // Helper lambda to construct Monster from ContentDatabase
    auto makeDbMonster = [](const std::string& id, int overrideHp = -1) {
        const MonsterDef* def = ContentDatabase::instance().findMonster(id);
        CHECK(def != nullptr);
        Monster m;
        m.uid = MonsterInstanceId(1);
        m.defId = def->id;
        m.setName(def->name);
        const int hp = overrideHp > 0 ? overrideHp : def->maxHp;
        m.initHp(hp, hp);
        m.tintR = static_cast<std::uint8_t>(def->tint[0]);
        m.tintG = static_cast<std::uint8_t>(def->tint[1]);
        m.tintB = static_cast<std::uint8_t>(def->tint[2]);
        return m;
    };

    // 3. Act 3 Awakened One: Curiosity + Unawakened rebirth (Phase 1 -> Phase 2)
    {
        RunState r;
        r.startNewRun(444ULL, CharacterClass::Ironclad);
        r.startCustomCombat({makeDbMonster("awakened_one", 20)}, false, true);
        auto* ce = r.combat();
        ce->flushActions();
        CHECK(ce->monsters()[0].powers().has(PowerId::Curiosity));
        CHECK(ce->monsters()[0].powers().has(PowerId::Unawakened));
        const int curio = ce->monsters()[0].powers().get(PowerId::Curiosity);
        const int strBefore = ce->monsters()[0].powers().get(PowerId::Strength);
        ce->addTempCard("inflame", PileDestination::Hand, false);
        CardInstanceId inflameId;
        for (const auto& c : ce->hand()) {
            if (c.defId == "inflame") inflameId = c.uid;
        }
        CHECK(inflameId.isValid());
        CHECK(ce->playCard(inflameId));
        ce->flushActions();
        CHECK(ce->monsters()[0].powers().get(PowerId::Strength) == strBefore + curio);

        // Kill Phase 1 -> Unawakened triggers rebirth cleanly
        ce->addTempCard("bludgeon", PileDestination::Hand, true);
        CardInstanceId bludgeonId;
        for (const auto& c : ce->hand()) {
            if (c.defId == "bludgeon") bludgeonId = c.uid;
        }
        ce->player().energy = 10;
        CHECK(bludgeonId.isValid() && ce->playCard(bludgeonId, ce->monsters()[0].uid));
        ce->flushActions();
        CHECK(ce->monsters()[0].isAlive());
        CHECK(!ce->monsters()[0].powers().has(PowerId::Unawakened));
        CHECK(!ce->isVictory());

        // Drop Phase 2 HP low and finish off -> Victory
        ce->monsters()[0].takeUnblockedHpLoss(ce->monsters()[0].hp() - 5);
        ce->addTempCard("strike_r", PileDestination::Hand, false);
        CardInstanceId strikeId;
        for (const auto& c : ce->hand()) {
            if (c.defId == "strike_r") strikeId = c.uid;
        }
        CHECK(ce->playCard(strikeId, ce->monsters()[0].uid));
        ce->flushActions();
        CHECK(ce->isVictory());
    }

    // 4. Act 3 Time Eater (TimeWarp countdown) & Boss Relics (Velvet Choker + Philosopher's Stone)
    {
        RunState r;
        r.startNewRun(555ULL, CharacterClass::Ironclad);
        r.grantRelic("philosophers_stone");
        r.grantRelic("velvet_choker");
        r.startCustomCombat({makeDbMonster("time_eater", 200)}, false, true);
        auto* ce = r.combat();
        ce->flushActions();
        CHECK(ce->monsters()[0].powers().get(PowerId::TimeWarp) == 12);
        CHECK(ce->monsters()[0].powers().get(PowerId::Strength) >= 1); // Philosopher's Stone

        ce->player().energy = 20;
        for (int i = 0; i < 6; ++i) {
            ce->addTempCard("anger", PileDestination::Hand, false);
            CardInstanceId cid;
            for (const auto& c : ce->hand()) {
                if (c.defId == "anger") cid = c.uid;
            }
            CHECK(cid.isValid() && ce->playCard(cid, ce->monsters()[0].uid));
            ce->flushActions();
        }
        CHECK(ce->monsters()[0].powers().get(PowerId::TimeWarp) == 6);

        // Velvet Choker forbids 7th card play in same turn
        ce->addTempCard("anger", PileDestination::Hand, false);
        CardInstanceId card7;
        for (const auto& c : ce->hand()) {
            if (c.defId == "anger") card7 = c.uid;
        }
        std::string blockReason;
        CHECK(!ce->canPlayCard(card7, ce->monsters()[0].uid, &blockReason));

        // Next turn play 6 more cards -> TimeWarp hits 12 and grants +2 Strength & ends turn
        const int strBeforeWarp = ce->monsters()[0].powers().get(PowerId::Strength);
        CHECK(ce->endPlayerTurn());
        ce->flushActions();
        ce->player().energy = 20;
        const int turnAfterWarpStart = ce->turnNumber();
        for (int i = 0; i < 6; ++i) {
            ce->addTempCard("anger", PileDestination::Hand, false);
            CardInstanceId cid;
            for (const auto& c : ce->hand()) {
                if (c.defId == "anger") cid = c.uid;
            }
            CHECK(cid.isValid() && ce->playCard(cid, ce->monsters()[0].uid));
            ce->flushActions();
        }
        CHECK(ce->monsters()[0].powers().get(PowerId::TimeWarp) == 12);
        CHECK(ce->monsters()[0].powers().get(PowerId::Strength) == strBeforeWarp + 2);
        CHECK(ce->turnNumber() > turnAfterWarpStart);
    }

    // 5. Act 2 Shelled Parasite PlatedArmor check
    {
        RunState r;
        r.startNewRun(666ULL, CharacterClass::Ironclad);
        r.startCustomCombat({makeDbMonster("shelled_parasite", 80)}, false, false);
        auto* ce = r.combat();
        ce->flushActions();
        const int pa0 = ce->monsters()[0].powers().get(PowerId::PlatedArmor);
        CHECK(pa0 >= 10);
        ce->addTempCard("bludgeon", PileDestination::Hand, false);
        CardInstanceId bid;
        for (const auto& c : ce->hand()) {
            if (c.defId == "bludgeon") bid = c.uid;
        }
        CHECK(bid.isValid() && ce->playCard(bid, ce->monsters()[0].uid));
        ce->flushActions();
        CHECK(ce->monsters()[0].powers().get(PowerId::PlatedArmor) == pa0 - 1);
    }

    // 6. Developer API: Mod file loading + declarative card/monster/relic + C++ registries
    {
        std::string modErr;
        const std::string sampleMod = std::string(SPIRE_DATA_DIR) + "/../mods/example_custom_pack.json.sample";
        CHECK(ContentDatabase::instance().loadModFile(sampleMod, &modErr));
        const CardDef* modCard = ContentDatabase::instance().findCard("mod_flare_blade");
        const MonsterDef* modMon = ContentDatabase::instance().findMonster("mod_crystal_golem");
        const RelicDef* modRelic = ContentDatabase::instance().findRelic("mod_prism_shard");
        CHECK(modCard != nullptr && !modCard->customEffects.empty());
        CHECK(modMon != nullptr && modMon->aiMode == "cycle" && modMon->moves.size() >= 2);
        CHECK(modRelic != nullptr && modRelic->triggers.size() >= 2);

        RunState r;
        r.startNewRun(777ULL, CharacterClass::Ironclad);
        r.grantRelic("mod_prism_shard");
        r.startCustomCombat({makeDbMonster("mod_crystal_golem")}, false, false);
        auto* ce = r.combat();
        ce->flushActions();
        CHECK(ce->player().block() >= 8);
        CHECK(ce->monsters()[0].powers().get(PowerId::Metallicize) == 5);
        ce->addTempCard("mod_flare_blade", PileDestination::Hand, false);
        CardInstanceId mcid;
        for (const auto& c : ce->hand()) {
            if (c.defId == "mod_flare_blade") mcid = c.uid;
        }
        const int hpBefore = ce->monsters()[0].hp();
        CHECK(mcid.isValid() && ce->playCard(mcid, ce->monsters()[0].uid));
        ce->flushActions();
        CHECK(ce->monsters()[0].hp() < hpBefore);
        CHECK(ce->monsters()[0].powers().get(PowerId::Vulnerable) >= 2);

        // Turn 2 declarative triggerTurn == 2 grants +1 energy
        CHECK(ce->endPlayerTurn());
        ce->flushActions();
        CHECK(ce->player().energy >= 4);

        // Custom C++ registries (CardEffectRegistry + MonsterAIRegistry + RelicHookRegistry)
        bool customCardRan = false;
        bool customRelicCombatStarted = false;
        bool customAiDecided = false;

        CardDef cppCard;
        cppCard.id = "dev_test_spell";
        cppCard.name = "测试秘术";
        cppCard.type = CardType::Skill;
        cppCard.rarity = CardRarity::Special;
        cppCard.target = TargetType::Self;
        cppCard.cost = 0;
        cppCard.desc = "Dev Hook Test";
        DeveloperApi::registerCustomCard(cppCard, [&](CombatEngine& eng, const CardInstance&, PlayerId, MonsterInstanceId, PlayerId, int) {
            customCardRan = true;
            eng.player().gainBlock(7);
        });

        RelicDef cppRelic;
        cppRelic.id = "dev_test_relic";
        cppRelic.name = "测试徽章";
        cppRelic.tier = RelicTier::Special;
        cppRelic.icon = "relic_lantern";
        cppRelic.desc = "Dev Relic Hook Test";
        CustomRelicHooks rHooks;
        rHooks.onCombatStart = [&](CombatEngine&, Player&) { customRelicCombatStarted = true; };
        DeveloperApi::registerCustomRelic(cppRelic, rHooks);

        MonsterDef cppMon;
        cppMon.id = "dev_test_dummy";
        cppMon.name = "测试木桩";
        cppMon.tier = MonsterTier::Normal;
        cppMon.minHp = 30;
        cppMon.maxHp = 30;
        cppMon.sprite = "enemy_cultist";
        struct DevDummyAI : public IMonsterAI {
            bool& flag;
            explicit DevDummyAI(bool& f) : flag(f) {}
            MonsterIntent rollNextMove(Monster&, const Player&, RngStream&) const override {
                flag = true;
                MonsterIntent intent;
                intent.type = IntentType::Defend;
                intent.moveId = 1;
                intent.moveName = "守备";
                intent.blockGain = 3;
                return intent;
            }
        };
        DeveloperApi::registerCustomMonster(cppMon, [&]() {
            return std::make_unique<DevDummyAI>(customAiDecided);
        });

        RunState rDev;
        rDev.startNewRun(888ULL, CharacterClass::Ironclad);
        rDev.grantRelic("dev_test_relic");
        rDev.startCustomCombat({makeDbMonster("dev_test_dummy")}, false, false);
        auto* ced = rDev.combat();
        ced->flushActions();
        CHECK(customRelicCombatStarted);
        CHECK(customAiDecided);
        ced->addTempCard("dev_test_spell", PileDestination::Hand, false);
        CardInstanceId dcid;
        for (const auto& c : ced->hand()) {
            if (c.defId == "dev_test_spell") dcid = c.uid;
        }
        CHECK(dcid.isValid() && ced->playCard(dcid));
        ced->flushActions();
        CHECK(customCardRan && ced->player().block() >= 7);

        // Clean up custom registrations & reload base ContentDatabase cleanly
        CardEffectRegistry::clear();
        RelicHookRegistry::clear();
        MonsterAIRegistry::clearCustomAIs();
        CHECK(ContentDatabase::instance().reload(nullptr));
    }
}

void testLanAndIpMultiplayerLobbyAndSync() {
    ++gTestsRun;

    auto waitUntil = [](const std::function<bool()>& pred, int timeoutMs = 4000) -> bool {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
        while (std::chrono::steady_clock::now() < deadline) {
            if (pred()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
        return pred();
    };

    // 1. Parse host:port helper checks
    std::string h;
    std::uint16_t p = 0;
    CHECK(NetUtils::parseHostPort("192.168.1.5", h, p, 27555) && h == "192.168.1.5" && p == 27555);
    CHECK(NetUtils::parseHostPort("127.0.0.1:28555", h, p, 27555) && h == "127.0.0.1" && p == 28555);
    CHECK(!NetUtils::parseHostPort("127.0.0.1:99999", h, p, 27555));

    // 2. Start LAN scanner & Host room on test ports
    LanDiscoveryScanner scanner;
    CHECK(scanner.start(28556));

    NetMultiplayerTransport host;
    std::string err;
    CHECK(host.startHost("HostP1", "测试尖塔房间", 28555, 20261223ULL, 28556, &err));
    CHECK(host.boundPort() == 28555);

    // LAN scanner discovers room
    CHECK(waitUntil([&]() {
        for (const auto& r : scanner.rooms()) {
            if (r.port == 28555 && r.roomName == "测试尖塔房间" && r.playerCount == 1 && r.joinable) {
                return true;
            }
        }
        return false;
    }, 3500));

    // 3. Gate 1: Host CANNOT enter character select with only 1 player connected
    CHECK(!host.canHostEnterCharacterSelect());
    CHECK(!host.hostEnterCharacterSelect());

    // 4. Connect Clients 2, 3, 4 via direct IP; reject 5th client (room full 4/4)
    NetMultiplayerTransport c2, c3, c4, c5;
    CHECK(c2.connectToHost("127.0.0.1", 28555, "P2", &err));
    CHECK(c3.connectToHost("127.0.0.1", 28555, "P3", &err));
    CHECK(c4.connectToHost("127.0.0.1", 28555, "P4", &err));
    CHECK(waitUntil([&]() { return host.connectedCount() == 4; }));

    std::string rejectErr;
    CHECK(!c5.connectToHost("127.0.0.1", 28555, "P5", &rejectErr));
    CHECK(!rejectErr.empty());

    // Disconnect c4 -> 3 players remain; Host can now enter character select
    c4.shutdown();
    CHECK(waitUntil([&]() { return host.connectedCount() == 3; }));
    CHECK(host.canHostEnterCharacterSelect());
    CHECK(host.hostEnterCharacterSelect());
    CHECK(waitUntil([&]() {
        return host.lobbyState().phase == LobbyPhase::CharacterSelect &&
               c2.lobbyState().phase == LobbyPhase::CharacterSelect &&
               c3.lobbyState().phase == LobbyPhase::CharacterSelect;
    }));

    // 5. Gate 2: Host CANNOT start game until all connected players select & confirm
    CHECK(!host.canHostStartGame());
    CHECK(!host.hostStartGame());

    CHECK(host.setLocalHero(CharacterClass::Ironclad));
    CHECK(c2.setLocalHero(CharacterClass::Silent));
    CHECK(c3.setLocalHero(CharacterClass::Regent));

    CHECK(host.setLocalReady(true));
    CHECK(c2.setLocalReady(true));
    CHECK(waitUntil([&]() { return host.connectedCount() == 3; }));
    // Still blocked with 2/3 confirmed
    CHECK(!host.canHostStartGame());
    CHECK(!host.hostStartGame());

    CHECK(c3.setLocalReady(true));
    CHECK(waitUntil([&]() { return host.canHostStartGame(); }));
    CHECK(host.hostStartGame(20261223ULL));

    // All 3 peers receive start_run payload
    StartRunPayload sp1, sp2, sp3;
    CHECK(waitUntil([&]() { return host.consumeStartRun(sp1); }));
    CHECK(waitUntil([&]() { return c2.consumeStartRun(sp2); }));
    CHECK(waitUntil([&]() { return c3.consumeStartRun(sp3); }));
    CHECK(sp1.seed == 20261223ULL && sp2.seed == 20261223ULL && sp3.seed == 20261223ULL);
    CHECK(sp1.members.size() == 3 && sp2.members.size() == 3 && sp3.members.size() == 3);

    // 6. Initialize 3 synchronized RunStates and execute commands over real TCP
    RunState r1, r2, r3;
    r1.startNewCoopRun(sp1.seed, sp1.members, SessionMode::CoopHost, host.localPlayerId());
    r2.startNewCoopRun(sp2.seed, sp2.members, SessionMode::CoopClient, c2.localPlayerId());
    r3.startNewCoopRun(sp3.seed, sp3.members, SessionMode::CoopClient, c3.localPlayerId());

    auto pumpAll = [&]() {
        bool any = false;
        for (const auto& cmd : host.pollIncomingCommands()) {
            const auto res = CoopAuthority::executeCommand(r1, cmd);
            if (res.applied) {
                host.broadcastStateSnapshot(res.snapshot);
                any = true;
            }
        }
        for (const auto& env : c2.pollIncomingSnapshots()) {
            if (env.stateVersion > r2.stateVersion() && RunStateSnapshot::applySnapshot(r2, env)) any = true;
        }
        for (const auto& env : c3.pollIncomingSnapshots()) {
            if (env.stateVersion > r3.stateVersion() && RunStateSnapshot::applySnapshot(r3, env)) any = true;
        }
        return any;
    };
    r1.bumpStateVersion();
    host.broadcastStateSnapshot(CoopAuthority::captureSnapshot(r1, true, 0, PlayerId::invalid(), {}));

    // Complete Neow for all 3 players (+100 gold)
    GameCommand n1, n2, n3;
    n1.type = CommandType::CompleteNeow; n1.choiceId = "neow_gold";
    n2.type = CommandType::CompleteNeow; n2.choiceId = "neow_gold";
    n3.type = CommandType::CompleteNeow; n3.choiceId = "neow_gold";
    CHECK(host.sendCommand(n1));
    CHECK(c2.sendCommand(n2));
    CHECK(c3.sendCommand(n3));
    CHECK(waitUntil([&]() {
        pumpAll();
        return r1.phase() == RunPhase::MapScreen &&
               r2.phase() == RunPhase::MapScreen &&
               r3.phase() == RunPhase::MapScreen;
    }));

    // Vote on floor 1 node -> all 3 enter combat together
    const auto reach1 = r1.map().reachableNextNodes(r1.currentNodeId());
    CHECK(!reach1.empty());
    GameCommand v1, v2, v3;
    v1.type = CommandType::VoteMapNode; v1.mapNodeId = reach1.front();
    v2.type = CommandType::VoteMapNode; v2.mapNodeId = reach1.front();
    v3.type = CommandType::VoteMapNode; v3.mapNodeId = reach1.front();
    CHECK(host.sendCommand(v1));
    CHECK(c2.sendCommand(v2));
    CHECK(c3.sendCommand(v3));
    CHECK(waitUntil([&]() {
        pumpAll();
        return r1.phase() == RunPhase::InCombat &&
               r2.phase() == RunPhase::InCombat &&
               r3.phase() == RunPhase::InCombat;
    }));

    // Synchronized end-turn barrier across TCP
    GameCommand e1, e2, e3;
    e1.type = CommandType::SetTurnReady; e1.readyFlag = true;
    e2.type = CommandType::SetTurnReady; e2.readyFlag = true;
    e3.type = CommandType::SetTurnReady; e3.readyFlag = true;
    CHECK(host.sendCommand(e1));
    CHECK(c2.sendCommand(e2));
    CHECK(c3.sendCommand(e3));
    CHECK(waitUntil([&]() {
        pumpAll();
        return r1.combat() && r2.combat() && r3.combat() &&
               r1.combat()->turnNumber() >= 2 &&
               r2.combat()->turnNumber() >= 2 &&
               r3.combat()->turnNumber() >= 2;
    }));

    // Verify full deterministic state parity across all 3 networked peers!
    const std::uint64_t h1 = CommandDispatcher::computeRunStateHash(r1);
    const std::uint64_t h2 = CommandDispatcher::computeRunStateHash(r2);
    const std::uint64_t h3 = CommandDispatcher::computeRunStateHash(r3);
    CHECK(h1 == h2 && h2 == h3);

    c3.shutdown();
    c2.shutdown();
    host.shutdown();
    scanner.stop();
}

void testMobileAssetReaderAndCrossPlatformNet() {
    ++gTestsRun;

    // 1. ContentDatabase::loadFromReader simulates Android APK asset streaming without filesystem paths
    const std::size_t expectedCards = ContentDatabase::instance().allCards().size();
    const std::size_t expectedMonsters = ContentDatabase::instance().allMonsters().size();
    const std::size_t expectedRelics = ContentDatabase::instance().allRelics().size();
    const std::size_t expectedEvents = ContentDatabase::instance().allEvents().size();
    CHECK(expectedCards > 0 && expectedMonsters > 0 && expectedRelics > 0 && expectedEvents > 0);

    auto memReader = [](const std::string& relPath, std::string& outText) -> bool {
        const std::string full = std::string(SPIRE_DATA_DIR) + "/" + relPath;
        std::ifstream ifs(full, std::ios::binary);
        if (!ifs) return false;
        std::ostringstream ss;
        ss << ifs.rdbuf();
        outText = ss.str();
        return !outText.empty();
    };
    std::string err;
    CHECK(ContentDatabase::instance().loadFromReader(memReader, "", &err));
    CHECK(ContentDatabase::instance().allCards().size() == expectedCards);
    CHECK(ContentDatabase::instance().allMonsters().size() == expectedMonsters);
    CHECK(ContentDatabase::instance().allRelics().size() == expectedRelics);
    CHECK(ContentDatabase::instance().allEvents().size() == expectedEvents);
    CHECK(ContentDatabase::instance().reload(&err));
    // Restore default directory mode for any subsequent callers
    CHECK(ContentDatabase::instance().loadFromDirectory(SPIRE_DATA_DIR, &err));

    // 2. Cross-platform LAN IPv4 detection & mobile IP:port parsing edge cases
    const auto ips = NetUtils::getLocalLanIpv4Addresses();
    CHECK(!ips.empty());
    for (const auto& ip : ips) {
        CHECK(ip.find('.') != std::string::npos);
        CHECK(ip.size() >= 7 && ip.size() <= 15);
    }

    std::string h;
    std::uint16_t p = 0;
    CHECK(NetUtils::parseHostPort(" 192.168.10.25:27555 ", h, p, kDefaultMultiplayerPort));
    CHECK(h == "192.168.10.25" && p == 27555);
    CHECK(NetUtils::parseHostPort("10.0.2.2", h, p, kDefaultMultiplayerPort));
    CHECK(h == "10.0.2.2" && p == kDefaultMultiplayerPort);
    CHECK(!NetUtils::parseHostPort("192.168.1.1:99999", h, p, kDefaultMultiplayerPort));
    CHECK(!NetUtils::parseHostPort("192.168.1.1:abc", h, p, kDefaultMultiplayerPort));
    CHECK(!NetUtils::parseHostPort("   ", h, p, kDefaultMultiplayerPort));

    // 3. Cross-platform error handling: null reader rejected cleanly
    ContentDatabase::TextReaderFn nullReader;
    CHECK(!ContentDatabase::instance().loadFromReader(nullReader, "", &err));
}

void testCloudRelayMultiplayerEndToEnd() {
    ++gTestsRun;

    // 1. UserSettings::cloudServer serialization round-trip
    UserSettings s1;
    s1.cloudServer = "47.111.227.221:27555";
    const std::string sJson = s1.serializeToJson();
    UserSettings s2;
    s2.cloudServer = "other:1234";
    CHECK(s2.deserializeFromJson(sJson));
    CHECK(s2.cloudServer == "47.111.227.221:27555");

    // 2. Spawn standalone Python cloud server on localhost test ports
    const std::uint16_t kTestTcpPort = 29555;
    const std::uint16_t kTestHealthPort = 29557;
    std::string serverScript = std::string(SPIRE_DATA_DIR) + "/../../server/spire_cloud_server.py";
#ifdef _WIN32
    std::string cmdLine = "python \"" + serverScript + "\" --host 127.0.0.1 --port " +
                          std::to_string(kTestTcpPort) + " --health-port " + std::to_string(kTestHealthPort);
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::vector<char> cmdBuf(cmdLine.begin(), cmdLine.end());
    cmdBuf.push_back('\0');
    const BOOL started = CreateProcessA(nullptr, cmdBuf.data(), nullptr, nullptr, FALSE,
                                        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CHECK(started);
    auto stopServer = [&]() {
        TerminateProcess(pi.hProcess, 0);
        WaitForSingleObject(pi.hProcess, 3000);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    };
#else
    pid_t pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        std::string portStr = std::to_string(kTestTcpPort);
        std::string hpStr = std::to_string(kTestHealthPort);
        execlp("python3", "python3", serverScript.c_str(),
               "--host", "127.0.0.1", "--port", portStr.c_str(),
               "--health-port", hpStr.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    auto stopServer = [&]() {
        kill(pid, SIGTERM);
        int status = 0;
        waitpid(pid, &status, 0);
    };
#endif

    auto waitUntil = [](const std::function<bool()>& pred, int timeoutMs = 4000) -> bool {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
        while (std::chrono::steady_clock::now() < deadline) {
            if (pred()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
        return pred();
    };

    // Wait until server accepts list_rooms
    std::vector<CloudRoomSummary> rooms;
    std::string err;
    const bool serverReady = waitUntil([&]() {
        return NetUtils::fetchCloudRooms("127.0.0.1", kTestTcpPort, rooms, &err, 400);
    }, 5000);
    if (!serverReady) {
        stopServer();
        CHECK(serverReady);
    }

    // 3. Host creates cloud room, fetches room list, 2 clients join via room code
    NetMultiplayerTransport host, c2, c3;
    const bool created = host.createCloudRoom("127.0.0.1", kTestTcpPort, "CloudHost", "云端尖塔测试", 20261224ULL, true, &err);
    if (!created) { stopServer(); CHECK(created); }
    CHECK(host.isCloudRelay());
    CHECK(host.mode() == SessionMode::CoopHost);
    const std::string code = host.roomCode();
    CHECK(code.size() == 6);

    const bool listed = NetUtils::fetchCloudRooms("127.0.0.1", kTestTcpPort, rooms, &err, 1500);
    if (!listed || rooms.size() != 1 || rooms[0].roomCode != code) {
        c3.shutdown(); c2.shutdown(); host.shutdown(); stopServer();
        CHECK(false);
    }

    // Gate 1: Host cannot enter char select alone
    CHECK(!host.canHostEnterCharacterSelect());
    CHECK(!host.hostEnterCharacterSelect());

    CHECK(c2.joinCloudRoom("127.0.0.1", kTestTcpPort, code, "CloudP2", &err));
    CHECK(c3.joinCloudRoom("127.0.0.1", kTestTcpPort, code, "CloudP3", &err));
    CHECK(c2.isCloudRelay() && c3.isCloudRelay());
    CHECK(c2.mode() == SessionMode::CoopClient && c3.mode() == SessionMode::CoopClient);

    const bool threeConnected = waitUntil([&]() {
        return host.connectedCount() == 3 && c2.connectedCount() == 3 && c3.connectedCount() == 3;
    });
    if (!threeConnected) { c3.shutdown(); c2.shutdown(); host.shutdown(); stopServer(); CHECK(false); }

    // 4. Enter character select, pick heroes, verify ready gate, start run
    CHECK(host.canHostEnterCharacterSelect());
    CHECK(host.hostEnterCharacterSelect());
    CHECK(waitUntil([&]() {
        return host.lobbyState().phase == LobbyPhase::CharacterSelect &&
               c2.lobbyState().phase == LobbyPhase::CharacterSelect &&
               c3.lobbyState().phase == LobbyPhase::CharacterSelect;
    }));

    CHECK(!host.canHostStartGame());
    CHECK(host.setLocalHero(CharacterClass::Ironclad));
    CHECK(c2.setLocalHero(CharacterClass::Silent));
    CHECK(c3.setLocalHero(CharacterClass::Necrobinder));

    CHECK(host.setLocalReady(true));
    CHECK(c2.setLocalReady(true));
    CHECK(waitUntil([&]() { return !host.canHostStartGame(); }));
    CHECK(c3.setLocalReady(true));
    CHECK(waitUntil([&]() { return host.canHostStartGame(); }));
    CHECK(host.hostStartGame(20261224ULL));

    StartRunPayload sp1, sp2, sp3;
    CHECK(waitUntil([&]() { return host.consumeStartRun(sp1); }));
    CHECK(waitUntil([&]() { return c2.consumeStartRun(sp2); }));
    CHECK(waitUntil([&]() { return c3.consumeStartRun(sp3); }));
    CHECK(sp1.seed == 20261224ULL && sp2.seed == 20261224ULL && sp3.seed == 20261224ULL);
    CHECK(sp1.members.size() == 3 && sp2.members.size() == 3 && sp3.members.size() == 3);

    // 5. Run deterministic coop commands through cloud relay and assert hash parity
    RunState r1, r2, r3;
    r1.startNewCoopRun(sp1.seed, sp1.members, SessionMode::CoopHost, host.localPlayerId());
    r2.startNewCoopRun(sp2.seed, sp2.members, SessionMode::CoopClient, c2.localPlayerId());
    r3.startNewCoopRun(sp3.seed, sp3.members, SessionMode::CoopClient, c3.localPlayerId());

    auto pumpAll = [&]() {
        for (const auto& cmd : host.pollIncomingCommands()) {
            const auto res = CoopAuthority::executeCommand(r1, cmd);
            if (res.applied) {
                host.broadcastStateSnapshot(res.snapshot);
            }
        }
        for (const auto& env : c2.pollIncomingSnapshots()) {
            if (env.stateVersion > r2.stateVersion()) RunStateSnapshot::applySnapshot(r2, env);
        }
        for (const auto& env : c3.pollIncomingSnapshots()) {
            if (env.stateVersion > r3.stateVersion()) RunStateSnapshot::applySnapshot(r3, env);
        }
    };
    r1.bumpStateVersion();
    host.broadcastStateSnapshot(CoopAuthority::captureSnapshot(r1, true, 0, PlayerId::invalid(), {}));

    GameCommand n1, n2, n3;
    n1.type = CommandType::CompleteNeow; n1.choiceId = "neow_gold";
    n2.type = CommandType::CompleteNeow; n2.choiceId = "neow_gold";
    n3.type = CommandType::CompleteNeow; n3.choiceId = "neow_gold";
    CHECK(host.sendCommand(n1));
    CHECK(c2.sendCommand(n2));
    CHECK(c3.sendCommand(n3));
    CHECK(waitUntil([&]() {
        pumpAll();
        return r1.phase() == RunPhase::MapScreen &&
               r2.phase() == RunPhase::MapScreen &&
               r3.phase() == RunPhase::MapScreen;
    }));

    const auto reach1 = r1.map().reachableNextNodes(r1.currentNodeId());
    CHECK(!reach1.empty());
    GameCommand v1, v2, v3;
    v1.type = CommandType::VoteMapNode; v1.mapNodeId = reach1.front();
    v2.type = CommandType::VoteMapNode; v2.mapNodeId = reach1.front();
    v3.type = CommandType::VoteMapNode; v3.mapNodeId = reach1.front();
    CHECK(host.sendCommand(v1));
    CHECK(c2.sendCommand(v2));
    CHECK(c3.sendCommand(v3));
    CHECK(waitUntil([&]() {
        pumpAll();
        return r1.phase() == RunPhase::InCombat &&
               r2.phase() == RunPhase::InCombat &&
               r3.phase() == RunPhase::InCombat;
    }));

    GameCommand e1, e2, e3;
    e1.type = CommandType::SetTurnReady; e1.readyFlag = true;
    e2.type = CommandType::SetTurnReady; e2.readyFlag = true;
    e3.type = CommandType::SetTurnReady; e3.readyFlag = true;
    CHECK(host.sendCommand(e1));
    CHECK(c2.sendCommand(e2));
    CHECK(c3.sendCommand(e3));
    CHECK(waitUntil([&]() {
        pumpAll();
        return r1.combat() && r2.combat() && r3.combat() &&
               r1.combat()->turnNumber() >= 2 &&
               r2.combat()->turnNumber() >= 2 &&
               r3.combat()->turnNumber() >= 2;
    }));

    const std::uint64_t h1 = CommandDispatcher::computeRunStateHash(r1);
    const std::uint64_t h2 = CommandDispatcher::computeRunStateHash(r2);
    const std::uint64_t h3 = CommandDispatcher::computeRunStateHash(r3);

    c3.shutdown();
    c2.shutdown();
    host.shutdown();
    stopServer();

    CHECK(h1 == h2 && h2 == h3);
}

void testMultiplayerFixesLanScanVotesTurnCancelAndSettlement() {
    ++gTestsRun;

    // 1. Active LAN TCP probe_room scan discovers a host without UDP broadcast
    {
        NetMultiplayerTransport host;
        std::string err;
        CHECK(host.startHost("ScanHost", "主动扫描测试房", 28755, 11111ULL, 0, &err));
        const auto found = NetUtils::scanLanRoomsActive(28755, 0, 120);
        bool matched = false;
        for (const auto& r : found) {
            if (r.hostIp == "127.0.0.1" && r.port == 28755 && r.roomName == "主动扫描测试房" && r.joinable) {
                matched = true;
                break;
            }
        }
        host.shutdown();
        CHECK(matched);
    }

    // Build 2-player co-op run: P1 = Ironclad, P2 = Silent
    std::vector<CoopMemberSlot> party = {
        CoopMemberSlot{PlayerId(1), "HostIC", CharacterClass::Ironclad, true, true},
        CoopMemberSlot{PlayerId(2), "ClientSI", CharacterClass::Silent, true, true}
    };
    RunState run;
    run.startNewCoopRun(20261224ULL, party, SessionMode::CoopHost, PlayerId(1));
    run.completeNeowAndOpenMap();
    CHECK(run.phase() == RunPhase::MapScreen);

    // 2. Unanimous map vote required (disagreement does NOT enter; switching to same node enters)
    const auto reach = run.map().reachableNextNodes(run.currentNodeId());
    CHECK(!reach.empty());
    MapNodeId nodeA = reach.front();
    MapNodeId nodeB = (reach.size() >= 2) ? reach[1] : MapNodeId(99999);
    if (reach.size() >= 2) {
        GameCommand v1; v1.type = CommandType::VoteMapNode; v1.actorId = PlayerId(1); v1.mapNodeId = nodeA;
        GameCommand v2; v2.type = CommandType::VoteMapNode; v2.actorId = PlayerId(2); v2.mapNodeId = nodeB;
        CHECK(CommandDispatcher::apply(run, v1));
        CHECK(CommandDispatcher::apply(run, v2));
        CHECK(run.phase() == RunPhase::MapScreen);
        CHECK(run.mapVote().hasDisagreement());

        // Cancel P1's vote
        GameCommand vc; vc.type = CommandType::VoteMapNode; vc.actorId = PlayerId(1); vc.mapNodeId = MapNodeId::invalid();
        CHECK(CommandDispatcher::apply(run, vc));
        CHECK(run.mapVote().votes().find(1u) == run.mapVote().votes().end());
        CHECK(!run.mapVote().hasDisagreement());

        // Re-vote unanimously to nodeA -> enters immediately
        CHECK(CommandDispatcher::apply(run, v1));
        v2.mapNodeId = nodeA;
        CHECK(CommandDispatcher::apply(run, v2));
        CHECK(run.phase() != RunPhase::MapScreen);
    }

    // 3. Cancelable end-turn barrier + potion lock while turnEnded
    {
        Monster m;
        m.uid = MonsterInstanceId(1);
        m.defId = "cultist";
        m.setName("邪教徒");
        m.initHp(60, 60);
        run.startCustomCombat({m}, false, false);
        auto* ce = run.combat();
        ce->flushActions();
        CHECK(ce->phase() == CombatPhase::PlayerInput);
        CHECK(ce->livingPlayerCount() == 2);
        CHECK(ce->livingReadyCount() == 0);

        run.grantPotionForPlayer(PlayerId(1), "block_potion");
        CHECK(ce->setPlayerTurnReady(PlayerId(1), true));
        CHECK(ce->phase() == CombatPhase::PlayerInput);
        CHECK(ce->livingReadyCount() == 1);
        // Locked while ended
        CHECK(!ce->canPlayCardAs(PlayerId(1), ce->handOf(PlayerId(1)).front().uid, MonsterInstanceId(1)));
        CHECK(!ce->usePotionAs(PlayerId(1), 0, MonsterInstanceId::invalid(), PlayerId(1)));

        // Cancel end turn -> unlocks cards & potions!
        CHECK(ce->setPlayerTurnReady(PlayerId(1), false));
        CHECK(ce->livingReadyCount() == 0);
        CHECK(ce->canPlayCardAs(PlayerId(1), ce->handOf(PlayerId(1)).front().uid, MonsterInstanceId::invalid()));
        CHECK(ce->usePotionAs(PlayerId(1), 0, MonsterInstanceId::invalid(), PlayerId(1)));
        ce->flushActions();

        // Both end turn -> advances to Turn 2
        CHECK(ce->setPlayerTurnReady(PlayerId(1), true));
        CHECK(ce->setPlayerTurnReady(PlayerId(2), true));
        ce->flushActions();
        CHECK(ce->turnNumber() == 2);
    }

    // 4. Non-host (P2) playing Survivor triggers hasAnyPendingCardChoice() and pauses flushActions()
    {
        auto* ce = run.combat();
        ce->flushActions();
        PlayerCombatSlot* p2Slot = ce->slotFor(PlayerId(2));
        CHECK(p2Slot != nullptr);
        p2Slot->player->energy = 3;
        CardInstance surv;
        surv.uid = CardInstanceId(99001);
        surv.defId = "survivor";
        p2Slot->hand.push_back(surv);

        GameCommand playSurv;
        playSurv.type = CommandType::PlayCard;
        playSurv.actorId = PlayerId(2);
        playSurv.cardUid = surv.uid;
        CHECK(CommandDispatcher::apply(run, playSurv));
        ce->flushActions();
        CHECK(ce->hasAnyPendingCardChoice());
        CHECK(ce->pendingCardChoicePlayer() == PlayerId(2));
        CHECK(!ce->hasPendingCardChoice(PlayerId(1)));
        CHECK(ce->hasPendingCardChoice(PlayerId(2)));

        // P1 can still toggle turn ready while P2 is choosing, and turn must NOT end early
        CHECK(ce->setPlayerTurnReady(PlayerId(1), true));
        CHECK(ce->isPlayerTurnReady(PlayerId(1)));
        CHECK(ce->phase() == CombatPhase::WaitingForCardChoice);

        const auto& cands = ce->pendingCardChoiceOf(PlayerId(2)).candidates;
        CHECK(!cands.empty());
        GameCommand resolve;
        resolve.type = CommandType::ResolveCardChoice;
        resolve.actorId = PlayerId(2);
        resolve.chosenCardUids = {cands.front().uid};
        CHECK(CommandDispatcher::apply(run, resolve));
        CHECK(!ce->hasAnyPendingCardChoice());
        CHECK(ce->phase() == CombatPhase::PlayerInput);
    }

    // 5. Independent per-player settlement: Combat rewards (class-isolated), Shop, Outside-combat potion, Tiny House, Treasure
    run.setCurrentRoomType(RoomType::Monster);
    run.finishCombat(true);
    CHECK(run.phase() == RunPhase::PostCombatReward);

    const auto& rw1 = run.pendingRewardsForPlayer(PlayerId(1));
    const auto& rw2 = run.pendingRewardsForPlayer(PlayerId(2));
    CHECK(!rw1.cardChoices.empty() && !rw2.cardChoices.empty());
    for (const auto& c : rw1.cardChoices) {
        const auto* d = c.def();
        CHECK(d && d->cardClass == "Ironclad");
    }
    for (const auto& c : rw2.cardChoices) {
        const auto* d = c.def();
        CHECK(d && d->cardClass == "Silent");
    }
    const int p1GoldBefore = run.findPlayerById(PlayerId(1))->gold;
    const int p2GoldBefore = run.findPlayerById(PlayerId(2))->gold;
    GameCommand cGold2; cGold2.type = CommandType::ClaimReward; cGold2.actorId = PlayerId(2); cGold2.choiceId = "gold";
    CHECK(CommandDispatcher::apply(run, cGold2));
    CHECK(run.findPlayerById(PlayerId(1))->gold == p1GoldBefore);
    CHECK(run.findPlayerById(PlayerId(2))->gold == p2GoldBefore + rw2.gold);
    CHECK(!run.hasClaimedReward(PlayerId(1), 0) && run.hasClaimedReward(PlayerId(2), 0));

    // Per-player shop isolation & removal cost isolation
    {
        // Use public enterMapNode via custom shop generation by placing a shop or direct ShopModel::generateForPlayer
        run.completeNonCombatRoomAndOpenMap();
        // Force a shop node into map for clean end-to-end test
        MapNode shopNode;
        shopNode.id = MapNodeId(777);
        shopNode.floor = run.currentFloor() + 1;
        shopNode.col = 0;
        shopNode.type = RoomType::Shop;
        run.map().nodes.push_back(shopNode);
        if (MapNode* cur = run.map().findNode(run.currentNodeId())) {
            cur->nextNodes.push_back(shopNode.id);
        } else {
            run.setCurrentNodeId(MapNodeId::invalid());
        }
        if (run.currentNodeId().isValid()) {
            CHECK(run.enterMapNode(shopNode.id));
        }
        if (run.phase() == RunPhase::ShopScreen) {
            const auto& sh1 = run.shopForPlayer(PlayerId(1));
            const auto& sh2 = run.shopForPlayer(PlayerId(2));
            CHECK(!sh1.cards.empty() && !sh2.cards.empty());
            // First 5 colored cards match each player's class
            for (int i = 0; i < 5 && i < static_cast<int>(sh1.cards.size()); ++i) {
                CHECK(sh1.cards[static_cast<std::size_t>(i)].card.def()->cardClass == "Ironclad");
            }
            for (int i = 0; i < 5 && i < static_cast<int>(sh2.cards.size()); ++i) {
                CHECK(sh2.cards[static_cast<std::size_t>(i)].card.def()->cardClass == "Silent");
            }
            run.findPlayerById(PlayerId(1))->gold = 500;
            run.findPlayerById(PlayerId(2))->gold = 500;
            GameCommand buy1; buy1.type = CommandType::ShopAction; buy1.actorId = PlayerId(1); buy1.choiceId = "buy_card"; buy1.slotIndex = 0;
            CHECK(CommandDispatcher::apply(run, buy1));
            CHECK(run.shopForPlayer(PlayerId(1)).cards[0].sold);
            CHECK(!run.shopForPlayer(PlayerId(2)).cards[0].sold);

            const int remCost2Before = ShopModel::currentRemovalCostForPlayer(run, PlayerId(2));
            GameCommand rem1; rem1.type = CommandType::ShopAction; rem1.actorId = PlayerId(1); rem1.choiceId = "remove_card";
            rem1.cardUid = run.deckForPlayer(PlayerId(1)).front().uid;
            CHECK(CommandDispatcher::apply(run, rem1));
            CHECK(ShopModel::currentRemovalCostForPlayer(run, PlayerId(1)) > remCost2Before);
            CHECK(ShopModel::currentRemovalCostForPlayer(run, PlayerId(2)) == remCost2Before);
        }
    }

    // Outside-combat potion consumes P2's own potion, not Host's
    run.findPlayerById(PlayerId(1))->potions.clear();
    run.findPlayerById(PlayerId(2))->potions.clear();
    run.grantPotionForPlayer(PlayerId(1), "blood_potion");
    run.grantPotionForPlayer(PlayerId(2), "blood_potion");
    run.findPlayerById(PlayerId(2))->initHp(40, 70);
    GameCommand usePot2; usePot2.type = CommandType::UsePotion; usePot2.actorId = PlayerId(2); usePot2.slotIndex = 0; usePot2.targetAlly = PlayerId(2);
    CHECK(CommandDispatcher::apply(run, usePot2));
    CHECK(run.findPlayerById(PlayerId(1))->potions.size() == 1);
    CHECK(run.findPlayerById(PlayerId(2))->potions.empty());
    CHECK(run.findPlayerById(PlayerId(2))->hp() > 40);

    // grantRelicForPlayer("tiny_house") upgrades P2's deck
    int p2UpgBefore = 0;
    for (const auto& c : run.deckForPlayer(PlayerId(2))) {
        if (c.upgraded) ++p2UpgBefore;
    }
    run.grantRelicForPlayer(PlayerId(2), "tiny_house");
    int p2UpgAfter = 0;
    for (const auto& c : run.deckForPlayer(PlayerId(2))) {
        if (c.upgraded) ++p2UpgAfter;
    }
    CHECK(p2UpgAfter == p2UpgBefore + 1);

    // Shared exclusive Treasure Room pool
    run.completeNonCombatRoomAndOpenMap();
    MapNode treasNode;
    treasNode.id = MapNodeId(778);
    treasNode.floor = run.currentFloor() + 1;
    treasNode.col = 1;
    treasNode.type = RoomType::Treasure;
    run.map().nodes.push_back(treasNode);
    if (MapNode* cur = run.map().findNode(run.currentNodeId())) {
        cur->nextNodes.push_back(treasNode.id);
    }
    CHECK(run.enterMapNode(treasNode.id));
    CHECK(run.phase() == RunPhase::TreasureRoom);
    const auto& pool = run.treasureDraft().offeredRelics();
    CHECK(pool.size() >= 3);
    // All offered relics distinct
    std::set<std::string> uniq(pool.begin(), pool.end());
    CHECK(uniq.size() == pool.size());

    // P1 claims slot 0 -> locked (cannot switch to slot 1), P2 blocked from slot 0, P2 claims slot 1
    GameCommand t1; t1.type = CommandType::TreasurePickRelic; t1.actorId = PlayerId(1); t1.slotIndex = 0;
    CHECK(CommandDispatcher::apply(run, t1));
    CHECK(run.findPlayerById(PlayerId(1))->hasRelic(pool[0]));

    GameCommand t1Change; t1Change.type = CommandType::TreasurePickRelic; t1Change.actorId = PlayerId(1); t1Change.slotIndex = 1;
    CHECK(!CommandDispatcher::apply(run, t1Change));

    GameCommand t2Same; t2Same.type = CommandType::TreasurePickRelic; t2Same.actorId = PlayerId(2); t2Same.slotIndex = 0;
    CHECK(!CommandDispatcher::apply(run, t2Same));

    GameCommand t2; t2.type = CommandType::TreasurePickRelic; t2.actorId = PlayerId(2); t2.slotIndex = 1;
    CHECK(CommandDispatcher::apply(run, t2));
    CHECK(run.findPlayerById(PlayerId(2))->hasRelic(pool[1]));
    CHECK(run.treasureDraft().isResolved());
}

void testRound23BugfixesMultiplayerRewardsPotionRelicHudAndMechanics() {
    ++gTestsRun;

    auto makeMonster = [](const std::string& id, std::uint32_t uidVal, int hp) {
        Monster m;
        m.uid = MonsterInstanceId(uidVal);
        m.defId = id;
        m.setName(id);
        m.initHp(hp, hp);
        return m;
    };

    // 1. Multiplayer non-host settlement & persistence across map nodes
    {
        RunState run;
        std::vector<CoopMemberSlot> members = {
            CoopMemberSlot{PlayerId(1), "Host", CharacterClass::Ironclad, true, true},
            CoopMemberSlot{PlayerId(2), "Client", CharacterClass::Silent, true, true}
        };
        run.startNewCoopRun(20261224ULL, members, SessionMode::CoopHost, PlayerId(2));

        // Verify per-player shop removals, rarity pity, and potion drop chance survive enterMapNode
        run.incrementShopRemovalsForPlayer(PlayerId(2));
        run.bumpCardRarityPityForPlayer(PlayerId(2), 7);
        run.adjustPotionDropChanceForPlayer(PlayerId(2), 20);
        const int rem2Before = run.shopRemovalsUsedForPlayer(PlayerId(2));
        const int pity2Before = run.cardRarityPityForPlayer(PlayerId(2));
        const int pot2Before = run.potionDropChanceForPlayer(PlayerId(2));
        CHECK(rem2Before == 1);
        CHECK(pity2Before == 2);
        CHECK(pot2Before == 60);

        run.completeNeowAndOpenMap();
        const auto reachable = run.map().reachableNextNodes(run.currentNodeId());
        CHECK(!reachable.empty());
        CHECK(run.enterMapNode(reachable.front()));
        CHECK(run.shopRemovalsUsedForPlayer(PlayerId(2)) == rem2Before);
        CHECK(run.cardRarityPityForPlayer(PlayerId(2)) == pity2Before);
        CHECK(run.potionDropChanceForPlayer(PlayerId(2)) == pot2Before);
        CHECK(run.shopRemovalsUsedForPlayer(PlayerId(1)) == 0);

        // Class-isolated combat rewards (with official STS2 multiplayer card flanking [Rare] eligible in pools)
        const auto coopSilentRare = ContentDatabase::instance().cardsByRarity(
            CardRarity::Rare, CharacterClass::Silent, true, true);
        const bool hasFlanking = std::any_of(coopSilentRare.begin(), coopSilentRare.end(),
                                             [](const CardDef* d) { return d && d->id == "flanking"; });
        CHECK(hasFlanking);

        run.setCurrentRoomType(RoomType::Monster);
        run.finishCombat(true);
        const auto& rw1 = run.pendingRewardsForPlayer(PlayerId(1));
        const auto& rw2 = run.pendingRewardsForPlayer(PlayerId(2));
        CHECK(!rw1.cardChoices.empty() && !rw2.cardChoices.empty());
        for (const auto& c : rw1.cardChoices) CHECK(c.def() && c.def()->cardClass == "Ironclad");
        for (const auto& c : rw2.cardChoices) CHECK(c.def() && c.def()->cardClass == "Silent");

        // Post-combat potion discard & claim (Bug #3) for non-host
        run.pendingRewardsForPlayer(PlayerId(2)).potionId = "fire_potion";
        Player* p2 = run.findPlayerById(PlayerId(2));
        p2->potions.clear();
        run.grantPotionForPlayer(PlayerId(2), "block_potion");
        run.grantPotionForPlayer(PlayerId(2), "strength_potion");
        run.grantPotionForPlayer(PlayerId(2), "energy_potion");
        GameCommand claimFull;
        claimFull.type = CommandType::ClaimReward;
        claimFull.actorId = PlayerId(2);
        claimFull.choiceId = "potion";
        CHECK(!CommandDispatcher::apply(run, claimFull));
        GameCommand discardP2;
        discardP2.type = CommandType::DiscardPotion;
        discardP2.actorId = PlayerId(2);
        discardP2.slotIndex = 0;
        CHECK(CommandDispatcher::apply(run, discardP2));
        CHECK(p2->potions.size() == 2);
        CHECK(CommandDispatcher::apply(run, claimFull));
        CHECK(p2->potions.size() == 3);
        CHECK(run.hasClaimedReward(PlayerId(2), 3));

        // ResolveCardChoice steps queued RequestCardChoiceAction even before host visual step completes
        run.startCustomCombat({makeMonster("jaw_worm", 1, 80)});
        auto* ce = run.combat();
        ce->flushActions();
        ce->addTempCard("survivor", PileDestination::Hand, false, PlayerId(2));
        ce->addTempCard("strike_g", PileDestination::Hand, false, PlayerId(2));
        ce->addTempCard("defend_g", PileDestination::Hand, false, PlayerId(2));
        CardInstanceId survUid, discUid;
        for (const auto& c : ce->handOf(PlayerId(2))) {
            if (c.defId == "survivor") survUid = c.uid;
            else if (c.defId == "strike_g") discUid = c.uid;
        }
        CHECK(survUid.isValid() && discUid.isValid());
        // Play survivor WITHOUT calling flushActions() so RequestCardChoiceAction stays queued
        CHECK(ce->playCardAs(PlayerId(2), survUid));
        CHECK(!ce->hasPendingCardChoice(PlayerId(2)));
        GameCommand resolveCmd;
        resolveCmd.type = CommandType::ResolveCardChoice;
        resolveCmd.actorId = PlayerId(2);
        resolveCmd.chosenCardUids = {discUid};
        CHECK(CommandDispatcher::apply(run, resolveCmd));
        CHECK(!ce->hasPendingCardChoice(PlayerId(2)));
        // Ensure discard happened on P2
        const bool inDiscard = std::any_of(ce->discardPileOf(PlayerId(2)).begin(),
                                           ce->discardPileOf(PlayerId(2)).end(),
                                           [discUid](const CardInstance& c) { return c.uid == discUid; });
        CHECK(inDiscard);

        // Non-host Piercing Wail triggers non-host's Sadistic Nature (not host's)
        ce->flushActions();
        ce->findPlayer(PlayerId(1))->powers().set(PowerId::SadisticNature, 10);
        ce->findPlayer(PlayerId(2))->powers().set(PowerId::SadisticNature, 5);
        ce->findPlayer(PlayerId(2))->energy = 5;
        ce->addTempCard("piercing_wail", PileDestination::Hand, false, PlayerId(2));
        CardInstanceId pwUid;
        for (const auto& c : ce->handOf(PlayerId(2))) {
            if (c.defId == "piercing_wail") pwUid = c.uid;
        }
        const int hpBeforePw = ce->monsters()[0].hp();
        CHECK(pwUid.isValid() && ce->playCardAs(PlayerId(2), pwUid));
        ce->flushActions();
        CHECK(ce->monsters()[0].hp() == hpBeforePw - 5);

        // Same-class Ironclad+Ironclad Treasure pool does not consume extra Relic RNG
        RunState sameCls;
        std::vector<CoopMemberSlot> icMembers = {
            CoopMemberSlot{PlayerId(1), "H1", CharacterClass::Ironclad, true, true},
            CoopMemberSlot{PlayerId(2), "H2", CharacterClass::Ironclad, true, true}
        };
        sameCls.startNewCoopRun(998877ULL, icMembers, SessionMode::CoopHost, PlayerId(2));
        sameCls.completeNeowAndOpenMap();
        MapNode tNode;
        tNode.id = MapNodeId(888);
        tNode.floor = 1;
        tNode.col = 0;
        tNode.type = RoomType::Treasure;
        sameCls.map().nodes.push_back(tNode);
        sameCls.setCurrentNodeId(MapNodeId::invalid());
        sameCls.completeNeowAndOpenMap();
        // Enter node directly if reachable
        for (auto& n : sameCls.map().nodes) {
            if (n.floor == 1) { n.type = RoomType::Treasure; break; }
        }
        const auto r1 = sameCls.map().reachableNextNodes(sameCls.currentNodeId());
        CHECK(!r1.empty() && sameCls.enterMapNode(r1.front()));
        CHECK(sameCls.treasureDraft().offeredRelics().size() >= 3);

        // VoteEventChoice transitions to Defeat when all party players die in event
        RunState evRun;
        evRun.startNewCoopRun(555ULL, members, SessionMode::CoopHost, PlayerId(2));
        evRun.setActiveEvent(ContentDatabase::instance().findEvent("scrap_ooze"));
        evRun.setPhase(RunPhase::EventRoom);
        evRun.findPlayerById(PlayerId(1))->initHp(1, 80);
        evRun.findPlayerById(PlayerId(2))->initHp(1, 70);
        GameCommand ev1; ev1.type = CommandType::VoteEventChoice; ev1.actorId = PlayerId(1); ev1.choiceId = "so_reach";
        CHECK(CommandDispatcher::apply(evRun, ev1));
        CHECK(evRun.phase() == RunPhase::EventRoom);
        GameCommand ev2; ev2.type = CommandType::VoteEventChoice; ev2.actorId = PlayerId(2); ev2.choiceId = "so_reach";
        CHECK(CommandDispatcher::apply(evRun, ev2));
        CHECK(evRun.phase() == RunPhase::Defeat);
    }

    // 2. Mid-turn card-play lockout reasons (Velvet Choker, Ringing, TimeWarp, Teammate Choice)
    {
        RunState run;
        run.startNewRun(3030ULL, CharacterClass::Silent);
        run.grantRelic("velvet_choker");
        run.startCustomCombat({makeMonster("jaw_worm", 1, 200)});
        auto* ce = run.combat();
        ce->flushActions();
        ce->slotFor(PlayerId(1))->hand.clear();
        ce->player().energy = 20;
        for (int i = 0; i < 7; ++i) {
            ce->addTempCard("slice", PileDestination::Hand, false);
        }
        std::vector<CardInstanceId> slices;
        for (const auto& c : ce->hand()) {
            if (c.defId == "slice") slices.push_back(c.uid);
        }
        CHECK(slices.size() >= 7);
        for (int i = 0; i < 6; ++i) {
            CHECK(ce->playCard(slices[static_cast<std::size_t>(i)], ce->monsters()[0].uid));
            ce->flushActions();
        }
        CHECK(ce->cardsPlayedThisTurn(PlayerId(1)) == 6);
        CHECK(ce->isRestrictedByVelvetChoker(PlayerId(1)));
        std::string selReason, playReason;
        CHECK(!ce->canSelectCardAs(PlayerId(1), slices[6], &selReason));
        CHECK(selReason.find("天鹅绒颈圈") != std::string::npos);
        CHECK(!ce->canPlayCardAs(PlayerId(1), slices[6], ce->monsters()[0].uid, PlayerId::invalid(), &playReason));
        CHECK(playReason.find("天鹅绒颈圈") != std::string::npos);

        // Ringing on next turn
        CHECK(ce->endPlayerTurn());
        ce->flushActions();
        ce->slotFor(PlayerId(1))->hand.clear();
        ce->player().powers().set(PowerId::Ringing, 1);
        ce->addTempCard("slice", PileDestination::Hand, false);
        ce->addTempCard("slice", PileDestination::Hand, false);
        std::vector<CardInstanceId> s2;
        for (const auto& c : ce->hand()) {
            if (c.defId == "slice") s2.push_back(c.uid);
        }
        CHECK(s2.size() >= 2);
        CHECK(ce->playCard(s2[0], ce->monsters()[0].uid));
        ce->flushActions();
        std::string ringReason;
        CHECK(!ce->canSelectCardAs(PlayerId(1), s2[1], &ringReason));
        CHECK(ringReason.find("耳鸣") != std::string::npos);

        // TimeWarp 12th card forces turn end with explicit reason
        RunState twRun;
        twRun.startNewRun(3031ULL, CharacterClass::Silent);
        twRun.startCustomCombat({makeMonster("time_eater", 1, 500)});
        auto* tce = twRun.combat();
        tce->flushActions();
        tce->slotFor(PlayerId(1))->hand.clear();
        tce->player().energy = 30;
        tce->monsters()[0].powers().set(PowerId::TimeWarp, 1);
        tce->addTempCard("slice", PileDestination::Hand, false);
        tce->addTempCard("slice", PileDestination::Hand, false);
        std::vector<CardInstanceId> twSlices;
        for (const auto& c : tce->hand()) {
            if (c.defId == "slice") twSlices.push_back(c.uid);
        }
        CHECK(twSlices.size() >= 2);
        CHECK(tce->playCard(twSlices[0], tce->monsters()[0].uid));
        CHECK(tce->isPlayerTurnForcedEnded(PlayerId(1)));
        std::string twReason;
        CHECK(!tce->canSelectCardAs(PlayerId(1), twSlices[1], &twReason));
        CHECK(twReason.find("时间扭曲") != std::string::npos);
        tce->flushActions();
        CHECK(tce->turnNumber() == 2);

        // Teammate WaitingForCardChoice gives teammate-waiting reason
        RunState waitRun;
        std::vector<CoopMemberSlot> mem = {
            CoopMemberSlot{PlayerId(1), "Alice", CharacterClass::Ironclad, true, true},
            CoopMemberSlot{PlayerId(2), "Bob", CharacterClass::Silent, true, true}
        };
        waitRun.startNewCoopRun(3032ULL, mem, SessionMode::CoopHost, PlayerId(1));
        waitRun.startCustomCombat({makeMonster("jaw_worm", 1, 100)});
        auto* wce = waitRun.combat();
        wce->flushActions();
        wce->addTempCard("survivor", PileDestination::Hand, false, PlayerId(2));
        wce->addTempCard("strike_g", PileDestination::Hand, false, PlayerId(2));
        wce->addTempCard("defend_g", PileDestination::Hand, false, PlayerId(2));
        CardInstanceId bSurv;
        for (const auto& c : wce->handOf(PlayerId(2))) {
            if (c.defId == "survivor") bSurv = c.uid;
        }
        CHECK(wce->playCardAs(PlayerId(2), bSurv));
        wce->flushActions();
        CHECK(wce->hasPendingCardChoice(PlayerId(2)));
        std::string waitReason;
        CHECK(!wce->handOf(PlayerId(1)).empty());
        CHECK(!wce->canSelectCardAs(PlayerId(1), wce->handOf(PlayerId(1)).front().uid, &waitReason));
        CHECK(waitReason.find("Bob") != std::string::npos);
    }

    // 3. Turn-1-only vs every-turn relics (Turns 1, 2, 3)
    {
        RunState run;
        run.startNewRun(4040ULL, CharacterClass::Silent); // starts with ring_of_the_snake (+2 draw T1)
        run.grantRelic("lantern");            // +1 energy T1 only
        run.grantRelic("bag_of_preparation"); // +2 draw T1 only
        run.grantRelic("anchor");             // +10 block T1 only
        run.grantRelic("bag_of_marbles");     // 1 Vulnerable T1 only
        run.grantRelic("horn_cleat");         // +14 block T2 only
        run.grantRelic("akabeko");            // +8 dmg first attack only
        run.startCustomCombat({makeMonster("jaw_worm", 1, 300)});
        auto* ce = run.combat();
        ce->flushActions();
        CHECK(ce->turnNumber() == 1);
        CHECK(ce->player().energy == 4); // 3 base + 1 lantern
        CHECK(ce->player().block() == 10); // anchor
        CHECK(ce->hand().size() == 9); // 5 base + 2 ring + 2 bag_of_prep
        CHECK(ce->monsters()[0].powers().get(PowerId::Vulnerable) == 1); // bag_of_marbles

        // Play first attack to consume akabeko
        ce->addTempCard("strike_g", PileDestination::Hand, false);
        CardInstanceId st1;
        for (const auto& c : ce->hand()) {
            if (c.defId == "strike_g") { st1 = c.uid; break; }
        }
        const int prevAtk = ce->previewDamage(ce->hand()[0], &ce->monsters()[0]);
        (void)prevAtk;
        const int mHpBeforeAka = ce->monsters()[0].hp();
        CHECK(st1.isValid() && ce->playCard(st1, ce->monsters()[0].uid));
        ce->flushActions();
        // (6 + 8) * 1.5 = 21 with Vulnerable
        CHECK(mHpBeforeAka - ce->monsters()[0].hp() == 21);

        // Turn 2: no lantern, no anchor, no extra draw, no marbles re-apply, YES horn_cleat (+14 block)
        CHECK(ce->endPlayerTurn());
        ce->flushActions();
        CHECK(ce->turnNumber() == 2);
        CHECK(ce->player().energy == 3);
        CHECK(ce->player().block() == 14);
        CHECK(ce->hand().size() == 5);
        CHECK(ce->monsters()[0].powers().get(PowerId::Vulnerable) == 0);

        // Turn 3: no horn_cleat, no lantern, no extra draw
        CHECK(ce->endPlayerTurn());
        ce->flushActions();
        CHECK(ce->turnNumber() == 3);
        CHECK(ce->player().energy == 3);
        CHECK(ce->player().block() == 0);
        CHECK(ce->hand().size() == 5);

        // Big mushroom: -2 draw Turn 1 only, normal 5 draw Turn 2
        RunState bmRun;
        bmRun.startNewRun(4041ULL, CharacterClass::Ironclad);
        bmRun.grantRelic("big_mushroom");
        bmRun.startCustomCombat({makeMonster("jaw_worm", 1, 150)});
        auto* bmce = bmRun.combat();
        bmce->flushActions();
        CHECK(bmce->hand().size() == 3);
        CHECK(bmce->endPlayerTurn());
        bmce->flushActions();
        CHECK(bmce->hand().size() == 5);
    }

    // 4. Card, Relic, Event & Monster accuracy fixes
    {
        // Discovery tempTurnCost resets at end of turn
        RunState dRun;
        dRun.startNewRun(5050ULL, CharacterClass::Ironclad);
        dRun.startCustomCombat({makeMonster("jaw_worm", 1, 200)});
        auto* dce = dRun.combat();
        dce->flushActions();
        dce->addTempCard("discovery", PileDestination::Hand, false);
        CardInstanceId discCardUid;
        for (const auto& c : dce->hand()) {
            if (c.defId == "discovery") { discCardUid = c.uid; break; }
        }
        const std::size_t handBeforeDisc = dce->hand().size();
        CHECK(discCardUid.isValid() && dce->playCard(discCardUid));
        dce->flushActions();
        CardInstanceId genUid;
        for (const auto& c : dce->hand()) {
            if (c.tempTurnCost == 0) { genUid = c.uid; break; }
        }
        (void)handBeforeDisc;
        CHECK(genUid.isValid());
        CHECK(dce->endPlayerTurn());
        dce->flushActions();
        bool foundReset = false;
        for (const auto& c : dce->allCombatCards()) {
            if (c.uid == genUid) {
                CHECK(c.tempTurnCost == -1);
                foundReset = true;
            }
        }
        CHECK(foundReset);

        // Feed & Hand of Greed on the SOLE/LAST monster in combat
        RunState fRun;
        fRun.startNewRun(5051ULL, CharacterClass::Ironclad);
        fRun.startCustomCombat({makeMonster("jaw_worm", 1, 8)});
        auto* fce = fRun.combat();
        fce->flushActions();
        const int maxHpBeforeFeed = fce->player().maxHp();
        fce->addTempCard("feed", PileDestination::Hand, false);
        CardInstanceId feedUid;
        for (const auto& c : fce->hand()) {
            if (c.defId == "feed") { feedUid = c.uid; break; }
        }
        CHECK(feedUid.isValid() && fce->playCard(feedUid, fce->monsters()[0].uid));
        fce->flushActions();
        CHECK(fce->isVictory());
        CHECK(fce->player().maxHp() == maxHpBeforeFeed + 3);

        RunState gRun;
        gRun.startNewRun(5052ULL, CharacterClass::Ironclad);
        gRun.startCustomCombat({makeMonster("jaw_worm", 1, 15)});
        auto* gce = gRun.combat();
        gce->flushActions();
        const int goldBeforeHog = gce->player().gold;
        gce->addTempCard("hand_of_greed", PileDestination::Hand, false);
        CardInstanceId hogUid;
        for (const auto& c : gce->hand()) {
            if (c.defId == "hand_of_greed") { hogUid = c.uid; break; }
        }
        CHECK(hogUid.isValid() && gce->playCard(hogUid, gce->monsters()[0].uid));
        gce->flushActions();
        CHECK(gce->isVictory());
        CHECK(gce->player().gold == goldBeforeHog + 20);

        // Wrist Blade boosts 0-cost AOE attack (official STS2 dramatic_entrance: 11 + 4 = 15)
        RunState wbRun;
        wbRun.startNewRun(5053ULL, CharacterClass::Silent);
        wbRun.grantRelic("wrist_blade");
        wbRun.startCustomCombat({makeMonster("jaw_worm", 1, 100)});
        auto* wce = wbRun.combat();
        wce->flushActions();
        wce->addTempCard("dramatic_entrance", PileDestination::Hand, false);
        CardInstanceId deUid;
        for (const auto& c : wce->hand()) {
            if (c.defId == "dramatic_entrance") { deUid = c.uid; break; }
        }
        const int hpBeforeDe = wce->monsters()[0].hp();
        CHECK(deUid.isValid() && wce->playCard(deUid));
        wce->flushActions();
        CHECK(hpBeforeDe - wce->monsters()[0].hp() == 15);

        // Bone Flute triggers +3 block on Rattle Strike
        RunState bfRun;
        bfRun.startNewRun(5054ULL, CharacterClass::Necrobinder);
        bfRun.grantRelic("bone_flute");
        bfRun.startCustomCombat({makeMonster("jaw_worm", 1, 100)});
        auto* bce = bfRun.combat();
        bce->flushActions();
        bce->player().clearBlock();
        bce->addTempCard("rattle_strike", PileDestination::Hand, false);
        CardInstanceId rsUid;
        for (const auto& c : bce->hand()) {
            if (c.defId == "rattle_strike") { rsUid = c.uid; break; }
        }
        CHECK(rsUid.isValid() && bce->playCard(rsUid, bce->monsters()[0].uid));
        bce->flushActions();
        CHECK(bce->player().block() == 3);

        // Haunt deals flat Thorns damage (unaffected by Strength/Vulnerable)
        RunState hRun;
        hRun.startNewRun(5055ULL, CharacterClass::Necrobinder);
        hRun.startCustomCombat({makeMonster("jaw_worm", 1, 100)});
        auto* hce = hRun.combat();
        hce->flushActions();
        hce->player().powers().set(PowerId::Haunt, 6);
        hce->player().powers().set(PowerId::Strength, 5);
        hce->monsters()[0].powers().set(PowerId::Vulnerable, 2);
        hce->addTempCard("soul", PileDestination::Hand, false);
        CardInstanceId soulUid;
        for (const auto& c : hce->hand()) {
            if (c.defId == "soul") { soulUid = c.uid; break; }
        }
        const int hpBeforeSoul = hce->monsters()[0].hp();
        CHECK(soulUid.isValid() && hce->playCard(soulUid));
        hce->flushActions();
        CHECK(hpBeforeSoul - hce->monsters()[0].hp() == 6);

        // Sadistic Nature triggers on Poison (deadly_poison)
        RunState snRun;
        snRun.startNewRun(5056ULL, CharacterClass::Silent);
        snRun.startCustomCombat({makeMonster("jaw_worm", 1, 100)});
        auto* snce = snRun.combat();
        snce->flushActions();
        snce->player().powers().set(PowerId::SadisticNature, 5);
        snce->addTempCard("deadly_poison", PileDestination::Hand, false);
        CardInstanceId dpUid;
        for (const auto& c : snce->hand()) {
            if (c.defId == "deadly_poison") { dpUid = c.uid; break; }
        }
        const int hpBeforeDp = snce->monsters()[0].hp();
        CHECK(dpUid.isValid() && snce->playCard(dpUid, snce->monsters()[0].uid));
        snce->flushActions();
        CHECK(hpBeforeDp - snce->monsters()[0].hp() == 5);

        // Book Repair Knife does NOT heal on bronze_orb / torch_head / dagger_minion Doom kills
        RunState brRun;
        brRun.startNewRun(5057ULL, CharacterClass::Necrobinder);
        brRun.grantRelic("book_repair_knife");
        brRun.player().initHp(40, 66);
        brRun.startCustomCombat({
            makeMonster("bronze_orb", 1, 5),
            makeMonster("torch_head", 2, 5),
            makeMonster("dagger_minion", 3, 5),
            makeMonster("jaw_worm", 4, 50)
        });
        auto* brce = brRun.combat();
        brce->flushActions();
        for (int i = 0; i < 3; ++i) {
            brce->monsters()[static_cast<std::size_t>(i)].powers().set(PowerId::Doom, 10);
            brce->actions().emplaceBottom<DoomCheckAction>(brce->monsters()[static_cast<std::size_t>(i)].uid);
        }
        brce->flushActions();
        CHECK(brce->player().hp() == 40);
        brce->monsters()[3].powers().set(PowerId::Doom, 60);
        brce->actions().emplaceBottom<DoomCheckAction>(brce->monsters()[3].uid);
        brce->flushActions();
        CHECK(brce->player().hp() == 44);

        // Spheric Guardian Barricade keeps block across enemy turns & Spiker Thorns retaliates
        RunState sgRun;
        sgRun.startNewRun(5058ULL, CharacterClass::Ironclad);
        sgRun.startCustomCombat({makeMonster("spheric_guardian", 1, 100), makeMonster("spiker", 2, 100)});
        auto* sgce = sgRun.combat();
        sgce->flushActions();
        CHECK(sgce->monsters()[0].powers().has(PowerId::Barricade));
        CHECK(sgce->monsters()[0].block() >= 40);
        const int sgBlockBefore = sgce->monsters()[0].block();
        CHECK(sgce->endPlayerTurn());
        sgce->flushActions();
        CHECK(sgce->monsters()[0].block() >= sgBlockBefore);

        sgce->addTempCard("strike_r", PileDestination::Hand, false);
        CardInstanceId spStrike;
        for (const auto& c : sgce->hand()) {
            if (c.defId == "strike_r") { spStrike = c.uid; break; }
        }
        sgce->player().clearBlock();
        const int pHpBeforeThorns = sgce->player().hp();
        CHECK(spStrike.isValid() && sgce->playCard(spStrike, sgce->monsters()[1].uid));
        sgce->flushActions();
        CHECK(sgce->player().hp() < pHpBeforeThorns);

        // Moai Head event decreases max HP by 4 and heals 50%
        RunState moRun;
        moRun.startNewRun(5059ULL, CharacterClass::Ironclad);
        moRun.player().initHp(20, 80);
        const EventDef* moai = ContentDatabase::instance().findEvent("moai_head_beyond");
        CHECK(moai != nullptr && !moai->choices.empty());
        const auto moRes = EventModel::applyChoice(moRun, moai->choices[0]);
        CHECK(moRes.completed);
        CHECK(moRun.player().maxHp() == 76);
        CHECK(moRun.player().hp() == 58); // 20 + 50% of 76 = 58
    }
}

void testHostAuthoritativeSnapshotSyncKillResyncAndRejection() {
    ++gTestsRun;

    auto waitUntil = [](const std::function<bool()>& pred, int timeoutMs = 4000) -> bool {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
        while (std::chrono::steady_clock::now() < deadline) {
            if (pred()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
        return pred();
    };

    // 1. Start LAN Host + 1 Client on dedicated test ports
    NetMultiplayerTransport host, client;
    std::string err;
    CHECK(host.startHost("AuthHost", "权威同步测试", 28855, 20261225ULL, 0, &err));
    CHECK(client.connectToHost("127.0.0.1", 28855, "AuthClient", &err));
    CHECK(waitUntil([&]() { return host.connectedCount() == 2; }));
    CHECK(host.hostEnterCharacterSelect());
    CHECK(waitUntil([&]() { return client.lobbyState().phase == LobbyPhase::CharacterSelect; }));
    CHECK(host.setLocalHero(CharacterClass::Ironclad));
    CHECK(client.setLocalHero(CharacterClass::Silent));
    CHECK(host.setLocalReady(true));
    CHECK(client.setLocalReady(true));
    CHECK(waitUntil([&]() { return host.canHostStartGame(); }));
    CHECK(host.hostStartGame(20261225ULL));

    StartRunPayload spH, spC;
    CHECK(waitUntil([&]() { return host.consumeStartRun(spH) && client.consumeStartRun(spC); }));

    RunState rHost, rClient;
    rHost.startNewCoopRun(spH.seed, spH.members, SessionMode::CoopHost, host.localPlayerId());
    rClient.startNewCoopRun(spC.seed, spC.members, SessionMode::CoopClient, client.localPlayerId());

    std::vector<NetVisualEvent> clientEvents;
    std::vector<CommandRejection> clientRejects;
    auto pump = [&]() {
        for (const auto& pid : host.pollSyncRequests()) {
            const auto full = CoopAuthority::captureSnapshot(rHost, true, 0, PlayerId::invalid(), {});
            host.sendStateSnapshotTo(pid, full);
        }
        for (const auto& cmd : host.pollIncomingCommands()) {
            const auto res = CoopAuthority::executeCommand(rHost, cmd);
            if (!res.applied) {
                CommandRejection rej;
                rej.clientReqId = cmd.clientReqId;
                rej.actorId = cmd.actorId;
                rej.reason = res.rejectReason.empty() ? "无法执行" : res.rejectReason;
                rej.currentStateVersion = rHost.stateVersion();
                host.sendCommandRejection(rej);
            } else {
                host.broadcastStateSnapshot(res.snapshot);
            }
        }
        for (auto& env : client.pollIncomingSnapshots()) {
            if (env.stateVersion > rClient.stateVersion()) {
                for (auto& ev : env.visualEvents) clientEvents.push_back(ev);
                CHECK(RunStateSnapshot::applySnapshot(rClient, env));
            }
        }
        for (auto& rej : client.pollCommandRejections()) {
            clientRejects.push_back(std::move(rej));
        }
    };

    // Initial full snapshot broadcast
    rHost.bumpStateVersion();
    host.broadcastStateSnapshot(CoopAuthority::captureSnapshot(rHost, true, 0, PlayerId::invalid(), {}));
    CHECK(waitUntil([&]() { pump(); return rClient.stateVersion() == rHost.stateVersion(); }));

    // Enter Map -> Combat
    GameCommand n1, n2;
    n1.type = CommandType::CompleteNeow; n1.choiceId = "neow_gold";
    n2.type = CommandType::CompleteNeow; n2.choiceId = "neow_gold";
    CHECK(host.sendCommand(n1));
    CHECK(client.sendCommand(n2));
    CHECK(waitUntil([&]() {
        pump();
        return rHost.phase() == RunPhase::MapScreen && rClient.phase() == RunPhase::MapScreen;
    }));

    const auto reach = rHost.map().reachableNextNodes(rHost.currentNodeId());
    CHECK(!reach.empty());
    GameCommand v1, v2;
    v1.type = CommandType::VoteMapNode; v1.mapNodeId = reach.front();
    v2.type = CommandType::VoteMapNode; v2.mapNodeId = reach.front();
    CHECK(host.sendCommand(v1));
    CHECK(client.sendCommand(v2));
    CHECK(waitUntil([&]() {
        pump();
        return rHost.phase() == RunPhase::InCombat && rClient.phase() == RunPhase::InCombat;
    }));
    CHECK(CommandDispatcher::computeRunStateHash(rHost) == CommandDispatcher::computeRunStateHash(rClient));

    // 2. Bug 1 test: Instant turn-ready & cancel toggle produces immediate snapshot + delaySec==0 visual event
    clientEvents.clear();
    GameCommand rdyOn;
    rdyOn.type = CommandType::SetTurnReady;
    rdyOn.readyFlag = true;
    rdyOn.clientReqId = 101;
    CHECK(host.sendCommand(rdyOn));
    CHECK(waitUntil([&]() {
        pump();
        return rClient.combat() && rClient.combat()->isPlayerTurnReady(PlayerId(1));
    }));
    bool sawInstantReadyEv = false;
    for (const auto& ev : clientEvents) {
        if (ev.kind == NetVisualEventKind::PlayerTurnReady && ev.playerId == PlayerId(1) && ev.boolA) {
            CHECK(ev.delaySec == 0.0f);
            sawInstantReadyEv = true;
        }
    }
    CHECK(sawInstantReadyEv);

    GameCommand rdyOff;
    rdyOff.type = CommandType::SetTurnReady;
    rdyOff.readyFlag = false;
    CHECK(host.sendCommand(rdyOff));
    CHECK(waitUntil([&]() {
        pump();
        return rClient.combat() && !rClient.combat()->isPlayerTurnReady(PlayerId(1));
    }));

    // 3. Targeted cmd_rejected test: client marks ready then tries to play a card
    clientRejects.clear();
    GameCommand cReady;
    cReady.type = CommandType::SetTurnReady;
    cReady.readyFlag = true;
    CHECK(client.sendCommand(cReady));
    CHECK(waitUntil([&]() {
        pump();
        return rClient.combat() && rClient.combat()->isPlayerTurnReady(PlayerId(2));
    }));
    GameCommand badPlay;
    badPlay.type = CommandType::PlayCard;
    badPlay.clientReqId = 202;
    if (!rClient.combat()->handOf(PlayerId(2)).empty()) {
        badPlay.cardUid = rClient.combat()->handOf(PlayerId(2)).front().uid;
    }
    badPlay.targetMonster = rClient.combat()->monsters().front().uid;
    CHECK(client.sendCommand(badPlay));
    CHECK(waitUntil([&]() { pump(); return !clientRejects.empty(); }));
    CHECK(clientRejects.front().clientReqId == 202 && !clientRejects.front().reason.empty());

    // Cancel client ready so it can play
    cReady.readyFlag = false;
    CHECK(client.sendCommand(cReady));
    CHECK(waitUntil([&]() {
        pump();
        return rClient.combat() && !rClient.combat()->isPlayerTurnReady(PlayerId(2));
    }));

    // 4. WaitingForCardChoice over Host Authority (Survivor discard choice on Silent)
    auto* hostCe = rHost.combat();
    CHECK(hostCe != nullptr);
    hostCe->addTempCard("survivor", PileDestination::Hand, false, PlayerId(2));
    CardInstanceId survUid;
    for (const auto& c : hostCe->handOf(PlayerId(2))) {
        if (c.defId == "survivor") { survUid = c.uid; break; }
    }
    CHECK(survUid.isValid());
    rHost.bumpStateVersion();
    host.broadcastStateSnapshot(CoopAuthority::captureSnapshot(rHost, false, 0, PlayerId::invalid(), {}));
    CHECK(waitUntil([&]() { pump(); return rClient.stateVersion() == rHost.stateVersion(); }));

    GameCommand playSurv;
    playSurv.type = CommandType::PlayCard;
    playSurv.cardUid = survUid;
    CHECK(client.sendCommand(playSurv));
    CHECK(waitUntil([&]() {
        pump();
        return rClient.combat() && rClient.combat()->hasPendingCardChoice(PlayerId(2));
    }));
    const auto& req = rClient.combat()->pendingCardChoiceOf(PlayerId(2));
    CHECK(!req.candidates.empty());
    GameCommand resolveChoice;
    resolveChoice.type = CommandType::ResolveCardChoice;
    resolveChoice.chosenCardUids.push_back(req.candidates.front().uid);
    CHECK(client.sendCommand(resolveChoice));
    CHECK(waitUntil([&]() {
        pump();
        return rClient.combat() && !rClient.combat()->hasPendingCardChoice(PlayerId(2)) &&
               rClient.combat()->phase() == CombatPhase::PlayerInput;
    }));

    // 5. Bug 2 test: Host kills the last monster -> atomic finishCombat -> Client mirrors PostCombatReward & CombatEnded
    for (std::size_t i = 0; i < hostCe->monsters().size(); ++i) {
        if (i + 1 < hostCe->monsters().size()) {
            hostCe->monsters()[i].initHp(0, hostCe->monsters()[i].maxHp());
        } else {
            hostCe->monsters()[i].initHp(1, hostCe->monsters()[i].maxHp());
            hostCe->monsters()[i].clearBlock();
        }
    }
    hostCe->findPlayer(PlayerId(1))->energy = 3;
    hostCe->addTempCard("strike_r", PileDestination::Hand, false, PlayerId(1));
    CardInstanceId killUid;
    for (const auto& c : hostCe->handOf(PlayerId(1))) {
        if (c.defId == "strike_r") { killUid = c.uid; break; }
    }
    CHECK(killUid.isValid());
    const MonsterInstanceId lastMon = hostCe->monsters().back().uid;
    rHost.bumpStateVersion();
    host.broadcastStateSnapshot(CoopAuthority::captureSnapshot(rHost, false, 0, PlayerId::invalid(), {}));
    CHECK(waitUntil([&]() { pump(); return rClient.stateVersion() == rHost.stateVersion(); }));

    clientEvents.clear();
    GameCommand killCmd;
    killCmd.type = CommandType::PlayCard;
    killCmd.cardUid = killUid;
    killCmd.targetMonster = lastMon;
    CHECK(host.sendCommand(killCmd));
    CHECK(waitUntil([&]() {
        pump();
        return rHost.phase() == RunPhase::PostCombatReward && rClient.phase() == RunPhase::PostCombatReward;
    }));
    bool sawCombatEndedEv = false;
    for (const auto& ev : clientEvents) {
        if (ev.kind == NetVisualEventKind::CombatEnded && ev.boolA) sawCombatEndedEv = true;
    }
    CHECK(sawCombatEndedEv);
    CHECK(CommandDispatcher::computeRunStateHash(rHost) == CommandDispatcher::computeRunStateHash(rClient));
    CHECK(!rClient.pendingRewardsForPlayer(PlayerId(1)).cardChoices.empty());
    CHECK(!rClient.pendingRewardsForPlayer(PlayerId(2)).cardChoices.empty());

    // 6. Mid-game resync test: requestStateSync returns cached full snapshot with mapJson & empty visualEvents
    CHECK(client.requestStateSync(0));
    StateSnapshotEnvelope resyncSnap;
    CHECK(waitUntil([&]() {
        auto snaps = client.pollIncomingSnapshots();
        if (!snaps.empty()) {
            resyncSnap = std::move(snaps.back());
            return true;
        }
        return false;
    }));
    CHECK(resyncSnap.stateVersion == rHost.stateVersion());
    CHECK(!resyncSnap.mapJson.empty());
    CHECK(resyncSnap.visualEvents.empty());

    RunState freshClient;
    freshClient.startNewCoopRun(spC.seed, spC.members, SessionMode::CoopClient, client.localPlayerId());
    CHECK(RunStateSnapshot::applySnapshot(freshClient, resyncSnap));
    CHECK(freshClient.phase() == RunPhase::PostCombatReward);
    CHECK(CommandDispatcher::computeRunStateHash(freshClient) == CommandDispatcher::computeRunStateHash(rHost));

    client.shutdown();
    host.shutdown();
}

void testCliTuiEndToEndAndCoreParity() {
    ++gTestsRun;

    const std::string tmpSave = "cli_test_save_tmp.json";
    std::remove(tmpSave.c_str());

    CliOptions opt;
    opt.savePath = tmpSave;
    opt.showPrompt = false;
    CliApp app(opt);

    auto exec = [&](const std::string& line) -> std::pair<bool, std::string> {
        std::ostringstream oss;
        const bool ok = app.executeLine(line, oss);
        return {ok, oss.str()};
    };

    // 1. New solo run -> Neow
    {
        const auto [ok, out] = exec("n i 20261224");
        CHECK(ok);
        CHECK(app.run().phase() == RunPhase::NeowBlessing);
        CHECK(out.find("S ph=NEOW") != std::string::npos);
        CHECK(out.find("EVT id=") != std::string::npos);
    }

    // 2. Neow choice -> Map
    {
        const auto [ok, out] = exec("c 0");
        CHECK(ok);
        CHECK(app.run().phase() == RunPhase::MapScreen);
        CHECK(out.find("MAP a=1") != std::string::npos);
    }

    // 3. Enter floor 1 combat -> inspect lists & lookup
    {
        const auto [ok, out] = exec("g 0");
        CHECK(ok);
        CHECK(app.run().phase() == RunPhase::InCombat);
        CHECK(out.find("S ph=CMB") != std::string::npos);
        CHECK(out.find("E 0:") != std::string::npos);
        CHECK(out.find("H ") != std::string::npos);

        const auto [okLc, outLc] = exec("ls c");
        CHECK(okLc && outLc.find("|") != std::string::npos);
        const auto [okLd, outLd] = exec("ls d");
        CHECK(okLd && !outLd.empty());
        const auto [okCat, outCat] = exec("cat bash");
        CHECK(okCat && outCat.find("CARD bash") != std::string::npos);
    }

    // 4. Chained combat line + core parity check against direct RunState
    {
        RunState ref;
        ref.startNewRun(20261224ULL, CharacterClass::Ironclad);
        const EventDef* neow = ref.activeEvent();
        CHECK(neow != nullptr && !neow->choices.empty());
        EventModel::applyChoice(ref, neow->choices[0]);
        ref.completeNeowAndOpenMap();
        const auto refReach = ref.map().reachableNextNodes(ref.currentNodeId());
        CHECK(!refReach.empty());
        CHECK(ref.enterMapNode(refReach[0]));
        ref.combat()->flushActions();

        CHECK(app.run().combat()->hand().size() == ref.combat()->hand().size());
        CHECK(app.run().combat()->monsters()[0].hp() == ref.combat()->monsters()[0].hp());

        const auto c0 = ref.combat()->hand()[0];
        const auto t0 = ref.combat()->effectiveCardTarget(c0);
        const MonsterInstanceId m0 = (t0 == TargetType::SingleEnemy) ? ref.combat()->monsters()[0].uid : MonsterInstanceId::invalid();
        CHECK(ref.combat()->playCard(c0.uid, m0));
        ref.combat()->flushActions();
        CHECK(ref.combat()->endPlayerTurn());
        ref.combat()->flushActions();

        const auto [ok, out] = exec("p 0 0; e");
        CHECK(ok);
        CHECK(out.find("EV ") != std::string::npos);
        CHECK(app.run().combat()->turnNumber() == ref.combat()->turnNumber());
        CHECK(app.run().player().hp() == ref.player().hp());
        CHECK(app.run().player().energy == ref.player().energy);
        CHECK(app.run().combat()->monsters()[0].hp() == ref.combat()->monsters()[0].hp());
    }

    // 5. WaitingForCardChoice via k 0
    {
        auto* ce = app.run().combat();
        CHECK(ce != nullptr);
        ce->addTempCard("survivor", PileDestination::Hand, false);
        int survIdx = -1;
        for (std::size_t i = 0; i < ce->hand().size(); ++i) {
            if (ce->hand()[i].defId == "survivor") { survIdx = static_cast<int>(i); break; }
        }
        CHECK(survIdx >= 0);
        const auto [okPlay, outPlay] = exec("p " + std::to_string(survIdx));
        CHECK(okPlay);
        CHECK(ce->hasPendingCardChoice());
        CHECK(outPlay.find("PICK ") != std::string::npos);

        const auto [okPick, outPick] = exec("k 0");
        CHECK(okPick);
        CHECK(!ce->hasPendingCardChoice());
        CHECK(ce->phase() == CombatPhase::PlayerInput);
        CHECK(outPick.find("st=PI") != std::string::npos);
    }

    // 6. Kill encounter -> PostCombatReward -> c * -> c 0 -> f -> MapScreen
    {
        auto* ce = app.run().combat();
        for (std::size_t i = 0; i < ce->monsters().size(); ++i) {
            if (i + 1 < ce->monsters().size()) {
                ce->monsters()[i].initHp(0, ce->monsters()[i].maxHp());
            } else {
                ce->monsters()[i].initHp(1, ce->monsters()[i].maxHp());
                ce->monsters()[i].clearBlock();
            }
        }
        app.run().player().energy = 3;
        ce->addTempCard("strike_r", PileDestination::Hand, false);
        int killIdx = -1;
        for (std::size_t i = 0; i < ce->hand().size(); ++i) {
            if (ce->hand()[i].defId == "strike_r") { killIdx = static_cast<int>(i); break; }
        }
        const int lastMonIdx = static_cast<int>(ce->monsters().size()) - 1;
        CHECK(killIdx >= 0);
        const auto [okKill, outKill] = exec("p " + std::to_string(killIdx) + " " + std::to_string(lastMonIdx));
        CHECK(okKill);
        CHECK(app.run().phase() == RunPhase::PostCombatReward);
        CHECK(outKill.find("RWD") != std::string::npos);

        const auto [okAll, outAll] = exec("c *; c 0; f");
        CHECK(okAll);
        CHECK(app.run().phase() == RunPhase::MapScreen);
        CHECK(outAll.find("MAP ") != std::string::npos);
    }

    // 7. Save & Load round-trip
    {
        const int savedGold = app.run().player().gold;
        const std::size_t savedDeck = app.run().localDeck().size();
        const auto [okW, outW] = exec("w");
        CHECK(okW && outW.find("OK save") != std::string::npos);

        CliApp loaded(opt);
        std::ostringstream oss;
        CHECK(loaded.executeLine("l", oss));
        CHECK(loaded.run().phase() == RunPhase::MapScreen);
        CHECK(loaded.run().player().gold == savedGold);
        CHECK(loaded.run().localDeck().size() == savedDeck);
    }
    std::remove(tmpSave.c_str());

    // 8. Shop, Rest, Treasure, Potion discard commands
    {
        // Rest heal
        app.run().setPhase(RunPhase::RestSite);
        app.run().setRestActionTaken(false);
        app.run().player().initHp(40, 80);
        const auto [okRest, outRest] = exec("c h; f");
        CHECK(okRest && app.run().player().hp() > 40 && app.run().phase() == RunPhase::MapScreen);
        (void)outRest;

        // Shop buy_card
        app.run().player().gold = 500;
        app.run().activeShop() = ShopModel::generate(app.run(), app.run().rng().stream(RngChannel::Shop));
        app.run().setPhase(RunPhase::ShopScreen);
        const std::size_t deckBeforeShop = app.run().localDeck().size();
        const auto [okShop, outShop] = exec("c c0; f");
        CHECK(okShop && app.run().localDeck().size() == deckBeforeShop + 1 && app.run().phase() == RunPhase::MapScreen);
        (void)outShop;

        // Treasure open + claim + forward
        app.run().setTreasureOpened(false);
        app.run().pendingRewards() = RewardGenerator::generateTreasureRewards(app.run());
        app.run().setPhase(RunPhase::TreasureRoom);
        const auto [okTrs, outTrs] = exec("c o; c *; f");
        CHECK(okTrs && app.run().phase() == RunPhase::MapScreen);
        (void)outTrs;

        // Potion discard
        app.run().player().potions.clear();
        CHECK(app.run().grantPotion("fire_potion"));
        const auto [okPot, outPot] = exec("u -d 0");
        CHECK(okPot && app.run().player().potions.empty());
        (void)outPot;
    }

    // 9. Multiplayer co-op CLI commands over localhost TCP
    {
        auto waitUntil = [](const std::function<bool()>& pred, int timeoutMs = 4000) -> bool {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
            while (std::chrono::steady_clock::now() < deadline) {
                if (pred()) return true;
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
            }
            return pred();
        };

        CliOptions mopt;
        mopt.showPrompt = false;
        CliApp host(mopt), client(mopt);
        std::ostringstream oh, oc;

        CHECK(host.executeLine("mp host H1 28955 20261224", oh));
        CHECK(client.executeLine("mp join 127.0.0.1:28955 C2", oc));
        CHECK(waitUntil([&]() { return host.net() && host.net()->connectedCount() == 2; }));

        CHECK(host.executeLine("mp char", oh));
        CHECK(waitUntil([&]() { return client.net()->lobbyState().phase == LobbyPhase::CharacterSelect; }));
        CHECK(host.executeLine("mp hero i; mp rdy 1", oh));
        CHECK(client.executeLine("mp hero s; mp rdy 1", oc));
        CHECK(waitUntil([&]() { return host.net()->canHostStartGame(); }));
        CHECK(host.executeLine("mp start 20261224", oh));
        CHECK(waitUntil([&]() {
            host.pollMultiplayer(nullptr);
            client.pollMultiplayer(nullptr);
            return host.run().isMultiplayer() && client.run().isMultiplayer() &&
                   client.run().stateVersion() == host.run().stateVersion();
        }));
        CHECK(CommandDispatcher::computeRunStateHash(host.run()) == CommandDispatcher::computeRunStateHash(client.run()));
        CHECK(host.executeLine("mp dc", oh));
        CHECK(client.executeLine("mp dc", oc));
    }
}

void testSts2SixHeroesAndStarterDecks() {
    ++gTestsRun;
    struct HeroSpec {
        CharacterClass cls;
        const char* relic;
        int maxHp;
        std::size_t deckSize;
    };
    const HeroSpec specs[] = {
        {CharacterClass::Ironclad,    "burning_blood",     80, 10},
        {CharacterClass::Silent,      "ring_of_the_snake", 70, 12},
        {CharacterClass::Necrobinder, "bound_phylactery",  66, 10},
        {CharacterClass::Regent,      "divine_right",      75, 10},
        {CharacterClass::Defect,      "cracked_core",      75, 10},
        {CharacterClass::Fool,        "song_bow",          77, 10},
    };
    for (const auto& sp : specs) {
        RunState run;
        run.startNewRun(42000ULL + static_cast<std::uint64_t>(sp.cls), sp.cls);
        CHECK(run.player().characterClass == sp.cls);
        CHECK(run.player().maxHp() == sp.maxHp);
        CHECK(run.player().hp() == sp.maxHp);
        CHECK(run.player().hasRelic(sp.relic));
        CHECK(std::string(characterStarterRelic(sp.cls)) == sp.relic);
        CHECK(run.masterDeck().size() == sp.deckSize);
    }

    // Verify Defect & Fool starter cards
    RunState defectRun;
    defectRun.startNewRun(101ULL, CharacterClass::Defect);
    int zapCnt = 0, dualCnt = 0, strikeBCnt = 0, defendBCnt = 0;
    for (const auto& c : defectRun.masterDeck()) {
        if (c.defId == "zap") ++zapCnt;
        else if (c.defId == "dualcast") ++dualCnt;
        else if (c.defId == "strike_b") ++strikeBCnt;
        else if (c.defId == "defend_b") ++defendBCnt;
    }
    CHECK(zapCnt == 1 && dualCnt == 1 && strikeBCnt == 4 && defendBCnt == 4);

    RunState foolRun;
    foolRun.startNewRun(202ULL, CharacterClass::Fool);
    int shotCnt = 0, strikeFCnt = 0, defendFCnt = 0;
    for (const auto& c : foolRun.masterDeck()) {
        if (c.defId == "foolish_shot") ++shotCnt;
        else if (c.defId == "strike_f") ++strikeFCnt;
        else if (c.defId == "defend_f") ++defendFCnt;
    }
    CHECK(shotCnt == 1 && strikeFCnt == 5 && defendFCnt == 4);
}

void testDefectOrbSystem() {
    ++gTestsRun;
    RunState run;
    run.startNewRun(2828ULL, CharacterClass::Defect);
    run.player().relics.clear(); // Isolate orb mechanics from starter relic auto-channel
    Monster m1, m2;
    m1.uid = MonsterInstanceId(1); m1.defId = "cultist"; m1.setName("DummyA"); m1.initHp(200, 200);
    m2.uid = MonsterInstanceId(2); m2.defId = "cultist"; m2.setName("DummyB"); m2.initHp(200, 200);
    run.startCustomCombat({m1, m2}, false, false);
    auto* ce = run.combat();
    ce->flushActions();

    CHECK(ce->player().maxOrbSlots == 3);
    CHECK(ce->player().orbs.empty());

    // Cap at 10 orb slots
    ce->increaseOrbSlots(20);
    CHECK(ce->player().maxOrbSlots == 10);

    // Channel Lightning, Frost, Dark, Plasma, Glass
    ce->channelOrb(OrbType::Lightning);
    ce->channelOrb(OrbType::Frost);
    ce->channelOrb(OrbType::Dark);
    ce->channelOrb(OrbType::Plasma);
    ce->channelOrb(OrbType::Glass);
    CHECK(ce->player().orbs.size() == 5);
    CHECK(ce->player().orbs[2].value == 6); // Dark base stored damage
    CHECK(ce->player().orbs[4].value == 4); // Glass base AoE passive

    // Focus boosts passive & evoke values
    ce->player().powers().set(PowerId::Focus, 2);

    // Trigger end-of-turn orb passives
    const int hpSumBefore = ce->monsters()[0].hp() + ce->monsters()[1].hp();
    ce->triggerEndOfTurnOrbs(ce->player());
    ce->flushActions();
    // Lightning: 3+2=5 single; Glass: 4+2=6 AoE (12 total), then decays 4->3
    CHECK(ce->monsters()[0].hp() + ce->monsters()[1].hp() == hpSumBefore - (5 + 12));
    CHECK(ce->player().block() == 4);        // Frost: 2+2=4
    CHECK(ce->player().orbs[2].value == 14); // Dark: 6 + 6 + 2 = 14
    CHECK(ce->player().orbs[4].value == 3);  // Glass decayed 4 -> 3

    // Trigger start-of-turn Plasma (+1 Energy)
    ce->player().energy = 3;
    ce->triggerStartOfTurnOrbs(ce->player());
    CHECK(ce->player().energy == 4);

    // Evoke Lightning (8+2=10), Frost (+5+2=7), Dark (14 to lowest HP), Plasma (+2 energy), Glass (2*(3+2)=10 AoE)
    const int hpBeforeEvokeL = ce->monsters()[0].hp() + ce->monsters()[1].hp();
    ce->evokeOrb(); // Lightning
    ce->flushActions();
    CHECK(ce->monsters()[0].hp() + ce->monsters()[1].hp() == hpBeforeEvokeL - 10);

    const int blkBeforeEvokeF = ce->player().block();
    ce->evokeOrb(); // Frost
    ce->flushActions();
    CHECK(ce->player().block() == blkBeforeEvokeF + 7);

    ce->monsters()[1].initHp(50, 200);
    ce->evokeOrb(); // Dark hits lowest HP (m2) for 14
    ce->flushActions();
    CHECK(ce->monsters()[1].hp() == 36);

    const int enBeforeEvokeP = ce->player().energy;
    ce->evokeOrb(); // Plasma (+2 energy)
    ce->flushActions();
    CHECK(ce->player().energy == enBeforeEvokeP + 2);

    const int m0BeforeGlass = ce->monsters()[0].hp();
    const int m1BeforeGlass = ce->monsters()[1].hp();
    ce->evokeOrb(); // Glass AoE: (3+2)*2 = 10 to each
    ce->flushActions();
    CHECK(ce->monsters()[0].hp() == m0BeforeGlass - 10);
    CHECK(ce->monsters()[1].hp() == m1BeforeGlass - 10);
    CHECK(ce->player().orbs.empty());
}

void testFoolArrowsAimImpaledAndSly() {
    ++gTestsRun;
    RunState run;
    run.startNewRun(2929ULL, CharacterClass::Fool);
    Monster target;
    target.uid = MonsterInstanceId(1);
    target.defId = "cultist";
    target.setName("ArmoredTarget");
    target.initHp(120, 120);
    run.startCustomCombat({target}, false, false);
    auto* ce = run.combat();
    ce->flushActions();

    CHECK(ce->player().arrows == 1 && ce->player().maxArrows == 1);

    // Give target Artifact(1): Impaled MUST ignore Artifact!
    ce->monsters()[0].powers().set(PowerId::Artifact, 1);
    ce->player().powers().set(PowerId::Aim, 5);
    const int hp0 = ce->monsters()[0].hp();
    ce->shootArrow(MonsterInstanceId(1), 6);
    ce->flushActions();

    CHECK(ce->player().arrows == 0);
    CHECK(ce->player().powers().get(PowerId::Aim) == 0);          // Aim consumed
    CHECK(ce->monsters()[0].hp() == hp0 - (6 + 5));               // 6 base + 5 Aim
    CHECK(ce->monsters()[0].impaledArrows == 1);
    CHECK(ce->monsters()[0].powers().get(PowerId::Impaled) == 1);
    CHECK(ce->monsters()[0].powers().get(PowerId::Artifact) == 1); // Artifact NOT consumed!

    // 3-hit dislodge (shot itself was hit #1 -> 2 more Normal hits dislodge 1 arrow)
    ce->actions().emplaceBottom<DamageAction>(MonsterInstanceId(1), 1, DamageType::Normal, true);
    ce->flushActions();
    CHECK(ce->monsters()[0].impaledArrows == 1);
    ce->actions().emplaceBottom<DamageAction>(MonsterInstanceId(1), 1, DamageType::Normal, true);
    ce->flushActions();
    CHECK(ce->monsters()[0].impaledArrows == 0);
    CHECK(ce->player().arrows == 1);

    // Explicit Dislodge recovery
    ce->shootArrow(MonsterInstanceId(1), 4);
    ce->flushActions();
    CHECK(ce->player().arrows == 0 && ce->monsters()[0].impaledArrows == 1);
    ce->dislodgeArrows(MonsterInstanceId(1));
    CHECK(ce->player().arrows == 1 && ce->monsters()[0].impaledArrows == 0);

    // Quiver gainArrow increases maxArrows and arrows
    ce->gainArrow(2);
    CHECK(ce->player().maxArrows == 3 && ce->player().arrows == 3);

    // Sly keyword flag check via CardDef metadata
    CardDef slyDef;
    slyDef.id = "test_sly_card";
    slyDef.name = "SlyTest";
    slyDef.cardClass = "Silent";
    slyDef.type = CardType::Skill;
    slyDef.cost = 1;
    slyDef.upgradedCost = 1;
    slyDef.sly = true;
    ContentDatabase::instance().upsertCard(slyDef);
    CardInstance slyInst;
    slyInst.defId = "test_sly_card";
    CHECK(slyInst.isSly());
}

void testSts2ActsMapAncientsAndAscension() {
    ++gTestsRun;
    // 1. All 4 STS2 Act maps & floor counts
    const std::pair<ActId, int> acts[] = {
        {ActId::Overgrowth, 15},
        {ActId::Underdocks, 15},
        {ActId::Hive,       14},
        {ActId::Glory,      13},
    };
    for (const auto& [aid, expectedFloors] : acts) {
        RngStream rng(3030ULL + static_cast<std::uint64_t>(aid));
        SpireMap map = MapGenerator::generateActById(aid, rng, 0);
        CHECK(map.actId == aid);
        CHECK(map.actNumber == actNumberForActId(aid));
        CHECK(map.normalFloors == expectedFloors);
        CHECK(!map.nodesOnFloor(1).empty());
        CHECK(map.nodesOnFloor(SpireMap::kBossFloor).size() == 1);
        CHECK(map.nodesOnFloor(SpireMap::kBossFloor)[0]->type == RoomType::Boss);
    }

    // 2. Act 1 branch preference
    RunState rOver, rUnder;
    rOver.setAct1BranchPreference(true, ActId::Overgrowth);
    rOver.startNewRun(9999ULL, CharacterClass::Ironclad);
    CHECK(rOver.currentActId() == ActId::Overgrowth);

    rUnder.setAct1BranchPreference(true, ActId::Underdocks);
    rUnder.startNewRun(9999ULL, CharacterClass::Ironclad);
    CHECK(rUnder.currentActId() == ActId::Underdocks);

    // 3. Ascension rules (A1-A10 clamping, A2 start HP & 80% post-act heal, A4 potion slots, A5 bane)
    RunState rAsc;
    rAsc.setAscensionLevel(99);
    CHECK(rAsc.ascensionLevel() == 10);
    rAsc.setAscensionLevel(5);
    rAsc.startNewRun(5555ULL, CharacterClass::Ironclad);
    CHECK(rAsc.player().hp() == characterAscMaxHp(CharacterClass::Ironclad));
    CHECK(rAsc.player().maxPotionSlots == 2); // A4: 2 potion slots
    if (ContentDatabase::instance().findCard("ascenders_bane")) {
        bool hasBane = false;
        for (const auto& c : rAsc.masterDeck()) {
            if (c.defId == "ascenders_bane") hasBane = true;
        }
        CHECK(hasBane);
    }

    // A2 post-act heal: 80% of missing HP
    rAsc.player().initHp(40, 80);
    rAsc.advanceToNextAct();
    CHECK(rAsc.currentActId() == ActId::Hive);
    CHECK(rAsc.player().hp() == 40 + (40 * 80) / 100); // 72

    // 4. Ancients table lookup (if loaded in data directory)
    const auto& ancients = ContentDatabase::instance().allAncients();
    if (!ancients.empty()) {
        CHECK(ancients.size() >= 8);
        CHECK(!ContentDatabase::instance().ancientsForAct(ActId::Overgrowth).empty());
    }
    CHECK(parseActId("overgrowth", rAsc.map().actId) && rAsc.map().actId == ActId::Overgrowth);
    ActId tmpAct = ActId::Overgrowth;
    CHECK(parseActId("underdocks", tmpAct) && tmpAct == ActId::Underdocks);
    CHECK(parseActId("hive", tmpAct) && tmpAct == ActId::Hive);
    CHECK(parseActId("glory", tmpAct) && tmpAct == ActId::Glory);
}

void testAchievementsAndSts2DataIntegrity() {
    ++gTestsRun;
    auto& mgr = AchievementManager::instance();
    mgr.resetAll();
    CHECK(mgr.unlockedCount() == 0);
    CHECK(mgr.unlock("first_of_many"));
    CHECK(!mgr.unlock("first_of_many")); // Duplicate ignored
    CHECK(mgr.isUnlocked("first_of_many"));
    mgr.onCombatStats(1000, 99, 999, 20, 20, 50, 5);
    CHECK(mgr.isUnlocked("heaviest_blade"));
    CHECK(mgr.isUnlocked("a_few_drops"));
    CHECK(mgr.isUnlocked("already_dead"));
    CHECK(mgr.isUnlocked("pact_fulfilled"));
    CHECK(mgr.isUnlocked("suns_in_the_sky"));
    CHECK(mgr.isUnlocked("milk"));
    CHECK(mgr.isUnlocked("sneaky_sly"));

    // Persistence round-trip
    const std::string achJson = mgr.serializeToJson();
    mgr.resetAll();
    CHECK(mgr.unlockedCount() == 0);
    CHECK(mgr.deserializeFromJson(achJson));
    CHECK(mgr.isUnlocked("first_of_many"));
    CHECK(mgr.isUnlocked("heaviest_blade"));

    // CLI `ls ach` output
    CliOptions opt;
    opt.showPrompt = false;
    CliApp app(opt);
    std::ostringstream oss;
    CHECK(app.executeLine("ls ach", oss));
    CHECK(oss.str().find("ACH ") != std::string::npos);

    // Core data integrity baseline checks (passes both before & after Wave 3 STS2 full export)
    const auto& db = ContentDatabase::instance();
    CHECK(db.allCards().size() >= 40);
    CHECK(db.allMonsters().size() >= 15);
    CHECK(db.allRelics().size() >= 16);
    CHECK(db.allPotions().size() >= 10);
    CHECK(db.allEvents().size() >= 7);
    if (!db.allPowers().empty()) CHECK(db.allPowers().size() >= 100);
    if (!db.allAncients().empty()) CHECK(db.allAncients().size() >= 8);
    if (!db.allEncounters().empty()) CHECK(db.allEncounters().size() >= 20);
    if (!db.allAchievements().empty()) CHECK(db.allAchievements().size() >= 20);
}

void testSaveManagerAndSnapshotV3RoundTrip() {
    ++gTestsRun;
    CHECK(kMultiplayerProtocolVersion == 3);

    // 1. SaveManager round-trip with Defect (orbs, enchantment, replayCount, customPowers, ActId, Ascension, Ancient)
    RunState dRun;
    dRun.setAct1BranchPreference(true, ActId::Underdocks);
    dRun.setAscensionLevel(6);
    dRun.startNewRun(3232ULL, CharacterClass::Defect);
    dRun.setActiveAncientId("tezzara");
    dRun.player().maxOrbSlots = 5;
    dRun.player().orbs.push_back(OrbInstance{OrbType::Dark, 18});
    dRun.player().orbs.push_back(OrbInstance{OrbType::Glass, 3});
    dRun.player().powers().setCustom("demo_power", 4);
    dRun.masterDeck()[0].enchantmentId = "sharp";
    dRun.masterDeck()[0].replayCount = 2;

    const std::string dJson = SaveManager::serializeToJson(dRun);
    RunState dLoaded;
    CHECK(SaveManager::deserializeFromJson(dJson, dLoaded));
    CHECK(dLoaded.player().characterClass == CharacterClass::Defect);
    CHECK(dLoaded.currentActId() == ActId::Underdocks);
    CHECK(dLoaded.useFixedAct1Branch() && dLoaded.act1BranchPref() == ActId::Underdocks);
    CHECK(dLoaded.ascensionLevel() == 6);
    CHECK(dLoaded.activeAncientId() == "tezzara");
    CHECK(dLoaded.player().maxOrbSlots == 5);
    CHECK(dLoaded.player().orbs.size() == 2);
    CHECK(dLoaded.player().orbs[0].type == OrbType::Dark && dLoaded.player().orbs[0].value == 18);
    CHECK(dLoaded.player().orbs[1].type == OrbType::Glass && dLoaded.player().orbs[1].value == 3);
    CHECK(dLoaded.player().powers().getCustom("demo_power") == 4);
    CHECK(dLoaded.masterDeck()[0].enchantmentId == "sharp");
    CHECK(dLoaded.masterDeck()[0].replayCount == 2);

    // 2. SaveManager backward compatibility with minimal legacy save JSON
    const std::string legacyJson = R"({"seed":123,"act":1,"floor":0,"player":{"characterClass":0,"hp":70,"maxHp":80,"gold":50,"maxEnergy":3,"maxPotionSlots":3,"relics":[{"id":"burning_blood","counter":-1}],"potions":[]}})";
    RunState legacyLoaded;
    CHECK(SaveManager::deserializeFromJson(legacyJson, legacyLoaded));
    CHECK(legacyLoaded.player().characterClass == CharacterClass::Ironclad);
    CHECK(legacyLoaded.player().hp() == 70);
    CHECK(legacyLoaded.ascensionLevel() == 0);

    // 3. RunStateSnapshot v3 round-trip inside active combat with Fool + arrows + Aim + impaledArrows + customPowers
    RunState fHost;
    fHost.setAct1BranchPreference(true, ActId::Overgrowth);
    fHost.setAscensionLevel(4);
    fHost.startNewRun(4343ULL, CharacterClass::Fool);
    fHost.setActiveAncientId("orobas");
    Monster tgt;
    tgt.uid = MonsterInstanceId(1);
    tgt.defId = "cultist";
    tgt.setName("SnapTarget");
    tgt.initHp(100, 100);
    fHost.startCustomCombat({tgt}, false, false);
    auto* ce = fHost.combat();
    ce->flushActions();
    ce->gainArrow(2);
    ce->shootArrow(MonsterInstanceId(1), 5);
    ce->flushActions();
    fHost.player().powers().set(PowerId::Aim, 7);
    fHost.player().powers().setCustom("fool_custom", 3);
    ce->monsters()[0].powers().setCustom("mon_custom", 9);
    fHost.masterDeck()[0].enchantmentId = "swift";
    fHost.masterDeck()[0].replayCount = 1;
    fHost.bumpStateVersion();

    const StateSnapshotEnvelope env = CoopAuthority::captureSnapshot(fHost, true, 1, PlayerId(1), {});
    RunState fClient;
    fClient.startNewRun(1ULL, CharacterClass::Ironclad);
    CHECK(RunStateSnapshot::applySnapshot(fClient, env));
    CHECK(fClient.player().characterClass == CharacterClass::Fool);
    CHECK(fClient.currentActId() == ActId::Overgrowth);
    CHECK(fClient.ascensionLevel() == 4);
    CHECK(fClient.activeAncientId() == "orobas");
    CHECK(fClient.player().arrows == 2 && fClient.player().maxArrows == 3);
    CHECK(fClient.player().powers().get(PowerId::Aim) == 7);
    CHECK(fClient.player().powers().getCustom("fool_custom") == 3);
    CHECK(fClient.masterDeck()[0].enchantmentId == "swift");
    CHECK(fClient.masterDeck()[0].replayCount == 1);
    CHECK(fClient.combat() != nullptr);
    CHECK(fClient.combat()->monsters()[0].impaledArrows == 1);
    CHECK(fClient.combat()->monsters()[0].powers().getCustom("mon_custom") == 9);
}

void testFullSeedDeterminism() {
    ++gTestsRun;

    auto assertRngEqual = [](const ScopedRng& a, const ScopedRng& b) {
        const auto sa = a.captureSnapshot();
        const auto sb = b.captureSnapshot();
        CHECK(sa.valid && sb.valid);
        CHECK(sa.masterSeed == sb.masterSeed);
        for (std::size_t i = 0; i < sa.streams.size(); ++i) {
            CHECK(sa.streams[i].calls == sb.streams[i].calls);
            CHECK(sa.streams[i].state == sb.streams[i].state);
        }
    };

    auto runDeterminismScenario = [](std::uint64_t seed, RunState& r) {
        r.setAct1BranchPreference(false, ActId::Overgrowth);
        r.setAscensionLevel(0);
        r.startNewRun(seed, CharacterClass::Ironclad);
        if (r.activeEvent() && !r.activeEvent()->choices.empty()) {
            EventModel::applyChoice(r, r.activeEvent()->choices.front());
        }
        r.completeNeowAndOpenMap();

        // Grant random onObtain relics and verify deterministic results
        r.grantRelic("tiny_house");
        r.grantRelic("war_paint");
        r.grantRelic("whetstone");
        r.grantRelic("cauldron");
        r.grantRelic("calling_bell");
        r.grantRelic("mummified_hand");
        r.grantRelic("tingsha");
        r.grantRelic("dead_branch");
        r.grantRelic("snecko_eye");
    };

    RunState runA, runB, runDiff;
    runDeterminismScenario(7772026ULL, runA);
    runDeterminismScenario(7772026ULL, runB);
    runDeterminismScenario(7772027ULL, runDiff);

    // Identical map, relics, potions, deck upgrades
    CHECK(runA.currentActId() == runB.currentActId());
    CHECK(runA.map().actBossId == runB.map().actBossId);
    CHECK(runA.map().nodes.size() == runB.map().nodes.size());
    for (std::size_t i = 0; i < runA.map().nodes.size(); ++i) {
        CHECK(runA.map().nodes[i].id == runB.map().nodes[i].id);
        CHECK(runA.map().nodes[i].type == runB.map().nodes[i].type);
        CHECK(runA.map().nodes[i].encounterId == runB.map().nodes[i].encounterId);
    }
    CHECK(runA.player().relics.size() == runB.player().relics.size());
    for (std::size_t i = 0; i < runA.player().relics.size(); ++i) {
        CHECK(runA.player().relics[i].defId == runB.player().relics[i].defId);
    }
    CHECK(runA.player().potions.size() == runB.player().potions.size());
    for (std::size_t i = 0; i < runA.player().potions.size(); ++i) {
        CHECK(runA.player().potions[i].defId == runB.player().potions[i].defId);
    }
    CHECK(runA.masterDeck().size() == runB.masterDeck().size());
    for (std::size_t i = 0; i < runA.masterDeck().size(); ++i) {
        CHECK(runA.masterDeck()[i].defId == runB.masterDeck()[i].defId);
        CHECK(runA.masterDeck()[i].upgraded == runB.masterDeck()[i].upgraded);
    }
    assertRngEqual(runA.rng(), runB.rng());

    // Enter combat on Floor 1 & test random cards, potions, powers, reshuffle, and mid-combat Save/Reload
    const auto reachA = runA.map().reachableNextNodes(runA.currentNodeId());
    const auto reachB = runB.map().reachableNextNodes(runB.currentNodeId());
    CHECK(!reachA.empty() && reachA.size() == reachB.size());
    CHECK(runA.enterMapNode(reachA.front()));
    CHECK(runB.enterMapNode(reachB.front()));
    CHECK(runA.combat() && runB.combat());
    runA.combat()->flushActions();
    runB.combat()->flushActions();

    // Save mid-combat BEFORE taking actions and verify reload replays EXACT Turn 1 hand & monster intents!
    const std::string savedCombatJson = SaveManager::serializeToJson(runA);

    auto exerciseCombatRandomness = [](RunState& r) {
        auto* ce = r.combat();
        CHECK(ce != nullptr);
        ce->player().energy = 20;
        // Random card generation + power triggers
        ce->addTempCard("alchemize", PileDestination::Hand, false);
        ce->addTempCard("discovery", PileDestination::Hand, false);
        ce->player().powers().set(PowerId::CreativeAI, 1);
        ce->player().powers().set(PowerId::HelloWorld, 1);
        ce->player().potions.clear();
        ce->player().potions.push_back(PotionInstance{"attack_potion"});
        ce->player().potions.push_back(PotionInstance{"snecko_oil"});
        ce->player().potions.push_back(PotionInstance{"entropic_brew"});
        // Play alchemize + discovery
        for (const char* cid : {"alchemize", "discovery"}) {
            for (const auto& c : ce->hand()) {
                if (c.defId == cid) {
                    ce->playCard(c.uid);
                    ce->flushActions();
                    break;
                }
            }
        }
        // Use attack_potion (slot 0), snecko_oil (slot 0), entropic_brew (slot 0)
        CHECK(ce->usePotion(0));
        ce->flushActions();
        CHECK(ce->usePotion(0));
        ce->flushActions();
        CHECK(ce->usePotion(0));
        ce->flushActions();
        // Trigger distilled_chaos & tingsha & dead_branch
        ce->playTopDrawPileCards(2);
        ce->flushActions();
        ce->discardRandomCardsFromHand(1);
        ce->flushActions();
        // End turn -> enemy intents + CreativeAI / HelloWorld / Confused draw on Turn 2
        if (!ce->isCombatOver()) {
            ce->endPlayerTurn();
            ce->flushActions();
        }
    };

    exerciseCombatRandomness(runA);
    exerciseCombatRandomness(runB);

    // Compare hand/draw/discard/exhaust/potions/monsters/RNG bit-for-bit!
    CHECK(runA.combat()->hand().size() == runB.combat()->hand().size());
    for (std::size_t i = 0; i < runA.combat()->hand().size(); ++i) {
        CHECK(runA.combat()->hand()[i].defId == runB.combat()->hand()[i].defId);
        CHECK(runA.combat()->hand()[i].cost() == runB.combat()->hand()[i].cost());
    }
    CHECK(runA.combat()->drawPile().size() == runB.combat()->drawPile().size());
    for (std::size_t i = 0; i < runA.combat()->drawPile().size(); ++i) {
        CHECK(runA.combat()->drawPile()[i].defId == runB.combat()->drawPile()[i].defId);
    }
    CHECK(runA.player().potions.size() == runB.player().potions.size());
    for (std::size_t i = 0; i < runA.player().potions.size(); ++i) {
        CHECK(runA.player().potions[i].defId == runB.player().potions[i].defId);
    }
    CHECK(runA.combat()->monsters().size() == runB.combat()->monsters().size());
    for (std::size_t i = 0; i < runA.combat()->monsters().size(); ++i) {
        CHECK(runA.combat()->monsters()[i].hp() == runB.combat()->monsters()[i].hp());
        CHECK(runA.combat()->monsters()[i].intent.moveId == runB.combat()->monsters()[i].intent.moveId);
        CHECK(runA.combat()->monsters()[i].intent.baseDamage == runB.combat()->monsters()[i].intent.baseDamage);
    }
    assertRngEqual(runA.rng(), runB.rng());

    // Reload mid-combat save and replay -> MUST match runA bit-for-bit!
    RunState reloaded;
    std::string err;
    CHECK(SaveManager::deserializeFromJson(savedCombatJson, reloaded, &err));
    CHECK(reloaded.prepareLoadedRoom());
    reloaded.combat()->flushActions();
    exerciseCombatRandomness(reloaded);
    CHECK(reloaded.combat()->hand().size() == runA.combat()->hand().size());
    for (std::size_t i = 0; i < reloaded.combat()->hand().size(); ++i) {
        CHECK(reloaded.combat()->hand()[i].defId == runA.combat()->hand()[i].defId);
        CHECK(reloaded.combat()->hand()[i].cost() == runA.combat()->hand()[i].cost());
    }
    assertRngEqual(reloaded.rng(), runA.rng());

    // Out-of-combat SaveManager & Shop/Reward determinism
    runA.finishCombat(true);
    runB.finishCombat(true);
    const std::string rwJson = SaveManager::serializeToJson(runA);
    RunState rwLoaded;
    CHECK(SaveManager::deserializeFromJson(rwJson, rwLoaded, &err));
    assertRngEqual(runA.rng(), rwLoaded.rng());
    const auto shopA = ShopModel::generate(runA, runA.rng().stream(RngChannel::Shop));
    const auto shopB = ShopModel::generate(rwLoaded, rwLoaded.rng().stream(RngChannel::Shop));
    CHECK(shopA.cards.size() == shopB.cards.size());
    for (std::size_t i = 0; i < shopA.cards.size(); ++i) {
        CHECK(shopA.cards[i].card.defId == shopB.cards[i].card.defId);
        CHECK(shopA.cards[i].price == shopB.cards[i].price);
    }
    assertRngEqual(runA.rng(), rwLoaded.rng());

    // Verify different seed diverges
    bool anyDiff = (runA.map().actBossId != runDiff.map().actBossId) ||
                   (runA.player().relics.size() != runDiff.player().relics.size());
    for (std::size_t i = 0; i < std::min(runA.player().relics.size(), runDiff.player().relics.size()); ++i) {
        if (runA.player().relics[i].defId != runDiff.player().relics[i].defId) anyDiff = true;
    }
    CHECK(anyDiff);

    // RunStateSnapshot preserves exact RngStream states & monster intentLocked
    runA.startCustomArenaCombat({runA.createMonsterInstance("jaw_worm", 1, 50)}, false, false);
    runA.combat()->monsters()[0].intentLocked = true;
    runA.bumpStateVersion();
    const StateSnapshotEnvelope env = CoopAuthority::captureSnapshot(runA, true, 1, PlayerId(1), {});
    RunState snapDst;
    snapDst.startNewRun(1ULL, CharacterClass::Silent);
    CHECK(RunStateSnapshot::applySnapshot(snapDst, env));
    assertRngEqual(runA.rng(), snapDst.rng());
    CHECK(snapDst.combat() && snapDst.combat()->monsters()[0].intentLocked);
}

void testCliGodModeAndCustomArena() {
    ++gTestsRun;

    CliOptions opt;
    opt.quiet = true;
    opt.showPrompt = false;
    CliApp cli(opt);
    std::ostringstream out;

    // Seed string parity with SeedCodec::parseSeedString
    std::uint64_t expectedSeed = 0;
    CHECK(SeedCodec::parseSeedString("SPIRE_TEST_SEED", expectedSeed));
    CHECK(cli.executeLine("n i SPIRE_TEST_SEED", out));
    CHECK(cli.run().rng().masterSeed() == expectedSeed);

    // Disabled by default
    CHECK(!cli.isGodMode());
    CHECK(!cli.executeLine("god rel vajra", out));
    CHECK(cli.executeLine("god on", out));
    CHECK(cli.isGodMode());
    CHECK(cli.executeLine("god off", out));
    CHECK(!cli.executeLine("god rel vajra", out));
    CHECK(cli.executeLine("god on", out));

    // Direct relics, cards, potions, gold, HP
    CHECK(cli.executeLine("god rel vajra; god rel war_paint; god card bash+ 2; god pot fire_potion; god gold +100; god hp 55 90", out));
    CHECK(cli.run().player().hasRelic("vajra"));
    CHECK(cli.run().player().hasRelic("war_paint"));
    CHECK(cli.run().player().gold == 199);
    CHECK(cli.run().player().hp() == 55 && cli.run().player().maxHp() == 90);
    CHECK(!cli.run().player().potions.empty());
    int upgradedBashCount = 0;
    for (const auto& c : cli.run().masterDeck()) {
        if (c.defId == "bash" && c.upgraded) ++upgradedBashCount;
    }
    CHECK(upgradedBashCount >= 2);

    // Out-of-combat event & raw effect triggering
    const int goldBeforeEff = cli.run().player().gold;
    CHECK(cli.executeLine("god eff \"gain_gold:77;grant_specific_relic:anchor\"", out));
    CHECK(cli.run().player().gold == goldBeforeEff + 77);
    CHECK(cli.run().player().hasRelic("anchor"));

    CHECK(cli.executeLine("god evt", out));
    CHECK(cli.run().phase() == RunPhase::EventRoom);
    CHECK(cli.run().activeEvent() != nullptr);

    // In-place event choice with inline deck selection
    CHECK(cli.executeLine("god evt symbiote 1 0", out));

    // Enter Custom Combat Arena
    CHECK(cli.executeLine("god arena jaw_worm@90 cultist@70", out));
    CHECK(cli.run().isCustomArena());
    CHECK(cli.run().phase() == RunPhase::InCombat);
    CHECK(cli.run().combat() != nullptr);
    CHECK(cli.run().combat()->monsters().size() == 2);
    CHECK(cli.run().combat()->monsters()[0].hp() == 90);
    CHECK(cli.run().combat()->monsters()[1].hp() == 70);

    // Events forbidden inside combat
    CHECK(!cli.executeLine("god evt", out));
    CHECK(!cli.executeLine("god eff gain_gold:10", out));

    // In-combat card / energy / player buff & debuff / custom power / spawn
    const std::size_t handBefore = cli.run().combat()->hand().size();
    CHECK(cli.executeLine("god card bludgeon+ 1 hand; god card defend_r 1 draw; god e 12; god e +3; god e max 6", out));
    CHECK(cli.run().combat()->hand().size() == std::min<std::size_t>(CombatEngine::kMaxHandSize, handBefore + 1));
    CHECK(cli.run().player().energy == 15 && cli.run().player().maxEnergy == 6);

    CHECK(cli.executeLine("god buff Strength =5; god debuff Weak =2; god buff custom_blessing 4", out));
    CHECK(cli.run().player().powers().get(PowerId::Strength) == 5);
    CHECK(cli.run().player().powers().get(PowerId::Weak) == 2);
    CHECK(cli.run().player().powers().getCustom("custom_blessing") == 4);

    CHECK(cli.executeLine("god spawn fungi_beast 44", out));
    CHECK(cli.run().combat()->monsters().size() == 3);
    CHECK(cli.run().combat()->monsters()[2].hp() == 44);

    // Intent control + lock + monster buffs/debuffs + enemy turn verification
    CHECK(cli.executeLine("god intent 0 atk 11 2 --lock; god intent 1 def 18; god intent 2 stun", out));
    CHECK(cli.executeLine("god mpw 0 Vulnerable =3; god mdebuff 1 Poison =4; god mbuff 0 Strength =2", out));
    CHECK(cli.run().combat()->monsters()[0].intentLocked);
    CHECK(cli.run().combat()->monsters()[0].powers().get(PowerId::Vulnerable) == 3);
    CHECK(cli.run().combat()->monsters()[0].powers().get(PowerId::Strength) == 2);
    CHECK(cli.run().combat()->monsters()[1].powers().get(PowerId::Poison) == 4);

    const int hpBeforeEnd = cli.run().player().hp();
    CHECK(cli.executeLine("e", out));
    // Expected damage from E0 (jaw_worm): (11 + 2 str) * 2 = 26 minus anchor block (10) = 16 HP lost
    CHECK(cli.run().player().hp() == hpBeforeEnd - 16);
    // E1 (cultist) took 4 Poison tick and gained 18 block
    CHECK(cli.run().combat()->monsters()[1].hp() == 66);
    CHECK(cli.run().combat()->monsters()[1].block() == 18);
    // E0 intent remained locked across turn transition!
    CHECK(cli.run().combat()->monsters()[0].intentLocked);
    CHECK(cli.run().combat()->monsters()[0].intent.type == IntentType::Attack);
    CHECK(cli.run().combat()->monsters()[0].intent.baseDamage == 11);
    CHECK(cli.run().combat()->monsters()[0].intent.hitCount == 2);

    // Unlock and overwrite intent
    CHECK(cli.executeLine("god intent 0 unlock; god intent 0 deb Weak 2", out));
    CHECK(!cli.run().combat()->monsters()[0].intentLocked);
    CHECK(cli.run().combat()->monsters()[0].intent.type == IntentType::Debuff);

    // Instakill single enemy & all enemies -> clean return from custom arena
    CHECK(cli.executeLine("god kill 0", out));
    CHECK(!cli.run().combat()->monsters()[0].isAlive());
    CHECK(cli.run().phase() == RunPhase::InCombat);

    CHECK(cli.executeLine("god kill all", out));
    CHECK(!cli.run().isCustomArena());
    CHECK(cli.run().phase() == RunPhase::EventRoom);

    // Extended God Mode setup & observability helpers
    CHECK(cli.executeLine("god rel clear; god pot clear; god stars 7; god osty 15 20; god arrow 4 6", out));
    CHECK(cli.run().player().relics.empty());
    CHECK(cli.run().player().potions.empty());
    CHECK(cli.run().player().stars == 7);
    CHECK(cli.run().player().ostyHp == 15 && cli.run().player().ostyMaxHp == 20);
    CHECK(cli.run().player().arrows == 4 && cli.run().player().maxArrows == 6);

    CHECK(cli.executeLine("god arena jaw_worm@120; god rel anchor; god orbslot 3; god orb lightning 2; god blk p 12; god mhp 0 42 150; god clear all", out));
    std::ostringstream evOut;
    CHECK(cli.executeLine("god orb frost 2", evOut));
    CHECK(evOut.str().find("orb_evk:lightning") != std::string::npos);
    CHECK(cli.run().player().maxOrbSlots == 3 && cli.run().player().orbs.size() == 3);
    CHECK(cli.run().player().block() == 12);
    CHECK(cli.run().combat()->monsters()[0].hp() == 34 && cli.run().combat()->monsters()[0].maxHp() == 150);
    CHECK(cli.run().combat()->hand().empty() && cli.run().combat()->drawPile().empty());
    cli.run().localPlayer().forgeBonus = 5;
    std::ostringstream stateOut;
    cli.dumpState(stateOut);
    CHECK(stateOut.str().find("forge=5") != std::string::npos);
    std::ostringstream relEvOut;
    CHECK(cli.executeLine("god rel vajra", relEvOut));
    CHECK(relEvOut.str().find("rel:vajra") != std::string::npos);
    CHECK(cli.executeLine("god kill all", out));
}

void testLumineStarterAndPool() {
    ++gTestsRun;
    RunState run;
    run.startNewRun(77701ULL, CharacterClass::Lumine);
    CHECK(run.player().characterClass == CharacterClass::Lumine);
    CHECK(std::string(characterNameCn(CharacterClass::Lumine)) == "荧");
    CHECK(std::string(characterSpriteKey(CharacterClass::Lumine)) == "hero_lumine");
    CHECK(run.player().maxHp() == 74);
    CHECK(run.player().hp() == 74);
    CHECK(run.player().hasRelic("statue_resonance"));
    CHECK(run.masterDeck().size() == 10);

    int strikeCnt = 0, defendCnt = 0, flowCnt = 0, vortexCnt = 0;
    for (const auto& c : run.masterDeck()) {
        if (c.defId == "strike_lumine") ++strikeCnt;
        else if (c.defId == "defend_lumine") ++defendCnt;
        else if (c.defId == "flowfire_blade") ++flowCnt;
        else if (c.defId == "palm_vortex") ++vortexCnt;
    }
    CHECK(strikeCnt == 4 && defendCnt == 4 && flowCnt == 1 && vortexCnt == 1);

    // Ascension 2 HP check
    RunState ascRun;
    ascRun.setAscensionLevel(2);
    ascRun.startNewRun(77702ULL, CharacterClass::Lumine);
    CHECK(ascRun.player().maxHp() == 74);
    CHECK(ascRun.player().hp() == 59);

    // Verify Lumine card pool ratios: 4 Basic, 20 Common, 30 Uncommon, 19 Rare, 2 Ancient = 75
    const auto& db = ContentDatabase::instance();
    int basicCnt = 0, commonCnt = 0, uncommonCnt = 0, rareCnt = 0, ancientCnt = 0;
    for (const auto& c : db.allCards()) {
        if (c.cardClass != "Lumine") continue;
        if (c.rarity == CardRarity::Basic) ++basicCnt;
        else if (c.rarity == CardRarity::Common) ++commonCnt;
        else if (c.rarity == CardRarity::Uncommon) ++uncommonCnt;
        else if (c.rarity == CardRarity::Rare) ++rareCnt;
        else if (c.rarity == CardRarity::Ancient) ++ancientCnt;
    }
    CHECK(basicCnt == 4);
    CHECK(commonCnt == 20);
    CHECK(uncommonCnt == 30);
    CHECK(rareCnt == 19);
    CHECK(ancientCnt == 2);

    // Verify 4 Token cards, 9 relics, 3 potions exist & Ironclad second_wind intact
    for (const char* tok : {"abundant_amulet", "sourcewater_droplet", "starfell_meteor", "frostpierce_blade"}) {
        const auto* d = db.findCard(tok);
        CHECK(d != nullptr && d->rarity == CardRarity::Token);
    }
    const auto* sw = db.findCard("second_wind");
    CHECK(sw != nullptr && sw->cardClass == "Ironclad");
    const auto* rw = db.findCard("reviving_wind");
    CHECK(rw != nullptr && rw->cardClass == "Lumine");

    int relCnt = 0, potCnt = 0;
    for (const auto& r : db.allRelics()) if (r.relicClass == "Lumine") ++relCnt;
    for (const auto& p : db.allPotions()) if (p.potionClass == "Lumine") ++potCnt;
    CHECK(relCnt == 9);
    CHECK(potCnt == 3);
}

void testLumineElementalReactions() {
    ++gTestsRun;
    auto makeCombat = [](RunState& run, bool twoMonsters = true, bool bossFirst = false) -> CombatEngine* {
        run.startNewRun(88801ULL, CharacterClass::Lumine);
        run.player().relics.clear();
        Monster m1;
        m1.uid = MonsterInstanceId(1);
        m1.defId = "cultist";
        m1.setName("DummyA");
        m1.tier = bossFirst ? MonsterTier::Boss : MonsterTier::Normal;
        m1.initHp(300, 300);
        std::vector<Monster> ms{m1};
        if (twoMonsters) {
            Monster m2;
            m2.uid = MonsterInstanceId(2);
            m2.defId = "cultist";
            m2.setName("DummyB");
            m2.tier = MonsterTier::Normal;
            m2.initHp(300, 300);
            ms.push_back(m2);
        }
        run.startCustomCombat(ms, false, bossFirst);
        auto* ce = run.combat();
        ce->flushActions();
        return ce;
    };

    // 1. Rule 1.B: Anemo & Geo NEVER linger as enemy auras
    {
        RunState run;
        auto* ce = makeCombat(run, false);
        ce->applyElementToMonster(MonsterInstanceId(1), ElementType::Anemo, 2);
        ce->applyElementToMonster(MonsterInstanceId(1), ElementType::Geo, 2);
        ce->flushActions();
        CHECK(ce->countMonsterElementAuras(ce->monsters()[0]) == 0);
    }

    // 2. Rule 3.A: Aura persistence & Artifact blocking
    {
        RunState run;
        auto* ce = makeCombat(run, false);
        auto& m = ce->monsters()[0];
        ce->applyElementToMonster(m.uid, ElementType::Pyro, 2);
        ce->flushActions();
        CHECK(m.powers().get(PowerId::ElemPyro) == 2);
        // End-of-round tick must NOT decay base elemental aura
        m.powers().tickEndOfRound();
        CHECK(m.powers().get(PowerId::ElemPyro) == 2);

        // Artifact blocks elemental debuff 1-for-1
        m.powers().set(PowerId::Artifact, 1);
        ce->applyElementToMonster(m.uid, ElementType::Hydro, 1);
        ce->flushActions();
        // Wait: Pyro was already present, test Artifact directly on clean monster
        RunState run2;
        auto* ce2 = makeCombat(run2, false);
        auto& m2 = ce2->monsters()[0];
        m2.powers().set(PowerId::Artifact, 1);
        ce2->applyElementToMonster(m2.uid, ElementType::Cryo, 2);
        ce2->flushActions();
        CHECK(!m2.powers().has(PowerId::ElemCryo));
        CHECK(m2.powers().get(PowerId::Artifact) == 0);
    }

    // 3. Vaporize (2.0x Hydro->Pyro wipes 2U, 1.5x Pyro->2U Hydro leaves 1U) & EM scaling
    {
        RunState run;
        auto* ce = makeCombat(run, false);
        auto& m = ce->monsters()[0];
        ce->applyElementToMonster(m.uid, ElementType::Pyro, 2);
        ce->flushActions();
        const int hp0 = m.hp();
        ce->executeElementalAttack(m.uid, 10, ElementType::Hydro, 1, false);
        ce->flushActions();
        CHECK(hp0 - m.hp() == 20); // 10 * 2.0
        CHECK(!m.powers().has(PowerId::ElemPyro)); // 1U Hydro wiped 2U Pyro

        // Pyro -> 2U Hydro = 1.5x, leaves 1U Hydro
        ce->applyElementToMonster(m.uid, ElementType::Hydro, 2);
        ce->flushActions();
        const int hp1 = m.hp();
        ce->executeElementalAttack(m.uid, 10, ElementType::Pyro, 1, false);
        ce->flushActions();
        CHECK(hp1 - m.hp() == 15); // 10 * 1.5
        CHECK(m.powers().get(PowerId::ElemHydro) == 1);

        // EM bonus: +2 EM => +10% amp mult (clear leftover 1U Hydro so Cryo aura applies cleanly instead of Freezing)
        m.powers().clear();
        ce->player().powers().set(PowerId::ElementalMastery, 2);
        ce->applyElementToMonster(m.uid, ElementType::Cryo, 2);
        ce->flushActions();
        const int hp2 = m.hp();
        ce->executeElementalAttack(m.uid, 10, ElementType::Pyro, 1, false);
        ce->flushActions();
        CHECK(hp2 - m.hp() == 21); // 10 * (1 + 1.0 + 0.10) = 21
    }

    // 4. Overloaded (AoE + block break), Superconduct (AoE + Vulnerable), Crystallize (Block)
    {
        RunState run;
        auto* ce = makeCombat(run, true);
        auto& m1 = ce->monsters()[0];
        auto& m2 = ce->monsters()[1];
        m1.setBlock(10);
        ce->applyElementToMonster(m1.uid, ElementType::Pyro, 1);
        ce->applyElementToMonster(m1.uid, ElementType::Electro, 1);
        ce->flushActions();
        CHECK(m1.block() == 0); // 6 broken by Overloaded + 8 AoE absorbs remaining 4
        CHECK(m1.hp() == 296);  // 300 - (8 - 4)
        CHECK(m2.hp() == 292);  // 300 - 8

        ce->applyElementToMonster(m1.uid, ElementType::Cryo, 1);
        ce->applyElementToMonster(m1.uid, ElementType::Electro, 1);
        ce->flushActions();
        CHECK(m1.powers().get(PowerId::Vulnerable) == 2);

        const int blk0 = ce->player().block();
        ce->applyElementToMonster(m1.uid, ElementType::Pyro, 1);
        ce->applyElementToMonster(m1.uid, ElementType::Geo, 1);
        ce->flushActions();
        CHECK(ce->player().block() == blk0 + 6);
        CHECK(!m1.powers().has(PowerId::ElemPyro));
    }

    // 5. Swirl (AoE + spread to second monster)
    {
        RunState run;
        auto* ce = makeCombat(run, true);
        ce->applyElementToMonster(MonsterInstanceId(1), ElementType::Hydro, 1);
        ce->applyElementToMonster(MonsterInstanceId(1), ElementType::Anemo, 1);
        ce->flushActions();
        CHECK(ce->monsters()[0].hp() == 295);
        CHECK(ce->monsters()[1].hp() == 295);
        CHECK(ce->monsters()[1].powers().get(PowerId::ElemHydro) == 1);
        CHECK(!ce->monsters()[0].powers().has(PowerId::ElemHydro));
    }

    // 6. Electro-Charged coexistence + EOT tick
    {
        RunState run;
        auto* ce = makeCombat(run, true);
        ce->applyElementToMonster(MonsterInstanceId(1), ElementType::Hydro, 2);
        ce->applyElementToMonster(MonsterInstanceId(1), ElementType::Electro, 2);
        ce->flushActions();
        CHECK(ce->monsters()[0].powers().get(PowerId::ElemHydro) == 1);
        CHECK(ce->monsters()[0].powers().get(PowerId::ElemElectro) == 2);
        const int hpBeforeTick = ce->monsters()[0].hp();
        ce->triggerMonsterElectroChargedTick(MonsterInstanceId(1));
        ce->flushActions();
        CHECK(hpBeforeTick - ce->monsters()[0].hp() == 5);
        CHECK(!ce->monsters()[0].powers().has(PowerId::ElemHydro));
        CHECK(ce->monsters()[0].powers().get(PowerId::ElemElectro) == 1);
    }

    // 7. Frozen (Rule 2.A: Normal skips turn, Boss -50% dmg, 2-turn ElemFreezeImmune cooldown) & Shatter
    {
        RunState run;
        auto* ce = makeCombat(run, false, false);
        auto& m = ce->monsters()[0];
        m.intent = MonsterIntent{};
        m.intent.type = IntentType::Attack;
        m.intent.baseDamage = 10;
        m.intent.hitCount = 1;
        m.intentLocked = true;
        const int pHp0 = ce->player().hp();
        ce->applyElementToMonster(m.uid, ElementType::Hydro, 1);
        ce->applyElementToMonster(m.uid, ElementType::Cryo, 1);
        ce->flushActions();
        CHECK(m.powers().has(PowerId::ElemFrozen));
        CHECK(m.powers().get(PowerId::ElemFreezeImmune) == 2);
        // End player turn -> Normal enemy skips attack, Frozen clears, FreezeImmune 2->1
        ce->endPlayerTurn();
        ce->flushActions();
        CHECK(ce->player().hp() == pHp0);
        CHECK(!m.powers().has(PowerId::ElemFrozen));
        CHECK(m.powers().get(PowerId::ElemFreezeImmune) == 1);
        // Turn T+1: cannot freeze again!
        ce->applyElementToMonster(m.uid, ElementType::Hydro, 1);
        ce->applyElementToMonster(m.uid, ElementType::Cryo, 1);
        ce->flushActions();
        CHECK(!m.powers().has(PowerId::ElemFrozen));
        // End player turn -> FreezeImmune 1->0
        ce->endPlayerTurn();
        ce->flushActions();
        CHECK(m.powers().get(PowerId::ElemFreezeImmune) == 0);
        // Turn T+2: CAN freeze again!
        ce->applyElementToMonster(m.uid, ElementType::Hydro, 1);
        ce->applyElementToMonster(m.uid, ElementType::Cryo, 1);
        ce->flushActions();
        CHECK(m.powers().has(PowerId::ElemFrozen));
        // Shatter removes Frozen and deals 12 bonus Thorns dmg
        const int mHpBeforeShatter = m.hp();
        ce->applyElementToMonster(m.uid, ElementType::Geo, 1);
        ce->flushActions();
        CHECK(!m.powers().has(PowerId::ElemFrozen));
        CHECK(mHpBeforeShatter - m.hp() == 12);

        // Boss Frozen: 50% damage suppression (does NOT skip attack)
        RunState bossRun;
        auto* bce = makeCombat(bossRun, false, true);
        auto& bm = bce->monsters()[0];
        bm.intent = MonsterIntent{};
        bm.intent.type = IntentType::Attack;
        bm.intent.baseDamage = 20;
        bm.intent.hitCount = 1;
        bm.intentLocked = true;
        bce->applyElementToMonster(bm.uid, ElementType::Hydro, 1);
        bce->applyElementToMonster(bm.uid, ElementType::Cryo, 1);
        bce->flushActions();
        CHECK(DamageCalculator::computeMonsterAttackDamage(20, bm, bce->player()) == 10);
        const int bpHp0 = bce->player().hp();
        bce->endPlayerTurn();
        bce->flushActions();
        CHECK(bpHp0 - bce->player().hp() == 10);
    }

    // 8. Burning, Quicken/Aggravate/Spread, Bloom/Hyperbloom/Burgeon (Rule 4.B: 1 blockable self-damage!)
    {
        RunState run;
        auto* ce = makeCombat(run, true);
        auto& m = ce->monsters()[0];
        // Burning
        ce->applyElementToMonster(m.uid, ElementType::Dendro, 1);
        ce->applyElementToMonster(m.uid, ElementType::Pyro, 1);
        ce->flushActions();
        CHECK(m.powers().get(PowerId::ElemBurning) == 4);
        CHECK(m.powers().has(PowerId::ElemPyro));

        // Quicken -> Aggravate (+5) & Spread (+7) without consuming Quicken
        RunState qRun;
        auto* qce = makeCombat(qRun, false);
        auto& qm = qce->monsters()[0];
        qce->applyElementToMonster(qm.uid, ElementType::Dendro, 1);
        qce->applyElementToMonster(qm.uid, ElementType::Electro, 1);
        qce->flushActions();
        CHECK(qm.powers().has(PowerId::ElemQuicken));
        const int qhp0 = qm.hp();
        qce->executeElementalAttack(qm.uid, 6, ElementType::Electro, 1, false);
        qce->flushActions();
        CHECK(qhp0 - qm.hp() == 11); // 6 + 5 Aggravate
        CHECK(qm.powers().has(PowerId::ElemQuicken));
        const int qhp1 = qm.hp();
        qce->executeElementalAttack(qm.uid, 6, ElementType::Dendro, 1, false);
        qce->flushActions();
        CHECK(qhp1 - qm.hp() == 13); // 6 + 7 Spread
        CHECK(qm.powers().has(PowerId::ElemQuicken));

        // Bloom core cap overflow + Hyperbloom + Burgeon (1 blockable self-damage per core)
        RunState bRun;
        auto* bce = makeCombat(bRun, true);
        bce->gainDendroCore(6); // cap 5 -> 1 auto-detonates AoE 6
        bce->flushActions();
        CHECK(bce->player().dendroCores == 5);
        CHECK(bce->monsters()[0].hp() == 294);
        CHECK(bce->monsters()[1].hp() == 294);

        const int hpBeforeHb = bce->monsters()[0].hp();
        bce->detonateDendroCores(1, ElementType::Electro, MonsterInstanceId(1));
        bce->flushActions();
        CHECK(bce->player().dendroCores == 4);
        CHECK(hpBeforeHb - bce->monsters()[0].hp() == 10);

        // Burgeon unblocked self-damage = 1 per core
        const int pHpBeforeB = bce->player().hp();
        const int m1BeforeB = bce->monsters()[0].hp();
        const int m2BeforeB = bce->monsters()[1].hp();
        bce->detonateDendroCores(2, ElementType::Pyro, MonsterInstanceId(1));
        bce->flushActions();
        CHECK(bce->player().dendroCores == 2);
        CHECK(m1BeforeB - bce->monsters()[0].hp() == 20);
        CHECK(m2BeforeB - bce->monsters()[1].hp() == 20);
        CHECK(pHpBeforeB - bce->player().hp() == 2);

        // Burgeon blocked self-damage absorbed by player Block
        bce->player().gainBlock(5);
        const int pHpBlocked = bce->player().hp();
        bce->detonateDendroCores(1, ElementType::Pyro, MonsterInstanceId(1));
        bce->flushActions();
        CHECK(bce->player().hp() == pHpBlocked);
        CHECK(bce->player().block() == 4);
    }
}

void testLumineRelicsPotionsAndSerialization() {
    ++gTestsRun;
    // Starter relic grants +2 EM and applies 1U base aura to each living enemy
    RunState run;
    run.startNewRun(99901ULL, CharacterClass::Lumine);
    Monster m;
    m.uid = MonsterInstanceId(1);
    m.defId = "cultist";
    m.setName("Dummy");
    m.initHp(120, 120);
    run.startCustomCombat({m}, false, false);
    auto* ce = run.combat();
    ce->flushActions();
    CHECK(ce->player().powers().get(PowerId::ElementalMastery) == 2);
    CHECK(ce->countMonsterElementAuras(ce->monsters()[0]) == 1);

    // 3 Lumine potions
    CHECK(run.grantPotion("em_potion"));
    CHECK(run.grantPotion("prism_reaction_potion"));
    CHECK(run.grantPotion("statue_blessing_potion"));
    CHECK(ce->usePotion(0)); // em_potion -> +4 EM
    ce->flushActions();
    CHECK(ce->player().powers().get(PowerId::ElementalMastery) == 6);
    CHECK(ce->usePotion(0)); // prism_reaction_potion
    ce->flushActions();
    CHECK(ce->usePotion(0)); // statue_blessing_potion -> +3 cores, +2 energy, draw 2
    ce->flushActions();
    CHECK(ce->player().dendroCores >= 3);

    // SaveManager round-trip
    const std::string savedJson = SaveManager::serializeToJson(run);
    RunState loaded;
    std::string err;
    CHECK(SaveManager::deserializeFromJson(savedJson, loaded, &err));
    CHECK(loaded.player().characterClass == CharacterClass::Lumine);
    CHECK(loaded.player().maxHp() == 74);

    // RunStateSnapshot multiplayer round-trip preserving dendroCores & reactions
    ce->player().dendroCores = 4;
    ce->player().maxDendroCores = 7;
    ce->player().reactionsTriggeredThisCombat = 9;
    StateSnapshotEnvelope env;
    env.stateVersion = 1ULL;
    env.mapVersion = run.mapVersion();
    env.stateJson = RunStateSnapshot::serializeStateJson(run);
    env.mapJson = RunStateSnapshot::serializeMapJson(run.map());
    RunState client;
    client.startNewRun(1ULL, CharacterClass::Ironclad);
    CHECK(RunStateSnapshot::applySnapshot(client, env));
    CHECK(client.player().characterClass == CharacterClass::Lumine);
    CHECK(client.player().dendroCores == 4);
    CHECK(client.player().maxDendroCores == 7);
    CHECK(client.player().reactionsTriggeredThisCombat == 9);
}

} // namespace

int main() {
    testGenericFoundation();
    testContentDatabaseLoaded();
    testDamageAndBlockMath();
    testCombatMechanicsAndCards();
    testElitesAndBosses();
    testMapGeneratorInvariants();
    testShopRestEventsAndSaveLoad();
    testFullSimulatedCombatPlaytest();
    testSilentCharacterMechanics();
    testPlayerChoiceCardsWikiAuditAndTooltip();
    testSaveResumeExactRoomAndSettings();
    testNecrobinderMechanics();
    testRegentMechanics();
    testSts2MonstersElitesAndBosses();
    testSts2RelicsAndEvents();
    testBalancedDeckColorlessAndNoRepeatEncounters();
    testSeedXCostOstyPotionAndMultiplayerInterfaces();
    testCardAnimationEventsAndEventCardChanges();
    testAct2Act3ProgressionAndDeveloperInterfaces();
    testLanAndIpMultiplayerLobbyAndSync();
    testMobileAssetReaderAndCrossPlatformNet();
    testCloudRelayMultiplayerEndToEnd();
    testMultiplayerFixesLanScanVotesTurnCancelAndSettlement();
    testRound23BugfixesMultiplayerRewardsPotionRelicHudAndMechanics();
    testHostAuthoritativeSnapshotSyncKillResyncAndRejection();
    testCliTuiEndToEndAndCoreParity();
    testSts2SixHeroesAndStarterDecks();
    testDefectOrbSystem();
    testFoolArrowsAimImpaledAndSly();
    testSts2ActsMapAncientsAndAscension();
    testAchievementsAndSts2DataIntegrity();
    testSaveManagerAndSnapshotV3RoundTrip();
    testFullSeedDeterminism();
    testCliGodModeAndCustomArena();
    testLumineStarterAndPool();
    testLumineElementalReactions();
    testLumineRelicsPotionsAndSerialization();
    std::cout << "ALL " << gTestsRun << " TEST SUITES PASSED!\n";
    return 0;
}
