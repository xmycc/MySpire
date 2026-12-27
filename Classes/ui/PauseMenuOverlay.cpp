#include "ui/PauseMenuOverlay.h"
#include "core/model/DeveloperApi.h"
#include "core/model/Types.h"
#include "scenes/SceneNavigator.h"
#include "ui/AudioManager.h"
#include "ui/UiTheme.h"

#include <algorithm>
#include <cmath>

USING_NS_CC;

namespace spire {

PauseMenuOverlay* PauseMenuOverlay::create(bool inRunMode, std::function<void()> onClosed) {
    auto* ov = new (std::nothrow) PauseMenuOverlay();
    if (ov && ov->init(inRunMode, std::move(onClosed))) {
        ov->autorelease();
        return ov;
    }
    delete ov;
    return nullptr;
}

bool PauseMenuOverlay::init(bool inRunMode, std::function<void()> onClosed) {
    if (!Node::init()) return false;
    inRunMode_ = inRunMode;
    onClosed_ = std::move(onClosed);
    setName("pause_overlay");
    setContentSize(Size(theme::kDesignW, theme::kDesignH));

    // Dim full-screen modal backdrop that swallows all clicks/touches
    auto* blocker = LayerColor::create(Color4B(4, 6, 12, 208), theme::kDesignW, theme::kDesignH);
    addChild(blocker, 0);

    auto touchListener = EventListenerTouchOneByOne::create();
    touchListener->setSwallowTouches(true);
    touchListener->onTouchBegan = [](Touch*, Event*) { return true; };
    _eventDispatcher->addEventListenerWithSceneGraphPriority(touchListener, blocker);
    UiTheme::blockMouseWheelPropagation(blocker);

    const float panelH = inRunMode_ ? 668.0f : 560.0f;
    auto* panel = UiTheme::makePanel(Size(620.0f, panelH));
    panel->setPosition(Vec2(theme::kDesignW * 0.5f, theme::kDesignH * 0.5f));
    addChild(panel, 1);

    const float topY = theme::kDesignH * 0.5f + panelH * 0.5f;
    auto* title = UiTheme::makeLabel(inRunMode_ ? "游 戏 暂 停" : "游 戏 设 置", 32.0f, theme::kGoldText);
    title->setPosition(Vec2(theme::kDesignW * 0.5f, topY - 38.0f));
    addChild(title, 2);

    float rowY = topY - 92.0f;
    if (inRunMode_) {
        const auto& run = SceneNavigator::instance().run();
        const auto& lp = run.localPlayer();
        const std::string sub = (run.isMultiplayer() ? "[联机] " : "") +
                                std::string(characterNameCn(lp.characterClass)) +
                                "  ·  " + actNameCn(run.currentAct()) +
                                " 第 " + std::to_string(run.currentFloor()) +
                                " 层  ·  生命 " + std::to_string(lp.hp()) + "/" + std::to_string(lp.maxHp()) +
                                "  ·  种子 " + std::to_string(run.rng().masterSeed());
        auto* subLbl = UiTheme::makeLabel(sub, 15.0f, theme::kCreamText);
        subLbl->setDimensions(564.0f, 24.0f);
        subLbl->setHorizontalAlignment(TextHAlignment::CENTER);
        subLbl->setVerticalAlignment(TextVAlignment::CENTER);
        subLbl->setOverflow(Label::Overflow::SHRINK);
        subLbl->setPosition(Vec2(theme::kDesignW * 0.5f, topY - 72.0f));
        addChild(subLbl, 2);
        rowY = topY - 110.0f;
    }

    auto makeToggleRow = [&](const std::string& labelText, Label*& outValLbl, std::function<void()> onToggle) {
        auto* rowBg = DrawNode::create();
        rowBg->drawSolidRect(Vec2(390.0f, rowY - 19.0f), Vec2(890.0f, rowY + 19.0f), Color4F(0.08f, 0.09f, 0.14f, 0.78f));
        rowBg->drawRect(Vec2(390.0f, rowY - 19.0f), Vec2(890.0f, rowY + 19.0f), Color4F(0.45f, 0.38f, 0.25f, 0.48f));
        addChild(rowBg, 2);

        auto* lbl = UiTheme::makeLabel(labelText, 18.0f, theme::kCreamText);
        lbl->setAnchorPoint(Vec2(0.0f, 0.5f));
        lbl->setPosition(Vec2(414.0f, rowY));
        addChild(lbl, 3);

        auto* btn = UiTheme::makeButton("开启", Size(162.0f, 32.0f), [this, onToggle]() {
            onToggle();
            refreshToggles();
        }, false, 15.5f);
        btn->setPosition(Vec2(792.0f, rowY));
        addChild(btn, 3);
        outValLbl = dynamic_cast<Label*>(btn->getChildByName("btn_label"));
        rowY -= 46.0f;
    };

    auto makeVolumeRow = [&](const std::string& labelText,
                             DrawNode*& outBar,
                             float& outBarY,
                             Label*& outPctLbl,
                             std::function<float()> getVol,
                             std::function<void(float, bool)> setVol,
                             bool previewSfx) {
        const float y = rowY;
        outBarY = y;
        auto* rowBg = DrawNode::create();
        rowBg->drawSolidRect(Vec2(390.0f, y - 19.0f), Vec2(890.0f, y + 19.0f), Color4F(0.08f, 0.09f, 0.14f, 0.78f));
        rowBg->drawRect(Vec2(390.0f, y - 19.0f), Vec2(890.0f, y + 19.0f), Color4F(0.45f, 0.38f, 0.25f, 0.48f));
        addChild(rowBg, 2);

        auto* lbl = UiTheme::makeLabel(labelText, 18.0f, theme::kCreamText);
        lbl->setAnchorPoint(Vec2(0.0f, 0.5f));
        lbl->setPosition(Vec2(414.0f, y));
        addChild(lbl, 3);

        auto* minusBtn = UiTheme::makeButton("-", Size(36.0f, 30.0f), [this, getVol, setVol, previewSfx]() {
            const float next = std::clamp(std::round((getVol() - 0.10f) * 100.0f) / 100.0f, 0.0f, 1.0f);
            setVol(next, true);
            refreshToggles();
            if (previewSfx) AudioManager::instance().playSfx("ui_click");
        }, false, 20.0f);
        minusBtn->setPosition(Vec2(638.0f, y));
        addChild(minusBtn, 3);

        auto* bar = DrawNode::create();
        addChild(bar, 3);
        outBar = bar;

        static constexpr float kBarX0 = 666.0f;
        static constexpr float kBarW = 116.0f;
        auto* barTouch = EventListenerTouchOneByOne::create();
        barTouch->setSwallowTouches(true);
        barTouch->onTouchBegan = [this, y, setVol](Touch* touch, Event*) {
            const Vec2 pt = convertToNodeSpace(touch->getLocation());
            if (pt.x < kBarX0 - 4.0f || pt.x > kBarX0 + kBarW + 4.0f ||
                pt.y < y - 15.0f || pt.y > y + 15.0f) {
                return false;
            }
            const float t = std::clamp((pt.x - kBarX0) / kBarW, 0.0f, 1.0f);
            setVol(std::round(t * 100.0f) / 100.0f, false);
            refreshToggles();
            return true;
        };
        barTouch->onTouchMoved = [this, setVol](Touch* touch, Event*) {
            const Vec2 pt = convertToNodeSpace(touch->getLocation());
            const float t = std::clamp((pt.x - kBarX0) / kBarW, 0.0f, 1.0f);
            setVol(std::round(t * 100.0f) / 100.0f, false);
            refreshToggles();
        };
        barTouch->onTouchEnded = [this, setVol, previewSfx](Touch* touch, Event*) {
            const Vec2 pt = convertToNodeSpace(touch->getLocation());
            const float t = std::clamp((pt.x - kBarX0) / kBarW, 0.0f, 1.0f);
            setVol(std::round(t * 100.0f) / 100.0f, true);
            refreshToggles();
            if (previewSfx) AudioManager::instance().playSfx("ui_click");
        };
        _eventDispatcher->addEventListenerWithSceneGraphPriority(barTouch, bar);

        auto* pct = UiTheme::makeLabel("100%", 15.0f, theme::kCreamText);
        pct->setDimensions(50.0f, 24.0f);
        pct->setHorizontalAlignment(TextHAlignment::CENTER);
        pct->setVerticalAlignment(TextVAlignment::CENTER);
        pct->setPosition(Vec2(814.0f, y));
        addChild(pct, 3);
        outPctLbl = pct;

        auto* plusBtn = UiTheme::makeButton("+", Size(36.0f, 30.0f), [this, getVol, setVol, previewSfx]() {
            const float next = std::clamp(std::round((getVol() + 0.10f) * 100.0f) / 100.0f, 0.0f, 1.0f);
            setVol(next, true);
            refreshToggles();
            if (previewSfx) AudioManager::instance().playSfx("ui_click");
        }, false, 20.0f);
        plusBtn->setPosition(Vec2(864.0f, y));
        addChild(plusBtn, 3);

        rowY -= 46.0f;
    };

#if (CC_TARGET_PLATFORM == CC_PLATFORM_WIN32) || (CC_TARGET_PLATFORM == CC_PLATFORM_MAC) || (CC_TARGET_PLATFORM == CC_PLATFORM_LINUX)
    makeToggleRow("显示模式", displayValLabel_, []() {
        SceneNavigator::instance().toggleFullscreen();
    });
#endif

    makeToggleRow("快速模式 (战斗2倍速)", fastModeValLabel_, []() {
        auto& nav = SceneNavigator::instance();
        nav.settings().fastMode = !nav.settings().fastMode;
        nav.saveSettings();
    });

    makeToggleRow("受击屏幕震动", shakeValLabel_, []() {
        auto& nav = SceneNavigator::instance();
        nav.settings().screenShake = !nav.settings().screenShake;
        nav.saveSettings();
    });

    makeToggleRow("战斗状态提示窗", tooltipValLabel_, []() {
        auto& nav = SceneNavigator::instance();
        nav.settings().showHoverTooltip = !nav.settings().showHoverTooltip;
        nav.saveSettings();
    });

    makeToggleRow("音频静音", muteValLabel_, []() {
        auto& nav = SceneNavigator::instance();
        nav.settings().audioMuted = !nav.settings().audioMuted;
        AudioManager::instance().setMuted(nav.settings().audioMuted);
        nav.saveSettings();
        if (!nav.settings().audioMuted) {
            AudioManager::instance().playSfx("ui_click");
        }
    });

    makeVolumeRow("背景音乐音量",
                  bgmVolBar_,
                  bgmVolBarY_,
                  bgmVolValLabel_,
                  []() { return SceneNavigator::instance().settings().bgmVolume; },
                  [](float v, bool save) {
                      auto& nav = SceneNavigator::instance();
                      nav.settings().bgmVolume = std::clamp(v, 0.0f, 1.0f);
                      AudioManager::instance().setBgmVolume(nav.settings().bgmVolume);
                      if (save) nav.saveSettings();
                  },
                  false);

    makeVolumeRow("音效音量",
                  sfxVolBar_,
                  sfxVolBarY_,
                  sfxVolValLabel_,
                  []() { return SceneNavigator::instance().settings().sfxVolume; },
                  [](float v, bool save) {
                      auto& nav = SceneNavigator::instance();
                      nav.settings().sfxVolume = std::clamp(v, 0.0f, 1.0f);
                      AudioManager::instance().setSfxVolume(nav.settings().sfxVolume);
                      if (save) nav.saveSettings();
                  },
                  true);

    if (inRunMode_) {
        rowY -= 12.0f;
        auto* resumeBtn = UiTheme::makeButton("继续游戏", Size(360.0f, 44.0f), [this]() {
            closeSelf();
        }, true, 20.0f);
        resumeBtn->setPosition(Vec2(theme::kDesignW * 0.5f, rowY));
        addChild(resumeBtn, 3);
        rowY -= 52.0f;

        const bool isCoop = SceneNavigator::instance().run().isMultiplayer();
        auto* saveQuitBtn = UiTheme::makeButton(isCoop ? "断开联机并返回主菜单" : "保存并暂离 (返回主菜单)", Size(360.0f, 42.0f), []() {
            SceneNavigator::instance().saveAndReturnToTitle();
        }, false, 18.0f);
        saveQuitBtn->setPosition(Vec2(theme::kDesignW * 0.5f, rowY));
        addChild(saveQuitBtn, 3);
        rowY -= 48.0f;

        auto* abandonBtn = UiTheme::makeButton("放弃本次冒险", Size(360.0f, 38.0f), [this]() {
            if (!abandonConfirm_) {
                abandonConfirm_ = true;
                if (abandonLabel_) {
                    abandonLabel_->setString("确认放弃？(再次点击放弃)");
                    abandonLabel_->setColor(theme::kRedText);
                }
            } else {
                SceneNavigator::instance().abandonRun();
            }
        }, false, 17.0f);
        abandonBtn->setPosition(Vec2(theme::kDesignW * 0.5f, rowY));
        addChild(abandonBtn, 3);
        abandonLabel_ = dynamic_cast<Label*>(abandonBtn->getChildByName("btn_label"));
        rowY -= 48.0f;
    } else {
        rowY -= 14.0f;
        auto* closeBtn = UiTheme::makeButton("保存并关闭", Size(260.0f, 46.0f), [this]() {
            closeSelf();
        }, true, 19.5f);
        closeBtn->setPosition(Vec2(theme::kDesignW * 0.5f, rowY));
        addChild(closeBtn, 3);
        rowY -= 56.0f;
    }

#if (CC_TARGET_PLATFORM == CC_PLATFORM_ANDROID) || (CC_TARGET_PLATFORM == CC_PLATFORM_IOS)
    auto* reloadBtn = UiTheme::makeButton("开发者：热重载配置与 Mod", Size(360.0f, 36.0f), [this]() {
#else
    auto* reloadBtn = UiTheme::makeButton("开发者：热重载配置与 Mod (F5)", Size(360.0f, 36.0f), [this]() {
#endif
        std::string summary;
        const bool ok = DeveloperApi::reloadContentAndMods(&summary);
        if (auto* old = getChildByName("dev_reload_msg")) old->removeFromParent();
        auto* msg = UiTheme::makeLabel(summary, 14.5f, ok ? theme::kGreenText : theme::kRedText);
        msg->setDimensions(560.0f, 22.0f);
        msg->setHorizontalAlignment(TextHAlignment::CENTER);
        msg->setOverflow(Label::Overflow::SHRINK);
        msg->setName("dev_reload_msg");
        msg->setPosition(Vec2(theme::kDesignW * 0.5f, theme::kDesignH * 0.5f - (inRunMode_ ? 304.0f : 246.0f)));
        addChild(msg, 5);
    }, false, 15.0f);
    reloadBtn->setPosition(Vec2(theme::kDesignW * 0.5f, rowY));
    addChild(reloadBtn, 3);

#if (CC_TARGET_PLATFORM == CC_PLATFORM_WIN32) || (CC_TARGET_PLATFORM == CC_PLATFORM_MAC) || (CC_TARGET_PLATFORM == CC_PLATFORM_LINUX)
    auto* resizeListener = EventListenerCustom::create(GLViewImpl::EVENT_WINDOW_RESIZED, [this](EventCustom*) {
        refreshToggles();
    });
    _eventDispatcher->addEventListenerWithSceneGraphPriority(resizeListener, this);
#endif

    refreshToggles();
    return true;
}

void PauseMenuOverlay::refreshToggles() {
    const auto& nav = SceneNavigator::instance();
    const auto& st = nav.settings();
    if (displayValLabel_) {
        displayValLabel_->setString(nav.isFullscreen() ? "全屏模式" : "窗口 1280×720");
        displayValLabel_->setColor(theme::kCreamText);
    }
    if (fastModeValLabel_) {
        fastModeValLabel_->setString(st.fastMode ? "开启 (2x)" : "关闭");
        fastModeValLabel_->setColor(st.fastMode ? theme::kGreenText : theme::kMutedText);
    }
    if (shakeValLabel_) {
        shakeValLabel_->setString(st.screenShake ? "开启" : "关闭");
        shakeValLabel_->setColor(st.screenShake ? theme::kGreenText : theme::kMutedText);
    }
    if (tooltipValLabel_) {
        tooltipValLabel_->setString(st.showHoverTooltip ? "开启" : "关闭");
        tooltipValLabel_->setColor(st.showHoverTooltip ? theme::kGreenText : theme::kMutedText);
    }
    if (muteValLabel_) {
        muteValLabel_->setString(st.audioMuted ? "已静音" : "正常播放");
        muteValLabel_->setColor(st.audioMuted ? theme::kRedText : theme::kGreenText);
    }

    auto drawVolumeBar = [&](DrawNode* bar, float y, Label* pctLbl, float rawVol) {
        const float vol = std::clamp(rawVol, 0.0f, 1.0f);
        if (pctLbl) {
            const int pct = static_cast<int>(std::round(vol * 100.0f));
            pctLbl->setString(std::to_string(pct) + "%");
            pctLbl->setColor(st.audioMuted ? theme::kMutedText : theme::kCreamText);
        }
        if (!bar) return;
        static constexpr float kBarX0 = 666.0f;
        static constexpr float kBarW = 116.0f;
        constexpr float kBarHalfH = 6.0f;
        bar->clear();
        bar->drawSolidRect(Vec2(kBarX0, y - kBarHalfH),
                           Vec2(kBarX0 + kBarW, y + kBarHalfH),
                           Color4F(0.05f, 0.06f, 0.10f, 0.95f));
        const float fillW = kBarW * vol;
        if (fillW > 0.5f) {
            const Color4F fillCol = st.audioMuted
                                        ? Color4F(0.45f, 0.45f, 0.48f, 0.72f)
                                        : Color4F(0.92f, 0.74f, 0.30f, 0.92f);
            bar->drawSolidRect(Vec2(kBarX0, y - kBarHalfH),
                               Vec2(kBarX0 + fillW, y + kBarHalfH),
                               fillCol);
        }
        bar->drawRect(Vec2(kBarX0, y - kBarHalfH),
                      Vec2(kBarX0 + kBarW, y + kBarHalfH),
                      Color4F(0.62f, 0.52f, 0.32f, 0.85f));
        const float knobX = kBarX0 + fillW;
        bar->drawSolidRect(Vec2(knobX - 3.0f, y - 9.0f),
                           Vec2(knobX + 3.0f, y + 9.0f),
                           st.audioMuted ? Color4F(0.60f, 0.60f, 0.62f, 0.95f)
                                         : Color4F(0.98f, 0.90f, 0.68f, 1.0f));
    };

    drawVolumeBar(bgmVolBar_, bgmVolBarY_, bgmVolValLabel_, st.bgmVolume);
    drawVolumeBar(sfxVolBar_, sfxVolBarY_, sfxVolValLabel_, st.sfxVolume);
}

void PauseMenuOverlay::closeSelf() {
    auto cb = std::move(onClosed_);
    removeFromParent();
    if (cb) cb();
}

} // namespace spire
