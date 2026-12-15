#include "ui/DeckViewerOverlay.h"
#include "ui/CardNode.h"
#include "ui/UiTheme.h"
#include "ui/CocosGUI.h"
#include <algorithm>
#include <memory>
#include <unordered_map>

USING_NS_CC;

namespace spire {

DeckViewerOverlay* DeckViewerOverlay::create(const std::string& title,
                                             const std::vector<CardInstance>& cards,
                                             DeckViewerMode mode,
                                             std::function<void(CardInstanceId)> onPick,
                                             std::function<void()> onClose) {
    auto* ov = new (std::nothrow) DeckViewerOverlay();
    if (ov && ov->init(title, cards, mode, std::move(onPick), std::move(onClose))) {
        ov->autorelease();
        return ov;
    }
    delete ov;
    return nullptr;
}

bool DeckViewerOverlay::init(const std::string& title,
                             const std::vector<CardInstance>& cards,
                             DeckViewerMode mode,
                             std::function<void(CardInstanceId)> onPick,
                             std::function<void()> onClose) {
    if (!Node::init()) return false;
    setContentSize(Size(theme::kDesignW, theme::kDesignH));

    // Modal blocker layer
    auto* blocker = LayerColor::create(Color4B(8, 10, 16, 224), theme::kDesignW, theme::kDesignH);
    addChild(blocker, 0);

    auto listener = EventListenerTouchOneByOne::create();
    listener->setSwallowTouches(true);
    listener->onTouchBegan = [](Touch*, Event*) { return true; };
    _eventDispatcher->addEventListenerWithSceneGraphPriority(listener, blocker);
    UiTheme::blockMouseWheelPropagation(blocker);

    auto* titleLbl = UiTheme::makeLabel(title, 30.0f, theme::kGoldText);
    titleLbl->setPosition(Vec2(theme::kDesignW * 0.5f, theme::kDesignH - 46.0f));
    addChild(titleLbl, 2);

    std::vector<CardInstance> shown;
    for (const auto& c : cards) {
        if (mode == DeckViewerMode::PickToUpgrade && !c.canUpgrade()) continue;
        shown.push_back(c);
    }

    auto* scroll = ui::ScrollView::create();
    scroll->setContentSize(Size(1080.0f, 540.0f));
    scroll->setPosition(Vec2(100.0f, 88.0f));
    scroll->setDirection(ui::ScrollView::Direction::VERTICAL);
    scroll->setBounceEnabled(true);
    UiTheme::enableMouseWheelScroll(scroll, 125.0f, true);
    addChild(scroll, 2);

    const int cols = 4;
    const float cardScale = 0.78f;
    const float cellW = 250.0f;
    const float cellH = 295.0f;
    const int rows = std::max(1, (static_cast<int>(shown.size()) + cols - 1) / cols);
    const float innerH = std::max(540.0f, rows * cellH + 30.0f);
    scroll->setInnerContainerSize(Size(1080.0f, innerH));

    for (int i = 0; i < static_cast<int>(shown.size()); ++i) {
        const auto& card = shown[static_cast<std::size_t>(i)];
        const int r = i / cols;
        const int col = i % cols;
        const float x = 160.0f + col * cellW;
        const float y = innerH - 165.0f - r * cellH;

        auto* cn = CardNode::create(card, -1, -1, mode != DeckViewerMode::ViewOnly);
        cn->setScale(cardScale);
        cn->setPosition(Vec2(x, y));
        scroll->addChild(cn, 1);

        if (mode != DeckViewerMode::ViewOnly) {
            auto* pickBtn = ui::Button::create();
            pickBtn->setScale9Enabled(true);
            pickBtn->setContentSize(Size(CardNode::kCardWidth * cardScale, CardNode::kCardHeight * cardScale));
            pickBtn->setPosition(Vec2(x, y));
            const CardInstanceId uid = card.uid;
            pickBtn->addClickEventListener([this, uid, onPick](Ref*) {
                auto cb = onPick;
                removeFromParent();
                if (cb) cb(uid);
            });
            scroll->addChild(pickBtn, 2);
        }
    }

    if (shown.empty()) {
        auto* emptyLbl = UiTheme::makeLabel("没有符合条件的卡牌", 24.0f, theme::kMutedText);
        emptyLbl->setPosition(Vec2(540.0f, 270.0f));
        scroll->addChild(emptyLbl, 2);
    }

    auto* closeBtn = UiTheme::makeButton(mode == DeckViewerMode::ViewOnly ? "关闭" : "取消", Size(160.0f, 46.0f), [this, onClose]() {
        auto cb = onClose;
        removeFromParent();
        if (cb) cb();
    }, false, 20.0f);
    closeBtn->setPosition(Vec2(theme::kDesignW * 0.5f, 44.0f));
    addChild(closeBtn, 3);

    return true;
}

DeckViewerOverlay* DeckViewerOverlay::createCombatChoice(const std::string& title,
                                                         const std::vector<CardInstance>& candidates,
                                                         int requiredCount,
                                                         std::function<void(std::vector<CardInstanceId>)> onConfirm) {
    auto* ov = new (std::nothrow) DeckViewerOverlay();
    if (ov && ov->initCombatChoice(title, candidates, requiredCount, std::move(onConfirm))) {
        ov->autorelease();
        return ov;
    }
    delete ov;
    return nullptr;
}

bool DeckViewerOverlay::initCombatChoice(const std::string& title,
                                         const std::vector<CardInstance>& candidates,
                                         int requiredCount,
                                         std::function<void(std::vector<CardInstanceId>)> onConfirm) {
    if (!Node::init()) return false;
    setContentSize(Size(theme::kDesignW, theme::kDesignH));

    auto* blocker = LayerColor::create(Color4B(8, 10, 16, 228), theme::kDesignW, theme::kDesignH);
    addChild(blocker, 0);

    auto listener = EventListenerTouchOneByOne::create();
    listener->setSwallowTouches(true);
    listener->onTouchBegan = [](Touch*, Event*) { return true; };
    _eventDispatcher->addEventListenerWithSceneGraphPriority(listener, blocker);
    UiTheme::blockMouseWheelPropagation(blocker);

    const int req = std::max(1, std::min(requiredCount, static_cast<int>(candidates.size())));

    auto* titleLbl = UiTheme::makeLabel(title, 28.0f, theme::kGoldText);
    titleLbl->setPosition(Vec2(theme::kDesignW * 0.5f, theme::kDesignH - 42.0f));
    addChild(titleLbl, 2);

    auto* progressLbl = UiTheme::makeLabel("已选择 0 / " + std::to_string(req) + " 张牌", 18.0f, theme::kCreamText);
    progressLbl->setPosition(Vec2(theme::kDesignW * 0.5f, theme::kDesignH - 76.0f));
    addChild(progressLbl, 2);

    auto* scroll = ui::ScrollView::create();
    scroll->setContentSize(Size(1080.0f, 515.0f));
    scroll->setPosition(Vec2(100.0f, 96.0f));
    scroll->setDirection(ui::ScrollView::Direction::VERTICAL);
    scroll->setBounceEnabled(true);
    UiTheme::enableMouseWheelScroll(scroll, 125.0f, true);
    addChild(scroll, 2);

    struct CardSlotUi {
        CardInstanceId uid;
        CardNode* node = nullptr;
        Node* badge = nullptr;
    };
    struct ChoiceState {
        std::vector<CardInstanceId> selected;
        std::vector<CardSlotUi> slots;
        int required = 1;
        Label* progress = nullptr;
        ui::Button* confirmBtn = nullptr;
        std::function<void(std::vector<CardInstanceId>)> confirmCb;
    };
    auto state = std::make_shared<ChoiceState>();
    state->required = req;
    state->progress = progressLbl;
    state->confirmCb = std::move(onConfirm);

    const int cols = 4;
    const float cardScale = 0.78f;
    const float cellW = 250.0f;
    const float cellH = 295.0f;
    const int rows = std::max(1, (static_cast<int>(candidates.size()) + cols - 1) / cols);
    const float innerH = std::max(515.0f, rows * cellH + 30.0f);
    scroll->setInnerContainerSize(Size(1080.0f, innerH));

    auto* confirmBtn = UiTheme::makeButton("确认选择", Size(210.0f, 48.0f), [this, state]() {
        if (static_cast<int>(state->selected.size()) != state->required) return;
        auto chosen = state->selected;
        auto cb = state->confirmCb;
        removeFromParent();
        if (cb) cb(std::move(chosen));
    }, true, 22.0f);
    confirmBtn->setPosition(Vec2(theme::kDesignW * 0.5f, 46.0f));
    confirmBtn->setEnabled(false);
    confirmBtn->setOpacity(120);
    addChild(confirmBtn, 3);
    state->confirmBtn = confirmBtn;

    auto syncUi = [state]() {
        for (const auto& s : state->slots) {
            const bool isSel = std::find(state->selected.begin(), state->selected.end(), s.uid) != state->selected.end();
            s.node->setHighlighted(isSel);
            if (s.badge) s.badge->setVisible(isSel);
        }
        const int cur = static_cast<int>(state->selected.size());
        state->progress->setString("已选择 " + std::to_string(cur) + " / " + std::to_string(state->required) + " 张牌");
        const bool ready = (cur == state->required);
        state->progress->setColor(ready ? theme::kGreenText : theme::kCreamText);
        state->confirmBtn->setEnabled(ready);
        state->confirmBtn->setOpacity(ready ? 255 : 120);
    };

    for (int i = 0; i < static_cast<int>(candidates.size()); ++i) {
        const auto& card = candidates[static_cast<std::size_t>(i)];
        const int r = i / cols;
        const int col = i % cols;
        const float x = 160.0f + col * cellW;
        const float y = innerH - 165.0f - r * cellH;

        auto* cn = CardNode::create(card, -1, -1, false);
        cn->setScale(cardScale);
        cn->setPosition(Vec2(x, y));
        scroll->addChild(cn, 1);

        auto* badge = Node::create();
        badge->setPosition(Vec2(x, y + CardNode::kCardHeight * cardScale * 0.45f));
        auto* badgeBg = DrawNode::create();
        badgeBg->drawSolidRect(Vec2(-36.0f, -13.0f), Vec2(36.0f, 13.0f), Color4F(0.85f, 0.65f, 0.14f, 0.96f));
        badgeBg->drawRect(Vec2(-36.0f, -13.0f), Vec2(36.0f, 13.0f), Color4F(1.0f, 0.94f, 0.7f, 1.0f));
        badge->addChild(badgeBg, 0);
        auto* badgeLbl = UiTheme::makeLabel("已选", 16.0f, Color3B(22, 16, 10));
        badge->addChild(badgeLbl, 1);
        badge->setVisible(false);
        scroll->addChild(badge, 3);

        state->slots.push_back(CardSlotUi{card.uid, cn, badge});

        auto* pickBtn = ui::Button::create();
        pickBtn->setScale9Enabled(true);
        pickBtn->setContentSize(Size(CardNode::kCardWidth * cardScale, CardNode::kCardHeight * cardScale));
        pickBtn->setPosition(Vec2(x, y));
        const CardInstanceId uid = card.uid;
        pickBtn->addClickEventListener([state, uid, syncUi](Ref*) {
            auto it = std::find(state->selected.begin(), state->selected.end(), uid);
            if (it != state->selected.end()) {
                state->selected.erase(it);
            } else if (state->required == 1) {
                state->selected.clear();
                state->selected.push_back(uid);
            } else if (static_cast<int>(state->selected.size()) < state->required) {
                state->selected.push_back(uid);
            }
            syncUi();
        });
        scroll->addChild(pickBtn, 2);
    }

    syncUi();
    return true;
}

} // namespace spire
