#include "scenes/TitleScene.h"
#include "core/generic/Random.h"
#include "core/model/ContentDatabase.h"
#include "scenes/SceneNavigator.h"
#include "ui/DeckViewerOverlay.h"
#include "ui/SpriteAnimator.h"
#include "ui/UiTheme.h"
#include <chrono>
#include <cmath>
#include <cstdlib>

USING_NS_CC;

namespace spire {

Scene* TitleScene::createScene() {
    return TitleScene::create();
}

bool TitleScene::init() {
    if (!Scene::init()) return false;

    seed_ = static_cast<std::uint64_t>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count() & 0xFFFFFFFFULL);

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

    auto* subTitle = UiTheme::makeLabel("SLAY THE SPIRE  ·  第一幕：塔底", 18.0f, theme::kCreamText);
    subTitle->setPosition(Vec2(640.0f, 574.0f));
    addChild(subTitle, 3);

    // Classic Left Menu Column: x = 50..374, y = 62..526
    auto* menuPanel = UiTheme::makePanel(Size(324.0f, 464.0f));
    menuPanel->setPosition(Vec2(212.0f, 294.0f));
    menuPanel->setOpacity(228);
    addChild(menuPanel, 2);

    const bool hasSave = SceneNavigator::instance().hasSavedRun();
    const float btnX = 212.0f;

    if (hasSave) {
        auto* contBtn = UiTheme::makeButton("继续上次冒险", Size(256.0f, 44.0f), []() {
            SceneNavigator::instance().continueSavedRun();
        }, true, 19.0f);
        contBtn->setPosition(Vec2(btnX, 474.0f));
        addChild(contBtn, 4);

        const std::string summary = SceneNavigator::instance().savedRunSummary();
        auto* sumLbl = UiTheme::makeLabel(summary.empty() ? "存在未完成的冒险存档" : summary, 12.5f, theme::kGoldText,
                                          TextHAlignment::CENTER, 276.0f);
        sumLbl->setDimensions(276.0f, 28.0f);
        sumLbl->setVerticalAlignment(TextVAlignment::CENTER);
        sumLbl->setOverflow(Label::Overflow::SHRINK);
        sumLbl->setPosition(Vec2(btnX, 438.0f));
        addChild(sumLbl, 4);

        auto* newBtn = UiTheme::makeButton("开始新冒险", Size(256.0f, 42.0f), [this]() {
            std::uint64_t finalSeed = seed_;
            SeedCodec::parseSeedString(customSeedInput_, finalSeed);
            SceneNavigator::instance().startNewRun(finalSeed, selectedClass_);
        }, false, 18.5f);
        newBtn->setPosition(Vec2(btnX, 392.0f));
        addChild(newBtn, 4);

        auto* coopBtn = UiTheme::makeButton("多人联机 (2-4人)", Size(256.0f, 42.0f), []() {
            SceneNavigator::instance().gotoMultiplayerLobby();
        }, false, 18.5f);
        coopBtn->setPosition(Vec2(btnX, 340.0f));
        addChild(coopBtn, 4);

        auto* compBtn = UiTheme::makeButton("卡牌图鉴", Size(256.0f, 42.0f), [this]() {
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
        }, false, 18.5f);
        compBtn->setPosition(Vec2(btnX, 288.0f));
        addChild(compBtn, 4);

        auto* settingsBtn = UiTheme::makeButton("游戏设置", Size(256.0f, 42.0f), [this]() {
            SceneNavigator::instance().openSettingsMenu(this);
        }, false, 18.5f);
        settingsBtn->setPosition(Vec2(btnX, 236.0f));
        addChild(settingsBtn, 4);

        auto* quitBtn = UiTheme::makeButton("退出游戏", Size(256.0f, 42.0f), []() {
            Director::getInstance()->end();
        }, false, 18.5f);
        quitBtn->setPosition(Vec2(btnX, 184.0f));
        addChild(quitBtn, 4);
    } else {
        auto* newBtn = UiTheme::makeButton("开始新冒险", Size(256.0f, 48.0f), [this]() {
            std::uint64_t finalSeed = seed_;
            SeedCodec::parseSeedString(customSeedInput_, finalSeed);
            SceneNavigator::instance().startNewRun(finalSeed, selectedClass_);
        }, true, 20.0f);
        newBtn->setPosition(Vec2(btnX, 452.0f));
        addChild(newBtn, 4);

        auto* coopBtn = UiTheme::makeButton("多人联机 (2-4人)", Size(256.0f, 46.0f), []() {
            SceneNavigator::instance().gotoMultiplayerLobby();
        }, false, 19.0f);
        coopBtn->setPosition(Vec2(btnX, 390.0f));
        addChild(coopBtn, 4);

        auto* compBtn = UiTheme::makeButton("卡牌图鉴", Size(256.0f, 44.0f), [this]() {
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
        }, false, 19.0f);
        compBtn->setPosition(Vec2(btnX, 330.0f));
        addChild(compBtn, 4);

        auto* settingsBtn = UiTheme::makeButton("游戏设置", Size(256.0f, 44.0f), [this]() {
            SceneNavigator::instance().openSettingsMenu(this);
        }, false, 19.0f);
        settingsBtn->setPosition(Vec2(btnX, 272.0f));
        addChild(settingsBtn, 4);

        auto* quitBtn = UiTheme::makeButton("退出游戏", Size(256.0f, 44.0f), []() {
            Director::getInstance()->end();
        }, false, 19.0f);
        quitBtn->setPosition(Vec2(btnX, 214.0f));
        addChild(quitBtn, 4);
    }

