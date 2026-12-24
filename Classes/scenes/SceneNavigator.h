#pragma once

#include "cocos2d.h"
#include "core/model/RunState.h"
#include "core/model/UserSettings.h"
#include "core/multiplayer/NetTransport.h"
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace spire {

class SceneNavigator {
public:
    static SceneNavigator& instance();

    RunState& run() noexcept { return run_; }
    const RunState& run() const noexcept { return run_; }

    UserSettings& settings() noexcept { return settings_; }
    const UserSettings& settings() const noexcept { return settings_; }
    void loadSettings();
    void saveSettings() const;

    void startNewRun(std::uint64_t seed, CharacterClass heroClass = CharacterClass::Ironclad);
    void startCoopRunFromNetwork(std::uint64_t seed, const std::vector<CoopMemberSlot>& members);
    bool continueSavedRun();
    bool hasSavedRun() const;
    std::string savedRunSummary() const;
    void saveRun() const;
    void clearSavedRun() const;
    void saveAndReturnToTitle();
    void abandonRun();

    // Multiplayer session management
    std::shared_ptr<NetMultiplayerTransport> netTransport() const { return netTransport_; }
    void setNetTransport(std::shared_ptr<NetMultiplayerTransport> net);
    void disconnectMultiplayer(bool returnToTitle = true);
    bool isMultiplayerActive() const noexcept { return run_.isMultiplayer() && netTransport_ != nullptr; }
    bool submitGameCommand(GameCommand cmd);
    void requestCoopResync();
    std::vector<NetVisualEvent> drainCoopVisualEvents();
    void clearCoopVisualEvents();
    bool hasPendingCoopVisualEvents() const noexcept { return !coopVisualEvents_.empty(); }
    std::uint64_t coopNoticeSeq() const noexcept { return coopNoticeSeq_; }
    const std::string& coopNoticeText() const noexcept { return coopNoticeText_; }
    void pushLocalCoopNotice(const std::string& text);
    void completeDeferredCombatEndTransition();
    void setOnCoopStateUpdated(std::function<void()> cb) { onCoopStateUpdated_ = std::move(cb); }
    void pollMultiplayerCommands(float dt);

    bool isFullscreen() const;
    void toggleFullscreen();
    void togglePauseMenu(cocos2d::Scene* scene);
    void openSettingsMenu(cocos2d::Scene* scene);

    void gotoTitle();
    void gotoMultiplayerLobby();
    void gotoNeow();
    void gotoMap();
    void enterCurrentRoom();
    void gotoGameOver(bool victory);
    bool isSceneTransitioning() const;

private:
    SceneNavigator() = default;
    std::string saveFilePath() const;
    std::string settingsFilePath() const;
    bool isActiveRunPhase(RunPhase phase) const noexcept;
    void replaceWith(cocos2d::Scene* scene);
    void attachGlobalHotkeys(cocos2d::Scene* scene);
    void ensureCoopScheduler();
    void stopCoopScheduler();
    void showCoopDisconnectModal(const std::string& reason);

    RunState run_;
    UserSettings settings_;
    std::shared_ptr<NetMultiplayerTransport> netTransport_;
    std::function<void()> onCoopStateUpdated_;
    bool coopSchedulerActive_ = false;
    bool coopDisconnectHandled_ = false;
    bool combatEndTransitionDeferred_ = false;
    std::uint64_t nextClientReqId_ = 0;
    std::deque<NetVisualEvent> coopVisualEvents_;
    std::string coopNoticeText_;
    std::uint64_t coopNoticeSeq_ = 0;
};

} // namespace spire
