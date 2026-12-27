#pragma once

#include "cocos2d.h"
#include "core/model/Types.h"
#include <cstdint>
#include <vector>

namespace cocos2d {
namespace ui {
class Button;
}
}

namespace spire {

class TouchInputField;

class TitleScene : public cocos2d::Scene {
public:
    static cocos2d::Scene* createScene();
    bool init() override;
    void update(float dt) override;
    CREATE_FUNC(TitleScene);

private:
    struct Ember {
        cocos2d::DrawNode* node = nullptr;
        float vx = 0.0f;
        float vy = 0.0f;
        float phase = 0.0f;
    };

    void selectCharacter(CharacterClass cls);
    void setAct1BranchMode(int mode);
    void setAscensionLevel(int level);
    void refreshSeedUi();
    void refreshRunSetupUi();

    CharacterClass selectedClass_ = CharacterClass::Ironclad;
    int act1BranchMode_ = 0; // 0 = random, 1 = Overgrowth, 2 = Underdocks
    int ascensionLevel_ = 0; // 0..10
    std::uint64_t seed_ = 20261208ULL;
    std::string customSeedInput_;
    TouchInputField* seedField_ = nullptr;
    cocos2d::Label* seedLabel_ = nullptr;
    cocos2d::Sprite* heroShowcase_ = nullptr;
    cocos2d::Label* heroNameLabel_ = nullptr;
    cocos2d::Label* heroMetaLabel_ = nullptr;
    cocos2d::Sprite* starterRelicIcon_ = nullptr;
    cocos2d::Label* starterRelicLabel_ = nullptr;
    cocos2d::Label* charDescLabel_ = nullptr;
    cocos2d::Sprite* crestRing_ = nullptr;
    cocos2d::Vec2 crestPositions_[7];
    cocos2d::ui::Button* branchBtns_[3] = {nullptr, nullptr, nullptr};
    cocos2d::Label* ascValueLabel_ = nullptr;
    cocos2d::ui::Button* ascMinusBtn_ = nullptr;
    cocos2d::ui::Button* ascPlusBtn_ = nullptr;
    std::vector<Ember> embers_;
    float elapsedTime_ = 0.0f;
};

} // namespace spire
