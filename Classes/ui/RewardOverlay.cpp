#include "ui/RewardOverlay.h"
#include "core/model/ContentDatabase.h"
#include "scenes/SceneNavigator.h"
#include "ui/CardNode.h"
#include "ui/UiTheme.h"

USING_NS_CC;

namespace spire {

RewardOverlay* RewardOverlay::create(RunState& run,
                                     std::function<void()> onProceed,
                                     std::function<void()> onRewardClaimed) {
    auto* ov = new (std::nothrow) RewardOverlay();
    if (ov && ov->init(run, std::move(onProceed), std::move(onRewardClaimed))) {
        ov->autorelease();
        return ov;
    }
    delete ov;
    return nullptr;
}

bool RewardOverlay::init(RunState& run, std::function<void()> onProceed, std::function<void()> onRewardClaimed) {
    if (!Node::init()) return false;
    run_ = &run;
    onProceed_ = std::move(onProceed);
    onRewardClaimed_ = std::move(onRewardClaimed);
    setContentSize(Size(theme::kDesignW, theme::kDesignH));

    auto* bg = LayerColor::create(Color4B(8, 10, 16, 210), theme::kDesignW, theme::kDesignH);
    addChild(bg, 0);

    auto listener = EventListenerTouchOneByOne::create();
    listener->setSwallowTouches(true);
    listener->onTouchBegan = [](Touch*, Event*) { return true; };
    _eventDispatcher->addEventListenerWithSceneGraphPriority(listener, bg);
    UiTheme::blockMouseWheelPropagation(bg);

    auto* panel = UiTheme::makePanel(Size(560.0f, 480.0f));
    panel->setPosition(Vec2(theme::kDesignW * 0.5f, theme::kDesignH * 0.5f + 16.0f));
    addChild(panel, 1);

    auto* title = UiTheme::makeLabel(run.isMultiplayer() ? "联机战利品 (各自领取)" : "战利品", 30.0f, theme::kGoldText);
    title->setPosition(Vec2(theme::kDesignW * 0.5f, 578.0f));
    addChild(title, 2);

    contentNode_ = Node::create();
    addChild(contentNode_, 3);

    pickerNode_ = Node::create();
    pickerNode_->setVisible(false);
    addChild(pickerNode_, 10);

    const std::string proceedTitle = run.isPendingActTransition()
                                         ? (run.currentAct() == 1 ? "前往第二幕 · 城市" : "前往第三幕 · 终幕")
                                         : "继续前进";
    auto* nextBtn = UiTheme::makeButton(proceedTitle, Size(290.0f, 50.0f), [this]() {
        if (run_->isMultiplayer()) {
            const bool curReady = run_->isPlayerRoomReady(run_->localPlayerId());
            GameCommand cmd;
            cmd.type = CommandType::RoomReady;
            cmd.readyFlag = !curReady;
            SceneNavigator::instance().submitGameCommand(cmd);
        } else if (onProceed_) {
            onProceed_();
        }
    }, true, 18.5f);
    nextBtn->setPosition(Vec2(theme::kDesignW * 0.5f, 110.0f));
    addChild(nextBtn, 4);
    nextBtnLabel_ = dynamic_cast<Label*>(nextBtn->getChildByName("btn_label"));

    if (run.isMultiplayer()) {
        auto* roster = UiTheme::makeLabel("", 13.5f, theme::kCreamText, TextHAlignment::CENTER, 520.0f);
        roster->setName("coop_ready_roster");
        roster->setPosition(Vec2(theme::kDesignW * 0.5f, 154.0f));
        addChild(roster, 4);
    }

    refresh();
    return true;
}

void RewardOverlay::refresh() {
    if (!run_) return;
    if (nextBtnLabel_) {
        if (run_->isMultiplayer()) {
            const bool meReady = run_->isPlayerRoomReady(run_->localPlayerId());
            const std::string prog = std::to_string(run_->roomReadyCount()) + "/" + std::to_string(run_->requiredRoomReadyCount());
            nextBtnLabel_->setString(meReady ? ("等待队友 (" + prog + ") · 取消") : ("准备前进 (" + prog + ")"));
            if (auto* roster = dynamic_cast<Label*>(getChildByName("coop_ready_roster"))) {
                std::string txt;
                for (const Player* p : run_->partyPlayers()) {
                    if (!p) continue;
                    if (!txt.empty()) txt += "   ";
                    txt += p->name() + (run_->isPlayerRoomReady(p->uid) ? " [✓已准备]" : " [领取中]");
                }
                roster->setString(txt);
            }
        } else {
            nextBtnLabel_->setString(run_->isPendingActTransition()
                                         ? (run_->currentAct() == 1 ? "前往第二幕 · 城市" : "前往第三幕 · 终幕")
                                         : "继续前进");
        }
    }
    rebuildList();
}

void RewardOverlay::rebuildList() {
    contentNode_->removeAllChildren();
    const PlayerId myId = run_->localPlayerId();
    auto& rw = run_->pendingRewardsForPlayer(myId);
    float y = 500.0f;

    if (!run_->hasClaimedReward(myId, 0) && rw.gold > 0) {
        auto* btn = UiTheme::makeButton("金币 +" + std::to_string(rw.gold), Size(380.0f, 54.0f), [this]() {
            if (run_->isMultiplayer()) {
                GameCommand cmd;
                cmd.type = CommandType::ClaimReward;
                cmd.choiceId = "gold";
                SceneNavigator::instance().submitGameCommand(cmd);
            } else {
                auto& r = run_->pendingRewards();
                run_->player().gold += r.gold;
                r.goldClaimed = true;
                if (onRewardClaimed_) onRewardClaimed_();
                rebuildList();
            }
        }, false, 20.0f);
        btn->setPosition(Vec2(theme::kDesignW * 0.5f, y));
        contentNode_->addChild(btn);
        y -= 72.0f;
    }

    if (!run_->hasClaimedReward(myId, 1) && !rw.relicId.empty()) {
        const auto* rdef = ContentDatabase::instance().findRelic(rw.relicId);
        const std::string label = "遗物：" + (rdef ? rdef->name : rw.relicId);
        auto* btn = UiTheme::makeButton(label, Size(380.0f, 54.0f), [this]() {
            if (run_->isMultiplayer()) {
                GameCommand cmd;
                cmd.type = CommandType::ClaimReward;
                cmd.choiceId = "relic";
                SceneNavigator::instance().submitGameCommand(cmd);
            } else {
                auto& r = run_->pendingRewards();
                run_->grantRelic(r.relicId);
                r.relicClaimed = true;
                if (onRewardClaimed_) onRewardClaimed_();
                rebuildList();
            }
        }, true, 20.0f);
        btn->setPosition(Vec2(theme::kDesignW * 0.5f, y));
        contentNode_->addChild(btn);
        y -= 72.0f;
    }

    if (!run_->hasClaimedReward(myId, 2) && !rw.extraRelicId.empty()) {
        const auto* rdef = ContentDatabase::instance().findRelic(rw.extraRelicId);
        const std::string label = "黑星遗物：" + (rdef ? rdef->name : rw.extraRelicId);
        auto* btn = UiTheme::makeButton(label, Size(380.0f, 54.0f), [this]() {
            if (run_->isMultiplayer()) {
                GameCommand cmd;
                cmd.type = CommandType::ClaimReward;
                cmd.choiceId = "extra_relic";
                SceneNavigator::instance().submitGameCommand(cmd);
            } else {
                auto& r = run_->pendingRewards();
                run_->grantRelic(r.extraRelicId);
                r.extraRelicClaimed = true;
                if (onRewardClaimed_) onRewardClaimed_();
                rebuildList();
            }
        }, true, 20.0f);
        btn->setPosition(Vec2(theme::kDesignW * 0.5f, y));
        contentNode_->addChild(btn);
        y -= 72.0f;
    }

    if (!run_->hasClaimedReward(myId, 3) && !rw.potionId.empty()) {
        const auto* pdef = ContentDatabase::instance().findPotion(rw.potionId);
        const std::string label = "药水：" + (pdef ? pdef->name : rw.potionId);
        auto* btn = UiTheme::makeButton(label, Size(380.0f, 54.0f), [this]() {
            if (run_->isMultiplayer()) {
                GameCommand cmd;
                cmd.type = CommandType::ClaimReward;
                cmd.choiceId = "potion";
                SceneNavigator::instance().submitGameCommand(cmd);
            } else {
                auto& r = run_->pendingRewards();
                if (run_->grantPotion(r.potionId)) {
                    r.potionClaimed = true;
                    if (onRewardClaimed_) onRewardClaimed_();
                    rebuildList();
                }
            }
        }, false, 20.0f);
        btn->setPosition(Vec2(theme::kDesignW * 0.5f, y));
        contentNode_->addChild(btn);
        y -= 72.0f;
    }

    if (!run_->hasClaimedReward(myId, 4) && !rw.cardChoices.empty()) {
        auto* btn = UiTheme::makeButton("将一张卡牌加入牌组 (3选1)", Size(380.0f, 54.0f), [this]() {
            showCardPicker();
        }, true, 20.0f);
        btn->setPosition(Vec2(theme::kDesignW * 0.5f, y));
        contentNode_->addChild(btn);
    }
}

void RewardOverlay::showCardPicker() {
    pickerNode_->removeAllChildren();
    pickerNode_->setVisible(true);

    auto* shade = LayerColor::create(Color4B(6, 8, 12, 236), theme::kDesignW, theme::kDesignH);
    pickerNode_->addChild(shade, 0);

    auto* hdr = UiTheme::makeLabel("选择一张牌加入你的牌组", 30.0f, theme::kGoldText);
    hdr->setPosition(Vec2(theme::kDesignW * 0.5f, 610.0f));
    pickerNode_->addChild(hdr, 2);

    const auto& choices = run_->pendingRewardsForPlayer(run_->localPlayerId()).cardChoices;
    const float spacing = 290.0f;
    const float startX = theme::kDesignW * 0.5f - (choices.size() - 1) * 0.5f * spacing;

    for (int i = 0; i < static_cast<int>(choices.size()); ++i) {
        const float x = startX + i * spacing;
        const auto& card = choices[static_cast<std::size_t>(i)];
        auto* cn = CardNode::create(card, -1, -1, true);
        cn->setPosition(Vec2(x, 370.0f));
        cn->setScale(0.95f);
        pickerNode_->addChild(cn, 2);

        auto* pick = ui::Button::create();
        pick->setScale9Enabled(true);
        pick->setContentSize(Size(CardNode::kCardWidth * 0.95f, CardNode::kCardHeight * 0.95f));
        pick->setPosition(Vec2(x, 370.0f));
        pick->addClickEventListener([this, card, i](Ref*) {
            if (run_->isMultiplayer()) {
                GameCommand cmd;
                cmd.type = CommandType::ClaimReward;
                cmd.choiceId = "card";
                cmd.slotIndex = i;
                SceneNavigator::instance().submitGameCommand(cmd);
                pickerNode_->setVisible(false);
            } else {
                run_->addCardToMasterDeck(card.defId, card.upgraded);
                run_->pendingRewards().cardClaimed = true;
                pickerNode_->setVisible(false);
                if (onRewardClaimed_) onRewardClaimed_();
                rebuildList();
            }
        });
        pickerNode_->addChild(pick, 3);
    }

    auto* skipBtn = UiTheme::makeButton("跳过", Size(160.0f, 46.0f), [this]() {
        pickerNode_->setVisible(false);
    }, false, 20.0f);
    skipBtn->setPosition(Vec2(theme::kDesignW * 0.5f, 110.0f));
    pickerNode_->addChild(skipBtn, 3);
}

} // namespace spire
