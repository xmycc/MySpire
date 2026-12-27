#pragma once

#include "cocos2d.h"
#include "ui/CocosGUI.h"
#include <functional>
#include <string>

namespace spire {

/**
 * @brief In-run pause & global settings modal overlay (Esc / Pause button / Title Settings).
 */
class PauseMenuOverlay : public cocos2d::Node {
public:
    static PauseMenuOverlay* create(bool inRunMode, std::function<void()> onClosed = nullptr);
    bool init(bool inRunMode, std::function<void()> onClosed);

private:
    void closeSelf();
    void refreshToggles();

    bool inRunMode_ = true;
    bool abandonConfirm_ = false;
    std::function<void()> onClosed_;

    cocos2d::Label* displayValLabel_ = nullptr;
    cocos2d::Label* fastModeValLabel_ = nullptr;
    cocos2d::Label* shakeValLabel_ = nullptr;
    cocos2d::Label* tooltipValLabel_ = nullptr;
    cocos2d::Label* muteValLabel_ = nullptr;
    cocos2d::Label* bgmVolValLabel_ = nullptr;
    cocos2d::Label* sfxVolValLabel_ = nullptr;
    cocos2d::DrawNode* bgmVolBar_ = nullptr;
    cocos2d::DrawNode* sfxVolBar_ = nullptr;
    float bgmVolBarY_ = 0.0f;
    float sfxVolBarY_ = 0.0f;
    cocos2d::Label* abandonLabel_ = nullptr;
};

} // namespace spire
