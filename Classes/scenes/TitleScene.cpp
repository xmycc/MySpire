#include "scenes/TitleScene.h"
#include "core/generic/Random.h"
#include "core/model/AchievementManager.h"
#include "core/model/ContentDatabase.h"
#include "scenes/SceneNavigator.h"
#include "ui/AchievementsOverlay.h"
#include "ui/AudioManager.h"
#include "ui/DeckViewerOverlay.h"
#include "ui/SpriteAnimator.h"
#include "ui/TouchInputField.h"
#include "ui/UiTheme.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>

USING_NS_CC;

namespace spire {

namespace {

bool fileExistsTitle(const std::string& path) {
    return FileUtils::getInstance()->isFileExist(path);
}

const char* ascensionHintShort(int asc) noexcept {
    if (asc <= 0) return "标准";
    if (asc == 1) return "精英+";
    if (asc == 2) return "初始低血";
    if (asc == 3) return "少金币";
    if (asc == 4) return "少药水";
    if (asc == 5) return "灾厄诅咒";
    if (asc == 6) return "高价商店";
    if (asc == 7) return "精锐强化";
    if (asc == 8) return "强敌生命";
    if (asc == 9) return "首领强化";
    return "双首领";
}

void setButtonHighlight(ui::Button* btn, bool active) {
    if (!btn) return;
    const std::string tex = active ? "images/ui/btn_primary.png" : "images/ui/btn_end_turn.png";
    const std::string texP = active ? "images/ui/btn_primary_pressed.png" : "images/ui/btn_end_turn_pressed.png";
    if (fileExistsTitle(tex)) btn->loadTextures(tex, texP);
    btn->setScale9Enabled(true);
    btn->setCapInsets(Rect(22, 16, active ? 196 : 146, 28));
    if (auto* lbl = dynamic_cast<Label*>(btn->getChildByName("btn_label"))) {
        lbl->setColor(active ? theme::kGoldText : theme::kCreamText);
    }
}

} // namespace

Scene* TitleScene::createScene() {
    return TitleScene::create();
}

bool TitleScene::init() {
    if (!Scene::init()) return false;

    seed_ = static_cast<std::uint64_t>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count() & 0xFFFFFFFFULL);

    AudioManager::instance().onSceneEntered(RunPhase::MainMenu, ActId::Overgrowth, false, false);

    auto& curRun = SceneNavigator::instance().run();
    ascensionLevel_ = std::clamp(curRun.ascensionLevel(), 0, 10);
    if (!curRun.useFixedAct1Branch()) act1BranchMode_ = 0;
    else act1BranchMode_ = (curRun.act1BranchPref() == ActId::Underdocks) ? 2 : 1;

    auto* bg = UiTheme::makeSpriteOrFallback("images/bg/bg_title.png", Size(1280, 720), Color4B(14, 16, 28, 255));
    bg->setPosition(Vec2(640.0f, 360.0f));
    addChild(bg, 0);

    // Floating atmospheric golden embers
    auto* emberLayer = Node::create();
    addChild(emberLayer, 1);
    for (int i = 0; i < 28; ++i) {
        Ember em;
        auto* dot = DrawNode::create();
        const float r = 1.6f + static_cast<float>(i % 4) * 0.7f;
        const bool warmOrange = (i % 3 == 0);
        const Color4F col = warmOrange ? Color4F(1.0f, 0.56f, 0.22f, 0.72f) : Color4F(1.0f, 0.84f, 0.42f, 0.65f);
        dot->drawDot(Vec2::ZERO, r * 2.1f, Color4F(col.r, col.g, col.b, 0.18f));
        dot->drawDot(Vec2::ZERO, r, col);
        dot->setPosition(Vec2(
            static_cast<float>(40 + (i * 47) % 1200),
            static_cast<float>((i * 73) % 720)));
        emberLayer->addChild(dot);
        em.node = dot;
        em.vx = ((i % 2 == 0) ? 1.0f : -1.0f) * (6.0f + static_cast<float>(i % 5) * 2.5f);
        em.vy = 18.0f + static_cast<float>(i % 7) * 5.5f;
        em.phase = static_cast<float>(i) * 0.65f;
        embers_.push_back(em);
    }

    // Grand gothic title header (y = 562..684)
    auto* titleShadow = UiTheme::makeLabel("杀 戮 尖 塔", 56.0f, Color3B(18, 12, 10));
    titleShadow->setPosition(Vec2(643.0f, 647.0f));
    addChild(titleShadow, 2);

    auto* title = UiTheme::makeLabel("杀 戮 尖 塔", 56.0f, theme::kGoldText);
    title->setPosition(Vec2(640.0f, 650.0f));
    addChild(title, 3);

    auto* divider = UiTheme::makeSpriteOrFallback("images/ui/title_divider.png", Size(560, 36), Color4B(240, 200, 90, 200));
    divider->setScale(0.95f);
    divider->setPosition(Vec2(640.0f, 604.0f));
    addChild(divider, 3);

