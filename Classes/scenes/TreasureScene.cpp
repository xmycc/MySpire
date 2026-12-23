#include "scenes/TreasureScene.h"
#include "scenes/SceneNavigator.h"
#include "ui/DeckViewerOverlay.h"
#include "ui/RewardOverlay.h"
#include "ui/TopHudBar.h"
#include "ui/UiTheme.h"

USING_NS_CC;

namespace spire {

Scene* TreasureScene::createScene() {
    return TreasureScene::create();
}

bool TreasureScene::init() {
    if (!Scene::init()) return false;

    auto& run = SceneNavigator::instance().run();

    auto* bg = UiTheme::makeSpriteOrFallback("images/bg/bg_combat.png", Size(1280, 720), Color4B(20, 22, 32, 255));
    bg->setPosition(Vec2(640.0f, 360.0f));
    addChild(bg, 0);

    auto* hud = TopHudBar::create(run);
    hud->setOnDeckClicked([this, &run]() {
        addChild(DeckViewerOverlay::create("当前牌组", run.localDeck()), 30);
    });
    addChild(hud, 20);

    auto* title = UiTheme::makeLabel("古代宝箱", 36.0f, theme::kGoldText);
    title->setPosition(Vec2(640.0f, 575.0f));
    addChild(title, 2);

    opened_ = run.isTreasureOpened();
    const std::string initialChest = opened_ ? "images/ui/chest_open.png" : "images/ui/chest_closed.png";
    auto* chestBtn = ui::Button::create(initialChest, initialChest);
    chestBtn->setPosition(Vec2(640.0f, 340.0f));
    chestBtn->setScale(1.3f);
    addChild(chestBtn, 3);

    auto* hint = UiTheme::makeLabel("点击宝箱开启宝藏", 20.0f, theme::kCreamText);
    hint->setPosition(Vec2(640.0f, 185.0f));
    hint->setVisible(!opened_);
    addChild(hint, 3);

    auto openRewardModal = [this, &run, hud]() {
        if (auto* old = getChildByName("modal_overlay")) old->removeFromParent();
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
        addChild(ov, 40);
        if (run.isMultiplayer()) {
            SceneNavigator::instance().setOnCoopStateUpdated([ov, hud]() {
                if (hud) hud->refresh();
                if (ov) ov->refresh();
            });
        }
    };

    if (opened_) {
        openRewardModal();
    }

    chestBtn->addClickEventListener([this, &run, hud, chestBtn, hint, openRewardModal](Ref*) {
        if (opened_) return;
        opened_ = true;
        run.setTreasureOpened(true);
        chestBtn->loadTextures("images/ui/chest_open.png", "images/ui/chest_open.png");
        hint->setVisible(false);
        SceneNavigator::instance().saveRun();
        openRewardModal();
        hud->refresh();
    });

    return true;
}

} // namespace spire
