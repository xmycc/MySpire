#pragma once

#include "cocos2d.h"

namespace spire {

class TreasureScene : public cocos2d::Scene {
public:
    static cocos2d::Scene* createScene();
    bool init() override;
    CREATE_FUNC(TreasureScene);

private:
    bool opened_ = false;
};

} // namespace spire
