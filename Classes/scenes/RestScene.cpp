#include "scenes/RestScene.h"
#include "scenes/SceneNavigator.h"
#include "ui/CardAnimEffects.h"
#include "ui/DeckViewerOverlay.h"
#include "ui/TopHudBar.h"
#include "ui/UiTheme.h"

USING_NS_CC;

namespace spire {

Scene* RestScene::createScene() {
    return RestScene::create();
}

bool RestScene::init() {
    if (!Scene::init()) return false;

    auto& run = SceneNavigator::instance().run();

    auto* bg = UiTheme::makeSpriteOrFallback("images/bg/bg_campfire.png", Size(1280, 720), Color4B(28, 18, 16, 255));
    bg->setPosition(Vec2(640.0f, 360.0f));
    addChild(bg, 0);

    hud_ = TopHudBar::create(run);
    hud_->setOnDeckClicked([this]() {
        addChild(DeckViewerOverlay::create("当前牌组", SceneNavigator::instance().run().masterDeck()), 30);
    });
    addChild(hud_, 20);

    auto* title = UiTheme::makeLabel("篝火营地", 36.0f, theme::kGoldText);
    title->setPosition(Vec2(640.0f, 595.0f));
    addChild(title, 2);

    const bool alreadyDone = run.isRestActionTaken();
    actionTaken_ = alreadyDone;

    statusLbl_ = UiTheme::makeLabel(
        alreadyDone ? "你已完成休整，随时可以继续前进。" : "在温暖的火光旁休整或锻造卡牌",
        20.0f,
        theme::kCreamText);
    statusLbl_->setPosition(Vec2(640.0f, 545.0f));
    addChild(statusLbl_, 2);

    const int healAmt = run.restHealAmount();
    restBtn_ = UiTheme::makeButton("休息 (回复 " + std::to_string(healAmt) + " 生命)", Size(290.0f, 58.0f), nullptr, true, 20.0f);
    smithBtn_ = UiTheme::makeButton("锻造 (升级 1 张卡牌)", Size(290.0f, 58.0f), nullptr, false, 20.0f);
    proceedBtn_ = UiTheme::makeButton("继续前进", Size(220.0f, 50.0f), []() {
        auto& r = SceneNavigator::instance().run();
        r.completeNonCombatRoomAndOpenMap();
        SceneNavigator::instance().gotoMap();
    }, true, 20.0f);
    proceedBtn_->setPosition(Vec2(640.0f, 118.0f));
    proceedBtn_->setVisible(alreadyDone);
    addChild(proceedBtn_, 4);

    restBtn_->setPosition(Vec2(455.0f, 440.0f));
    restBtn_->setEnabled(!alreadyDone);
    if (alreadyDone) restBtn_->setOpacity(130);
    restBtn_->addClickEventListener([this, healAmt](Ref*) {
        if (actionTaken_) return;
        SceneNavigator::instance().run().applyRestHeal();
        markDoneUi("你安稳地休息了一会儿，回复了 " + std::to_string(healAmt) + " 点生命！");
    });
    addChild(restBtn_, 4);

    smithBtn_->setPosition(Vec2(825.0f, 440.0f));
    smithBtn_->setEnabled(!alreadyDone);
    if (alreadyDone) smithBtn_->setOpacity(130);
    smithBtn_->addClickEventListener([this](Ref*) {
        if (actionTaken_) return;
        auto* ov = DeckViewerOverlay::create(
            "选择一张卡牌进行锻造升级",
            SceneNavigator::instance().run().masterDeck(),
            DeckViewerMode::PickToUpgrade,
            [this](CardInstanceId uid) {
                if (actionTaken_) return;
                auto& r = SceneNavigator::instance().run();
                const CardInstance* beforePtr = r.findMasterDeckCard(uid);
                CardInstance beforeCopy = beforePtr ? *beforePtr : CardInstance{};
                if (r.upgradeCardInMasterDeck(uid)) {
                    const CardInstance* afterPtr = r.findMasterDeckCard(uid);
                    CardInstance afterCopy = afterPtr ? *afterPtr : beforeCopy;
                    markDoneUi("铁锤落下，卡牌已完成强化升级！");
                    if (beforePtr) {
                        CardAnimEffects::playCardUpgradeShowcase(
                            this, {{beforeCopy, afterCopy}}, nullptr, SceneNavigator::instance().settings().fastMode);
                    }
                }
            });
        ov->setName("modal_overlay");
        addChild(ov, 35);
    });
    addChild(smithBtn_, 4);

    return true;
}

void RestScene::markDoneUi(const std::string& msg) {
    actionTaken_ = true;
    auto& run = SceneNavigator::instance().run();
    run.setRestActionTaken(true);
    if (hud_) hud_->refresh();
    if (statusLbl_) statusLbl_->setString(msg);
    if (restBtn_) {
        restBtn_->setEnabled(false);
        restBtn_->setOpacity(130);
    }
    if (smithBtn_) {
        smithBtn_->setEnabled(false);
        smithBtn_->setOpacity(130);
    }
    if (proceedBtn_) {
        proceedBtn_->setVisible(true);
    }
    SceneNavigator::instance().saveRun();
}

} // namespace spire
