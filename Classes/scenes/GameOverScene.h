#pragma once

#include "cocos2d.h"

namespace spire {

class GameOverScene : public cocos2d::Scene {
public:
    static cocos2d::Scene* createScene(bool victory);
    bool initWithResult(bool victory);

private:
    bool victory_ = false;
};

} // namespace spire
