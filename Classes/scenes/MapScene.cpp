#include "scenes/MapScene.h"
#include "core/model/ContentDatabase.h"
#include "scenes/SceneNavigator.h"
#include "ui/AudioManager.h"
#include "ui/DeckViewerOverlay.h"
#include "ui/RewardOverlay.h"
#include "ui/TopHudBar.h"
#include "ui/UiTheme.h"
#include "ui/CocosGUI.h"
#include <algorithm>

USING_NS_CC;

namespace spire {

namespace {

std::string roomIconPath(RoomType t, const std::string& bossId = "") {
    switch (t) {
        case RoomType::Monster:  return "images/map/map_monster.png";
        case RoomType::Elite:    return "images/map/map_elite.png";
        case RoomType::Rest:     return "images/map/map_rest.png";
        case RoomType::Shop:     return "images/map/map_shop.png";
        case RoomType::Treasure: return "images/map/map_treasure.png";
        case RoomType::Event:    return "images/map/map_event.png";
        case RoomType::Boss:
            if (bossId == "slime_boss")       return "images/map/map_boss_slime.png";
            if (bossId == "the_guardian")     return "images/map/map_boss_guardian.png";
            if (bossId == "hexaghost")        return "images/map/map_boss_hexaghost.png";
            if (bossId == "ceremonial_beast") return "images/map/map_boss_ceremonial_beast.png";
            if (bossId == "kin_priest")       return "images/map/map_boss_kin_priest.png";
            if (bossId == "waterfall_giant")  return "images/map/map_boss_waterfall_giant.png";
            return "images/map/map_boss.png";
    }
    return "images/map/map_monster.png";
}

} // namespace

Scene* MapScene::createScene() {
    return MapScene::create();
}

bool MapScene::init() {
    if (!Scene::init()) return false;

    auto& run = SceneNavigator::instance().run();

    auto* bg = UiTheme::makeSpriteOrFallback("images/bg/bg_map.png", Size(1280, 720), Color4B(40, 32, 24, 255));
    bg->setPosition(Vec2(640.0f, 360.0f));
    switch (run.currentActId()) {
        case ActId::Overgrowth: bg->setColor(Color3B(236, 240, 224)); break;
        case ActId::Underdocks: bg->setColor(Color3B(188, 214, 228)); break;
        case ActId::Hive:       bg->setColor(Color3B(212, 228, 242)); break;
        case ActId::Glory:      bg->setColor(Color3B(214, 198, 244)); break;
    }
    addChild(bg, 0);

    AudioManager::instance().onSceneEntered(RunPhase::MapScreen, run.currentActId(), false, false);

    auto* hud = TopHudBar::create(run);
    hud->setOnDeckClicked([this, &run]() {
        auto* ov = DeckViewerOverlay::create("当前牌组", run.localDeck());
        ov->setName("modal_overlay");
        addChild(ov, 30);
    });
    hud->setOnPotionDiscarded([this]() {
        if (auto* ov = dynamic_cast<RewardOverlay*>(getChildByName("modal_overlay"))) {
            ov->refresh();
        }
    });
    addChild(hud, 20);

    // Legend sidebar on right
    auto* legendPanel = UiTheme::makePanel(Size(220.0f, 456.0f));
    legendPanel->setPosition(Vec2(1158.0f, 344.0f));
    addChild(legendPanel, 4);

    auto* legHdr = UiTheme::makeLabel(actIdNameCn(run.currentActId()), 18.0f, theme::kGoldText);
    legHdr->setDimensions(198.0f, 26.0f);
    legHdr->setHorizontalAlignment(TextHAlignment::CENTER);
    legHdr->setVerticalAlignment(TextVAlignment::CENTER);
    legHdr->setOverflow(Label::Overflow::SHRINK);
    legHdr->setPosition(Vec2(1158.0f, 544.0f));
    addChild(legHdr, 5);

    const int ascLv = run.ascensionLevel();
    auto* metaDraw = DrawNode::create();
    metaDraw->drawSolidRect(Vec2(1062.0f, 502.0f), Vec2(1254.0f, 526.0f),
                            ascLv >= 8 ? Color4F(0.28f, 0.08f, 0.10f, 0.88f) : Color4F(0.10f, 0.12f, 0.18f, 0.88f));
    metaDraw->drawRect(Vec2(1062.0f, 502.0f), Vec2(1254.0f, 526.0f),
                       ascLv > 0 ? Color4F(0.90f, 0.70f, 0.28f, 0.85f) : Color4F(0.45f, 0.48f, 0.56f, 0.70f));
    addChild(metaDraw, 4);

    const std::string metaStr = "进阶 A" + std::to_string(ascLv) + "  ·  第 " +
                                std::to_string(run.currentFloor()) + "/" +
                                std::to_string(SpireMap::kBossFloor) + " 层";
    auto* metaLbl = UiTheme::makeLabel(metaStr, 13.5f, ascLv >= 8 ? theme::kRedText : (ascLv > 0 ? theme::kGoldText : theme::kCreamText));
    metaLbl->setDimensions(186.0f, 22.0f);
    metaLbl->setHorizontalAlignment(TextHAlignment::CENTER);
    metaLbl->setVerticalAlignment(TextVAlignment::CENTER);
    metaLbl->setOverflow(Label::Overflow::SHRINK);
    metaLbl->setPosition(Vec2(1158.0f, 514.0f));
    addChild(metaLbl, 5);

    const RoomType legendTypes[] = {
        RoomType::Monster, RoomType::Elite, RoomType::Rest,
        RoomType::Shop, RoomType::Treasure, RoomType::Event, RoomType::Boss
    };
    auto* medDraw = DrawNode::create();
    addChild(medDraw, 4);
    for (int i = 0; i < 7; ++i) {
        const float y = 472.0f - i * 40.0f;
        medDraw->drawSolidCircle(Vec2(1090.0f, y), 15.0f, 0.0f, 20, Color4F(0.86f, 0.76f, 0.58f, 0.94f));
        medDraw->drawCircle(Vec2(1090.0f, y), 15.0f, 0.0f, 20, false, Color4F(0.45f, 0.34f, 0.20f, 0.90f));

        const std::string lpath = (legendTypes[i] == RoomType::Boss)
                                      ? roomIconPath(RoomType::Boss, run.map().actBossId)
                                      : roomIconPath(legendTypes[i]);
        auto* ic = UiTheme::makeSpriteOrFallback(lpath, Size(32, 32), Color4B::WHITE);
        ic->setScale((legendTypes[i] == RoomType::Boss) ? 0.23f : 0.38f);
        ic->setPosition(Vec2(1090.0f, y));
        addChild(ic, 5);

        auto* lb = UiTheme::makeLabel(roomTypeNameCn(legendTypes[i]), 15.5f, theme::kCreamText);
        lb->setAnchorPoint(Vec2(0.0f, 0.5f));
        lb->setPosition(Vec2(1118.0f, y));
        addChild(lb, 5);
    }

    const auto* bossDef = ContentDatabase::instance().findMonster(run.map().actBossId);
    auto* bossLbl = UiTheme::makeLabel("首领：" + (bossDef ? bossDef->name : run.map().actBossId), 15.0f, theme::kRedText);
    bossLbl->setDimensions(196.0f, 26.0f);
    bossLbl->setHorizontalAlignment(TextHAlignment::CENTER);
    bossLbl->setVerticalAlignment(TextVAlignment::CENTER);
    bossLbl->setOverflow(Label::Overflow::SHRINK);
    bossLbl->setPosition(Vec2(1158.0f, 190.0f));
    addChild(bossLbl, 5);

    Label* voteStatusLbl = nullptr;
    Label* voteRosterLbl = nullptr;
    if (run.isMultiplayer()) {
        voteStatusLbl = UiTheme::makeLabel("路线投票: 0/" + std::to_string(run.requiredRoomReadyCount()) + " (需一致)", 12.5f, theme::kBlueText);
        voteStatusLbl->setDimensions(198.0f, 34.0f);
        voteStatusLbl->setHorizontalAlignment(TextHAlignment::CENTER);
        voteStatusLbl->setVerticalAlignment(TextVAlignment::CENTER);
        voteStatusLbl->setOverflow(Label::Overflow::SHRINK);
        voteStatusLbl->setPosition(Vec2(1158.0f, 152.0f));
        addChild(voteStatusLbl, 5);

        voteRosterLbl = UiTheme::makeLabel("", 11.5f, theme::kCreamText, TextHAlignment::LEFT, 198.0f);
        voteRosterLbl->setAnchorPoint(Vec2(0.5f, 1.0f));
        voteRosterLbl->setPosition(Vec2(1158.0f, 134.0f));
        addChild(voteRosterLbl, 5);
    }

    // Scrollable Spire Map
    auto* scroll = ui::ScrollView::create();
    scroll->setContentSize(Size(860.0f, 640.0f));
    scroll->setPosition(Vec2(190.0f, 16.0f));
    scroll->setDirection(ui::ScrollView::Direction::VERTICAL);
    scroll->setBounceEnabled(true);
    UiTheme::enableMouseWheelScroll(scroll, 130.0f, true);
    addChild(scroll, 5);

    static constexpr float floorGap = 96.0f;
    static constexpr float innerW = 860.0f;
    static constexpr float innerH = 16 * floorGap + 150.0f;
    scroll->setInnerContainerSize(Size(innerW, innerH));

    auto nodePos = [](const MapNode& n) -> Vec2 {
        if (n.floor == SpireMap::kBossFloor) {
            return Vec2(innerW * 0.5f, innerH - 95.0f);
        }
        const float x = 110.0f + n.col * 106.0f + n.jitterX;
        const float y = 80.0f + (n.floor - 1) * floorGap + n.jitterY;
        return Vec2(x, y);
    };

    const auto reachable = run.map().reachableNextNodes(run.currentNodeId());
    auto isReachable = [&](MapNodeId id) {
        return std::find(reachable.begin(), reachable.end(), id) != reachable.end();
    };

    // Floor margin labels along left side of parchment scroll
    for (int fl = 1; fl <= SpireMap::kBossFloor; ++fl) {
        const float y = (fl == SpireMap::kBossFloor) ? (innerH - 95.0f) : (80.0f + (fl - 1) * floorGap);
        const std::string tag = (fl == SpireMap::kBossFloor) ? "首领" : (std::to_string(fl) + "F");
        auto* flLbl = Label::createWithTTF(TTFConfig(theme::kFontPath, 14.0f), tag);
        if (!flLbl) flLbl = Label::createWithSystemFont(tag, "Microsoft YaHei", 14.0f);
        flLbl->setColor(fl == run.currentFloor() ? Color3B(168, 32, 28) : Color3B(94, 70, 44));
        flLbl->setPosition(Vec2(48.0f, y));
        scroll->addChild(flLbl, 1);
    }

    // Draw connecting dotted paths first
    auto* pathDraw = DrawNode::create();
    scroll->addChild(pathDraw, 1);

    const auto& nodes = run.map().nodes;
    for (const auto& n : nodes) {
        const Vec2 p1 = nodePos(n);
        for (MapNodeId nxtId : n.nextNodes) {
            const MapNode* nxt = run.map().findNode(nxtId);
            if (!nxt) continue;
            const Vec2 p2 = nodePos(*nxt);
            const bool pathTaken = (n.visited && nxt->visited);
            const bool pathNext = (n.id == run.currentNodeId() && isReachable(nxt->id)) ||
                                  (!run.currentNodeId().isValid() && n.floor == 1 && nxt->floor == 2 && isReachable(n.id));
            const Color4F col = pathTaken
                                    ? Color4F(0.70f, 0.14f, 0.14f, 0.94f)
                                    : (pathNext
                                           ? Color4F(0.72f, 0.44f, 0.06f, 0.92f)
                                           : Color4F(0.28f, 0.20f, 0.14f, 0.56f));
            const float radius = pathTaken ? 3.8f : (pathNext ? 3.4f : 2.7f);
            constexpr int dots = 9;
            for (int d = 1; d < dots; ++d) {
                const float t = static_cast<float>(d) / static_cast<float>(dots);
                const Vec2 mid = p1.lerp(p2, t) + Vec2(std::sin(t * 3.14159f) * ((n.col % 2 == 0) ? 5.0f : -5.0f), 0.0f);
                pathDraw->drawDot(mid, radius, col);
            }
        }
    }

    auto* nodeGlowDraw = DrawNode::create();
    scroll->addChild(nodeGlowDraw, 2);

    auto* voteOverlay = Node::create();
    scroll->addChild(voteOverlay, 9);

    auto* hoverBadge = Node::create();
    auto* hoverBg = DrawNode::create();
    hoverBg->drawSolidRect(Vec2(-52.0f, -13.0f), Vec2(52.0f, 13.0f), Color4F(0.08f, 0.09f, 0.14f, 0.92f));
    hoverBg->drawRect(Vec2(-52.0f, -13.0f), Vec2(52.0f, 13.0f), Color4F(0.92f, 0.76f, 0.36f, 0.95f));
    hoverBadge->addChild(hoverBg, 0);
    auto* hoverLbl = UiTheme::makeLabel("", 14.0f, theme::kGoldText);
    hoverBadge->addChild(hoverLbl, 1);
    hoverBadge->setVisible(false);
    scroll->addChild(hoverBadge, 10);

    for (const auto& n : nodes) {
        const Vec2 pos = nodePos(n);
        const bool canClick = isReachable(n.id);
        const bool isCurrent = (n.id == run.currentNodeId());
        const std::string icon = roomIconPath(n.type, run.map().actBossId);

        if (canClick || isCurrent) {
            nodeGlowDraw->drawSolidCircle(pos, (n.type == RoomType::Boss) ? 46.0f : 26.0f, 0.0f, 24,
                                          canClick ? Color4F(1.0f, 0.88f, 0.55f, 0.42f) : Color4F(0.85f, 0.25f, 0.25f, 0.22f));
        }

        auto* btn = ui::Button::create(icon, icon);
        btn->setPosition(pos);
        const float baseScale = (n.type == RoomType::Boss) ? 0.92f : 0.72f;
        btn->setScale(baseScale);
        btn->setEnabled(canClick);
        btn->setOpacity(canClick ? 255 : (n.visited ? 215 : 185));
        scroll->addChild(btn, 4);

        if (n.visited) {
            auto* chk = UiTheme::makeSpriteOrFallback("images/map/map_check.png", Size(84, 84), Color4B::RED);
            chk->setPosition(pos);
            chk->setScale((n.type == RoomType::Boss) ? 1.15f : 0.68f);
            scroll->addChild(chk, 5);
        }

        if (canClick) {
            auto* ring = UiTheme::makeSpriteOrFallback("images/map/map_ring.png", Size(88, 88), Color4B::YELLOW);
            ring->setPosition(pos);
            const float ringBase = (n.type == RoomType::Boss) ? 1.38f : 0.76f;
            ring->setScale(ringBase);
            ring->runAction(RepeatForever::create(Sequence::create(
                ScaleTo::create(0.65f, ringBase * 1.15f),
                ScaleTo::create(0.65f, ringBase * 0.96f),
                nullptr)));
            ring->runAction(RepeatForever::create(RotateBy::create(10.0f, 360.0f)));
            scroll->addChild(ring, 3);

            const MapNodeId targetId = n.id;
            const std::string rName = roomTypeNameCn(n.type);
            btn->addClickEventListener([&run, targetId](Ref*) {
                AudioManager::instance().playSfx("ui_map_step");
                if (run.isMultiplayer()) {
                    const auto& votes = run.mapVote().votes();
                    const auto it = votes.find(run.localPlayerId().value());
                    const bool sameAsMine = (it != votes.end() && it->second == targetId);
                    GameCommand cmd;
                    cmd.type = CommandType::VoteMapNode;
                    cmd.mapNodeId = sameAsMine ? MapNodeId::invalid() : targetId;
                    SceneNavigator::instance().submitGameCommand(cmd);
                } else if (run.enterMapNode(targetId)) {
                    SceneNavigator::instance().enterCurrentRoom();
                }
            });

#if (CC_TARGET_PLATFORM == CC_PLATFORM_WIN32) || (CC_TARGET_PLATFORM == CC_PLATFORM_MAC) || (CC_TARGET_PLATFORM == CC_PLATFORM_LINUX)
            auto hovered = std::make_shared<bool>(false);
            auto* mListener = EventListenerMouse::create();
            mListener->onMouseMove = [btn, baseScale, hovered, hoverBadge, hoverLbl, pos, rName](EventMouse* e) {
                const Size bsz = btn->getContentSize();
                const Vec2 local = btn->convertToNodeSpace(e->getLocationInView());
                const bool inside = Rect(-bsz.width * 0.15f, -bsz.height * 0.15f, bsz.width * 1.3f, bsz.height * 1.3f).containsPoint(local);
                if (inside != *hovered) {
                    *hovered = inside;
                    btn->stopActionByTag(7701);
                    auto* sAct = ScaleTo::create(0.08f, inside ? (baseScale * 1.22f) : baseScale);
                    sAct->setTag(7701);
                    btn->runAction(sAct);
                    if (inside) {
                        hoverLbl->setString(rName);
                        hoverBadge->setPosition(pos + Vec2(0.0f, 38.0f));
                        hoverBadge->setVisible(true);
                    } else {
                        hoverBadge->setVisible(false);
                    }
                }
            };
            btn->getEventDispatcher()->addEventListenerWithSceneGraphPriority(mListener, btn);
#else
            (void)rName;
            (void)hoverBadge;
            (void)hoverLbl;
#endif
        }
    }

    // Scroll camera directly to current floor so player immediately sees reachable rooms!
    const float currentFrac = std::clamp(1.0f - (static_cast<float>(run.currentFloor()) / 15.0f), 0.0f, 1.0f);
    scroll->jumpToPercentVertical(currentFrac * 100.0f);

    if (run.isMultiplayer()) {
        auto refreshVotes = [&run, voteOverlay, voteStatusLbl, voteRosterLbl, nodePos]() {
            if (!voteOverlay) return;
            voteOverlay->removeAllChildren();
            const auto& votes = run.mapVote().votes();
            const int req = run.requiredRoomReadyCount();
            const bool disagree = run.mapVote().hasDisagreement();
            if (voteStatusLbl) {
                if (disagree) {
                    voteStatusLbl->setString("意见分歧！请全员\n选择同一关卡 (" + std::to_string(votes.size()) + "/" + std::to_string(req) + ")");
                    voteStatusLbl->setColor(theme::kRedText);
                } else {
                    voteStatusLbl->setString("路线投票: " + std::to_string(votes.size()) + "/" + std::to_string(req) + "\n(需全员一致进入)");
                    voteStatusLbl->setColor(theme::kBlueText);
                }
            }
            if (voteRosterLbl) {
                std::string roster;
                for (const Player* p : run.partyPlayers()) {
                    if (!p) continue;
                    auto it = votes.find(p->uid.value());
                    std::string targetTxt = "未选择";
                    if (it != votes.end() && it->second.isValid()) {
                        if (const MapNode* mn = run.map().findNode(it->second)) {
                            targetTxt = roomTypeNameCn(mn->type);
                        }
                    }
                    if (!roster.empty()) roster += "\n";
                    roster += p->name() + ": " + targetTxt;
                }
                voteRosterLbl->setString(roster);
            }

            std::unordered_map<std::uint32_t, std::vector<const Player*>> votersByNode;
            for (const Player* p : run.partyPlayers()) {
                if (!p) continue;
                auto it = votes.find(p->uid.value());
                if (it != votes.end() && it->second.isValid()) {
                    votersByNode[it->second.value()].push_back(p);
                }
            }
            const PlayerId myId = run.localPlayerId();
            for (const auto& kv : votersByNode) {
                const MapNode* n = run.map().findNode(MapNodeId(kv.first));
                if (!n) continue;
                const auto& voters = kv.second;
                const Vec2 p = nodePos(*n) + Vec2(28.0f, 22.0f);
                auto* b = DrawNode::create();
                b->drawSolidCircle(p, 15.0f, 0.0f, 18,
                                   (static_cast<int>(voters.size()) >= req) ? Color4F(0.16f, 0.68f, 0.34f, 0.95f)
                                                                            : Color4F(0.14f, 0.56f, 0.96f, 0.95f));
                b->drawCircle(p, 15.0f, 0.0f, 18, false, Color4F(0.98f, 0.92f, 0.65f, 0.95f));
                voteOverlay->addChild(b, 0);
                auto* t = UiTheme::makeLabel(std::to_string(voters.size()) + "/" + std::to_string(req), 10.5f, Color3B::WHITE);
                t->setPosition(p);
                voteOverlay->addChild(t, 1);

                float chipY = nodePos(*n).y + 42.0f;
                for (const Player* vp : voters) {
                    const bool isMe = (vp->uid == myId);
                    auto* chip = UiTheme::makeLabel(vp->name(), 11.5f, isMe ? theme::kGoldText : theme::kGreenText);
                    chip->setPosition(Vec2(nodePos(*n).x, chipY));
                    voteOverlay->addChild(chip, 2);
                    chipY += 15.0f;
                }
            }
        };
        refreshVotes();
        if (run.phase() != RunPhase::PostCombatReward) {
            SceneNavigator::instance().setOnCoopStateUpdated([refreshVotes, hud]() {
                if (hud) hud->refresh();
                refreshVotes();
            });
        }
        auto lastVer = std::make_shared<std::uint64_t>(run.stateVersion());
        auto lastNotice = std::make_shared<std::uint64_t>(SceneNavigator::instance().coopNoticeSeq());
        auto exitTriggered = std::make_shared<bool>(false);
        auto* noticeLbl = UiTheme::makeLabel("", 13.0f, theme::kRedText, TextHAlignment::CENTER, 560.0f);
        noticeLbl->setPosition(Vec2(620.0f, 650.0f));
        addChild(noticeLbl, 21);
        schedule([this, &run, hud, refreshVotes, noticeLbl, lastVer, lastNotice, exitTriggered](float) {
            if (!run.isMultiplayer() || *exitTriggered || SceneNavigator::instance().isSceneTransitioning()) return;
            if (run.phase() != RunPhase::MapScreen && run.phase() != RunPhase::PostCombatReward) {
                *exitTriggered = true;
                unschedule("map_coop_dirty_sync");
                SceneNavigator::instance().enterCurrentRoom();
                return;
            }
            const std::uint64_t nseq = SceneNavigator::instance().coopNoticeSeq();
            if (nseq != *lastNotice) {
                *lastNotice = nseq;
                if (noticeLbl) noticeLbl->setString(SceneNavigator::instance().coopNoticeText());
            }
            if (run.stateVersion() != *lastVer) {
                *lastVer = run.stateVersion();
                if (hud) hud->refresh();
                if (run.phase() == RunPhase::PostCombatReward) {
                    if (auto* ov = dynamic_cast<RewardOverlay*>(getChildByName("modal_overlay"))) {
                        ov->refresh();
                    }
                } else {
                    refreshVotes();
                }
            }
        }, "map_coop_dirty_sync");
    }

    if (run.phase() == RunPhase::PostCombatReward) {
        auto* ov = RewardOverlay::create(
            run,
            [&run]() {
                run.completeNonCombatRoomAndOpenMap();
                SceneNavigator::instance().gotoMap();
            },
            [hud]() {
                if (hud) hud->refresh();
                SceneNavigator::instance().saveRun();
            });
        ov->setName("modal_overlay");
        addChild(ov, 50);
        if (run.isMultiplayer()) {
            SceneNavigator::instance().setOnCoopStateUpdated([hud, ov]() {
                if (hud) hud->refresh();
                if (ov) ov->refresh();
            });
        }
    }

    return true;
}

} // namespace spire
