#include "scenes/SceneNavigator.h"
#include "core/model/DeveloperApi.h"
#include "core/model/SaveManager.h"
#include "core/multiplayer/CoopAuthority.h"
#include "core/multiplayer/CoopCoordinator.h"
#include "core/multiplayer/RunStateSnapshot.h"
#include "scenes/CombatScene.h"
#include "scenes/EventScene.h"
#include "scenes/GameOverScene.h"
#include "scenes/MapScene.h"
#include "scenes/MultiplayerLobbyScene.h"
#include "scenes/NeowScene.h"
#include "scenes/RestScene.h"
#include "scenes/ShopScene.h"
#include "scenes/TitleScene.h"
#include "scenes/TreasureScene.h"
#include "ui/AudioManager.h"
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
    AudioManager::instance().applySettings(settings_);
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
    if (run_.isMultiplayer()) return;
    if (isActiveRunPhase(run_.phase())) {
        SaveManager::saveToFile(run_, saveFilePath());
    }
}

void SceneNavigator::clearSavedRun() const {
    if (run_.isMultiplayer()) return;
    SaveManager::deleteSaveFile(saveFilePath());
}

void SceneNavigator::startNewRun(std::uint64_t seed, CharacterClass heroClass) {
    if (netTransport_) {
        netTransport_->shutdown();
        netTransport_.reset();
    }
    stopCoopScheduler();
    coopDisconnectHandled_ = false;
    run_.startNewRun(seed, heroClass);
    saveRun();
    gotoNeow();
}

void SceneNavigator::setNetTransport(std::shared_ptr<NetMultiplayerTransport> net) {
    if (netTransport_ && netTransport_ != net) {
        netTransport_->shutdown();
    }
    netTransport_ = std::move(net);
    coopDisconnectHandled_ = false;
}

void SceneNavigator::disconnectMultiplayer(bool returnToTitle) {
    stopCoopScheduler();
    onCoopStateUpdated_ = nullptr;
    if (netTransport_) {
        netTransport_->shutdown();
        netTransport_.reset();
    }
    coopDisconnectHandled_ = false;
    combatEndTransitionDeferred_ = false;
    nextClientReqId_ = 0;
    coopVisualEvents_.clear();
    coopNoticeText_.clear();
    coopNoticeSeq_ = 0;
    run_.setSessionMode(SessionMode::SinglePlayer);
    run_.allies().clear();
    run_.allyDecks().clear();
    run_.setLocalPlayerId(PlayerId(1));
    run_.setPhase(RunPhase::MainMenu);
    if (returnToTitle) {
        gotoTitle();
    }
}

void SceneNavigator::startCoopRunFromNetwork(std::uint64_t seed, const std::vector<CoopMemberSlot>& members) {
    if (!netTransport_) return;
    const SessionMode mode = netTransport_->mode();
    const PlayerId localId = netTransport_->localPlayerId();
    coopDisconnectHandled_ = false;
    combatEndTransitionDeferred_ = false;
    coopVisualEvents_.clear();
    coopNoticeText_.clear();

    run_.startNewCoopRun(seed, members, mode, localId);
    run_.setTransport(std::make_unique<SharedNetTransportAdapter>(netTransport_));
    if (mode == SessionMode::CoopHost) {
        run_.bumpStateVersion();
        const auto initSnap = CoopAuthority::captureSnapshot(run_, true, 0, localId, {});
        netTransport_->broadcastStateSnapshot(initSnap);
    } else if (mode == SessionMode::CoopClient) {
        netTransport_->requestStateSync(0);
    }
    ensureCoopScheduler();
    gotoNeow();
}

bool SceneNavigator::submitGameCommand(GameCommand cmd) {
    if (!run_.isMultiplayer() || !netTransport_) {
        cmd.actorId = run_.localPlayerId();
        return CommandDispatcher::apply(run_, cmd);
    }
    cmd.clientReqId = ++nextClientReqId_;
    cmd.actorId = netTransport_->localPlayerId();
    return netTransport_->sendCommand(cmd);
}

void SceneNavigator::requestCoopResync() {
    if (!isMultiplayerActive() || !netTransport_->isConnected()) return;
    if (netTransport_->mode() == SessionMode::CoopClient) {
        netTransport_->requestStateSync(run_.stateVersion());
    }
}

