#include "scenes/SceneNavigator.h"
#include "core/model/DeveloperApi.h"
#include "core/model/SaveManager.h"
#include "scenes/CombatScene.h"
#include "scenes/EventScene.h"
#include "scenes/GameOverScene.h"
#include "scenes/MapScene.h"
#include "scenes/NeowScene.h"
#include "scenes/RestScene.h"
#include "scenes/ShopScene.h"
#include "scenes/TitleScene.h"
#include "scenes/TreasureScene.h"
#include "ui/PauseMenuOverlay.h"
#include "ui/UiTheme.h"

USING_NS_CC;

namespace spire {

SceneNavigator& SceneNavigator::instance() {
    static SceneNavigator nav;
    return nav;
}

std::string SceneNavigator::saveFilePath() const {
    return FileUtils::getInstance()->getWritablePath() + "save_run.json";
}

std::string SceneNavigator::settingsFilePath() const {
    return FileUtils::getInstance()->getWritablePath() + "settings.json";
}

bool SceneNavigator::isActiveRunPhase(RunPhase phase) const noexcept {
    switch (phase) {
        case RunPhase::NeowBlessing:
        case RunPhase::MapScreen:
        case RunPhase::InCombat:
        case RunPhase::PostCombatReward:
        case RunPhase::RestSite:
        case RunPhase::ShopScreen:
        case RunPhase::TreasureRoom:
        case RunPhase::EventRoom:
            return true;
        default:
            return false;
    }
}

void SceneNavigator::loadSettings() {
    settings_.loadFromFile(settingsFilePath());
    if (settings_.fullscreen && !isFullscreen()) {
        toggleFullscreen();
    }
}

void SceneNavigator::saveSettings() const {
    settings_.saveToFile(settingsFilePath());
}

bool SceneNavigator::hasSavedRun() const {
    return SaveManager::hasSaveFile(saveFilePath());
}

std::string SceneNavigator::savedRunSummary() const {
    return SaveManager::peekSavedRunSummary(saveFilePath());
}

void SceneNavigator::saveRun() const {
    if (isActiveRunPhase(run_.phase())) {
        SaveManager::saveToFile(run_, saveFilePath());
    }
}

void SceneNavigator::clearSavedRun() const {
    SaveManager::deleteSaveFile(saveFilePath());
}

void SceneNavigator::startNewRun(std::uint64_t seed, CharacterClass heroClass) {
    run_.startNewRun(seed, heroClass);
    saveRun();
    gotoNeow();
}

bool SceneNavigator::continueSavedRun() {
    std::string err;
    if (!SaveManager::loadFromFile(run_, saveFilePath(), &err)) {
        return false;
    }
    run_.prepareLoadedRoom();
    enterCurrentRoom();
    return true;
}

void SceneNavigator::saveAndReturnToTitle() {
    saveRun();
    gotoTitle();
}

void SceneNavigator::abandonRun() {
    clearSavedRun();
    run_.setPhase(RunPhase::Defeat);
    gotoGameOver(false);
}

bool SceneNavigator::isFullscreen() const {
#if (CC_TARGET_PLATFORM == CC_PLATFORM_WIN32) || (CC_TARGET_PLATFORM == CC_PLATFORM_MAC) || (CC_TARGET_PLATFORM == CC_PLATFORM_LINUX)
    auto* glview = dynamic_cast<GLViewImpl*>(Director::getInstance()->getOpenGLView());
    return glview && glview->isFullscreen();
#else
    return false;
#endif
}

void SceneNavigator::toggleFullscreen() {
#if (CC_TARGET_PLATFORM == CC_PLATFORM_WIN32) || (CC_TARGET_PLATFORM == CC_PLATFORM_MAC) || (CC_TARGET_PLATFORM == CC_PLATFORM_LINUX)
    auto* director = Director::getInstance();
    auto* glview = dynamic_cast<GLViewImpl*>(director->getOpenGLView());
    if (!glview) return;

    if (glview->isFullscreen()) {
        glview->setWindowed(1280, 720);
    } else {
        glview->setFullscreen();
    }
    glview->setDesignResolutionSize(1280.0f, 720.0f, ResolutionPolicy::SHOW_ALL);
    director->setViewport();
    settings_.fullscreen = isFullscreen();
    saveSettings();
    director->getEventDispatcher()->dispatchCustomEvent(GLViewImpl::EVENT_WINDOW_RESIZED, nullptr);
#endif
}

void SceneNavigator::togglePauseMenu(Scene* scene) {
    if (!scene) return;
    if (auto* existing = scene->getChildByName("pause_overlay")) {
        existing->removeFromParent();
        return;
    }
    const bool inRun = isActiveRunPhase(run_.phase()) && (dynamic_cast<TitleScene*>(scene) == nullptr);
    auto* ov = PauseMenuOverlay::create(inRun);
    scene->addChild(ov, 80);
}

void SceneNavigator::openSettingsMenu(Scene* scene) {
    if (!scene) return;
    if (auto* existing = scene->getChildByName("pause_overlay")) {
        existing->removeFromParent();
        return;
    }
    auto* ov = PauseMenuOverlay::create(false);
    scene->addChild(ov, 80);
}

void SceneNavigator::attachGlobalHotkeys(Scene* scene) {
#if (CC_TARGET_PLATFORM == CC_PLATFORM_WIN32) || (CC_TARGET_PLATFORM == CC_PLATFORM_MAC) || (CC_TARGET_PLATFORM == CC_PLATFORM_LINUX)
    auto altHeld = std::make_shared<bool>(false);
    auto* kb = EventListenerKeyboard::create();
    kb->onKeyPressed = [this, scene, altHeld](EventKeyboard::KeyCode code, Event*) {
        if (code == EventKeyboard::KeyCode::KEY_ALT || code == EventKeyboard::KeyCode::KEY_RIGHT_ALT) {
            *altHeld = true;
            return;
        }
        if (code == EventKeyboard::KeyCode::KEY_F11) {
            toggleFullscreen();
        } else if (code == EventKeyboard::KeyCode::KEY_F5) {
            std::string summary;
            const bool ok = DeveloperApi::reloadContentAndMods(&summary);
            if (auto* old = scene->getChildByName("dev_reload_banner")) {
                old->removeFromParent();
            }
            auto* banner = ui::Scale9Sprite::create();
            auto* lbl = UiTheme::makeLabel(summary, 18.0f, ok ? theme::kGreenText : theme::kRedText);
            auto* box = DrawNode::create();
            box->drawSolidRect(Vec2(-360.0f, -20.0f), Vec2(360.0f, 20.0f), Color4F(0.05f, 0.06f, 0.10f, 0.92f));
            box->drawRect(Vec2(-360.0f, -20.0f), Vec2(360.0f, 20.0f), ok ? Color4F(0.35f, 0.85f, 0.45f, 0.95f) : Color4F(0.92f, 0.30f, 0.30f, 0.95f));
            banner->addChild(box, 0);
            banner->addChild(lbl, 1);
            banner->setName("dev_reload_banner");
            banner->setPosition(Vec2(640.0f, 650.0f));
            scene->addChild(banner, 95);
            banner->runAction(Sequence::create(DelayTime::create(2.2f), RemoveSelf::create(), nullptr));
        } else if (code == EventKeyboard::KeyCode::KEY_RETURN && *altHeld) {
            toggleFullscreen();
        } else if (code == EventKeyboard::KeyCode::KEY_ESCAPE) {
            if (auto* pauseOv = scene->getChildByName("pause_overlay")) {
                pauseOv->removeFromParent();
            } else if (isActiveRunPhase(run_.phase()) && dynamic_cast<TitleScene*>(scene) == nullptr) {
                togglePauseMenu(scene);
            } else if (isFullscreen()) {
                toggleFullscreen();
            }
        }
    };
    kb->onKeyReleased = [altHeld](EventKeyboard::KeyCode code, Event*) {
        if (code == EventKeyboard::KeyCode::KEY_ALT || code == EventKeyboard::KeyCode::KEY_RIGHT_ALT) {
            *altHeld = false;
        }
    };
    scene->getEventDispatcher()->addEventListenerWithSceneGraphPriority(kb, scene);
#endif
}

void SceneNavigator::replaceWith(Scene* scene) {
    if (!scene) return;
    attachGlobalHotkeys(scene);
    auto* dir = Director::getInstance();
    if (dir->getRunningScene()) {
        dir->replaceScene(TransitionFade::create(0.25f, scene));
    } else {
        dir->runWithScene(scene);
    }
}

void SceneNavigator::gotoTitle() {
    replaceWith(TitleScene::createScene());
}

void SceneNavigator::gotoNeow() {
    saveRun();
    replaceWith(NeowScene::createScene());
}

void SceneNavigator::gotoMap() {
    saveRun();
    replaceWith(MapScene::createScene());
}

void SceneNavigator::enterCurrentRoom() {
    if (isActiveRunPhase(run_.phase())) {
        saveRun();
    }
    switch (run_.phase()) {
        case RunPhase::NeowBlessing:
            replaceWith(NeowScene::createScene());
            break;
        case RunPhase::InCombat:
            replaceWith(CombatScene::createScene());
            break;
        case RunPhase::PostCombatReward:
            replaceWith(MapScene::createScene());
            break;
        case RunPhase::RestSite:
            replaceWith(RestScene::createScene());
            break;
        case RunPhase::ShopScreen:
            replaceWith(ShopScene::createScene());
            break;
        case RunPhase::TreasureRoom:
            replaceWith(TreasureScene::createScene());
            break;
        case RunPhase::EventRoom:
            replaceWith(EventScene::createScene());
            break;
        case RunPhase::Victory:
            gotoGameOver(true);
            break;
        case RunPhase::Defeat:
            gotoGameOver(false);
            break;
        default:
            gotoMap();
            break;
    }
}

void SceneNavigator::gotoGameOver(bool victory) {
    clearSavedRun();
    replaceWith(GameOverScene::createScene(victory));
}

} // namespace spire
