#include "ui/AudioManager.h"

#include "audio/include/AudioEngine.h"
#include "cocos2d.h"

#include <algorithm>

USING_NS_CC;

namespace spire {

namespace {

inline float clampVolume(float v) noexcept {
    if (!(v >= 0.0f)) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}

const char* combatTrackForAct(ActId actId, bool isElite, bool isBoss) noexcept {
    if (isBoss) {
        switch (actId) {
            case ActId::Overgrowth: return "bgm_boss_overgrowth";
            case ActId::Underdocks: return "bgm_boss_underdocks";
            case ActId::Hive:       return "bgm_boss_hive";
            case ActId::Glory:      return "bgm_boss_glory";
        }
        return "bgm_boss_overgrowth";
    }
    if (isElite) {
        return "bgm_elite";
    }
    switch (actId) {
        case ActId::Overgrowth: return "bgm_overgrowth";
        case ActId::Underdocks: return "bgm_underdocks";
        case ActId::Hive:       return "bgm_hive";
        case ActId::Glory:      return "bgm_glory";
    }
    return "bgm_overgrowth";
}

} // namespace

AudioManager& AudioManager::instance() {
    static AudioManager mgr;
    return mgr;
}

void AudioManager::applySettings(const UserSettings& settings) {
    bgmVolume_ = clampVolume(settings.bgmVolume);
    sfxVolume_ = clampVolume(settings.sfxVolume);
    muted_ = settings.audioMuted;
    updateActiveBgmVolume();
}

void AudioManager::playBgm(const std::string& trackId, bool loop) {
    if (trackId.empty()) {
        stopBgm();
        return;
    }

    // Avoid resetting the active looping track on minor UI/scene refreshes.
    if (loop && currentBgmLoop_ && currentBgmTrack_ == trackId &&
        currentBgmId_ != AudioEngine::INVALID_AUDIO_ID) {
        const auto state = AudioEngine::getState(currentBgmId_);
        if (state == AudioEngine::AudioState::INITIALIZING ||
            state == AudioEngine::AudioState::PLAYING ||
            state == AudioEngine::AudioState::PAUSED) {
            updateActiveBgmVolume();
            return;
        }
    }

    const std::string path = "audio/bgm/" + trackId + ".ogg";
    if (!FileUtils::getInstance()->isFileExist(path)) {
        CCLOG("AudioManager::playBgm missing file: %s", path.c_str());
        stopBgm();
        return;
    }

    stopBgm();

    const float volume = muted_ ? 0.0f : bgmVolume_;
    const int audioId = AudioEngine::play2d(path, loop, volume);
    if (audioId == AudioEngine::INVALID_AUDIO_ID) {
        CCLOG("AudioManager::playBgm failed to play: %s", path.c_str());
        return;
    }

    currentBgmId_ = audioId;
    currentBgmTrack_ = trackId;
    currentBgmLoop_ = loop;

    if (!loop) {
        AudioEngine::setFinishCallback(audioId, [this](int finishedId, const std::string&) {
            if (currentBgmId_ == finishedId) {
                currentBgmId_ = AudioEngine::INVALID_AUDIO_ID;
                currentBgmTrack_.clear();
                currentBgmLoop_ = false;
            }
        });
    }
}

void AudioManager::stopBgm() {
    if (currentBgmId_ != AudioEngine::INVALID_AUDIO_ID) {
        AudioEngine::stop(currentBgmId_);
        currentBgmId_ = AudioEngine::INVALID_AUDIO_ID;
    }
    currentBgmTrack_.clear();
    currentBgmLoop_ = false;
}

void AudioManager::onSceneEntered(RunPhase phase, ActId actId, bool isElite, bool isBoss) {
    switch (phase) {
        case RunPhase::MainMenu:
            playBgm("bgm_title", true);
            break;
        case RunPhase::NeowBlessing:
            playBgm("bgm_ancient", true);
            break;
        case RunPhase::MapScreen:
        case RunPhase::PostCombatReward:
            playBgm("bgm_lobby", true);
            break;
        case RunPhase::InCombat:
            playBgm(combatTrackForAct(actId, isElite, isBoss), true);
            break;
        case RunPhase::RestSite:
            playBgm("bgm_rest", true);
            break;
        case RunPhase::ShopScreen:
            playBgm("bgm_shop", true);
            break;
        case RunPhase::TreasureRoom:
            playBgm("bgm_treasure", true);
            break;
        case RunPhase::EventRoom:
            playBgm("bgm_event", true);
            break;
        case RunPhase::Victory:
            playBgm("bgm_victory", false);
            break;
        case RunPhase::Defeat:
            playBgm("bgm_defeat", false);
            break;
    }
}

void AudioManager::playSfx(const std::string& sfxId) {
    if (muted_ || sfxVolume_ <= 0.0001f || sfxId.empty()) {
        return;
    }

    const std::string path = "audio/sfx/" + sfxId + ".ogg";
    if (!FileUtils::getInstance()->isFileExist(path)) {
        return;
    }

    AudioEngine::play2d(path, false, sfxVolume_);
}

void AudioManager::setBgmVolume(float volume) {
    bgmVolume_ = clampVolume(volume);
    updateActiveBgmVolume();
}

void AudioManager::setSfxVolume(float volume) {
    sfxVolume_ = clampVolume(volume);
}

void AudioManager::setMuted(bool muted) {
    muted_ = muted;
    updateActiveBgmVolume();
}

float AudioManager::bgmVolume() const noexcept {
    return bgmVolume_;
}

float AudioManager::sfxVolume() const noexcept {
    return sfxVolume_;
}

bool AudioManager::isMuted() const noexcept {
    return muted_;
}

void AudioManager::pauseAll() {
    AudioEngine::pauseAll();
}

void AudioManager::resumeAll() {
    AudioEngine::resumeAll();
    updateActiveBgmVolume();
}

void AudioManager::updateActiveBgmVolume() {
    if (currentBgmId_ != AudioEngine::INVALID_AUDIO_ID) {
        AudioEngine::setVolume(currentBgmId_, muted_ ? 0.0f : bgmVolume_);
    }
}

} // namespace spire
