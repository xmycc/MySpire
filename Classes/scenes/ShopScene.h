#pragma once

#include "cocos2d.h"

namespace spire {

class ShopScene : public cocos2d::Scene {
public:
    static cocos2d::Scene* createScene();
    bool init() override;
    CREATE_FUNC(ShopScene);

private:
    void rebuildShelf();

    cocos2d::Node* shelfLayer_ = nullptr;
    class TopHudBar* hudBar_ = nullptr;
    cocos2d::Label* msgLabel_ = nullptr;
};

} // namespace spire
