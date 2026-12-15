#pragma once

#include "cocos2d.h"
#include "core/model/CombatEngine.h"
#include "ui/CardNode.h"
#include <functional>
#include <vector>

namespace spire {

/**
 * @brief Curved fan layout for player's hand with smooth hover spread, drag-to-play, and click-to-select.
 */
class HandView : public cocos2d::Node {
public:
    static HandView* create();
    bool init() override;

    void syncWithEngine(const CombatEngine& engine, const Monster* hoveredTarget);
    void updateLayout(float dt);

    CardNode* hitTestCard(const cocos2d::Vec2& worldPos) const;
    CardNode* findCardNode(CardInstanceId uid) const;

    void setHoveredCard(CardInstanceId uid);
    void setSelectedCard(CardInstanceId uid);
    CardInstanceId hoveredCard() const noexcept { return hoveredUid_; }
    CardInstanceId selectedCard() const noexcept { return selectedUid_; }
    void setDraggedCard(CardInstanceId uid, const cocos2d::Vec2& worldPos);
    void clearDrag();
    void animateAndDetachPlayedCard(CardInstanceId uid,
                                      const cocos2d::Vec2& targetWorldPos,
                                      bool isExhaust,
                                      bool isPower,
                                      cocos2d::Node* vfxLayer);

private:
    struct SlotState {
        CardNode* node = nullptr;
        cocos2d::Vec2 targetPos;
        float targetRot = 0.0f;
        float targetScale = 0.62f;
        int zOrder = 0;
    };

    void recomputeTargets();

    std::vector<SlotState> slots_;
    CardInstanceId hoveredUid_;
    CardInstanceId selectedUid_;
    CardInstanceId draggedUid_;
    cocos2d::Vec2 dragWorldPos_;
};

} // namespace spire
