#pragma once

#include "cocos2d.h"
#include "core/model/RunState.h"
#include "core/model/UserSettings.h"
#include <cstdint>
#include <string>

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
    bool continueSavedRun();
    bool hasSavedRun() const;
    std::string savedRunSummary() const;
    void saveRun() const;
    void clearSavedRun() const;
    void saveAndReturnToTitle();
    void abandonRun();

    bool isFullscreen() const;
    void toggleFullscreen();
    void togglePauseMenu(cocos2d::Scene* scene);
    void openSettingsMenu(cocos2d::Scene* scene);

    void gotoTitle();
    void gotoNeow();
    void gotoMap();
    void enterCurrentRoom();
    void gotoGameOver(bool victory);

private:
    SceneNavigator() = default;
    std::string saveFilePath() const;
    std::string settingsFilePath() const;
    bool isActiveRunPhase(RunPhase phase) const noexcept;
    void replaceWith(cocos2d::Scene* scene);
    void attachGlobalHotkeys(cocos2d::Scene* scene);

    RunState run_;
    UserSettings settings_;
};

} // namespace spire