    auto* subTitle = UiTheme::makeLabel("SLAY THE SPIRE 2  ·  杀戮尖塔 2", 18.0f, theme::kCreamText);
    subTitle->setPosition(Vec2(640.0f, 574.0f));
    addChild(subTitle, 3);

    // Classic Left Menu Column: x = 50..374, y = 62..526
    auto* menuPanel = UiTheme::makePanel(Size(324.0f, 464.0f));
    menuPanel->setPosition(Vec2(212.0f, 294.0f));
    menuPanel->setOpacity(228);
    addChild(menuPanel, 2);

    const bool hasSave = SceneNavigator::instance().hasSavedRun();
    const float btnX = 212.0f;

    auto startNewRunCb = [this]() {
        AudioManager::instance().playSfx("ui_click");
        std::uint64_t finalSeed = seed_;
        SeedCodec::parseSeedString(customSeedInput_, finalSeed);
        auto& r = SceneNavigator::instance().run();
        r.setAct1BranchPreference(act1BranchMode_ != 0,
                                  act1BranchMode_ == 2 ? ActId::Underdocks : ActId::Overgrowth);
        r.setAscensionLevel(ascensionLevel_);
        SceneNavigator::instance().startNewRun(finalSeed, selectedClass_);
    };

    auto openCompendiumCb = [this]() {
        AudioManager::instance().playSfx("ui_open");
        std::vector<CardInstance> allCards;
        std::uint32_t uid = 1;
        for (const auto& def : ContentDatabase::instance().allCards()) {
            CardInstance ci;
            ci.uid = CardInstanceId(uid++);
            ci.defId = def.id;
            allCards.push_back(std::move(ci));
        }
        auto* ov = DeckViewerOverlay::create("全卡牌图鉴 (" + std::to_string(allCards.size()) + " 张)", allCards);
        ov->setName("modal_overlay");
        addChild(ov, 25);
    };

    auto openAchCb = [this]() {
        AudioManager::instance().playSfx("ui_click");
        auto* ov = AchievementsOverlay::create();
        addChild(ov, 25);
    };

    const int achUnlocked = AchievementManager::instance().unlockedCount();
    const int achTotal = static_cast<int>(ContentDatabase::instance().allAchievements().size());
    const std::string achBtnText = (achTotal > 0)
                                       ? ("成就一览 (" + std::to_string(achUnlocked) + "/" + std::to_string(achTotal) + ")")
                                       : std::string("成就一览");

