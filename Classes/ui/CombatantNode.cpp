#include "ui/CombatantNode.h"
#include "core/model/DamageCalculator.h"
#include "ui/SpriteAnimator.h"
#include "ui/UiTheme.h"
#include <algorithm>
#include <cmath>

USING_NS_CC;

namespace spire {

namespace {

CombatantNode::AnimArchetype classifyArchetype(const std::string& key, bool isMonster) {
    if (!isMonster) return CombatantNode::AnimArchetype::Hero;
    if (key.find("slime") != std::string::npos) return CombatantNode::AnimArchetype::Slime;
    if (key.find("hexaghost") != std::string::npos || key.find("sentry") != std::string::npos ||
        key.find("coral_swarm") != std::string::npos || key.find("fogmog") != std::string::npos ||
        key.find("cubex_construct") != std::string::npos) {
        return CombatantNode::AnimArchetype::Floating;
    }
    if (key.find("guardian") != std::string::npos || key.find("gremlin_nob") != std::string::npos ||
        key.find("lagavulin") != std::string::npos || key.find("vine_shambler") != std::string::npos ||
        key.find("waterfall_giant") != std::string::npos || key.find("bygone_effigy") != std::string::npos) {
        return CombatantNode::AnimArchetype::Titan;
    }
    if (key.find("cultist") != std::string::npos || key.find("kin_") != std::string::npos ||
        key.find("looter") != std::string::npos || key.find("seapunk") != std::string::npos ||
        key.find("slaver") != std::string::npos || key.find("gremlin_wizard") != std::string::npos ||
        key.find("shield_gremlin") != std::string::npos) {
        return CombatantNode::AnimArchetype::Caster;
    }
    return CombatantNode::AnimArchetype::Beast;
}

std::string intentIconPath(IntentType type) {
    switch (type) {
        case IntentType::Attack:       return "images/intents/intent_attack.png";
        case IntentType::AttackDefend: return "images/intents/intent_attack_defend.png";
        case IntentType::AttackDebuff: return "images/intents/intent_attack_debuff.png";
        case IntentType::AttackBuff:   return "images/intents/intent_attack_buff.png";
        case IntentType::Defend:
        case IntentType::DefendBuff:   return "images/intents/intent_defend.png";
        case IntentType::Buff:         return "images/intents/intent_buff.png";
        case IntentType::Debuff:
        case IntentType::StrongDebuff: return "images/intents/intent_debuff.png";
        case IntentType::Sleep:        return "images/intents/intent_sleep.png";
        default:                       return "images/intents/intent_unknown.png";
    }
}

} // namespace

CombatantNode* CombatantNode::createHero(const Player& player) {
    auto* node = new (std::nothrow) CombatantNode();
    const std::string key = characterSpriteKey(player.characterClass);
    if (node && node->initCommon(key, 0.92f, player.name(), false, MonsterInstanceId::invalid())) {
        node->idleTime_ = static_cast<float>(player.uid.value() % 7U) * 0.61f;
        node->syncHero(player);
        node->autorelease();
        return node;
    }
    delete node;
    return nullptr;
}

CombatantNode* CombatantNode::createMonster(const Monster& monster) {
    auto* node = new (std::nothrow) CombatantNode();
    const Color3B tint(static_cast<GLubyte>(std::clamp(monster.tintR, 0, 255)),
                       static_cast<GLubyte>(std::clamp(monster.tintG, 0, 255)),
                       static_cast<GLubyte>(std::clamp(monster.tintB, 0, 255)));
    if (node && node->initCommon(monster.spriteKey, monster.spriteScale * 0.85f, monster.name(), true, monster.uid, tint)) {
        node->autorelease();
        return node;
    }
    delete node;
    return nullptr;
}

bool CombatantNode::initCommon(const std::string& spriteKey, float scale, const std::string& name, bool isMonster, MonsterInstanceId uid, Color3B baseTint) {
    if (!Node::init()) return false;
    isMonster_ = isMonster;
    spriteKey_ = spriteKey;
    archetype_ = classifyArchetype(spriteKey, isMonster);
    monsterUid_ = uid;
    baseTint_ = baseTint;
    setAnchorPoint(Vec2(0.5f, 0.0f));

    targetRing_ = UiTheme::makeSpriteOrFallback("images/map/map_ring.png", Size(210, 60), Color4B(255, 80, 80, 180));
    targetRing_->setScaleX(2.4f);
    targetRing_->setScaleY(0.75f);
    targetRing_->setPosition(Vec2(0.0f, 12.0f));
    targetRing_->setColor(Color3B(255, 90, 80));
    targetRing_->setVisible(false);
    addChild(targetRing_, 0);

    shadowNode_ = DrawNode::create();
    shadowNode_->drawSolidCircle(Vec2::ZERO, 66.0f, 0.0f, 28, Color4F(0.03f, 0.03f, 0.06f, 0.48f));
    shadowNode_->setScaleY(0.24f);
    shadowNode_->setPosition(Vec2(0.0f, 18.0f));
    addChild(shadowNode_, 1);

    animRoot_ = Node::create();
    animRoot_->setCascadeOpacityEnabled(true);
    addChild(animRoot_, 2);

    const auto* animSpec = SpriteAnimLibrary::instance().findActor(spriteKey_);
    hasSpriteSheet_ = (animSpec != nullptr);
    baseScale_ = scale;
    idleTime_ = static_cast<float>((uid.isValid() ? uid.value() : 0U) % 7U) * 0.45f;

    if (animSpec) {
        if (auto* idleFrame = SpriteAnimLibrary::instance().buildIdleFrame(*animSpec)) {
            sprite_ = Sprite::createWithSpriteFrame(idleFrame);
            if (!isMonster_) {
                baseScale_ = scale * 0.94f * (256.0f / std::max(120.0f, animSpec->frameH));
            } else {
                baseScale_ = scale * (212.0f / std::max(120.0f, animSpec->frameH));
            }
        }
    }
    if (!sprite_) {
        hasSpriteSheet_ = false;
        const std::string spritePath = "images/sprites/" + spriteKey_ + ".png";
        sprite_ = UiTheme::makeSpriteOrFallback(spritePath, Size(180, 220), Color4B(140, 60, 70, 255));
        if (!isMonster_) {
            baseScale_ = scale * (224.0f / std::max(120.0f, sprite_->getContentSize().height));
        }
    }

    sprite_->setAnchorPoint(Vec2(0.5f, 0.0f));
    sprite_->setPosition(Vec2(0.0f, 18.0f));
    sprite_->setScale(baseScale_);
    sprite_->setColor(baseTint_);
    animRoot_->addChild(sprite_, 0);

    const float sprH = sprite_->getContentSize().height * baseScale_;
    const float sprW = sprite_->getContentSize().width * baseScale_;
    bodySize_ = Size(std::clamp(sprW, 140.0f, 250.0f), std::clamp(sprH, 165.0f, 265.0f));

    startIdleAnim();

    nameLabel_ = UiTheme::makeLabel(name, 16.0f, theme::kCreamText);
    nameLabel_->setPosition(Vec2(0.0f, 4.0f));
    addChild(nameLabel_, 4);

    if (!isMonster_) {
        ostyBadgeLabel_ = UiTheme::makeLabel("", 12.5f, Color3B(212, 180, 255));
        ostyBadgeLabel_->setPosition(Vec2(0.0f, bodySize_.height + 26.0f));
        ostyBadgeLabel_->setVisible(false);
        addChild(ostyBadgeLabel_, 8);

        orbRow_ = Node::create();
        orbRow_->setPosition(Vec2(0.0f, bodySize_.height + 52.0f));
        orbRow_->setVisible(false);
        addChild(orbRow_, 9);
        auto orbBob = Sequence::create(MoveBy::create(1.4f, Vec2(0.0f, 4.0f)), MoveBy::create(1.4f, Vec2(0.0f, -4.0f)), nullptr);
        orbRow_->runAction(RepeatForever::create(orbBob));

        foolHudNode_ = Node::create();
        foolHudNode_->setPosition(Vec2(0.0f, bodySize_.height + 26.0f));
        foolHudNode_->setVisible(false);
        addChild(foolHudNode_, 9);

        lumineHudNode_ = Node::create();
        lumineHudNode_->setPosition(Vec2(0.0f, bodySize_.height + 28.0f));
        lumineHudNode_->setVisible(false);
        addChild(lumineHudNode_, 9);
    } else {
        impaledBadgeNode_ = Node::create();
        impaledBadgeNode_->setPosition(Vec2(114.0f, -18.0f));
        impaledBadgeNode_->setVisible(false);
        addChild(impaledBadgeNode_, 9);
    }

    // 2x Supersampled Sculpted Pill HP Bar below feet
    const Vec2 barPos(0.0f, -18.0f);
    hpBgSprite_ = UiTheme::makeSpriteOrFallback("images/ui/hp_bar_bg.png", Size(360, 52), Color4B(24, 22, 28, 240));
    hpBgSprite_->setScale(0.5f);
    hpBgSprite_->setPosition(barPos);
    addChild(hpBgSprite_, 3);

    auto* ghostSprite = UiTheme::makeSpriteOrFallback("images/ui/hp_bar_ghost.png", Size(328, 32), Color4B(248, 190, 68, 240));
    hpGhostBar_ = ProgressTimer::create(ghostSprite);
    hpGhostBar_->setType(ProgressTimer::Type::BAR);
    hpGhostBar_->setMidpoint(Vec2(0.0f, 0.5f));
    hpGhostBar_->setBarChangeRate(Vec2(1.0f, 0.0f));
    hpGhostBar_->setPercentage(100.0f);
    hpGhostBar_->setScale(0.5f);
    hpGhostBar_->setPosition(barPos);
    hpGhostBar_->setVisible(false);
    addChild(hpGhostBar_, 4);

    auto* fillSprite = UiTheme::makeSpriteOrFallback("images/ui/hp_bar_fill.png", Size(328, 32), Color4B(218, 48, 52, 245));
    hpFillBar_ = ProgressTimer::create(fillSprite);
    hpFillBar_->setType(ProgressTimer::Type::BAR);
    hpFillBar_->setMidpoint(Vec2(0.0f, 0.5f));
    hpFillBar_->setBarChangeRate(Vec2(1.0f, 0.0f));
    hpFillBar_->setPercentage(100.0f);
    hpFillBar_->setScale(0.5f);
    hpFillBar_->setPosition(barPos);
    addChild(hpFillBar_, 5);

    hpFrameSprite_ = UiTheme::makeSpriteOrFallback("images/ui/hp_bar_frame.png", Size(360, 52), Color4B(140, 120, 96, 0));
    hpFrameSprite_->setScale(0.5f);
    hpFrameSprite_->setPosition(barPos);
    addChild(hpFrameSprite_, 6);

    hpLabel_ = UiTheme::makeLabel("80/80", 14.0f, theme::kCreamText);
    hpLabel_->setPosition(barPos);
    addChild(hpLabel_, 7);

    blockBadge_ = UiTheme::makeSpriteOrFallback("images/ui/ui_block.png", Size(48, 48), Color4B(70, 155, 225, 255));
    blockBadge_->setScale(0.84f);
    blockBadge_->setPosition(Vec2(-84.0f, -18.0f));
    blockBadge_->setVisible(false);
    addChild(blockBadge_, 8);

    blockLabel_ = UiTheme::makeLabel("0", 15.0f, Color3B::WHITE);
    blockLabel_->setPosition(blockBadge_->getPosition());
    blockLabel_->setVisible(false);
    addChild(blockLabel_, 9);

    powerRow_ = Node::create();
    powerRow_->setPosition(Vec2(0.0f, -48.0f));
    addChild(powerRow_, 5);

    if (isMonster_) {
        intentBox_ = Node::create();
        intentBox_->setPosition(Vec2(0.0f, bodySize_.height + 42.0f));
        addChild(intentBox_, 8);

        intentIcon_ = UiTheme::makeSpriteOrFallback("images/intents/intent_attack.png", Size(48, 48), Color4B(235, 80, 70, 255));
        intentIcon_->setScale(0.75f);
        intentIcon_->setPosition(Vec2(-16.0f, 0.0f));
        intentBox_->addChild(intentIcon_, 1);

        intentLabel_ = UiTheme::makeLabel("6", 20.0f, theme::kGoldText);
        intentLabel_->setAnchorPoint(Vec2(0.0f, 0.5f));
        intentLabel_->setPosition(Vec2(10.0f, 0.0f));
        intentBox_->addChild(intentLabel_, 2);

        auto bob = Sequence::create(MoveBy::create(1.0f, Vec2(0.0f, 5.0f)), MoveBy::create(1.0f, Vec2(0.0f, -5.0f)), nullptr);
        intentBox_->runAction(RepeatForever::create(bob));
    }
    scheduleUpdate();
    return true;
}

void CombatantNode::syncHero(const Player& player) {
    refreshHpAndPowers(player.hp(), player.maxHp(), player.block(), player.powers());
    if (ostyBadgeLabel_) {
        if (player.ostyHp > 0 && player.ostyMaxHp > 0) {
            ostyBadgeLabel_->setString("奥斯蒂 " + std::to_string(player.ostyHp) + "/" + std::to_string(player.ostyMaxHp));
            ostyBadgeLabel_->setVisible(true);
        } else {
            ostyBadgeLabel_->setVisible(false);
        }
    }

    // Defect Orb Slots above hero
    if (orbRow_) {
        const int slots = std::max(player.maxOrbSlots, static_cast<int>(player.orbs.size()));
        if (slots > 0) {
            orbRow_->setVisible(true);
            orbRow_->removeAllChildren();
            const int focus = player.powers().get(PowerId::Focus);
            const float spacing = (slots > 6) ? 34.0f : 42.0f;
            const float startX = -((slots - 1) * spacing) * 0.5f;
            const float radius = (slots > 6) ? 14.0f : 16.5f;

            for (int i = 0; i < slots; ++i) {
                const float ox = startX + i * spacing;
                auto* draw = DrawNode::create();
                const bool filled = (i < static_cast<int>(player.orbs.size()));
                if (!filled) {
                    draw->drawSolidCircle(Vec2(ox, 0.0f), radius, 0.0f, 20, Color4F(0.08f, 0.10f, 0.16f, 0.72f));
                    draw->drawCircle(Vec2(ox, 0.0f), radius, 0.0f, 20, false, Color4F(0.45f, 0.58f, 0.76f, 0.72f));
                    orbRow_->addChild(draw, 0);
                } else {
                    const OrbInstance& orb = player.orbs[static_cast<std::size_t>(i)];
                    Color4F coreCol(1.0f, 0.88f, 0.28f, 0.94f);
                    Color4F rimCol(1.0f, 0.95f, 0.62f, 0.98f);
                    Color3B textCol(255, 246, 175);
                    std::string tag = "电";
                    int passiveVal = 0;
                    int evokeVal = 0;
                    switch (orb.type) {
                        case OrbType::Lightning:
                            coreCol = Color4F(0.92f, 0.76f, 0.14f, 0.92f);
                            rimCol  = Color4F(1.0f, 0.94f, 0.45f, 0.98f);
                            textCol = Color3B(255, 248, 180);
                            tag = "电";
                            passiveVal = std::max(0, 3 + focus);
                            evokeVal   = std::max(0, 8 + focus);
                            break;
                        case OrbType::Frost:
                            coreCol = Color4F(0.20f, 0.68f, 0.92f, 0.92f);
                            rimCol  = Color4F(0.72f, 0.95f, 1.0f, 0.98f);
                            textCol = Color3B(206, 246, 255);
                            tag = "冰";
                            passiveVal = std::max(0, 2 + focus);
                            evokeVal   = std::max(0, 5 + focus);
                            break;
                        case OrbType::Dark:
                            coreCol = Color4F(0.42f, 0.16f, 0.66f, 0.95f);
                            rimCol  = Color4F(0.82f, 0.50f, 1.0f, 0.98f);
                            textCol = Color3B(236, 204, 255);
                            tag = "暗";
                            passiveVal = orb.value > 0 ? orb.value : 6;
                            evokeVal   = passiveVal;
                            break;
                        case OrbType::Plasma:
                            coreCol = Color4F(0.96f, 0.42f, 0.18f, 0.94f);
                            rimCol  = Color4F(1.0f, 0.80f, 0.42f, 0.98f);
                            textCol = Color3B(255, 232, 188);
                            tag = "等";
                            passiveVal = 1;
                            evokeVal   = 2;
                            break;
                        case OrbType::Glass:
                            coreCol = Color4F(0.24f, 0.78f, 0.68f, 0.92f);
                            rimCol  = Color4F(0.78f, 1.0f, 0.92f, 0.98f);
                            textCol = Color3B(214, 255, 242);
                            tag = "琉";
                            passiveVal = orb.value > 0 ? orb.value : std::max(0, 4 + focus);
                            evokeVal   = passiveVal * 2;
                            break;
                    }
                    // Highlight next-to-evoke (slot 0) slightly larger
                    const float rDraw = (i == 0) ? (radius + 2.5f) : radius;
                    draw->drawSolidCircle(Vec2(ox, 0.0f), rDraw + 4.0f, 0.0f, 20, Color4F(coreCol.r, coreCol.g, coreCol.b, 0.24f));
                    draw->drawSolidCircle(Vec2(ox, 0.0f), rDraw, 0.0f, 20, coreCol);
                    draw->drawCircle(Vec2(ox, 0.0f), rDraw, 0.0f, 20, false, rimCol);
                    orbRow_->addChild(draw, 0);

                    auto* tLbl = UiTheme::makeLabel(tag, 10.5f, textCol);
                    tLbl->setPosition(Vec2(ox, 6.0f));
                    orbRow_->addChild(tLbl, 1);

                    auto* vLbl = UiTheme::makeLabel(std::to_string(passiveVal), 11.0f, Color3B::WHITE);
                    vLbl->setPosition(Vec2(ox, -6.5f));
                    orbRow_->addChild(vLbl, 1);

                    if (i == 0) {
                        auto* evLbl = UiTheme::makeLabel("激" + std::to_string(evokeVal), 9.5f, rimCol.r > 0.8f ? theme::kGoldText : Color3B(188, 242, 255));
                        evLbl->setPosition(Vec2(ox, -rDraw - 9.0f));
                        orbRow_->addChild(evLbl, 1);
                    }
                }
            }
        } else {
            orbRow_->setVisible(false);
        }
    }

    // Fool Arrow & Aim HUD
    if (foolHudNode_) {
        const int aim = player.powers().get(PowerId::Aim);
        const bool showFool = (player.characterClass == CharacterClass::Fool) ||
                              (player.maxArrows > 0) || (player.arrows > 0) || (aim > 0);
        if (showFool) {
            foolHudNode_->setVisible(true);
            foolHudNode_->removeAllChildren();
            const float yBase = (ostyBadgeLabel_ && ostyBadgeLabel_->isVisible()) ? (bodySize_.height + 46.0f) : (bodySize_.height + 26.0f);
            foolHudNode_->setPosition(Vec2(0.0f, yBase));

            std::string txt = "箭矢 " + std::to_string(player.arrows);
            if (player.maxArrows > 0) {
                txt += "/" + std::to_string(player.maxArrows);
            }
            if (aim > 0) {
                txt += "  ·  瞄准 +" + std::to_string(aim);
            }
            auto* lbl = UiTheme::makeLabel(txt, 12.5f, Color3B(255, 224, 132));
            const float w = std::max(88.0f, lbl->getContentSize().width + 18.0f);
            auto* bg = DrawNode::create();
            bg->drawSolidRect(Vec2(-w * 0.5f, -11.0f), Vec2(w * 0.5f, 11.0f), Color4F(0.14f, 0.11f, 0.05f, 0.88f));
            bg->drawRect(Vec2(-w * 0.5f, -11.0f), Vec2(w * 0.5f, 11.0f), Color4F(0.92f, 0.68f, 0.28f, 0.90f));
            foolHudNode_->addChild(bg, 0);
            foolHudNode_->addChild(lbl, 1);

            if (orbRow_ && orbRow_->isVisible()) {
                orbRow_->setPositionY(yBase + 36.0f);
            }
        } else {
            foolHudNode_->setVisible(false);
            if (orbRow_ && orbRow_->isVisible()) {
                orbRow_->setPositionY(bodySize_.height + 52.0f);
            }
        }
    }

    // Lumine Elemental Mastery & Dendro Core HUD
    if (lumineHudNode_) {
        const int em = player.powers().get(PowerId::ElementalMastery);
        const bool showLumine = (player.characterClass == CharacterClass::Lumine) || (em > 0) || (player.dendroCores > 0);
        if (showLumine) {
            lumineHudNode_->setVisible(true);
            lumineHudNode_->removeAllChildren();
            const float yBase = (foolHudNode_ && foolHudNode_->isVisible()) ? (foolHudNode_->getPositionY() + 26.0f)
                              : (ostyBadgeLabel_ && ostyBadgeLabel_->isVisible()) ? (bodySize_.height + 46.0f)
                              : (bodySize_.height + 28.0f);
            lumineHudNode_->setPosition(Vec2(0.0f, yBase));

            std::string txt = "精通 " + std::to_string(em) + "  ·  草核 " +
                              std::to_string(player.dendroCores) + "/" + std::to_string(player.maxDendroCores);
            auto* lbl = UiTheme::makeLabel(txt, 12.0f, Color3B(216, 248, 224));
            const float w = std::max(118.0f, lbl->getContentSize().width + 20.0f);
            auto* bg = DrawNode::create();
            bg->drawSolidRect(Vec2(-w * 0.5f, -11.0f), Vec2(w * 0.5f, 11.0f), Color4F(0.06f, 0.14f, 0.12f, 0.88f));
            bg->drawRect(Vec2(-w * 0.5f, -11.0f), Vec2(w * 0.5f, 11.0f), Color4F(0.56f, 0.92f, 0.72f, 0.90f));
            lumineHudNode_->addChild(bg, 0);
            lumineHudNode_->addChild(lbl, 1);

            const int maxC = std::clamp(player.maxDendroCores, 1, 7);
            const float pipSpacing = 14.0f;
            const float startX = -((maxC - 1) * pipSpacing) * 0.5f;
            auto* pips = DrawNode::create();
            for (int i = 0; i < maxC; ++i) {
                const float px = startX + i * pipSpacing;
                const bool filled = (i < player.dendroCores);
                pips->drawSolidCircle(Vec2(px, 19.0f), 4.6f, 0.0f, 14,
                                      filled ? Color4F(0.45f, 0.96f, 0.36f, 0.96f) : Color4F(0.10f, 0.16f, 0.14f, 0.78f));
                pips->drawCircle(Vec2(px, 19.0f), 4.6f, 0.0f, 14, false,
                                 filled ? Color4F(0.86f, 1.0f, 0.72f, 0.98f) : Color4F(0.38f, 0.62f, 0.48f, 0.75f));
            }
            lumineHudNode_->addChild(pips, 2);
        } else {
            lumineHudNode_->setVisible(false);
        }
    }
    const bool isDown = !player.isAlive();
    if (isDown && !downed_) {
        downed_ = true;
        dying_ = false;
        if (sprite_) {
            sprite_->stopActionByTag(9101);
            sprite_->stopActionByTag(9102);
            sprite_->setColor(Color3B(120, 120, 130));
            sprite_->setOpacity(120);
        }
    } else if (!isDown && downed_) {
        downed_ = false;
        dying_ = false;
        if (sprite_) {
            sprite_->stopActionByTag(9102);
            sprite_->setColor(baseTint_);
            sprite_->setOpacity(255);
        }
        startIdleAnim();
    }
}

void CombatantNode::syncMonster(const Monster& monster, const Player& player) {
    if (!monster.isAlive()) {
        if (!dying_) {
            setVisible(false);
        }
        return;
    }
    dying_ = false;
    setVisible(true);
    refreshHpAndPowers(monster.hp(), monster.maxHp(), monster.block(), monster.powers());

    if (impaledBadgeNode_) {
        if (monster.impaledArrows > 0) {
            impaledBadgeNode_->setVisible(true);
            impaledBadgeNode_->removeAllChildren();
            auto* bg = DrawNode::create();
            bg->drawSolidRect(Vec2(-24.0f, -13.0f), Vec2(28.0f, 13.0f), Color4F(0.28f, 0.10f, 0.06f, 0.92f));
            bg->drawRect(Vec2(-24.0f, -13.0f), Vec2(28.0f, 13.0f), Color4F(1.0f, 0.62f, 0.26f, 0.96f));
            // Stylized arrow tip icon
            bg->drawSegment(Vec2(-18.0f, -5.0f), Vec2(-8.0f, 5.0f), 2.0f, Color4F(1.0f, 0.86f, 0.42f, 1.0f));
            bg->drawSegment(Vec2(-8.0f, 5.0f), Vec2(-13.0f, 5.0f), 1.5f, Color4F(1.0f, 0.86f, 0.42f, 1.0f));
            bg->drawSegment(Vec2(-8.0f, 5.0f), Vec2(-8.0f, 0.0f), 1.5f, Color4F(1.0f, 0.86f, 0.42f, 1.0f));
            impaledBadgeNode_->addChild(bg, 0);

            auto* lbl = UiTheme::makeLabel("×" + std::to_string(monster.impaledArrows), 12.5f, Color3B(255, 224, 152));
            lbl->setPosition(Vec2(8.0f, 1.0f));
            impaledBadgeNode_->addChild(lbl, 1);

            if (monster.impaleHitCounter > 0) {
                auto* hitLbl = UiTheme::makeLabel(std::to_string(monster.impaleHitCounter) + "/3", 9.5f, Color3B(255, 174, 118));
                hitLbl->setPosition(Vec2(2.0f, -20.0f));
                impaledBadgeNode_->addChild(hitLbl, 1);
            }
        } else {
            impaledBadgeNode_->setVisible(false);
        }
    }

    if (intentBox_) {
        if (auto* tex = Director::getInstance()->getTextureCache()->addImage(intentIconPath(monster.intent.type))) {
            intentIcon_->setTexture(tex);
        }
        std::string txt;
        Color3B col = theme::kCreamText;
        if (monster.intent.baseDamage > 0) {
            const int dmg = DamageCalculator::computeMonsterAttackDamage(monster.intent.baseDamage, monster, player);
            txt = std::to_string(dmg);
            if (monster.intent.hitCount > 1) {
                txt += "x" + std::to_string(monster.intent.hitCount);
            }
            col = theme::kRedText;
        } else if (monster.intent.type == IntentType::Sleep) {
            txt = "Zzz";
            col = theme::kBlueText;
        } else if (monster.intent.type == IntentType::Unknown) {
            txt = "?";
            col = theme::kGoldText;
        } else if (monster.intent.blockGain > 0) {
            txt = std::to_string(monster.intent.blockGain);
            col = theme::kBlueText;
        }
        intentLabel_->setString(txt);
        intentLabel_->setColor(col);
    }
}

void CombatantNode::update(float dt) {
    if (ghostRatio_ > hpRatio_) {
        ghostRatio_ = std::max(hpRatio_, ghostRatio_ - dt * 0.72f);
        redrawHpBars(lastBlock_);
    } else if (ghostRatio_ < hpRatio_) {
        ghostRatio_ = hpRatio_;
        redrawHpBars(lastBlock_);
    }

    if (dying_ || downed_ || !sprite_) return;
    idleTime_ += dt;

    float sx = baseScale_;
    float sy = baseScale_;
    float oy = 18.0f;
    float rot = 0.0f;
    float shadowScaleX = 1.0f;

    if (hasSpriteSheet_) {
        // Sprite sheet handles limb/cape/weapon keyframes; apply only subtle micro weight/shadow sync
        const float micro = std::sin(idleTime_ * 1.6f);
        if (archetype_ == AnimArchetype::Floating) {
            oy += 5.0f + micro * 4.0f;
            shadowScaleX = 0.92f - micro * 0.06f;
        } else {
            shadowScaleX = 1.0f + micro * 0.03f;
        }
    } else {
        switch (archetype_) {
            case AnimArchetype::Slime: {
                const float w = std::sin(idleTime_ * 2.6f);
                const float bounce = std::max(0.0f, std::sin(idleTime_ * 2.6f + 0.6f));
                sx = baseScale_ * (1.0f + w * 0.055f);
                sy = baseScale_ * (1.0f - w * 0.055f);
                oy += bounce * 5.0f;
                shadowScaleX = 1.06f + w * 0.08f;
                break;
            }
            case AnimArchetype::Floating: {
                const float hover = std::sin(idleTime_ * 1.9f);
                oy += 9.0f + hover * 7.5f;
                rot = std::cos(idleTime_ * 1.35f) * 2.4f;
                shadowScaleX = 0.88f - hover * 0.10f;
                break;
            }
            case AnimArchetype::Beast: {
                const float breath = std::sin(idleTime_ * 2.1f);
                sx = baseScale_ * (1.0f + breath * 0.028f);
                sy = baseScale_ * (1.0f - breath * 0.024f);
                rot = std::sin(idleTime_ * 1.15f) * 1.2f;
                shadowScaleX = 1.0f + breath * 0.04f;
                break;
            }
            case AnimArchetype::Caster: {
                const float sway = std::sin(idleTime_ * 1.8f);
                const float bob = std::sin(idleTime_ * 3.6f);
                sx = baseScale_ * (1.0f - sway * 0.018f);
                sy = baseScale_ * (1.0f + bob * 0.022f);
                rot = sway * 1.8f;
                break;
            }
            case AnimArchetype::Titan: {
                const float heave = std::sin(idleTime_ * 1.4f);
                sx = baseScale_ * (1.0f + heave * 0.022f);
                sy = baseScale_ * (1.0f - heave * 0.028f);
                shadowScaleX = 1.15f + heave * 0.04f;
                break;
            }
            case AnimArchetype::Hero:
            default: {
                const float poise = std::sin(idleTime_ * 1.9f);
                sx = baseScale_ * (1.0f + poise * 0.020f);
                sy = baseScale_ * (1.0f - poise * 0.018f);
                break;
            }
        }
    }

    sprite_->setScaleX(sx);
    sprite_->setScaleY(sy);
    sprite_->setPositionY(oy);
    sprite_->setRotation(rot);

    if (shadowNode_ && animRoot_) {
        const float lift = std::max(0.0f, animRoot_->getPositionY());
        shadowNode_->setPositionX(animRoot_->getPositionX());
        shadowNode_->setScaleX(std::max(0.45f, shadowScaleX * (1.0f - lift * 0.004f)));
        shadowNode_->setOpacity(static_cast<GLubyte>(std::clamp(135.0f - lift * 0.9f, 55.0f, 150.0f)));
    }
}

void CombatantNode::startIdleAnim() {
    if (!sprite_ || dying_ || downed_) return;
    sprite_->stopActionByTag(9101);
    if (!hasSpriteSheet_) return;
    if (const auto* spec = SpriteAnimLibrary::instance().findActor(spriteKey_)) {
        if (auto* idleFrame = SpriteAnimLibrary::instance().buildIdleFrame(*spec)) {
            sprite_->setSpriteFrame(idleFrame);
        }
        if (auto* act = SpriteAnimLibrary::instance().buildClipAction(*spec, "idle", 1.0f)) {
            auto* rep = RepeatForever::create(act);
            rep->setTag(9101);
            sprite_->runAction(rep);
        }
    }
}

void CombatantNode::spawnAfterimage(const Color3B& tint, const Vec2& offset) {
    if (!sprite_ || !sprite_->getSpriteFrame() || !animRoot_) return;
    auto* ghost = Sprite::createWithSpriteFrame(sprite_->getSpriteFrame());
    if (!ghost) return;
    ghost->setAnchorPoint(sprite_->getAnchorPoint());
    ghost->setPosition(animRoot_->getPosition() + sprite_->getPosition() + offset);
    ghost->setScaleX(sprite_->getScaleX());
    ghost->setScaleY(sprite_->getScaleY());
    ghost->setColor(tint);
    ghost->setOpacity(135);
    addChild(ghost, 1);
    ghost->runAction(Sequence::create(
        Spawn::create(FadeOut::create(0.24f), MoveBy::create(0.24f, Vec2(-offset.x * 0.3f, 0.0f)), nullptr),
        RemoveSelf::create(),
        nullptr));
}

void CombatantNode::spawnImpactSparks(const Color4F& col, int count, float speedRadius) {
    auto* fx = Node::create();
    fx->setPosition(Vec2(0.0f, bodySize_.height * 0.50f + 10.0f));
    addChild(fx, 19);
    for (int i = 0; i < count; ++i) {
        const float ang = static_cast<float>(i) * (6.28318f / static_cast<float>(std::max(1, count))) + 0.25f;
        const float dist = speedRadius * (0.65f + static_cast<float>(i % 3) * 0.22f);
        auto* dot = DrawNode::create();
        dot->drawSegment(Vec2::ZERO, Vec2(std::cos(ang) * 9.0f, std::sin(ang) * 9.0f), 2.2f, col);
        dot->drawDot(Vec2::ZERO, 2.8f, Color4F(1.0f, 0.96f, 0.85f, col.a));
        fx->addChild(dot);
        dot->runAction(Sequence::create(
            Spawn::create(
                EaseExponentialOut::create(MoveBy::create(0.22f, Vec2(std::cos(ang) * dist, std::sin(ang) * dist))),
                FadeOut::create(0.22f),
                nullptr),
            nullptr));
    }
    fx->runAction(Sequence::create(DelayTime::create(0.24f), RemoveSelf::create(), nullptr));
}

void CombatantNode::redrawHpBars(int block) {
    if (hpGhostBar_) {
        hpGhostBar_->setPercentage(ghostRatio_ * 100.0f);
        hpGhostBar_->setVisible(ghostRatio_ > hpRatio_ + 0.002f);
    }
    if (hpFillBar_) {
        hpFillBar_->setPercentage(hpRatio_ * 100.0f);
    }
    const bool hasBlock = block > 0;
    if (hpFrameSprite_ && (hasBlock != lastHasBlock_ || !hpInitialized_)) {
        lastHasBlock_ = hasBlock;
        const std::string framePath = hasBlock ? "images/ui/hp_bar_frame_block.png" : "images/ui/hp_bar_frame.png";
        if (auto* tex = Director::getInstance()->getTextureCache()->addImage(framePath)) {
            hpFrameSprite_->setTexture(tex);
        }
    }
}

void CombatantNode::refreshHpAndPowers(int hp, int maxHp, int block, const PowerCollection& powers) {
    const float ratio = (maxHp > 0) ? std::clamp(static_cast<float>(hp) / static_cast<float>(maxHp), 0.0f, 1.0f) : 0.0f;
    const bool firstSync = !hpInitialized_;
    hpRatio_ = ratio;
    if (firstSync || ratio > ghostRatio_) {
        ghostRatio_ = ratio;
    }
    lastBlock_ = block;
    redrawHpBars(block);
    hpInitialized_ = true;

    hpLabel_->setString(std::to_string(hp) + "/" + std::to_string(maxHp));
    hpLabel_->setColor(block > 0 ? Color3B(190, 236, 255) : theme::kCreamText);

    const bool hasBlock = block > 0;
    blockBadge_->setVisible(hasBlock);
    blockLabel_->setVisible(hasBlock);
    if (hasBlock) {
        blockLabel_->setString(std::to_string(block));
    }

    powerRow_->removeAllChildren();
    const auto& entries = powers.entries();
    const int count = static_cast<int>(entries.size());
    int idx = 0;
    const float spacing = 32.0f;
    const float startX = -((count - 1) * spacing) * 0.5f;
    for (const auto& kv : entries) {
        const float x = startX + idx * spacing;
        const std::string path = std::string("images/powers/") + powerIconKey(kv.first) + ".png";
        auto* icon = UiTheme::makeSpriteOrFallback(path, Size(28, 28), Color4B(140, 140, 180, 255));
        icon->setScale(0.56f);
        icon->setPosition(Vec2(x, 0.0f));
        powerRow_->addChild(icon, 1);

        auto* amtLbl = UiTheme::makeLabel(std::to_string(kv.second.amount), 13.0f,
                                          (isDebuffPower(kv.first) || kv.second.amount < 0) ? theme::kRedText : theme::kGreenText);
        amtLbl->setPosition(Vec2(x + 9.0f, -8.0f));
        powerRow_->addChild(amtLbl, 2);
        ++idx;
    }
}

void CombatantNode::playAttackLunge(bool toRight) {
    playAttackAction(toRight, false, 1);
}

void CombatantNode::playAttackAction(bool toRight, bool heavy, int hitCount) {
    if (!animRoot_ || dying_) return;
    const float dir = toRight ? 1.0f : -1.0f;

    if (hasSpriteSheet_ && sprite_) {
        if (const auto* spec = SpriteAnimLibrary::instance().findActor(spriteKey_)) {
            if (auto* clip = SpriteAnimLibrary::instance().buildClipAction(*spec, "attack", heavy ? 0.88f : 1.0f)) {
                sprite_->stopActionByTag(9101);
                auto* seqClip = Sequence::create(
                    clip,
                    CallFunc::create([this]() { startIdleAnim(); }),
                    nullptr);
                seqClip->setTag(9101);
                sprite_->runAction(seqClip);
            }
        }
    }

    animRoot_->stopActionByTag(9201);
    animRoot_->setPosition(Vec2::ZERO);
    animRoot_->setRotation(0.0f);

    const float lungeDist = heavy ? 86.0f : 66.0f;
    const float jumpY = (archetype_ == AnimArchetype::Slime || heavy) ? 18.0f : 9.0f;
    const Color3B ghostTint = isMonster_ ? Color3B(255, 110, 110) : Color3B(120, 210, 255);

    if (hitCount >= 2 && !heavy) {
        // Readable multi-jab flurry
        auto* seq = Sequence::create(
            Spawn::create(MoveTo::create(0.09f, Vec2(-dir * 12.0f, 0.0f)), RotateTo::create(0.09f, -dir * 4.0f), nullptr),
            Spawn::create(EaseExponentialOut::create(MoveTo::create(0.10f, Vec2(dir * 54.0f, 6.0f))),
                          RotateTo::create(0.10f, dir * 6.5f), nullptr),
            CallFunc::create([this, ghostTint, dir]() { spawnAfterimage(ghostTint, Vec2(-dir * 18.0f, 0.0f)); }),
            MoveTo::create(0.08f, Vec2(dir * 26.0f, 2.0f)),
            Spawn::create(EaseExponentialOut::create(MoveTo::create(0.10f, Vec2(dir * 66.0f, 8.0f))),
                          RotateTo::create(0.10f, dir * 8.0f), nullptr),
            Spawn::create(EaseBackOut::create(MoveTo::create(0.19f, Vec2::ZERO)), RotateTo::create(0.19f, 0.0f), nullptr),
            nullptr);
        seq->setTag(9201);
        animRoot_->runAction(seq);
        return;
    }

    auto* seq = Sequence::create(
        Spawn::create(MoveTo::create(0.11f, Vec2(-dir * (heavy ? 18.0f : 12.0f), heavy ? -3.0f : 0.0f)),
                      RotateTo::create(0.11f, -dir * (heavy ? 6.0f : 4.0f)), nullptr),
        CallFunc::create([this, ghostTint, dir]() { spawnAfterimage(ghostTint, Vec2(-dir * 12.0f, 0.0f)); }),
        Spawn::create(EaseExponentialOut::create(MoveTo::create(0.13f, Vec2(dir * lungeDist, jumpY))),
                      RotateTo::create(0.13f, dir * (heavy ? 9.0f : 7.0f)), nullptr),
        CallFunc::create([this, ghostTint, dir]() { spawnAfterimage(ghostTint, Vec2(-dir * 24.0f, 4.0f)); }),
        DelayTime::create(heavy ? 0.11f : 0.09f),
        Spawn::create(EaseBackOut::create(MoveTo::create(0.25f, Vec2::ZERO)),
                      RotateTo::create(0.25f, 0.0f), nullptr),
        nullptr);
    seq->setTag(9201);
    animRoot_->runAction(seq);
}

void CombatantNode::playCastAction(bool isPower, bool isDebuff) {
    if (!animRoot_ || dying_) return;

    if (hasSpriteSheet_ && sprite_) {
        if (const auto* spec = SpriteAnimLibrary::instance().findActor(spriteKey_)) {
            if (auto* clip = SpriteAnimLibrary::instance().buildClipAction(*spec, "cast", 1.0f)) {
                sprite_->stopActionByTag(9101);
                auto* seqClip = Sequence::create(
                    clip,
                    CallFunc::create([this]() { startIdleAnim(); }),
                    nullptr);
                seqClip->setTag(9101);
                sprite_->runAction(seqClip);
            }
        }
    }

    animRoot_->stopActionByTag(9201);
    animRoot_->setPosition(Vec2::ZERO);
    animRoot_->setRotation(0.0f);
    auto* castSeq = Sequence::create(
        EaseSineOut::create(MoveTo::create(0.14f, Vec2(0.0f, isPower ? 16.0f : 10.0f))),
        DelayTime::create(0.15f),
        EaseBackOut::create(MoveTo::create(0.23f, Vec2::ZERO)),
        nullptr);
    castSeq->setTag(9201);
    animRoot_->runAction(castSeq);

    if (sprite_) {
        const Color3B flashCol = isDebuff ? Color3B(232, 132, 255) : (isPower ? Color3B(255, 224, 130) : Color3B(145, 232, 255));
        sprite_->stopActionByTag(9102);
        sprite_->setColor(baseTint_);
        auto* tintAct = Sequence::create(
            TintTo::create(0.10f, flashCol),
            TintTo::create(0.26f, baseTint_),
            nullptr);
        tintAct->setTag(9102);
        sprite_->runAction(tintAct);
    }

    auto* ring = DrawNode::create();
    ring->setPosition(Vec2(0.0f, bodySize_.height * 0.44f));
    const Color4F ringCol = isDebuff
                                ? Color4F(0.76f, 0.28f, 0.94f, 0.88f)
                                : (isPower ? Color4F(1.0f, 0.82f, 0.32f, 0.90f) : Color4F(0.36f, 0.86f, 1.0f, 0.88f));
    ring->drawCircle(Vec2::ZERO, 38.0f, 0.0f, 26, false, ringCol);
    ring->drawCircle(Vec2::ZERO, 52.0f, 0.0f, 26, false, Color4F(ringCol.r, ringCol.g, ringCol.b, 0.45f));
    addChild(ring, 17);
    ring->runAction(Sequence::create(
        Spawn::create(ScaleTo::create(0.42f, 1.55f), MoveBy::create(0.42f, Vec2(0.0f, 16.0f)), FadeOut::create(0.42f), nullptr),
        RemoveSelf::create(),
        nullptr));
}

void CombatantNode::playSlashVfx() {
    auto* vfx = DrawNode::create();
    vfx->setPosition(Vec2(0.0f, bodySize_.height * 0.52f + 12.0f));
    vfx->drawSegment(Vec2(-54.0f, -42.0f), Vec2(54.0f, 42.0f), 4.2f, Color4F(1.0f, 0.88f, 0.42f, 0.95f));
    vfx->drawSegment(Vec2(-40.0f, -28.0f), Vec2(40.0f, 28.0f), 2.0f, Color4F(1.0f, 1.0f, 1.0f, 0.98f));
    vfx->drawSegment(Vec2(-28.0f, 34.0f), Vec2(32.0f, -26.0f), 2.4f, Color4F(1.0f, 0.48f, 0.35f, 0.85f));
    for (int i = 0; i < 6; ++i) {
        const float ang = static_cast<float>(i) * 1.0472f + 0.3f;
        vfx->drawDot(Vec2(std::cos(ang) * 24.0f, std::sin(ang) * 24.0f), 3.0f, Color4F(1.0f, 0.82f, 0.35f, 0.92f));
    }
    vfx->setScale(0.55f);
    addChild(vfx, 18);
    vfx->runAction(Sequence::create(
        Spawn::create(ScaleTo::create(0.18f, 1.35f), FadeOut::create(0.18f), nullptr),
        RemoveSelf::create(),
        nullptr));
}

void CombatantNode::playHitEffect(int hpLost, int blocked, bool blockBroken, const std::string& vfxKey) {
    if (dying_) return;
    const std::string chosenVfx = !vfxKey.empty()
                                      ? vfxKey
                                      : (isMonster_ ? std::string("vfx_slash_fire") : std::string("vfx_monster_claw"));
    if (hpLost > 0 || !vfxKey.empty()) {
        SpriteAnimLibrary::instance().spawnVfxOnce(
            chosenVfx, this, Vec2(0.0f, bodySize_.height * 0.52f + 12.0f), 19, 0.92f, !isMonster_);
    } else {
        playSlashVfx();
    }

    if (animRoot_) {
        const float dir = isMonster_ ? 1.0f : -1.0f;
        const float kb = (hpLost > 0) ? 18.0f : 9.0f;
        animRoot_->stopActionByTag(9201);
        animRoot_->setPosition(Vec2::ZERO);
        animRoot_->setRotation(0.0f);
        auto* shake = Sequence::create(
            Spawn::create(MoveTo::create(0.06f, Vec2(dir * kb, -3.0f)), RotateTo::create(0.06f, dir * 5.0f), nullptr),
            Spawn::create(MoveTo::create(0.08f, Vec2(-dir * (kb * 0.65f), 3.0f)), RotateTo::create(0.08f, -dir * 3.0f), nullptr),
            MoveTo::create(0.08f, Vec2(dir * 6.0f, 0.0f)),
            Spawn::create(MoveTo::create(0.10f, Vec2::ZERO), RotateTo::create(0.10f, 0.0f), nullptr),
            nullptr);
        shake->setTag(9201);
        animRoot_->runAction(shake);
    }

    if (hpLost > 0) {
        if (hasSpriteSheet_ && sprite_) {
            if (const auto* spec = SpriteAnimLibrary::instance().findActor(spriteKey_)) {
                if (auto* hitClip = SpriteAnimLibrary::instance().buildClipAction(*spec, "hit", 1.0f)) {
                    sprite_->stopActionByTag(9101);
                    auto* seqHit = Sequence::create(
                        hitClip,
                        CallFunc::create([this]() { startIdleAnim(); }),
                        nullptr);
                    seqHit->setTag(9101);
                    sprite_->runAction(seqHit);
                }
            }
        }
        sprite_->stopActionByTag(9102);
        sprite_->setColor(baseTint_);
        auto* hitTint = Sequence::create(
            TintTo::create(0.06f, 255, 78, 78),
            TintTo::create(0.26f, baseTint_),
            nullptr);
        hitTint->setTag(9102);
        sprite_->runAction(hitTint);
        spawnImpactSparks(Color4F(1.0f, 0.65f, 0.25f, 0.95f), hpLost >= 10 ? 10 : 6, hpLost >= 10 ? 64.0f : 44.0f);
        spawnFloatingText("-" + std::to_string(hpLost), theme::kRedText, 27.0f, 0.0f);
        if (blockBroken) {
            playBlockBreakEffect(true);
            spawnFloatingText("破盾!", Color3B(140, 228, 255), 20.0f, -26.0f);
        }
    } else if (blocked > 0) {
        sprite_->stopActionByTag(9102);
        sprite_->setColor(baseTint_);
        auto* blkTint = Sequence::create(
            TintTo::create(0.04f, 150, 225, 255),
            TintTo::create(0.15f, baseTint_),
            nullptr);
        blkTint->setTag(9102);
        sprite_->runAction(blkTint);
        SpriteAnimLibrary::instance().spawnVfxOnce(
            "vfx_shield_ward", this, Vec2(0.0f, bodySize_.height * 0.45f), 17, 0.85f, false);
        spawnImpactSparks(Color4F(0.42f, 0.88f, 1.0f, 0.90f), 6, 42.0f);
        if (blockBadge_) {
            blockBadge_->stopAllActions();
            blockBadge_->setScale(0.84f);
            blockBadge_->runAction(Sequence::create(ScaleTo::create(0.06f, 1.22f), ScaleTo::create(0.12f, 0.84f), nullptr));
        }
        spawnFloatingText("格挡! (-" + std::to_string(blocked) + ")", theme::kBlueText, 22.0f, 0.0f);
    }
}

void CombatantNode::playBlockGainEffect(int amount) {
    if (dying_) return;
    if (blockBadge_) {
        blockBadge_->stopAllActions();
        blockBadge_->setScale(0.4f);
        blockBadge_->runAction(EaseBackOut::create(ScaleTo::create(0.18f, 0.84f)));
    }
    SpriteAnimLibrary::instance().spawnVfxOnce(
        "vfx_shield_ward", this, Vec2(0.0f, bodySize_.height * 0.44f), 16, 0.88f, false);
    spawnFloatingText("+" + std::to_string(amount) + " 格挡", theme::kBlueText, 22.0f, 0.0f);
}

void CombatantNode::playBlockBreakEffect(bool shattered) {
    if (dying_) return;
    auto* fx = DrawNode::create();
    fx->setPosition(blockBadge_ ? blockBadge_->getPosition() : Vec2(-86.0f, -15.0f));
    if (shattered) {
        for (int i = 0; i < 6; ++i) {
            const float a = static_cast<float>(i) * 1.0472f;
            fx->drawSegment(Vec2(std::cos(a) * 6.0f, std::sin(a) * 6.0f),
                            Vec2(std::cos(a) * 20.0f, std::sin(a) * 20.0f),
                            2.2f, Color4F(0.45f, 0.88f, 1.0f, 0.95f));
        }
    } else {
        fx->drawCircle(Vec2::ZERO, 18.0f, 0.0f, 20, false, Color4F(0.45f, 0.82f, 1.0f, 0.72f));
    }
    addChild(fx, 17);
    fx->runAction(Sequence::create(
        Spawn::create(ScaleTo::create(0.26f, shattered ? 1.85f : 1.45f), FadeOut::create(0.26f), nullptr),
        RemoveSelf::create(),
        nullptr));
}

void CombatantNode::playPowerPulse(bool isDebuff, const std::string& labelText) {
    if (dying_) return;
    auto* aura = DrawNode::create();
    aura->setPosition(Vec2(0.0f, bodySize_.height * 0.45f));
    const Color4F col = isDebuff ? Color4F(0.85f, 0.28f, 0.55f, 0.80f) : Color4F(0.38f, 0.92f, 0.58f, 0.80f);
    aura->drawCircle(Vec2::ZERO, 44.0f, 0.0f, 24, false, col);
    addChild(aura, 15);
    aura->runAction(Sequence::create(
        Spawn::create(MoveBy::create(0.32f, Vec2(0.0f, isDebuff ? -14.0f : 18.0f)),
                      ScaleTo::create(0.32f, 1.28f),
                      FadeOut::create(0.32f), nullptr),
        RemoveSelf::create(),
        nullptr));
    if (!labelText.empty()) {
        spawnFloatingText(labelText, isDebuff ? theme::kRedText : theme::kGreenText, 18.0f, 24.0f);
    }
}

void CombatantNode::playOrbPulse(OrbType type, bool isEvoke) {
    if (dying_) return;
    Color4F col(1.0f, 0.88f, 0.30f, 0.92f);
    Color3B txtCol(255, 242, 160);
    switch (type) {
        case OrbType::Lightning: col = Color4F(1.0f, 0.90f, 0.25f, 0.95f); txtCol = Color3B(255, 245, 160); break;
        case OrbType::Frost:     col = Color4F(0.35f, 0.88f, 1.0f, 0.95f); txtCol = Color3B(190, 242, 255); break;
        case OrbType::Dark:      col = Color4F(0.70f, 0.35f, 0.98f, 0.95f); txtCol = Color3B(226, 182, 255); break;
        case OrbType::Plasma:    col = Color4F(1.0f, 0.56f, 0.24f, 0.95f); txtCol = Color3B(255, 214, 162); break;
        case OrbType::Glass:     col = Color4F(0.45f, 0.98f, 0.85f, 0.95f); txtCol = Color3B(204, 255, 240); break;
    }
    auto* ring = DrawNode::create();
    ring->setPosition(Vec2(0.0f, bodySize_.height + 52.0f));
    ring->drawCircle(Vec2::ZERO, isEvoke ? 36.0f : 22.0f, 0.0f, 24, false, col);
    addChild(ring, 18);
    ring->runAction(Sequence::create(
        Spawn::create(ScaleTo::create(0.28f, isEvoke ? 2.1f : 1.55f), FadeOut::create(0.28f), nullptr),
        RemoveSelf::create(),
        nullptr));
    const std::string tag = (isEvoke ? "激发 " : "引导 ") + std::string(orbTypeNameCn(type));
    spawnFloatingText(tag, txtCol, isEvoke ? 20.0f : 17.0f, 44.0f);
}

void CombatantNode::playArrowPulse(bool isDislodge) {
    if (dying_) return;
    if (impaledBadgeNode_ && impaledBadgeNode_->isVisible()) {
        impaledBadgeNode_->stopAllActions();
        impaledBadgeNode_->setScale(1.0f);
        impaledBadgeNode_->runAction(Sequence::create(
            ScaleTo::create(0.06f, 1.35f),
            EaseBackOut::create(ScaleTo::create(0.16f, 1.0f)),
            nullptr));
    }
    spawnImpactSparks(isDislodge ? Color4F(1.0f, 0.48f, 0.28f, 0.95f) : Color4F(1.0f, 0.82f, 0.34f, 0.92f),
                      isDislodge ? 10 : 6, isDislodge ? 56.0f : 38.0f);
    spawnFloatingText(isDislodge ? "拔矢!" : "穿刺!", Color3B(255, 212, 132), 18.0f, 18.0f);
}

void CombatantNode::playReactionEffect(ElementalReactionType reaction) {
    if (dying_) return;
    Color4F ringCol(1.0f, 0.85f, 0.45f, 0.95f);
    Color3B txtCol(255, 232, 140);
    switch (reaction) {
        case ElementalReactionType::Vaporize:       ringCol = Color4F(1.0f, 0.52f, 0.20f, 0.95f); txtCol = Color3B(255, 180, 108); break;
        case ElementalReactionType::Melt:           ringCol = Color4F(1.0f, 0.64f, 0.28f, 0.95f); txtCol = Color3B(255, 214, 140); break;
        case ElementalReactionType::Overloaded:     ringCol = Color4F(1.0f, 0.34f, 0.58f, 0.96f); txtCol = Color3B(255, 142, 182); break;
        case ElementalReactionType::ElectroCharged: ringCol = Color4F(0.76f, 0.46f, 1.0f, 0.95f); txtCol = Color3B(218, 178, 255); break;
        case ElementalReactionType::Superconduct:   ringCol = Color4F(0.58f, 0.86f, 1.0f, 0.95f); txtCol = Color3B(188, 234, 255); break;
        case ElementalReactionType::Swirl:          ringCol = Color4F(0.38f, 0.96f, 0.80f, 0.95f); txtCol = Color3B(162, 255, 228); break;
        case ElementalReactionType::Crystallize:    ringCol = Color4F(0.98f, 0.82f, 0.30f, 0.95f); txtCol = Color3B(255, 236, 152); break;
        case ElementalReactionType::Frozen:         ringCol = Color4F(0.45f, 0.90f, 1.0f, 0.96f); txtCol = Color3B(172, 240, 255); break;
        case ElementalReactionType::Shatter:        ringCol = Color4F(0.86f, 0.94f, 1.0f, 0.96f); txtCol = Color3B(234, 246, 255); break;
        case ElementalReactionType::Burning:        ringCol = Color4F(1.0f, 0.36f, 0.14f, 0.95f); txtCol = Color3B(255, 156, 108); break;
        case ElementalReactionType::Quicken:        ringCol = Color4F(0.56f, 0.96f, 0.34f, 0.95f); txtCol = Color3B(194, 255, 152); break;
        case ElementalReactionType::Aggravate:      ringCol = Color4F(0.82f, 0.44f, 1.0f, 0.96f); txtCol = Color3B(234, 174, 255); break;
        case ElementalReactionType::Spread:         ringCol = Color4F(0.44f, 0.98f, 0.42f, 0.96f); txtCol = Color3B(178, 255, 168); break;
        case ElementalReactionType::Bloom:          ringCol = Color4F(0.46f, 0.94f, 0.56f, 0.95f); txtCol = Color3B(178, 255, 194); break;
        case ElementalReactionType::Hyperbloom:     ringCol = Color4F(0.58f, 0.98f, 0.48f, 0.96f); txtCol = Color3B(198, 255, 162); break;
        case ElementalReactionType::Burgeon:        ringCol = Color4F(1.0f, 0.46f, 0.18f, 0.96f); txtCol = Color3B(255, 178, 102); break;
    }
    auto* ring = DrawNode::create();
    ring->setPosition(Vec2(0.0f, bodySize_.height * 0.52f));
    ring->drawCircle(Vec2::ZERO, 40.0f, 0.0f, 24, false, ringCol);
    ring->drawCircle(Vec2::ZERO, 54.0f, 0.0f, 24, false, Color4F(ringCol.r, ringCol.g, ringCol.b, 0.48f));
    addChild(ring, 19);
    ring->runAction(Sequence::create(
        Spawn::create(ScaleTo::create(0.32f, 1.65f), FadeOut::create(0.32f), nullptr),
        RemoveSelf::create(),
        nullptr));
    spawnImpactSparks(ringCol, 8, 52.0f);
    spawnFloatingText(std::string(reactionNameCn(reaction)) + "!", txtCol, 22.0f, 36.0f);
}

void CombatantNode::playDeathEffect() {
    if (dying_) return;
    dying_ = true;
    targetRing_->setVisible(false);
    if (intentBox_) intentBox_->setVisible(false);
    sprite_->stopAllActions();
    if (animRoot_) {
        animRoot_->stopAllActions();
        animRoot_->runAction(Sequence::create(
            Spawn::create(
                FadeOut::create(0.36f),
                MoveBy::create(0.36f, Vec2(0.0f, -18.0f)),
                ScaleTo::create(0.36f, 0.88f),
                nullptr),
            CallFunc::create([this]() { setVisible(false); }),
            nullptr));
    } else {
        setVisible(false);
    }
}

void CombatantNode::spawnFloatingText(const std::string& text, const Color3B& color, float fontSize, float yOffset) {
    auto* lbl = UiTheme::makeLabel(text, fontSize, color);
    lbl->setPosition(Vec2(0.0f, bodySize_.height * 0.65f + yOffset));
    lbl->setScale(1.38f);
    addChild(lbl, 20);
    lbl->runAction(Sequence::create(
        ScaleTo::create(0.09f, 1.0f),
        Spawn::create(MoveBy::create(0.75f, Vec2(0.0f, 48.0f)), FadeOut::create(0.75f), nullptr),
        RemoveSelf::create(),
        nullptr));
}

void CombatantNode::setTargetedHighlight(bool targeted) {
    targetRing_->setVisible(targeted);
}

bool CombatantNode::hitTestWorld(const Vec2& worldPos) const {
    if (!isVisible()) return false;
    const Vec2 local = convertToNodeSpace(worldPos);
    return Rect(-bodySize_.width * 0.5f, -62.0f, bodySize_.width, bodySize_.height + 92.0f).containsPoint(local);
}

} // namespace spire