std::vector<NetVisualEvent> SceneNavigator::drainCoopVisualEvents() {
    std::vector<NetVisualEvent> out;
    out.reserve(coopVisualEvents_.size());
    while (!coopVisualEvents_.empty()) {
        out.push_back(std::move(coopVisualEvents_.front()));
        coopVisualEvents_.pop_front();
    }
    return out;
}

void SceneNavigator::clearCoopVisualEvents() {
    coopVisualEvents_.clear();
}

void SceneNavigator::pushLocalCoopNotice(const std::string& text) {
    if (text.empty()) return;
    coopNoticeText_ = text;
    ++coopNoticeSeq_;
}

void SceneNavigator::completeDeferredCombatEndTransition() {
    if (!combatEndTransitionDeferred_) return;
    combatEndTransitionDeferred_ = false;
    if (run_.phase() != RunPhase::InCombat) {
        enterCurrentRoom();
    }
}

void SceneNavigator::ensureCoopScheduler() {
    if (coopSchedulerActive_) return;
    coopSchedulerActive_ = true;
    Director::getInstance()->getScheduler()->schedule(
        [this](float dt) { pollMultiplayerCommands(dt); },
        this, 0.0f, false, "coop_net_poll");
}

void SceneNavigator::stopCoopScheduler() {
    if (!coopSchedulerActive_) return;
    coopSchedulerActive_ = false;
    Director::getInstance()->getScheduler()->unschedule("coop_net_poll", this);
}

void SceneNavigator::pollMultiplayerCommands(float) {
    if (!netTransport_ || !run_.isMultiplayer()) return;
    if (!netTransport_->isConnected()) {
        if (!coopDisconnectHandled_) {
            coopDisconnectHandled_ = true;
            const std::string reason = netTransport_->disconnectReason().empty()
                                           ? "与房主的连接已断开"
                                           : netTransport_->disconnectReason();
            showCoopDisconnectModal(reason);
        }
        return;
    }

    const RunPhase startPhase = run_.phase();
    bool anyApplied = false;

    if (netTransport_->mode() == SessionMode::CoopHost) {
        // Serve full-state resync requests from clients first
        const auto syncReqs = netTransport_->pollSyncRequests();
        for (PlayerId targetPid : syncReqs) {
            if (!targetPid.isValid()) continue;
            const auto fullSnap = CoopAuthority::captureSnapshot(run_, true, 0, PlayerId::invalid(), {});
            netTransport_->sendStateSnapshotTo(targetPid, fullSnap);
        }

        // Execute incoming command requests authoritatively on Host
        const auto cmds = netTransport_->pollIncomingCommands();
        for (const auto& cmd : cmds) {
            const RunPhase beforeCmdPhase = run_.phase();
            AuthoritativeCommandResult res = CoopAuthority::executeCommand(run_, cmd);
            if (!res.applied) {
                CommandRejection rej;
                rej.clientReqId = cmd.clientReqId;
                rej.actorId = cmd.actorId;
                rej.reason = res.rejectReason.empty() ? "当前无法执行该操作" : res.rejectReason;
                rej.currentStateVersion = run_.stateVersion();
                netTransport_->sendCommandRejection(rej);
                continue;
            }
            anyApplied = true;
            netTransport_->broadcastStateSnapshot(res.snapshot);
            if (beforeCmdPhase == RunPhase::InCombat && !res.snapshot.visualEvents.empty()) {
                for (auto& ev : res.snapshot.visualEvents) {
                    coopVisualEvents_.push_back(std::move(ev));
                }
            }
        }

        // Surface any rejections targeting the Host player
        const auto rejs = netTransport_->pollCommandRejections();
        for (const auto& rej : rejs) {
            pushLocalCoopNotice(rej.reason);
        }
    } else if (netTransport_->mode() == SessionMode::CoopClient) {
        const auto rejs = netTransport_->pollCommandRejections();
        for (const auto& rej : rejs) {
            pushLocalCoopNotice(rej.reason);
        }

        const auto snaps = netTransport_->pollIncomingSnapshots();
        for (const auto& env : snaps) {
            if (run_.stateVersion() > 0 && env.stateVersion <= run_.stateVersion()) {
                continue;
            }
            if (env.mapVersion != run_.mapVersion() && env.mapJson.empty()) {
                netTransport_->requestStateSync(run_.stateVersion());
                break;
            }
            const RunPhase beforeSnapPhase = run_.phase();
            if (RunStateSnapshot::applySnapshot(run_, env)) {
                anyApplied = true;
                if (beforeSnapPhase == RunPhase::InCombat && !env.visualEvents.empty()) {
                    for (const auto& ev : env.visualEvents) {
                        coopVisualEvents_.push_back(ev);
                    }
                }
            }
        }
    }

    if (!anyApplied) return;

    if (run_.phase() != startPhase) {
        if (startPhase == RunPhase::InCombat && !coopVisualEvents_.empty()) {
            combatEndTransitionDeferred_ = true;
            if (onCoopStateUpdated_) {
                auto cb = onCoopStateUpdated_;
                cb();
            }
        } else {
            combatEndTransitionDeferred_ = false;
            enterCurrentRoom();
        }
    } else if (onCoopStateUpdated_) {
        auto cb = onCoopStateUpdated_;
        cb();
    }
}