    if (hasSave) {
        auto* contBtn = UiTheme::makeButton("继续上次冒险", Size(256.0f, 40.0f), []() {
            AudioManager::instance().playSfx("ui_click");
            SceneNavigator::instance().continueSavedRun();
        }, true, 18.0f);
        contBtn->setPosition(Vec2(btnX, 482.0f));
        addChild(contBtn, 4);

        const std::string summary = SceneNavigator::instance().savedRunSummary();
        auto* sumLbl = UiTheme::makeLabel(summary.empty() ? "存在未完成的冒险存档" : summary, 12.0f, theme::kGoldText,
                                          TextHAlignment::CENTER, 276.0f);
        sumLbl->setDimensions(276.0f, 22.0f);
        sumLbl->setVerticalAlignment(TextVAlignment::CENTER);
        sumLbl->setOverflow(Label::Overflow::SHRINK);
        sumLbl->setPosition(Vec2(btnX, 449.0f));
        addChild(sumLbl, 4);

        auto* newBtn = UiTheme::makeButton("开始新冒险", Size(256.0f, 38.0f), startNewRunCb, false, 17.5f);
        newBtn->setPosition(Vec2(btnX, 410.0f));
        addChild(newBtn, 4);

        auto* coopBtn = UiTheme::makeButton("多人联机 (2-4人)", Size(256.0f, 38.0f), []() {
            AudioManager::instance().playSfx("ui_click");
            SceneNavigator::instance().gotoMultiplayerLobby();
        }, false, 17.5f);
        coopBtn->setPosition(Vec2(btnX, 364.0f));
        addChild(coopBtn, 4);

        auto* compBtn = UiTheme::makeButton("卡牌图鉴", Size(256.0f, 38.0f), openCompendiumCb, false, 17.5f);
        compBtn->setPosition(Vec2(btnX, 318.0f));
        addChild(compBtn, 4);

        auto* achBtn = UiTheme::makeButton(achBtnText, Size(256.0f, 38.0f), openAchCb, false, 17.0f);
        achBtn->setPosition(Vec2(btnX, 272.0f));
        addChild(achBtn, 4);

        auto* settingsBtn = UiTheme::makeButton("游戏设置", Size(256.0f, 38.0f), [this]() {
            AudioManager::instance().playSfx("ui_open");
            SceneNavigator::instance().openSettingsMenu(this);
        }, false, 17.5f);
        settingsBtn->setPosition(Vec2(btnX, 226.0f));
        addChild(settingsBtn, 4);

        auto* quitBtn = UiTheme::makeButton("退出游戏", Size(256.0f, 38.0f), []() {
            AudioManager::instance().playSfx("ui_close");
            Director::getInstance()->end();
        }, false, 17.5f);
        quitBtn->setPosition(Vec2(btnX, 180.0f));
        addChild(quitBtn, 4);
    } else {
        auto* newBtn = UiTheme::makeButton("开始新冒险", Size(256.0f, 44.0f), startNewRunCb, true, 19.5f);
        newBtn->setPosition(Vec2(btnX, 462.0f));
        addChild(newBtn, 4);

        auto* coopBtn = UiTheme::makeButton("多人联机 (2-4人)", Size(256.0f, 42.0f), []() {
            AudioManager::instance().playSfx("ui_click");
            SceneNavigator::instance().gotoMultiplayerLobby();
        }, false, 18.5f);
        coopBtn->setPosition(Vec2(btnX, 406.0f));
        addChild(coopBtn, 4);

        auto* compBtn = UiTheme::makeButton("卡牌图鉴", Size(256.0f, 42.0f), openCompendiumCb, false, 18.5f);
        compBtn->setPosition(Vec2(btnX, 352.0f));
        addChild(compBtn, 4);

        auto* achBtn = UiTheme::makeButton(achBtnText, Size(256.0f, 42.0f), openAchCb, false, 18.0f);
        achBtn->setPosition(Vec2(btnX, 298.0f));
        addChild(achBtn, 4);

        auto* settingsBtn = UiTheme::makeButton("游戏设置", Size(256.0f, 42.0f), [this]() {
            AudioManager::instance().playSfx("ui_open");
            SceneNavigator::instance().openSettingsMenu(this);
        }, false, 18.5f);
        settingsBtn->setPosition(Vec2(btnX, 244.0f));
        addChild(settingsBtn, 4);

        auto* quitBtn = UiTheme::makeButton("退出游戏", Size(256.0f, 42.0f), []() {
            AudioManager::instance().playSfx("ui_close");
            Director::getInstance()->end();
        }, false, 18.5f);
        quitBtn->setPosition(Vec2(btnX, 190.0f));
        addChild(quitBtn, 4);
    }

#if (CC_TARGET_PLATFORM == CC_PLATFORM_ANDROID) || (CC_TARGET_PLATFORM == CC_PLATFORM_IOS)
    auto* keyTip = UiTheme::makeLabel("点选/上滑出牌  ·  点击角色查看状态", 13.0f, theme::kMutedText);
#else
    auto* keyTip = UiTheme::makeLabel("F11 切换全屏  ·  Esc 打开暂停/设置", 13.0f, theme::kMutedText);
#endif
    keyTip->setDimensions(290.0f, 24.0f);
    keyTip->setHorizontalAlignment(TextHAlignment::CENTER);
    keyTip->setVerticalAlignment(TextVAlignment::CENTER);
    keyTip->setOverflow(Label::Overflow::SHRINK);
    keyTip->setPosition(Vec2(btnX, 102.0f));
    addChild(keyTip, 4);

    // Right Hero Showcase Panel: x = 402..1230 (w=828), y = 62..526 (h=464)
    auto* heroPanel = UiTheme::makePanel(Size(828.0f, 464.0f));
    heroPanel->setPosition(Vec2(816.0f, 294.0f));
    heroPanel->setOpacity(228);
    addChild(heroPanel, 2);

    // Left Hero Pedestal inside heroPanel (x = 552, y = 354)
    auto* spotDraw = DrawNode::create();
    spotDraw->setPosition(Vec2(552.0f, 354.0f));
    for (int r = 5; r >= 1; --r) {
        const float rad = static_cast<float>(r) * 26.0f;
        spotDraw->drawSolidCircle(Vec2::ZERO, rad, 0.0f, 28, Color4F(0.92f, 0.64f, 0.24f, 0.045f));
    }
    addChild(spotDraw, 3);

    heroShowcase_ = UiTheme::makeSpriteOrFallback("images/sprites/hero_ironclad.png", Size(280, 280), Color4B::GRAY);
    heroShowcase_->setAnchorPoint(Vec2(0.5f, 0.0f));
    heroShowcase_->setPosition(Vec2(552.0f, 252.0f));
    heroShowcase_->setScale(0.82f);
    addChild(heroShowcase_, 4);
    heroShowcase_->runAction(RepeatForever::create(Sequence::create(
        ScaleTo::create(1.5f, 0.835f, 0.805f),
        ScaleTo::create(1.5f, 0.805f, 0.835f),
        nullptr)));

    // Right Hero Details Column inside heroPanel (x = 696..1186, width = 490)
    heroNameLabel_ = UiTheme::makeLabel("铁甲战士", 32.0f, theme::kGoldText);
    heroNameLabel_->setAnchorPoint(Vec2(0.0f, 0.5f));
    heroNameLabel_->setPosition(Vec2(696.0f, 468.0f));
    addChild(heroNameLabel_, 4);

