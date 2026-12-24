#include "scenes/EventScene.h"
#include "core/model/EventModel.h"
#include "scenes/SceneNavigator.h"
#include "ui/CardAnimEffects.h"
#include "ui/DeckViewerOverlay.h"
#include "ui/TopHudBar.h"
#include "ui/UiTheme.h"

USING_NS_CC;

namespace spire {

Scene* EventScene::createScene() {
    return EventScene::create();
}

bool EventScene::init() {
    if (!Scene::init()) return false;

    auto& run = SceneNavigator::instance().run();

    auto* bg = UiTheme::makeSpriteOrFallback("images/bg/bg_event.png", Size(1280, 720), Color4B(14, 22, 34, 255));
    bg->setPosition(Vec2(640.0f, 360.0f));
    addChild(bg, 0);

    auto* hud = TopHudBar::create(run);
    hud->setOnDeckClicked([this, &run]() {
        addChild(DeckViewerOverlay::create("当前牌组", run.localDeck()), 30);
    });
    addChild(hud, 20);

    const EventDef* ev = run.activeEvent();
    const std::string titleStr = ev ? ev->title : "未知事件";
    const std::string bodyStr = ev ? ev->body : "前方的走廊寂静无声。";
    const std::string imgKey = (ev && !ev->image.empty()) ? ev->image : std::string("event_big_fish");

    auto* artFrame = UiTheme::makePanel(Size(392.0f, 392.0f));
    artFrame->setPosition(Vec2(245.0f, 355.0f));
    addChild(artFrame, 2);

    auto* artSprite = UiTheme::makeSpriteOrFallback("images/events/" + imgKey + ".png", Size(360.0f, 360.0f),
                                                    Color4B(24, 28, 42, 255));
    artSprite->setPosition(artFrame->getPosition());
    addChild(artSprite, 3);

    auto* panel = UiTheme::makePanel(Size(684.0f, 524.0f));
    panel->setPosition(Vec2(845.0f, 348.0f));
    addChild(panel, 2);

    auto* title = UiTheme::makeLabel(titleStr, 30.0f, theme::kGoldText);
    title->setDimensions(600.0f, 38.0f);
    title->setHorizontalAlignment(TextHAlignment::CENTER);
    title->setVerticalAlignment(TextVAlignment::CENTER);
    title->setOverflow(Label::Overflow::SHRINK);
    title->setPosition(Vec2(845.0f, 574.0f));
    addChild(title, 3);

    auto* body = UiTheme::makeLabel(bodyStr, 19.0f, theme::kCreamText, TextHAlignment::LEFT, 604.0f);
    body->setAnchorPoint(Vec2(0.5f, 1.0f));
    body->setPosition(Vec2(845.0f, 536.0f));
    addChild(body, 3);

    auto* choiceContainer = Node::create();
    addChild(choiceContainer, 4);

    auto* continueBtn = UiTheme::makeButton(run.isMultiplayer() ? "准备前进" : "继续前进", Size(270.0f, 50.0f), [&run]() {
        if (run.isMultiplayer()) {
            const bool cur = run.isPlayerRoomReady(run.localPlayerId());
            GameCommand cmd;
            cmd.type = CommandType::RoomReady;
            cmd.readyFlag = !cur;
            SceneNavigator::instance().submitGameCommand(cmd);
        } else {
            run.completeNonCombatRoomAndOpenMap();
            SceneNavigator::instance().gotoMap();
        }
    }, true, 19.0f);
    continueBtn->setPosition(Vec2(845.0f, 185.0f));
    continueBtn->setVisible(false);
    addChild(continueBtn, 5);

    auto showFinished = [&run, hud, body, choiceContainer, continueBtn](const std::string& summary) {
        hud->refresh();
        choiceContainer->removeAllChildren();
        body->setString(summary);
        continueBtn->setVisible(true);
        run.setEventResolved(true, summary);
        SceneNavigator::instance().saveRun();
    };

    std::function<void()> updateEventCoop;
    Label* coopRosterLbl = nullptr;
    if (run.isMultiplayer()) {
        coopRosterLbl = UiTheme::makeLabel("", 14.0f, theme::kCreamText, TextHAlignment::CENTER, 600.0f);
        coopRosterLbl->setPosition(Vec2(845.0f, 118.0f));
        addChild(coopRosterLbl, 5);

        updateEventCoop = [&run, hud, body, choiceContainer, continueBtn, coopRosterLbl]() {
            if (hud) hud->refresh();
            const PlayerId myId = run.localPlayerId();
            if (run.hasPlayerResolvedEvent(myId)) {
                choiceContainer->setVisible(false);
                const std::string& sum = run.eventSummaryForPlayer(myId);
                body->setString(sum.empty() ? "你已完成本次事件抉择，点击下方「准备前进」与队友同步继续。" : sum);
                continueBtn->setVisible(true);
                const bool meReady = run.isPlayerRoomReady(myId);
                const std::string prog = std::to_string(run.roomReadyCount()) + "/" + std::to_string(run.requiredRoomReadyCount());
                if (auto* lbl = dynamic_cast<Label*>(continueBtn->getChildByName("btn_label"))) {
                    lbl->setString(meReady ? ("等待队友 (" + prog + ") · 取消") : ("准备前进 (" + prog + ")"));
                }
            }
            if (coopRosterLbl) {
                std::string txt;
                for (const Player* p : run.partyPlayers()) {
                    if (!p) continue;
                    if (!txt.empty()) txt += "   ";
                    txt += p->name();
                    if (run.isPlayerRoomReady(p->uid)) txt += "[已准备]";
                    else if (run.hasPlayerResolvedEvent(p->uid)) txt += "[已抉择]";
                    else txt += "[选择中]";
                }
                coopRosterLbl->setString(txt);
            }
        };
        SceneNavigator::instance().setOnCoopStateUpdated(updateEventCoop);
        auto lastVer = std::make_shared<std::uint64_t>(run.stateVersion());
        auto lastNotice = std::make_shared<std::uint64_t>(SceneNavigator::instance().coopNoticeSeq());
        auto exitTriggered = std::make_shared<bool>(false);
        auto* noticeLbl = UiTheme::makeLabel("", 14.0f, theme::kRedText, TextHAlignment::CENTER, 600.0f);
        noticeLbl->setPosition(Vec2(845.0f, 146.0f));
        addChild(noticeLbl, 5);
        schedule([this, &run, updateEventCoop, noticeLbl, lastVer, lastNotice, exitTriggered](float) {
            if (!run.isMultiplayer() || *exitTriggered || SceneNavigator::instance().isSceneTransitioning()) return;
            if (run.phase() != RunPhase::EventRoom) {
                *exitTriggered = true;
                unschedule("event_coop_dirty_sync");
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
                updateEventCoop();
            }
        }, "event_coop_dirty_sync");
    }

    if (run.hasPlayerResolvedEvent(run.localPlayerId())) {
        const std::string& sum = run.eventSummaryForPlayer(run.localPlayerId());
        body->setString(sum.empty() ? "事件已完成，可以继续前进了。" : sum);
        continueBtn->setVisible(true);
    } else if (ev && !ev->choices.empty()) {
        const float bodyBottom = 536.0f - std::max(44.0f, body->getContentSize().height);
        const float topArea = bodyBottom - 20.0f;
        const float bottomArea = 108.0f;
        const int count = static_cast<int>(ev->choices.size());
        const float step = std::min(66.0f, std::max(50.0f, (topArea - bottomArea) / std::max(1, count)));
        const float btnH = std::min(54.0f, step - 10.0f);
        float y = topArea - btnH * 0.5f;
        for (const auto& ch : ev->choices) {
            const bool avail = EventModel::isChoiceAvailableForPlayer(run, run.localPlayerId(), ch);
            auto* btn = UiTheme::makeButton(ch.label, Size(604.0f, btnH), [this, &run, ch, showFinished]() {
                if (run.isMultiplayer()) {
                    if (run.hasPlayerResolvedEvent(run.localPlayerId())) return;
                    if (ch.effect.rfind("upgrade_card", 0) == 0) {
                        addChild(DeckViewerOverlay::create("选择一张卡牌升级", run.localDeck(), DeckViewerMode::PickToUpgrade,
                                                           [ch](CardInstanceId uid) {
                                                               GameCommand cmd;
                                                               cmd.type = CommandType::VoteEventChoice;
                                                               cmd.choiceId = ch.id;
                                                               cmd.cardUid = uid;
                                                               SceneNavigator::instance().submitGameCommand(cmd);
                                                           }), 35);
                    } else if (ch.effect.rfind("remove_card", 0) == 0 || ch.effect.rfind("pay_gold_remove", 0) == 0) {
                        addChild(DeckViewerOverlay::create("选择一张卡牌移除", run.localDeck(), DeckViewerMode::PickToRemove,
                                                           [ch](CardInstanceId uid) {
                                                               GameCommand cmd;
                                                               cmd.type = CommandType::VoteEventChoice;
                                                               cmd.choiceId = ch.id;
                                                               cmd.cardUid = uid;
                                                               SceneNavigator::instance().submitGameCommand(cmd);
                                                           }), 35);
                    } else if (ch.effect.rfind("transform_card", 0) == 0) {
                        addChild(DeckViewerOverlay::create("选择一张卡牌蜕变", run.localDeck(), DeckViewerMode::PickToTransform,
                                                           [ch](CardInstanceId uid) {
                                                               GameCommand cmd;
                                                               cmd.type = CommandType::VoteEventChoice;
                                                               cmd.choiceId = ch.id;
                                                               cmd.cardUid = uid;
                                                               SceneNavigator::instance().submitGameCommand(cmd);
                                                           }), 35);
                    } else {
                        GameCommand cmd;
                        cmd.type = CommandType::VoteEventChoice;
                        cmd.choiceId = ch.id;
                        SceneNavigator::instance().submitGameCommand(cmd);
                    }
                    return;
                }
                const auto res = EventModel::applyChoice(run, ch);
                if (!run.player().isAlive()) {
                    SceneNavigator::instance().gotoGameOver(false);
                    return;
                }
                if (res.needsCardSelectionForUpgrade) {
                    addChild(DeckViewerOverlay::create("选择一张卡牌升级", run.masterDeck(), DeckViewerMode::PickToUpgrade,
                                                       [this, &run, showFinished](CardInstanceId uid) {
                                                           const CardInstance* prev = run.findMasterDeckCard(uid);
                                                           CardInstance beforeCopy = prev ? *prev : CardInstance{};
                                                           if (run.upgradeCardInMasterDeck(uid)) {
                                                               const CardInstance* next = run.findMasterDeckCard(uid);
                                                               CardInstance afterCopy = next ? *next : beforeCopy;
                                                               showFinished("选中的卡牌已完成强化升级！");
                                                               if (prev) {
                                                                   CardAnimEffects::playCardUpgradeShowcase(
                                                                       this, {{beforeCopy, afterCopy}}, nullptr,
                                                                       SceneNavigator::instance().settings().fastMode);
                                                               }
                                                           }
                                                       }),
                             35);
                } else if (res.needsCardSelectionForRemove) {
                    addChild(DeckViewerOverlay::create("选择一张卡牌移除", run.masterDeck(), DeckViewerMode::PickToRemove,
                                                       [&run, showFinished](CardInstanceId uid) {
                                                           run.removeCardFromMasterDeck(uid);
                                                           showFinished("选中的卡牌已从牌组永久移除！");
                                                       }),
                             35);
                } else if (res.needsCardSelectionForTransform) {
                    addChild(DeckViewerOverlay::create("选择一张卡牌蜕变", run.masterDeck(), DeckViewerMode::PickToTransform,
                                                       [this, &run, showFinished](CardInstanceId uid) {
                                                           const CardInstance* prev = run.findMasterDeckCard(uid);
                                                           CardInstance beforeCopy = prev ? *prev : CardInstance{};
                                                           std::string newName;
                                                           if (run.transformCardInMasterDeck(uid, &newName)) {
                                                               const CardInstance* next = run.findMasterDeckCard(uid);
                                                               CardInstance afterCopy = next ? *next : beforeCopy;
                                                               showFinished("卡牌蜕变为了【" + newName + "】！");
                                                               if (prev) {
                                                                   CardAnimEffects::playCardTransformShowcase(
                                                                       this, beforeCopy, afterCopy, nullptr,
                                                                       SceneNavigator::instance().settings().fastMode);
                                                               }
                                                           }
                                                       }),
                             35);
                } else {
                    showFinished(res.summaryText);
                    if (!res.cardChanges.empty()) {
                        std::vector<CardShowcasePair> pairs;
                        pairs.reserve(res.cardChanges.size());
                        for (const auto& cc : res.cardChanges) {
                            pairs.push_back(CardShowcasePair{cc.before, cc.after});
                        }
                        CardAnimEffects::playCardUpgradeShowcase(
                            this, pairs, nullptr, SceneNavigator::instance().settings().fastMode);
                    }
                }
            }, avail, 17.5f);
            btn->setPosition(Vec2(845.0f, y));
            btn->setEnabled(avail);
            if (!avail) btn->setOpacity(120);
            choiceContainer->addChild(btn);
            y -= step;
        }
    } else {
        continueBtn->setVisible(true);
    }

    if (updateEventCoop) {
        updateEventCoop();
    }

    return true;
}

} // namespace spire
