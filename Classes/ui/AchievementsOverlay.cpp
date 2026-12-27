#include "ui/AchievementsOverlay.h"
#include "core/model/AchievementManager.h"
#include "core/model/ContentDatabase.h"
#include "ui/AudioManager.h"
#include "ui/UiTheme.h"
#include "ui/CocosGUI.h"
#include <algorithm>
#include <unordered_map>
#include <vector>

USING_NS_CC;

namespace spire {

namespace {

const char* categoryLabelCn(const std::string& cat) {
    if (cat == "Combat") return "战斗";
    if (cat == "Victory" || cat == "Run") return "通关";
    if (cat == "Character" || cat == "Hero") return "职业";
    if (cat == "Ascension") return "进阶";
    if (cat == "Discovery" || cat == "Collection") return "图鉴";
    if (cat == "Secret") return "隐藏";
    if (cat == "Multi" || cat == "Coop") return "联机";
    return cat.empty() ? "综合" : cat.c_str();
}

} // namespace

AchievementsOverlay* AchievementsOverlay::create(std::function<void()> onClose) {
    auto* ov = new (std::nothrow) AchievementsOverlay();
    if (ov && ov->init(std::move(onClose))) {
        ov->autorelease();
        return ov;
    }
    delete ov;
    return nullptr;
}

bool AchievementsOverlay::init(std::function<void()> onClose) {
    if (!Node::init()) return false;
    setContentSize(Size(theme::kDesignW, theme::kDesignH));
    setName("modal_overlay");

    AudioManager::instance().playSfx("ui_open");

    auto* blocker = LayerColor::create(Color4B(4, 6, 12, 206), theme::kDesignW, theme::kDesignH);
    addChild(blocker, 0);

    auto* listener = EventListenerTouchOneByOne::create();
    listener->setSwallowTouches(true);
    listener->onTouchBegan = [](Touch*, Event*) { return true; };
    _eventDispatcher->addEventListenerWithSceneGraphPriority(listener, this);
    UiTheme::blockMouseWheelPropagation(this);

    constexpr float kPanelW = 1040.0f;
    constexpr float kPanelH = 620.0f;
    constexpr float kCenterX = theme::kDesignW * 0.5f;
    constexpr float kCenterY = theme::kDesignH * 0.5f;

    auto* panel = UiTheme::makePanel(Size(kPanelW, kPanelH));
    panel->setPosition(Vec2(kCenterX, kCenterY));
    addChild(panel, 1);

    auto* titleLbl = UiTheme::makeLabel("成就一览", 28.0f, theme::kGoldText);
    titleLbl->setAnchorPoint(Vec2(0.0f, 0.5f));
    titleLbl->setPosition(Vec2(kCenterX - kPanelW * 0.5f + 36.0f, kCenterY + kPanelH * 0.5f - 40.0f));
    addChild(titleLbl, 3);

    const auto& allAch = ContentDatabase::instance().allAchievements();
    auto& mgr = AchievementManager::instance();
    const int total = static_cast<int>(allAch.size());
    int unlocked = 0;
    for (const auto& def : allAch) {
        if (mgr.isUnlocked(def.id)) ++unlocked;
    }
    const int displayTotal = total > 0 ? total : mgr.totalCount();
    const int displayUnlocked = total > 0 ? unlocked : mgr.unlockedCount();
    const float pct = (displayTotal > 0)
                          ? std::clamp(static_cast<float>(displayUnlocked) / static_cast<float>(displayTotal), 0.0f, 1.0f)
                          : 0.0f;

    auto* progressText = UiTheme::makeLabel(
        "已解锁: " + std::to_string(displayUnlocked) + " / " + std::to_string(displayTotal) +
            " (" + std::to_string(static_cast<int>(pct * 100.0f + 0.5f)) + "%)",
        17.5f, displayUnlocked > 0 ? theme::kGreenText : theme::kCreamText);
    progressText->setAnchorPoint(Vec2(0.0f, 0.5f));
    progressText->setPosition(Vec2(kCenterX - 240.0f, kCenterY + kPanelH * 0.5f - 40.0f));
    addChild(progressText, 3);

    // Compact summary progress bar
    constexpr float kBarX = kCenterX + 46.0f;
    constexpr float kBarY = kCenterY + kPanelH * 0.5f - 40.0f;
    constexpr float kBarW = 260.0f;
    constexpr float kBarH = 16.0f;
    auto* barDraw = DrawNode::create();
    barDraw->drawSolidRect(Vec2(kBarX, kBarY - kBarH * 0.5f),
                           Vec2(kBarX + kBarW, kBarY + kBarH * 0.5f),
                           Color4F(0.07f, 0.08f, 0.12f, 0.95f));
    if (pct > 0.001f) {
        barDraw->drawSolidRect(Vec2(kBarX + 2.0f, kBarY - kBarH * 0.5f + 2.0f),
                               Vec2(kBarX + 2.0f + (kBarW - 4.0f) * pct, kBarY + kBarH * 0.5f - 2.0f),
                               Color4F(0.92f, 0.72f, 0.24f, 0.95f));
    }
    barDraw->drawRect(Vec2(kBarX, kBarY - kBarH * 0.5f),
                      Vec2(kBarX + kBarW, kBarY + kBarH * 0.5f),
                      Color4F(0.76f, 0.62f, 0.32f, 0.90f));
    addChild(barDraw, 2);

    auto* closeBtn = UiTheme::makeButton("关闭", Size(116.0f, 40.0f), [this, onClose]() {
        AudioManager::instance().playSfx("ui_close");
        if (onClose) onClose();
        removeFromParent();
    }, false, 16.5f);
    closeBtn->setPosition(Vec2(kCenterX + kPanelW * 0.5f - 84.0f, kCenterY + kPanelH * 0.5f - 40.0f));
    addChild(closeBtn, 4);

    // Header divider line
    auto* div = DrawNode::create();
    div->drawLine(Vec2(kCenterX - kPanelW * 0.5f + 28.0f, kCenterY + kPanelH * 0.5f - 72.0f),
                  Vec2(kCenterX + kPanelW * 0.5f - 28.0f, kCenterY + kPanelH * 0.5f - 72.0f),
                  Color4F(0.72f, 0.58f, 0.32f, 0.62f));
    addChild(div, 2);

    // Scrollable 2-column achievement list
    constexpr float kScrollW = kPanelW - 56.0f;
    constexpr float kScrollH = kPanelH - 118.0f;
    auto* scroll = ui::ScrollView::create();
    scroll->setContentSize(Size(kScrollW, kScrollH));
    scroll->setPosition(Vec2(kCenterX - kScrollW * 0.5f, kCenterY - kPanelH * 0.5f + 28.0f));
    scroll->setDirection(ui::ScrollView::Direction::VERTICAL);
    scroll->setBounceEnabled(true);
    UiTheme::enableMouseWheelScroll(scroll, 110.0f, false);
    addChild(scroll, 3);

    if (allAch.empty()) {
        scroll->setInnerContainerSize(Size(kScrollW, kScrollH));
        auto* emptyLbl = UiTheme::makeLabel("暂未加载成就数据。\n完成战斗与探索即可记录进度。",
                                            19.0f, theme::kMutedText, TextHAlignment::CENTER, 520.0f);
        emptyLbl->setPosition(Vec2(kScrollW * 0.5f, kScrollH * 0.5f));
        scroll->addChild(emptyLbl);
        return true;
    }

    // Sort unlocked first, keeping database order within each group
    std::vector<const AchievementDef*> ordered;
    ordered.reserve(allAch.size());
    for (const auto& def : allAch) {
        if (mgr.isUnlocked(def.id)) ordered.push_back(&def);
    }
    for (const auto& def : allAch) {
        if (!mgr.isUnlocked(def.id)) ordered.push_back(&def);
    }

    constexpr int kCols = 2;
    constexpr float kCardW = 468.0f;
    constexpr float kCardH = 88.0f;
    constexpr float kGapX = 18.0f;
    constexpr float kGapY = 12.0f;
    const int rows = (static_cast<int>(ordered.size()) + kCols - 1) / kCols;
    const float innerH = std::max(kScrollH, rows * (kCardH + kGapY) + 18.0f);
    scroll->setInnerContainerSize(Size(kScrollW, innerH));

    const float startX = (kScrollW - (kCols * kCardW + (kCols - 1) * kGapX)) * 0.5f;

    for (std::size_t i = 0; i < ordered.size(); ++i) {
        const AchievementDef& def = *ordered[i];
        const bool isUnlocked = mgr.isUnlocked(def.id);
        const bool isHidden = def.secret && !isUnlocked;

        const int row = static_cast<int>(i) / kCols;
        const int col = static_cast<int>(i) % kCols;
        const float cx = startX + col * (kCardW + kGapX);
        const float cy = innerH - 12.0f - (row + 1) * kCardH - row * kGapY;

        auto* card = DrawNode::create();
        const Color4F bgCol = isUnlocked ? Color4F(0.14f, 0.13f, 0.08f, 0.94f)
                                         : Color4F(0.08f, 0.09f, 0.13f, 0.88f);
        const Color4F bdCol = isUnlocked ? Color4F(0.95f, 0.76f, 0.28f, 0.95f)
                                         : Color4F(0.32f, 0.34f, 0.42f, 0.72f);
        card->drawSolidRect(Vec2(cx, cy), Vec2(cx + kCardW, cy + kCardH), bgCol);
        card->drawRect(Vec2(cx, cy), Vec2(cx + kCardW, cy + kCardH), bdCol);

        // Left status medallion
        const Vec2 iconCenter(cx + 36.0f, cy + kCardH * 0.5f);
        card->drawSolidCircle(iconCenter, 22.0f, 0.0f, 20,
                              isUnlocked ? Color4F(0.86f, 0.64f, 0.18f, 0.32f)
                                         : Color4F(0.16f, 0.18f, 0.24f, 0.82f));
        card->drawCircle(iconCenter, 22.0f, 0.0f, 20, false,
                         isUnlocked ? Color4F(0.98f, 0.80f, 0.30f, 0.96f)
                                    : Color4F(0.38f, 0.40f, 0.48f, 0.80f));
        scroll->addChild(card, 1);

        auto* glyph = UiTheme::makeLabel(isUnlocked ? "★" : (isHidden ? "?" : "锁"),
                                         isUnlocked ? 22.0f : 15.0f,
                                         isUnlocked ? theme::kGoldText : theme::kMutedText);
        glyph->setPosition(iconCenter);
        scroll->addChild(glyph, 2);

        const std::string displayTitle = isHidden ? "隐藏成就" : def.title;
        auto* nameLbl = UiTheme::makeLabel(displayTitle, 17.0f,
                                           isUnlocked ? theme::kGoldText : theme::kCreamText,
                                           TextHAlignment::LEFT, 272.0f);
        nameLbl->setAnchorPoint(Vec2(0.0f, 0.5f));
        nameLbl->setDimensions(272.0f, 24.0f);
        nameLbl->setVerticalAlignment(TextVAlignment::CENTER);
        nameLbl->setOverflow(Label::Overflow::SHRINK);
        nameLbl->setPosition(Vec2(cx + 70.0f, cy + kCardH - 22.0f));
        scroll->addChild(nameLbl, 2);

        const std::string statusTag = isUnlocked ? "已解锁" : "未解锁";
        auto* badgeLbl = UiTheme::makeLabel(statusTag + " · " + categoryLabelCn(def.category),
                                            11.5f, isUnlocked ? theme::kGreenText : theme::kMutedText,
                                            TextHAlignment::RIGHT, 114.0f);
        badgeLbl->setAnchorPoint(Vec2(1.0f, 0.5f));
        badgeLbl->setDimensions(114.0f, 20.0f);
        badgeLbl->setVerticalAlignment(TextVAlignment::CENTER);
        badgeLbl->setOverflow(Label::Overflow::SHRINK);
        badgeLbl->setPosition(Vec2(cx + kCardW - 12.0f, cy + kCardH - 22.0f));
        scroll->addChild(badgeLbl, 2);

        const std::string descStr = isHidden ? "达成特定条件后揭示此成就详情。" : def.desc;
        auto* descLbl = UiTheme::makeLabel(descStr, 13.0f,
                                           isUnlocked ? theme::kCreamText : theme::kMutedText,
                                           TextHAlignment::LEFT, kCardW - 84.0f);
        descLbl->setAnchorPoint(Vec2(0.0f, 1.0f));
        descLbl->setDimensions(kCardW - 84.0f, 38.0f);
        descLbl->setVerticalAlignment(TextVAlignment::TOP);
        descLbl->setOverflow(Label::Overflow::SHRINK);
        descLbl->setPosition(Vec2(cx + 70.0f, cy + kCardH - 38.0f));
        scroll->addChild(descLbl, 2);

        if (!isUnlocked && !isHidden && def.targetValue > 1 && !def.triggerKey.empty()) {
            const int cur = std::min(def.targetValue, mgr.getProgress(def.triggerKey));
            const float p = std::clamp(static_cast<float>(cur) / static_cast<float>(def.targetValue), 0.0f, 1.0f);
            constexpr float pw = 210.0f;
            auto* pDraw = DrawNode::create();
            const float px = cx + 70.0f;
            const float py = cy + 12.0f;
            pDraw->drawSolidRect(Vec2(px, py - 4.0f), Vec2(px + pw, py + 4.0f), Color4F(0.14f, 0.16f, 0.22f, 0.92f));
            if (p > 0.001f) {
                pDraw->drawSolidRect(Vec2(px, py - 4.0f), Vec2(px + pw * p, py + 4.0f), Color4F(0.42f, 0.78f, 0.96f, 0.92f));
            }
            scroll->addChild(pDraw, 2);

            auto* pLbl = UiTheme::makeLabel(std::to_string(cur) + "/" + std::to_string(def.targetValue),
                                            11.0f, theme::kBlueText);
            pLbl->setAnchorPoint(Vec2(0.0f, 0.5f));
            pLbl->setPosition(Vec2(px + pw + 8.0f, py));
            scroll->addChild(pLbl, 2);
        }
    }

    scroll->jumpToTop();
    return true;
}

void AchievementsOverlay::showUnlockToast(Node* parent,
                                          const std::string& title,
                                          const std::string& desc) {
    if (!parent) return;

    AudioManager::instance().playSfx("ui_achievement");

    int stackIdx = 0;
    for (Node* child : parent->getChildren()) {
        if (child && child->getName() == "achievement_toast") {
            ++stackIdx;
        }
    }

    constexpr float kToastW = 340.0f;
    constexpr float kToastH = 68.0f;
    const float targetX = theme::kDesignW - kToastW * 0.5f - 20.0f;
    const float targetY = theme::kDesignH - 102.0f - static_cast<float>(stackIdx % 4) * (kToastH + 10.0f);

    auto* toast = Node::create();
    toast->setName("achievement_toast");
    toast->setCascadeOpacityEnabled(true);
    toast->setPosition(Vec2(theme::kDesignW + kToastW * 0.6f, targetY));

    auto* bg = DrawNode::create();
    bg->drawSolidRect(Vec2(-kToastW * 0.5f, -kToastH * 0.5f),
                      Vec2(kToastW * 0.5f, kToastH * 0.5f),
                      Color4F(0.09f, 0.08f, 0.05f, 0.96f));
    bg->drawRect(Vec2(-kToastW * 0.5f, -kToastH * 0.5f),
                 Vec2(kToastW * 0.5f, kToastH * 0.5f),
                 Color4F(0.96f, 0.78f, 0.28f, 0.98f));
    bg->drawSolidCircle(Vec2(-kToastW * 0.5f + 30.0f, 0.0f), 19.0f, 0.0f, 20,
                        Color4F(0.92f, 0.68f, 0.16f, 0.30f));
    bg->drawCircle(Vec2(-kToastW * 0.5f + 30.0f, 0.0f), 19.0f, 0.0f, 20, false,
                   Color4F(0.98f, 0.82f, 0.34f, 0.95f));
    toast->addChild(bg, 0);

    auto* star = UiTheme::makeLabel("★", 20.0f, theme::kGoldText);
    star->setPosition(Vec2(-kToastW * 0.5f + 30.0f, 0.0f));
    toast->addChild(star, 1);

    auto* hdr = UiTheme::makeLabel("成就解锁！", 12.0f, theme::kGreenText, TextHAlignment::LEFT, 254.0f);
    hdr->setAnchorPoint(Vec2(0.0f, 0.5f));
    hdr->setPosition(Vec2(-kToastW * 0.5f + 58.0f, 16.0f));
    toast->addChild(hdr, 1);

    auto* tLbl = UiTheme::makeLabel(title.empty() ? "新成就达成" : title, 16.0f, theme::kGoldText,
                                    TextHAlignment::LEFT, 260.0f);
    tLbl->setAnchorPoint(Vec2(0.0f, 0.5f));
    tLbl->setDimensions(260.0f, 22.0f);
    tLbl->setVerticalAlignment(TextVAlignment::CENTER);
    tLbl->setOverflow(Label::Overflow::SHRINK);
    tLbl->setPosition(Vec2(-kToastW * 0.5f + 58.0f, -4.0f));
    toast->addChild(tLbl, 1);

    if (!desc.empty()) {
        auto* dLbl = UiTheme::makeLabel(desc, 11.5f, theme::kCreamText, TextHAlignment::LEFT, 260.0f);
        dLbl->setAnchorPoint(Vec2(0.0f, 0.5f));
        dLbl->setDimensions(260.0f, 16.0f);
        dLbl->setVerticalAlignment(TextVAlignment::CENTER);
        dLbl->setOverflow(Label::Overflow::SHRINK);
        dLbl->setPosition(Vec2(-kToastW * 0.5f + 58.0f, -22.0f));
        toast->addChild(dLbl, 1);
    }

    parent->addChild(toast, 95);
    toast->runAction(Sequence::create(
        EaseBackOut::create(MoveTo::create(0.32f, Vec2(targetX, targetY))),
        DelayTime::create(3.0f),
        Spawn::create(MoveBy::create(0.32f, Vec2(0.0f, 24.0f)), FadeOut::create(0.32f), nullptr),
        RemoveSelf::create(),
        nullptr));
}

} // namespace spire