    heroMetaLabel_ = UiTheme::makeLabel("最大生命: 80   ·   初始金币: 99", 16.5f, theme::kCreamText,
                                        TextHAlignment::LEFT, 480.0f);
    heroMetaLabel_->setAnchorPoint(Vec2(0.0f, 0.5f));
    heroMetaLabel_->setPosition(Vec2(696.0f, 424.0f));
    addChild(heroMetaLabel_, 4);

    auto* relicBg = DrawNode::create();
    relicBg->drawSolidCircle(Vec2(720.0f, 362.0f), 22.0f, 0.0f, 24, Color4F(0.10f, 0.11f, 0.16f, 0.92f));
    relicBg->drawCircle(Vec2(720.0f, 362.0f), 22.0f, 0.0f, 24, false, Color4F(0.86f, 0.70f, 0.34f, 0.90f));
    addChild(relicBg, 3);

    starterRelicIcon_ = UiTheme::makeSpriteOrFallback("images/relics/relic_burning_blood.png", Size(64, 64), Color4B::RED);
    starterRelicIcon_->setPosition(Vec2(720.0f, 362.0f));
    starterRelicIcon_->setScale(0.66f);
    addChild(starterRelicIcon_, 4);

    starterRelicLabel_ = UiTheme::makeLabel("燃烧之血：每场战斗结束后回复 6 点生命。", 15.5f, theme::kCreamText,
                                            TextHAlignment::LEFT, 424.0f);
    starterRelicLabel_->setAnchorPoint(Vec2(0.0f, 0.5f));
    starterRelicLabel_->setDimensions(424.0f, 54.0f);
    starterRelicLabel_->setVerticalAlignment(TextVAlignment::CENTER);
    starterRelicLabel_->setOverflow(Label::Overflow::SHRINK);
    starterRelicLabel_->setPosition(Vec2(756.0f, 362.0f));
    addChild(starterRelicLabel_, 4);

    charDescLabel_ = UiTheme::makeLabel("", 15.5f, theme::kGoldText, TextHAlignment::LEFT, 480.0f);
    charDescLabel_->setAnchorPoint(Vec2(0.0f, 0.5f));
    charDescLabel_->setDimensions(480.0f, 96.0f);
    charDescLabel_->setVerticalAlignment(TextVAlignment::CENTER);
    charDescLabel_->setOverflow(Label::Overflow::SHRINK);
    charDescLabel_->setPosition(Vec2(696.0f, 274.0f));
    addChild(charDescLabel_, 4);

    // Clean horizontal divider between Hero Info and Controls (y = 228)
    auto* secDiv = DrawNode::create();
    secDiv->drawLine(Vec2(432.0f, 228.0f), Vec2(1200.0f, 228.0f), Color4F(0.66f, 0.54f, 0.34f, 0.52f));
    secDiv->drawLine(Vec2(432.0f, 118.0f), Vec2(1200.0f, 118.0f), Color4F(0.45f, 0.40f, 0.30f, 0.38f));
    addChild(secDiv, 3);

    // Row 1: All 6 hero crests cleanly within x = 432..856, y = 132..218
    for (int i = 0; i < 7; ++i) {
        crestPositions_[i] = Vec2(452.0f + i * 64.0f, 178.0f);
    }

    crestRing_ = UiTheme::makeSpriteOrFallback("images/map/map_ring.png", Size(88, 88), Color4B::YELLOW);
    crestRing_->setScale(0.66f);
    crestRing_->setPosition(crestPositions_[0]);
    crestRing_->runAction(RepeatForever::create(RotateBy::create(12.0f, 360.0f)));
    addChild(crestRing_, 3);

    auto makeCrestBtn = [&](int idx, CharacterClass cls, const std::string& tex, const std::string& label,
                            const std::string& fallbackGlyph, const Color4F& fallbackFill, const Color4F& fallbackBorder) {
        const Vec2& pos = crestPositions_[idx];
        if (fileExistsTitle(tex)) {
            auto* btn = ui::Button::create(tex, tex);
            btn->setPosition(pos);
            const float bw = std::max(32.0f, btn->getContentSize().width);
            btn->setScale(48.0f / bw);
            btn->addClickEventListener([this, cls](Ref*) {
                AudioManager::instance().playSfx("ui_click");
                selectCharacter(cls);
            });
            addChild(btn, 4);
        } else {
            // Styled circular fallback crest for Defect / Fool until custom portrait art lands
            auto* crestDraw = DrawNode::create();
            crestDraw->drawSolidCircle(pos, 23.0f, 0.0f, 24, fallbackFill);
            crestDraw->drawCircle(pos, 23.0f, 0.0f, 24, false, fallbackBorder);
            addChild(crestDraw, 3);

            auto* btn = ui::Button::create();
            btn->setContentSize(Size(52.0f, 52.0f));
            btn->ignoreContentAdaptWithSize(false);
            btn->setPosition(pos);
            auto* gLbl = UiTheme::makeLabel(fallbackGlyph, 20.0f, Color3B::WHITE);
            gLbl->setPosition(Vec2(26.0f, 26.0f));
            btn->addChild(gLbl, 1);
            btn->addClickEventListener([this, cls](Ref*) {
                AudioManager::instance().playSfx("ui_click");
                selectCharacter(cls);
            });
            addChild(btn, 4);
        }

        auto* lbl = UiTheme::makeLabel(label, 11.5f, theme::kCreamText);
        lbl->setDimensions(68.0f, 18.0f);
        lbl->setHorizontalAlignment(TextHAlignment::CENTER);
        lbl->setVerticalAlignment(TextVAlignment::CENTER);
        lbl->setOverflow(Label::Overflow::SHRINK);
        lbl->setPosition(Vec2(pos.x, 136.0f));
        addChild(lbl, 4);
    };

