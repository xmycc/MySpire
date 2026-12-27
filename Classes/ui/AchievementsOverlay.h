#pragma once

#include "cocos2d.h"
#include <functional>
#include <string>

namespace spire {

/**
 * @brief Scrollable modal overlay displaying all STS2 achievements and unlock progress,
 *        plus a reusable unlock toast helper.
 */
class AchievementsOverlay : public cocos2d::Node {
public:
    static AchievementsOverlay* create(std::function<void()> onClose = nullptr);
    bool init(std::function<void()> onClose);

    /**
     * @brief Spawns a brief floating unlock toast near the top-right corner of parent.
     */
    static void showUnlockToast(cocos2d::Node* parent,
                                const std::string& title,
                                const std::string& desc = "");
};

} // namespace spire
