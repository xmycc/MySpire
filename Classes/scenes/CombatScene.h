#pragma once

#include "cocos2d.h"
#include "ui/CocosGUI.h"
#include "core/generic/EventBus.h"
#include "core/model/CombatEngine.h"
#include "ui/CombatantNode.h"
#include "ui/CombatTooltip.h"
#include "ui/HandView.h"
#include "ui/TargetingArrow.h"
#include "ui/TopHudBar.h"
#include <deque>
#include <unordered_map>
#include <vector>

namespace spire {

class CombatScene : public cocos2d::Scene {
public:
    static cocos2d::Scene* createScene();
    bool init() override;
    void update(float dt) override;
    CREATE_FUNC(CombatScene);

private:
    void subscribeEvents();
    void rebuildMonsters();
    void syncAllNodes();
    void syncCoopPartyStatusAndEndTurn();
    void ensureLocalCardChoiceOverlay();
    void playCoopVisualEvent(const NetVisualEvent& ev);
    bool isCoopVisualPlaybackBusy() const noexcept { return !coopVisualQueue_.empty() || coopVisualTimer_ > 0.0f; }
    void openCoopCombatRewards();
    void showTurnBanner(const std::string& text, const cocos2d::Color3B& color);
    void shakeScreen(float intensity = 8.0f);
    void onPotionSlotClicked(int slot);
    void cancelSelection();
    void refreshHoverTooltip();
    bool isSingleEnemyTargetingActive() const;
    void refreshMonsterTargetHighlights();
    bool hasBlockingOverlay() const;
    void updateEnergyOrbVisual(int current, int max);
    void updateHeroCompanionVisuals();
    void playEnergyRejectPulse();
    void spawnRejectHint(const cocos2d::Vec2& worldPos, const std::string& reason);
    void animateCardCast(CardInstanceId uid, MonsterInstanceId target);
    bool tryPlayCard(CardInstanceId uid, MonsterInstanceId target, PlayerId targetAlly = PlayerId::invalid());

    CombatantNode* findMonsterNode(MonsterInstanceId uid) const;
    CombatantNode* findHeroNode(PlayerId pid) const;
    CombatantNode* hitTestMonster(const cocos2d::Vec2& worldPos) const;
    CombatantNode* hitTestAlly(const cocos2d::Vec2& worldPos) const;

    cocos2d::Node* arenaLayer_ = nullptr;
    cocos2d::Node* vfxLayer_ = nullptr;
    cocos2d::Node* partyStatusBar_ = nullptr;
    TopHudBar* hudBar_ = nullptr;
    CombatantNode* heroNode_ = nullptr;
    std::vector<std::pair<PlayerId, CombatantNode*>> heroNodes_;
    std::vector<std::pair<PlayerId, cocos2d::Label*>> heroReadyLabels_;
    std::vector<CombatantNode*> monsterNodes_;

    HandView* handView_ = nullptr;
    TargetingArrow* arrow_ = nullptr;
    CombatTooltip* tooltip_ = nullptr;

    cocos2d::Node* energyOrbRoot_ = nullptr;
    cocos2d::Sprite* energyGlow_ = nullptr;
    cocos2d::Sprite* energyBg_ = nullptr;
    cocos2d::Sprite* energySwirl_ = nullptr;
    cocos2d::Sprite* energySwirl2_ = nullptr;
    cocos2d::Sprite* energyRing_ = nullptr;
    cocos2d::Label* energyLabel_ = nullptr;
    int lastEnergy_ = -1;
    cocos2d::Node* starHudRoot_ = nullptr;
    cocos2d::Label* starLabel_ = nullptr;
    cocos2d::Node* ostyRoot_ = nullptr;
    cocos2d::Sprite* ostySprite_ = nullptr;
    cocos2d::ProgressTimer* ostyHpBar_ = nullptr;
    cocos2d::Label* ostyHpLabel_ = nullptr;
    cocos2d::Label* drawCountLabel_ = nullptr;
    cocos2d::Label* discardCountLabel_ = nullptr;
    cocos2d::Label* exhaustCountLabel_ = nullptr;
    cocos2d::ui::Button* drawPileBtn_ = nullptr;
    cocos2d::ui::Button* discardPileBtn_ = nullptr;
    cocos2d::ui::Button* exhaustPileBtn_ = nullptr;
    cocos2d::Label* turnHintLabel_ = nullptr;
    cocos2d::ui::Button* endTurnBtn_ = nullptr;
    cocos2d::ui::Button* cancelTargetBtn_ = nullptr;

    // Unified Touch / Drag / Tap-to-Target / Potion / Tooltip state
    CardInstanceId activeCardUid_;
    CardInstanceId tappedPreviewCardUid_;
    bool draggingCard_ = false;
    cocos2d::Vec2 dragStartPos_;
    int pendingPotionSlot_ = -1;
    MonsterInstanceId hoveredMonsterUid_;
    PlayerId hoveredHeroId_ = PlayerId::invalid();
    MonsterInstanceId inspectedMonsterUid_;
    PlayerId inspectedHeroId_ = PlayerId::invalid();
    bool suppressCardHoverOnRelease_ = false;

    std::vector<TypedEventBus::ScopedSubscription> subscriptions_;
    std::deque<NetVisualEvent> coopVisualQueue_;
    float coopVisualTimer_ = 0.0f;
    std::uint64_t lastObservedStateVersion_ = 0;
    std::uint64_t lastObservedNoticeSeq_ = 0;
    bool coopVisualPlaybackActive_ = false;
    bool wasResolvingActions_ = false;
    bool combatEndHandled_ = false;
};

} // namespace spire