    makeCrestBtn(0, CharacterClass::Ironclad,    "images/ui/char_btn_ironclad.png",    "铁甲战士", "铁", Color4F(0.46f, 0.14f, 0.12f, 0.96f), Color4F(0.95f, 0.56f, 0.34f, 0.95f));
    makeCrestBtn(1, CharacterClass::Silent,      "images/ui/char_btn_silent.png",      "静默猎手", "猎", Color4F(0.10f, 0.34f, 0.22f, 0.96f), Color4F(0.44f, 0.92f, 0.62f, 0.95f));
    makeCrestBtn(2, CharacterClass::Necrobinder, "images/ui/char_btn_necrobinder.png", "亡灵契约", "亡", Color4F(0.28f, 0.14f, 0.42f, 0.96f), Color4F(0.78f, 0.52f, 1.0f, 0.95f));
    makeCrestBtn(3, CharacterClass::Regent,      "images/ui/char_btn_regent.png",      "储君",     "君", Color4F(0.12f, 0.24f, 0.48f, 0.96f), Color4F(0.56f, 0.82f, 1.0f, 0.95f));
    makeCrestBtn(4, CharacterClass::Defect,      "images/ui/char_btn_defect.png",      "故障机",   "机", Color4F(0.10f, 0.32f, 0.46f, 0.96f), Color4F(0.38f, 0.90f, 1.0f, 0.95f));
    makeCrestBtn(5, CharacterClass::Fool,        "images/ui/char_btn_fool.png",        "弄臣",     "弄", Color4F(0.40f, 0.24f, 0.10f, 0.96f), Color4F(1.0f, 0.78f, 0.34f, 0.95f));
    makeCrestBtn(6, CharacterClass::Lumine,      "images/ui/char_btn_lumine.png",      "荧",       "荧", Color4F(0.24f, 0.32f, 0.48f, 0.96f), Color4F(0.95f, 0.90f, 0.65f, 0.95f));

    // Custom Seed Input Box & Reroll on right side of Row 1 (x = 874..1198)
    seedLabel_ = UiTheme::makeLabel("随机种子: " + std::to_string(seed_), 13.0f, theme::kMutedText);
    seedLabel_->setAnchorPoint(Vec2(0.0f, 0.5f));
    seedLabel_->setDimensions(322.0f, 22.0f);
    seedLabel_->setVerticalAlignment(TextVAlignment::CENTER);
    seedLabel_->setOverflow(Label::Overflow::SHRINK);
    seedLabel_->setPosition(Vec2(874.0f, 198.0f));
    addChild(seedLabel_, 4);

    seedField_ = TouchInputField::create(
        Size(210.0f, 34.0f),
        "输入自定义种子...",
        18,
        TouchInputField::FilterMode::SeedChars,
        14.0f);
    seedField_->setPosition(Vec2(874.0f, 138.0f));
    seedField_->setOnChanged([this](const std::string& val) {
        customSeedInput_ = val;
        refreshSeedUi();
    });
    addChild(seedField_, 4);

    auto* rerollBtn = UiTheme::makeButton("换个种子", Size(98.0f, 34.0f), [this]() {
        AudioManager::instance().playSfx("ui_click");
        seed_ = (seed_ * 6364136223846793005ULL + 1442695040888963407ULL) & 0xFFFFFFFFULL;
        customSeedInput_.clear();
        if (seedField_) {
            seedField_->setText("");
            seedField_->setFocused(false);
        }
        refreshSeedUi();
    }, false, 14.0f);
    rerollBtn->setPosition(Vec2(1144.0f, 155.0f));
    addChild(rerollBtn, 4);

    // Row 2: Act 1 Branch Selector (x = 434..826) & Ascension 0-10 Stepper (x = 874..1194)
    auto* branchLbl = UiTheme::makeLabel("第一幕:", 14.5f, theme::kCreamText);
    branchLbl->setAnchorPoint(Vec2(0.0f, 0.5f));
    branchLbl->setPosition(Vec2(434.0f, 92.0f));
    addChild(branchLbl, 4);

    const char* branchNames[3] = {"随机", "密林", "暗港"};
    for (int i = 0; i < 3; ++i) {
        branchBtns_[i] = UiTheme::makeButton(branchNames[i], Size(84.0f, 32.0f), [this, i]() {
            AudioManager::instance().playSfx("ui_click");
            setAct1BranchMode(i);
        }, i == act1BranchMode_, 14.5f);
        branchBtns_[i]->setPosition(Vec2(544.0f + i * 94.0f, 92.0f));
        addChild(branchBtns_[i], 4);
    }