void SceneNavigator::showCoopDisconnectModal(const std::string& reason) {
    Scene* scene = Director::getInstance()->getRunningScene();
    if (!scene || scene->getChildByName("coop_disconnect_overlay")) return;

    auto* ov = Node::create();
    ov->setName("coop_disconnect_overlay");
    ov->setContentSize(Size(theme::kDesignW, theme::kDesignH));

    auto* bg = LayerColor::create(Color4B(4, 6, 12, 220), theme::kDesignW, theme::kDesignH);
    ov->addChild(bg, 0);

    auto* touch = EventListenerTouchOneByOne::create();
    touch->setSwallowTouches(true);
    touch->onTouchBegan = [](Touch*, Event*) { return true; };
    scene->getEventDispatcher()->addEventListenerWithSceneGraphPriority(touch, bg);

    auto* panel = UiTheme::makePanel(Size(480.0f, 240.0f));
    panel->setPosition(Vec2(640.0f, 360.0f));
    ov->addChild(panel, 1);

    auto* title = UiTheme::makeLabel("联机已断开", 28.0f, theme::kRedText);
    title->setPosition(Vec2(640.0f, 430.0f));
    ov->addChild(title, 2);

    auto* msg = UiTheme::makeLabel(reason, 18.0f, theme::kCreamText, TextHAlignment::CENTER, 420.0f);
    msg->setPosition(Vec2(640.0f, 368.0f));
    ov->addChild(msg, 2);

    auto* okBtn = UiTheme::makeButton("返回主菜单", Size(220.0f, 46.0f), [this]() {
        disconnectMultiplayer(true);
    }, true, 18.5f);
    okBtn->setPosition(Vec2(640.0f, 294.0f));
    ov->addChild(okBtn, 2);

    scene->addChild(ov, 120);
}

bool SceneNavigator::continueSavedRun() {
    if (netTransport_) {
        netTransport_->shutdown();
        netTransport_.reset();
    }
    stopCoopScheduler();
    std::string err;
    if (!SaveManager::loadFromFile(run_, saveFilePath(), &err)) {
        return false;
    }
    run_.prepareLoadedRoom();
    enterCurrentRoom();
    return true;
}

void SceneNavigator::saveAndReturnToTitle() {
    if (run_.isMultiplayer()) {
        disconnectMultiplayer(true);
        return;
    }
    saveRun();
    gotoTitle();
}

void SceneNavigator::abandonRun() {
    if (run_.isMultiplayer()) {
        GameCommand cmd;
        cmd.type = CommandType::AbandonRun;
        submitGameCommand(cmd);
        return;
    }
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
            } else if (isActiveRunPhase(run_.phase()) &&
                       dynamic_cast<TitleScene*>(scene) == nullptr &&
                       dynamic_cast<MultiplayerLobbyScene*>(scene) == nullptr) {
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
#else
    // Mobile hardware Back button support (Android KEY_BACK / KEY_ESCAPE)
    auto* kb = EventListenerKeyboard::create();
    kb->onKeyReleased = [this, scene](EventKeyboard::KeyCode code, Event*) {
        if (code != EventKeyboard::KeyCode::KEY_BACK && code != EventKeyboard::KeyCode::KEY_ESCAPE) {
            return;
        }
        if (auto* pauseOv = scene->getChildByName("pause_overlay")) {
            pauseOv->removeFromParent();
        } else if (auto* modal = scene->getChildByName("modal_overlay")) {
            modal->removeFromParent();
        } else if (isActiveRunPhase(run_.phase()) &&
                   dynamic_cast<TitleScene*>(scene) == nullptr &&
                   dynamic_cast<MultiplayerLobbyScene*>(scene) == nullptr) {
            togglePauseMenu(scene);
        } else if (dynamic_cast<MultiplayerLobbyScene*>(scene) != nullptr) {
            gotoTitle();
        }
    };
    scene->getEventDispatcher()->addEventListenerWithSceneGraphPriority(kb, scene);
#endif
}

