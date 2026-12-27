#pragma once

#include "core/model/Types.h"
#include "core/model/UserSettings.h"
#include <string>

namespace spire {

/**
 * @brief Singleton wrapper around cocos2d::AudioEngine for 44.1kHz Vorbis .ogg BGM and SFX.
 */
class AudioManager {
public:
    static AudioManager& instance();

    void applySettings(const UserSettings& settings);
    void playBgm(const std::string& trackId, bool loop = true);
    void stopBgm();
    void onSceneEntered(RunPhase phase, ActId actId, bool isElite = false, bool isBoss = false);
    void playSfx(const std::string& sfxId);
    void setBgmVolume(float volume);
    void setSfxVolume(float volume);
    void setMuted(bool muted);
    float bgmVolume() const noexcept;
    float sfxVolume() const noexcept;
    bool isMuted() const noexcept;
    void pauseAll();
    void resumeAll();

private:
    AudioManager() = default;
    void updateActiveBgmVolume();

    int currentBgmId_ = -1;
    std::string currentBgmTrack_;
    bool currentBgmLoop_ = false;
    float bgmVolume_ = 0.72f;
    float sfxVolume_ = 0.85f;
    bool muted_ = false;
};

} // namespace spire