    auto* ascLbl = UiTheme::makeLabel("进阶:", 14.5f, theme::kCreamText);
    ascLbl->setAnchorPoint(Vec2(0.0f, 0.5f));
    ascLbl->setPosition(Vec2(874.0f, 92.0f));
    addChild(ascLbl, 4);

    ascMinusBtn_ = UiTheme::makeButton("-", Size(36.0f, 32.0f), [this]() {
        AudioManager::instance().playSfx("ui_click");
        setAscensionLevel(ascensionLevel_ - 1);
    }, false, 18.0f);
    ascMinusBtn_->setPosition(Vec2(950.0f, 92.0f));
    addChild(ascMinusBtn_, 4);

    ascValueLabel_ = UiTheme::makeLabel("A0 · 标准", 14.5f, theme::kGoldText);
    ascValueLabel_->setDimensions(142.0f, 28.0f);
    ascValueLabel_->setHorizontalAlignment(TextHAlignment::CENTER);
    ascValueLabel_->setVerticalAlignment(TextVAlignment::CENTER);
    ascValueLabel_->setOverflow(Label::Overflow::SHRINK);
    ascValueLabel_->setPosition(Vec2(1048.0f, 92.0f));
    addChild(ascValueLabel_, 4);

    ascPlusBtn_ = UiTheme::makeButton("+", Size(36.0f, 32.0f), [this]() {
        AudioManager::instance().playSfx("ui_click");
        setAscensionLevel(ascensionLevel_ + 1);
    }, false, 18.0f);
    ascPlusBtn_->setPosition(Vec2(1146.0f, 92.0f));
    addChild(ascPlusBtn_, 4);

    refreshSeedUi();
    refreshRunSetupUi();
    selectCharacter(CharacterClass::Ironclad);

#if (CC_TARGET_PLATFORM == CC_PLATFORM_WIN32) || (CC_TARGET_PLATFORM == CC_PLATFORM_MAC) || (CC_TARGET_PLATFORM == CC_PLATFORM_LINUX)
    auto* wheelListener = EventListenerMouse::create();
    wheelListener->onMouseScroll = [this](EventMouse* e) {
        if (getChildByName("modal_overlay") || getChildByName("pause_overlay")) return;
        const float delta = e->getScrollY();
        if (std::abs(delta) < 0.001f) return;
        static constexpr CharacterClass kOrder[] = {
            CharacterClass::Ironclad,
            CharacterClass::Silent,
            CharacterClass::Necrobinder,
            CharacterClass::Regent,
            CharacterClass::Defect,
            CharacterClass::Fool,
            CharacterClass::Lumine
        };
        int idx = 0;
        for (int i = 0; i < 7; ++i) {
            if (kOrder[i] == selectedClass_) {
                idx = i;
                break;
            }
        }
        const int step = (delta > 0.0f) ? 1 : -1;
        const int nextIdx = (idx + step + 7) % 7;
        selectCharacter(kOrder[nextIdx]);
        e->stopPropagation();
    };
    _eventDispatcher->addEventListenerWithSceneGraphPriority(wheelListener, this);
#endif

    scheduleUpdate();
    return true;
}

void TitleScene::update(float dt) {
    elapsedTime_ += dt;
    for (auto& em : embers_) {
        if (!em.node) continue;
        Vec2 p = em.node->getPosition();
        p.x += (em.vx + std::sin(elapsedTime_ * 1.8f + em.phase) * 14.0f) * dt;
        p.y += em.vy * dt;
        if (p.y > 740.0f) {
            p.y = -18.0f;
            p.x = 60.0f + std::fmod(p.x + 1180.0f, 1160.0f);
        }
        em.node->setPosition(p);
    }
}

void TitleScene::refreshSeedUi() {
    std::uint64_t parsed = 0;
    const bool hasCustom = SeedCodec::parseSeedString(customSeedInput_, parsed);
    if (seedLabel_) {
        if (hasCustom) {
            seedLabel_->setString("自定义种子解析值: " + std::to_string(parsed));
            seedLabel_->setColor(theme::kGoldText);
        } else {
            seedLabel_->setString("当前随机种子: " + std::to_string(seed_) + " (留空自动)");
            seedLabel_->setColor(theme::kMutedText);
        }
    }
}

void TitleScene::setAct1BranchMode(int mode) {
    act1BranchMode_ = std::clamp(mode, 0, 2);
    auto& r = SceneNavigator::instance().run();
    r.setAct1BranchPreference(act1BranchMode_ != 0,
                              act1BranchMode_ == 2 ? ActId::Underdocks : ActId::Overgrowth);
    refreshRunSetupUi();
}

void TitleScene::setAscensionLevel(int level) {
    ascensionLevel_ = std::clamp(level, 0, 10);
    SceneNavigator::instance().run().setAscensionLevel(ascensionLevel_);
    refreshRunSetupUi();
}

