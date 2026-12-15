#pragma once

#include "cocos2d.h"

namespace spire {

class NeowScene : public cocos2d::Scene {
public:
    static cocos2d::Scene* createScene();
    bool init() override;
    CREATE_FUNC(NeowScene);
};

} // namespace spire