bool SceneNavigator::isSceneTransitioning() const {
    return dynamic_cast<TransitionScene*>(Director::getInstance()->getRunningScene()) != nullptr;
}

void SceneNavigator::replaceWith(Scene* scene) {
    if (!scene) return;
    attachGlobalHotkeys(scene);
    auto* dir = Director::getInstance();
    if (auto* running = dir->getRunningScene()) {
        if (dynamic_cast<TransitionScene*>(running) != nullptr) {
            dir->replaceScene(scene);
        } else {
            dir->replaceScene(TransitionFade::create(0.25f, scene));
        }
    } else {
        dir->runWithScene(scene);
    }
}

void SceneNavigator::gotoTitle() {
    onCoopStateUpdated_ = nullptr;
    AudioManager::instance().onSceneEntered(RunPhase::MainMenu, run_.currentActId());
    replaceWith(TitleScene::createScene());
}

void SceneNavigator::gotoMultiplayerLobby() {
    onCoopStateUpdated_ = nullptr;
    AudioManager::instance().playBgm("bgm_lobby", true);
    replaceWith(MultiplayerLobbyScene::createScene());
}

void SceneNavigator::gotoNeow() {
    saveRun();
    onCoopStateUpdated_ = nullptr;
    AudioManager::instance().onSceneEntered(RunPhase::NeowBlessing, run_.currentActId());
    replaceWith(NeowScene::createScene());
}

void SceneNavigator::gotoMap() {
    saveRun();
    onCoopStateUpdated_ = nullptr;
    AudioManager::instance().onSceneEntered(RunPhase::MapScreen, run_.currentActId());
    replaceWith(MapScene::createScene());
}

void SceneNavigator::enterCurrentRoom() {
    if (isActiveRunPhase(run_.phase())) {
        saveRun();
    }
    onCoopStateUpdated_ = nullptr;
    switch (run_.phase()) {
        case RunPhase::NeowBlessing:
            AudioManager::instance().onSceneEntered(RunPhase::NeowBlessing, run_.currentActId());
            replaceWith(NeowScene::createScene());
            break;
        case RunPhase::InCombat: {
            bool isElite = false;
            bool isBoss = false;
            if (const auto* combat = run_.combat()) {
                isElite = combat->isElite();
                isBoss = combat->isBoss();
            } else if (run_.combatSnapshot().valid) {
                isElite = run_.combatSnapshot().isElite;
                isBoss = run_.combatSnapshot().isBoss;
            } else {
                isElite = (run_.currentRoomType() == RoomType::Elite);
                isBoss = (run_.currentRoomType() == RoomType::Boss);
            }
            AudioManager::instance().onSceneEntered(RunPhase::InCombat, run_.currentActId(), isElite, isBoss);
            replaceWith(CombatScene::createScene());
            break;
        }
        case RunPhase::PostCombatReward:
            AudioManager::instance().onSceneEntered(RunPhase::PostCombatReward, run_.currentActId());
            replaceWith(MapScene::createScene());
            break;
        case RunPhase::RestSite:
            AudioManager::instance().onSceneEntered(RunPhase::RestSite, run_.currentActId());
            replaceWith(RestScene::createScene());
            break;
        case RunPhase::ShopScreen:
            AudioManager::instance().onSceneEntered(RunPhase::ShopScreen, run_.currentActId());
            replaceWith(ShopScene::createScene());
            break;
        case RunPhase::TreasureRoom:
            AudioManager::instance().onSceneEntered(RunPhase::TreasureRoom, run_.currentActId());
            replaceWith(TreasureScene::createScene());
            break;
        case RunPhase::EventRoom:
            AudioManager::instance().onSceneEntered(RunPhase::EventRoom, run_.currentActId());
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
    onCoopStateUpdated_ = nullptr;
    if (run_.isMultiplayer()) {
        stopCoopScheduler();
        if (netTransport_) {
            netTransport_->shutdown();
            netTransport_.reset();
        }
    } else {
        clearSavedRun();
    }
    AudioManager::instance().onSceneEntered(victory ? RunPhase::Victory : RunPhase::Defeat, run_.currentActId());
    replaceWith(GameOverScene::createScene(victory));
}

} // namespace spire