void TitleScene::refreshRunSetupUi() {
    for (int i = 0; i < 3; ++i) {
        setButtonHighlight(branchBtns_[i], i == act1BranchMode_);
    }
    if (ascValueLabel_) {
        ascValueLabel_->setString("A" + std::to_string(ascensionLevel_) + " · " + ascensionHintShort(ascensionLevel_));
        ascValueLabel_->setColor(ascensionLevel_ >= 8 ? theme::kRedText
                                 : ascensionLevel_ > 0 ? theme::kGoldText
                                                       : theme::kMutedText);
    }
    if (ascMinusBtn_) {
        ascMinusBtn_->setEnabled(ascensionLevel_ > 0);
        ascMinusBtn_->setOpacity(ascensionLevel_ > 0 ? 255 : 120);
    }
    if (ascPlusBtn_) {
        ascPlusBtn_->setEnabled(ascensionLevel_ < 10);
        ascPlusBtn_->setOpacity(ascensionLevel_ < 10 ? 255 : 120);
    }
}

void TitleScene::selectCharacter(CharacterClass cls) {
    selectedClass_ = cls;
    if (crestRing_) {
        const int idx = std::clamp(static_cast<int>(cls), 0, 6);
        crestRing_->setPosition(crestPositions_[idx]);
    }

    const std::string heroKey = characterSpriteKey(cls);
    const std::string heroTex = std::string("images/sprites/") + heroKey + ".png";
    if (heroShowcase_) {
        heroShowcase_->stopAllActions();
        Color3B tint = Color3B::WHITE;
        if (!fileExistsTitle(heroTex)) {
            if (cls == CharacterClass::Defect) tint = Color3B(168, 226, 255);
            else if (cls == CharacterClass::Fool) tint = Color3B(255, 222, 168);
        }
        heroShowcase_->setColor(tint);
        bool animated = false;
        heroShowcase_->setAnchorPoint(Vec2(0.5f, 0.0f));
        heroShowcase_->setPosition(Vec2(552.0f, 252.0f));
        if (const auto* spec = SpriteAnimLibrary::instance().findActor(heroKey)) {
            if (auto* idleFrame = SpriteAnimLibrary::instance().buildIdleFrame(*spec)) {
                heroShowcase_->setSpriteFrame(idleFrame);
                const float baseScale = 0.94f * (256.0f / std::max(120.0f, spec->frameH));
                heroShowcase_->setScale(baseScale);
                if (auto* clip = SpriteAnimLibrary::instance().buildClipAction(*spec, "idle", 0.85f)) {
                    auto* rep = RepeatForever::create(clip);
                    rep->setTag(9101);
                    heroShowcase_->runAction(rep);
                    animated = true;
                }
            }
        }
        if (!animated && fileExistsTitle(heroTex)) {
            if (auto* tex = Director::getInstance()->getTextureCache()->addImage(heroTex)) {
                heroShowcase_->setTexture(tex);
                heroShowcase_->setTextureRect(Rect(Vec2::ZERO, tex->getContentSize()));
                const float baseScale = 0.82f * (280.0f / std::max(120.0f, tex->getContentSize().height));
                heroShowcase_->setScale(baseScale);
                heroShowcase_->runAction(RepeatForever::create(Sequence::create(
                    ScaleTo::create(1.5f, baseScale * 1.018f, baseScale * 0.982f),
                    ScaleTo::create(1.5f, baseScale * 0.982f, baseScale * 1.018f),
                    nullptr)));
            }
        }
    }

    const char* starterRelicId = characterStarterRelic(cls);
    std::string relicTex = "images/relics/relic_" + std::string(starterRelicId) + ".png";
    if (!fileExistsTitle(relicTex)) {
        if (cls == CharacterClass::Regent) relicTex = "images/relics/relic_crown_of_stars.png";
        else if (cls == CharacterClass::Defect) relicTex = "images/relics/relic_crown_of_stars.png";
        else if (cls == CharacterClass::Fool) relicTex = "images/relics/relic_ring_of_the_snake.png";
        else if (cls == CharacterClass::Lumine) relicTex = "images/relics/relic_crown_of_stars.png";
        else relicTex = "images/relics/relic_burning_blood.png";
    }
    if (starterRelicIcon_ && fileExistsTitle(relicTex)) {
        if (auto* tex = Director::getInstance()->getTextureCache()->addImage(relicTex)) {
            starterRelicIcon_->setTexture(tex);
        }
    }

    if (cls == CharacterClass::Ironclad) {
        if (heroNameLabel_) { heroNameLabel_->setString("铁甲战士"); heroNameLabel_->setColor(theme::kGoldText); }
        if (heroMetaLabel_) heroMetaLabel_->setString("最大生命: 80   ·   初始金币: 99   ·   初始牌组: 10");
        if (starterRelicLabel_) starterRelicLabel_->setString("燃烧之血：每场战斗结束时回复 6 点生命。");
        if (charDescLabel_) {
            charDescLabel_->setString("高塔魔鬼军团最后的幸存战士，出卖灵魂换取强大恶魔之力。擅长高额格挡、力量爆发与消耗引擎。");
            charDescLabel_->setColor(Color3B(248, 214, 148));
        }
    } else if (cls == CharacterClass::Silent) {
        if (heroNameLabel_) { heroNameLabel_->setString("静默猎手"); heroNameLabel_->setColor(theme::kGreenText); }
        if (heroMetaLabel_) heroMetaLabel_->setString("最大生命: 70   ·   初始金币: 99   ·   初始牌组: 12");
        if (starterRelicLabel_) starterRelicLabel_->setString("蛇之戒指：每场战斗第一回合额外抽 2 张牌。");
        if (charDescLabel_) {
            charDescLabel_->setString("来自迷雾沼泽的女刺客，以淬毒与灵巧闻名。擅长剧毒叠加、0费小刀连击与灵活滤牌弃牌。");
            charDescLabel_->setColor(Color3B(148, 240, 172));
        }
    } else if (cls == CharacterClass::Necrobinder) {
        if (heroNameLabel_) { heroNameLabel_->setString("亡灵契约师"); heroNameLabel_->setColor(Color3B(202, 148, 255)); }
        if (heroMetaLabel_) heroMetaLabel_->setString("最大生命: 66   ·   初始金币: 99   ·   初始牌组: 10");
        if (starterRelicLabel_) starterRelicLabel_->setString("束魂护符匣：每回合开始时，召唤 1 点奥斯蒂。");
        if (charDescLabel_) {
            charDescLabel_->setString("携巨型骷髅手【奥斯蒂】并肩作战的冥界巫妖。擅长召唤护主、叠层【厄运】处决及【魂魄】过牌流。");
            charDescLabel_->setColor(Color3B(216, 178, 255));
        }
    } else if (cls == CharacterClass::Regent) {
        if (heroNameLabel_) { heroNameLabel_->setString("储君"); heroNameLabel_->setColor(Color3B(132, 210, 255)); }
        if (heroMetaLabel_) heroMetaLabel_->setString("最大生命: 75   ·   初始金币: 99   ·   初始牌组: 10");
        if (starterRelicLabel_) starterRelicLabel_->setString("神圣王权：每场战斗开始时获得 3 颗跨回合保留的星辰。");
        if (charDescLabel_) {
            charDescLabel_->setString("高傲的异星皇族，能积攒跨回合不灭的【星辰】资源，并反复【锻造】专属兵器【君主之刃】斩灭强敌。");
            charDescLabel_->setColor(Color3B(156, 222, 255));
        }
    } else if (cls == CharacterClass::Defect) {
        if (heroNameLabel_) { heroNameLabel_->setString("故障机器人"); heroNameLabel_->setColor(Color3B(108, 232, 255)); }
        if (heroMetaLabel_) heroMetaLabel_->setString("最大生命: 75   ·   初始金币: 99   ·   初始牌组: 10");
        if (starterRelicLabel_) starterRelicLabel_->setString("破损核心：战斗开始时引导 1 个闪电充能球。");
        if (charDescLabel_) {
            charDescLabel_->setString("觉醒自我意识的古老自动机。操控闪电、冰霜、黑暗、等离子与琉璃五种【充能球】，以【集中】放大毁灭连携。");
            charDescLabel_->setColor(Color3B(148, 234, 255));
        }
    } else if (cls == CharacterClass::Fool) {
        if (heroNameLabel_) { heroNameLabel_->setString("弄臣"); heroNameLabel_->setColor(Color3B(255, 206, 108)); }
        if (heroMetaLabel_) heroMetaLabel_->setString("最大生命: 77   ·   初始金币: 99   ·   初始牌组: 10");
        if (starterRelicLabel_) starterRelicLabel_->setString("歌谣长弓：战斗开始时获得箭矢，擅长【射击】与【拔矢】连击。");
        if (charDescLabel_) {
            charDescLabel_->setString("嬉笑怒骂的流浪弓手，以【箭矢】和【瞄准】将敌人钉满利箭【穿刺】，再通过连击或技能瞬间【拔矢】回收爆发！");
            charDescLabel_->setColor(Color3B(255, 222, 152));
        }
    } else {
        if (heroNameLabel_) { heroNameLabel_->setString("荧"); heroNameLabel_->setColor(Color3B(236, 228, 255)); }
        if (heroMetaLabel_) heroMetaLabel_->setString("最大生命: 74   ·   初始金币: 99   ·   初始牌组: 10");
        if (starterRelicLabel_) starterRelicLabel_->setString("七天神像的共鸣：战斗开始获得 2 点元素精通，随机附着 1U 火/水/冰/雷。");
        if (charDescLabel_) {
            charDescLabel_->setString("来自异世界的旅行者，可引动风、岩、雷、草、水、火、冰七种元素，触发蒸发、融化、超载、扩散、结晶、激化与绽放等全部元素反应！");
            charDescLabel_->setColor(Color3B(212, 232, 255));
        }
    }
}

} // namespace spire
