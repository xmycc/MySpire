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
        auto* ov = DeckViewerOverlay::create("当前牌组", run.masterDeck());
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

    if (neow && !neow->choices.empty()) {
        const float bodyBottom = 546.0f - std::max(44.0f, body->getContentSize().height);
        const float topArea = bodyBottom - 18.0f;
        const float bottomArea = 96.0f;
        const int count = static_cast<int>(neow->choices.size());
        const float step = std::min(62.0f, std::max(48.0f, (topArea - bottomArea) / std::max(1, count)));
        const float btnH = std::min(50.0f, step - 8.0f);
        float y = topArea - btnH * 0.5f;
        for (const auto& ch : neow->choices) {
            auto* btn = UiTheme::makeButton(ch.label, Size(604.0f, btnH), [this, &run, hud, ch]() {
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
            addChild(btn, 4);
            y -= step;
        }
    }

    return true;
}

} // namespace spire