    auto* keyTip = UiTheme::makeLabel("F11 切换全屏  ·  Esc 打开暂停/设置", 13.0f, theme::kMutedText);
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

    heroShowcase_ = UiTheme::makeSpriteOrFallback("images/sprites/hero_ironclad.png", Size(240, 280), Color4B::GRAY);
    heroShowcase_->setPosition(Vec2(552.0f, 354.0f));
    heroShowcase_->setScale(0.84f);
    addChild(heroShowcase_, 4);
    heroShowcase_->runAction(RepeatForever::create(Sequence::create(
        ScaleTo::create(1.5f, 0.855f, 0.825f),
        ScaleTo::create(1.5f, 0.825f, 0.855f),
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

    // Clean horizontal divider between Hero Info and Character/Seed Bar (y = 202)
    auto* secDiv = DrawNode::create();
    secDiv->drawLine(Vec2(436.0f, 202.0f), Vec2(1196.0f, 202.0f), Color4F(0.66f, 0.54f, 0.34f, 0.52f));
    addChild(secDiv, 3);

    auto* pickHint = UiTheme::makeLabel("选择职业", 16.0f, theme::kCreamText);
    pickHint->setAnchorPoint(Vec2(0.0f, 0.5f));
    pickHint->setPosition(Vec2(446.0f, 148.0f));
    addChild(pickHint, 4);

    // 4 STS1 + STS2 character selection crests cleanly within x = 524..776, y = 88..190
    ironCrestPos_   = Vec2(524.0f, 148.0f);
    silentCrestPos_ = Vec2(608.0f, 148.0f);
    necroCrestPos_  = Vec2(692.0f, 148.0f);
    regentCrestPos_ = Vec2(776.0f, 148.0f);

    crestRing_ = UiTheme::makeSpriteOrFallback("images/map/map_ring.png", Size(88, 88), Color4B::YELLOW);
    crestRing_->setScale(0.78f);
    crestRing_->setPosition(ironCrestPos_);
    crestRing_->runAction(RepeatForever::create(RotateBy::create(12.0f, 360.0f)));
    addChild(crestRing_, 3);

    auto makeCrestBtn = [&](CharacterClass cls, const Vec2& pos, const std::string& tex, const std::string& label) {
        auto* btn = ui::Button::create(tex, tex);
        btn->setPosition(pos);
        btn->setScale(0.45f);
        btn->addClickEventListener([this, cls](Ref*) { selectCharacter(cls); });
        addChild(btn, 4);

        auto* lbl = UiTheme::makeLabel(label, 12.5f, theme::kCreamText);
        lbl->setPosition(Vec2(pos.x, 98.0f));
        addChild(lbl, 4);
    };

    makeCrestBtn(CharacterClass::Ironclad,    ironCrestPos_,   "images/ui/char_btn_ironclad.png",    "铁甲战士");
    makeCrestBtn(CharacterClass::Silent,      silentCrestPos_, "images/ui/char_btn_silent.png",      "静谧猎手");
    makeCrestBtn(CharacterClass::Necrobinder, necroCrestPos_,  "images/ui/char_btn_necrobinder.png", "亡灵契约");
    makeCrestBtn(CharacterClass::Regent,      regentCrestPos_, "images/ui/char_btn_regent.png",      "星穹摄政");

    // Custom Seed Input Box & Reroll cleanly aligned on bottom-right inside heroPanel (x = 840..1186)
    seedLabel_ = UiTheme::makeLabel("随机种子: " + std::to_string(seed_), 13.5f, theme::kMutedText);
    seedLabel_->setAnchorPoint(Vec2(0.0f, 0.5f));
    seedLabel_->setDimensions(340.0f, 22.0f);
    seedLabel_->setVerticalAlignment(TextVAlignment::CENTER);
    seedLabel_->setOverflow(Label::Overflow::SHRINK);
    seedLabel_->setPosition(Vec2(842.0f, 162.0f));
    addChild(seedLabel_, 4);

    const Rect seedBoxRect(840.0f, 104.0f, 222.0f, 38.0f);
    seedBoxBg_ = DrawNode::create();
    addChild(seedBoxBg_, 3);

    seedInputLabel_ = UiTheme::makeLabel("输入自定义种子(可选)", 14.5f, theme::kMutedText);
    seedInputLabel_->setAnchorPoint(Vec2(0.0f, 0.5f));
    seedInputLabel_->setDimensions(206.0f, 30.0f);
    seedInputLabel_->setVerticalAlignment(TextVAlignment::CENTER);
    seedInputLabel_->setOverflow(Label::Overflow::SHRINK);
    seedInputLabel_->setPosition(Vec2(seedBoxRect.origin.x + 8.0f, seedBoxRect.getMidY()));
    addChild(seedInputLabel_, 4);

    auto* seedTouch = EventListenerTouchOneByOne::create();
    seedTouch->onTouchBegan = [this, seedBoxRect](Touch* t, Event*) {
        const Vec2 p = t->getLocation();
        const bool hit = seedBoxRect.containsPoint(p);
        if (seedInputFocused_ != hit) {
            seedInputFocused_ = hit;
            cursorBlinkTimer_ = 0.0f;
            refreshSeedUi();
        }
        return false; // allow buttons behind/elsewhere to receive touches normally
    };
    _eventDispatcher->addEventListenerWithSceneGraphPriority(seedTouch, this);

    auto* seedKb = EventListenerKeyboard::create();
    seedKb->onKeyPressed = [this](EventKeyboard::KeyCode code, Event* e) {
        if (!seedInputFocused_) return;
        if (code == EventKeyboard::KeyCode::KEY_ESCAPE ||
            code == EventKeyboard::KeyCode::KEY_RETURN ||
            code == EventKeyboard::KeyCode::KEY_KP_ENTER) {
            seedInputFocused_ = false;
            refreshSeedUi();
            e->stopPropagation();
            return;
        }
        if (code == EventKeyboard::KeyCode::KEY_BACKSPACE || code == EventKeyboard::KeyCode::KEY_DELETE) {
            if (!customSeedInput_.empty()) {
                customSeedInput_.pop_back();
                refreshSeedUi();
            }
            e->stopPropagation();
            return;
        }
        char typed = '\0';
        const int ci = static_cast<int>(code);
        if (ci >= static_cast<int>(EventKeyboard::KeyCode::KEY_0) &&
            ci <= static_cast<int>(EventKeyboard::KeyCode::KEY_9)) {
            typed = static_cast<char>('0' + (ci - static_cast<int>(EventKeyboard::KeyCode::KEY_0)));
        } else if (ci >= static_cast<int>(EventKeyboard::KeyCode::KEY_A) &&
                   ci <= static_cast<int>(EventKeyboard::KeyCode::KEY_Z)) {
            typed = static_cast<char>('A' + (ci - static_cast<int>(EventKeyboard::KeyCode::KEY_A)));
        } else if (ci >= static_cast<int>(EventKeyboard::KeyCode::KEY_CAPITAL_A) &&
                   ci <= static_cast<int>(EventKeyboard::KeyCode::KEY_CAPITAL_Z)) {
            typed = static_cast<char>('A' + (ci - static_cast<int>(EventKeyboard::KeyCode::KEY_CAPITAL_A)));
        } else if (code == EventKeyboard::KeyCode::KEY_MINUS) {
            typed = '-';
        } else if (code == EventKeyboard::KeyCode::KEY_UNDERSCORE) {
            typed = '_';
        }
        if (typed != '\0' && customSeedInput_.size() < 18) {
            customSeedInput_.push_back(typed);
            cursorBlinkTimer_ = 0.0f;
            refreshSeedUi();
            e->stopPropagation();
        }
    };
    _eventDispatcher->addEventListenerWithSceneGraphPriority(seedKb, this);

    auto* rerollBtn = UiTheme::makeButton("换个种子", Size(106.0f, 38.0f), [this]() {
        seed_ = (seed_ * 6364136223846793005ULL + 1442695040888963407ULL) & 0xFFFFFFFFULL;
        customSeedInput_.clear();
        seedInputFocused_ = false;
        refreshSeedUi();
    }, false, 14.5f);
    rerollBtn->setPosition(Vec2(1130.0f, 123.0f));
    addChild(rerollBtn, 4);

    refreshSeedUi();

    selectCharacter(CharacterClass::Ironclad);

    auto* wheelListener = EventListenerMouse::create();
    wheelListener->onMouseScroll = [this](EventMouse* e) {
        if (getChildByName("modal_overlay") || getChildByName("pause_overlay")) return;
        const float delta = e->getScrollY();
        if (std::abs(delta) < 0.001f) return;
        static constexpr CharacterClass kOrder[] = {
            CharacterClass::Ironclad,
            CharacterClass::Silent,
            CharacterClass::Necrobinder,
            CharacterClass::Regent
        };
        int idx = 0;
        for (int i = 0; i < 4; ++i) {
            if (kOrder[i] == selectedClass_) {
                idx = i;
                break;
            }
        }
        const int step = (delta > 0.0f) ? 1 : -1;
        const int nextIdx = (idx + step + 4) % 4;
        selectCharacter(kOrder[nextIdx]);
        e->stopPropagation();
    };
    _eventDispatcher->addEventListenerWithSceneGraphPriority(wheelListener, this);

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
    if (seedInputFocused_) {
        const bool prevBlink = (static_cast<int>(cursorBlinkTimer_ * 2.0f) % 2 == 0);
        cursorBlinkTimer_ += dt;
        const bool curBlink = (static_cast<int>(cursorBlinkTimer_ * 2.0f) % 2 == 0);
        if (prevBlink != curBlink) {
            refreshSeedUi();
        }
    }
}

void TitleScene::refreshSeedUi() {
    if (seedBoxBg_) {
        seedBoxBg_->clear();
        const Vec2 bl(840.0f, 104.0f);
        const Vec2 tr(1062.0f, 142.0f);
        seedBoxBg_->drawSolidRect(bl, tr, Color4F(0.06f, 0.08f, 0.13f, 0.94f));
        seedBoxBg_->drawRect(bl, tr, seedInputFocused_ ? Color4F(0.95f, 0.78f, 0.30f, 0.98f)
                                                       : Color4F(0.45f, 0.40f, 0.30f, 0.85f));
    }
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
    if (seedInputLabel_) {
        const bool showCaret = seedInputFocused_ && (static_cast<int>(cursorBlinkTimer_ * 2.0f) % 2 == 0);
        if (customSeedInput_.empty() && !seedInputFocused_) {
            seedInputLabel_->setString("点击输入自定义种子...");
            seedInputLabel_->setColor(theme::kMutedText);
        } else {
            seedInputLabel_->setString(customSeedInput_ + (showCaret ? "|" : ""));
            seedInputLabel_->setColor(theme::kCreamText);
        }
    }
}

void TitleScene::selectCharacter(CharacterClass cls) {
    selectedClass_ = cls;
    if (crestRing_) {
        Vec2 ringPos = ironCrestPos_;
        if (cls == CharacterClass::Silent) ringPos = silentCrestPos_;
        else if (cls == CharacterClass::Necrobinder) ringPos = necroCrestPos_;
        else if (cls == CharacterClass::Regent) ringPos = regentCrestPos_;
        crestRing_->setPosition(ringPos);
    }

    const std::string heroKey = characterSpriteKey(cls);
    const std::string heroTex = std::string("images/sprites/") + heroKey + ".png";
    if (heroShowcase_) {
        heroShowcase_->stopAllActions();
        bool animated = false;
        if (const auto* spec = SpriteAnimLibrary::instance().findActor(heroKey)) {
            if (auto* idleFrame = SpriteAnimLibrary::instance().buildIdleFrame(*spec)) {
                heroShowcase_->setSpriteFrame(idleFrame);
                heroShowcase_->setScale(0.84f * (224.0f / std::max(120.0f, spec->frameH)));
                if (auto* clip = SpriteAnimLibrary::instance().buildClipAction(*spec, "idle", 0.85f)) {
                    auto* rep = RepeatForever::create(clip);
                    rep->setTag(9101);
                    heroShowcase_->runAction(rep);
                    animated = true;
                }
            }
        }
        if (!animated) {
            if (auto* tex = Director::getInstance()->getTextureCache()->addImage(heroTex)) {
                heroShowcase_->setTexture(tex);
                heroShowcase_->setTextureRect(Rect(Vec2::ZERO, tex->getContentSize()));
                heroShowcase_->setScale(0.84f);
                heroShowcase_->runAction(RepeatForever::create(Sequence::create(
                    ScaleTo::create(1.5f, 0.855f, 0.825f),
                    ScaleTo::create(1.5f, 0.825f, 0.855f),
                    nullptr)));
            }
        }
    }

    std::string relicTex = "images/relics/relic_burning_blood.png";
    if (cls == CharacterClass::Silent) relicTex = "images/relics/relic_ring_of_the_snake.png";
    else if (cls == CharacterClass::Necrobinder) relicTex = "images/relics/relic_bound_phylactery.png";
    else if (cls == CharacterClass::Regent) relicTex = "images/relics/relic_crown_of_stars.png";
    if (starterRelicIcon_) {
        if (auto* tex = Director::getInstance()->getTextureCache()->addImage(relicTex)) {
            starterRelicIcon_->setTexture(tex);
        }
    }

    if (cls == CharacterClass::Ironclad) {
        if (heroNameLabel_) {
            heroNameLabel_->setString("铁甲战士");
            heroNameLabel_->setColor(theme::kGoldText);
        }
        if (heroMetaLabel_) heroMetaLabel_->setString("最大生命: 80   ·   初始金币: 99   ·   初始牌组: 10");
        if (starterRelicLabel_) starterRelicLabel_->setString("燃烧之血：每场战斗结束时回复 6 点生命。");
        if (charDescLabel_) {
            charDescLabel_->setString("高塔魔鬼军团最后的幸存战士，出卖灵魂换取强大恶魔之力。擅长高额格挡、力量爆发与消耗引擎。");
            charDescLabel_->setColor(Color3B(248, 214, 148));
        }
    } else if (cls == CharacterClass::Silent) {
        if (heroNameLabel_) {
            heroNameLabel_->setString("静谧猎手");
            heroNameLabel_->setColor(theme::kGreenText);
        }
        if (heroMetaLabel_) heroMetaLabel_->setString("最大生命: 70   ·   初始金币: 99   ·   初始牌组: 12");
        if (starterRelicLabel_) starterRelicLabel_->setString("蛇之戒指：每场战斗第一回合额外抽 2 张牌。");
        if (charDescLabel_) {
            charDescLabel_->setString("来自迷雾沼泽的女刺客，以淬毒与灵巧闻名。擅长剧毒叠加、0费小刀连击与灵活滤牌弃牌。");
            charDescLabel_->setColor(Color3B(148, 240, 172));
        }
    } else if (cls == CharacterClass::Necrobinder) {
        if (heroNameLabel_) {
            heroNameLabel_->setString("亡灵契约师");
            heroNameLabel_->setColor(Color3B(202, 148, 255));
        }
        if (heroMetaLabel_) heroMetaLabel_->setString("最大生命: 66   ·   初始金币: 99   ·   初始牌组: 10");
        if (starterRelicLabel_) starterRelicLabel_->setString("束魂护符匣：每回合开始时，召唤 1 点奥斯蒂。");
        if (charDescLabel_) {
            charDescLabel_->setString("携巨型骷髅手【奥斯蒂】并肩作战的冥界巫妖。擅长召唤护主、叠层【厄运】处决及【魂魄】过牌流。");
            charDescLabel_->setColor(Color3B(216, 178, 255));
        }
    } else {
        if (heroNameLabel_) {
            heroNameLabel_->setString("星穹摄政王");
            heroNameLabel_->setColor(Color3B(132, 210, 255));
        }
        if (heroMetaLabel_) heroMetaLabel_->setString("最大生命: 75   ·   初始金币: 99   ·   初始牌组: 10");
        if (starterRelicLabel_) starterRelicLabel_->setString("星辰王冠：每场战斗开始时获得 3 颗跨回合保留的星辰。");
        if (charDescLabel_) {
            charDescLabel_->setString("高傲的异星皇族，能积攒跨回合不灭的【星辰】资源，并反复【锻造】专属兵器【君主之刃】斩灭强敌。");
            charDescLabel_->setColor(Color3B(156, 222, 255));
        }
    }
}

} // namespace spire
