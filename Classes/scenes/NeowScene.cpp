#include "scenes/NeowScene.h"
#include "core/model/EventModel.h"
#include "scenes/SceneNavigator.h"
#include "ui/CardAnimEffects.h"
#include "ui/DeckViewerOverlay.h"
#include "ui/TopHudBar.h"
#include "ui/UiTheme.h"

USING_NS_CC;

namespace spire {

Scene* NeowScene::createScene() {
    return NeowScene::create();
}

bool NeowScene::init() {
    if (!Scene::init()) return false;

    auto& run = SceneNavigator::instance().run();

    auto* bg = UiTheme::makeSpriteOrFallback("images/bg/bg_event.png", Size(1280, 720), Color4B(12, 20, 32, 255));
    bg->setPosition(Vec2(640.0f, 360.0f));
    addChild(bg, 0);

    auto* hud = TopHudBar::create(run);
    hud->setOnDeckClicked([this, &run]() {
        auto* ov = DeckViewerOverlay::create("当前牌组", run.localDeck());
        ov->setName("modal_overlay");
        addChild(ov, 30);
    });
    addChild(hud, 15);

    const EventDef* neow = run.activeEvent();
    const std::string titleStr = neow ? neow->title : "涅奥的赐福";
    const std::string bodyStr = neow ? neow->body : "选择你的起始赐福。";
    const std::string imgKey = (neow && !neow->image.empty()) ? neow->image : std::string("event_neow");

    auto* artFrame = UiTheme::makePanel(Size(392.0f, 392.0f));
    artFrame->setPosition(Vec2(245.0f, 355.0f));
    addChild(artFrame, 2);

    auto* artSprite = UiTheme::makeSpriteOrFallback("images/events/" + imgKey + ".png", Size(360.0f, 360.0f),
                                                    Color4B(20, 26, 40, 255));
    artSprite->setPosition(artFrame->getPosition());
    addChild(artSprite, 3);

    auto* panel = UiTheme::makePanel(Size(684.0f, 544.0f));
    panel->setPosition(Vec2(845.0f, 344.0f));
    addChild(panel, 2);

    auto* title = UiTheme::makeLabel(titleStr, 30.0f, theme::kGoldText);
    title->setDimensions(600.0f, 38.0f);
    title->setHorizontalAlignment(TextHAlignment::CENTER);
    title->setVerticalAlignment(TextVAlignment::CENTER);
    title->setOverflow(Label::Overflow::SHRINK);
    title->setPosition(Vec2(845.0f, 580.0f));
    addChild(title, 3);

    auto* body = UiTheme::makeLabel(bodyStr, 18.5f, theme::kCreamText, TextHAlignment::LEFT, 604.0f);
    body->setAnchorPoint(Vec2(0.5f, 1.0f));
    body->setPosition(Vec2(845.0f, 546.0f));
    addChild(body, 3);

    auto* choiceContainer = Node::create();
    addChild(choiceContainer, 4);

    auto* waitLabel = UiTheme::makeLabel("", 18.0f, theme::kGreenText, TextHAlignment::CENTER, 600.0f);
    waitLabel->setPosition(Vec2(845.0f, 240.0f));
    waitLabel->setVisible(false);
    addChild(waitLabel, 4);

    Label* coopRosterLbl = nullptr;
    Label* coopNoticeLbl = nullptr;
    if (run.isMultiplayer()) {
        coopRosterLbl = UiTheme::makeLabel("", 14.0f, theme::kCreamText, TextHAlignment::CENTER, 610.0f);
        coopRosterLbl->setPosition(Vec2(845.0f, 102.0f));
        addChild(coopRosterLbl, 5);

        coopNoticeLbl = UiTheme::makeLabel("", 14.0f, theme::kRedText, TextHAlignment::CENTER, 610.0f);
        coopNoticeLbl->setPosition(Vec2(845.0f, 134.0f));
        addChild(coopNoticeLbl, 5);
    }

    auto refreshCoop = [&run, hud, choiceContainer, waitLabel, coopRosterLbl]() {
        if (hud) hud->refresh();
        if (!run.isMultiplayer()) return;
        const bool chosen = run.hasPlayerResolvedEvent(run.localPlayerId());
        if (chosen) {
            choiceContainer->setVisible(false);
            waitLabel->setVisible(true);
            const std::string& sum = run.eventSummaryForPlayer(run.localPlayerId());
            std::string txt = sum.empty() ? "已选择赐福！" : sum;
            txt += "\n等待队友完成 (" + std::to_string(run.roomReadyCount()) + "/" +
                   std::to_string(run.requiredRoomReadyCount()) + ")...";
            waitLabel->setString(txt);
        }
        if (coopRosterLbl) {
            std::string roster;
            for (const Player* p : run.partyPlayers()) {
                if (!p) continue;
                if (!roster.empty()) roster += "   |   ";
                const bool done = run.hasPlayerResolvedEvent(p->uid) || run.isPlayerRoomReady(p->uid);
                roster += p->name() + (done ? " [已选]" : " [选择中]");
            }
            coopRosterLbl->setString(roster);
        }
    };

    if (run.isMultiplayer()) {
        SceneNavigator::instance().setOnCoopStateUpdated(refreshCoop);
        auto lastVer = std::make_shared<std::uint64_t>(run.stateVersion());
        auto lastNotice = std::make_shared<std::uint64_t>(SceneNavigator::instance().coopNoticeSeq());
        auto exitTriggered = std::make_shared<bool>(false);
        schedule([this, &run, refreshCoop, coopNoticeLbl, lastVer, lastNotice, exitTriggered](float) {
            if (!run.isMultiplayer() || *exitTriggered || SceneNavigator::instance().isSceneTransitioning()) return;
            if (run.phase() != RunPhase::NeowBlessing) {
                *exitTriggered = true;
                unschedule("neow_coop_dirty_sync");
                SceneNavigator::instance().enterCurrentRoom();
                return;
            }
            const std::uint64_t nseq = SceneNavigator::instance().coopNoticeSeq();
            if (nseq != *lastNotice) {
                *lastNotice = nseq;
                if (coopNoticeLbl) coopNoticeLbl->setString(SceneNavigator::instance().coopNoticeText());
            }
            if (run.stateVersion() != *lastVer) {
                *lastVer = run.stateVersion();
                refreshCoop();
            }
        }, "neow_coop_dirty_sync");
    }

    if (neow && !neow->choices.empty()) {
        const float bodyBottom = 546.0f - std::max(44.0f, body->getContentSize().height);
        const float topArea = bodyBottom - 18.0f;
        const float bottomArea = run.isMultiplayer() ? 156.0f : 96.0f;
        const int count = static_cast<int>(neow->choices.size());
        const float step = std::min(62.0f, std::max(48.0f, (topArea - bottomArea) / std::max(1, count)));
        const float btnH = std::min(50.0f, step - 8.0f);
        float y = topArea - btnH * 0.5f;
        for (const auto& ch : neow->choices) {
            auto* btn = UiTheme::makeButton(ch.label, Size(604.0f, btnH), [this, &run, hud, ch, refreshCoop]() {
                if (run.isMultiplayer()) {
                    if (ch.effect.rfind("upgrade_card", 0) == 0) {
                        auto* ov = DeckViewerOverlay::create(
                            "选择一张牌进行升级",
                            run.localDeck(),
                            DeckViewerMode::PickToUpgrade,
                            [ch](CardInstanceId uid) {
                                GameCommand cmd;
                                cmd.type = CommandType::CompleteNeow;
                                cmd.choiceId = ch.id;
                                cmd.cardUid = uid;
                                SceneNavigator::instance().submitGameCommand(cmd);
                            });
                        addChild(ov, 35);
                    } else if (ch.effect.rfind("remove_card", 0) == 0 || ch.effect.rfind("pay_gold_remove", 0) == 0) {
                        auto* ov = DeckViewerOverlay::create(
                            "选择一张牌进行移除",
                            run.localDeck(),
                            DeckViewerMode::PickToRemove,
                            [ch](CardInstanceId uid) {
                                GameCommand cmd;
                                cmd.type = CommandType::CompleteNeow;
                                cmd.choiceId = ch.id;
                                cmd.cardUid = uid;
                                SceneNavigator::instance().submitGameCommand(cmd);
                            });
                        addChild(ov, 35);
                    } else if (ch.effect.rfind("transform_card", 0) == 0) {
                        auto* ov = DeckViewerOverlay::create(
                            "选择一张牌进行蜕变",
                            run.localDeck(),
                            DeckViewerMode::PickToTransform,
                            [ch](CardInstanceId uid) {
                                GameCommand cmd;
                                cmd.type = CommandType::CompleteNeow;
                                cmd.choiceId = ch.id;
                                cmd.cardUid = uid;
                                SceneNavigator::instance().submitGameCommand(cmd);
                            });
                        addChild(ov, 35);
                    } else {
                        GameCommand cmd;
                        cmd.type = CommandType::CompleteNeow;
                        cmd.choiceId = ch.id;
                        SceneNavigator::instance().submitGameCommand(cmd);
                    }
                    refreshCoop();
                    return;
                }

                const auto res = EventModel::applyChoice(run, ch);
                hud->refresh();
                if (res.needsCardSelectionForUpgrade) {
                    auto* ov = DeckViewerOverlay::create(
                        "选择一张牌进行升级",
                        run.masterDeck(),
                        DeckViewerMode::PickToUpgrade,
                        [this, &run, hud](CardInstanceId uid) {
                            const CardInstance* prev = run.findMasterDeckCard(uid);
                            CardInstance beforeCopy = prev ? *prev : CardInstance{};
                            run.upgradeCardInMasterDeck(uid);
                            const CardInstance* next = run.findMasterDeckCard(uid);
                            CardInstance afterCopy = next ? *next : beforeCopy;
                            hud->refresh();
                            if (prev) {
                                CardAnimEffects::playCardUpgradeShowcase(
                                    this,
                                    {{beforeCopy, afterCopy}},
                                    [&run]() {
                                        run.completeNeowAndOpenMap();
                                        SceneNavigator::instance().gotoMap();
                                    },
                                    SceneNavigator::instance().settings().fastMode);
                            } else {
                                run.completeNeowAndOpenMap();
                                SceneNavigator::instance().gotoMap();
                            }
                        });
                    addChild(ov, 35);
                } else {
                    run.completeNeowAndOpenMap();
                    SceneNavigator::instance().gotoMap();
                }
            }, true, 17.5f);
            btn->setPosition(Vec2(845.0f, y));
            choiceContainer->addChild(btn);
            y -= step;
        }
    }

    refreshCoop();
    return true;
}

} // namespace spire
