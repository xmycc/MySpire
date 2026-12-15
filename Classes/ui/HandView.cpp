#include "ui/HandView.h"
#include <algorithm>
#include <cmath>

USING_NS_CC;

namespace spire {

HandView* HandView::create() {
    auto* view = new (std::nothrow) HandView();
    if (view && view->init()) {
        view->autorelease();
        return view;
    }
    delete view;
    return nullptr;
}

bool HandView::init() {
    if (!Node::init()) return false;
    setContentSize(Size(1280.0f, 260.0f));
    setAnchorPoint(Vec2::ZERO);
    return true;
}

void HandView::syncWithEngine(const CombatEngine& engine, const Monster* hoveredTarget) {
    const auto& hand = engine.hand();

    // Preserve existing CardNodes by CardInstanceId so hovering/aiming never jumps cards back to spawn
    std::vector<SlotState> nextSlots;
    nextSlots.reserve(hand.size());

    auto takeExisting = [&](CardInstanceId uid) -> CardNode* {
        for (auto it = slots_.begin(); it != slots_.end(); ++it) {
            if (it->node && it->node->cardUid() == uid) {
                CardNode* found = it->node;
                slots_.erase(it);
                return found;
            }
        }
        return nullptr;
    };

    for (const auto& card : hand) {
        const int dmg = engine.previewDamage(card, hoveredTarget);
        const int blk = engine.previewBlock(card);
        const bool canInput = (engine.phase() == CombatPhase::PlayerInput) && !engine.hasPendingCardChoice();
        const int effCost = engine.effectiveCardCost(card);
        const int sCost = card.starCost();
        const bool blockedByRinging = engine.isRestrictedByRinging();
        const bool affordable = card.isPlayableType() && !blockedByRinging &&
                                (card.isXCost() ? (engine.player().energy >= 0) : (engine.player().energy >= effCost)) &&
                                (engine.player().stars >= sCost);
        const bool playable = affordable && canInput;
        const bool showRedCost = !card.isPlayableType() || blockedByRinging ||
                                 (!card.isXCost() && engine.player().energy < effCost) ||
                                 (engine.player().stars < sCost);

        CardNode* node = takeExisting(card.uid);
        if (node) {
            node->refresh(card, dmg, blk, playable, showRedCost, effCost);
        } else {
            node = CardNode::create(card, dmg, blk, playable, showRedCost);
            node->refresh(card, dmg, blk, playable, showRedCost, effCost);
            node->setPosition(Vec2(64.0f, 72.0f));
            node->setScale(0.22f);
            node->setRotation(-28.0f);
            node->setOpacity(90);
            node->runAction(FadeIn::create(0.18f));
            addChild(node, 1);
        }
        nextSlots.push_back(SlotState{node, Vec2::ZERO, 0.0f, 0.62f, 1});
    }

    // Remove cards no longer in hand
    for (auto& leftover : slots_) {
        if (leftover.node) {
            leftover.node->removeFromParent();
        }
    }
    slots_ = std::move(nextSlots);

    auto existsInHand = [&](CardInstanceId uid) {
        if (!uid.isValid()) return false;
        for (const auto& s : slots_) {
            if (s.node && s.node->cardUid() == uid) return true;
        }
        return false;
    };
    if (!existsInHand(hoveredUid_)) hoveredUid_ = CardInstanceId::invalid();
    if (!existsInHand(selectedUid_)) selectedUid_ = CardInstanceId::invalid();
    if (!existsInHand(draggedUid_)) draggedUid_ = CardInstanceId::invalid();

    recomputeTargets();
}

void HandView::setHoveredCard(CardInstanceId uid) {
    if (hoveredUid_ == uid) return;
    hoveredUid_ = uid;
    recomputeTargets();
}

void HandView::setSelectedCard(CardInstanceId uid) {
    if (selectedUid_ == uid) return;
    selectedUid_ = uid;
    recomputeTargets();
}

void HandView::setDraggedCard(CardInstanceId uid, const Vec2& worldPos) {
    draggedUid_ = uid;
    dragWorldPos_ = worldPos;
    recomputeTargets();
}

void HandView::animateAndDetachPlayedCard(CardInstanceId uid,
                                              const Vec2& targetWorldPos,
                                              bool isExhaust,
                                              bool isPower,
                                              Node* vfxLayer) {
    if (!vfxLayer) return;
    for (auto it = slots_.begin(); it != slots_.end(); ++it) {
        CardNode* node = it->node;
        if (!node || node->cardUid() != uid) continue;

        const Vec2 worldPos = node->getParent()->convertToWorldSpace(node->getPosition());
        const Vec2 startPos = vfxLayer->convertToNodeSpace(worldPos);
        const float curRot = node->getRotation();
        const float curScale = node->getScale();

        node->retain();
        node->removeFromParentAndCleanup(false);
        slots_.erase(it);

        if (hoveredUid_ == uid) hoveredUid_ = CardInstanceId::invalid();
        if (selectedUid_ == uid) selectedUid_ = CardInstanceId::invalid();
        if (draggedUid_ == uid) draggedUid_ = CardInstanceId::invalid();
        recomputeTargets();

        node->setPosition(startPos);
        node->setRotation(curRot);
        node->setScale(curScale);
        node->setHoveredState(true);
        vfxLayer->addChild(node, 10);
        node->release();

        const Vec2 focusPos = startPos.lerp(vfxLayer->convertToNodeSpace(targetWorldPos), 0.55f);

        FiniteTimeAction* finishAct = nullptr;
        if (isPower) {
            finishAct = Spawn::create(
                EaseQuadraticActionOut::create(MoveBy::create(0.24f, Vec2(0.0f, 70.0f))),
                ScaleTo::create(0.24f, 1.02f),
                FadeOut::create(0.24f),
                nullptr);
        } else if (isExhaust) {
            const Vec2 exPos = vfxLayer->convertToNodeSpace(Vec2(1216.0f, 142.0f));
            finishAct = Spawn::create(
                EaseExponentialIn::create(MoveTo::create(0.24f, exPos)),
                RotateBy::create(0.24f, 220.0f),
                ScaleTo::create(0.24f, 0.16f),
                FadeOut::create(0.24f),
                nullptr);
        } else {
            const Vec2 discPos = vfxLayer->convertToNodeSpace(Vec2(1216.0f, 72.0f));
            finishAct = Spawn::create(
                EaseExponentialIn::create(MoveTo::create(0.22f, discPos)),
                RotateBy::create(0.22f, 180.0f),
                ScaleTo::create(0.22f, 0.18f),
                FadeOut::create(0.22f),
                nullptr);
        }

        node->runAction(Sequence::create(
            Spawn::create(
                EaseExponentialOut::create(MoveTo::create(0.16f, focusPos)),
                RotateTo::create(0.16f, 0.0f),
                ScaleTo::create(0.16f, 0.84f),
                nullptr),
            finishAct,
            RemoveSelf::create(),
            nullptr));
        return;
    }
}

void HandView::clearDrag() {
    draggedUid_ = CardInstanceId::invalid();
    recomputeTargets();
}

void HandView::recomputeTargets() {
    const int n = static_cast<int>(slots_.size());
    if (n == 0) return;

    const float centerX = 640.0f;
    const float baseY = 92.0f;
    const float spacing = std::min(138.0f, 820.0f / static_cast<float>(std::max(1, n)));
    const float mid = (n - 1) * 0.5f;

    int hoveredIdx = -1;
    for (int i = 0; i < n; ++i) {
        if (slots_[static_cast<std::size_t>(i)].node->cardUid() == hoveredUid_) {
            hoveredIdx = i;
            break;
        }
    }

    for (int i = 0; i < n; ++i) {
        auto& s = slots_[static_cast<std::size_t>(i)];
        const float offset = static_cast<float>(i) - mid;
        float spreadPush = 0.0f;
        if (hoveredIdx >= 0 && i != hoveredIdx) {
            spreadPush = (i < hoveredIdx) ? -28.0f : 28.0f;
        }

        const bool isDragged = (s.node->cardUid() == draggedUid_);
        const bool isSelected = (s.node->cardUid() == selectedUid_);
        const bool isHovered = (i == hoveredIdx);

        if (isDragged) {
            const Vec2 local = convertToNodeSpace(dragWorldPos_);
            s.targetPos = local;
            s.targetRot = 0.0f;
            s.targetScale = 0.74f;
            s.zOrder = 50;
            s.node->setHighlighted(true);
        } else if (isSelected) {
            s.targetPos = Vec2(centerX + offset * spacing, baseY + 75.0f);
            s.targetRot = 0.0f;
            s.targetScale = 0.80f;
            s.zOrder = 45;
            s.node->setHighlighted(true);
        } else if (isHovered) {
            s.targetPos = Vec2(centerX + offset * spacing, baseY + 68.0f);
            s.targetRot = 0.0f;
            s.targetScale = 0.82f;
            s.zOrder = 40;
            s.node->setHighlighted(true);
        } else {
            const float arcDrop = offset * offset * 3.8f;
            s.targetPos = Vec2(centerX + offset * spacing + spreadPush, baseY - arcDrop);
            s.targetRot = offset * 3.2f;
            s.targetScale = 0.60f;
            s.zOrder = 5 + i;
            s.node->setHighlighted(false);
        }
        s.node->setLocalZOrder(s.zOrder);
    }
}

void HandView::updateLayout(float dt) {
    const float alpha = std::min(1.0f, dt * 15.0f);
    for (auto& s : slots_) {
        if (s.node->cardUid() == draggedUid_) {
            s.node->setPosition(s.targetPos);
            s.node->setRotation(0.0f);
            s.node->setScale(s.targetScale);
            continue;
        }
        s.node->setPosition(s.node->getPosition().lerp(s.targetPos, alpha));
        const float r = s.node->getRotation();
        s.node->setRotation(r + (s.targetRot - r) * alpha);
        const float sc = s.node->getScale();
        s.node->setScale(sc + (s.targetScale - sc) * alpha);
    }
}

CardNode* HandView::hitTestCard(const Vec2& worldPos) const {
    // Check highest Z-order first
    std::vector<const SlotState*> ordered;
    ordered.reserve(slots_.size());
    for (const auto& s : slots_) ordered.push_back(&s);
    std::sort(ordered.begin(), ordered.end(), [](const SlotState* a, const SlotState* b) {
        return a->zOrder > b->zOrder;
    });
    for (const auto* s : ordered) {
        if (s->node->hitTestWorld(worldPos)) {
            return s->node;
        }
    }
    return nullptr;
}

CardNode* HandView::findCardNode(CardInstanceId uid) const {
    for (const auto& s : slots_) {
        if (s.node->cardUid() == uid) return s.node;
    }
    return nullptr;
}

} // namespace spire
