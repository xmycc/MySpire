#pragma once

#include "cocos2d.h"

namespace spire {

class EventScene : public cocos2d::Scene {
public:
    static cocos2d::Scene* createScene();
    bool init() override;
    CREATE_FUNC(EventScene);
};

} // namespace spire
